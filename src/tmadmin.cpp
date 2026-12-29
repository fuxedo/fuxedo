// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <pwd.h>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "fs.h"

#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fstream>
#include <unistd.h>

#include <tpadm.h>
#include <userlog.h>

#include "misc.h"
#include "fux.h"
#include "config.h"
#include "version.h"
#include "ipc.h"

#include "mib.h"
#include "events.h"
#include "tlog.h"
#include "trx.h"

static void do_help() {
  std::cout << "help (h) [{command | all}]" << std::endl;
  std::cout << "printservice (psc) [service]" << std::endl;
  std::cout << "chgserver -g grpname -i srvid MAXGEN=n GRACE=n RESTART=y|n"
            << std::endl;
  std::cout << "default [options]" << std::endl;
  std::cout << "echo [on|off]" << std::endl;
  std::cout << "verbose [on|off]" << std::endl;
  std::cout << "lidl" << std::endl;
  std::cout << "dsdl -y" << std::endl;
  std::cout << "indl -y" << std::endl;
  std::cout << "dslog -y" << std::endl;
  std::cout << "inlog -y" << std::endl;
  std::cout << "committrans -y tranindex" << std::endl;
  std::cout << "aborttrans -y tranindex" << std::endl;
  std::cout << "printtrans (pt)" << std::endl;
  std::cout << "printevents" << std::endl;
  std::cout << "printqueue (pq) [qaddress]" << std::endl;
  std::cout << "printgroup (pg)" << std::endl;
  std::cout << "printclient (pclt)" << std::endl;
  std::cout << "printroute (prt)" << std::endl;
  std::cout << "printrm" << std::endl;
  std::cout << "printnet" << std::endl;
  std::cout << "printinterface" << std::endl;
  std::cout << "printserver (psr) [-m machine] [-g groupname [-R rmid]] [-i "
               "srvid] [-q qaddress]"
            << std::endl;
  std::cout << "changetrace [-m machine] [-g groupname] [-i srvid] "
               "[tracelevel | off]"
            << std::endl;
  std::cout << "advertise (adv) [-g groupname] [-i srvid] service"
            << std::endl;
  std::cout << "unadvertise (unadv) [-g groupname] [-i srvid] service"
            << std::endl;
  std::cout << "suspend [-g groupname] [-i srvid]" << std::endl;
  std::cout << "resume [-g groupname] [-i srvid]" << std::endl;
  std::cout << "printserver (psr) [-g groupname] [-i srvid]" << std::endl;
  std::cout << "crdl [-b blocks] -z device" << std::endl;
  std::cout << "crlog -m machine" << std::endl;
  std::cout << "bbparms" << std::endl;
  std::cout << "bbstats" << std::endl;
  std::cout << "bbclean" << std::endl;
  std::cout << "boot [tmboot options]" << std::endl;
  std::cout << "shutdown [tmshutdown options]" << std::endl;
  std::cout << "changepriority -g grpname -i srvid priority" << std::endl;
}

struct admin_defaults {
  std::string grpname;
  int srvid = -1;
  std::string machine;
  std::string usrname;
  std::string cltname;
  std::string qaddress;
  std::string service;
  uint64_t blocks = 100;
  uint64_t offset = 0;
  std::string device;
};
static admin_defaults g_defaults;
static bool g_echo = false;
static bool g_verbose = false;

static void set_default(std::string &target, const std::string &value) {
  target = value == "*" ? "" : value;
}

static std::string unquote(const std::string &s) {
  if (s.size() >= 2 && (s.front() == '"' || s.front() == '\'') &&
      s.back() == s.front()) {
    return s.substr(1, s.size() - 2);
  }
  return s;
}

// the platform's tmadmin lexer strips quotes before conversion:
// crdl -b "500" -z "/tmp/TLOG" works. reading a number straight from
// the stream chokes on the quote, fails the stream, and poisons every
// later option on the line (the -z read never happens)
static uint64_t read_u64(std::istringstream &in, uint64_t fallback) {
  std::string tok;
  if (!(in >> tok)) {
    return fallback;
  }
  tok = unquote(tok);
  try {
    return std::stoull(tok);
  } catch (...) {
    return fallback;
  }
}

static void do_default(const std::string &args) {
  std::istringstream in(args);
  std::string word;
  bool any = false;
  while (in >> word) {
    any = true;
    auto value = std::string();
    if (word == "-g") {
      in >> value;
      set_default(g_defaults.grpname, value);
    } else if (word == "-i") {
      in >> value;
      g_defaults.srvid = value == "*" ? -1 : std::stoi(value);
    } else if (word == "-m") {
      in >> value;
      set_default(g_defaults.machine, value);
    } else if (word == "-u") {
      in >> value;
      set_default(g_defaults.usrname, value);
    } else if (word == "-c") {
      in >> value;
      set_default(g_defaults.cltname, value);
    } else if (word == "-q") {
      in >> value;
      set_default(g_defaults.qaddress, value);
    } else if (word == "-s") {
      in >> value;
      set_default(g_defaults.service, value);
    } else if (word == "-b") {
      g_defaults.blocks = read_u64(in, g_defaults.blocks);
    } else if (word == "-o") {
      in >> g_defaults.offset;
    } else if (word == "-z") {
      in >> value;
      set_default(g_defaults.device, value);
    } else if (word == "-a" || word == "-I" || word == "-B" || word == "-r") {
      in >> value;
    } else {
      std::cerr << "default: unknown option " << word << std::endl;
    }
  }
  if (!any) {
    std::cout << "Group: " << (g_defaults.grpname.empty() ? "*" : g_defaults.grpname)
              << ", server id: " << g_defaults.srvid
              << ", machine: " << (g_defaults.machine.empty() ? "*" : g_defaults.machine)
              << ", queue: " << (g_defaults.qaddress.empty() ? "*" : g_defaults.qaddress)
              << ", service: " << (g_defaults.service.empty() ? "*" : g_defaults.service)
              << ", blocks: " << g_defaults.blocks
              << ", offset: " << g_defaults.offset
              << ", device: " << (g_defaults.device.empty() ? "*" : g_defaults.device)
              << std::endl;
  }
}

// Shared option parsing for the server-targeting commands.
struct target_opts {
  std::string grpname;
  int srvid = -1;
  std::vector<std::string> positional;
  std::vector<std::pair<std::string, std::string>> kv;
};

static target_opts parse_targets(const std::string &args) {
  target_opts t;
  std::istringstream in(args);
  std::string word;
  while (in >> word) {
    if (word == "-g") {
      in >> t.grpname;
    } else if (word == "-i") {
      in >> t.srvid;
    } else if (word == "-m") {
      std::string m;
      in >> m;  // accepted for changetrace compatibility, ignored here
    } else {
      auto eq = word.find('=');
      if (eq != std::string::npos) {
        t.kv.emplace_back(word.substr(0, eq), word.substr(eq + 1));
      } else {
        t.positional.push_back(word);
      }
    }
  }
  return t;
}

// The bulletin board must be up and the BBL alive before any runtime
// mutation, the way the platform guards its admin path.
static mib &require_bb() {
  mib &m = getmib();
  auto bbl = m.find_server(0, 0);
  if (bbl == mib::badoff || !alive(m.servers().at(bbl).pid)) {
    throw std::runtime_error("bulletin board is not active");
  }
  return m;
}

static size_t find_target_server(mib &m, const target_opts &t) {
  size_t grpfilter = mib::badoff;
  if (!t.grpname.empty()) {
    grpfilter = m.group_index(t.grpname);
    if (grpfilter == mib::badoff) {
      throw std::runtime_error("group " + t.grpname + " not found");
    }
  }
  for (size_t i = 0; i < m.servers().length(); i++) {
    auto &s = m.servers().at(i);
    if (t.srvid != -1 && s.srvid != t.srvid) {
      continue;
    }
    if (t.srvid == -1 && s.grpno == 0) {
      continue;  // need an explicit target; never default to the BBL
    }
    if (grpfilter != mib::badoff && s.group_idx != grpfilter) {
      continue;
    }
    return i;
  }
  throw std::runtime_error("no such server");
}

static void do_advertise(const std::string &args, bool advertise) {
  target_opts t = parse_targets(args);
  if (t.positional.empty()) {
    std::cout << (advertise ? "adv" : "unadv") << ": service name required"
              << std::endl;
    return;
  }
  mib &m = require_bb();
  size_t srv = find_target_server(m, t);
  auto &server = m.servers().at(srv);
  if (server.state != state_t::ACTive || !alive(server.pid)) {
    std::cout << (advertise ? "adv" : "unadv")
              << ": server is not active" << std::endl;
    return;
  }
  size_t flipped =
      m.set_service_advertised(t.positional[0], srv, advertise);
  if (flipped == 0) {
    std::cout << (advertise ? "adv" : "unadv") << ": service "
              << t.positional[0] << " not known on this server" << std::endl;
    return;
  }
  userlog("%s %s on -g %s -i %d", advertise ? "adv" : "unadv",
          t.positional[0].c_str(), t.grpname.c_str(), server.srvid);
  std::cout << "\tService " << t.positional[0]
            << (advertise ? " advertised" : " unadvertised") << std::endl;
}

static void do_chgserver(const std::string &args) {
  target_opts t = parse_targets(args);
  if (t.grpname.empty() || t.srvid == -1) {
    std::cout << "chgserver: -g group and -i srvid are required"
              << std::endl;
    return;
  }
  mib &m = require_bb();
  size_t srv = find_target_server(m, t);
  auto &server = m.servers().at(srv);
  if (server.state != state_t::ACTive || !alive(server.pid)) {
    std::cout << "chgserver: server is not active" << std::endl;
    return;
  }
  bool changed = false;
  for (auto &kv : t.kv) {
    auto key = kv.first;
    std::transform(key.begin(), key.end(), key.begin(), ::toupper);
    try {
      if (key == "MAXGEN") {
        auto v = std::stoul(kv.second);
        if (v == 0 || v > 255) {
          std::cout << "chgserver: MAXGEN must be 1..255" << std::endl;
          continue;
        }
        server.maxgen = static_cast<uint16_t>(v);
      } else if (key == "GRACE") {
        server.grace = std::stol(kv.second);
      } else if (key == "RESTART") {
        auto v = kv.second;
        std::transform(v.begin(), v.end(), v.begin(), ::toupper);
        server.restart = (v == "Y" || v == "YES");
      } else {
        std::cout << "chgserver: unknown field " << kv.first
                  << " (MAXGEN, GRACE, RESTART)" << std::endl;
        continue;
      }
      changed = true;
      userlog("chgserver -g %s -i %d: %s=%s", t.grpname.c_str(),
              server.srvid, key.c_str(), kv.second.c_str());
      std::cout << "\t" << key << " = " << kv.second << std::endl;
    } catch (const std::exception &e) {
      std::cout << "chgserver: " << kv.first << ": " << e.what()
                << std::endl;
    }
  }
  (void)changed;
}

static void do_suspend(const std::string &args, bool suspend) {
  target_opts t = parse_targets(args);
  mib &m = require_bb();
  size_t srv = find_target_server(m, t);
  auto &server = m.servers().at(srv);
  if (server.state != state_t::ACTive || !alive(server.pid)) {
    std::cout << (suspend ? "suspend" : "resume") << ": no such server"
              << std::endl;
    return;
  }
  size_t flipped = m.set_server_advertisements_active(srv, !suspend);
  userlog("%s -g %s -i %d (%zu services)", suspend ? "suspend" : "resume",
          t.grpname.c_str(), server.srvid, flipped);
  std::cout << "\tServer Id = " << server.srvid << " Group Id = "
            << server.grpno << ":  " << (suspend ? "suspended" : "resumed")
            << std::endl;
}

// display columns clip overlong values; most mark the cut with '+',
// the Prog Name columns in printserver/printqueue truncate silently
static std::string clip(const std::string &s, size_t width, bool mark = true) {
  if (s.size() <= width) {
    return s;
  }
  if (!mark || width < 2) {
    return s.substr(0, width);
  }
  return s.substr(0, width - 1) + "+";
}

static std::string display_queue(std::string rqaddr,
                                 const std::string &grp = "") {
  if (rqaddr.size() >= 3 &&
      rqaddr.compare(rqaddr.size() - 3, 3, ".TM") == 0) {
    rqaddr = grp + "_TMS";
  }
  return rqaddr;
}

static void do_printserver() {
  auto &m = getmib();
  auto lock = m.data_lock();
  auto servers = m.servers();

  std::cout << "Prog Name      Queue Name  2ndQueue Name  Grp Name      ID "
               "RqDone Load Done Current Service"
            << std::endl;
  std::cout << "---------      ----------  ----------     --------      -- "
               "------ --------- ---------------"
            << std::endl;
  for (size_t i = 0; i < servers->len; i++) {
    auto &srv = servers[i];
    if (srv.state == state_t::INValid) {
      continue;
    }
    auto grpidx = m.find_group(srv.grpno);
    const char *grp = srv.srvid == 0 ? m.mach().lmid
                      : grpidx == mib::badoff ? ""
                                              : m.groups().at(grpidx).srvgrp;
    if ((!g_defaults.grpname.empty() && g_defaults.grpname != grp) ||
        (g_defaults.srvid != -1 && g_defaults.srvid != srv.srvid) ||
        (!g_defaults.qaddress.empty() &&
         g_defaults.qaddress != m.queues().at(srv.rqaddr).rqaddr)) {
      continue;
    }
    const char *current =
        srv.currservice[0] != '\0' ? srv.currservice : "(  IDLE )";
    std::string secondary;
    if (srv.secondaryrq) {
      secondary = "#S." + std::string(m.queues().at(srv.rqaddr).rqaddr);
    }
    std::cout << std::left << std::setw(14) << clip(srv.servername, 14, false)
              << " " << std::left << std::setw(11)
              << clip(display_queue(m.queues().at(srv.rqaddr).rqaddr, grp), 11) << " "
              << std::left << std::setw(14) << clip(secondary, 14, false)
              << " " << std::left << std::setw(10) << clip(grp, 10) << " "
              << std::right << std::setw(5) << (long)srv.srvid << " "
              << std::right << std::setw(6) << srv.numreq << " "
              << std::right << std::setw(9) << srv.numload << " "
              << clip(current, 15) << std::endl;
  }
}

static void do_printgroup() {
  auto &m = getmib();
  auto lock = m.data_lock();
  auto groups = m.groups();

  std::cout << "\nServer group parameters:\n" << std::endl;
  bool first = true;
  for (size_t i = 0; i < groups->len; i++) {
    auto &grp = groups[i];
    if (grp.srvgrp[0] == '\0') {
      continue;
    }
    if (!first) {
      std::cout << std::endl;
    }
    first = false;
    std::cout << std::right << std::setw(27) << "Group Name" << ": "
              << grp.srvgrp << std::endl;
    std::cout << std::right << std::setw(27) << "Group Number" << ": "
              << grp.grpno << std::endl;
    if (grp.tmsname[0] != '\0') {
      std::cout << std::right << std::setw(27) << "Group Options" << ": RM"
                << std::endl;
    }
    std::cout << std::right << std::setw(27) << "Primary Machine" << ": "
              << m.mach().lmid << std::endl;
    std::cout << std::right << std::setw(27) << "Current Machine" << ": "
              << m.mach().lmid << std::endl;
  }
  std::cout << std::endl;
}

static void do_printrm() {
  fux::fml32buf in, out;
  in.put(TA_CLASS, 0, "T_GROUP");
  in.put(TA_OPERATION, 0, "GET");
  tpadmcall(in.ptr(), out.ptrptr(), 0);

  std::cout << "Group Name    ID    TMS Name          Open Info" << std::endl;
  std::cout << "----------    --    --------          ---------" << std::endl;
  for (FLDOCC32 oc = 0, max = out.get<long>(TA_OCCURS, 0); oc < max; oc++) {
    auto openinfo = out.get<std::string>(TA_OPENINFO, oc, "");
    if (openinfo.empty() || openinfo == "NONE") {
      continue;
    }
    std::cout << std::left << std::setw(13)
              << out.get<std::string>(TA_SRVGRP, oc) << " " << std::right
              << std::setw(4) << out.get<long>(TA_GRPNO, oc) << "  "
              << std::left << std::setw(17)
              << out.get<std::string>(TA_TMSNAME, oc, "") << " "
              << openinfo << std::endl;
  }
}

static void do_printclient() {
  auto &m = getmib();
  auto lock = m.data_lock();
  auto accessers = m.accessers();
  auto servers = m.servers();
  auto is_server_pid = [&](pid_t pid) {
    for (size_t j = 0; j < servers->len; j++) {
      if (servers[j].pid == pid) {
        return true;
      }
    }
    return false;
  };
  // the platform table; Time is h:mm:ss since connect, the Status and
  // per-client transaction tallies are not tracked per client
  std::cout << "     LMID         User Name       Client Name    Time    "
               "Status  Bgn/Cmmt/Abrt"
            << std::endl;
  std::cout << "--------------- --------------- --------------- -------- "
               "------- -------------"
            << std::endl;
  for (size_t i = 0; i < accessers->len; i++) {
    auto &acc = accessers[i];
    if (!acc.valid()) {
      continue;
    }
    if ((!g_defaults.usrname.empty() && g_defaults.usrname != acc.usrname) ||
        (!g_defaults.cltname.empty() && g_defaults.cltname != acc.cltname)) {
      continue;
    }
    // servers run on client slots internally, but the platform keeps
    // them out of pclt (pinned on 12.2.2)
    if (is_server_pid(acc.pid)) {
      continue;
    }
    auto secs = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::steady_clock::now() - acc.login)
                    .count();
    char since[32];
    snprintf(since, sizeof since, "%ld:%02ld:%02ld", secs / 3600,
             (secs / 60) % 60, secs % 60);
    std::cout << std::left << std::setw(16) << m.mach().lmid
              << std::setw(16) << acc.usrname << std::setw(17) << acc.cltname
              << std::setw(8) << since << std::setw(7) << "IDLE" << " "
              << "0/0/0" << std::endl;
  }
}

static void do_printroute() {
  auto &m = getmib();
  auto lock = m.data_lock();
  auto routings = m.routings();
  bool any = false;
  for (size_t i = 0; i < routings->len; i++) {
    if (routings[i].name[0] != '\0') {
      any = true;
      break;
    }
  }
  if (!any) {
    // the platform prints nothing at all when no routes exist
    return;
  }
  std::cout << "Routing Name Type     Field       Ranges" << std::endl;
  std::cout << "------------ ----     -----       ------" << std::endl;
  for (size_t i = 0; i < routings->len; i++) {
    auto &r = routings[i];
    if (r.name[0] == '\0') {
      continue;
    }
    std::cout << std::left << std::setw(12) << clip(r.name, 12) << " "
              << std::left << std::setw(8) << "SERVICE" << " "
              << std::left << std::setw(11) << clip(r.field, 11) << " "
              << r.ranges << std::endl;
  }
}

static void do_printnet() {
  // single-machine SHM domains have no network LMIDs; the platform
  // says so with a leading tab and nothing else
  std::cout << "\tNo network LMIDs available" << std::endl;
}

static void do_printinterface() {
  // no CORBA interfaces exist; the platform prints nothing at all
}

static void do_printservice(const std::string &args) {
  // the platform takes an optional -s filter: "psc -s PING"
  std::istringstream in_args(args);
  std::string opt, want;
  in_args >> opt;
  if (opt == "-s") {
    in_args >> want;
  } else {
    want = opt;
  }
  if (want.empty()) want = g_defaults.service;

  auto &m = getmib();
  auto lock = m.data_lock();
  auto ads = m.advertisements();
  auto services = m.services();
  auto servers = m.servers();

  std::cout << "Service Name Routine Name Prog Name  Grp Name  ID    "
               "Machine  # Done Status"
            << std::endl;
  std::cout << "------------ ------------ ---------  --------  --    "
               "-------  ------ ------"
            << std::endl;
  for (size_t i = 0; i < ads->len; i++) {
    auto &ad = ads.at(i);
    if (ad.state == state_t::INValid) {
      continue;
    }
    auto &service = services.at(ad.service);
    if (strncmp(service.servicename, ".TM", 3) == 0 &&
        strcmp(service.servicename, ".TM") != 0) {
      continue;
    }
    std::string svcname = service.servicename;
    std::string routine = ad.routine;
    if (svcname == ".TM") {
      svcname = routine = "TMS";
    } else if (auto colon = svcname.find(':'); colon != std::string::npos) {
      routine = svcname.substr(colon + 1);
      svcname.resize(colon);
    }
    if (!want.empty() && want != svcname) {
      continue;
    }
    auto &srv = servers.at(ad.server);
    auto grpidx = m.find_group(srv.grpno);
    const char *grp =
        grpidx == mib::badoff ? "" : m.groups().at(grpidx).srvgrp;
    // the platform's Status column speaks AVAIL/SUS, not the MIB's
    // ACT/INA: a suspended advertisement reads SUS either way
    const char *status =
        (ad.state == state_t::ACTive && !ad.suspended) ? "AVAIL" : "SUS";
    std::cout << std::left << std::setw(12)
              << clip(svcname, 12) << " " << std::left
              << std::setw(12) << clip(routine, 12) << " "
              << std::left << std::setw(9) << clip(srv.servername, 9, false)
              << "  " << std::left << std::setw(6) << clip(grp, 6) << " "
              << std::right << std::setw(5) << (long)srv.srvid << "     "
              << std::left << std::setw(7) << clip(m.mach().lmid, 7) << "      "
              << ad.numreq << " " << status
              << std::endl;
  }
}



static void do_crdl(const std::string &args) {
  std::istringstream in(args);
  std::string word, device = g_defaults.device;
  uint64_t blocks = g_defaults.blocks;
  while (in >> word) {
    if (word == "-b") {
      blocks = read_u64(in, blocks);
    } else if (word == "-z") {
      in >> device;
      device = unquote(device);
    } else if (word == "-o") {
      uint64_t ignored;
      in >> ignored;  // offset is emulated, kept for CLI compatibility
    }
  }
  if (device.empty()) {
    std::cout << "crdl: -z device is required" << std::endl;
    return;
  }
  fux::tlog::log::create(device, 0, blocks);
  std::cout << "Created transaction log " << device << " (" << blocks
            << " pages)" << std::endl;
}

static void do_crlog(const std::string &args) {
  std::istringstream in(args);
  std::string word, lmid;
  while (in >> word) {
    if (word == "-m") {
      in >> lmid;
      lmid = unquote(lmid);
    }
  }
  mib &m = getmib();
  if (!lmid.empty() && lmid != m.mach().lmid) {
    std::cout << "crlog: machine " << lmid << " not found" << std::endl;
    return;
  }
  std::string device = m.mach().tlogdevice;
  if (device.empty()) {
    std::cout << "crlog: TLOGDEVICE is not configured" << std::endl;
    return;
  }
  std::error_code ec;
  if (!fs::exists(device, ec)) {
    fux::tlog::log::create(device, 0, 100);
  }
  auto log = fux::tlog::log::open(device);
  std::cout << "TLOG " << device << " ready, " << log.size() << " pages"
            << std::endl;
}

static bool g_readonly = false;
static bool g_config = false;
// set when the session attaches with no live bulletin board: only the
// boot command set is exposed, the way the platform gates its boot
// mode (boot/shutdown, TLOG and device administration)
static bool g_bootmode = false;

static std::string configured_tlog_device() {
  if (!g_config) return getmib().mach().tlogdevice;
  fux::cfg::tables tables;
  getconfig(&tables);
  return tables.mach.tlogdevice;
}

static void do_lidl() {
  auto device = configured_tlog_device();
  if (device.empty()) {
    std::cout << "No transaction log device configured" << std::endl;
    return;
  }
  std::error_code ec;
  if (!fs::exists(fs::path(device) / ".tlog", ec)) {
    std::cout << "No transaction log present on " << device << std::endl;
    return;
  }
  auto log = fux::tlog::log::open(device);
  std::cout << "device 0:\n"
            << "        name: " << device << "\n"
            << "        start: 0\n"
            << "        size: " << log.size() << std::endl;
}

static void do_log_change(const std::string &args, bool destroy) {
  std::istringstream in(args);
  std::string word, device;
  bool yes = false;
  while (in >> word) {
    if (word == "-y" || word == "-yes") {
      yes = true;
    } else if (word == "-z") {
      in >> device;
    } else if (word == "-b") {
      in >> word;
    } else if (word == "-o") {
      in >> word;
    }
  }
  if (device.empty()) device = configured_tlog_device();
  if (!yes) {
    std::cout << "log change requires -y confirmation" << std::endl;
    return;
  }
  if (!g_config) {
    std::cout << "log change requires offline configuration mode (-c)"
              << std::endl;
    return;
  }
  if (device.empty()) {
    std::cout << "log change: -z device is required" << std::endl;
    return;
  }
  if (destroy) {
    std::error_code ec;
    fs::remove(fs::path(device) / ".tlog", ec);
    if (ec) {
      std::cout << "log change: " << ec.message() << std::endl;
      return;
    }
    std::cout << "Transaction log " << device << " removed" << std::endl;
    return;
  }
  uint64_t blocks = 100;
  std::error_code ec;
  if (fs::exists(fs::path(device) / ".tlog", ec)) {
    blocks = fux::tlog::log::open(device).size();
  }
  fux::tlog::log::create(device, 0, blocks);
  std::cout << "Transaction log " << device << " initialized (" << blocks
            << " pages)" << std::endl;
}

static bool refuse_readonly(const char *cmd) {
  if (g_readonly) {
    std::cout << cmd << ": not allowed in read-only mode" << std::endl;
    return true;
  }
  return false;
}

// changetrace: dye-trace level per server, stored in the bulletin board
// and honored by the dispatch loop (one ULOG line per call). Pinned on
// 12.2.2: the command lexer unquotes arguments ("10" is ten), a
// targeted change answers one line per server, a machine-wide change
// answers the machine line, and failures carry the platform's catalog
// codes on stderr.
static void changetrace_usage() {
  std::cerr << "changetrace (chtr) [-m machine] [-g groupname [-R rmid]] "
               "[-i srvid] [-s servicename] newspec"
            << std::endl;
}

static void do_changetrace(const std::string &args) {
  // shell-like tokenizing: the platform's lexer honors double quotes,
  // and tooling quotes every value ("10", "QGROUP1", "*:ulog:dye")
  std::vector<std::string> toks;
  {
    std::string cur;
    bool quoted = false;
    for (char c : args) {
      if (c == '"') {
        quoted = !quoted;
        continue;
      }
      if (isspace(static_cast<unsigned char>(c)) && !quoted) {
        if (!cur.empty()) {
          toks.push_back(cur);
          cur.clear();
        }
      } else {
        cur += c;
      }
    }
    if (!cur.empty()) {
      toks.push_back(cur);
    }
  }

  std::string machine, grpname, srvid_s, spec;
  bool duplicate = false;
  for (size_t i = 0; i < toks.size(); i++) {
    auto take = [&](std::string &out) {
      if (i + 1 < toks.size()) {
        out = toks[++i];
      }
    };
    if (toks[i] == "-m") {
      take(machine);
    } else if (toks[i] == "-g") {
      take(grpname);
    } else if (toks[i] == "-i") {
      take(srvid_s);
    } else if (toks[i] == "-s" || toks[i] == "-R") {
      std::string noop;
      take(noop);  // accepted for platform compatibility; not tracked
    } else {
      if (!spec.empty()) {
        duplicate = true;
      }
      spec = toks[i];
    }
  }
  int srvid = -1;
  if (!srvid_s.empty()) {
    try {
      size_t used = 0;
      srvid = std::stoi(srvid_s, &used);
      if (used != srvid_s.size()) {
        throw std::invalid_argument("trailing");
      }
    } catch (const std::exception &) {
      std::cerr << "TMADMIN_CAT:1198: ERROR: -i option: argument must be "
                   "numeric."
                << std::endl;
      std::cerr << "TMADMIN_CAT:112: ERROR: Invalid option." << std::endl;
      return;
    }
  }
  if (duplicate) {
    std::cerr << "TMADMIN_CAT:114: ERROR: Duplicate arguments."
              << std::endl;
    return;
  }
  if (spec.empty()) {
    std::cerr << "TMADMIN_CAT:145: ERROR: Syntax error on command line."
              << std::endl;
    changetrace_usage();
    return;
  }
  if (!machine.empty() && machine != "all") {
    mib &m = getmib();
    if (machine != m.mach().lmid) {
      std::cout << "changetrace: machine " << machine << " not found"
                << std::endl;
      return;
    }
  }
  const char *level = spec == "off" ? "" : spec.c_str();

  mib &m = getmib();
  auto bbl = m.find_server(0, 0);
  if (bbl == mib::badoff || !alive(m.servers().at(bbl).pid)) {
    std::cout << "changetrace: bulletin board is not active" << std::endl;
    return;
  }

  size_t grpfilter = mib::badoff;
  if (!grpname.empty()) {
    grpfilter = m.group_index(grpname);
    if (grpfilter == mib::badoff) {
      std::cerr << "TMADMIN_CAT:164: ERROR: Invalid server group name."
                << std::endl;
      return;
    }
  }

  bool targeted = srvid != -1 || grpfilter != mib::badoff;
  auto servers = m.servers();
  size_t changed = 0;
  for (size_t i = 0; i < servers.length(); i++) {
    auto &s = servers.at(i);
    if (s.pid == 0) {
      continue;
    }
    if (srvid != -1 && s.srvid != srvid) {
      continue;
    }
    if (grpfilter != mib::badoff && s.group_idx != grpfilter) {
      continue;
    }
    if (s.state != state_t::ACTive) {
      continue;
    }
    checked_copy(level, s.tracelvl);
    userlog("changetrace -g %s -i %d: trace level set to \"%s\"",
            grpname.empty() ? "-" : grpname.c_str(), s.srvid,
            level[0] == '\0' ? "off" : level);
    if (targeted) {
      std::cout << "Trace configuration of server " << s.srvid
                << " in group " << m.groups().at(s.group_idx).srvgrp
                << " changed" << std::endl;
    }
    changed++;
  }
  if (targeted && changed == 0) {
    std::cerr << "TMADMIN_CAT:145: ERROR: Syntax error on command line."
              << std::endl;
    changetrace_usage();
    return;
  }
  if (!targeted) {
    std::cout << "Trace configuration of clients and servers changed on "
                 "machine "
              << m.mach().lmid << std::endl;
  }
}

// Offline transaction-log inspection: reads the device named by the
// machine's TLOGDEVICE straight from TUXCONFIG, without attaching to a
// bulletin board.
static void do_dumptlog() {
  fux::cfg::tables tables;
  getconfig(&tables);
  if (tables.mach.tlogdevice.empty()) {
    std::cout << "no TLOGDEVICE configured for this machine" << std::endl;
    return;
  }
  try {
    auto log = fux::tlog::log::open(tables.mach.tlogdevice);
    for (auto &rec : log.recent()) {
      const char *outcome = "UNKNOWN";
      switch (rec.second) {
        case 1:
          outcome = "COMMIT";
          break;
        case 2:
          outcome = "ROLLBACK";
          break;
        case 3:
          outcome = "HEURISTIC";
          break;
        case 4:
          outcome = "PREPARED";
          break;
      }
      std::cout << outcome << "\t" << rec.first << std::endl;
    }
  } catch (const std::exception &e) {
    std::cout << "dumptlog: " << e.what() << std::endl;
  }
}

static void do_printevents() {
  mib &m = getmib();
  auto &tbl = m.events();

  std::cout << "Subscription Handle    Event Name    Filter    Client Pid"
            << std::endl;

  for (size_t i = 0; i < tbl.len; i++) {
    auto &sub = tbl.at(i);
    if (!sub.used) {
      continue;
    }
    std::cout << sub.handle << "    " << sub.eventname << "    "
              << (sub.filter[0] != '\0' ? sub.filter : "-") << "    "
              << sub.pid << std::endl;
  }
}

static bool pid_alive(pid_t pid) {
  // a zombie still answers kill(pid, 0); bbclean must not treat a
  // dead server's slot as live, so reap-check via /proc state
  if (kill(pid, 0) == -1) {
    return false;
  }
  std::string stat = fux::util::getenv("PROCFS", "/proc") + "/" +
                     std::to_string(static_cast<long>(pid)) + "/stat";
  std::ifstream in(stat);
  std::string line;
  if (in && std::getline(in, line)) {
    auto rp = line.rfind(')');
    if (rp != std::string::npos && rp + 2 < line.size()) {
      return line[rp + 2] != 'Z';
    }
  }
  return true;
}

// BB sizing parameters, from the loaded configuration and the live
// shared segment
static void do_bbparms() {
  fux::cfg::tables tables;
  getconfig(&tables);
  mib &m = getmib();
  std::cout << "Bulletin Board Parameters" << std::endl;
  std::cout << "\tMAXACCESSERS\t" << tables.dom.maxaccessers << std::endl;
  std::cout << "\tMAXSERVERS\t" << tables.dom.maxservers << std::endl;
  std::cout << "\tMAXSERVICES\t" << tables.dom.maxservices << std::endl;
  std::cout << "\tMAXGROUPS\t" << tables.dom.maxgroups << std::endl;
  std::cout << "\tMAXGTT\t" << 100 << std::endl;
  std::cout << "\tMAXQUEUES\t" << tables.dom.maxqueues << std::endl;
  std::cout << "\tSHM size\t" << mib::needed(tables.dom) << std::endl;
  (void)m;
}

// Live occupancy counts from the shared segment
static void do_bbstats() {
  mib &m = getmib();
  size_t servers = 0, active = 0, services = 0, accessers = 0;
  for (size_t i = 0; i < m.servers()->len; i++) {
    servers++;
    if (m.servers().at(i).state == state_t::ACTive) {
      active++;
    }
  }
  for (size_t i = 0; i < m.services()->len; i++) {
    if (m.services().at(i).state == state_t::ACTive) {
      services++;
    }
  }
  for (size_t i = 0; i < m.accessers()->len; i++) {
    if (m.accessers().at(i).valid()) {
      accessers++;
    }
  }
  std::cout << "Bulletin Board Statistics" << std::endl;
  std::cout << "\tServers configured\t" << servers << std::endl;
  std::cout << "\tServers active\t\t" << active << std::endl;
  std::cout << "\tServices advertised\t" << services << std::endl;
  std::cout << "\tAccessers attached\t" << accessers << std::endl;
  std::cout << "\tTransactions active\t" << m.transactions().active_count()
            << std::endl;
  std::cout << "\tRequests dispatched\t" << m.stats().numreq.load()
            << std::endl;
  std::cout << "\tTransactions begun\t" << m.stats().numtran.load()
            << std::endl;
  std::cout << "\tTransactions committed\t" << m.stats().numtrancmt.load()
            << std::endl;
  std::cout << "\tTransactions aborted\t" << m.stats().numtranabt.load()
            << std::endl;
}

// Drop stale entries: dead accessers (with their reply queues) and
// dead servers (with their advertisements), like the BBL watchdog
// would once its scan unit passes
static void do_bbclean() {
  mib &m = getmib();
  int cleaned = 0;
  for (size_t i = 0; i < m.accessers()->len; i++) {
    auto &acc = m.accessers().at(i);
    if (acc.pid != 0 && !pid_alive(acc.pid)) {
      if (acc.rpid != 0) {
        fux::ipc::qdelete(acc.rpid);
      }
      acc.invalidate();
      cleaned++;
    }
  }
  for (size_t i = 0; i < m.servers()->len; i++) {
    auto &srv = m.servers().at(i);
    // check and clear under the lock so a concurrent publish is not lost
    auto lock = m.data_lock();
    if (srv.pid != 0 && !pid_alive(srv.pid)) {
      srv.pid = 0;
      m.cleanup_server_advertisements(i);
      cleaned++;
    }
  }
  std::cout << "bbclean: " << cleaned << " stale entries removed"
            << std::endl;
}

// boot/shutdown hand the rest of the line to tmboot/tmshutdown, the
// way the platform's tmadmin delegates
static void do_boot_shutdown(const std::string &args, bool boot) {
  std::vector<std::string> argv = fux::split(args, " \t");
  std::vector<const char *> av;
  av.push_back(boot ? "tmboot" : "tmshutdown");
  for (auto &a : argv) {
    if (!a.empty()) {
      av.push_back(a.c_str());
    }
  }
  av.push_back(nullptr);
  pid_t pid = fork();
  if (pid == 0) {
    execvp(av[0], const_cast<char *const *>(av.data()));
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {
  }
}

// The platform tunes MSSQ dispatch priority per server; fuxedo
// dispatches FIFO, so the value is accepted and reported without
// effect rather than silently ignored
static void do_changepriority(const std::string &args) {
  auto toks = fux::split(args, " \t");
  int srvid = -1;
  std::string grp;
  std::vector<std::string> positional;
  for (size_t i = 0; i < toks.size(); i++) {
    if (toks[i] == "-i" && i + 1 < toks.size()) {
      srvid = std::stoi(toks[++i]);
    } else if (toks[i] == "-g" && i + 1 < toks.size()) {
      grp = toks[++i];
    } else {
      positional.push_back(toks[i]);
    }
  }
  mib &m = getmib();
  size_t gidx = grp.empty() ? mib::badoff : m.group_index(grp);
  int matched = 0;
  for (size_t i = 0; i < m.servers()->len; i++) {
    auto &s = m.servers().at(i);
    if (srvid != -1 && s.srvid != srvid) {
      continue;
    }
    if (gidx != mib::badoff && s.group_idx != gidx) {
      continue;
    }
    matched++;
  }
  if (matched == 0) {
    std::cout << "changepriority: no matching server" << std::endl;
    return;
  }
  std::cout << "changepriority: " << matched << " server(s) noted; fuxedo "
            << "dispatches FIFO, the priority value has no effect"
            << std::endl;
}

static void do_resolve_trans(const std::string &args, bool commit) {
  std::istringstream in(args);
  std::string word;
  bool yes = false;
  int index = -1;
  while (in >> word) {
    if (word == "-y" || word == "-yes") {
      yes = true;
    } else if (word == "-g" || word == "-R") {
      in >> word;
    } else if (word == "-x") {
      in >> word;
    } else {
      index = std::stoi(word);
    }
  }
  if (!yes) {
    std::cout << (commit ? "committrans" : "aborttrans")
              << ": -y confirmation is required" << std::endl;
    return;
  }
  if (index < 0) {
    std::cout << (commit ? "committrans" : "aborttrans")
              << ": transaction index is required" << std::endl;
    return;
  }
  auto &m = require_bb();
  auto &table = m.transactions();
  if (static_cast<size_t>(index) >= table.len ||
      table[index].xid.formatID == -1) {
    std::cout << (commit ? "committrans" : "aborttrans")
              << ": no transaction at index " << index << std::endl;
    return;
  }
  auto xid = table[index].xid;
  if (commit) {
    if (!fux::tm::drive(&xid)) {
      std::cout << "committrans: transaction was rolled back" << std::endl;
      return;
    }
    fux::tx::stat_tx(1);
    std::cout << "Transaction " << index << " committed" << std::endl;
    return;
  }
  auto rc = fux::tm::coordinate(&xid, fux::tm::rollback);
  if (rc != XA_OK && rc != XA_RDONLY) {
    std::cout << "aborttrans: rollback failed with XA result " << rc
              << std::endl;
    return;
  }
  table.end(table.find(xid));
  fux::tx::stat_tx(2);
  std::cout << "Transaction " << index << " aborted" << std::endl;
}

static void do_printtrans() {
  mib &m = getmib();
  auto &tbl = m.transactions();

  std::cout << "Tran Index    State           Start Time            Groups"
            << std::endl;
  std::cout << "----------    ----------    -------------------    ------"
            << std::endl;

  for (size_t i = 0; i < tbl.len; i++) {
    auto &t = tbl[i];
    if (t.xid.formatID == -1) {
      continue;
    }
    const char *state = "ACTIVE";
    if (t.state == transaction::preparing) {
      state = "PREPARING";
    } else if (t.state == transaction::do_commit) {
      state = "COMMITTING";
    } else if (t.state == transaction::do_rollback) {
      state = "ROLLING BACK";
    } else if (t.state == transaction::finished) {
      state = "FINISHED";
    }
    std::string groups;
    for (size_t g = 0; g < tbl.max_groups; g++) {
      if (t.groups[g] == 0) {
        continue;
      }
      if (!groups.empty()) {
        groups += ",";
      }
      try {
        groups += m.groups().at(g).srvgrp;
      } catch (const std::exception &) {
        groups += std::to_string(g);
      }
    }
    char started[32] = {};
    ctime_r(&t.started, started);
    if (started[0] != '\0') {
      started[strlen(started) - 1] = '\0';
    }
    std::cout << std::left << std::setw(14) << i << std::left
              << std::setw(12) << state << "    " << std::left
              << std::setw(19) << started << "    " << groups << std::left
              << "  " << fux::to_string(&t.xid) << std::endl;
  }
}

static void do_printqueue() {
  fux::fml32buf in, out;
  in.put(TA_CLASS, 0, "T_QUEUE");
  in.put(TA_OPERATION, 0, "GET");

  tpadmcall(in.ptr(), out.ptrptr(), 0);

  std::cout << "Prog Name      Queue Name  # Serve Wk Queued  # Queued  Ave. "
               "Len    Machine"
            << std::endl;
  std::cout << "---------      ------------------- ---------  --------  "
               "--------    -------"
            << std::endl;

  for (FLDOCC32 oc = 0, max = out.get<long>(TA_OCCURS, 0); oc < max; oc++) {
    auto rqaddr = display_queue(out.get<std::string>(TA_RQADDR, oc),
                                out.get<std::string>(TA_SRVGRP, oc));
    if (!g_defaults.qaddress.empty() && g_defaults.qaddress != rqaddr) {
      continue;
    }
    std::cout << std::left << std::setw(14)
              << clip(out.get<std::string>(TA_SERVERNAME, oc), 14, false)
              << " " << std::left << std::setw(11)
              << clip(rqaddr, 11) << std::right << std::setw(8)
              << out.get<long>(TA_SERVERCNT, oc) << std::setw(10)
              << out.get<long>(TA_WKQUEUED, oc) << std::setw(10)
              << out.get<long>(TA_NQUEUED, oc) << std::setw(10) << std::fixed
              << std::setprecision(1) << 0.0f << std::defaultfloat
              << "    " << std::right << std::setw(7)
              << clip(out.get<std::string>(TA_LMID, oc, ""), 7) << std::endl;
  }
}

static void do_livtoc() {
  fux::cfg::tables tables;
  getconfig(&tables);
  try {
    auto log = fux::tlog::log::open(tables.mach.tlogdevice);
    std::cout << "device " << tables.mach.tlogdevice << " offset "
              << log.offset() << " size " << log.size() << std::endl;
  } catch (const std::exception &e) {
    std::cout << "livtoc: " << e.what() << std::endl;
  }
}

namespace {

// dispatch table over the command word; readonly_ok marks commands a
// read-only session may run, boot_ok the boot-mode command set
struct admin_cmd {
  std::function<void(const std::string &)> fn;
  bool readonly_ok;
  bool boot_ok;
};

const std::map<std::string, admin_cmd> &commands() {
  static const std::map<std::string, admin_cmd> table = {
      {"help", {[](const std::string &) { do_help(); }, true, true}},
      {"h", {[](const std::string &) { do_help(); }, true, true}},
      {"default", {do_default, true, false}},
      {"echo",
       {[](const std::string &args) {
          if (args.empty()) {
            g_echo = !g_echo;
          } else {
            g_echo = args.find("on") != std::string::npos ||
                     args.find("y") != std::string::npos;
          }
          std::cout << "Echo mode is " << (g_echo ? "on" : "off")
                    << std::endl;
        },
        true, true}},
      {"verbose",
       {[](const std::string &args) {
          if (args.empty()) {
            g_verbose = !g_verbose;
          } else {
            g_verbose = args.find("on") != std::string::npos ||
                        args.find("y") != std::string::npos;
          }
          std::cout << "Verbose mode is " << (g_verbose ? "on" : "off")
                    << std::endl;
        },
        true, true}},
      {"dumptlog", {[](const std::string &) { do_dumptlog(); }, true, true}},
      {"livtoc", {[](const std::string &) { do_livtoc(); }, true, true}},
      {"lidl", {[](const std::string &) { do_lidl(); }, true, true}},
      {"dsdl",
       {[](const std::string &args) { do_log_change(args, true); }, true,
        true}},
      {"indl",
       {[](const std::string &args) { do_log_change(args, false); }, true,
        true}},
      {"dslog",
       {[](const std::string &args) { do_log_change(args, true); }, false,
        true}},
      {"inlog",
       {[](const std::string &args) { do_log_change(args, false); }, false,
        true}},
      {"committrans",
       {[](const std::string &args) { do_resolve_trans(args, true); }, false,
        false}},
      {"commit",
       {[](const std::string &args) { do_resolve_trans(args, true); }, false,
        false}},
      {"aborttrans",
       {[](const std::string &args) { do_resolve_trans(args, false); }, false,
        false}},
      {"abort",
       {[](const std::string &args) { do_resolve_trans(args, false); }, false,
        false}},
      {"printtrans", {[](const std::string &) { do_printtrans(); }, true, false}},
      {"pt", {[](const std::string &) { do_printtrans(); }, true, false}},
      {"printevents",
       {[](const std::string &) { do_printevents(); }, true, false}},
      {"printgroup", {[](const std::string &) { do_printgroup(); }, true, false}},
      {"pg", {[](const std::string &) { do_printgroup(); }, true, false}},
      {"printclient",
       {[](const std::string &) { do_printclient(); }, true, false}},
      {"pclt", {[](const std::string &) { do_printclient(); }, true, false}},
      {"printroute", {[](const std::string &) { do_printroute(); }, true, false}},
      {"prt", {[](const std::string &) { do_printroute(); }, true, false}},
      {"printrm", {[](const std::string &) { do_printrm(); }, true, false}},
      {"printnet", {[](const std::string &) { do_printnet(); }, true, false}},
      {"printinterface",
       {[](const std::string &) { do_printinterface(); }, true, false}},
      {"printqueue",
       {[](const std::string &) { do_printqueue(); }, true, false}},
      {"pq", {[](const std::string &) { do_printqueue(); }, true, false}},
      {"printserver",
       {[](const std::string &) { do_printserver(); }, true, false}},
      {"psr", {[](const std::string &) { do_printserver(); }, true, false}},
      {"printservice", {do_printservice, true, false}},
      {"psc", {do_printservice, true, false}},
      {"changetrace", {do_changetrace, false, false}},
      {"chtr", {do_changetrace, false, false}},
      {"unadv", {[](const std::string &args) { do_advertise(args, false); },
                 false, false}},
      {"adv", {[](const std::string &args) { do_advertise(args, true); },
               false, false}},
      {"chgserver", {do_chgserver, false, false}},
      {"suspend",
       {[](const std::string &args) { do_suspend(args, true); }, false, false}},
      {"resume",
       {[](const std::string &args) { do_suspend(args, false); }, false, false}},
      {"crdl", {do_crdl, true, true}},
      {"crlog", {do_crlog, false, true}},
      {"bbparms", {[](const std::string &) { do_bbparms(); }, true, false}},
      {"bbstats", {[](const std::string &) { do_bbstats(); }, true, false}},
      {"bbclean", {[](const std::string &) { do_bbclean(); }, false, false}},
      {"boot",
       {[](const std::string &args) {
          if (g_readonly && !g_bootmode) {
            refuse_readonly("boot");
            return;
          }
          do_boot_shutdown(args, true);
          if (g_bootmode) {
            auto &m = getmib();
            auto bbl = m.find_server(0, 0);
            if (bbl != mib::badoff && alive(m.servers().at(bbl).pid)) {
              g_bootmode = false;
              std::cout << "Attaching to active bulletin board."
                        << std::endl;
            }
          }
        },
        true, true}},
      {"shutdown",
       {[](const std::string &args) {
          if (g_readonly && !g_bootmode) {
            refuse_readonly("shutdown");
            return;
          }
          do_boot_shutdown(args, false);
        },
        true, true}},
      {"changepriority", {do_changepriority, false, false}},
  };
  return table;
}

bool boot_mode_allowed(const std::string &line) {
  auto word = line.substr(0, line.find(' '));
  auto it = commands().find(word);
  return it != commands().end() && it->second.boot_ok;
}

}  // namespace

extern "C" int _tmadmin_main(int argc, char *argv[]) {
  bool show_help = false;
  bool version = false;

  auto parser =
      clara::Help(show_help) | clara::Opt(version)["-v"]("show version info") |
      clara::Opt(g_readonly)["-r"]("attach in read-only mode") |
      clara::Opt(g_config)["-c"](
          "offline utility mode (dumptlog, livtoc); no bulletin board "
          "attach");

  auto result = parser.parse(clara::Args(argc, argv));
  if (!result) {
    std::cerr << parser;
    return -1;
  }
  if (show_help) {
    std::cout << parser;
    return 0;
  }

  try {
    if (version) {
      std::cout << "INFO: " << PACKAGE_NAME << " " << FUX_VERSION << std::endl;
      return 0;
    }

    fux::banner::print();

    // the platform fails to start at all when the configuration cannot
    // be opened or the bulletin board cannot be attached; interactive
    // command errors after a good attach keep the session alive
    if (!g_config) {
      try {
        auto &m = getmib();
        // the platform lists its own admin session among the domain's
        // clients; a read-only attach stays invisible
        if (!g_readonly) {
          auto lock = m.data_lock();
          struct passwd *pw = getpwuid(getuid());
          m.make_accesser(getpid(), "tmadmin",
                          pw != nullptr ? pw->pw_name : "");
        }
        auto bbl = m.find_server(0, 0);
        if (bbl == mib::badoff || !alive(m.servers().at(bbl).pid)) {
          g_bootmode = true;
        }
      } catch (const std::exception &e) {
        std::cerr << "tmadmin: " << e.what() << std::endl;
        return 1;
      }
    }

    if (g_bootmode) {
      // pinned on the platform: down-domain detection greps stderr
      std::cerr << "No bulletin board exists. Entering boot mode."
                << std::endl;
    } else if (g_readonly) {
      std::cout << "tmadmin: cannot become administrator, limited to "
                   "read-only commands"
                << std::endl;
    }

    std::string line;
    std::cout << "> " << std::flush;
    while (getline(std::cin, line)) {
      if (line.empty()) {
        std::cout << "> " << std::flush;
        continue;
      }
      // every command is audit-logged, like the platform's admin trail
      userlog("Command: %s", line.c_str());
      if (g_echo) std::cout << line << std::endl;
      try {
        std::string word = line.substr(0, line.find(' '));
        if (line == "quit" || line == "q") {
          break;
        }
        if (g_bootmode && !boot_mode_allowed(line)) {
          std::cout << word << ": invalid command" << std::endl;
        } else {
          auto it = commands().find(word);
          if (it == commands().end()) {
            std::cout << line << ": invalid command" << std::endl;
          } else if (!it->second.readonly_ok &&
                     refuse_readonly(word.c_str())) {
            // refused: refuse_readonly already reported it
          } else {
            it->second.fn(line.substr(word.size()));
          }
        }
      } catch (const std::exception &e) {
        std::string cmd = line.substr(0, line.find(' '));
        std::cout << cmd << ": " << e.what() << std::endl;
      }
      std::cout << "> " << std::flush;
    }
  } catch (const std::exception &e) {
    std::cout << e.what() << std::endl;
    return -1;
  }

  if (!g_config && !g_readonly) {
    // after a `shutdown` in this same session the domain's IPC is
    // already gone: the accesser entry invalidation has nothing to
    // lock and must not take the process down
    try {
      auto &m = getmib();
      auto lock = m.data_lock();
      auto accessers = m.accessers();
      for (size_t i = 0; i < accessers->len; i++) {
        if (accessers[i].pid == getpid()) {
          accessers[i].invalidate();
        }
      }
    } catch (const std::exception &) {
    }
  }

  return 0;
}
