// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Client-side EventBroker entry points. Subscriptions go to the event
// server (TMUSREVT/TMSYSEVT) as ordinary service calls on .TMEVT - one
// writer keeps the on-disk database append-only and concurrency-safe.
// Posts and notifications read the subscription table in the bulletin
// board and push straight into the subscriber's unsolicited channel.

#include <signal.h>
#include <regex.h>
#include <sys/time.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include <atmi.h>
#include <fml32.h>
#include <evt_mib.h>
#include <tpadm.h>
#include <userlog.h>

#include "client.h"
#include "events.h"
#include "fux.h"
#include "mib.h"
#include "errors.h"
#include "misc.h"
#include "probes.h"
#include "trace.h"
#include "ws.h"

namespace {

constexpr char EVT_SVC[] = ".TMEVT";

// CLIENTID string form recorded in the subscription database; the first
// token carries the subscriber pid
std::string clientid_str(pid_t pid) {
  char buf[64];
  snprintf(buf, sizeof(buf), "0x%lx 0x0 0x2 0x0",
           static_cast<unsigned long>(pid));
  return buf;
}

bool ws_mode() { return fux::ws::ws_naddr() != nullptr; }

int tpsubscribe_impl(char *eventexpr, char *filter, TPEVCTL *ctl, long flags) {
  if (eventexpr == nullptr || eventexpr[0] == '\0') {
    TPERROR(TPEINVAL, "eventexpr is null or empty");
    return -1;
  }
  // delivery-class bits plus persistence; unknown bits are rejected.
  // TPSIGRSTRT (0x2) names a bit in the call-flags family that is
  // TPEVQUEUE in this word; the platform reads it as TPEVQUEUE yet
  // tolerates the bare bit with no queue name, delivering
  // unsolicited, so no special handling is needed (pinned against
  // 12.2.2 and 22.1, where passing TPSIGRSTRT subscribes fine)
  constexpr long valid = TPEVSERVICE | TPEVQUEUE | TPEVPERSIST | TPSIGRSTRT;
  if ((flags & ~valid) != 0) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpsubscribe");
    return -1;
  }
  long ctlflags = 0;
  const char *service = nullptr;
  const char *queue = nullptr;
  if (ctl != nullptr) {
    if ((ctl->flags & ~(TPEVSERVICE | TPEVQUEUE | TPEVPERSIST)) != 0) {
      TPERROR(TPEINVAL, "Invalid flags in evctl");
      return -1;
    }
    ctlflags = ctl->flags;
    service = ctl->name1[0] != '\0' ? ctl->name1 : nullptr;
    queue = ctl->name2[0] != '\0' ? ctl->name2 : nullptr;
  }
  long dclass = (flags | ctlflags) & (TPEVSERVICE | TPEVQUEUE);
  // a named delivery target decides the class; a bare class bit with
  // no name is tolerated like the platform does and falls back to
  // unsolicited delivery at post time
  if (service != nullptr) {
    dclass |= TPEVSERVICE;
  } else if (queue != nullptr) {
    dclass |= TPEVQUEUE;
  }
  if ((flags & TPEVPERSIST) != 0 && dclass == 0) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpsubscribe");
    return -1;
  }

  fux::fml32buf rq;
  rq.put(TA_CLASS, 0, "T_EVENT_CLIENT");
  rq.put(TA_EVENT_EXPR, 0, eventexpr);
  if (filter != nullptr && filter[0] != '\0') {
    rq.put(TA_EVENT_FILTER, 0, filter);
  }
  rq.put(TA_CLIENTID, 0, clientid_str(getpid()));
  rq.put(TA_FLAGS, 0, dclass);
  if (service != nullptr) {
    rq.put(TA_EVENT_SERVER, 0, service);
  } else if (queue != nullptr) {
    rq.put(TA_EVENT_SERVER, 0, queue);
  }
  fux::tpcall(EVT_SVC, rq, 0);
  return static_cast<int>(rq.get<long>(TA_SUBSCRIPTION_HANDLE, 0));
}

}  // namespace

namespace fux {
namespace events {

// Event expressions are regular expressions (the platform documents
// them as such); plain names hit the exact-match fast path, anything
// with metacharacters is matched as a POSIX ERE
static bool expr_matches(const char *expr, const char *eventname) {
  if (strcmp(expr, eventname) == 0) {
    return true;
  }
  regex_t re;
  if (regcomp(&re, expr, REG_EXTENDED | REG_NOSUB) != 0) {
    return false;
  }
  bool ok = regexec(&re, eventname, 0, nullptr, 0) == 0;
  regfree(&re);
  return ok;
}

int deliver(::mib &m, const char *eventname, char *data, long len) {
  struct action {
    int rpid;                     // unsol channel
    char target[XATMI_SERVICE_NAME_LENGTH + 1];  // service delivery
    bool service;
  };
  std::vector<action> actions;

  {
    auto lock = m.data_lock();
    auto &events = m.events();

    for (size_t i = 0; i < events.len; i++) {
      auto &sub = events.at(i);
      if (!sub.used || !expr_matches(sub.eventname, eventname)) {
        continue;
      }
      if (sub.rpid < 0) {
        // subscriber's reply queue unknown (client entry gone); drop
        events.free(i);
        continue;
      }
      if (kill(sub.pid, 0) == -1 && errno == ESRCH) {
        // subscriber vanished without unsubscribing
        events.free(i);
        continue;
      }
      if (sub.filter[0] != '\0') {
        if (data == nullptr) {
          continue;
        }
        char type[16];
        int ttrc = tptypes(data, type, nullptr);
        if (ttrc == -1) {
          return -1;
        }
        if (strcmp(type, "FML32") != 0) {
          continue;
        }
        try {
          if (sub.filter[0] != '\0' && sub.filtertree[0] == '\0') {
            // entry replayed where field tables were unavailable (or an
            // older record): compile lazily, the lock is held
            char *compiled = Fboolco32(sub.filter);
            unsigned tn = compiled == nullptr
                              ? 0
                              : static_cast<unsigned char>(compiled[0]) |
                                    (static_cast<unsigned char>(compiled[1])
                                     << 8);
            if (tn < 4 || tn + 1 > sizeof(sub.filtertree)) {
              continue;
            }
            std::copy_n(compiled, tn, sub.filtertree);
            sub.filtertree[tn] = '\0';
          }
          if (sub.filtertree[0] != '\0') {
            int ev = Fboolev32(reinterpret_cast<FBFR32 *>(data), sub.filtertree);
            if (ev <= 0) {
              continue;
            }
          }
        } catch (const std::exception &e) {
          continue;
        }
      }
      action a{};
      a.rpid = sub.rpid;
      a.service = sub.target[0] != '\0' && (sub.dclass & TPEVSERVICE) != 0;
      if (a.service) {
        checked_copy(sub.target, a.target);
      } else if (sub.target[0] != '\0') {
        // a named queue space without queue-delivery plumbing; drop
        // loudly rather than misdeliver to the unsolicited channel
        userlog("tppost: dropping queue-delivery subscriber pid %d: "
                "TPEVQUEUE delivery is not implemented", sub.pid);
        continue;
      }
      actions.push_back(a);
    }
  }

  // delivery happens outside the bulletin-board lock: a service call
  // routes through the board and would deadlock against our own lock
  for (auto &a : actions) {
    if (a.service) {
      char type[16] = "FML32";
      if (data != nullptr && tptypes(data, type, nullptr) == -1) {
        continue;
      }
      // a 0 len means "the whole typed buffer" (the tppost
      // convention), so size the copy with the same bufsize rule the
      // wire paths use
      long dlen = data != nullptr ? fux::mem::bufsize(data, len) : 1024;
      char *dbuf = tpalloc(type, nullptr, dlen);
      if (dbuf == nullptr) {
        continue;
      }
      if (data != nullptr) {
        memcpy(dbuf, data, dlen);
      }
      char *rcbuf = dbuf;
      long olen = 0;
      if (::tpcall(a.target, dbuf, data != nullptr ? len : 0, &rcbuf,
                   &olen, 0) == -1) {
        userlog("tppost: service delivery to %s failed: %s", a.target,
                tpstrerror(tperrno));
      }
      if (rcbuf != dbuf) {
        tpfree(dbuf);
      }
      tpfree(rcbuf);
      continue;
    }
    fux::ipc::msg note;
    note->mtype = 1;
    note->cat = fux::ipc::unsol;
    checked_copy(eventname, note->servicename);
    note.set_data(data, len);
    if (!fux::ipc::qsend(a.rpid, note, 0, fux::ipc::flags::noblock)) {
      userlog("tppost: dropping subscriber queue %d: %s", a.rpid,
              strerror(errno));
    }
  }
  fux::atmi::reset_tperrno();
  return 0;
}

void post_sys(::mib &m, const char *name, const char *severity,
              const char *state, const char *description,
              const char *servername, long srvid, long grpno) {
  fux::fml32buf ev;
  ev.put(TA_EVENT_NAME, 0, name);
  ev.put(TA_EVENT_SEVERITY, 0, severity);
  ev.put(TA_EVENT_LMID, 0, m.mach().lmid);
  timeval tv{};
  gettimeofday(&tv, nullptr);
  ev.put(TA_EVENT_TIME, 0, static_cast<long>(tv.tv_sec));
  ev.put(TA_EVENT_USEC, 0, static_cast<long>(tv.tv_usec));
  ev.put(TA_EVENT_DESCRIPTION, 0, description);
  // the failing server's MIB record, like the platform: subscribers
  // can read identity straight out of the buffer
  ev.put(TA_CLASS, 0, "T_SERVER");
  if (state != nullptr) {
    ev.put(TA_STATE, 0, state);
  }
  ev.put(TA_SERVERNAME, 0, servername);
  ev.put(TA_SRVID, 0, srvid);
  ev.put(TA_GRPNO, 0, grpno);
  fux::events::deliver(m, name, reinterpret_cast<char *>(ev.ptr()), 0);
}

}  // namespace events
}  // namespace fux

long tpsubscribe(char *eventexpr, char *filter, TPEVCTL *ctl, long flags) {
  fux::trace::event("{ tpsubscribe(\"%s\")", eventexpr);
  FUX_PROBE1(tpsubscribe__entry, eventexpr);
  // no ws_mode gate: tpcall routes the .TMEVT request through WSL when
  // WSNADDR is set, so workstation clients can subscribe too
  long rc = fux::atmi::exception_boundary(
      [&] { return static_cast<long>(tpsubscribe_impl(eventexpr, filter, ctl, flags)); },
      -1L);
  fux::trace::event("} tpsubscribe = %ld", rc);
  return rc;
}

int tpunsubscribe(long subscription, long flags) {
  fux::trace::event("{ tpunsubscribe(%ld)", subscription);
  int rc = fux::atmi::exception_boundary(
      [&] {
        if (flags != 0) {
          TPERROR(TPEINVAL, "Invalid flags passed to tpunsubscribe");
          return -1;
        }

        fux::fml32buf rq;
        rq.put(TA_CLASS, 0, "T_EVENT_CLIENT");
        rq.put(TA_SUBSCRIPTION_HANDLE, 0, subscription);
        rq.put(TA_CLIENTID, 0, clientid_str(getpid()));
        fux::tpcall(EVT_SVC, rq, 0);
        fux::atmi::reset_tperrno();
        return 0;
      },
      -1);
  fux::trace::event("} tpunsubscribe = %d", rc);
  return rc;
}

int tppost(char *eventname, char *data, long len, long flags) {
  (void)flags;  // no flag values are defined; the platform ignores the
                // whole word (pinned against Oracle 12.2.2)
  fux::trace::event("{ tppost(\"%s\", %ld)", eventname, len);
  FUX_PROBE2(tppost__entry, eventname, len);
  int rc = -1;
  if (ws_mode()) {
    // workstation clients have no bulletin board: the event server
    // matches subscribers and delivers on our behalf
    rc = fux::atmi::exception_boundary(
        [&] {
          if (eventname == nullptr || eventname[0] == '\0') {
            TPERROR(TPEINVAL, "eventname is null or empty");
            return -1;
          }
          fux::fml32buf rq;
          rq.put(TA_CLASS, 0, "T_EVENT_CLIENT");
          rq.put(TA_EVENT_EXPR, 0, eventname);
          fux::ipc::msg note;
          note.set_data(data, len);
          rq.put(fux::evw::f_data(), 0,
                 std::string(note->data, note.size_data()));
          fux::tpcall(EVT_SVC, rq, 0);
          fux::atmi::reset_tperrno();
          return 0;
        },
        -1);
  } else {
    rc = fux::atmi::exception_boundary(
        [&] {
          if (eventname == nullptr || eventname[0] == '\0') {
            TPERROR(TPEINVAL, "eventname is null or empty");
            return -1;
          }
          auto &m = getmib();
          return fux::events::deliver(m, eventname, data, len);
        },
        -1);
  }
  fux::trace::event("} tppost = %d", rc);
  return rc;
}

int tpnotify(CLIENTID *cltid, char *data, long len, long flags) {
  (void)flags;  // ignored, like the platform (pinned 12.2.2)
  fux::trace::event("{ tpnotify(%ld)", cltid ? cltid->clientdata[0] : -1L);
  int rc = -1;
  if (ws_mode()) {
    TPERROR(TPESYSTEM, "tpnotify is not available in workstation mode");
  } else {
    rc = fux::atmi::exception_boundary(
        [&] {
          if (cltid == nullptr) {
            TPERROR(TPEINVAL, "cltid is null");
            return -1;
          }
          // flags are ignored, like the platform (pinned 12.2.2)
          pid_t pid = static_cast<pid_t>(cltid->clientdata[0]);

          auto &m = getmib();
          auto lock = m.data_lock();
          int rpid = -1;
          for (size_t i = 0; i < m.accessers().length(); i++) {
            auto &a = m.accessers().at(i);
            if (a.valid() && a.pid == pid) {
              rpid = a.rpid;
              break;
            }
          }
          if (rpid == -1) {
            // the platform drops notifications to unknown clients
            // silently (pinned 12.2.2: tpnotify to a zeroed CLIENTID
            // returns 0); a full queue is the same - best effort
            fux::atmi::reset_tperrno();
            return 0;
          }

          fux::ipc::msg note;
          note->mtype = 1;
          note->cat = fux::ipc::unsol;
          note->servicename[0] = '\0';
          note.set_data(data, len);
          if (!fux::ipc::qsend(rpid, note, 0, fux::ipc::flags::noblock)) {
            userlog("tpnotify: dropping notification for client %d: %s", pid,
                    strerror(errno));
            fux::atmi::reset_tperrno();
            return 0;
          }
          fux::atmi::reset_tperrno();
          return 0;
        },
        -1);
  }
  fux::trace::event("} tpnotify = %d", rc);
  return rc;
}

int tpbroadcast(char * /*lmid*/, char *usrname, char *cltname, char *data,
                long len, long flags) {
  (void)flags;  // ignored, like the platform (pinned 12.2.2)
  fux::trace::event("{ tpbroadcast(\"%s\")",
                    cltname != nullptr ? cltname : "");
  int rc = -1;
  if (ws_mode()) {
    TPERROR(TPESYSTEM, "tpbroadcast is not available in workstation mode");
  } else {
    rc = fux::atmi::exception_boundary(
        [&] {
          auto &m = getmib();
          auto lock = m.data_lock();

          fux::ipc::msg note;
          note->mtype = 1;
          note->cat = fux::ipc::unsol;
          note->servicename[0] = '\0';
          note.set_data(data, len);

          for (size_t i = 0; i < m.accessers().length(); i++) {
            auto &a = m.accessers().at(i);
            if (!a.valid() || a.rpid < 0) {
              continue;
            }
            // empty or NULL filter matches every client
            if (cltname != nullptr && cltname[0] != '\0' &&
                strcmp(a.cltname, cltname) != 0) {
              continue;
            }
            if (usrname != nullptr && usrname[0] != '\0' &&
                strcmp(a.usrname, usrname) != 0) {
              continue;
            }
            // lmid is accepted for signature compatibility; a single
            // machine matches all values
            if (!fux::ipc::qsend(a.rpid, note, 0, fux::ipc::flags::noblock)) {
              userlog("tpbroadcast: dropping client pid %d: %s", a.pid,
                      strerror(errno));
            }
          }
          fux::atmi::reset_tperrno();
          return 0;
        },
        -1);
  }
  fux::trace::event("} tpbroadcast = %d", rc);
  return rc;
}

// tpsetunsol/tpchkunsol live in client.cpp: they need the thread-local
// client context, which is file-local there.
