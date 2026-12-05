// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <cstdlib>
#include <iostream>
#include <string>

#include "compat.h"
#include "mib.h"

static std::string input(const std::string &prompt) {
  std::cout << prompt << std::flush;
  std::string in;
  std::getline(std::cin, in);
  return in;
}

static void print(std::vector<int> &q, std::vector<int> &m,
                  std::vector<int> &s) {
  std::cout << "The following IPC resources were found:" << std::endl;
  std::cout << std::endl;
  std::cout << "Message Queues:" << std::endl;
  for (int i : q) {
    std::cout << "        " << i << std::endl;
  }
  std::cout << std::endl;
  std::cout << "Shared Memory:" << std::endl;
  for (int i : m) {
    std::cout << "        " << i << std::endl;
  }
  std::cout << std::endl;
  std::cout << "Semaphores:" << std::endl;
  for (int i : s) {
    std::cout << "        " << i << std::endl;
  }
  std::cout << std::endl;
}

extern "C" int _tmipcrm_main(int argc, char *argv[]) {
  bool show_help = false;
  bool yes = false;
  bool report_only = false;
  std::string tuxconfig_file;

  bool verbose = false;  // the resource listing is always printed
  bool help2 = false;

  auto parser = clara::Help(show_help) |
                clara::Opt(yes)["-y"]("answer Yes to all questions") |
                clara::Opt(report_only)["-n"]("report only, do not remove") |
                clara::Opt(verbose)["-v"](
                    "verbose output (the resource listing is always "
                    "printed)") |
                clara::Opt(help2)["-?"]("show usage") |
                clara::Arg(tuxconfig_file, "TUXCONFIG_file")(
                    "TUXCONFIG file (overrides environment)");

  auto result = parser.parse(clara::Args(argc, argv));
  if (!result) {
    std::cerr << parser;
    return 1;
  }
  if (show_help || help2) {
    std::cout << parser;
    return 0;
  }

  try {
    if (!tuxconfig_file.empty()) {
      setenv("TUXCONFIG", tuxconfig_file.c_str(), 1);
    }
    fux::cfg::tables tables;
    getconfig(&tables);

    if (fux::compat::is221 &&
        mib::check_node(tables.dom.ipckey) != node_state::running) {
      // 22.x refuses to run without an attached bulletin board, even for
      // report-only; 12.x works offline
      std::cerr << "tmipcrm: cannot attach to the bulletin board"
                << std::endl;
      return 1;
    }

    mib mib(tables.dom);
    std::cout << "Looking for IPC resources in TUXCONFIG file "
              << std::getenv("TUXCONFIG") << std::endl;
    std::vector<int> q, m, s;
    mib.collect(q, m, s);

    if (q.empty() && m.empty() && s.empty()) {
      return 0;
    }

    print(q, m, s);

    if (report_only) {
      return 0;
    }
    if (yes) {
      mib.remove(q, m, s);
    } else {
      while (true) {
        std::string in = input("Remove IPC resources (y/n)?: ");
        if (in.size() == 1) {
          if (in[0] == 'y') {
            mib.remove(q, m, s);
            break;
          } else if (in[0] == 'n') {
            break;
          }
        }
      }
    }
  } catch (const std::exception &e) {
    std::cerr << "tmipcrm: " << e.what() << std::endl;
    return 1;
  }

  return 0;
}
