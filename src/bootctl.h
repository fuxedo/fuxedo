#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// tmboot/tmshutdown shared selection helpers

#include <cstring>
#include <iostream>
#include <string>

#include "mib.h"

namespace fux {
namespace bootctl {

struct group_filters {
  size_t grpfilter = ::mib::badoff;
  size_t tmsgrpfilter = ::mib::badoff;
};

// resolves the -g/-T group names against the configuration; an unknown
// group prints the platform's message and returns false
inline bool resolve_groups(::mib &m, const std::string &grpname,
                           const std::string &tmsgrpname,
                           group_filters &out) {
  if (!grpname.empty()) {
    out.grpfilter = m.group_index(grpname);
    if (out.grpfilter == ::mib::badoff) {
      std::cerr << "group " << grpname << " not found" << std::endl;
      return false;
    }
  }
  if (!tmsgrpname.empty()) {
    out.tmsgrpfilter = m.group_index(tmsgrpname);
    if (out.tmsgrpfilter == ::mib::badoff) {
      std::cerr << "group " << tmsgrpname << " not found" << std::endl;
      return false;
    }
  }
  return true;
}

inline bool is_admin(::server &s) {
  return std::strcmp(s.servername, "BBL") == 0 ||
         std::strcmp(s.servername, "GWADM") == 0 ||
         std::strcmp(s.servername, "DMADM") == 0;
}

// transaction manager servers are TMS or TMS_<name>; a plain TMS*
// prefix would also catch the event servers (TMUSREVT/TMSYSEVT)
inline bool is_tms(::server &s) {
  return std::strcmp(s.servername, "TMS") == 0 ||
         std::strncmp(s.servername, "TMS_", 4) == 0;
}

}  // namespace bootctl
}  // namespace fux
