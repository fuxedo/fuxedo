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
#include "buildtool.h"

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

  // the $LFLAGS environment variable is read by neither buildclient
  // nor buildserver on the platform (pinned against 12.2.2 and 22.1
  // with a spy driver): the RM entry's recorded lflags are the only
  // user link flags, emitted once below
  std::vector<std::string> rmflags;
  if (!rmname.empty()) {
    // resolve the resource manager's link line from the RM file the
    // same way the platform's buildclient does: rmname:switch:lflags
    fux::buildtool::rminfo rm;
    if (!fux::buildtool::lookup_rm(rmname, rm)) {
      std::cerr << "buildclient: unknown resource manager " << rmname
                << std::endl;
      return -1;
    }
    rmflags.push_back(rm.lflags);
  }

  std::vector<std::string> cmd;
  cmd.push_back(cc);
  bool cxx_driver = fux::buildtool::is_cxx_driver(cc);
  // CFLAGS goes before the inputs, like the platform: -x language
  // overrides and -L paths in it must apply to the files that follow
  if (!cflags.empty()) {
    cmd.push_back(cflags);
  }
  cmd.push_back(std::string("-I") + tuxdir + "/include");
  for (const auto &f : firstfiles) {
    fux::buildtool::push_input(cmd, cxx_driver, f);
  }
  // user -l libraries resolve against the Fuxedo libraries, so they
  // come first, the way the platform's buildclient orders its link
  for (const auto &f : lastfiles) {
    fux::buildtool::push_input(cmd, cxx_driver, f);
  }
  cmd.push_back(std::string("-L") + tuxdir + "/lib");
  cmd.push_back("-lfuxedo");
  cmd.push_back("-lpthread");
  fux::buildtool::append_buildlibs(cmd, tuxdir);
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
