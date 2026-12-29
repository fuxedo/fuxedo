#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// buildclient/buildserver shared compile driver pieces

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "misc.h"

namespace fux {
namespace buildtool {

struct rminfo {
  std::string xaswitch;
  std::string lflags;
};

// the udataobj/RM file holds rmname:switch:lflags lines; the first
// entry for a name wins. lflags is everything after the second colon
// and may be empty; malformed lines are skipped
inline std::map<std::string, rminfo> parse_rm(const std::string &path) {
  std::map<std::string, rminfo> rms;
  std::ifstream fin(path);
  std::string line;
  while (getline(fin, line)) {
    if (line.empty() || line.at(0) == '#') {
      continue;
    }
    auto sep1 = line.find(':');
    if (sep1 == std::string::npos) {
      continue;
    }
    auto sep2 = line.find(':', sep1 + 1);
    rminfo info;
    info.xaswitch =
        sep2 == std::string::npos ? "" : line.substr(sep1 + 1, sep2 - sep1 - 1);
    info.lflags = sep2 == std::string::npos ? "" : line.substr(sep2 + 1);
    rms.insert(std::make_pair(line.substr(0, sep1), info));
  }
  return rms;
}

inline bool lookup_rm(const std::string &rmname, rminfo &out) {
  auto tuxdir = fux::util::getenv("TUXDIR", "");
  auto rms = parse_rm(tuxdir + "/udataobj/RM");
  auto it = rms.find(rmname);
  if (it == rms.end()) {
    return false;
  }
  out = it->second;
  return true;
}

// a C++ driver compiles .c inputs as C++ by default; each source gets
// its own -x c / -x none pair (one region spanning several sources
// loses symbol definitions on some g++ builds)
inline bool is_cxx_driver(const std::string &cc) {
  auto prog = cc.substr(0, cc.find(' '));
  auto base = prog.substr(prog.find_last_of('/') + 1);
  return base.find("++") != std::string::npos;
}

inline void push_input(std::vector<std::string> &cmd, bool cxx_driver,
                       const std::string &f) {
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
}

// consumer link libraries configure recorded for this platform (the
// shared C++ runtime, references a shared libfuxedo leaves open)
inline void append_buildlibs(std::vector<std::string> &cmd,
                             const std::string &tuxdir) {
  std::string line;
  std::ifstream buildlibs(tuxdir + "/udataobj/buildlibs");
  while (std::getline(buildlibs, line)) {
    auto hash = line.find('#');
    if (hash != std::string::npos) {
      line.erase(hash);
    }
    std::istringstream toks(line);
    std::string tok;
    while (toks >> tok) {
      cmd.push_back(tok);
    }
  }
}

}  // namespace buildtool
}  // namespace fux
