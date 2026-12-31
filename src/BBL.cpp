// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <xa.h>
#include <algorithm>
#include <fcntl.h>
#include <spawn.h>
#include <sstream>
#include <sys/wait.h>

#include "misc.h"
#include "fux.h"
#include "compat.h"
#include "events.h"
#include "mib.h"
#include "servermain.h"

#include <atmi.h>
#include <stdio.h>
#include <evt_mib.h>
#include <tpadm.h>
#include <userlog.h>
#include <xa.h>

extern char **environ;

#if defined(__cplusplus)
extern "C" {
#endif
void TMIB(TPSVCINFO *);
int _tmrunserver(int);
extern struct xa_switch_t tmnull_switch;
extern int _tmbuilt_with_thread_option;
#if defined(__cplusplus)
}
#endif

static int bbl_svrinit(int, char **);

static struct tmdsptchtbl_t _tmdsptchtbl[] = {
    {".TMIB", "TMIB", TMIB, 0, 0, NULL}, {NULL, NULL, NULL, 0, 0, NULL}};
static struct tmsvrargs_t tmsvrargs =
    fuxedo_server_args(&tmnull_switch, _tmdsptchtbl, true, bbl_svrinit, tpsvrdone);
static struct tmsvrargs_t *_tmgetsvrargs() { return &tmsvrargs; }

extern "C" int _BBL_main(int argc, char **argv) {
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, _tmgetsvrargs());
}

static void handle_blocktime() {
  mib &m = getmib();
  auto now = std::chrono::steady_clock::now();

  auto accessers = m.accessers();
  for (size_t i = 0; i < accessers->len; i++) {
    auto &acc = accessers[i];
    if (!acc.valid()) {
      continue;
    }
    if (acc.rpid_timeout < now) {
      fux::ipc::msg req;
      req->cat = fux::ipc::unblock;
      userlog("Sending unblock message to client=%d queue=%0x", int(i),
              acc.rpid);
      // the receive side may be gone with its queue stuffed full: send
      // with the cadence-retry window instead of blocking BBL outright
      if (!fux::ipc::qsend(acc.rpid, req, 30000, fux::ipc::flags::noflags)) {
        userlog("Unblock message to client=%d could not be delivered, "
                "queue stayed full for 30s",
                int(i));
      }
    }
  }
}

static void monitor_servers();

// MAXGEN/RESTART: fork+exec a fresh instance of a dead server from the
// watchdog, the way tmboot starts it (server re-registers itself and
// flips its entry ACTive during init).
static void respawn(server &srv, const std::string &path) {
  std::string grpno = std::to_string(srv.grpno);
  std::string srvid = std::to_string(srv.srvid);
  // the platform re-execs a restarted server with its full command
  // line; a bare -A here made respawns parse application arguments
  // (database connect strings) as "-A" (pinned on the customer
  // container's restart loops)
  auto clopt = split_clopt(srv.clopt);
  std::vector<const char *> argv = {srv.servername, "-g", grpno.c_str(),
                                    "-i", srvid.c_str()};
  for (auto &tok : clopt) {
    argv.push_back(tok.c_str());
  }
  argv.push_back(nullptr);

  auto appdir = fux::compat::first_appdir(getmib().mach().appdir);
  pid_t pid = 0;
  int rc = 0;
  bool already_up = false;
  {
    // re-check under the lock and publish the pid in the same critical
    // section: a tmboot racing the respawn either sees the new pid here
    // or its own server wins at registration; never both. A shutdown
    // or DEA that marked the entry between the watchdog's decision and
    // this spawn wins too: reviving it would resurrect a server that
    // was deliberately put down
    auto lock = getmib().data_lock();
    if (srv.pid != 0 && alive(srv.pid)) {
      already_up = true;
    } else if (srv.state != state_t::ACTive) {
      return;
    } else {
      pid = fork();
      if (pid == 0) {
        if (!appdir.empty() && chdir(appdir.c_str()) == -1) {
          _exit(127);
        }
        if (freopen("/dev/null", "r", stdin) == nullptr ||
            freopen("stdout", "a", stdout) == nullptr ||
            freopen("stderr", "a", stderr) == nullptr) {
          _exit(127);
        }
        setenv("PATH", path.c_str(), 1);
        execvp(srv.servername, const_cast<char *const *>(&argv[0]));
        _exit(127);
      }
      if (pid < 0) {
        rc = errno;
      }
      if (rc == 0) {
        srv.pid = pid;
      }
    }
  }
  if (already_up) {
    return;
  }
  if (rc != 0) {
    userlog("Unable to restart %s -g %s -i %s: %s", srv.servername,
            grpno.c_str(), srvid.c_str(), strerror(rc));
    return;
  }
}

static std::string evdesc(const char *fmt, const char *name, long grp,
                          long srvid) {
  char buf[256];
  snprintf(buf, sizeof(buf), fmt, name, grp, srvid);
  return buf;
}

static void maybe_restart(mib &m, server &srv) {
  if (!srv.restart) {
    return;
  }

  time_t now = time(nullptr);
  if (!srv.consume_restart_slot(now)) {
    userlog("Not restarting %s -g %d -i %d: MAXGEN=%d reached within GRACE=%ld",
            srv.servername, srv.grpno, srv.srvid, srv.maxgen, srv.grace);
    // the system event catalog (pinned against the platform):
    // generation limit, cleanup, and the state transition
    fux::events::post_sys(m, ".SysServerMaxgen", "ERROR", nullptr,
                          evdesc("server %s (group %ld, id %ld) exceeded the "
                                 "restart generation limit",
                                 srv.servername, srv.grpno, srv.srvid)
                              .c_str(),
                          srv.servername, srv.srvid, srv.grpno);
    fux::events::post_sys(m, ".SysServerCleaning", "ERROR", nullptr,
                          evdesc("server %s (group %ld, id %ld) is being "
                                 "cleaned up",
                                 srv.servername, srv.grpno, srv.srvid)
                              .c_str(),
                          srv.servername, srv.srvid, srv.grpno);
    fux::events::post_sys(m, ".SysServerState", "INFO", "CLEANING",
                          evdesc("server %s (group %ld, id %ld) state "
                                 "changed to CLEANING",
                                 srv.servername, srv.grpno, srv.srvid)
                              .c_str(),
                          srv.servername, srv.srvid, srv.grpno);
    return;
  }

  std::ostringstream path;
  path << m.mach().tuxdir << "/bin:" << m.mach().appdir << ":"
       << fux::util::getenv("PATH", "");

  userlog("Restarting %s -g %d -i %d, generation %d", srv.servername,
          srv.grpno, srv.srvid, srv.generation);
  fux::events::post_sys(m, ".SysServerRestarting", "ERROR", nullptr,
                        evdesc("server %s (group %ld, id %ld) is restarting",
                               srv.servername, srv.grpno, srv.srvid)
                            .c_str(),
                        srv.servername, srv.srvid, srv.grpno);
  fux::events::post_sys(m, ".SysServerState", "INFO", "RESTARTING",
                        evdesc("server %s (group %ld, id %ld) state changed "
                               "to RESTARTING",
                               srv.servername, srv.grpno, srv.srvid)
                            .c_str(),
                        srv.servername, srv.srvid, srv.grpno);
  respawn(srv, path.str());
}

// *SERVICES SVCTIMEOUT: a call running past its limit gets the server
// killed and the caller answered TPESVCERR with TPED_SVCTIMEOUT, like
// the platform (pinned in tmp/detprobe). Restart afterwards follows
// the normal dead-server path (RESTART/Y/MAXGEN)
static void monitor_svctimeouts() {
  mib &m = getmib();
  auto servers = m.servers();
  auto services = m.services();
  time_t now = time(nullptr);

  for (size_t i = 0; i < servers->len; i++) {
    auto &srv = servers[i];
    if (srv.pid == 0 || srv.currservice[0] == '\0' ||
        srv.dispatch_service < 0) {
      continue;
    }
    long limit = services.at(srv.dispatch_service).svctimeout;
    if (limit <= 0 || now - srv.dispatch_time <= limit) {
      continue;
    }
    int replyq = srv.dispatch_replyq;
    long cd = srv.dispatch_cd;
    char svcname[128];
    checked_copy(srv.currservice, svcname);
    // disarm before killing: the next tick must not answer twice
    srv.currservice[0] = '\0';
    srv.dispatch_service = -1;
    userlog("SVCTIMEOUT: %s -g %d -i %d killed, service %s ran past %lds",
            srv.servername, srv.grpno, srv.srvid, svcname, limit);
    kill(srv.pid, SIGKILL);
    if (replyq != -1) {
      fux::ipc::msg res;
      res->cat = fux::ipc::application;
      res->mtype = cd;
      res->cd = cd;
      res->rval = TPESVCERR;
      res->errdetail = TPED_SVCTIMEOUT;
      res->rcode = 0;
      res->replyq = -1;
      res->caller = getpid();
      if (!fux::ipc::qsend(replyq, res, 0, fux::ipc::noblock)) {
        userlog("SVCTIMEOUT: caller of %s left no room for the error reply",
                svcname);
      }
    }
  }
}

static void monitor_servers() {
  mib &m = getmib();
  auto servers = m.servers();

  for (int i = servers->len - 1; i >= 0; i--) {
    auto &server = servers[i];
    bool dead = false;
    bool was_active = false;
    {
      // the check and the pid clear are one critical section: a racing
      // tmboot publish (or respawn) must not be lost to the zeroing,
      // or the server spawns twice and both instances stay up
      auto lock = m.data_lock();
      if (server.pid == 0) {
        continue;
      }
      if (!alive(server.pid)) {
        // Only an ACTive server is restarted: tmshutdown marks its targets
        // SUSpended and a clean exit leaves INActive, so neither is revived.
        was_active = server.state == state_t::ACTive;
        server.pid = 0;
        m.cleanup_server_advertisements(i);
        m.reset_server_runtime(i);
        dead = true;
      }
    }
    if (!dead) {
      continue;
    }
    if (was_active) {
      // system event catalog (pinned against the platform): death and
      // state change on the way down, restart/cleanup events from
      // maybe_restart
      fux::events::post_sys(m, ".SysServerDied", "ERROR", nullptr,
                            evdesc("server %s (group %ld, id %ld) died",
                                   server.servername, server.grpno,
                                   server.srvid)
                                .c_str(),
                            server.servername, server.srvid, server.grpno);
      fux::events::post_sys(
          m, ".SysServerState", "INFO", "DEAD",
          evdesc("server %s (group %ld, id %ld) state changed to DEAD",
                 server.servername, server.grpno, server.srvid)
              .c_str(),
          server.servername, server.srvid, server.grpno);
      maybe_restart(m, server);
    }
    if (server.pid == 0) {
      // no restart (RESTART=N, MAXGEN exhausted, spawn failed, or a
      // racing boot claimed the entry): the server is gone, drop it
      // from the queue's active count
      m.set_server_state(i, state_t::INActive);
    }
  }
}

static void monitor_clients() {
  mib &m = getmib();
  auto accessers = m.accessers();

  for (int i = accessers->len - 1; i >= 0; i--) {
    auto &accesser = accessers[i];
    if (accesser.pid == 0) {
      continue;
    }
    // same lost-publish class as the server sweep: tpinit can claim
    // the slot between the check and the clear
    auto lock = m.data_lock();
    if (accesser.pid != 0 && !alive(accesser.pid)) {
      accesser.pid = 0;
      if (accesser.rpid != 0) {
        fux::ipc::qdelete(accesser.rpid);
        accesser.rpid = 0;
      }
    }
  }
}

// Reap respawned server children; without this they stay zombies and
// kill(pid, 0) keeps reporting them as alive, blocking any restart.
static void reap_children() {
  int status = 0;
  while (waitpid(-1, &status, WNOHANG) > 0) {
    if (WIFSIGNALED(status)) {
      userlog("Server child killed by signal %d", WTERMSIG(status));
    }
  }
}

static void run_watchdog() {
  while (true) {
    std::this_thread::sleep_for(std::chrono::seconds(1));

    reap_children();
    handle_blocktime();
    monitor_svctimeouts();
    monitor_servers();
    monitor_clients();
  }
}

static int bbl_svrinit(int, char *[]) {
  std::thread t(run_watchdog);
  t.detach();
  return 0;
}

extern "C" void TMIB(TPSVCINFO *svcinfo) {
  fux::fml32buf rq(svcinfo);
  fux::fml32buf rs;

  // MIB failures fail the call; the reply carries TA_ERROR/TA_STATUS
  if (fux::tpadmcall_service(rq.ptr(), rs.ptrptr(), 0,
                             static_cast<pid_t>(svcinfo->cltid.clientdata[0]),
                             svcinfo->cltid.clientdata[1]) == -1) {
    fux::tpreturn(TPFAIL, 0, rs);
  }

  fux::tpreturn(TPSUCCESS, 0, rs);
}
