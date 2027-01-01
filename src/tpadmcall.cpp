// This file is part of Fuxedo
// Copyright (C) 2018 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <tpadm.h>
#include <xatmi.h>

#include <signal.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstring>
#include <limits.h>
#include <sstream>
#include <fstream>
#include <map>
#include <variant>
#include <vector>

#include "fs.h"

#include "cfg.h"
#include "dmcfg.h"
#include "fbfr32.h"
#include "fux.h"
#include "mib.h"
#include "errors.h"
#include "misc.h"
#include "qm.h"
#include "trx.h"

using fux::fml32buf;

int tpacall_queue(int msqid, const char *svc, char *data, long len,
                  long flags);

namespace {

using filter_values = std::map<FLDID32, std::variant<std::string, long>>;

constexpr const char *STATE_NEW = "NEW";
constexpr const char *STATE_INA = "INACTIVE";
constexpr const char *STATE_ACT = "ACTIVE";

fux::cfg::tables load(bool *exists) {
  auto path = fux::util::getenv("TUXCONFIG", "");
  if (path.empty()) {
    throw std::runtime_error("TUXCONFIG environment variable required");
  }
  if (!fs::exists(path)) {
    *exists = false;
    return {};
  }
  *exists = true;
  fux::cfg::tables tables;
  getconfig(&tables);
  return tables;
}

void save(const fux::cfg::tables &tables) {
  auto path = fux::util::getenv("TUXCONFIG", "");
  auto text = fux::cfg::emit(tables);

  tuxconfig hdr = {};
  if (fs::exists(path)) {
    std::ifstream fin(path, std::ios::binary);
    fin.read(reinterpret_cast<char *>(&hdr), sizeof(hdr));
    hdr.revision++;
  } else {
    memcpy(hdr.magic, TUXCONFIG_MAGIC, sizeof(hdr.magic));
    hdr.hdr_size = sizeof(hdr);
    hdr.version = TUXCONFIG_VERSION;
    hdr.revision = 1;
  }
  hdr.text_off = sizeof(hdr);
  hdr.text_size = text.size();
  hdr.ipckey = tables.dom.ipckey;
  hdr.flags = TUXCONFIG_FLAG_LOADED;

  std::ofstream fout(path, std::ios::binary | std::ios::trunc);
  fout.write(reinterpret_cast<char *>(&hdr), sizeof(hdr));
  fout.write(text.data(), text.size());
}

bool is_new(fml32buf &in) {
  return in.get(TA_STATE, 0, "") == STATE_NEW;
}

void get_domain(const fux::cfg::tables &t, fml32buf &out,
                bool running) {
  out.put(TA_IPCKEY, 0, (long)t.dom.ipckey);
  out.put(TA_MASTER, 0, t.dom.master);
  out.put(TA_MODEL, 0, t.dom.model);
  if (!t.dom.domainid.empty()) {
    out.put(TA_DOMAINID, 0, t.dom.domainid);
  }
  out.put(TA_LDBAL, 0, t.dom.ldbal);
  out.put(TA_MAXACCESSERS, 0, (long)t.dom.maxaccessers);
  out.put(TA_MAXSERVERS, 0, (long)t.dom.maxservers);
  out.put(TA_MAXSERVICES, 0, (long)t.dom.maxservices);
  out.put(TA_MAXGROUPS, 0, (long)t.dom.maxgroups);
  out.put(TA_MAXQUEUES, 0, (long)t.dom.maxqueues);
  out.put(TA_STATE, 0, running ? STATE_ACT : STATE_INA);
  if (running) {
    auto &m = getmib();
    out.put(TA_CURQUEUES, 0, (long)m.queues()->len);
    out.put(TA_CURSERVICES, 0, (long)m.services()->len);
    out.put(TA_CURSERVERS, 0, (long)m.servers()->len);
  }
}

void get_machine(const fux::cfg::tables &t, fml32buf &out,
                 bool running) {
  out.put(TA_PMID, 0, t.mach.pmid);
  out.put(TA_LMID, 0, t.mach.lmid);
  out.put(TA_APPDIR, 0, t.mach.appdir);
  out.put(TA_TUXCONFIG, 0, t.mach.tuxconfig);
  out.put(TA_TUXDIR, 0, t.mach.tuxdir);
  if (!t.mach.ulogpfx.empty()) {
    out.put(TA_ULOGPFX, 0, t.mach.ulogpfx);
  }
  if (!t.mach.tlogdevice.empty()) {
    out.put(TA_TLOGDEVICE, 0, t.mach.tlogdevice);
  }
  out.put(TA_STATE, 0, running ? STATE_ACT : STATE_INA);

  long numreq = 0, numenq = 0, numdeq = 0, numtran = 0, numtrancmt = 0,
       numtranabt = 0, curaccessers = 0, curclients = 0, curgtt = 0;
  if (running) {
    auto &m = getmib();
    numreq = m.stats().numreq;
    numenq = m.stats().numenq;
    numdeq = m.stats().numdeq;
    numtran = m.stats().numtran;
    numtrancmt = m.stats().numtrancmt;
    numtranabt = m.stats().numtranabt;
    auto acc = m.accessers();
    for (size_t i = 0; i < acc->len; i++) {
      if (acc[i].valid()) {
        curclients++;
      }
    }
    auto srv = m.servers();
    long actservers = 0;
    for (size_t i = 0; i < srv->len; i++) {
      if (srv[i].state == state_t::ACTive) {
        actservers++;
      }
    }
    curaccessers = curclients + actservers;
    curgtt = (long)m.transactions().active_count();
  }
  out.put(TA_NUMREQ, 0, numreq);
  out.put(TA_NUMENQUEUE, 0, numenq);
  out.put(TA_NUMDEQUEUE, 0, numdeq);
  out.put(TA_NUMTRAN, 0, numtran);
  out.put(TA_NUMTRANCMT, 0, numtrancmt);
  out.put(TA_NUMTRANABT, 0, numtranabt);
  out.put(TA_CURACCESSERS, 0, curaccessers);
  out.put(TA_CURCLIENTS, 0, curclients);
  out.put(TA_CURGTT, 0, curgtt);
}

void get_group(const fux::cfg::group &g, FLDOCC32 oc, fml32buf &out) {
  out.put(TA_SRVGRP, oc, g.srvgrp);
  out.put(TA_GRPNO, oc, (long)g.grpno);
  out.put(TA_LMID, oc, g.lmid);
  out.put(TA_CURLMID, oc, g.lmid);
  if (!g.openinfo.empty()) {
    out.put(TA_OPENINFO, oc, g.openinfo);
  }
  if (!g.closeinfo.empty()) {
    out.put(TA_CLOSEINFO, oc, g.closeinfo);
  }
  if (!g.tmsname.empty()) {
    out.put(TA_TMSNAME, oc, g.tmsname);
  }
  out.put(TA_STATE, oc, STATE_INA);
}

void get_server(const fux::cfg::server &s, FLDOCC32 oc, fml32buf &out) {
  out.put(TA_SRVGRP, oc, s.srvgrp);
  out.put(TA_SRVID, oc, (long)s.srvid);
  out.put(TA_SERVERNAME, oc, s.servername);
  out.put(TA_MIN, oc, (long)s.min);
  out.put(TA_MAX, oc, (long)s.max);
  out.put(TA_MINDISPATCHTHREADS, oc, (long)s.mindispatchthreads);
  out.put(TA_MAXDISPATCHTHREADS, oc, (long)s.maxdispatchthreads);
  out.put(TA_CLOPT, oc, s.clopt);
  out.put(TA_RQADDR, oc, s.rqaddr);
  out.put(TA_REPLYQ, oc, s.replyq ? "Y" : "N");
  if (s.secondaryrq) {
    out.put(TA_SECONDARYRQ, oc, "Y");
  }
  out.put(TA_MAXGEN, oc, (long)s.maxgen);
  out.put(TA_RESTART, oc, s.restart ? "Y" : "N");
  out.put(TA_GRACE, oc, s.grace);
  if (s.sequence != 0) {
    out.put(TA_SEQUENCE, oc, (long)s.sequence);
  }
  if (!s.envfile.empty()) {
    out.put(TA_ENVFILE, oc, s.envfile);
  }
  if (!s.dependson.empty()) {
    out.put(TA_DEPENDSON, oc, s.dependson);
  }
  if (!s.rcmd.empty()) {
    out.put(TA_RCMD, oc, s.rcmd);
  }
  if (s.threadstacksize != 0) {
    out.put(TA_THREADSTACKSIZE, oc, s.threadstacksize);
  }
  out.put(TA_STATE, oc, STATE_INA);
}

size_t server_instance_count(const fux::cfg::tables &t) {
  size_t count = 0;
  for (auto &s : t.servers) {
    count += s.max;
  }
  return count;
}

fux::cfg::server server_instance(const fux::cfg::tables &t, size_t at) {
  for (auto &s : t.servers) {
    if (at < s.max) {
      auto instance = s;
      instance.srvid += at;
      return instance;
    }
    at -= s.max;
  }
  throw std::out_of_range("server instance cursor");
}

filter_values server_filter_values(const fux::cfg::tables &t,
                                   const fux::cfg::server &server);

void get_server_instance(const fux::cfg::tables &t, size_t at, FLDOCC32 oc,
                         fml32buf &out) {
  auto instance = server_instance(t, at);
  get_server(instance, oc, out);
  auto values = server_filter_values(t, instance);
  out.put(TA_GRPNO, oc, std::get<long>(values.at(TA_GRPNO)));
  out.put(TA_LMID, oc, std::get<std::string>(values.at(TA_LMID)));
  out.put(TA_PID, oc, std::get<long>(values.at(TA_PID)));
  out.put(TA_CONV, oc, std::get<std::string>(values.at(TA_CONV)));
}

size_t cursor(fml32buf &in) {
  auto c = in.get<std::string>(TA_CURSOR, 0, "0");
  try {
    return std::stoul(c);
  } catch (...) {
    return 0;
  }
}

bool state_matches(const std::string &filter, const std::string &state) {
  if (filter.empty() || filter == state) {
    return true;
  }
  if (filter == "ACT") return state == "ACTIVE" || state == "ACT";
  if (filter == "INA") return state == "INACTIVE" || state == "INA";
  if (filter == "SUS") return state == "SUSPENDED" || state == "SUS";
  if (filter == "DEA") return state == "DEAD" || state == "DEA";
  return false;
}

enum class filter_kind { string, number, state };
struct filter_key {
  FLDID32 field;
  filter_kind kind;
};
const std::map<std::string, std::vector<filter_key>> class_filter_keys = {
    {"T_SERVER",
     {{TA_SERVERNAME, filter_kind::string},
      {TA_GRPNO, filter_kind::number},
      {TA_STATE, filter_kind::state},
      {TA_SEQUENCE, filter_kind::number},
      {TA_CONV, filter_kind::string},
      {TA_RQADDR, filter_kind::string},
      {TA_LMID, filter_kind::string},
      {TA_PID, filter_kind::number},
      {TA_SRVGRP, filter_kind::string},
      {TA_SRVID, filter_kind::number}}},
    {"T_CLIENT",
     {{TA_STATE, filter_kind::state},
      {TA_CLTNAME, filter_kind::string},
      {TA_IDLETIME, filter_kind::number},
      {TA_LMID, filter_kind::string},
      {TA_PID, filter_kind::number},
      {TA_SRVGRP, filter_kind::string},
      {TA_USRNAME, filter_kind::string},
      {TA_WSC, filter_kind::string},
      {TA_WSH, filter_kind::string},
      {TA_WSHCLIENTID, filter_kind::string}}},
    {"T_QUEUE",
     {{TA_SERVERNAME, filter_kind::string},
      {TA_STATE, filter_kind::state},
      {TA_LMID, filter_kind::string},
      {TA_SOURCE, filter_kind::string}}},
    {"T_SERVICE", {{TA_STATE, filter_kind::state}}},
    {"T_SVCGRP",
     {{TA_SERVICENAME, filter_kind::string},
      {TA_GRPNO, filter_kind::number},
      {TA_STATE, filter_kind::state},
      {TA_LMID, filter_kind::string},
      {TA_SVCTYPE, filter_kind::string}}},
    {"T_MSG",
     {{TA_LMID, filter_kind::string},
      {TA_MSGID, filter_kind::number},
      {TA_STATE, filter_kind::state}}},
    {"T_GROUP",
     {{TA_GRPNO, filter_kind::number},
      {TA_LMID, filter_kind::string},
      {TA_STATE, filter_kind::state},
      {TA_CURLMID, filter_kind::string},
      {TA_TMSNAME, filter_kind::string}}},
};

bool filter_matches(fml32buf &in, const std::string &klass,
                    const filter_values &values) {
  auto keys = class_filter_keys.find(klass);
  if (keys == class_filter_keys.end()) {
    return true;
  }
  for (auto &key : keys->second) {
    if (in.count(key.field) == 0) {
      continue;
    }
    auto value = values.find(key.field);
    if (value == values.end()) {
      return false;
    }
    if (key.kind == filter_kind::number) {
      if (!std::holds_alternative<long>(value->second) ||
          in.get<long>(key.field, 0, 0L) != std::get<long>(value->second)) {
        return false;
      }
      continue;
    }
    if (!std::holds_alternative<std::string>(value->second)) {
      return false;
    }
    auto wanted = in.get<std::string>(key.field, 0, "");
    auto &actual = std::get<std::string>(value->second);
    if (key.kind == filter_kind::state) {
      if (!state_matches(wanted, actual)) return false;
    } else if (wanted != actual) {
      return false;
    }
  }
  return true;
}

filter_values server_filter_values(const fux::cfg::tables &t,
                                   const fux::cfg::server &server) {
  long grpno = 0;
  for (auto &group : t.groups) {
    if (group.srvgrp == server.srvgrp) {
      grpno = group.grpno;
      break;
    }
  }
  return {{TA_SERVERNAME, server.servername},
          {TA_GRPNO, grpno},
          {TA_STATE, STATE_INA},
          {TA_SEQUENCE, (long)server.sequence},
          {TA_CONV, "N"},
          {TA_RQADDR, server.rqaddr},
          {TA_LMID, t.dom.master},
          {TA_PID, 0L},
          {TA_SRVGRP, server.srvgrp},
          {TA_SRVID, (long)server.srvid}};
}

void offline_more(const fux::cfg::tables &t, const std::string &klass,
                  fml32buf &out) {
  long more = 0;
  if (out.get<long>(TA_OCCURS, 0, 0L) > 0) {
    size_t count = klass == "T_SERVER" ? server_instance_count(t)
                                       : t.groups.size();
    more = cursor(out) < count ? 1 : 0;
  }
  out.put(TA_MORE, 0, more);
}

void getnext(const fux::cfg::tables &t, const std::string &klass, fml32buf &in,
             fml32buf &out) {
  auto at = cursor(in);
  if (klass == "T_GROUP") {
    while (at < t.groups.size()) {
      auto &group = t.groups[at];
      if (filter_matches(in, "T_GROUP",
                         {{TA_GRPNO, (long)group.grpno},
                          {TA_LMID, group.lmid},
                          {TA_STATE, STATE_INA},
                          {TA_CURLMID, group.lmid},
                          {TA_TMSNAME, group.tmsname}})) {
        get_group(group, 0, out);
        out.put(TA_CURSOR, 0, std::to_string(at + 1).c_str());
        out.put(TA_OCCURS, 0, 1L);
        return;
      }
      at++;
    }
  } else if (klass == "T_SERVER") {
    while (at < server_instance_count(t) &&
           !filter_matches(in, "T_SERVER",
                           server_filter_values(t, server_instance(t, at)))) {
      at++;
    }
    if (at < server_instance_count(t)) {
      get_server_instance(t, at, 0, out);
      out.put(TA_CURSOR, 0, std::to_string(at + 1).c_str());
      out.put(TA_OCCURS, 0, 1L);
      return;
    }
  } else {
    throw std::logic_error("GETNEXT not supported for " + klass);
  }
  out.put(TA_OCCURS, 0, 0L);
}

void set_domain(fux::cfg::tables &t, bool exists, fml32buf &in, fml32buf &out) {
  if (!exists) {
    if (!is_new(in)) {
      throw std::logic_error(
          "T_DOMAIN does not exist, TA_STATE=NEW required to create");
    }
    auto master = in.get(TA_MASTER, 0, "");
    if (master.empty()) {
      throw std::logic_error("TA_MASTER required");
    }
    t.dom.master = master;
    t.dom.ipckey = in.get<long>(TA_IPCKEY, 0, 0);
    if (t.dom.ipckey == 0) {
      throw std::logic_error("TA_IPCKEY required");
    }
    t.mach.lmid = master;
    char host[256] = {0};
    gethostname(host, sizeof(host) - 1);
    t.mach.pmid = host;
    t.mach.tuxconfig = fux::util::getenv("TUXCONFIG", "");
    t.mach.tuxdir = fux::util::getenv("TUXDIR", "");
    t.mach.appdir = in.get(TA_APPDIR, 0, "");
    if (t.mach.appdir.empty()) {
      char cwd[PATH_MAX] = {0};
      if (getcwd(cwd, sizeof(cwd) - 1) == nullptr) {
        cwd[0] = 0;
      }
      t.mach.appdir = cwd;
    }
  } else if (is_new(in)) {
    throw std::logic_error("T_DOMAIN already exists");
  }

  t.dom.model = in.get<std::string>(TA_MODEL, 0, t.dom.model);
  t.dom.domainid = in.get<std::string>(TA_DOMAINID, 0, t.dom.domainid);
  t.dom.ldbal = in.get<std::string>(TA_LDBAL, 0, t.dom.ldbal);
  if (in.get<long>(TA_MAXSERVERS, 0, 0) > 0) {
    t.dom.maxservers = in.get<long>(TA_MAXSERVERS, 0, t.dom.maxservers);
  }
  if (in.get<long>(TA_MAXSERVICES, 0, 0) > 0) {
    t.dom.maxservices = in.get<long>(TA_MAXSERVICES, 0, t.dom.maxservices);
  }
  if (in.get<long>(TA_MAXGROUPS, 0, 0) > 0) {
    t.dom.maxgroups = in.get<long>(TA_MAXGROUPS, 0, t.dom.maxgroups);
  }
  if (in.get<long>(TA_MAXQUEUES, 0, 0) > 0) {
    t.dom.maxqueues = in.get<long>(TA_MAXQUEUES, 0, t.dom.maxqueues);
  }
  if (in.get<long>(TA_MAXACCESSERS, 0, 0) > 0) {
    t.dom.maxaccessers = in.get<long>(TA_MAXACCESSERS, 0, t.dom.maxaccessers);
  }

  out.put(TA_STATE, 0, STATE_INA);
}

void set_group(fux::cfg::tables &t, fml32buf &in, fml32buf & /*out*/) {
  auto srvgrp = in.get(TA_SRVGRP, 0, "");
  if (srvgrp.empty()) {
    throw std::logic_error("TA_SRVGRP required");
  }
  auto it = std::find_if(t.groups.begin(), t.groups.end(), [&](auto &g) {
    return g.srvgrp == srvgrp;
  });
  bool creating = it == t.groups.end();
  if (creating) {
    if (!is_new(in)) {
      throw std::logic_error(
          "T_GROUP does not exist, TA_STATE=NEW required to create");
    }
    fux::cfg::group g;
    g.srvgrp = srvgrp;
    g.grpno = in.get<long>(TA_GRPNO, 0, 0);
    if (g.grpno == 0) {
      throw std::logic_error("TA_GRPNO required");
    }
    g.lmid = in.get<std::string>(TA_LMID, 0, t.dom.master);
    g.openinfo = in.get<std::string>(TA_OPENINFO, 0, std::string());
    g.closeinfo = in.get<std::string>(TA_CLOSEINFO, 0, std::string());
    g.tmsname = in.get<std::string>(TA_TMSNAME, 0, std::string());
    t.groups.push_back(std::move(g));
  } else {
    if (is_new(in)) {
      throw std::logic_error("T_GROUP already exists");
    }
    auto inv = in.get(TA_STATE, 0, "");
    if (inv == "INV") {
      // the platform rejects invalidating a group that still has servers
      if (std::any_of(t.servers.begin(), t.servers.end(), [&](auto &s) {
            return s.srvgrp == srvgrp;
          })) {
        throw std::logic_error("T_GROUP " + srvgrp +
                               " still has servers, remove them first");
      }
      t.groups.erase(it);
      return;
    }
    if (in.get<long>(TA_GRPNO, 0, 0) > 0) {
      it->grpno = in.get<long>(TA_GRPNO, 0, it->grpno);
    }
    it->lmid = in.get<std::string>(TA_LMID, 0, it->lmid);
    it->openinfo = in.get<std::string>(TA_OPENINFO, 0, it->openinfo);
    it->closeinfo = in.get<std::string>(TA_CLOSEINFO, 0, it->closeinfo);
    it->tmsname = in.get<std::string>(TA_TMSNAME, 0, it->tmsname);
  }
}

void set_server(fux::cfg::tables &t, fml32buf &in, fml32buf & /*out*/) {
  auto srvgrp = in.get(TA_SRVGRP, 0, "");
  auto srvid = in.get<long>(TA_SRVID, 0, 0);
  if (srvgrp.empty() || srvid == 0) {
    throw std::logic_error("TA_SRVGRP and TA_SRVID required");
  }
  auto grp = std::find_if(t.groups.begin(), t.groups.end(), [&](auto &g) {
    return g.srvgrp == srvgrp;
  });
  if (grp == t.groups.end()) {
    throw std::logic_error("Unknown T_GROUP " + srvgrp);
  }
  auto it = std::find_if(t.servers.begin(), t.servers.end(), [&](auto &s) {
    return s.srvgrp == srvgrp && s.srvid == srvid;
  });
  bool creating = it == t.servers.end();
  if (creating) {
    if (!is_new(in)) {
      throw std::logic_error(
          "T_SERVER does not exist, TA_STATE=NEW required to create");
    }
    auto name = in.get(TA_SERVERNAME, 0, "");
    if (name.empty()) {
      throw std::logic_error("TA_SERVERNAME required");
    }
    fux::cfg::server s;
    s.srvgrp = srvgrp;
    s.srvid = srvid;
    s.servername = name;
    t.servers.push_back(std::move(s));
    it = std::prev(t.servers.end());
  } else if (is_new(in)) {
    throw std::logic_error("T_SERVER already exists");
  }

  auto inv = in.get(TA_STATE, 0, "");
  if (!creating && inv == "INV") {
    t.servers.erase(it);
    return;
  }

  it->min = in.get<long>(TA_MIN, 0, it->min);
  it->max = in.get<long>(TA_MAX, 0, it->max);
  it->mindispatchthreads =
      in.get<long>(TA_MINDISPATCHTHREADS, 0, it->mindispatchthreads);
  it->maxdispatchthreads =
      in.get<long>(TA_MAXDISPATCHTHREADS, 0, it->maxdispatchthreads);
  it->clopt = in.get<std::string>(TA_CLOPT, 0, it->clopt);
  it->envfile = in.get<std::string>(TA_ENVFILE, 0, it->envfile);
  it->dependson = in.get<std::string>(TA_DEPENDSON, 0, it->dependson);
  it->rcmd = in.get<std::string>(TA_RCMD, 0, it->rcmd);
  it->servername =
      in.get<std::string>(TA_SERVERNAME, 0, it->servername);
  auto rqaddr = in.get(TA_RQADDR, 0, "");
  if (!rqaddr.empty()) {
    it->rqaddr = rqaddr;
  } else if (it->rqaddr.empty()) {
    it->rqaddr = std::to_string(grp->grpno) + "." + std::to_string(srvid);
  }
  it->grace = in.get<long>(TA_GRACE, 0, it->grace);
  it->maxgen = in.get<long>(TA_MAXGEN, 0, it->maxgen);
  it->sequence = in.get<long>(TA_SEQUENCE, 0, it->sequence);
  it->restart = in.get<std::string>(TA_RESTART, 0, it->restart ? "Y" : "N") == "Y";
  it->replyq = in.get<std::string>(TA_REPLYQ, 0, it->replyq ? "Y" : "N") != "N";
  it->secondaryrq =
      in.get<std::string>(TA_SECONDARYRQ, 0, it->secondaryrq ? "Y" : "N") == "Y";
}

static void t_service_get(fml32buf &in, fml32buf &out) {
  auto &mibcon = getmib();
  auto services = mibcon.services();
  FLDOCC32 oc = 0;
  for (size_t i = 0; i < services.length(); i++) {
    auto &service = services.at(i);
    if (service.state == state_t::INValid) {
      continue;
    }
    if (!filter_matches(in, "T_SERVICE",
                        {{TA_STATE, to_string(service.state)}})) {
      continue;
    }

    out.put(TA_SERVICENAME, oc, service.servicename);
    out.put(TA_STATE, oc, to_string(service.state));
    out.put(TA_AUTOTRAN, oc, service.autotran);
    out.put(TA_LOAD, oc, service.load);
    out.put(TA_PRIO, oc, service.prio);
    out.put(TA_BLOCKTIME, oc, service.blocktime);
    out.put(TA_SVCTIMEOUT, oc, service.svctimeout);
    out.put(TA_TRANTIME, oc, service.trantime);
    out.put(TA_BUFTYPE, oc, service.buftype);
    out.put(TA_ROUTINGNAME, oc, service.routingname);
    out.put(TA_SIGNATURE_REQUIRED, oc, service.signature_required);
    out.put(TA_ENCRYPTION_REQUIRED, oc, service.encryption_required);
    out.put(TA_BUFTYPECONV, oc, service.buftypeconv);
    out.put(TA_CACHINGNAME, oc, service.cachingname);
    oc++;
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
}

static void t_svcgrp_get(fml32buf &in, fml32buf &out) {
  auto &m = getmib();
  auto svcgrp = m.advertisements();
  auto srv = m.servers();
  auto grp = m.groups();
  (void)grp;

  FLDOCC32 oc = 0;
  for (size_t i = 0; i < svcgrp.length(); i++) {
    auto &adv = svcgrp.at(i);
    // unadvertised entries leave the view; suspended ones stay (INA)
    if (adv.state == state_t::INValid && !adv.suspended) {
      continue;
    }
    auto &service = m.services().at(adv.service);
    auto grpidx = m.find_group(srv.at(adv.server).grpno);
    std::string grpname =
        grpidx == mib::badoff ? "" : m.groups().at(grpidx).srvgrp;
    if (!filter_matches(in, "T_SVCGRP",
                        {{TA_SERVICENAME, service.servicename},
                         {TA_GRPNO, (long)srv.at(adv.server).grpno},
                         {TA_STATE, to_string(adv.state)},
                         {TA_LMID, m.mach().lmid},
                         {TA_SVCTYPE, "APP"}})) {
      continue;
    }
    out.put(TA_SERVICENAME, oc, service.servicename);
    out.put(TA_SRVGRP, oc, grpname);
    out.put(TA_GRPNO, oc, srv.at(adv.server).grpno);
    out.put(TA_STATE, oc, to_string(adv.state));
    out.put(TA_AUTOTRAN, oc, service.autotran);
    out.put(TA_LOAD, oc, service.load);
    out.put(TA_PRIO, oc, service.prio);
    out.put(TA_BLOCKTIME, oc, service.blocktime);
    out.put(TA_SVCTIMEOUT, oc, service.svctimeout);
    out.put(TA_TRANTIME, oc, service.trantime);
    out.put(TA_LMID, oc, m.mach().lmid);
    out.put(TA_RQADDR, oc, m.queues().at(adv.queue).rqaddr);
    out.put(TA_SRVID, oc, srv.at(adv.server).srvid);
    out.put(TA_NUMREQ, oc, (long)adv.numreq);
    // Function name if possible char[128]
    out.put(TA_SVCRNAM, oc, adv.routine[0] != '\0' ? adv.routine : "?");
    out.put(TA_BUFTYPE, oc, service.buftype);
    out.put(TA_ROUTINGNAME, oc, service.routingname);
    out.put(TA_SVCTYPE, oc, "APP");
    oc++;
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
}

// live T_GROUP view: ACTIVE when any server of the group is ACTive
static void t_group_get_live(fml32buf &in, fml32buf &out) {
  auto &m = getmib();
  auto groups = m.groups();
  auto servers = m.servers();
  std::string want = in.get<std::string>(TA_SRVGRP, 0, "");
  FLDOCC32 oc = 0;
  for (size_t i = 0; i < groups->len; i++) {
    auto &g = groups[i];
    if (!want.empty() && want != g.srvgrp) {
      continue;
    }
    bool active = false;
    for (size_t j = 0; j < servers.length(); j++) {
      if (servers[j].grpno == g.grpno &&
          servers[j].state == state_t::ACTive) {
        active = true;
        break;
      }
    }
    std::string state = active ? "ACTIVE" : "INACTIVE";
    if (!filter_matches(in, "T_GROUP",
                        {{TA_GRPNO, (long)g.grpno},
                         {TA_LMID, m.mach().lmid},
                         {TA_STATE, state},
                         {TA_CURLMID, m.mach().lmid},
                         {TA_TMSNAME, g.tmsname}})) {
      continue;
    }
    out.put(TA_SRVGRP, oc, g.srvgrp);
    out.put(TA_GRPNO, oc, (long)g.grpno);
    out.put(TA_LMID, oc, m.mach().lmid);
    if (g.openinfo[0] != '\0') {
      out.put(TA_OPENINFO, oc, g.openinfo);
    }
    if (g.tmsname[0] != '\0') {
      out.put(TA_TMSNAME, oc, g.tmsname);
    }
    out.put(TA_STATE, oc, active ? "ACTIVE" : "INACTIVE");
    oc++;
  }
  out.put(TA_OCCURS, 0, (long)oc);
  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_MORE, 0, 0L);
}

// T_CLIENT live view: one row per attached client in the bulletin
// board's accesser table. The platform's class carries per-client
// stats and workstation routing detail this table does not track yet;
// the fields below are the class keys plus the identity attributes.
static void t_client_get(fml32buf &in, fml32buf &out, pid_t selfpid) {
  auto &m = getmib();
  auto accessers = m.accessers();

  auto flags = in.get<long>(TA_FLAGS, 0, 0L);
  bool self_only = (flags & MIB_SELF) != 0 && selfpid != 0;

  FLDOCC32 oc = 0;
  auto servers = m.servers();
  for (size_t i = 0; i < accessers->len; i++) {
    auto &acc = accessers[i];
    if (!acc.valid()) {
      continue;
    }
    // servers run on client slots internally, but the platform keeps
    // them out of T_CLIENT (pinned on 12.2.2)
    bool is_server = false;
    for (size_t j = 0; j < servers->len; j++) {
      if (servers[j].pid == acc.pid) {
        is_server = true;
        break;
      }
    }
    if (is_server) {
      continue;
    }
    if (self_only && acc.pid != selfpid) {
      continue;
    }
    if (!filter_matches(in, "T_CLIENT",
                        {{TA_STATE, "ACT"},
                         {TA_CLTNAME, acc.cltname},
                         {TA_IDLETIME, 0L},
                         {TA_LMID, m.mach().lmid},
                         {TA_PID, (long)acc.pid},
                         {TA_SRVGRP, ""},
                         {TA_USRNAME, acc.usrname},
                         {TA_WSC, ""},
                         {TA_WSH, ""},
                         {TA_WSHCLIENTID, ""}})) {
      continue;
    }
    out.put(TA_PID, oc, (long)acc.pid);
    out.put(TA_CLTNAME, oc, acc.cltname);
    out.put(TA_USRNAME, oc, acc.usrname);
    out.put(TA_LMID, oc, m.mach().lmid);
    out.put(TA_STATE, oc, "ACT");
    out.put(TA_IDLETIME, oc, 0L);
    out.put(TA_TPBLK_ALL, oc, 0L);
    char cid[64];
    snprintf(cid, sizeof(cid), "%ld.%d", (long)acc.pid, acc.rpid);
    out.put(TA_CLIENTID, oc, cid);
    oc++;
  }
  out.put(TA_OCCURS, 0, (long)oc);
  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_MORE, 0, 0L);
}

static void t_server_get(fml32buf &in, fml32buf &out, pid_t selfpid) {
  auto &m = getmib();
  auto servers = m.servers();
  auto groups = m.groups();

  // TA_FLAGS=MIB_SELF restricts the reply to the calling process's own
  // server record (tpadmcall(3c)); on a single-machine domain MIB_LOCAL
  // asks for the local view, which is the only view there is
  auto flags = in.get<long>(TA_FLAGS, 0, 0L);
  bool self_only = (flags & MIB_SELF) != 0 && selfpid != 0;
  // TA_CURRSERVICE answers only with MIB_LOCAL; without the flag the
  // platform omits the field from T_SERVER (pinned on 12.2.2)
  bool local = (flags & MIB_LOCAL) != 0;

  FLDOCC32 oc = 0;
  for (size_t i = 0; i < servers.length(); i++) {
    auto &s = servers.at(i);
    auto g = m.find_group(s.grpno);
    const char *grpname = g == mib::badoff ? "" : groups.at(g).srvgrp;
    if (self_only && s.pid != selfpid) {
      continue;
    }
    std::string state = s.state == state_t::ACTive     ? "ACTIVE"
                        : s.state == state_t::SUSpended ? "SUSPENDED"
                                                        : "INACTIVE";
    if (!filter_matches(in, "T_SERVER",
                        {{TA_SERVERNAME, s.servername},
                         {TA_GRPNO, (long)s.grpno},
                         {TA_STATE, state},
                         {TA_SEQUENCE, (long)s.sequence},
                         {TA_CONV, s.conv ? "Y" : "N"},
                         {TA_RQADDR, m.queues().at(s.rqaddr).rqaddr},
                         {TA_LMID, m.mach().lmid},
                         {TA_PID, (long)s.pid},
                         {TA_SRVGRP, grpname},
                         {TA_SRVID, (long)s.srvid}})) {
      continue;
    }
    out.put(TA_SRVGRP, oc, grpname);
    out.put(TA_GRPNO, oc, (long)s.grpno);
    out.put(TA_SRVID, oc, (long)s.srvid);
    out.put(TA_BASESRVID, oc, (long)s.basesrvid);
    out.put(TA_MIN, oc, (long)s.min);
    out.put(TA_SERVERNAME, oc, s.servername);
    out.put(TA_CLOPT, oc, s.clopt);
    out.put(TA_STATE, oc, state);
    out.put(TA_GENERATION, oc, (long)s.generation);
    out.put(TA_MAXGEN, oc, (long)s.maxgen);
    out.put(TA_RESTART, oc, s.restart ? "Y" : "N");
    out.put(TA_GRACE, oc, s.grace);
    if (s.sequence != 0) {
      out.put(TA_SEQUENCE, oc, (long)s.sequence);
    }
    out.put(TA_RQADDR, oc, m.queues().at(s.rqaddr).rqaddr);
    out.put(TA_PID, oc, (long)s.pid);
    out.put(TA_LMID, oc, m.mach().lmid);
    out.put(TA_RQID, oc, (long)m.queues().at(s.rqaddr).msqid);
    out.put(TA_RPID, oc, (long)s.reply_msqid);
    out.put(TA_NUMREQ, oc, s.numreq);
    out.put(TA_NUMTRAN, oc, s.numtran);
    out.put(TA_NUMTRANABT, oc, s.numtranabt);
    out.put(TA_NUMTRANCMT, oc, s.numtrancmt);
    out.put(TA_NUMENQUEUE, oc, s.numenq);
    out.put(TA_NUMDEQUEUE, oc, s.numdeq);
    if (local) {
      out.put(TA_CURRSERVICE, oc, s.currservice);
    }
    out.put(TA_TOTREQC, oc, s.numreq);
    oc++;
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
  // no pagination: every matching row fits in one reply
  out.put(TA_MORE, 0, 0L);
}

// T_SERVERCTXT live view. Dispatch contexts exist only in
// multithreaded servers; fuxedo servers are single-context, and the
// platform never lists single-context servers in this class (their
// per-context attributes repeat in T_SERVER), so the answer is
// success with zero rows (pinned on 12.2.2)
static void t_serverctxt_get(fml32buf &in, fml32buf &out) {
  (void)in;
  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, 0L);
  out.put(TA_MORE, 0, 0L);
}

// Runtime T_SERVER SET, reached through the .TMIB service while the
// application runs (the platform's C tpadmcall refuses these with
// TPEPROTO; the service applies them, pinned on 12.2.2). TA_STATE
// takes the short forms: ACT boots, INA stops gracefully, DEA kills;
// TA_RESTART/TA_MAXGEN/TA_GRACE update the live entry.
static void t_server_set_live(mib &m, fml32buf &in, fml32buf &out) {
  auto grpname = in.get<std::string>(TA_SRVGRP, 0, "");
  long srvid = in.get<long>(TA_SRVID, 0, -1);
  size_t gidx = grpname.empty() ? mib::badoff : m.group_index(grpname);
  size_t sidx = mib::badoff;
  if (gidx != mib::badoff && srvid != -1) {
    sidx = m.find_server(srvid, m.groups().at(gidx).grpno);
  }
  if (sidx == mib::badoff) {
    throw std::logic_error("SET keys do not match an existing T_SERVER");
  }
  auto &srv = m.servers().at(sidx);
  long timeout = in.get<long>(TA_MIBTIMEOUT, 0, 20);
  if (timeout <= 0) {
    timeout = 20;
  }

  bool updated = false;
  const char *result_state = nullptr;
  auto state = in.get<std::string>(TA_STATE, 0, "");
  // pinned on 12.2.2: the platform accepts the documented long forms
  // (ACTIVE/INACTIVE/DEACTIVATED) and the short ones
  if (!state.empty()) {
    if (state == "ACTIVE") {
      state = "ACT";
    } else if (state == "INACTIVE") {
      state = "INA";
    } else if (state == "DEACTIVATED") {
      state = "DEA";
    }
  }
  if (!state.empty()) {
    if (state == "ACT") {
      if (srv.state != state_t::ACTive || !alive(srv.pid)) {
        // boot the server the way tmboot does
        std::vector<const char *> argv;
        argv.push_back(srv.servername);
        argv.push_back("-g");
        auto grpno = std::to_string(srv.grpno);
        argv.push_back(grpno.c_str());
        argv.push_back("-i");
        auto id = std::to_string(srv.srvid);
        argv.push_back(id.c_str());
        auto clopt = split_clopt(srv.clopt);
        for (auto &tok : clopt) {
          argv.push_back(tok.c_str());
        }
        argv.push_back(nullptr);

        std::ostringstream path;
        path << m.mach().tuxdir << "/bin:" << m.mach().appdir << ":"
             << std::getenv("PATH");
        setenv("PATH", path.str().c_str(), 1);

        pid_t pid = -1;
        {
          auto lock = m.data_lock();
          if (srv.pid != 0 && alive(srv.pid)) {
            pid = 0;  // lost the race against tmboot/BBL
          } else {
            srv.state = state_t::INActive;
            m.reset_server_runtime(sidx);
            pid = fork();
            if (pid == 0) {
              if (freopen("/dev/null", "r", stdin) == nullptr ||
                  freopen("stdout", "a", stdout) == nullptr ||
                  freopen("stderr", "a", stderr) == nullptr) {
                exit(-1);
              }
              if (execvp(srv.servername, (char *const *)&argv[0]) == -1) {
                exit(-1);
              }
            } else if (pid > 0) {
              srv.pid = pid;
            }
          }
        }
        if (pid < 0) {
          throw std::runtime_error("fork failed");
        }
        if (pid > 0) {
          for (long t = 0; t < timeout * 10; t++) {
            if (srv.state == state_t::ACTive) {
              break;
            }
            if (!alive(pid)) {
              break;
            }
            struct timespec req = {0, 100000000};
            nanosleep(&req, nullptr);
          }
          if (srv.state != state_t::ACTive) {
            // clear only our own dead child: a BBL respawn racing the
            // failed boot must not be unpublished
            auto lock = m.data_lock();
            if (srv.pid == pid) {
              srv.pid = 0;
            }
            throw std::runtime_error(std::string("server ") +
                                     srv.servername + " failed to boot");
          }
        }
        updated = true;
        result_state = "ACTIVE";
      }
    } else if (state == "INA") {
      // the TM_MIB contract (pinned on 12.2.2): the shutdown request
      // is queued for the server and the call waits up to
      // TA_MIBTIMEOUT (default 20s) for the orderly exit; a server
      // parked in a service answers TAESYSTEM with TA_STATE=ACTIVE and
      // is left running - the request stays pending and completes when
      // the service returns, no signals are involved
      pid_t pid = 0;
      {
        auto lock = m.data_lock();
        if ((srv.state == state_t::ACTive || srv.state == state_t::SUSpended) &&
            srv.pid != 0 && alive(srv.pid)) {
          m.set_server_advertisements_active(sidx, false);
          m.set_server_state(sidx, state_t::SUSpended);
          srv.shutdown_pending = true;
          pid = srv.pid;
        }
      }
      if (pid != 0) {
        auto &q = m.queues().at(srv.rqaddr);
        fux::fml32buf buf;
        buf.put(TA_SRVID, 0, (long)srv.srvid);
        buf.put(TA_GRPNO, 0, (long)srv.grpno);
        int cd = tpacall_queue(q.msqid, ".stop",
                               reinterpret_cast<char *>(*buf.ptrptr()), 0,
                               TPNOTRAN);
        if (cd == -1 && !srv.is_inactive() && alive(srv.pid)) {
          throw std::runtime_error(std::string("cannot reach server: ") +
                                   tpstrerror(tperrno));
        }
        bool stopped = false;
        for (long t = 0; t < timeout * 10; t++) {
          // the process death, not the state flag, ends the wait: the
          // server sets INActive at the top of its exit path and can
          // run destructors for seconds afterwards, and a boot racing
          // that window meets the still-alive pid with a duplicate
          // refusal (pinned on 12.2.2: the INA reply lands late
          // enough for an immediate tmboot of the same server to
          // succeed)
          if (!alive(srv.pid)) {
            stopped = true;
            break;
          }
          struct timespec req = {0, 100000000};
          nanosleep(&req, nullptr);
        }
        if (cd != -1) {
          // drain the .stop reply so it does not pile up in our queue
          tpgetrply(&cd, reinterpret_cast<char **>(buf.ptrptr()), 0,
                    TPNOTIME | TPNOBLOCK);
        }
        if (stopped) {
          updated = true;
          result_state = "INACTIVE";
        } else {
          // still serving: put the advertisements and the state back;
          // the queued request completes the shutdown once the
          // service returns
          auto lock = m.data_lock();
          m.set_server_advertisements_active(sidx, true);
          m.set_server_state(sidx, state_t::ACTive);
          out.put(TA_ERROR, 0, (long)TAESYSTEM);
          out.put(TA_STATE, 0, "ACTIVE");
          out.put(TA_STATUS, 0,
                  std::string("could not shut down server ") +
                      srv.servername);
          return;
        }
      }
    } else if (state == "DEA") {
      if (srv.state == state_t::ACTive && alive(srv.pid)) {
        {
          auto lock = m.data_lock();
          m.set_server_advertisements_active(sidx, false);
          m.set_server_state(sidx, state_t::INActive);
          kill(srv.pid, SIGKILL);
          srv.pid = 0;
          m.reset_server_runtime(sidx);
        }
        // pinned on 12.2.2: the DEA reply carries no TA_ERROR
        out.put(TA_OCCURS, 0, 1L);
        return;
      }
    } else {
      throw std::logic_error("Invalid TA_STATE value " + state);
    }
  }

  if (in.count(TA_RESTART) > 0) {
    srv.restart = in.get<std::string>(TA_RESTART, 0, "") == "Y";
    updated = true;
    if (srv.restart && srv.maxgen <= 1) {
      out.put(TA_STATUS, 0, "WARNING: RESTART=Y with MAXGEN=1");
    }
  }
  if (in.count(TA_MAXGEN) > 0) {
    srv.maxgen = in.get<long>(TA_MAXGEN, 0, srv.maxgen);
    updated = true;
  }
  if (in.count(TA_GRACE) > 0) {
    srv.grace = in.get<long>(TA_GRACE, 0, srv.grace);
    updated = true;
  }

  out.put(TA_OCCURS, 0, 1L);
  out.put(TA_ERROR, 0, updated ? TAUPDATED : TAOK);
  if (result_state != nullptr) {
    out.put(TA_STATE, 0, result_state);
  }
}

// current bytes in a SysV queue: msgctl does not expose it, but the
// kernel tracks it for the msg_qbytes limit and shows it in
// /proc/sysvipc/msg
static long queue_cbytes(int msqid) {
  std::ifstream in("/proc/sysvipc/msg");
  std::string line;
  std::getline(in, line);  // header
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    long key, id, perms, cbytes;
    if (ls >> key >> id >> perms >> cbytes && id == msqid) {
      return cbytes;
    }
  }
  return 0;
}

static void t_msg_get(fml32buf &in, fml32buf &out) {
  auto &m = getmib();
  auto queues = m.queues();
  FLDOCC32 oc = 0;
  for (size_t i = 0; i < queues.length(); i++) {
    auto &q = queues.at(i);
    if (q.msqid < 0) {
      continue;
    }
    struct msqid_ds ds;
    if (msgctl(q.msqid, IPC_STAT, &ds) == -1) {
      continue;
    }
    if (!filter_matches(in, "T_MSG",
                        {{TA_LMID, m.mach().lmid},
                         {TA_MSGID, (long)q.msqid},
                         {TA_STATE, "ACTIVE"}})) {
      continue;
    }
    out.put(TA_MSGID, oc, (long)q.msqid);
    out.put(TA_LMID, oc, m.mach().lmid);
    out.put(TA_STATE, oc, "ACTIVE");
    out.put(TA_MSG_QNUM, oc, (long)ds.msg_qnum);
    out.put(TA_MSG_QBYTES, oc, (long)ds.msg_qbytes);
    out.put(TA_MSG_LSPID, oc, (long)ds.msg_lspid);
    out.put(TA_MSG_LRPID, oc, (long)ds.msg_lrpid);
    out.put(TA_MSG_CBYTES, oc, queue_cbytes(q.msqid));
    oc++;
  }
  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
  out.put(TA_MORE, 0, 0L);
}

static void t_queue_get(fml32buf &in, fml32buf &out) {
  auto &m = getmib();
  auto queue = m.queues();

  FLDOCC32 oc = 0;
  for (size_t i = 0; i < queue.length(); i++) {
    auto &q = queue.at(i);
    auto &s = m.servers().at(q.server_idx);
    if (!filter_matches(in, "T_QUEUE",
                        {{TA_SERVERNAME, s.servername},
                         {TA_STATE, "ACTIVE"},
                         {TA_LMID, m.mach().lmid},
                         {TA_SOURCE, m.mach().lmid}})) {
      continue;
    }
    out.put(TA_RQADDR, oc, q.rqaddr);
    out.put(TA_SERVERNAME, oc, s.servername);
    auto grpidx = m.find_group(s.grpno);
    out.put(TA_SRVGRP, oc,
            s.srvid == 0 ? m.mach().lmid
                         : grpidx == mib::badoff
                               ? ""
                               : m.groups().at(grpidx).srvgrp);
    out.put(TA_STATE, oc, "ACTIVE");
    out.put(TA_GRACE, oc, s.grace);
    out.put(TA_MAXGEN, oc, s.maxgen);
    out.put(TA_RCMD, oc, s.rcmd);
    out.put(TA_RESTART, oc, s.restart);
    out.put(TA_CONV, oc, to_string(s.conv));
    out.put(TA_LMID, oc, m.mach().lmid);
    out.put(TA_RQID, oc, q.msqid);
    out.put(TA_SERVERCNT, oc, q.servercnt);

    // live depth straight from the kernel queue; single-machine
    // domain, so totals equal the local view (the Oracle MIB defers
    // TA_NQUEUED away only for LDBAL=N or MP)
    long depth = 0;
    if (q.msqid >= 0) {
      struct msqid_ds ds;
      if (msgctl(q.msqid, IPC_STAT, &ds) == 0) {
        depth = (long)ds.msg_qnum;
      }
    }
    out.put(TA_TOTNQUEUED, oc, depth);
    out.put(TA_TOTWKQUEUED, oc, depth);
    out.put(TA_SOURCE, oc, m.mach().lmid);
    out.put(TA_NQUEUED, oc, depth);
    out.put(TA_WKQUEUED, oc, depth);
    oc++;
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
}

// /Q classes are served from the queue folders; they work with and
// without a running application, like the file view. TA_QMCONFIG in the
// request selects the device, falling back to the QMCONFIG environment.
class qm_select {
 public:
  qm_select(const std::string &device) : prev_(fux::util::getenv("QMCONFIG", "")) {
    setenv("QMCONFIG", device.c_str(), 1);
  }
  ~qm_select() {
    if (prev_.empty()) {
      unsetenv("QMCONFIG");
    } else {
      setenv("QMCONFIG", prev_.c_str(), 1);
    }
  }

 private:
  std::string prev_;
};

static std::string qm_device(fml32buf &in) {
  auto device = in.get<std::string>(TA_QMCONFIG, 0, "");
  if (device.empty()) {
    device = fux::util::getenv("QMCONFIG", "");
  }
  if (device.empty()) {
    throw std::logic_error("QMCONFIG not set");
  }
  return device;
}

static long meta_long(const fux::qm::kv &meta, const char *key, long def = 0) {
  auto it = meta.find(key);
  return it == meta.end() ? def : std::stol(it->second);
}

static std::string meta_str(const fux::qm::kv &meta, const char *key) {
  auto it = meta.find(key);
  return it == meta.end() ? "" : it->second;
}

static void t_appqspace_get(fml32buf &in, fml32buf &out) {
  qm_select sel(qm_device(in));
  auto want = in.get<std::string>(TA_APPQSPACENAME, 0, "");
  auto lmid = in.get<std::string>(TA_LMID, 0, "");

  FLDOCC32 oc = 0;
  for (auto &space : fux::qm::list_qspaces()) {
    if (!want.empty() && space != want) {
      continue;
    }
    auto meta = fux::qm::read_meta(fux::qm::qspace_dir(space) /
                                   fux::qm::META_FILE);
    out.put(TA_APPQSPACENAME, oc, space);
    out.put(TA_QMCONFIG, oc, fux::util::getenv("QMCONFIG", ""));
    out.put(TA_LMID, oc, lmid);
    out.put(TA_STATE, oc, "ACT");
    out.put(TA_MAXPAGES, oc, meta_long(meta, "pages"));
    out.put(TA_MAXQUEUES, oc, meta_long(meta, "queues"));
    out.put(TA_MAXTRANS, oc, meta_long(meta, "trans"));
    out.put(TA_MAXPROC, oc, meta_long(meta, "procs"));
    out.put(TA_MAXMSG, oc, meta_long(meta, "messages"));
    out.put(TA_ERRORQNAME, oc, meta_str(meta, "errorq"));
    out.put(TA_BLOCKING, oc, meta_long(meta, "blocking", 16));
    out.put(TA_CURQUEUES, oc, (long)fux::qm::list_queues(space).size());
    oc++;
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
}

static void t_appq_get(fml32buf &in, fml32buf &out) {
  qm_select sel(qm_device(in));
  auto want_space = in.get<std::string>(TA_APPQSPACENAME, 0, "");
  auto want_queue = in.get<std::string>(TA_APPQNAME, 0, "");
  auto lmid = in.get<std::string>(TA_LMID, 0, "");

  FLDOCC32 oc = 0;
  for (auto &space : fux::qm::list_qspaces()) {
    if (!want_space.empty() && space != want_space) {
      continue;
    }
    for (auto &qname : fux::qm::list_queues(space)) {
      if (!want_queue.empty() && qname != want_queue) {
        continue;
      }
      auto meta = fux::qm::read_meta(
          fux::qm::queue_dir(space, qname) / fux::qm::META_FILE);
      out.put(TA_APPQSPACENAME, oc, space);
      out.put(TA_APPQNAME, oc, qname);
      out.put(TA_QMCONFIG, oc, fux::util::getenv("QMCONFIG", ""));
      out.put(TA_LMID, oc, lmid);
      out.put(TA_STATE, oc, "ACT");
      out.put(TA_APPQORDER, oc, meta_str(meta, "order"));
      out.put(TA_OUTOFORDER, oc, meta_str(meta, "outoforder"));
      out.put(TA_MAXRETRIES, oc, meta_long(meta, "retries"));
      out.put(TA_RETRYDELAY, oc, meta_long(meta, "retrydelay"));
      out.put(TA_CMDHW, oc, meta_str(meta, "hi"));
      out.put(TA_CMDLW, oc, meta_str(meta, "lo"));
      out.put(TA_CMD, oc, meta_str(meta, "cmd"));
      out.put(TA_CURMSG,
              oc, (long)fux::qm::list_msgs(space, qname, false).size());
      oc++;
    }
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
}

static void t_appqmsg_get(fml32buf &in, fml32buf &out) {
  qm_select sel(qm_device(in));
  auto want_space = in.get<std::string>(TA_APPQSPACENAME, 0, "");
  auto want_queue = in.get<std::string>(TA_APPQNAME, 0, "");
  auto lmid = in.get<std::string>(TA_LMID, 0, "");

  long t = time(nullptr);
  FLDOCC32 oc = 0;
  for (auto &space : fux::qm::list_qspaces()) {
    if (!want_space.empty() && space != want_space) {
      continue;
    }
    for (auto &qname : fux::qm::list_queues(space)) {
      if (!want_queue.empty() && qname != want_queue) {
        continue;
      }
      for (auto &m : fux::qm::list_msgs(space, qname, false)) {
        out.put(TA_APPQSPACENAME, oc, space);
        out.put(TA_APPQNAME, oc, qname);
        out.put(TA_QMCONFIG, oc, fux::util::getenv("QMCONFIG", ""));
        out.put(TA_LMID, oc, lmid);
        // TA_MSGID is a long field: the numeric sequence part of the id
        auto dot = m.id.find('.');
        out.put(TA_MSGID, oc, std::stol(m.id.substr(dot + 1)));
        out.put(TA_APPQMSGID, oc, m.id);
        out.put(TA_CORRID, oc, m.corrid);
        out.put(TA_PRIORITY, oc, m.priority);
        const char *state = "READY";
        if (m.deqtime > t) {
          state = "TIME";  // waiting for its deq_time
        } else if (m.exptime != 0 && m.exptime <= t) {
          state = "EXP";
        }
        out.put(TA_STATE, oc, state);
        oc++;
      }
    }
  }

  out.put(TA_ERROR, 0, TAOK);
  out.put(TA_OCCURS, 0, oc);
}

}  // namespace

// uid of a process on this machine, -1 when it cannot be read
static uid_t uid_of_pid(pid_t pid) {
  if (pid <= 0) {
    return static_cast<uid_t>(-1);
  }
  std::ifstream st("/proc/" + std::to_string(pid) + "/status");
  std::string line;
  while (std::getline(st, line)) {
    if (line.compare(0, 4, "Uid:") == 0) {
      return static_cast<uid_t>(std::stoul(line.substr(4)));
    }
  }
  return static_cast<uid_t>(-1);
}

// The platform admits runtime MIB changes only from an administrator:
// a client running as the bulletin board's owner (or root) that joined
// with the administrator client name (pinned on 12.2.2: without the
// "tpsysadm" cltname the .TMIB service answers LIBTMIB_CAT:147 even
// for the owner). The calling tpinit CONTEXT carries the name: one
// process may hold several contexts under different names (a tool's
// admin identity next to its monitoring identity), so the name is read
// from the caller's own accesser slot; the pid scan is only a fallback
// for originators without a slot (e.g. WS clients, which the platform
// pins out of runtime SETs anyway)
static bool caller_is_admin(pid_t caller, long caller_slot) {
  auto uid = uid_of_pid(caller);
  if (uid == static_cast<uid_t>(-1)) {
    return false;
  }
  try {
    if (uid != 0 && uid != getmib().owner_uid()) {
      return false;
    }
  } catch (const std::exception &) {
    return false;
  }
  auto &m = getmib();
  auto accessers = m.accessers();
  if (caller_slot >= 0 && static_cast<size_t>(caller_slot) < accessers->len &&
      accessers[caller_slot].pid == caller) {
    return strcmp(accessers[caller_slot].cltname, "tpsysadm") == 0;
  }
  for (size_t i = 0; i < accessers->len; i++) {
    auto &a = accessers[i];
    if (a.pid == caller) {
      return strcmp(a.cltname, "tpsysadm") == 0;
    }
  }
  return false;
}

static int tpadmcall_unfiltered(FBFR32 *inbuf, FBFR32 **outbuf, long /*flags*/,
                                bool via_service, pid_t caller,
                                long caller_slot) {
  return fux::atmi::exception_boundary(
      [&] {
        // the platform requires a preallocated FML32 output buffer and
        // rejects a NULL one before any IPC happens; its previous
        // content is discarded on every call, keeping the allocation
        if (outbuf == nullptr || *outbuf == nullptr) {
          TPERROR(TPEINVAL, "*outbuf must point to an allocated FML32 buffer");
          return -1;
        }
        Finit32(*outbuf, reinterpret_cast<Fbfr32 *>(*outbuf)->size());
        fml32buf in(&inbuf);
        fml32buf out(outbuf);

        auto klass = in.get<std::string>(TA_CLASS, 0, "");
        auto operation = in.get<std::string>(TA_OPERATION, 0, "");

        // MIB failures answer with the error detail in the reply buffer
        // and TPESVCFAIL at the caller (pinned on 12.2.2 via .TMIB)
        if (klass.empty()) {
          out.put(TA_BADFLD, 0, (long)TA_CLASS);
          out.put(TA_ERROR, 0, (long)TAEINVAL);
          out.put(TA_STATUS, 0, "TA_CLASS is missing or empty");
          TPERROR(TPEINVAL, "TA_CLASS is missing or empty");
          return -1;
        }

        try {

        // Runtime T_SERVER/T_GROUP/T_CLIENT views come from the bulletin
        // board when the application is running; otherwise fall through
        // to the file view.
        if ((klass == "T_SERVER" || klass == "T_GROUP" ||
             klass == "T_CLIENT") &&
            operation == "GET") {
          try {
            bool exists = false;
            auto tables = load(&exists);
            if (exists &&
                mib::check_node(tables.dom.ipckey) == node_state::running) {
              if (klass == "T_SERVER") {
                // the requester travels in caller for .TMIB calls and is
                // the calling process itself for direct tpadmcall use
                t_server_get(in, out, via_service ? caller : getpid());
              } else if (klass == "T_CLIENT") {
                t_client_get(in, out, via_service ? caller : getpid());
              } else {
                t_group_get_live(in, out);
              }
              return 0;
            }
          } catch (const std::exception &) {
            // fall through to the file view
          }
        }

        // Domains configuration classes: read views over BDMCONFIG, the
        // shape the TM_MIB documents for T_DM_LOCAL/T_DM_REMOTE and
        // T_DM_TDOMAIN (no cursors: everything answers in one GET, the
        // TA_MORE=0 tail ends cursor loops)
        if (klass == "T_SERVERCTXT" && operation == "GET") {
          t_serverctxt_get(in, out);
          return 0;
        }

        if (klass == "T_DM_LOCAL" || klass == "T_DM_REMOTE" ||
            klass == "T_DM_TDOMAIN") {
          if (operation != "GET" && operation != "GETNEXT") {
            throw std::logic_error("Unsupported TA_OPERATION " + operation);
          }
          auto bdm = fux::util::getenv("BDMCONFIG", "");
          if (bdm.empty()) {
            throw std::runtime_error("BDMCONFIG is not set");
          }
          auto cfg = fux::cfg::dm_load_file(bdm);
          FLDOCC32 oc = 0;
          if (klass == "T_DM_LOCAL") {
            for (auto &l : cfg.locals) {
              out.put(TA_DMACCESSPOINT, oc, l.accesspoint);
              out.put(TA_DMACCESSPOINTID, oc, l.accesspointid);
              out.put(TA_DMTYPE, oc, l.type);
              if (!l.gwgrp.empty()) {
                out.put(TA_DMSRVGROUP, oc, l.gwgrp);
              }
              if (!l.dmtlogdev.empty()) {
                out.put(TA_DMTLOGDEV, oc, l.dmtlogdev);
              }
              out.put(TA_DMTLOGNAME, oc, l.dmtlogname);
              out.put(TA_DMTLOGSIZE, oc, l.dmtlogsize);
              out.put(TA_DMBLOCKTIME, oc, l.blocktime);
              out.put(TA_DMMAXTRAN, oc, l.maxtran);
              out.put(TA_DMMAXRETRY, oc, l.maxretry);
              out.put(TA_DMRETRY_INTERVAL, oc, l.retry_interval);
              out.put(TA_DMCONNECTION_POLICY, oc, l.connection_policy);
              out.put(TA_STATE, oc, "VALID");
              oc++;
            }
          } else if (klass == "T_DM_REMOTE") {
            for (auto &r : cfg.remotes) {
              out.put(TA_DMACCESSPOINT, oc, r.accesspoint);
              out.put(TA_DMACCESSPOINTID, oc, r.accesspointid);
              out.put(TA_DMTYPE, oc, r.type);
              out.put(TA_STATE, oc, "VALID");
              oc++;
            }
          } else {
            for (auto &t : cfg.tdomain) {
              out.put(TA_DMACCESSPOINT, oc, t.accesspoint);
              out.put(TA_DMNWADDR, oc, t.nwaddr);
              out.put(TA_STATE, oc, "VALID");
              oc++;
            }
          }
          out.put(TA_OCCURS, 0, (long)oc);
          out.put(TA_ERROR, 0, TAOK);
          out.put(TA_MORE, 0, 0L);
          return 0;
        }

        if (klass == "T_QUEUE" || klass == "T_SVCGRP" ||
            klass == "T_SERVICE" || klass == "T_MSG") {
          if (operation == "GET") {
            if (klass == "T_MSG") {
              t_msg_get(in, out);
            } else if (klass == "T_QUEUE") {
              t_queue_get(in, out);
            } else if (klass == "T_SVCGRP") {
              t_svcgrp_get(in, out);
            } else {
              t_service_get(in, out);
            }
            return 0;
          }
          throw std::logic_error("Unsupported TA_OPERATION " + operation);
        }

        // /Q classes: served from the queue folders, application need
        // not be running
        if (klass == "T_APPQSPACE" || klass == "T_APPQ" ||
            klass == "T_APPQMSG") {
          if (operation == "GET") {
            if (klass == "T_APPQSPACE") {
              t_appqspace_get(in, out);
            } else if (klass == "T_APPQ") {
              t_appq_get(in, out);
            } else {
              t_appqmsg_get(in, out);
            }
            return 0;
          }
          if (klass == "T_APPQMSG" && operation == "SET") {
            // delete a message by id (TA_STATE=INV + TA_APPQMSGID)
            if (via_service && !caller_is_admin(caller, caller_slot)) {
              out.put(TA_ERROR, 0, (long)TAEPERM);
              out.put(TA_STATUS, 0, "SET requires an administrator client");
              TPERROR(TPEPERM, "SET requires an administrator client");
              return -1;
            }
            if (in.get<std::string>(TA_STATE, 0, "") != "INV") {
              throw std::logic_error("T_APPQMSG SET supports TA_STATE=INV");
            }
            auto space = in.get<std::string>(TA_APPQSPACENAME, 0, "");
            auto qname = in.get<std::string>(TA_APPQNAME, 0, "");
            auto id = in.get<std::string>(TA_APPQMSGID, 0, "");
            if (space.empty() || qname.empty() || id.empty()) {
              throw std::logic_error(
                  "T_APPQMSG delete needs TA_APPQSPACENAME, TA_APPQNAME and "
                  "TA_APPQMSGID");
            }
            if (!fux::qm::delete_msg(space, qname, id)) {
              throw std::logic_error("no such message " + id);
            }
            out.put(TA_OCCURS, 0, 1L);
            out.put(TA_ERROR, 0, (long)TAUPDATED);
            return 0;
          }
          throw std::logic_error("Unsupported TA_OPERATION " + operation);
        }

        bool exists = false;
        auto tables = load(&exists);

        if (operation == "GET") {
          if (!exists) {
            throw std::runtime_error("No TUXCONFIG at " +
                                     fux::util::getenv("TUXCONFIG", ""));
          }
          if (via_service &&
              (klass == "T_SERVER" || klass == "T_GROUP")) {
            getnext(tables, klass, in, out);
            out.put(TA_ERROR, 0, TAOK);
            offline_more(tables, klass, out);
            return 0;
          }
          bool running =
              mib::check_node(tables.dom.ipckey) == node_state::running;
          if (klass == "T_DOMAIN") {
            get_domain(tables, out, running);
          } else if (klass == "T_MACHINE") {
            get_machine(tables, out, running);
          } else if (klass == "T_GROUP") {
            FLDOCC32 oc = 0;
            for (auto &g : tables.groups) {
              if (!filter_matches(in, "T_GROUP",
                                  {{TA_GRPNO, (long)g.grpno},
                                   {TA_LMID, g.lmid},
                                   {TA_STATE, STATE_INA},
                                   {TA_CURLMID, g.lmid},
                                   {TA_TMSNAME, g.tmsname}})) {
                continue;
              }
              get_group(g, oc++, out);
            }
            out.put(TA_OCCURS, 0, (long)oc);
            out.put(TA_ERROR, 0, TAOK);
            out.put(TA_MORE, 0, 0L);
            return 0;
          } else if (klass == "T_SERVER") {
            FLDOCC32 oc = 0;
            for (size_t at = 0; at < server_instance_count(tables); at++) {
              auto instance = server_instance(tables, at);
              if (filter_matches(in, "T_SERVER",
                                 server_filter_values(tables, instance))) {
                get_server_instance(tables, at, oc++, out);
              }
            }
            out.put(TA_OCCURS, 0, (long)oc);
            out.put(TA_ERROR, 0, TAOK);
            out.put(TA_MORE, 0, 0L);
            return 0;
          } else {
            throw std::logic_error("Unsupported TA_CLASS " + klass);
          }
          out.put(TA_OCCURS, 0, 1L);
          out.put(TA_ERROR, 0, TAOK);
          out.put(TA_MORE, 0, 0L);
          return 0;
        }

        if (operation == "GETNEXT") {
          if (!exists) {
            throw std::runtime_error("No TUXCONFIG at " +
                                     fux::util::getenv("TUXCONFIG", ""));
          }
          getnext(tables, klass, in, out);
          out.put(TA_ERROR, 0, TAOK);
          offline_more(tables, klass, out);
          return 0;
        }

        if (operation == "SET") {
          // Runtime configuration from a plain client is refused with
          // TPEPROTO like the platform's C tpadmcall; the .TMIB service
          // applies T_SERVER SETs to the running application (pinned on
          // 12.2.2). Offline (no bulletin board) SETs keep operating on
          // the TUXCONFIG file.
          bool running = false;
          try {
            bool exists = false;
            auto tables = load(&exists);
            running = exists &&
                      mib::check_node(tables.dom.ipckey) == node_state::running;
          } catch (const std::exception &) {
            // no readable TUXCONFIG: fall through to the offline path,
            // which reports the real problem
          }
          if (running) {
            if (via_service && klass == "T_SERVER") {
              if (!caller_is_admin(caller, caller_slot)) {
                out.put(TA_ERROR, 0, (long)TAEPERM);
                out.put(TA_STATUS, 0,
                        "SET requires an administrator client");
                TPERROR(TPEPERM, "SET requires an administrator client");
                return -1;
              }
              t_server_set_live(getmib(), in, out);
              return 0;
            }
            out.put(TA_ERROR, 0, (long)TAEPROTO);
            out.put(TA_STATUS, 0,
                    "SET on a running application requires the .TMIB "
                    "service");
            TPERROR(TPEPROTO, "SET not allowed while the application is running");
            return -1;
          }
          if (klass == "T_DOMAIN") {
            set_domain(tables, exists, in, out);
          } else if (!exists) {
            throw std::logic_error("Create T_DOMAIN before " + klass);
          } else if (klass == "T_GROUP") {
            set_group(tables, in, out);
          } else if (klass == "T_SERVER") {
            set_server(tables, in, out);
          } else {
            throw std::logic_error("Unsupported TA_CLASS " + klass);
          }
          save(tables);
          out.put(TA_OCCURS, 0, 1L);
          out.put(TA_ERROR, 0, TAOK);
          return 0;
        }

        throw std::logic_error("Unsupported TA_OPERATION " + operation);
        } catch (const std::logic_error &e) {
          out.put(TA_ERROR, 0, (long)TAEINVAL);
          out.put(TA_STATUS, 0, e.what());
          // MIB semantic failures answer TPEMIB on the direct API (the
          // .TMIB path turns the -1 into TPESVCFAIL with the detail in
          // TA_STATUS), pinned on 12.2.2
          TPERROR(TPEMIB, "%s", e.what());
          return -1;
        } catch (const std::exception &e) {
          out.put(TA_ERROR, 0, (long)TAESYSTEM);
          out.put(TA_STATUS, 0, e.what());
          throw;
        }
      },
      -1);
}

static int tpadmcall_impl(FBFR32 *inbuf, FBFR32 **outbuf, long flags,
                          bool via_service, pid_t caller, long caller_slot) {
  int rc = tpadmcall_unfiltered(inbuf, outbuf, flags, via_service, caller,
                                caller_slot);
  if (rc != 0) {
    return rc;
  }

  auto klass = Ffind32(inbuf, TA_CLASS, 0, nullptr);
  if (klass != nullptr && Fchg32(*outbuf, TA_CLASS, 0, klass, 0) == -1) {
    return -1;
  }

  auto count = Foccur32(inbuf, TA_FILTER);
  if (count <= 0) {
    return 0;
  }
  std::vector<FLDID32> keep = {TA_ERROR, TA_MORE, TA_OCCURS, TA_CURSOR,
                               TA_CLASS};
  for (FLDOCC32 oc = 0; oc < count; oc++) {
    long fieldid;
    if (Fget32(inbuf, TA_FILTER, oc, reinterpret_cast<char *>(&fieldid),
               nullptr) == -1) {
      return -1;
    }
    keep.push_back(static_cast<FLDID32>(fieldid));
  }
  keep.push_back(BADFLDID);
  return Fproj32(*outbuf, keep.data()) == -1 ? -1 : 0;
}

int tpadmcall(FBFR32 *inbuf, FBFR32 **outbuf, long flags) {
  // the platform allows the reply to land in the request buffer; this
  // implementation clears the reply buffer up front, so the two are
  // decoupled with a copy first (pinned: OTPTuxConfigSelf-style callers
  // pass the same TPINIT-adjacent buffer for in and out)
  if (inbuf != nullptr && outbuf != nullptr && *outbuf == inbuf) {
    auto *copy = (FBFR32 *)tpalloc(const_cast<char *>("FML32"), NULL, Fsizeof32(inbuf));
    if (copy == nullptr) {
      TPERROR(TPESYSTEM, "tpalloc failed");
      return -1;
    }
    if (Fcpy32(copy, inbuf) == -1) {
      tpfree(reinterpret_cast<char *>(copy));
      TPERROR(TPESYSTEM, "Fcpy32 failed");
      return -1;
    }
    int rc = tpadmcall_impl(copy, outbuf, flags, false, 0, -1);
    tpfree(reinterpret_cast<char *>(copy));
    return rc;
  }
  return tpadmcall_impl(inbuf, outbuf, flags, false, 0, -1);
}

namespace fux {
// the .TMIB service entry: same dispatch, but runtime T_SERVER SETs
// are applied to the live application instead of refused. `caller`
// is the requesting process (svcinfo cltid) for the admin check,
// `caller_slot` its accesser slot so the check reads the calling
// tpinit context's cltname
int tpadmcall_service(FBFR32 *inbuf, FBFR32 **outbuf, long flags,
                      pid_t caller, long caller_slot) {
  return tpadmcall_impl(inbuf, outbuf, flags, true, caller, caller_slot);
}
}  // namespace fux
