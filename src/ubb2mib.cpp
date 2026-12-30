// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <cstdlib>
#include <functional>  //std::hash
#include <iostream>

#include <fml.h>
#include <fml32.h>
#include <userlog.h>

#include "fux.h"
#include "mib.h"
#include "ubb.h"
#include "misc.h"
#include "routing.h"
#include "ubbreader.h"
#include "view32.h"

template <typename T>
static long checked_get(T &dict, const std::string &key, long min, long max) {
  if (dict.find(key) == dict.end()) {
    throw std::out_of_range(key + " required");
  }
  auto value = std::stol(dict[key]);
  if (value < min || value > max) {
    throw std::out_of_range(key + " out of range");
  }
  return value;
}

template <typename T>
static long checked_get(T &dict, const std::string &key, long min, long max,
                        long defvalue) {
  if (dict.find(key) == dict.end()) {
    return defvalue;
  }
  auto value = std::stol(dict[key]);
  if (value < min || value > max) {
    throw std::out_of_range(key + " out of range");
  }
  return value;
}

void ubb2mib(ubbconfig &u, mib &m) {
  if (u.machines.size() != 1) {
    throw std::logic_error("Exactly one MACHINE entry supported");
  }
  auto &mach = u.machines[0];
  if (mach.second.at("TUXCONFIG") != std::getenv("TUXCONFIG")) {
    throw std::logic_error(
        "TUXCONFIG in configuration file and environment do not match");
  }

  srand(time(nullptr));
  m->host = std::hash<std::string>()(mach.first);
  m->counter = rand();

  checked_copy(mach.first, m.mach().address);
  checked_copy(mach.second.at("LMID"), m.mach().lmid);
  checked_copy(mach.second.at("TUXCONFIG"), m.mach().tuxconfig);
  checked_copy(mach.second.at("TUXDIR"), m.mach().tuxdir);
  checked_copy(mach.second.at("APPDIR"), m.mach().appdir);
  checked_copy(mach.second["ULOGPFX"], m.mach().ulogpfx);
  checked_copy(mach.second["TLOGDEVICE"], m.mach().tlogdevice);
  checked_copy(mach.second["ENVFILE"], m.mach().envfile);

  m.mach().blocktime = ubb_blocktime_ms(u.resources);
  auto scan = ubb_scanunit_of(u.resources);
  m.mach().scanunit_ms = scan.ms;
  m.mach().scanunit_ms_units = scan.is_ms ? 1 : 0;
  m.mach().maxwsclients = std::stol(mach.second["MAXWSCLIENTS"].empty()
                                        ? "0"
                                        : mach.second["MAXWSCLIENTS"]);

  auto &domain = m.domain();
  domain.ipckey = m.cfg().ipckey;
  // MAXTRANTIME caps every transaction timeout (unset = no cap); an
  // explicit value must be positive, pinned on 12.2.2 (tmloadcf
  // rejects 0)
  domain.trantime =
      checked_get(u.resources, "MAXTRANTIME", 1, 2147483647, 0);
  domain.maxservers = m.cfg().maxservers;
  domain.maxservices = m.cfg().maxservices;
  domain.maxqueues = m.cfg().maxqueues;
  domain.maxgroups = m.cfg().maxgroups;
  domain.maxaccessers = m.cfg().maxaccessers;

  std::map<std::string, uint16_t> group_ids;
  auto groups = m.groups();
  auto servers = m.servers();
  auto services = m.services();

  fux::fml32buf in, out;

  {
    //    in.reinit();
    //    tpadmcall(in.ptr(), out.ptrptr(), TPNOFLAGS);
    auto &server = servers.at(
        m.make_server(0, 0, "BBL", "-A", std::to_string(m.cfg().ipckey)));
    server.autostart = true;
  }

  // the platform sizes the bulletin board for MAXSERVERS instances
  // (BBL and the TMS servers take slots too); entries past the limit
  // are dropped from the tail with a warning, load keeps going
  bool servers_full = false;
  long dropped_total = 0;
  size_t dropped_recorded = 0;
  auto servers_warn = [&]() {
    if (!servers_full) {
      servers_full = true;
      std::cerr << "tmloadcf: WARNING: MAXSERVERS=" << m.cfg().maxservers
                << " leaves no room for every configured server; the"
                << " remaining entries were dropped" << std::endl;
      userlog("MAXSERVERS=%d too small, remaining server entries dropped",
              m.cfg().maxservers);
    }
  };
  // remembered for tmboot's per-server failure report, the platform's
  // shape: only the first few names fit
  auto drop_entry = [&](const std::string &name, const std::string &clopt,
                        long count) {
    dropped_total += count;
    if (dropped_recorded < 8) {
      auto &slot = m->dropped[dropped_recorded++];
      checked_copy(name, slot.name);
      checked_copy(clopt, slot.clopt);
    }
  };
  for (auto &grpconf : u.groups) {
    auto grpno = checked_get(grpconf.second, "GRPNO", 1, 30000);

    groups.at(m.make_group(grpno, grpconf.first, grpconf.second["OPENINFO"],
                           grpconf.second["CLOSEINFO"],
                           grpconf.second["TMSNAME"]));
    group_ids[grpconf.first] = grpno;
    if (grpconf.second["TMSNAME"].empty()) {
      continue;
    }

    auto tmscount = checked_get(grpconf.second, "TMSCOUNT", 1, 100, 3);
    for (auto n = 0; n < tmscount; n++) {
      if (servers.length() >= m.cfg().maxservers) {
        servers_warn();
        drop_entry(grpconf.second["TMSNAME"], "-A", tmscount - n);
        break;
      }
      // the group's TMS servers share one queue named <group>_TMS,
      // the platform's naming (visible through psr and the MIB)
      auto &server = servers.at(m.make_server(
          30001 + n, grpno, grpconf.second["TMSNAME"], "-A",
          grpconf.first + "_TMS"));
      server.autostart = true;
    }
  }

  for (auto &srvconf : u.servers) {
    auto basesrvid = checked_get(srvconf.second, "SRVID", 1, 30000);
    auto min = checked_get(srvconf.second, "MIN", 1, 1000, 1);
    // MAX defaults to MIN, like the platform: MIN=2 alone boots two
    auto max = checked_get(srvconf.second, "MAX", 1, 1000, min);
    if (max < min) {
      throw std::out_of_range("MAX must not be less than MIN");
    }
    if (servers_full) {
      drop_entry(srvconf.first, srvconf.second["CLOPT"], max);
      continue;
    }
    auto minthreads =
        checked_get(srvconf.second, "MINDISPATCHTHREADS", 1, 1000, 1);
    auto maxthreads =
        checked_get(srvconf.second, "MAXDISPATCHTHREADS", 1, 1000, 1);
    auto grpno = group_ids.at(srvconf.second.at("SRVGRP"));
    for (auto n = 0; n < max; n++) {
      if (servers.length() >= m.cfg().maxservers) {
        servers_warn();
        drop_entry(srvconf.first, srvconf.second["CLOPT"], max - n);
        break;
      }
      auto srvid = basesrvid + n;
      auto rqaddr = srvconf.second["RQADDR"];
      if (rqaddr.empty()) {
        char rq[24];
        snprintf(rq, sizeof rq, "%05d.%05ld", grpno, srvid);
        rqaddr = rq;
      }

      auto &server = servers.at(m.make_server(srvid, grpno, srvconf.first,
                                              srvconf.second["CLOPT"], rqaddr));
      server.autostart = n < min;
      server.mindispatchthreads = minthreads;
      server.maxdispatchthreads = maxthreads;
      server.threadstacksize =
          checked_get(srvconf.second, "THREADSTACKSIZE", 0, 1u << 30, 0);
      server.replyq = srvconf.second["REPLYQ"] != "N";
      server.secondaryrq = srvconf.second["SECONDARYRQ"] == "Y";
      server.grace = checked_get(srvconf.second, "GRACE", 0, 86400, 86400);
      server.maxgen = checked_get(srvconf.second, "MAXGEN", 1, 1000, 1);
      server.restart = srvconf.second["RESTART"] == "Y";
      server.sequence = checked_get(srvconf.second, "SEQUENCE", 1, 9999, 0);
      checked_copy(srvconf.second["DEPENDSON"], server.dependson);
    }
  }

  // RESOURCES-level TRANTIME (default 30) applies to every service;
  // a SERVICES-level TRANTIME overrides it for that service
  long res_trantime =
      checked_get(u.resources, "TRANTIME", 0, 2147483647, 30);
  long res_svctimeout =
      checked_get(u.resources, "SVCTIMEOUT", 0, 2147483647, 0);
  m->dropped_count = static_cast<uint32_t>(dropped_total);

  bool services_full = false;
  for (auto &svcconf : u.services) {
    if (services.length() >= m.cfg().maxservices) {
      if (!services_full) {
        services_full = true;
        std::cerr << "tmloadcf: WARNING: MAXSERVICES=" << m.cfg().maxservices
                  << " leaves no room for every configured service; the"
                  << " remaining entries were dropped" << std::endl;
        userlog("MAXSERVICES=%d too small, remaining service entries dropped",
                m.cfg().maxservices);
      }
      break;
    }
    auto service = m.make_service(svcconf.first);
    auto conv = svcconf.second.find("BUFTYPECONV");
    if (conv != svcconf.second.end() && conv->second != "NOCONVERT") {
      checked_copy(conv->second, services.at(service).buftypeconv);
    }
    auto autotran = svcconf.second.find("AUTOTRAN");
    if (autotran != svcconf.second.end()) {
      checked_copy(autotran->second == "Y" ? "Y" : "N",
                   services.at(service).autotran);
    }
    services.at(service).trantime = checked_get(svcconf.second, "TRANTIME",
                                                0, 2147483647, res_trantime);
    services.at(service).conv = svcconf.second["CONV"] == "Y";
    auto rtname = svcconf.second.find("ROUTING");
    if (rtname != svcconf.second.end()) {
      checked_copy(rtname->second, services.at(service).routingname);
    }
    // a configured service is live in the T_SERVICE view whether or
    // not any server advertises it yet (the platform lists IDLESRVC
    // style entries with state ACT)
    auto &svc = services.at(service);
    svc.state = state_t::ACTive;
    svc.configured = true;
    svc.svctimeout = checked_get(svcconf.second, "SVCTIMEOUT", 0,
                                 2147483647, res_svctimeout);
    svc.load = checked_get(svcconf.second, "LOAD", 1, 100, 50);
    svc.prio = checked_get(svcconf.second, "PRIO", 1, 100, 50);
    svc.blocktime = checked_get(svcconf.second, "BLOCKTIME", 0, 2147483647, 0);
    auto buftype = svcconf.second.find("BUFTYPE");
    if (buftype != svcconf.second.end()) {
      checked_copy(buftype->second, svc.buftype);
    }
  }

  auto routings = m.routings();
  for (auto &rtconf : u.routing) {
    if (routings->len >= maxrouting) {
      throw std::logic_error("Too many *ROUTING entries, maximum " +
                             std::to_string(maxrouting));
    }
    routing_entry entry = {};
    checked_copy(rtconf.first, entry.name);
    checked_copy(rtconf.second["FIELD"], entry.field);
    checked_copy(rtconf.second["BUFTYPE"], entry.buftype);
    checked_copy(rtconf.second["RANGES"], entry.ranges);
    if (entry.field[0] == '\0' || entry.buftype[0] == '\0' ||
        entry.ranges[0] == '\0') {
      throw std::logic_error("ROUTING entry " + rtconf.first +
                             " requires FIELD, BUFTYPE and RANGES");
    }
    try {
      fux::routing::parse_ranges(entry.ranges);
    } catch (const std::runtime_error &) {
      throw std::logic_error("ROUTING entry " + rtconf.first +
                             " contains an invalid RANGES value");
    }
    // resolve the routing field now (the way the platform resolves it in
    // the bulletin board at boot) so clients evaluate routing by id or
    // struct offset
    if (strncmp(entry.buftype, "VIEW", 4) == 0) {
      const char *vname = entry.buftype[4] == ':' ? entry.buftype + 5 : "";
      auto view = fux::view::get16(vname);
      if (view == nullptr) {
        throw std::logic_error("Cannot map VIEW buftype " +
                               std::string(entry.buftype) +
                               " for criteria " + rtconf.first);
      }
      bool found = false;
      for (auto &m : view->members) {
        if (m.cname == entry.field) {
          entry.view_off = m.off;
          entry.fldtype = m.type;
          entry.fieldid = m.fldid;
          found = true;
          break;
        }
      }
      if (!found) {
        throw std::logic_error("Cannot map view field " +
                               std::string(entry.field) +
                               " for criteria " + rtconf.first);
      }
    } else {
      // fielded criteria resolve in the buffer's own flavor: the 16-bit
      // tables for BUFTYPE="FML", the 32-bit ones otherwise
      if (strcmp(entry.buftype, "FML") == 0) {
        auto fieldid = Fldid(entry.field);
        if (fieldid == BADFLDID) {
          throw std::logic_error("Cannot map field name " +
                                 std::string(entry.field) +
                                 " to field identifier for criteria " +
                                 rtconf.first);
        }
        entry.fieldid = fieldid;
        entry.fldtype = Fldtype(fieldid);
      } else {
        auto fieldid = Fldid32(entry.field);
        if (fieldid == BADFLDID) {
          throw std::logic_error("Cannot map field name " +
                                 std::string(entry.field) +
                                 " to field identifier for criteria " +
                                 rtconf.first);
        }
        entry.fieldid = fieldid;
        entry.fldtype = Fldtype32(fieldid);
      }
    }
    auto &slot = routings.at(routings->len);
    slot = entry;
    routings->len++;
  }
}
