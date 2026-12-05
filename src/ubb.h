#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

typedef std::map<std::string, std::string> ubb_params;
typedef std::pair<std::string, ubb_params> ubb_line;
typedef std::vector<ubb_line> ubb_section;

// SCANUNIT as milliseconds plus its unit flavor; defaults to 10s.
// The unit flavor matters beyond arithmetic: tpsblktime() rejects a
// TPBLK_MILLISECOND set unless SCANUNIT is in milliseconds (pinned on
// Oracle 12.2.2 and 22.1.1).
struct ubb_scanunit {
  long ms = 10000;
  bool is_ms = false;
};

inline ubb_scanunit ubb_scanunit_of(const ubb_params &resources) {
  ubb_scanunit r;
  auto su = resources.find("SCANUNIT");
  if (su == resources.end() || su->second.empty()) {
    return r;
  }
  std::string scanunit = su->second;
  std::transform(scanunit.begin(), scanunit.end(), scanunit.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  if (scanunit.size() > 2 &&
      scanunit.compare(scanunit.size() - 2, 2, "ms") == 0) {
    r.is_ms = true;
    r.ms = std::stol(scanunit.substr(0, scanunit.size() - 2));
  } else {
    r.ms = std::stol(scanunit) * 1000;
  }
  return r;
}

// Effective blocking timeout in milliseconds. The platform treats
// BLOCKTIME as a multiplier of SCANUNIT; defaults: SCANUNIT is 10s,
// and an unset BLOCKTIME makes the product 60s with second units (6
// units with millisecond units).
inline long ubb_blocktime_ms(const ubb_params &resources) {
  auto scan = ubb_scanunit_of(resources);
  auto bt = resources.find("BLOCKTIME");
  if (bt == resources.end() || bt->second.empty()) {
    return scan.is_ms ? 6 * scan.ms : 60000;
  }
  return std::stol(bt->second) * scan.ms;
}

struct ubbconfig {
  ubb_params resources;
  ubb_section machines;
  ubb_section groups;
  ubb_section servers;
  ubb_section services;
  ubb_section routing;

  ubbconfig()
      : resources{
            {"MAXACCESSERS", "50"},
            {"MAXSERVERS", "50"},
            {"MAXSERVICES", "100"},

        } {}
};

// "Binary" version of ubbconfig: fixed header followed by the text
// version.
struct tuxconfig {
  char magic[8];  // "FUXCFG01"
  uint32_t hdr_size;
  uint32_t version;  // 1
  uint32_t text_off;
  uint64_t text_size;
  uint32_t ipckey;
  uint32_t flags;  // bit0: populated by tmloadcf
  uint64_t revision;
};

constexpr char TUXCONFIG_MAGIC[8] = {'F', 'U', 'X', 'C', 'F', 'G', '0', '1'};
constexpr uint32_t TUXCONFIG_VERSION = 1;
constexpr uint32_t TUXCONFIG_FLAG_LOADED = 0x1;

struct mib;
void ubb2mib(ubbconfig &u, mib &m);
