// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "misc.h"
#include "saltcfg.h"

// Loads a SALTCONFIG from a SALTDEPLOY XML file, the way wsloadcf
// does. The fuxedo SALTCONFIG is a small binary header plus the
// normalized deploy text, so wsunloadcf is a plain text extract and
// the gateway re-parses the same bytes it was given.

static int load(const std::string &text, const std::string &outfile,
                bool syntax_only) {
  fux::salt::saltconfig cfg;
  try {
    cfg = fux::salt::parse(text);
  } catch (const std::exception &e) {
    std::cerr << "wsloadcf: " << e.what() << std::endl;
    return 1;
  }

  if (syntax_only) {
    return 0;
  }

  try {
    fux::salt::save_file(cfg, outfile);
  } catch (const std::exception &e) {
    std::cerr << "wsloadcf: " << e.what() << std::endl;
    return 1;
  }
  return 0;
}

extern "C" int _wsloadcf_main(int argc, char *argv[]) {
  bool show_help = false;
  bool yes = false;
  bool syntax_only = false;
  std::string infile;

  auto parser =
      clara::Help(show_help) | clara::Opt(yes)["-y"]("answer Yes to all") |
      clara::Opt(syntax_only)["-n"](
          "syntax check only, do not write the SALTCONFIG") |
      clara::Arg(infile, "SALTDEPLOY_file")(
          "SALTDEPLOY file (or - for stdin)");
  std::vector<std::string> args;
  for (int i = 1; i < argc; i++) {
    if (std::string(argv[i]) == "-" && infile.empty()) {
      infile = "-";
      continue;
    }
    args.push_back(argv[i]);
  }
  std::vector<char *> argv2;
  argv2.push_back(argv[0]);
  for (auto &a : args) {
    argv2.push_back(const_cast<char *>(a.c_str()));
  }

  auto result = parser.parse(clara::Args(argv2.size(), argv2.data()));
  if (!result || show_help) {
    std::cerr << parser;
    return show_help ? 0 : 1;
  }

  std::string text;
  if (infile.empty() || infile == "-") {
    std::ostringstream ss;
    ss << std::cin.rdbuf();
    text = ss.str();
  } else {
    std::ifstream in(infile);
    if (!in) {
      std::cerr << "wsloadcf: cannot open " << infile << std::endl;
      return 1;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
  }

  auto outfile = fux::util::getenv("SALTCONFIG", "");
  if (outfile.empty()) {
    std::cerr << "wsloadcf: SALTCONFIG environment variable not set"
              << std::endl;
    return 1;
  }

  if (!syntax_only && !yes) {
    std::ifstream probe(outfile, std::ios::binary);
    if (probe.good()) {
      std::cout << "Overwrite SALTCONFIG file " << outfile << " [y, q]? ";
      std::cout.flush();
      std::string answer;
      if (!std::getline(std::cin, answer) ||
          (answer != "y" && answer != "Y")) {
        std::cout << "wsloadcf: program not reloaded" << std::endl;
        return 1;
      }
    }
  }

  return load(text, outfile, syntax_only);
}
