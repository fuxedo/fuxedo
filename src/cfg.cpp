// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <cstdlib>
#include <algorithm>

#include "cfg.h"
#include <ostream>

#include "mib.h"
#include "misc.h"
#include "routing.h"

namespace fux::cfg {

namespace {

long to_long(const std::string &value, const std::string &key, long min,
             long max, long defvalue) {
  if (value.empty()) {
    return defvalue;
  }
  try {
    auto n = std::stol(value);
    if (n < min || n > max) {
      throw std::out_of_range(key + " out of range");
    }
    return n;
  } catch (const std::invalid_argument &) {
    throw std::out_of_range(key + " is not a number: " + value);
  }
}

std::string param(const ubb_params &params, const std::string &key) {
  auto it = params.find(key);
  return it == params.end() ? "" : it->second;
}

// the platform pads RESOURCES keys with tabs so every value starts
// at column 16
std::string reskey(const std::string &key) {
  std::string out = key;
  long col = static_cast<long>(key.size());
  do {
    out += '\t';
    col = (col / 8 + 1) * 8;
  } while (col < 16);
  return out;
}

}  // namespace

tables build(const ubbconfig &ubb) {
  tables t;

  auto ipckey = ubb.resources.find("IPCKEY");
  if (ipckey == ubb.resources.end()) {
    throw std::out_of_range("IPCKEY required");
  }
  try {
    t.dom.ipckey = std::stoul(ipckey->second);
  } catch (const std::invalid_argument &) {
    throw std::out_of_range("IPCKEY is not a number: " + ipckey->second);
  }

  t.dom.master = param(ubb.resources, "MASTER");
  t.dom.model = param(ubb.resources, "MODEL");
  if (t.dom.model.empty()) {
    t.dom.model = "SHM";
  }
  t.dom.domainid = param(ubb.resources, "DOMAINID");
  t.dom.ldbal = param(ubb.resources, "LDBAL");
  if (t.dom.ldbal.empty()) {
    t.dom.ldbal = "N";
  }
  t.dom.maxservers = to_long(param(ubb.resources, "MAXSERVERS"),
                                "MAXSERVERS", 1, 8192, 50);
  t.dom.maxservices = to_long(param(ubb.resources, "MAXSERVICES"),
                                 "MAXSERVICES", 1, 1048575, 100);
  t.dom.maxgroups =
      to_long(param(ubb.resources, "MAXGROUPS"), "MAXGROUPS", 1, 32768, 100);
  t.dom.maxaccessers = to_long(param(ubb.resources, "MAXACCESSERS"),
                                  "MAXACCESSERS", 1, 32768, 50);
  // every server instance and every attached client needs a queue
  // besides the BBL's own; default the table to cover the configured
  // ceiling so a full server set plus clients never overflows it
  // (an overflow kills the BBL silently at boot)
  long default_queues = t.dom.maxservers + t.dom.maxaccessers + 16;
  t.dom.maxqueues = to_long(param(ubb.resources, "MAXQUEUES"),
                            "MAXQUEUES", 1, 8192, default_queues);
  t.dom.notify = param(ubb.resources, "NOTIFY");
  t.dom.sanityscan = param(ubb.resources, "SANITYSCAN");
  t.dom.security = param(ubb.resources, "SECURITY");
  t.dom.maxgtt = static_cast<uint16_t>(
      to_long(param(ubb.resources, "MAXGTT"), "MAXGTT", 0, 32768, 0));
  t.dom.svctimeout = to_long(param(ubb.resources, "SVCTIMEOUT"),
                             "SVCTIMEOUT", 0, 2147483647, 0);

  if (ubb.machines.size() != 1) {
    throw std::logic_error("Exactly one MACHINE entry supported");
  }
  auto &mach = ubb.machines[0];
  t.mach.pmid = mach.first;
  t.mach.lmid = param(mach.second, "LMID");
  t.mach.appdir = param(mach.second, "APPDIR");
  t.mach.tuxconfig = param(mach.second, "TUXCONFIG");
  t.mach.tuxdir = param(mach.second, "TUXDIR");
  t.mach.ulogpfx = param(mach.second, "ULOGPFX");
  t.mach.tlogdevice = param(mach.second, "TLOGDEVICE");
  t.mach.envfile = param(mach.second, "ENVFILE");

  t.mach.blocktime = ubb_blocktime_ms(ubb.resources);

  for (auto &grpconf : ubb.groups) {
    group g;
    g.srvgrp = grpconf.first;
    g.grpno = to_long(param(grpconf.second, "GRPNO"), "GRPNO", 1, 30000, 0);
    if (g.grpno == 0) {
      throw std::out_of_range("GRPNO required");
    }
    g.lmid = param(grpconf.second, "LMID");
    g.openinfo = param(grpconf.second, "OPENINFO");
    g.closeinfo = param(grpconf.second, "CLOSEINFO");
    g.tmsname = param(grpconf.second, "TMSNAME");
    g.tmscount = to_long(param(grpconf.second, "TMSCOUNT"), "TMSCOUNT", 1,
                         100, 0);
    // materialize the platform default (3) so the unloaded text names
    // the effective count
    if (g.tmscount == 0) {
      g.tmscount = 3;
    }
    t.groups.push_back(std::move(g));
  }

  for (auto &srvconf : ubb.servers) {
    server s;
    s.servername = srvconf.first;
    s.srvgrp = param(srvconf.second, "SRVGRP");
    s.srvid = to_long(param(srvconf.second, "SRVID"), "SRVID", 1, 30000, 0);
    if (s.srvid == 0) {
      throw std::out_of_range("SRVID required");
    }
    s.min = to_long(param(srvconf.second, "MIN"), "MIN", 1, 1000, 1);
    // MAX defaults to MIN, like the platform: MIN=2 alone boots two
    s.max = to_long(param(srvconf.second, "MAX"), "MAX", 1, 1000, s.min);
    s.mindispatchthreads = to_long(param(srvconf.second, "MINDISPATCHTHREADS"),
                                   "MINDISPATCHTHREADS", 1, 1000, 1);
    s.maxdispatchthreads = to_long(param(srvconf.second, "MAXDISPATCHTHREADS"),
                                   "MAXDISPATCHTHREADS", 1, 1000, 1);
    s.clopt = param(srvconf.second, "CLOPT");
    if (s.clopt.empty()) {
      s.clopt = "-A";
    }
    s.envfile = param(srvconf.second, "ENVFILE");
    s.dependson = param(srvconf.second, "DEPENDSON");
    s.sequence = to_long(param(srvconf.second, "SEQUENCE"), "SEQUENCE", 1,
                         9999, 0);
    s.rcmd = param(srvconf.second, "RCMD");
    s.rqaddr = param(srvconf.second, "RQADDR");
    s.grace = to_long(param(srvconf.second, "GRACE"), "GRACE", 0, 86400, 86400);
    s.maxgen = to_long(param(srvconf.second, "MAXGEN"), "MAXGEN", 1, 1000, 1);
    s.threadstacksize =
        to_long(param(srvconf.second, "THREADSTACKSIZE"), "THREADSTACKSIZE", 0,
                100000000, 0);
    s.restart = param(srvconf.second, "RESTART") == "Y";
    s.replyq = param(srvconf.second, "REPLYQ") != "N";
    s.secondaryrq = param(srvconf.second, "SECONDARYRQ") == "Y";
    auto grp = std::find_if(t.groups.begin(), t.groups.end(), [&](auto &g) {
      return g.srvgrp == s.srvgrp;
    });
    if (s.srvgrp.empty() || grp == t.groups.end()) {
      throw std::out_of_range("Unknown SRVGRP " + s.srvgrp);
    }
    if (s.rqaddr.empty()) {
      char rq[24];
      snprintf(rq, sizeof rq, "%05d.%05d", grp->grpno, s.srvid);
      s.rqaddr = rq;
    }
    t.servers.push_back(std::move(s));
  }

  for (auto &rtconf : ubb.routing) {
    routing r;
    r.name = rtconf.first;
    r.field = param(rtconf.second, "FIELD");
    r.buftype = param(rtconf.second, "BUFTYPE");
    r.ranges = param(rtconf.second, "RANGES");
    if (r.field.empty() || r.buftype.empty() || r.ranges.empty()) {
      throw std::out_of_range("ROUTING entry " + r.name +
                              " requires FIELD, BUFTYPE and RANGES");
    }
    try {
      fux::routing::parse_ranges(r.ranges);
    } catch (const std::runtime_error &e) {
      throw std::out_of_range("ROUTING entry " + r.name +
                              " contains an invalid RANGES value");
    }
    t.routings.push_back(std::move(r));
  }

  for (auto &svcconf : ubb.services) {
    service s;
    s.servicename = svcconf.first;
    if (s.servicename.empty()) {
      throw std::out_of_range("SERVICES entry without a name");
    }
    if (std::find_if(t.services.begin(), t.services.end(), [&](auto &o) {
          return o.servicename == s.servicename;
        }) != t.services.end()) {
      throw std::out_of_range("Duplicate service " + s.servicename);
    }
    s.svctimeout =
        to_long(param(svcconf.second, "SVCTIMEOUT"), "SVCTIMEOUT", 0,
                2147483647, 0);
    s.load = to_long(param(svcconf.second, "LOAD"), "LOAD", 1, 100, 50);
    s.prio = to_long(param(svcconf.second, "PRIO"), "PRIO", 1, 100, 50);
    s.autotran = param(svcconf.second, "AUTOTRAN") == "Y" ? "Y" : "N";
    s.trantime =
        to_long(param(svcconf.second, "TRANTIME"), "TRANTIME", 0, 2147483647, 30);
    s.blocktime =
        to_long(param(svcconf.second, "BLOCKTIME"), "BLOCKTIME", 0, 2147483647, 0);
    s.buftype = param(svcconf.second, "BUFTYPE");
    if (s.buftype.empty()) {
      s.buftype = "ALL";
    }
    s.routingname = param(svcconf.second, "ROUTING");
    if (!s.routingname.empty() &&
        std::find_if(t.routings.begin(), t.routings.end(), [&](auto &o) {
          return o.name == s.routingname;
        }) == t.routings.end()) {
      throw std::out_of_range("Unknown ROUTING " + s.routingname);
    }
    t.services.push_back(std::move(s));
  }

  return t;
}

std::string emit(const tables &t) {
  std::string out;

  out += "*RESOURCES\n";
  out += reskey("IPCKEY") + std::to_string(t.dom.ipckey) + "\n";
  if (!t.dom.master.empty()) {
    out += reskey("MASTER") + "\"" + t.dom.master + "\"\n";
  }
  if (!t.dom.domainid.empty()) {
    out += reskey("DOMAINID") + "\"" + t.dom.domainid + "\"\n";
  }
  out += reskey("MAXACCESSERS") + std::to_string(t.dom.maxaccessers) + "\n";
  if (t.dom.maxgtt != 0) {
    out += reskey("MAXGTT") + std::to_string(t.dom.maxgtt) + "\n";
  }
  out += reskey("MAXGROUPS") + std::to_string(t.dom.maxgroups) + "\n";
  out += reskey("MAXQUEUES") + std::to_string(t.dom.maxqueues) + "\n";
  out += reskey("MAXSERVERS") + std::to_string(t.dom.maxservers) + "\n";
  out += reskey("MAXSERVICES") + std::to_string(t.dom.maxservices) + "\n";
  out += reskey("MODEL") + t.dom.model + "\n";
  out += reskey("LDBAL") + t.dom.ldbal + "\n";
  if (!t.dom.notify.empty()) {
    out += reskey("NOTIFY") + "\"" + t.dom.notify + "\"\n";
  }
  if (!t.dom.sanityscan.empty()) {
    out += reskey("SANITYSCAN") + t.dom.sanityscan + "\n";
  }
  if (!t.dom.security.empty()) {
    out += reskey("SECURITY") + t.dom.security + "\n";
  }
  if (t.dom.svctimeout != 0) {
    out += reskey("SVCTIMEOUT") + std::to_string(t.dom.svctimeout) + "\n";
  }

  out += "\n*MACHINES\n";
  out += "\"" + t.mach.pmid + "\"\tLMID=\"" + t.mach.lmid + "\"\n";
  if (!t.mach.tuxconfig.empty()) {
    out += "\tTUXCONFIG=\"" + t.mach.tuxconfig + "\"\n";
  }
  if (!t.mach.tuxdir.empty()) {
    out += "\tTUXDIR=\"" + t.mach.tuxdir + "\"\n";
  }
  if (!t.mach.appdir.empty()) {
    out += "\tAPPDIR=\"" + t.mach.appdir + "\"\n";
  }
  if (!t.mach.tlogdevice.empty()) {
    out += "\tTLOGDEVICE=\"" + t.mach.tlogdevice + "\"\n";
  }
  if (!t.mach.ulogpfx.empty()) {
    out += "\tULOGPFX=\"" + t.mach.ulogpfx + "\"\n";
  }
  if (!t.mach.envfile.empty()) {
    out += "\tENVFILE=\"" + t.mach.envfile + "\"\n";
  }

  if (!t.groups.empty()) {
    out += "\n*GROUPS\n";
    for (auto &g : t.groups) {
      out += "\"" + g.srvgrp + "\"\tLMID=\"" + g.lmid +
             "\"\tGRPNO=" + std::to_string(g.grpno) + "\n";
      if (!g.openinfo.empty()) {
        out += "\tOPENINFO=\"" + g.openinfo + "\"\n";
      }
      if (!g.closeinfo.empty()) {
        out += "\tCLOSEINFO=\"" + g.closeinfo + "\"\n";
      }
      if (!g.tmsname.empty()) {
        out += "\tTMSNAME=\"" + g.tmsname + "\"\n";
      }
      out += "\tTMSCOUNT=" + std::to_string(g.tmscount) + "\n";
      out += "\tMRM=N\n";
    }
  }

  if (!t.servers.empty()) {
    out += "\n*SERVERS\n";
    for (auto &s : t.servers) {
      out += "\"" + s.servername + "\"\tSRVGRP=\"" + s.srvgrp +
             "\"\tSRVID=" + std::to_string(s.srvid) + "\n";
      if (!s.dependson.empty()) {
        out += "\tDEPENDSON=\"" + s.dependson + "\"\n";
      }
      out += "\tCLOPT=\"" + s.clopt + "\"\n";
      if (!s.envfile.empty()) {
        out += "\tENVFILE=\"" + s.envfile + "\"\n";
      }
      if (s.sequence != 0) {
        out += "\tSEQUENCE=" + std::to_string(s.sequence) + "\n";
      }
      out += "\tRQADDR=\"" + s.rqaddr + "\"\n";
      out += "\tREPLYQ=" + std::string(s.replyq ? "Y" : "N") +
             "\tSECONDARYRQ=" + (s.secondaryrq ? "Y" : "N") + "\n";
      if (!s.rcmd.empty()) {
        out += "\tRCMD=\"" + s.rcmd + "\"\n";
      }
      out += "\tMAXGEN=" + std::to_string(s.maxgen) +
             "\tGRACE=" + std::to_string(s.grace) +
             "\tRESTART=" + (s.restart ? "Y" : "N") + "\n";
      out += "\tMIN=" + std::to_string(s.min) + "\tMAX=" + std::to_string(s.max) +
             "\tMINDISPATCHTHREADS=" + std::to_string(s.mindispatchthreads) +
             "\tMAXDISPATCHTHREADS=" + std::to_string(s.maxdispatchthreads);
      if (s.threadstacksize != 0) {
        out += "\tTHREADSTACKSIZE=" + std::to_string(s.threadstacksize);
      }
      out += "\n";
    }
  }

  if (!t.services.empty()) {
    out += "\n*SERVICES\n";
    for (auto &s : t.services) {
      out += "\"" + s.servicename + "\"\n";
      out += "\tLOAD=" + std::to_string(s.load) +
             "\tPRIO=" + std::to_string(s.prio) + "\n";
      out += "\tBUFTYPE=\"" + s.buftype + "\"\n";
      if (!s.routingname.empty()) {
        out += "\tROUTING=\"" + s.routingname + "\"\n";
      }
      out += "\tTRANTIME=" + std::to_string(s.trantime) + "\n";
      out += "\tAUTOTRAN=" + s.autotran + "\n";
      out += "\tSVCTIMEOUT=" + std::to_string(s.svctimeout) + "\n";
      out += "\tBLOCKTIME=" + std::to_string(s.blocktime) + "\n";
    }
  }

  if (!t.routings.empty()) {
    out += "\n*ROUTING\n";
    for (auto &r : t.routings) {
      out += "\"" + r.name + "\"\n";
      out += "\tFIELD=\"" + r.field + "\"\n";
      out += "\tRANGES=\"" + r.ranges + "\"\n";
      out += "\tBUFTYPE=\"" + r.buftype + "\"\n";
    }
  }

  return out;
}


void print_sizing(std::ostream &out, const tables &t) {
  auto nearest64 = [](size_t n) { return (n + 63) / 64 * 64; };

  size_t shm = nearest64(sizeof(mibmem)) +
               nearest64(t.dom.maxservers * sizeof(::server)) +
               nearest64(t.dom.maxqueues * sizeof(::fux_queue)) +
               nearest64(t.dom.maxservices * sizeof(::service)) +
               nearest64(size_t(t.dom.maxservers) * t.dom.maxservices *
                         sizeof(::advertisement)) +
               nearest64(t.dom.maxgroups * sizeof(::group)) +
               nearest64(t.dom.maxaccessers * sizeof(accesser)) +
               65536;  // transactions and future growth
  auto kb = (shm + 1023) / 1024;

  long semmns = 1;   // one main semaphore
  long semmsl = 1;   // one semaphore per array
  long semmni = 1;   // one array
  long msgmni = t.dom.maxqueues + t.dom.maxservers + t.dom.maxaccessers + 1;

  out << "Ipc sizing (minimum /T values only) ...\n\n";
  out << "\t\tFixed Minimums Per Node\n\n";
  out << "SHMMIN:\t1\n";
  out << "SHMALL:\t1\n";
  out << "SEMMAP:\tSEMMNI\n\n";
  out << "\t\tVariable Minimums Per Node\n\n";
  out << "Node\t\tSEMMNS\tSEMMSL\tSEMMSL\tSEMMNI\tMSGMNI\tMSGMAP\tSHMSEG\n";
  out << "------\t\t------\t------\t------\t------\t------\t------\t------\n";
  out << t.mach.pmid << '\t' << '\t' << semmns << '\t' << semmsl << '\t'
      << semmsl << '\t' << semmni << '\t' << msgmni << '\t' << msgmni
      << '\t' << kb << "K\n\n";
  out << "The number of expected application clients per node should\n";
  out << "be added to each MSGMNI value.\n";
}

}  // namespace fux::cfg
