#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// dmloadcf/wsloadcf shared input plumbing

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "misc.h"

namespace fux {
namespace loadcf {

// reads the configuration text; an empty name or "-" means stdin.
// Returns false (message already printed) when the file cannot open.
inline bool read_input(const std::string &infile, const char *tool,
                       std::string &text) {
  std::ostringstream ss;
  if (infile.empty() || infile == "-") {
    ss << std::cin.rdbuf();
    text = ss.str();
    return true;
  }
  std::ifstream in(infile);
  if (!in) {
    std::cerr << tool << ": cannot open " << infile << std::endl;
    return false;
  }
  ss << in.rdbuf();
  text = ss.str();
  return true;
}

// the target file comes from the tool's environment variable
inline bool require_env(const char *env, const char *tool,
                        std::string &outfile) {
  outfile = fux::util::getenv(env, "");
  if (outfile.empty()) {
    std::cerr << tool << ": " << env << " environment variable not set"
              << std::endl;
    return false;
  }
  return true;
}

}  // namespace loadcf
}  // namespace fux
