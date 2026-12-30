// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <userlog.h>

#include <clara.hpp>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

#include <time.h>

#include <algorithm>
#include <iterator>
#include <sstream>

#include "mib.h"
#include "events.h"
#include "ubbreader.h"

#include "misc.h"
#include "trx.h"

#include "fs.h"

// The board lock semaphore is keyed like the board itself, not
// IPC_PRIVATE: a domain killed without tmipcrm leaves it behind, and a
// bare id recycled by the kernel is indistinguishable from a live one,
// so cleaning up by id races. A key derived from the board key is owned
// deterministically; semforce validates and replaces the leftover, so
// one array stops leaking per killed-and-recycled board (SEMMNI is a
// small, fixed pool)
static key_t mainsem_key(uint32_t ipckey) {
  return static_cast<key_t>(ipckey) ^ 0x53454d4d /* 'SEMM' */;
}

void mib::validate() {
  if (strlen(mach().tlogdevice) > 0) {
    std::error_code ec;
    if (fs::is_directory(mach().tlogdevice, ec)) {
      throw std::invalid_argument(string_format(
          "TLOGDEVICE=%s is a directory; the device is a file",
          mach().tlogdevice));
    }
    auto parent = fs::path(mach().tlogdevice).parent_path();
    if (parent.empty()) {
      parent = ".";
    }
    if (access(parent.string().c_str(), W_OK) == -1) {
      throw std::invalid_argument(string_format(
          "TLOGDEVICE=%s parent directory is not writable",
          mach().tlogdevice));
    }
  }
}

// Opens the TUXCONFIG named by the environment, reads and verifies the
// fixed header, and leaves the stream at the embedded ubb text.
static std::ifstream open_tuxconfig(tuxconfig *tuxcfg) {
  auto outfile = fux::util::getenv("TUXCONFIG", "");
  if (outfile.empty()) {
    throw std::runtime_error("TUXCONFIG environment variable required");
  }

  std::ifstream fin;
  fin.exceptions(std::ifstream::failbit | std::ifstream::badbit);
  try {
    fin.open(outfile);
  } catch (const std::ios_base::failure &) {
    throw std::runtime_error("cannot open TUXCONFIG file " + outfile);
  }

  try {
    fin.read(reinterpret_cast<char *>(tuxcfg), sizeof(*tuxcfg));
  } catch (const std::ios_base::failure &) {
    throw std::runtime_error("cannot read TUXCONFIG file " + outfile);
  }
  if (memcmp(tuxcfg->magic, TUXCONFIG_MAGIC, sizeof(tuxcfg->magic)) != 0 ||
      tuxcfg->version != TUXCONFIG_VERSION ||
      tuxcfg->text_off != sizeof(*tuxcfg) ||
      fs::file_size(outfile) != sizeof(*tuxcfg) + tuxcfg->text_size) {
    throw std::runtime_error("Not a fuxedo TUXCONFIG file");
  }
  return fin;
}

tuxconfig getconfig(fux::cfg::tables *tables, ubbconfig *ubb) {
  tuxconfig tuxcfg = {};
  auto fin = open_tuxconfig(&tuxcfg);

  if (tables != nullptr || ubb != nullptr) {
    ubbconfig parsed;
    // the text parse must not die with a raw iostream error when the
    // file is short or rewritten mid-read (e.g. another tmloadcf);
    // the parser handles EOF gracefully, a failed read does not
    fin.exceptions(std::ifstream::badbit);
    try {
      ubbreader p(fin);
      parsed = p.parse();
    } catch (const std::ios_base::failure &) {
      throw std::runtime_error("cannot parse TUXCONFIG file " +
                               fux::util::getenv("TUXCONFIG", ""));
    }
    if (tables != nullptr) {
      *tables = fux::cfg::build(parsed);
    }
    if (ubb != nullptr) {
      *ubb = std::move(parsed);
    }
  }

  return tuxcfg;
}

std::string getubb() {
  tuxconfig tuxcfg = {};
  auto fin = open_tuxconfig(&tuxcfg);

  std::ostringstream sout;
  std::copy(std::istreambuf_iterator<char>(fin),
            std::istreambuf_iterator<char>(),
            std::ostreambuf_iterator<char>(sout));
  return sout.str();
}

template <class T>
size_t init(T &t, size_t size, size_t off) {
  t.len = 0;
  t.size = size;
  t.off = off;
  return nearest64(t.size * sizeof(typename T::value_type));
}

size_t mib::needed(const fux::cfg::domain &cfg) {
  return nearest64(sizeof(mibmem)) +
         nearest64(cfg.maxservers * sizeof(server)) +
         nearest64(cfg.maxqueues * sizeof(fux_queue)) +
         nearest64(cfg.maxservices * sizeof(service)) +
         nearest64(cfg.maxservers * cfg.maxservices * sizeof(advertisement)) +
         nearest64(cfg.maxgroups * sizeof(group)) +
         nearest64(cfg.maxaccessers * sizeof(accesser)) +
         nearest64(maxrouting * sizeof(routing_entry)) +
         nearest64(transaction_table::needed(100, cfg.maxgroups)) +
         nearest64(event_table::needed(256));
}

void mib::init_memory() {
  mem_->hdr_size = sizeof(mibmem);
  auto off = nearest64(sizeof(mibmem));
  off += init(mem_->servers, cfg_.maxservers, off - offsetof(mibmem, servers));
  off += init(mem_->queues, cfg_.maxqueues, off - offsetof(mibmem, queues));
  off +=
      init(mem_->services, cfg_.maxservices, off - offsetof(mibmem, services));
  off += init(mem_->groups, cfg_.maxgroups, off - offsetof(mibmem, groups));
  off += init(mem_->advertisements, cfg_.maxservers * cfg_.maxservices,
              off - offsetof(mibmem, advertisements));
  off += init(mem_->accessers, cfg_.maxaccessers,
              off - offsetof(mibmem, accessers));
  off += init(mem_->routings, maxrouting, off - offsetof(mibmem, routings));

  mem_->transactions_off = off;
  transactions().init(100, cfg_.maxgroups);

  off += nearest64(transaction_table::needed(transactions().size,
                                             transactions().max_groups));

  mem_->events_off = off;
  events().init(256);

  off += nearest64(event_table::needed(events().size));
}

size_t mib::find_advertisement(size_t service, size_t queue, size_t server) {
  for (size_t i = 0; i < advertisements()->len; i++) {
    auto &advertisement = advertisements().at(i);
    if (advertisement.service == service && advertisement.queue == queue &&
        advertisement.server == server) {
      return i;
    }
  }
  return badoff;
}

void mib::advertise(const std::string &servicename, size_t queue,
                    size_t server, bool secondary,
                    const std::string &routine) {
  // callers hold the board lock around this (server.cpp tpadvertisex
  // takes it); taking it again here would self-deadlock on the
  // non-recursive semaphore
  auto service = find_service(servicename);
  if (service == badoff) {
    service = make_service(servicename);
  }

  auto existing = find_advertisement(service, queue, server);
  if (existing != badoff) {
    // the platform tolerates a repeated advertisement of the same
    // service by the same server (tpadvertise fails with TPEPROTO and
    // the server keeps running); throwing here turns any earlier
    // crash into a permanent boot loop on the stale bulletin-board
    // entry, so an identical ad is a no-op. A dormant entry (hidden by
    // a MIB stop/kill or a server suspend) is re-activated instead:
    // the server explicitly advertises again, e.g. after a MIB ACT
    // boot.
    auto &a = advertisements().at(existing);
    if (a.state != state_t::ACTive) {
      a.state = state_t::ACTive;
      a.suspended = false;
      sync_service_listing(service);
    }
    return;
  }

  auto i = find_advertisement(badoff, badoff, badoff);
  if (i == badoff) {
    i = advertisements()->len;
  }

  auto &advertisement = advertisements().at(i);

  advertisement.service = service;
  advertisement.queue = queue;
  advertisement.server = server;
  advertisement.state = state_t::ACTive;
  advertisement.secondary = secondary;
  checked_copy(routine.empty() ? servicename : routine,
               advertisement.routine);

  if (i == advertisements()->len) {
    advertisements()->len++;
  }
  services().at(service).state = state_t::ACTive;
  services().at(service).modified();
}

void mib::sync_service_listing(size_t service) {
  bool present = false;
  for (size_t i = 0; i < advertisements()->len; i++) {
    auto &a = advertisements().at(i);
    if (a.service == service &&
        (a.state != state_t::INValid || a.suspended)) {
      present = true;
      break;
    }
  }
  auto &svc = services().at(service);
  if (present) {
    if (svc.state == state_t::INValid) {
      svc.state = state_t::ACTive;
    }
  } else if (!svc.configured) {
    svc.state = state_t::INValid;
  }
  svc.modified();
}

void mib::unadvertise(const std::string &servicename, size_t queue,
                      size_t server) {
  auto service = find_service(servicename);
  if (service == badoff) {
    throw std::logic_error("Unknown service");
  }

  auto i = find_advertisement(service, queue, server);
  if (i == badoff) {
    throw std::logic_error("Service not advertised");
  }
  auto &advertisement = advertisements().at(i);
  advertisement.state = state_t::INValid;
  advertisement.service = advertisement.queue = advertisement.server = badoff;

  sync_service_listing(service);
}

void mib::cleanup_server_advertisements(size_t server) {
  for (size_t i = 0; i < advertisements()->len; i++) {
    auto &advertisement = advertisements().at(i);
    if (advertisement.server == server &&
        advertisement.state != state_t::INValid) {
      auto service = advertisement.service;
      advertisement.state = state_t::INValid;
      advertisement.service = advertisement.queue = advertisement.server =
          badoff;
      sync_service_listing(service);
    }
  }
}

void mib::reset_server_runtime(size_t server) {
  auto &srv = servers().at(server);
  srv.shutdown_pending = false;
  srv.currservice[0] = '\0';
  srv.dispatch_time = 0;
  srv.dispatch_replyq = -1;
  srv.dispatch_cd = 0;
  srv.dispatch_service = -1;
}

size_t mib::set_service_advertised(const std::string &servicename,
                                   size_t server, bool active) {
  auto service = find_service(servicename);
  if (service == badoff) {
    return 0;
  }
  for (size_t i = 0; i < advertisements()->len; i++) {
    auto &a = advertisements().at(i);
    if (a.service == service && a.server == server) {
      a.state = active ? state_t::ACTive : state_t::INValid;
      a.suspended = false;
      sync_service_listing(service);
      return 1;
    }
  }
  return 0;
}

size_t mib::set_server_advertisements_active(size_t server, bool active) {
  size_t flipped = 0;
  for (size_t i = 0; i < advertisements()->len; i++) {
    auto &a = advertisements().at(i);
    if (a.server != server) {
      continue;
    }
    if (!active && a.state == state_t::ACTive) {
      a.state = state_t::INValid;
      a.suspended = true;
      sync_service_listing(a.service);
      flipped++;
    } else if (active && a.suspended) {
      a.state = state_t::ACTive;
      a.suspended = false;
      sync_service_listing(a.service);
      flipped++;
    }
  }
  return flipped;
}

size_t mib::find_queue(const std::string &rqaddr) {
  for (size_t i = 0; i < queues()->len; i++) {
    if (rqaddr == queues().at(i).rqaddr) {
      return i;
    }
  }
  return badoff;
}

size_t mib::make_queue(const std::string &rqaddr) {
  if (find_queue(rqaddr) != badoff) {
    throw std::logic_error("Duplicate queue");
  }

  auto &queue = queues().at(queues()->len);
  checked_copy(rqaddr, queue.rqaddr);
  queue.msqid = -1;
  queue.secondary_msqid = -1;  // raw shm memory is zeroed, no NSDMI here
  queue.mtype = std::numeric_limits<long>::max();

  return queues()->len++;
}

size_t mib::group_index(const std::string_view &srvgrp) {
  for (size_t i = 0; i < groups()->len; i++) {
    auto &group = groups().at(i);
    if (group.srvgrp == srvgrp) {
      return i;
    }
  }
  return badoff;
}

bool mib::is_gateway_group(size_t group_idx) {
  auto srvs = servers();
  for (size_t i = 0; i < srvs->len; i++) {
    auto &s = srvs.at(i);
    if (s.group_idx == group_idx &&
        strcmp(s.servername, "GWTDOMAIN") == 0) {
      return true;
    }
  }
  return false;
}

size_t mib::find_group(uint16_t grpno) {
  for (size_t i = 0; i < groups()->len; i++) {
    auto &group = groups().at(i);
    if (group.grpno == grpno) {
      return i;
    }
  }
  return badoff;
}

size_t mib::make_group(uint16_t grpno, const std::string &srvgrp,
                       const std::string &openinfo,
                       const std::string &closeinfo,
                       const std::string &tmsname) {
  if (find_group(grpno) != badoff) {
    throw std::logic_error("Duplicate group");
  }

  auto &group = groups().at(groups()->len);
  group.grpno = grpno;
  checked_copy(srvgrp, group.srvgrp);
  checked_copy(openinfo, group.openinfo);
  checked_copy(closeinfo, group.closeinfo);
  checked_copy(tmsname, group.tmsname);

  return groups()->len++;
}

size_t mib::server_index(uint16_t srvid, size_t group_idx) {
  for (size_t i = 0; i < servers()->len; i++) {
    auto &server = servers().at(i);
    if (server.srvid == srvid && server.group_idx == group_idx) {
      return i;
    }
  }
  return badoff;
}

size_t mib::find_server(uint16_t srvid, uint16_t grpno) {
  for (size_t i = 0; i < servers()->len; i++) {
    auto &server = servers().at(i);
    if (server.srvid == srvid && server.grpno == grpno) {
      return i;
    }
  }
  return badoff;
}

size_t mib::make_server(uint16_t srvid, uint16_t grpno,
                        const std::string &servername, const std::string &clopt,
                        const std::string &rqaddr) {
  if (find_server(srvid, grpno) != badoff) {
    throw std::logic_error("Duplicate server");
  }

  auto &server = servers().at(servers()->len);
  server.srvid = srvid;
  server.grpno = grpno;
  auto gidx = grpno != 0 ? find_group(grpno) : 0;
  if (gidx == badoff) {
    throw std::logic_error("Group not found");
  }
  server.group_idx = gidx;
  checked_copy(servername, server.servername);
  checked_copy(clopt, server.clopt);

  server.reply_msqid = -1;  // raw shm memory is zeroed, no NSDMI here
  server.generation = 1;
  server.restart_window_start = 0;
  server.restart_count = 0;
  server.rqaddr = find_queue(rqaddr);
  if (server.rqaddr == badoff) {
    server.rqaddr = make_queue(rqaddr);
  }

  queues().at(server.rqaddr).server_idx = servers()->len;
  return servers()->len++;
}

void mib::set_server_state(size_t idx, state_t s) {
  auto &srv = servers().at(idx);
  bool was = srv.state == state_t::ACTive;
  bool now = s == state_t::ACTive;
  if (was != now) {
    // raw shm, plain int; guard against a stale decrement anyway
    auto &cnt = queues().at(srv.rqaddr).servercnt;
    cnt += now ? 1 : -1;
    if (cnt < 0) {
      cnt = 0;
    }
  }
  srv.state = s;
}

size_t mib::find_service(const char *servicename) {
  for (size_t i = 0; i < services()->len; i++) {
    if (strcmp(servicename, services().at(i).servicename) == 0) {
      return i;
    }
  }
  return badoff;
}
size_t mib::find_service(const std::string &servicename) {
  return find_service(servicename.c_str());
}

size_t mib::find_singleton(const std::string &servicename, size_t queue,
                           size_t server) {
  auto service = find_service(servicename);
  if (service == badoff) {
    return badoff;
  }
  for (size_t i = 0; i < advertisements()->len; i++) {
    auto &a = advertisements().at(i);
    if (a.service == service && a.queue == queue && a.server != server &&
        a.state != state_t::INValid) {
      return i;
    }
  }
  return badoff;
}

size_t mib::make_accesser(pid_t pid, const char *cltname,
                          const char *usrname) {
  ssize_t at = -1;
  for (size_t i = 0; i < accessers()->len; i++) {
    if (accessers().at(i).pid == 0) {
      at = i;
      break;
    }
  }
  if (at == -1) {
    at = accessers()->len++;
  }
  auto &accesser = accessers().at(at);
  accesser.rpid_timeout = INVALID_TIME;
  accesser.login = std::chrono::steady_clock::now();
  accesser.pid = pid;
  checked_copy(cltname != nullptr ? cltname : "", accesser.cltname);
  checked_copy(usrname != nullptr ? usrname : "", accesser.usrname);
  return at;
}

const char *to_string(state_t s) {
  switch (s) {
    case state_t::ACTive:
      return "ACT";
    case state_t::INActive:
      return "INA";
    case state_t::INValid:
      return "INV";
    default:
      return "";
  }
}

state_t to_state(const std::string_view &) { return state_t::undefined; }

const char *to_string(bool b) {
  if (b) {
    return "Y";
  } else {
    return "N";
  }
}

bool to_bool(const std::string_view &s) {
  if (s == "Y") {
    return true;
  } else if (s == "N") {
    return false;
  } else {
    throw std::logic_error("Invalid boolean " + std::string(s));
  }
}

size_t mib::make_service(const std::string &servicename) {
  if (find_service(servicename) != badoff) {
    throw std::logic_error("Duplicate service");
  }

  auto &service = services().at(services()->len);
  service.mtype = (1L << 29) + services()->len;
  checked_copy(servicename, service.servicename);
  service.state = state_t::INActive;
  checked_copy("N", service.autotran);
  service.load = 50;
  service.prio = 50;
  service.blocktime = 0;
  service.svctimeout = 0;
  service.trantime = 30;
  checked_copy("ALL", service.buftype);
  checked_copy("", service.routingname);
  checked_copy("N", service.signature_required);
  checked_copy("N", service.encryption_required);
  checked_copy("NOCONVERT", service.buftypeconv);
  checked_copy("", service.cachingname);

  return services()->len++;
}

int mib::make_service_rqaddr(size_t server) {
  auto &queue = queues().at(servers().at(server).rqaddr);
  if (queue.msqid == -1) {
    queue.msqid = fux::ipc::qcreate();
    if (queue.msqid == -1) {
      throw std::system_error(errno, std::system_category());
    }
  }
  return queue.msqid;
}

int mib::make_secondary_rqaddr(size_t server) {
  auto &queue = queues().at(servers().at(server).rqaddr);
  if (queue.secondary_msqid == -1) {
    queue.secondary_msqid = fux::ipc::qcreate();
    if (queue.secondary_msqid == -1) {
      throw std::system_error(errno, std::system_category());
    }
  }
  return queue.secondary_msqid;
}

void mib::remove() {
  std::vector<int> q, m, s;
  collect(q, m, s);
  remove(q, m, s);
}

void mib::collect(std::vector<int> &q, std::vector<int> &m,
                  std::vector<int> &s) {
  for (size_t i = 0; i < queues()->len; i++) {
    auto msqid = queues().at(i).msqid;
    if (msqid != -1) {
      q.push_back(msqid);
    }
    auto secondary = queues().at(i).secondary_msqid;
    if (secondary != -1) {
      q.push_back(secondary);
    }
  }
  for (size_t i = 0; i < servers()->len; i++) {
    auto reply = servers().at(i).reply_msqid;
    if (reply != -1) {
      q.push_back(reply);
    }
  }
  for (size_t i = 0; i < accessers()->len; i++) {
    auto &acc = accessers().at(i);
    if (acc.rpid != -1) {
      q.push_back(acc.rpid);
    }
  }
  s.push_back(mem_->mainsem);
  m.push_back(shmid_);
}

void mib::remove(std::vector<int> &q, std::vector<int> &m,
                 std::vector<int> &s) {
  for (int i : q) {
    msgctl(i, IPC_RMID, NULL);
  }
  for (int i : s) {
    fux::ipc::semrm(i);
  }
  for (int i : m) {
    if (shmctl(i, IPC_RMID, NULL) == -1) {
      throw std::system_error(errno, std::system_category(),
                              "shmctl(IPC_RMID) failed");
    }
  }
}

void ubb2mib(ubbconfig &u, mib &m);


uid_t mib::owner_uid() {
  if (mem_ != nullptr && shmid_ > 0) {
    struct shmid_ds ds = {};
    if (shmctl(shmid_, IPC_STAT, &ds) == 0) {
      return ds.shm_perm.uid;
    }
  }
  return geteuid();
}

node_state mib::check_node(uint32_t ipckey) {
  auto shmid = shmget(ipckey, 0, 000);
  if (shmid == -1) {
    return node_state::not_running;
  }
  auto mem = reinterpret_cast<mibmem *>(shmat(shmid, nullptr, 0));
  if (mem == reinterpret_cast<void *>(-1)) {
    return node_state::not_running;
  }

  node_state result = node_state::not_running;
  if (mem->state() == 2 && !mem->layout_ok()) {
    // a ready segment from a different build: its arrays sit at
    // offsets this binary must not guess. The attach count decides:
    // nobody but us attached means a dead leftover to clean up, any
    // other attacher means a live foreign domain to leave alone
    struct shmid_ds ds = {};
    if (shmctl(shmid, IPC_STAT, &ds) == 0 && ds.shm_nattch <= 1) {
      shmdt(mem);
      shmctl(shmid, IPC_RMID, nullptr);
      return node_state::stale_removed;
    }
    shmdt(mem);
    return node_state::running;
  }
  if (mem->state() == 2) {
    for (size_t i = 0; i < mem->servers.len; i++) {
      auto pid = reinterpret_cast<server *>(
                     reinterpret_cast<char *>(&mem->servers) +
                     mem->servers.off)[i]
                     .pid;
      if (pid > 0 && kill(pid, 0) == 0) {
        result = node_state::running;
        break;
      }
    }
  } else {
    // mid-initialization; treat as busy
    result = node_state::running;
  }

  if (result == node_state::not_running) {
    userlog("Removing stale bulletin board, no active processes");
    shmdt(mem);
    shmctl(shmid, IPC_RMID, nullptr);
    return node_state::stale_removed;
  }
  shmdt(mem);
  return result;
}

namespace {
std::unique_ptr<mib> mibcon;
std::string mibpath;
}  // namespace

mib &getmib() {
  auto path = fux::util::getenv("TUXCONFIG", "");
  if (!mibcon || path != mibpath) {
    fux::cfg::tables tables;
    getconfig(&tables);
    mibcon = std::make_unique<mib>(tables.dom);
    if (mibcon->servers()->len == 0) {
      ubbconfig u;
      getconfig(nullptr, &u);
      ubb2mib(u, *mibcon.get());
    }
    mibpath = path;
  }

  return *mibcon.get();
}

void resetmib() {
  mibcon.reset();
  mibpath.clear();
}

static uint64_t fingerprint_of(const fux::cfg::domain &cfg) {
  uint64_t fp = 1469598103934665603ULL;
  auto mix = [&fp](uint64_t v) {
    fp ^= v;
    fp *= 1099511628211ULL;
  };
  mix(cfg.ipckey);
  mix(sizeof(mibmem));  // a layout change must not attach to a stale segment
  mix(cfg.maxservers);
  mix(cfg.maxservices);
  mix(cfg.maxqueues);
  mix(cfg.maxgroups);
  mix(cfg.maxaccessers);
  return fp;
}

mib::mib(const fux::cfg::domain &domain) : cfg_(domain) {
  auto fp = fingerprint_of(cfg_);
  size_t want = needed(cfg_);
  shmid_ = shmget(cfg_.ipckey, want, 0600 | IPC_CREAT);
  if (shmid_ == -1) {
    auto err = errno;
    std::string hint;
    if (err == EINVAL || err == EACCES) {
      // A segment with our key already exists but cannot be adopted:
      // EINVAL when it is smaller than this build's layout (a board
      // from an older build cannot grow), EACCES when another uid owns
      // it. When nobody has it attached it is a leftover from a killed
      // domain and ours to recycle; otherwise say exactly what blocks.
      auto existing = shmget(cfg_.ipckey, 0, 0);
      if (existing != -1) {
        struct shmid_ds ds = {};
        if (shmctl(existing, IPC_STAT, &ds) == 0) {
          if (ds.shm_nattch == 0 &&
              shmctl(existing, IPC_RMID, nullptr) == 0) {
            userlog("Removing stale bulletin board at key 0x%x (%zu bytes, "
                    "this build needs %zu)",
                    cfg_.ipckey, (size_t)ds.shm_segsz, want);
            shmid_ = shmget(cfg_.ipckey, want, 0600 | IPC_CREAT);
          } else if (err == EINVAL) {
            char msg[256];
            snprintf(msg, sizeof msg,
                     "stale bulletin board at key 0x%x is %zu bytes, this "
                     "build needs %zu; it is still attached or owned by "
                     "uid %d, remove it (ipcrm -m %d) or raise the "
                     "resource limits",
                     cfg_.ipckey, (size_t)ds.shm_segsz, want,
                     (int)ds.shm_perm.uid, existing);
            throw std::system_error(EINVAL, std::system_category(), msg);
          } else {
            char msg[192];
            snprintf(msg, sizeof msg,
                     "bulletin board at key 0x%x belongs to uid %d and "
                     "this user cannot use it; remove it (ipcrm -m %d as "
                     "root) or change IPCKEY",
                     cfg_.ipckey, (int)ds.shm_perm.uid, existing);
            throw std::system_error(EACCES, std::system_category(), msg);
          }
        }
      }
      if (shmid_ == -1) {
        char msg[224];
        snprintf(msg, sizeof msg,
                 "shmget failed%s: a bulletin board at key 0x%x from an "
                 "older build or another user blocks this domain; find "
                 "it with 'ipcs -m | grep %x' and remove it (ipcrm -m "
                 "<shmid>) or change IPCKEY",
                 err == EINVAL ? " (EINVAL)" : "", cfg_.ipckey,
                 cfg_.ipckey);
        throw std::system_error(err, std::system_category(), msg);
      }
    } else {
      throw std::system_error(err, std::system_category(), "shmget failed");
    }
  }

  mem_ = reinterpret_cast<mibmem *>(shmat(shmid_, nullptr, 0));
  if (mem_ == reinterpret_cast<void *>(-1)) {
    throw std::system_error(errno, std::system_category(), "shmat failed");
  }

  bool stale_board = false;
  if (mem_->state() == 2 && (!mem_->layout_ok() || mem_->fingerprint != fp)) {
    // Leftover segment from a different build or configuration. Only
    // ours to remove when nobody else has it attached; another
    // attacher means a live domain of another build or configuration
    // and guessing at its layout is how crashes happen
    struct shmid_ds ds = {};
    if (shmctl(shmid_, IPC_STAT, &ds) == 0 && ds.shm_nattch <= 1) {
      stale_board = true;
    } else {
      throw std::system_error(
          EACCES, std::system_category(),
          "bulletin board belongs to a live domain of a different build "
          "or configuration");
    }
  }
  if (stale_board) {
    userlog("Removing stale bulletin board, configuration has changed");
    shmdt(mem_);
    if (shmctl(shmid_, IPC_RMID, nullptr) == -1) {
      throw std::system_error(errno, std::system_category(),
                              "shmctl(IPC_RMID) failed");
    }
    shmid_ = shmget(cfg_.ipckey, needed(cfg_), 0600 | IPC_CREAT);
    if (shmid_ == -1) {
      throw std::system_error(errno, std::system_category(), "shmget failed");
    }
    mem_ = reinterpret_cast<mibmem *>(shmat(shmid_, nullptr, 0));
    if (mem_ == reinterpret_cast<void *>(-1)) {
      throw std::system_error(errno, std::system_category(), "shmat failed");
    }
  }

  for (;;) {
    auto snap = mem_->state_pid.load(std::memory_order_acquire);
    auto state = int(snap >> 32);
    if (state == 2) {
      break;
    }
    if (state == 0) {
      // Try to become the initializer; the pid travels in the same word so
      // only one process can win for a given snapshot
      if (mem_->state_pid.compare_exchange_strong(
              snap, mibmem::in_progress(getpid()),
              std::memory_order_acq_rel)) {
        mem_->mainsem = fux::ipc::semforce(mainsem_key(cfg_.ipckey), 1);
        memcpy(mem_->conf.magic, TUXCONFIG_MAGIC, sizeof(mem_->conf.magic));
        mem_->conf.hdr_size = sizeof(mem_->conf);
        mem_->conf.version = TUXCONFIG_VERSION;
        mem_->conf.text_off = sizeof(mem_->conf);
        mem_->conf.text_size = 0;
        mem_->conf.ipckey = cfg_.ipckey;
        mem_->conf.flags = 0;
        mem_->conf.revision = 0;
        mem_->fingerprint = fp;
        init_memory();
        mem_->state_pid.store(mibmem::ready() | uint32_t(getpid()),
                              std::memory_order_release);
        break;
      }
      continue;
    }
    // state == 1: someone is initializing
    auto pid = pid_t(uint32_t(snap));
    if (pid > 0 && pid != getpid() && kill(pid, 0) == -1 && errno == ESRCH) {
      // The initializer died without finishing; take over
      if (mem_->state_pid.compare_exchange_strong(
              snap, mibmem::in_progress(getpid()),
              std::memory_order_acq_rel)) {
        userlog("Previous bulletin board initializer died, taking over pid=%d",
                getpid());
        mem_->mainsem = fux::ipc::semforce(mainsem_key(cfg_.ipckey), 1);
        memcpy(mem_->conf.magic, TUXCONFIG_MAGIC, sizeof(mem_->conf.magic));
        mem_->conf.hdr_size = sizeof(mem_->conf);
        mem_->conf.version = TUXCONFIG_VERSION;
        mem_->conf.text_off = sizeof(mem_->conf);
        mem_->conf.text_size = 0;
        mem_->conf.ipckey = cfg_.ipckey;
        mem_->conf.flags = 0;
        mem_->conf.revision = 0;
        mem_->fingerprint = fp;
        init_memory();
        mem_->state_pid.store(mibmem::ready() | uint32_t(getpid()),
                              std::memory_order_release);
        break;
      }
      continue;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

mib::mib(const fux::cfg::domain &domain, fux::mib::in_heap)
    : cfg_(domain) {
  mem_ = reinterpret_cast<mibmem *>(calloc(1, needed(cfg_)));
  init_memory();
}

uint64_t mib::genuid() {
  struct timespec ts;
  (void)clock_gettime(CLOCK_MONOTONIC, &ts);

  uint64_t gtrid = 0;
  do {
    auto counter = __sync_fetch_and_add(&(mem_->counter), 1);

    // 10 bits machine identifier (from UBBCONFIG), 1024 machines
    // 30 bits value representing the seconds since something, 30+years
    // 24 bits counter, starting with a random value, 1,073,741,824 per second
    gtrid = (uint64_t(mem_->host & 0b1111111111) << 54) +
            (uint64_t(ts.tv_sec & 0b111111111111111111111111111111) << 24) +
            (uint64_t(counter & 0b111111111111111111111111));

    // highly unlikely but 0 looks too bad
  } while (gtrid == 0);
  return gtrid;
}
