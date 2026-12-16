// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <cstdlib>

#include "config.h"
#include "misc.h"

extern "C" int _buildclient_main(int argc, char *argv[]) {
  bool show_help = false;
  bool verbose = false;
  bool ws = false;  // workstation mode is built into libfuxedo

  std::string outfile;
  std::string rmname;

  std::vector<std::string> firstfiles;
  std::vector<std::string> lastfiles;

  auto parser =
      clara::Help(show_help) |
      clara::Opt(verbose)["-v"]("write compilation command to stdout") |
      clara::Opt(ws)["-w"](
          "build a workstation client (workstation support is always "
          "linked in)") |
      clara::Opt(firstfiles, "firstfiles")["-f"](
          "compilation parameters to include before Fuxedo libraries") |
      clara::Opt(lastfiles, "lastfiles")["-l"](
          "compilation parameters to include before the Fuxedo libraries, "
          "after the input files") |
      clara::Opt(rmname, "rmname")["-r"]("resource manager name") |
      clara::Opt(outfile, "outfile")["-o"]("output file name");

  auto result = parser.parse(clara::Args(argc, argv));
  if (!result) {
    std::cerr << parser;
    return -1;
  }
  if (show_help) {
    std::cout << parser;
    return 1;
  }

  auto tuxdir = fux::util::getenv("TUXDIR", "");
  auto cc = fux::util::getenv("CC", "cc");
  auto cflags = fux::util::getenv("CFLAGS", "");
  auto lflags = fux::util::getenv("LFLAGS", "");

  std::vector<std::string> rmflags;
  if (!rmname.empty()) {
    // resolve the resource manager's link line from the RM file the
    // same way the platform's buildclient does: rmname:switch:lflags
    std::ifstream rm(tuxdir + "/udataobj/RM");
    std::string line;
    bool found = false;
    while (std::getline(rm, line)) {
      if (line.empty() || line[0] == '#') {
        continue;
      }
      auto sep1 = line.find(':');
      auto sep2 = line.find(':', sep1 == std::string::npos ? 0 : sep1 + 1);
      if (sep1 == std::string::npos || line.compare(0, sep1, rmname) != 0) {
        continue;
      }
      if (sep2 != std::string::npos) {
        rmflags.push_back(line.substr(sep2 + 1));
      }
      found = true;
      break;
    }
    if (!found) {
      std::cerr << "buildclient: unknown resource manager " << rmname
                << std::endl;
      return -1;
    }
  }

  std::vector<std::string> cmd;
  cmd.push_back(cc);
  // A C++ driver compiles .c inputs as C++ by default; pin each C
  // source to C without touching flags or .o members of -f lists. One
  // -x region spanning several sources loses symbol definitions on some
  // g++ builds, so every source gets its own -x c / -x none pair.
  auto prog = cc.substr(0, cc.find(' '));
  auto base = prog.substr(prog.find_last_of('/') + 1);
  bool cxx_driver = base.find("++") != std::string::npos;
  auto push_input = [&cmd, cxx_driver](const std::string &f) {
    if (cxx_driver && !f.empty() && f[0] != '-' && f.size() > 2 &&
        f.compare(f.size() - 2, 2, ".c") == 0) {
      cmd.push_back("-x");
      cmd.push_back("c");
      cmd.push_back(f);
      cmd.push_back("-x");
      cmd.push_back("none");
    } else {
      cmd.push_back(f);
    }
  };
  // CFLAGS goes before the inputs, like the platform: -x language
  // overrides and -L paths in it must apply to the files that follow
  if (!cflags.empty()) {
    cmd.push_back(cflags);
  }
  cmd.push_back(std::string("-I") + tuxdir + "/include");
  for (const auto &f : firstfiles) {
    push_input(f);
  }
  // user -l libraries resolve against the Fuxedo libraries, so they
  // come first, the way the platform's buildclient orders its link
  for (const auto &f : lastfiles) {
    push_input(f);
  }
  if (!lflags.empty()) {
    cmd.push_back(lflags);
  }
  cmd.push_back(std::string("-L") + tuxdir + "/lib");
#if defined(__sun)
  // Solaris ld.so searches neither the -L path nor /usr/local/lib at
  // runtime: record the library dir in the executable
  cmd.push_back(std::string("-Wl,-R") + tuxdir + "/lib");
#elif defined(__linux__)
  cmd.push_back(std::string("-Wl,-rpath,") + tuxdir + "/lib");
#endif
  cmd.push_back("-lfuxedo");
  cmd.push_back("-lpthread");
  // consumer link libraries configure recorded for this platform (the
  // shared C++ runtime, references a shared libfuxedo leaves open)
  std::string buildlibs_line;
  std::ifstream buildlibs(tuxdir + "/udataobj/buildlibs");
  while (std::getline(buildlibs, buildlibs_line)) {
    auto hash = buildlibs_line.find('#');
    if (hash != std::string::npos) {
      buildlibs_line.erase(hash);
    }
    std::istringstream toks(buildlibs_line);
    std::string tok;
    while (toks >> tok) {
      cmd.push_back(tok);
    }
  }
  cmd.insert(cmd.end(), rmflags.begin(), rmflags.end());
  cmd.push_back("-o");
  cmd.push_back(outfile.empty() ? "a.out" : outfile);

  auto command = join(cmd, " ");

  if (verbose) {
    std::cout << command << std::endl;
  }

  int rc = std::system(command.c_str());
  return WEXITSTATUS(rc);
}
