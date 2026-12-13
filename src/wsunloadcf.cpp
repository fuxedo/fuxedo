// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "misc.h"
#include "saltcfg.h"

// Prints the SALTDEPLOY text embedded in a SALTCONFIG file, the way
// wsunloadcf does.

extern "C" int _wsunloadcf_main(int argc, char *argv[]) {
  bool show_help = false;
  (void)clara::Help(show_help);

  if (argc > 1 && std::string(argv[1]) == "-h") {
    std::cout << "usage: wsunloadcf" << std::endl;
    return 0;
  }

  auto infile = fux::util::getenv("SALTCONFIG", "");
  if (infile.empty()) {
    std::cerr << "wsunloadcf: SALTCONFIG environment variable not set"
              << std::endl;
    return 1;
  }

  try {
    std::cout << fux::salt::emit(fux::salt::load_file(infile));
  } catch (const std::exception &e) {
    std::cerr << "wsunloadcf: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}
