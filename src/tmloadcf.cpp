// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <iostream>
#include <string>
#include <system_error>
#include <unistd.h>

#include "cfg.h"
#include "compat.h"
#include "mib.h"
#include "ubbreader.h"

#include "misc.h"

#include "fs.h"

void ubb2mib(ubbconfig &u, mib &m);

extern "C" int _tmloadcf_main(int argc, char *argv[]) {
  bool show_help = false;
  bool noop = false;
  bool yes = false;
  bool count = false;
  long noop_blocks = 0;
  long noop_blocks2 = 0;
  std::string noop_envlabel;
  std::string file;

  auto parser =
      clara::Help(show_help) |
      clara::Opt(noop)["-n"]("perform syntax check, do not load") |
      clara::Opt(yes)["-y"]("answer Yes to all questions") |
      clara::Opt(count)["-c"]("print IPC resources needed for configuration") |
      clara::Opt(noop_blocks, "blocks")["-b"](
          "TUXCONFIG size in blocks (accepted for compatibility; the fuxedo "
          "TUXCONFIG does not need preallocation)") |
      clara::Opt(noop_blocks2, "blocks")["-w"](
          "maximum blocks before prompting (accepted for compatibility; "
          "ignored)") |
      clara::Opt(noop_envlabel, "envlabel")["-E"](
          "environment label (accepted for compatibility; ignored)") |
      clara::Arg(file, "ubbconfig")(
          "configuration file to load; omitted or '-' reads standard input");

  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "-") == 0) {
      argv[i] = const_cast<char *>("/dev/stdin");
    }
  }

  auto result = parser.parse(clara::Args(argc, argv));
  if (!result || result.value().type() != clara::ParseResultType::Matched) {
    std::cerr << parser;
    return -1;
  }
  if (show_help) {
    std::cout << parser;
    return 0;
  }

  auto outfile = std::getenv("TUXCONFIG");
  if (outfile == nullptr) {
    std::cerr << "TUXCONFIG environment variable required" << std::endl;
    return -1;
  }

  std::string text;
  try {
    if (file.empty() || file == "-") {
      // the platform loads the ubbconfig from standard input when no
      // file is named; read cin directly - reopening /dev/stdin as a
      // file fails on pipes and surfaced as a raw "iostream error"
      std::ostringstream src;
      src << std::cin.rdbuf();
      text = src.str();
    } else {
      std::ifstream fin;
      fin.exceptions(std::ifstream::failbit | std::ifstream::badbit);
      fin.open(file);
      // after open, only badbit may throw: reading to EOF and closing
      // a pipe set failbit, which would surface as a raw "iostream
      // error" after a perfectly good parse
      fin.exceptions(std::ifstream::badbit);
      std::ostringstream src;
      src << fin.rdbuf();
      text = src.str();
    }

    std::istringstream in(text);
    ubbreader p(in);
    auto config = p.parse();

    auto tables = fux::cfg::build(config);

    // heads-up when the configured instances (BBL and TMS servers take
    // slots too) exceed the reserved table: the excess is dropped from
    // the tail at boot, like the platform
    {
      long need = 1;  // BBL
      for (auto &srv : config.servers) {
        // MAX defaults to MIN, MIN defaults to 1
        long mx = 1;
        auto minit = srv.second.find("MIN");
        if (minit != srv.second.end()) {
          mx = std::stol(minit->second);
        }
        auto maxit = srv.second.find("MAX");
        if (maxit != srv.second.end()) {
          mx = std::stol(maxit->second);
        }
        need += mx;
      }
      for (auto &grp : config.groups) {
        if (grp.second.count("TMSNAME") != 0) {
          auto tms = grp.second.find("TMSCOUNT");
          need += tms != grp.second.end() ? std::stol(tms->second) : 3;
        }
      }
      if (need > tables.dom.maxservers) {
        std::cerr << "tmloadcf: warning: the configuration expands to " << need
                  << " server instances but MAXSERVERS=" << tables.dom.maxservers
                  << "; the excess entries drop from the tail at boot"
                  << std::endl;
      }
    }

    if (fux::compat::is221) {
      // 22.x requires SECURITY in *RESOURCES and refuses to load on a
      // non-master node; 12.x defaults SECURITY and loads anywhere
      if (config.resources.count("SECURITY") == 0) {
        std::cerr << "CMDTUX_CAT:8422: ERROR: SECURITY must be specified in "
                     "the RESOURCES section"
                  << std::endl;
        return -1;
      }
      if (config.resources.at("SECURITY") == "NONE") {
        std::cerr << "tmloadcf: warning: SECURITY NONE is an insecure option"
                  << std::endl;
      }
      if (config.resources.count("MAXACCESSERS") == 0 ||
          config.resources.count("MAXSERVERS") == 0) {
        std::cerr << "tmloadcf: warning: MAXACCESSERS/MAXSERVERS not "
                     "specified, defaults apply"
                  << std::endl;
      }
      if (tables.dom.master != tables.mach.lmid) {
        std::cerr << "CMDTUX_CAT:868: ERROR: tmloadcf cannot run on a "
                     "non-master node"
                  << std::endl;
        return -1;
      }
    }

    if (count) {
      fux::cfg::print_sizing(std::cout, tables);
      return 0;
    }

    if (!noop) {
      // An application booted from this configuration keeps its bulletin
      // board in shared memory; refuse to overwrite while it is alive and
      // clean up a leftover board from a dead one.
      switch (mib::check_node(tables.dom.ipckey)) {
        case node_state::running:
          std::cerr << "CMDTUX_CAT:883: ERROR: an application is already "
                       "running with this TUXCONFIG"
                    << std::endl;
          return -1;
        case node_state::not_running:
        case node_state::stale_removed:
          break;
      }

      if (!yes && fs::exists(outfile) && isatty(STDIN_FILENO)) {
        std::cout << "Overwrite TUXCONFIG file " << outfile << " [y, q]? ";
        std::cout.flush();
        std::string answer;
        std::getline(std::cin, answer);
        if (answer.empty() || answer[0] != 'y') {
          // declining the overwrite is a quiet success, like the platform
          return 0;
        }
      }

      tuxconfig hdr = {};
      memcpy(hdr.magic, TUXCONFIG_MAGIC, sizeof(hdr.magic));
      hdr.hdr_size = sizeof(hdr);
      hdr.version = TUXCONFIG_VERSION;
      hdr.text_off = sizeof(hdr);
      hdr.text_size = text.size();
      hdr.ipckey = tables.dom.ipckey;
      hdr.flags = TUXCONFIG_FLAG_LOADED;
      hdr.revision = 1;

      std::ofstream fout(outfile, std::ios::binary);
      fout.write(reinterpret_cast<char *>(&hdr), sizeof(hdr));
      fout.write(text.data(), text.size());
      // mode 0600, like the platform tools
      fs::permissions(outfile,
                      fs::perms::owner_read | fs::perms::owner_write);
    }

    if (noop) {
      mib m(tables.dom, fux::mib::in_heap());
      ubb2mib(config, m);
    }
  } catch (const basic_parser_error &e) {
    // parser failures print in the platform's shape (blank line,
    // offending line, caret, "syntax error")
    print_syntax_error(std::cerr, text, e, 2);
    // the trailing catalog line is what load-error parsers key on
    std::cerr << "\nCMDTUX_CAT:866: ERROR: tmloadcf: severe errors found, "
                 "stopping"
              << std::endl;
    return 1;
  } catch (const std::system_error &e) {
    std::cerr << "tmloadcf: ERROR: " << e.code().message() << std::endl;
    return -1;
  } catch (const std::exception &e) {
    std::cerr << "tmloadcf: ERROR: " << e.what() << std::endl;
    return -1;
  }

  return 0;
}
