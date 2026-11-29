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

// Effective blocking timeout in milliseconds. The platform treats
// BLOCKTIME as a multiplier of SCANUNIT; defaults: SCANUNIT is 10s,
// and an unset BLOCKTIME makes the product 60s with second units (6
// units with millisecond units).
inline long ubb_blocktime_ms(const ubb_params &resources) {
  std::string scanunit;
  auto su = resources.find("SCANUNIT");
  if (su != resources.end()) {
    scanunit = su->second;
  }
  std::transform(scanunit.begin(), scanunit.end(), scanunit.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  long scan_ms = 10000;
  bool ms_units = false;
  if (!scanunit.empty()) {
    if (scanunit.size() > 2 &&
        scanunit.compare(scanunit.size() - 2, 2, "ms") == 0) {
      ms_units = true;
      scan_ms = std::stol(scanunit.substr(0, scanunit.size() - 2));
    } else {
      scan_ms = std::stol(scanunit) * 1000;
    }
  }
  auto bt = resources.find("BLOCKTIME");
  if (bt == resources.end() || bt->second.empty()) {
    return ms_units ? 6 * scan_ms : 60000;
  }
  return std::stol(bt->second) * scan_ms;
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
