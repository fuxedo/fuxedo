// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <clara.hpp>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <signal.h>
#include <streambuf>
#include <sys/types.h>
#include <unistd.h>

#include <tpadm.h>
#include <userlog.h>

#include "fux.h"
#include "ipc.h"

#include "mib.h"
#include "bootctl.h"

namespace {
class nullbuf : public std::streambuf {
 public:
  int overflow(int c) override { return c; }
};
}  // namespace

int tpacall_queue(int msqid, const char *svc, char *data, long len, long flags);

extern "C" int _tmshutdown_main(int argc, char *argv[]) {
  bool show_help = false;
  bool yes = false;

  int srvid = -1;
  std::string grpname;
  std::string tmsgrpname;
  std::string srvname;
  std::string lmid;
  std::string ksig;
  bool admin_only = false;
  bool tms_only = false;
  bool no = false;
  bool quiet = false;
  bool nodrain = false;    // accepted; fuxedo does not drain clients
  bool clt_ign = false;    // accepted; same reason
  long wdelay = -1;
  bool noop_pause = false;
  long noop_seq = 0;
  long noop_minsrvs = 0;
  std::string errcmd;
  std::string noop_envlabel;

  auto parser =
      clara::Help(show_help) |
      clara::Opt(yes)["-y"]("answer Yes to all questions") |
      clara::Opt(no)["-n"](
          "the shutdown sequence is printed, but not performed") |
      clara::Opt(quiet)["-q"]("suppress the per-server shutdown messages") |
      clara::Opt(nodrain)["-r"](
          "do not wait for clients to drain (accepted for compatibility; "
          "fuxedo does not drain)") |
      clara::Opt(clt_ign)["-c"](
          "shut down regardless of connected clients (accepted for "
          "compatibility; fuxedo does not drain)") |
      clara::Opt(admin_only)["-A"](
          "shut down only administrative servers (BBL, GWADM, DMADM)") |
      clara::Opt(tms_only)["-S"]("shut down only the TMS servers") |
      clara::Opt(tmsgrpname, "grpname")["-T"](
          "shut down only the TMS servers of the named group") |
      clara::Opt(errcmd, "errcmd")["-e"](
          "command to run when a server does not shut down") |
      clara::Opt(noop_seq, "sequence")["-o"](
          "shutdown sequence number (accepted for compatibility; ignored)") |
      clara::Opt(noop_minsrvs, "minsrvs")["-m"](
          "minimum servers (accepted for compatibility; ignored)") |
      clara::Opt(noop_envlabel, "envlabel")["-E"](
          "environment label (accepted for compatibility; ignored)") |
      clara::Opt(wdelay, "delay")["-w"](
          "wait up to delay seconds for each server, then force the "
          "shutdown with SIGTERM and SIGKILL") |
      clara::Opt(noop_pause)["-p"](
          "pause between server shutdowns (accepted for compatibility; "
          "ignored)") |
      clara::Opt(srvid, "srvid")["-i"]("server's SRVID in TUXCONFIG") |
      clara::Opt(grpname, "grpname")["-g"]("server's SRVGRP in TUXCONFIG") |
      clara::Opt(srvname, "aout")["-s"]("shut down only servers named aout") |
      clara::Opt(lmid, "lmid")["-l"]("shut down only on the named LMID") |
      clara::Opt(ksig, "signal")["-k"](
          "send signal (e.g. TERM, KILL) to server processes");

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
    mib &m = getmib();

    if (!lmid.empty() && lmid != m.mach().lmid) {
      std::cerr << "lmid " << lmid << " not found on this machine"
                << std::endl;
      return -1;
    }

    fux::fml32buf buf;

    nullbuf sink;
    std::ostream hush(&sink);
    // shutdown status goes to stderr, like the platform
    std::ostream &report = quiet ? hush : std::cerr;

    if (!quiet && std::getenv("TUXCONFIG") != nullptr) {
      report << "Shutting down all admin and server processes in "
             << std::getenv("TUXCONFIG") << std::endl;
    }

    auto queues = m.queues();
    auto servers = m.servers();

    fux::bootctl::group_filters groups;
    if (!fux::bootctl::resolve_groups(m, grpname, tmsgrpname, groups)) {
      return -1;
    }
    size_t grpfilter = groups.grpfilter;
    size_t tmsgrpfilter = groups.tmsgrpfilter;
    bool any_failed = false;
    long stopped = 0;


    // shutdown order (platform rule): application servers without
    // SEQUENCE in reverse configuration order, then SEQUENCE servers
    // high to low, then TMS, and administrative servers last
    std::vector<size_t> order;
    auto rank = [&](server &s) {
      if (fux::bootctl::is_admin(s)) {
        return 3;
      }
      if (fux::bootctl::is_tms(s)) {
        return 2;
      }
      return s.sequence != 0 ? 1 : 0;
    };
    for (int r = 0; r < 4; r++) {
      std::vector<size_t> bucket;
      for (int i = servers->len - 1; i >= 0; i--) {
        if (rank(servers[i]) == r) {
          bucket.push_back(i);
        }
      }
      if (r == 1) {
        std::stable_sort(bucket.begin(), bucket.end(), [&](size_t a, size_t b) {
          return servers[a].sequence > servers[b].sequence;
        });
      }
      order.insert(order.end(), bucket.begin(), bucket.end());
    }

    for (auto oi : order) {
      auto &server = servers[oi];
      bool is_admin_srv = fux::bootctl::is_admin(server);
      bool is_tms_srv = fux::bootctl::is_tms(server);
      if (admin_only && !is_admin_srv) {
        continue;
      }
      if (tms_only && !is_tms_srv) {
        continue;
      }
      if (tmsgrpfilter != mib::badoff &&
          (server.group_idx != tmsgrpfilter || !is_tms_srv)) {
        continue;
      }
      if (srvid != -1 && srvid != server.srvid) {
        continue;
      }
      if (grpfilter != mib::badoff && server.group_idx != grpfilter) {
        continue;
      }
      if (!srvname.empty() && srvname != server.servername) {
        continue;
      }
      if (server.pid == 0) {
        continue;
      }
      {
        // the liveness check and the pid clear are one critical
        // section; a respawn or tmboot publish racing the clear would
        // otherwise be lost and leave a live, unreferenced server
        auto lock = m.data_lock();
        if (server.pid != 0 && !alive(server.pid)) {
          // stale entry from a crashed domain: no one would answer .stop
          server.pid = 0;
          m.cleanup_server_advertisements(oi);
          m.reset_server_runtime(oi);
          continue;
        }
      }
      // a live but not-yet-ACTive server is still booting: the .stop
      // request queues and is honored once tpsvrinit returns
      m.set_server_state(oi, state_t::SUSpended);
      servers[oi].shutdown_pending = true;

      // resource manager servers (SRVID >= 30000) are reported on a
      // Group Id row without the Server Id prefix; third-party
      // tooling parses exactly this shape
      const bool is_rm = server.srvid >= 30000;
      if (is_rm) {
        report << "\tGroup Id = " << server.grpno;
      } else {
        report << "\tServer Id = " << server.srvid
               << " Group Id = " << server.grpno;
      }
      if (no) {
        report << std::endl;
        continue;
      }

      if (!ksig.empty()) {
        int signo = ksig == "KILL" ? SIGKILL
                    : ksig == "TERM" ? SIGTERM
                                     : 0;
        if (signo == 0) {
          std::cerr << ":  unknown signal " << ksig << std::endl;
          continue;
        }
        if (kill(server.pid, signo) == -1) {
          report << ":  shutdown failed (" << tpstrerror(tperrno) << ")"
                 << std::endl;
          any_failed = true;
          continue;
        }
        for (int i = 0; i < 50 && alive(server.pid); i++) {
          struct timespec req = {0, 100000000};
          nanosleep(&req, nullptr);
        }
        // pinned on 12.2.2: the result word prints either way, and a
        // server that catches or ignores the signal stays running
        // (a caught SIGTERM breaks a service loop but is not a
        // shutdown request; only the process death clears the slot)
        if (!alive(server.pid)) {
          // a respawn publish can race the wait: only clear the slot
          // if the pid is still the one that just died
          auto lock = m.data_lock();
          if (server.pid != 0 && !alive(server.pid)) {
            server.pid = 0;
            m.cleanup_server_advertisements(oi);
            m.reset_server_runtime(oi);
          }
        }
        report << ":  SIG" << ksig << std::endl;
        stopped++;
        continue;
      }

      auto &queue = queues.at(server.rqaddr);

      buf.put(TA_SRVID, 0, server.srvid);
      buf.put(TA_GRPNO, 0, server.grpno);

      userlog("Requesting %s -g %d -i %d to shutdown", server.servername,
              server.grpno, server.srvid);

      int cd =
          tpacall_queue(queue.msqid, ".stop",
                        reinterpret_cast<char *>(*buf.ptrptr()), 0, TPNOTRAN);

      if (cd == -1) {
        report << ":  shutdown failed (" << tpstrerror(tperrno) << ")"
               << std::endl;
        any_failed = true;
      } else if (wdelay >= 0) {
        // bounded wait, then force: SIGTERM, another delay, SIGKILL.
        // the state flag is not the end of the wait: the server flips
        // it at the top of its exit path and can run teardown for
        // seconds afterwards (same contract as the MIB INA wait)
        auto deadline = [&](long secs) {
          for (long t = 0; t < secs * 10; t++) {
            if (!alive(server.pid)) {
              return true;
            }
            struct timespec req = {0, 100000000};
            nanosleep(&req, nullptr);
          }
          return !alive(server.pid);
        };
        if (deadline(wdelay)) {
          m.cleanup_server_advertisements(oi);
          report << ":  shutdown succeeded" << std::endl;
          stopped++;
        } else {
          // pinned on 12.2.2: the escalation rows print "timeout"
          // then "SIGTERM ... SIGKILL" regardless of which signal
          // actually brought the server down; the command exits 1
          // whenever the escalation had to fire
          report << ":  timeout" << std::endl;
          report << "\tServer Id = " << server.srvid
                 << " Group Id = " << server.grpno;
          kill(server.pid, SIGTERM);
          if (!deadline(wdelay)) {
            kill(server.pid, SIGKILL);
          }
          deadline(5);
          if (alive(server.pid)) {
            report << ":  shutdown failed (?)" << std::endl;
            // keep the pid: the process outlived SIGKILL (or its
            // identity is in doubt); clearing the slot would hide a
            // live server from the next boot's duplicate check
          } else {
            report << ":  SIGTERM ... SIGKILL" << std::endl;
            // clear only if no publish raced the death, same as above
            auto lock = m.data_lock();
            if (server.pid != 0 && !alive(server.pid)) {
              server.pid = 0;
              m.cleanup_server_advertisements(oi);
              m.reset_server_runtime(oi);
            }
          }
          stopped++;
          any_failed = true;
        }
      } else {
        // pinned on Oracle 12.2.2: the polite shutdown wait is
        // unbounded - tmshutdown sits in the reply wait until the
        // server finishes tpsvrdone and exits, however long that
        // takes (a 120s freeze kept it waiting the full 2m03s).
        // the wait doubles as a death watch: a server that exits
        // without answering (reply lost mid-teardown) releases the
        // wait instead of holding the shutdown forever
        int reply_rc = -1;
        for (;;) {
          reply_rc = tpgetrply(&cd, reinterpret_cast<char **>(buf.ptrptr()),
                               0, TPNOBLOCK);
          if (reply_rc != -1) {
            break;
          }
          if (tperrno != TPEBLOCK || !alive(server.pid)) {
            break;
          }
          struct timespec req = {0, 100000000};
          nanosleep(&req, nullptr);
        }
        for (int i = 0; i < 50 && alive(server.pid); i++) {
          struct timespec req = {0, 100000000};
          nanosleep(&req, nullptr);
        }

        if (!alive(server.pid)) {
          // gone with or without the reply: the shutdown completed
          m.cleanup_server_advertisements(oi);
          report << ":  shutdown succeeded" << std::endl;
          stopped++;
        } else if (reply_rc == -1) {
          report << ":  reply failed (" << tpstrerror(tperrno) << ")"
                 << std::endl;
          any_failed = true;
        } else {
          report << ":  shutdown failed (?)" << std::endl;
          any_failed = true;
        }
      }
    }
    if (any_failed && !errcmd.empty()) {
      if (system(errcmd.c_str()) == -1) {
      }
    }

    if (stopped == 1) {
      report << "1 process stopped." << std::endl;
    } else if (stopped > 1) {
      report << stopped << " processes stopped." << std::endl;
    }

    // the bulletin board goes before tpterm: tpterm resets the cached
    // mib singleton, and remove() must not touch the freed reference
    if (!no && !any_failed && srvid == -1 && grpname.empty() &&
        tmsgrpname.empty() && srvname.empty()) {
      m.remove();
    }
    tpterm();
    return any_failed ? 1 : 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return -1;
  }
}
