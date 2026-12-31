#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <cstdint>
#include <string>
#include <vector>

#include "ubb.h"

namespace fux::cfg {

struct domain {
  uint32_t ipckey = 0;
  std::string master;
  std::string model = "SHM";
  std::string domainid;
  std::string ldbal = "N";
  uint16_t maxaccessers = 50;
  uint16_t maxservers = 50;
  uint16_t maxservices = 100;
  uint16_t maxgroups = 100;
  uint16_t maxqueues = 50;
  // accepted and carried through for configuration fidelity; fuxedo
  // implements the underlying mechanics differently (signal-based
  // notification rides the reply queue, BB sanityscan is the BBL
  // watchdog, transaction table sizing is fixed)
  std::string notify;
  std::string sanityscan;
  uint16_t maxgtt = 0;
  // SECURITY level; carried through so an unload/reload round trip
  // answers the 22.x loader's SECURITY requirement. Empty when the
  // source config omitted the key (loadable on 12.x, refused on 22.x)
  std::string security;
  // SVCTIMEOUT default (seconds) for services that do not set their
  // own in *SERVICES; 0 = no timeout, like the platform
  long svctimeout = 0;
};

struct machine {
  std::string pmid;
  std::string lmid;
  std::string appdir;
  std::string tuxconfig;
  std::string tuxdir;
  std::string ulogpfx;
  std::string tlogdevice;
  std::string envfile;
  long blocktime = 0;  // milliseconds
};

struct group {
  std::string srvgrp;
  std::string lmid;
  uint16_t grpno = 0;
  std::string openinfo;
  std::string closeinfo;
  std::string tmsname;
  long tmscount = 3;  // effective count, resolved at parse; the
                      // platform default is 3, like its unload

  bool operator==(const group &o) const {
    return srvgrp == o.srvgrp && lmid == o.lmid && grpno == o.grpno &&
           openinfo == o.openinfo && closeinfo == o.closeinfo &&
           tmsname == o.tmsname && tmscount == o.tmscount;
  }
};

struct server {
  std::string srvgrp;
  std::string servername;
  uint16_t srvid = 0;
  uint16_t min = 1;
  uint16_t max = 1;
  uint16_t mindispatchthreads = 1;
  uint16_t maxdispatchthreads = 1;
  std::string clopt = "-A";
  std::string envfile;
  std::string dependson;
  std::string rcmd;
  std::string rqaddr;
  long grace = 86400;
  uint16_t maxgen = 1;
  long threadstacksize = 0;
  bool restart = false;
  bool replyq = true;  // REPLYQ=N unsupported for now
  bool secondaryrq = false;
  bool autostart = true;
  uint16_t sequence = 0;  // SEQUENCE, 0 = unset

  bool operator==(const server &o) const {
    return srvgrp == o.srvgrp && servername == o.servername &&
           srvid == o.srvid && min == o.min && max == o.max &&
           mindispatchthreads == o.mindispatchthreads &&
           maxdispatchthreads == o.maxdispatchthreads && clopt == o.clopt &&
           envfile == o.envfile && dependson == o.dependson &&
           rcmd == o.rcmd && rqaddr == o.rqaddr && grace == o.grace &&
           maxgen == o.maxgen && threadstacksize == o.threadstacksize &&
           restart == o.restart && replyq == o.replyq &&
           secondaryrq == o.secondaryrq && autostart == o.autostart &&
           sequence == o.sequence;
  }
};

struct routing {
  std::string name;
  std::string field;
  std::string buftype;
  std::string ranges;

  bool operator==(const routing &o) const {
    return name == o.name && field == o.field && buftype == o.buftype &&
           ranges == o.ranges;
  }
};

// a *SERVICES entry: the name plus the modeled tuning parameters
struct service {
  std::string servicename;
  long svctimeout = 0;
  long load = 50;
  long prio = 50;
  std::string autotran = "N";
  long trantime = 30;
  long blocktime = 0;
  std::string buftype = "ALL";
  std::string routingname;

  bool operator==(const service &o) const {
    return servicename == o.servicename && svctimeout == o.svctimeout &&
           load == o.load && prio == o.prio && autotran == o.autotran &&
           trantime == o.trantime && blocktime == o.blocktime &&
           buftype == o.buftype && routingname == o.routingname;
  }
};

struct tables {
  domain dom;
  machine mach;
  std::vector<group> groups;
  std::vector<server> servers;
  std::vector<service> services;
  std::vector<routing> routings;
};

// Parses and validates a ubbconfig into typed tables. Throws
// std::out_of_range/std::logic_error with a message on invalid input.
tables build(const ubbconfig &ubb);

// Serializes tables back to UBBCONFIG text. Output is regenerated and
// normalized: only modeled fields are emitted, original comments and
// unknown parameters are dropped.
std::string emit(const tables &t);

// Prints the IPC sizing table for the configuration, in the shape of
// "tmloadcf -c" output. Values are the minimums fuxedo itself needs.
void print_sizing(std::ostream &out, const tables &t);

}  // namespace fux::cfg
