#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "config.h"

#include <cstring>
#include <string>

namespace fux::compat {

// Oracle Tuxedo generation this build emulates: 121 or 221. Selected at
// configure time with --with-tuxedo-compat=12.1|22.1 (default 12.1); one
// mode per build, never per process. Divergence points are pinned in
// the version-differences note.
inline constexpr int tux_version = FUXEDO_TUX_COMPAT;
inline constexpr bool is221 = tux_version == 221;

// APPDIR is a colon-separated search list on both stacks: exec resolves
// a server name in any component, but the process starts with the FIRST
// component as its working directory
inline std::string first_appdir(const char *appdir) {
  const char *colon = std::strchr(appdir, ':');
  return colon ? std::string(appdir, colon - appdir) : std::string(appdir);
}

}  // namespace fux::compat
