// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <cstdlib>
#include <iostream>
#include <string>

#include "mib.h"

extern "C" int _fux_main(int argc, char *argv[]) {
  bool show_help = false;
  std::string file;

  auto parser = clara::Help(show_help) |
                clara::Arg(file, "tuxconfig")("configuration file to load");

  auto result = parser.parse(clara::Args(argc, argv));
  if (show_help) {
    std::cout << parser;
    return 0;
  }
  if (!result || result.value().type() != clara::ParseResultType::Matched) {
    std::cerr << parser;
    return -1;
  }

  try {
    fux::cfg::tables tables;
    getconfig(&tables);
    mib m(tables.dom);
  } catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return -1;
  }

  return 0;
}
