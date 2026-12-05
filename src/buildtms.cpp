// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <iostream>
#include <string>

#include <unistd.h>

extern "C" int _buildtms_main(int argc, char *argv[]) {
  bool show_help = false;
  bool verbose = false;

  std::string outfile;
  std::string rmname;
  std::string noop_envlabel;

  auto parser =
      clara::Help(show_help) |
      clara::Opt(verbose)["-v"]("write compilation command to stdout") |
      clara::Opt(rmname, "rmname")["-r"]("resource manager name") |
      clara::Opt(noop_envlabel, "envlabel")["-E"](
          "environment label (accepted for compatibility; ignored)") |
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

  char command[4 * 1024];
  snprintf(command, sizeof(command),
           "$TUXDIR/bin/buildserver -r \"%s\" -o \"%s\" -s .TM:TM%s",
           rmname.c_str(), outfile.c_str(), verbose ? " -v" : "");
  if (verbose) {
    std::cout << command << std::endl;
  }

  int rc = std::system(command);
  return WEXITSTATUS(rc);
}
