// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>
#include <cerrno>
#include <sstream>
#include <stdexcept>
#include <system_error>

#include <tpadm.h>

#include "../../src/fux.h"
#include "../../src/fs.h"
#include "../../src/misc.h"
#include "../../src/mib.h"
#include "../../src/mib.h"
#include "../../src/ubb.h"
#include "../../src/ubbreader.h"

TEST_CASE("alive rejects invalid process ids", "[mib]") {
  REQUIRE_FALSE(alive(0));
  REQUIRE_FALSE(alive(-1));
  REQUIRE(alive(getpid()));
}

TEST_CASE("ubb2mib propagates restart parameters", "[mib]") {
  setenv("TUXCONFIG", "/app/tuxconfig", 1);
  std::istringstream in(R"(*RESOURCES
IPCKEY 32769
MASTER tuxapp
MODEL SHM

*MACHINES
"localhost" LMID=tuxapp APPDIR="/app" TUXCONFIG="/app/tuxconfig" TUXDIR="/fux"

*GROUPS
GROUP1 LMID=tuxapp GRPNO=1

*SERVERS
pinger SRVGRP=GROUP1 SRVID=1 MIN=1 MAX=1 RESTART=Y MAXGEN=3 GRACE=7
idler  SRVGRP=GROUP1 SRVID=2 MIN=1 MAX=1
)");
  ubbreader reader(in);
  auto u = reader.parse();

  fux::cfg::domain domain;
  domain.ipckey = std::stoul(u.resources["IPCKEY"]);
  domain.maxservers = 10;
  domain.maxservices = 10;
  domain.maxgroups = 10;
  domain.maxqueues = 10;
  mib m(domain, fux::mib::in_heap());
  ubb2mib(u, m);

  auto servers = m.servers();
  auto &pinger = servers.at(m.find_server(1, 1));
  REQUIRE(pinger.restart == true);
  REQUIRE(pinger.maxgen == 3);
  REQUIRE(pinger.grace == 7);
  REQUIRE(pinger.generation == 1);
  REQUIRE(pinger.restart_count == 0);

  auto &idler = servers.at(m.find_server(2, 1));
  REQUIRE(idler.restart == false);
  REQUIRE(idler.maxgen == 1);
  REQUIRE(idler.grace == 86400);
}

TEST_CASE("dead server advertisements are dropped", "[mib]") {
  fux::cfg::domain domain;
  domain.ipckey = 0;
  domain.maxservers = 5;
  domain.maxservices = 5;
  domain.maxgroups = 5;
  domain.maxqueues = 5;

  mib m(domain, fux::mib::in_heap());
  m.make_group(1, "GROUP1", "", "", "");
  auto srv1 = m.make_server(1, 1, "one", "clopt", "rq1");
  auto q1 = m.servers().at(srv1).rqaddr;
  auto srv2 = m.make_server(2, 1, "two", "clopt", "rq2");
  auto q2 = m.servers().at(srv2).rqaddr;

  m.advertise("svc-a", q1, srv1);
  m.advertise("svc-b", q1, srv1);
  m.advertise("svc-a", q2, srv2);

  m.cleanup_server_advertisements(srv1);

  auto advertisements = m.advertisements();
  size_t alive = 0;
  for (size_t i = 0; i < advertisements.length(); i++) {
    auto &a = advertisements.at(i);
    if (a.state != state_t::INValid) {
      alive++;
      REQUIRE(a.server == srv2);
    }
  }
  REQUIRE(alive == 1);

  // the restart re-advertises without a duplicate error
  m.advertise("svc-a", q1, srv1);
  m.advertise("svc-b", q1, srv1);
}

TEST_CASE("MAXGEN budget is a sliding window of GRACE seconds", "[mib]") {
  server s = {};
  s.maxgen = 2;
  s.grace = 10;
  s.generation = 1;

  REQUIRE(s.consume_restart_slot(100) == true);
  REQUIRE(s.generation == 2);
  REQUIRE(s.consume_restart_slot(105) == true);
  REQUIRE(s.generation == 3);
  // budget exhausted inside the window
  REQUIRE(s.consume_restart_slot(106) == false);
  REQUIRE(s.generation == 3);
  // window slides forward after GRACE seconds
  REQUIRE(s.consume_restart_slot(111) == true);
  REQUIRE(s.generation == 4);
  REQUIRE(s.restart_window_start == 111);
}

TEST_CASE("services can be advertised", "[mib]") {
  fux::cfg::domain domain;
  domain.ipckey = 0;
  domain.maxservers = 5;
  domain.maxservices = 5;
  domain.maxgroups = 5;
  domain.maxqueues = 5;

  mib m(domain, fux::mib::in_heap());
  m.make_group(1, "GROUP1", "", "", "");
  auto srv = m.make_server(1, 1, "server", "clopt", "rqaddr");
  auto q = m.servers().at(srv).rqaddr;

  m.advertise("service", q, srv);
  // the platform tolerates a repeated identical advertisement
  // (tpadvertise fails with TPEPROTO and the server keeps running), so
  // a duplicate of the same (service, queue, server) is a no-op here -
  // throwing would turn any earlier crash into a permanent boot loop
  // on the stale bulletin-board entry
  m.advertise("service", q, srv);
  m.unadvertise("service", q, srv);
  REQUIRE_THROWS_AS(m.unadvertise("service", q, srv), std::logic_error);
}

SCENARIO("servers can be added", "[mib]") {
  GIVEN("configuration with max 1 server") {
    fux::cfg::domain domain;
    domain.ipckey = 0;
    domain.maxservers = 1;
    domain.maxservices = 1;
    domain.maxgroups = 1;
    domain.maxqueues = 1;
    mib m(domain, fux::mib::in_heap());
    m.make_group(1, "GROUP1", "", "", "");

    WHEN("one server is added") {
      auto ptr = m.make_server(1, 1, "server", "clopt", "rqaddr");

      THEN("it can be found") { REQUIRE(ptr == m.find_server(1, 1)); }
      THEN("values are stored") {
        //        REQUIRE(ptr != mib::badoff);
        REQUIRE(strcmp(m.servers().at(ptr).servername, "server") == 0);
        REQUIRE(strcmp(m.servers().at(ptr).clopt, "clopt") == 0);
      }
      AND_THEN("queue has been registered") {
        REQUIRE(m.servers().at(ptr).rqaddr == m.find_queue("rqaddr"));
      }
      THEN("duplicate can't be added") {
        REQUIRE_THROWS_AS(m.make_server(1, 1, "server", "clopt", "rqaddr"),
                          std::logic_error);
      }
      THEN("max limit can't be exceeded") {
        REQUIRE_THROWS_AS(m.make_server(2, 2, "server", "clopt", "rqaddr"),
                          std::out_of_range);
      }
    }
  }
}

TEST_CASE("tpadmcall rejects a NULL output buffer", "[mib]") {
  fux::fml32buf in;
  in.put(TA_CLASS, 0, "T_SERVER");
  in.put(TA_OPERATION, 0, "GET");
  FBFR32 *out = nullptr;
  REQUIRE(tpadmcall(in.ptr(), &out, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
}

TEST_CASE("tpadmcall allows the reply in the request buffer", "[mib]") {
  // the platform lets callers hand the same FML32 buffer for in and
  // out (third-party admin tools do exactly that); without a domain
  // the GET still fails, but on the configuration, not on the wiped
  // request - the old same-buffer bug surfaced as "TA_CLASS is
  // missing" because the reply clear erased the input first
  fux::fml32buf buf;
  buf.put(TA_CLASS, 0, "T_SERVER");
  buf.put(TA_OPERATION, 0, "GET");
  FBFR32 *out = buf.ptr();
  int rc = tpadmcall(buf.ptr(), &out, 0);
  REQUIRE(rc == -1);
  REQUIRE(out == buf.ptr());
  char *st = Ffind32(out, TA_STATUS, 0, nullptr);
  REQUIRE((st == nullptr ||
           std::string(st).find("TA_CLASS") == std::string::npos));
}

namespace {

struct shm_segment {
  int id;
  key_t key_;
  void *addr = nullptr;

  explicit shm_segment(size_t size) {
    key_t candidate = 0x5f000000 | ((getpid() & 0xffff) << 4);
    do {
      key_ = candidate++;
      id = shmget(key_, size, 0600 | IPC_CREAT | IPC_EXCL);
    } while (id == -1 && errno == EEXIST);
    REQUIRE(id >= 0);
  }

  ~shm_segment() {
    if (addr != nullptr) {
      shmdt(addr);
    }
    if (id >= 0) {
      shmctl(id, IPC_RMID, nullptr);
    }
  }

  key_t key() const { return key_; }

  void attach() {
    addr = shmat(id, nullptr, 0);
    REQUIRE(addr != reinterpret_cast<void *>(-1));
  }
};

fux::cfg::domain shm_domain(key_t key) {
  fux::cfg::domain domain;
  domain.ipckey = key;
  domain.maxservers = 5;
  domain.maxservices = 5;
  domain.maxgroups = 5;
  domain.maxqueues = 5;
  return domain;
}

struct board {
  mib m;

  explicit board(const fux::cfg::domain &domain) : m(domain) {}

  ~board() {
    auto mem = m.operator->();
    try {
      m.remove();
    } catch (...) {
    }
    shmdt(mem);
  }
};

}  // namespace

TEST_CASE("an unattached undersized bulletin board is replaced", "[mib]") {
  shm_segment old(64);
  auto domain = shm_domain(old.key());
  auto old_id = old.id;

  board current(domain);
  old.id = -1;

  int current_id = shmget(domain.ipckey, 0, 0);
  REQUIRE(current_id >= 0);
  REQUIRE(current_id != old_id);
  shmid_ds ds = {};
  REQUIRE(shmctl(current_id, IPC_STAT, &ds) == 0);
  REQUIRE(ds.shm_segsz == mib::needed(domain));
}

TEST_CASE("an attached undersized segment is never removed", "[mib]") {
  shm_segment existing(64);
  auto domain = shm_domain(existing.key());
  existing.attach();

  try {
    board unexpected(domain);
    FAIL("an attached segment must block bulletin board creation");
  } catch (const std::system_error &e) {
    REQUIRE(e.code().value() == EINVAL);
  }

  REQUIRE(shmget(domain.ipckey, 0, 0) == existing.id);
  shmid_ds ds = {};
  REQUIRE(shmctl(existing.id, IPC_STAT, &ds) == 0);
  REQUIRE(ds.shm_nattch == 1);
}

TEST_CASE("the MIB class matrix answers every class", "[mib]") {
  // sweep tpadmcall over every TA_CLASS the implementation knows:
  // each class branch executes, none crashes, and failures come back
  // as structured TA_ERROR detail rather than a bare transport error
  auto dir = fs::absolute("tmp/mibsweep-" + std::to_string(getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  auto cfgpath = dir / "tuxconfig";
  const std::string ubb = R"(*RESOURCES
IPCKEY 424242
MASTER tuxapp
MODEL SHM

*MACHINES
"localhost" LMID=tuxapp APPDIR="/app" TUXCONFIG="@CFG@" TUXDIR="/fux"

*GROUPS
GROUP1 LMID=tuxapp GRPNO=1

*SERVERS
pinger SRVGRP=GROUP1 SRVID=1
)";
  auto text = ubb;
  text.replace(text.find("@CFG@"), 5, cfgpath.string());
  tuxconfig hdr = {};
  memcpy(hdr.magic, TUXCONFIG_MAGIC, 8);
  hdr.hdr_size = sizeof(hdr);
  hdr.version = TUXCONFIG_VERSION;
  hdr.text_off = sizeof(hdr);
  hdr.text_size = text.size();
  hdr.ipckey = 424242;
  hdr.flags = TUXCONFIG_FLAG_LOADED;
  {
    std::ofstream out(cfgpath, std::ios::binary);
    out.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
    out.write(text.data(), text.size());
  }
  setenv("TUXCONFIG", cfgpath.c_str(), 1);

  const char *classes[] = {"T_DOMAIN",  "T_MACHINE",   "T_GROUP",
                           "T_SERVER",  "T_SERVERCTXT", "T_SERVICE",   "T_SVCGRP",
                           "T_CLIENT",  "T_QUEUESPACE", "T_QUEUE",
                           "T_MSG",     "T_APPQSPACE", "T_APPQ",
                           "T_APPQMSG", "T_DM_LOCAL",  "T_DM_REMOTE",
                           "T_DM_TDOMAIN", "NO_SUCH_CLASS"};
  for (auto klass : classes) {
    fux::fml32buf in;
    in.put(TA_CLASS, 0, klass);
    in.put(TA_OPERATION, 0, "GET");
    // the caller owns the reply buffer (tpadmcall rejects NULL out)
    fux::fml32buf outbuf;
    FBFR32 *out = outbuf.ptr();
    int rc = tpadmcall(in.ptr(), &out, 0);
    // what matters is a structured answer: failures explain
    // themselves in TA_ERROR; when the class echoes back it must
    // match the request
    auto *echo = Ffind32(out, TA_CLASS, 0, nullptr);
    if (echo != nullptr) {
      REQUIRE(std::string(echo) == klass);
    }
    if (rc == -1) {
      REQUIRE(Ffind32(out, TA_ERROR, 0, nullptr) != nullptr);
      REQUIRE((tperrno == TPESYSTEM || tperrno == TPEDIAGNOSTIC));
    }

    // SET with no fields reaches the class validation, not the wire
    fux::fml32buf setin;
    setin.put(TA_CLASS, 0, klass);
    setin.put(TA_OPERATION, 0, "SET");
    fux::fml32buf setout;
    FBFR32 *sout = setout.ptr();
    tpadmcall(setin.ptr(), &sout, 0);
  }

  unsetenv("TUXCONFIG");
  fs::remove_all(dir);
}

TEST_CASE("T_SERVERCTXT answers zero rows, T_SERVER carries TA_GRPNO", "[mib]") {
  // pinned on 12.2.2: single-context servers never appear in
  // T_SERVERCTXT (per-context attributes repeat in T_SERVER), so the
  // class succeeds with zero rows; T_SERVER GET always carries TA_GRPNO
  auto dir = fs::absolute("tmp/mibctx-" + std::to_string(getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  auto cfgpath = dir / "tuxconfig";
  const std::string text = R"(*RESOURCES
IPCKEY 424242
MASTER tuxapp
MODEL SHM

*MACHINES
"localhost" LMID=tuxapp APPDIR="/app" TUXCONFIG="@CFG@" TUXDIR="/fux"

*GROUPS
GROUP1 LMID=tuxapp GRPNO=7

*SERVERS
pinger SRVGRP=GROUP1 SRVID=1
)";
  auto t = text;
  t.replace(t.find("@CFG@"), 5, cfgpath.string());
  tuxconfig hdr = {};
  memcpy(hdr.magic, TUXCONFIG_MAGIC, 8);
  hdr.hdr_size = sizeof(hdr);
  hdr.version = TUXCONFIG_VERSION;
  hdr.text_off = sizeof(hdr);
  hdr.text_size = t.size();
  hdr.ipckey = 424242;
  hdr.flags = TUXCONFIG_FLAG_LOADED;
  {
    std::ofstream out(cfgpath, std::ios::binary);
    out.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
    out.write(t.data(), t.size());
  }
  setenv("TUXCONFIG", cfgpath.c_str(), 1);

  {
    fux::fml32buf in, out;
    in.put(TA_CLASS, 0, "T_SERVERCTXT");
    in.put(TA_OPERATION, 0, "GET");
    FBFR32 *outbuf = out.ptr();
    REQUIRE(tpadmcall(in.ptr(), &outbuf, 0) == 0);
    REQUIRE(out.get<long>(TA_ERROR, 0, -1) == TAOK);
    REQUIRE(out.get<long>(TA_OCCURS, 0, -1) == 0);
    REQUIRE(out.get<long>(TA_MORE, 0, -1) == 0);
  }

  {
    fux::fml32buf in, out;
    in.put(TA_CLASS, 0, "T_SERVER");
    in.put(TA_OPERATION, 0, "GET");
    FBFR32 *outbuf = out.ptr();
    REQUIRE(tpadmcall(in.ptr(), &outbuf, 0) == 0);
    REQUIRE(Foccur32(outbuf, TA_GRPNO) >= 1);
    bool seven = false;
    for (FLDOCC32 i = 0; i < Foccur32(outbuf, TA_GRPNO); i++) {
      if (out.get<long>(TA_GRPNO, i, 0) == 7) {
        seven = true;
      }
    }
    REQUIRE(seven);
  }

  unsetenv("TUXCONFIG");
  fs::remove_all(dir);
}

TEST_CASE("offline MIB SET adds a group to the tuxconfig file", "[mib]") {
  // the offline SET path rewrites the TUXCONFIG file (pinned
  // behavior, see the SET branch in tpadmcall): add a group, then
  // read it back through a fresh GET, which reloads the file
  auto dir = fs::absolute("tmp/mibset-" + std::to_string(getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  auto cfgpath = dir / "tuxconfig";
  const std::string text = R"(*RESOURCES
IPCKEY 424242
MASTER tuxapp
MODEL SHM

*MACHINES
"localhost" LMID=tuxapp APPDIR="/app" TUXCONFIG="@CFG@" TUXDIR="/fux"

*GROUPS
GROUP1 LMID=tuxapp GRPNO=1

*SERVERS
pinger SRVGRP=GROUP1 SRVID=1
)";
  tuxconfig hdr = {};
  memcpy(hdr.magic, TUXCONFIG_MAGIC, 8);
  hdr.hdr_size = sizeof(hdr);
  hdr.version = TUXCONFIG_VERSION;
  hdr.text_off = sizeof(hdr);
  hdr.text_size = text.size();
  hdr.ipckey = 424242;
  hdr.flags = TUXCONFIG_FLAG_LOADED;
  {
    std::ofstream out(cfgpath, std::ios::binary);
    out.write(reinterpret_cast<const char *>(&hdr), sizeof(hdr));
    out.write(text.data(), text.size());
  }
  setenv("TUXCONFIG", cfgpath.c_str(), 1);

  // one group before the add
  {
    fux::fml32buf in, out;
    in.put(TA_CLASS, 0, "T_GROUP");
    in.put(TA_OPERATION, 0, "GET");
    FBFR32 *outbuf = out.ptr();
    REQUIRE(tpadmcall(in.ptr(), &outbuf, 0) == 0);
    REQUIRE(Foccur32(outbuf, TA_SRVGRP) == 1);
  }

  {
    fux::fml32buf in, out;
    in.put(TA_CLASS, 0, "T_GROUP");
    in.put(TA_OPERATION, 0, "SET");
    in.put(TA_SRVGRP, 0, "NEWGRP");
    in.put(TA_GRPNO, 0, 9L);
    in.put(TA_LMID, 0, "tuxapp");
    in.put(TA_STATE, 0, "NEW");  // creation requires the NEW state
    // fuxedo answers offline mutations through the same buffer
    // contract; accept either shape, then verify by re-reading
    FBFR32 *outbuf = out.ptr();
    tpadmcall(in.ptr(), &outbuf, 0);
  }

  {
    fux::fml32buf in, out;
    in.put(TA_CLASS, 0, "T_GROUP");
    in.put(TA_OPERATION, 0, "GET");
    FBFR32 *outbuf = out.ptr();
    REQUIRE(tpadmcall(in.ptr(), &outbuf, 0) == 0);
    REQUIRE(Foccur32(outbuf, TA_SRVGRP) == 2);
    // the new group is one of the two
    bool found = false;
    for (FLDOCC32 i = 0; i < 2; i++) {
      auto *name = Ffind32(outbuf, TA_SRVGRP, i, nullptr);
      if (name != nullptr && std::string(name) == "NEWGRP") {
        found = true;
      }
    }
    REQUIRE(found);
  }

  unsetenv("TUXCONFIG");
  fs::remove_all(dir);
}
