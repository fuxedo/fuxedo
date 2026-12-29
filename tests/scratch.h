#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// pid-suffixed scratch-directory fixture for the impl tests. Kept
// apart from misc.h on purpose: this header pulls in src/fs.h (and
// through it the configure results), and the install-tests/unit suite
// compiles misc.h includers in ways where that leak flips
// FUXEDO_TUX_COMPAT mid-file

#include <string>
#include <unistd.h>

#include "../src/fs.h"

namespace fuxtest {

// pid-suffixed scratch directory under the build tree's tmp/, created
// empty and removed on scope exit
struct [[maybe_unused]] scratch_dir {
  fs::path dir;
  explicit scratch_dir(const std::string &name) {
    dir = fs::absolute("tmp/" + name + "-" + std::to_string(getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
  }
  ~scratch_dir() { fs::remove_all(dir); }
};

}  // namespace fuxtest
