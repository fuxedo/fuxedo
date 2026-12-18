// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// TMQFORWARD server: dequeues messages from a queue and forwards each to
// the service named by the queue. Booted like an application server with
//   TMQFORWARD SRVGRP=QUE SRVID=5 CLOPT="-- -q STRING [-t trantime]
//     [-i idletime] [-e] [-d] [-n] [-f delay] [-b timeout]"
// in a group whose OPENINFO is "TUXEDO/QM:<device>:<qspace>".
//
// Each forward runs in one transaction: the dequeue stages on this
// group's QM branch and the target service joins the same transaction,
// so its work commits or aborts together with the dequeue. A failed
// call aborts - the message returns to the queue and is redelivered
// after the queue's retry delay. When a message's delivery attempts
// exceed the queue's retries limit it moves to the message's failure
// queue, or to the queue space error queue, with a ULOG note; with no
// such queue it is dropped. The platform keeps the delivery count in
// the message header (surviving restarts); this implementation counts
// in memory, which only changes behavior across a TMQFORWARD restart.

#include "fuxstr.h"
#include <xa.h>

#include <atmi.h>
#include <stdio.h>
#include <string.h>
#include <userlog.h>

#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "fux.h"
#include "mib.h"
#include "misc.h"
#include "qm.h"
#include "tmqwire.h"
#include "trx.h"
#include "servermain.h"

static std::string g_qspace;
static std::string g_queue;  // primary queue: setup and limits come from it
static std::vector<std::string> g_queues;
static long g_trantime = 60;    // -t: tpbegin timeout for each forward
static long g_idletime = 30;    // -i: idle wait once the queue drains
static bool g_exit_on_empty = false;  // -e: exit when no messages
static bool g_delete_on_fail = false; // -d: failed+replied -> failure queue
static bool g_notran = false;         // -n: forward with TPNOTRAN
static long g_fwdelay = -1;           // -f: fire-and-forget, delay seconds
static long g_retries = 0;      // 0 = redeliver until the queue gives up
static long g_retrydelay = 0;   // seconds between deliveries

// delivery attempts per message id; the platform persists this in the
// message header, we count per TMQFORWARD run
static std::map<std::string, int> g_attempts;
static std::mutex g_attempts_mu;

static std::string error_queue() {
  auto meta =
      fux::qm::read_meta(fux::qm::qspace_dir(g_qspace) / fux::qm::META_FILE);
  auto it = meta.find("errque");
  return it == meta.end() ? "" : it->second;
}

static void queue_limits() {
  auto meta = fux::qm::read_meta(fux::qm::queue_dir(g_qspace, g_queue) /
                                 fux::qm::META_FILE);
  auto it = meta.find("retries");
  if (it != meta.end()) {
    g_retries = atol(it->second.c_str());
  }
  it = meta.find("retrydelay");
  if (it != meta.end()) {
    g_retrydelay = atol(it->second.c_str());
  }
}

static void wait_between_deliveries() {
  std::this_thread::sleep_for(std::chrono::seconds(g_retrydelay > 0
                                                       ? g_retrydelay
                                                       : 1));
}

// Gives up on a message after the queue's retries limit: moves it to
// its failure queue when one exists (the message's own failurequeue
// first, then the queue space error queue).
static void dead_letter(const TPQCTL *ctl, const char *data, long len) {
  std::string dest = ctl->failurequeue;
  if (dest.empty()) {
    dest = error_queue();
  }
  if (dest.empty()) {
    userlog("TMQFORWARD: delivery attempts exhausted; no failure queue, "
            "message dropped");
    return;
  }
  TPQCTL ectl = {};
  std::string payload;
  if (data != nullptr && len > 0) {
    payload.assign(data, len);
  }
  fux::tmq::exec_enqueue(g_qspace.c_str(), dest.c_str(), &ectl, payload);
  userlog("TMQFORWARD: delivery attempts exhausted; message moved to %s",
          dest.c_str());
}

// fire-and-forget mode (-f): the message leaves the queue for good and
// the service is invoked without a reply; delay throttles the stream
static void forward_loop_noreply(std::string queue) {
  while (true) {
    TPQCTL ctl = {};
    char *data = tpalloc(const_cast<char *>("CARRAY"), nullptr, 1024);
    long len = 0;
    int rc = fux::tmq::exec_dequeue(g_qspace.c_str(), queue.c_str(), &ctl,
                                    &data, &len, 0);
    if (rc == -1) {
      tpfree(data);
      bool empty = tperrno == TPEDIAGNOSTIC && ctl.diagnostic == QMENOMSG;
      if (empty) {
        if (g_exit_on_empty) {
          userlog("TMQFORWARD: queue %s is empty, exiting", queue.c_str());
          tpclose();
          exit(0);
        }
        std::this_thread::sleep_for(std::chrono::seconds(g_idletime));
        continue;
      }
      userlog("TMQFORWARD: dequeue from %s failed: %s", queue.c_str(),
              tpstrerror(tperrno));
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }
    if (tpacall(const_cast<char *>(queue.c_str()), data, len,
                TPNOREPLY | TPNOTRAN) == -1) {
      userlog("TMQFORWARD: forward to %s failed: %s", queue.c_str(),
              tpstrerror(tperrno));
    }
    tpfree(data);
    if (g_fwdelay > 0) {
      std::this_thread::sleep_for(std::chrono::seconds(g_fwdelay));
    }
  }
}

static void forward_loop(std::string queue) {
  while (true) {
    // one transaction per forward: dequeue + service work commit or
    // abort together
    if (tpbegin(g_trantime, 0) == -1) {
      userlog("TMQFORWARD: tpbegin failed: %s", tpstrerror(tperrno));
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }
    TPQCTL ctl = {};
    ctl.flags = TPQREPLYQ | TPQMSGID;  // learn reply queue and message id
    char *data = tpalloc(const_cast<char *>("CARRAY"), nullptr, 1024);
    long len = 0;
    // -e probes without waiting so an empty queue ends the server;
    // otherwise the blocking dequeue doubles as the idle wait and a
    // new message wakes it immediately
    int rc = fux::tmq::exec_dequeue(g_qspace.c_str(), queue.c_str(), &ctl,
                                    &data, &len,
                                    g_exit_on_empty ? 0 : TPQWAIT);
    if (rc == -1) {
      // capture the reason before the abort resets tperrno
      auto err = tperrno;
      bool empty = err == TPEDIAGNOSTIC && ctl.diagnostic == QMENOMSG;
      tpfree(data);
      tpabort(0);
      if (empty && g_exit_on_empty) {
        userlog("TMQFORWARD: queue %s is empty, exiting", queue.c_str());
        // the loop runs on a worker thread; -e ends the whole server,
        // like the platform's single-threaded process exiting
        tpclose();
        exit(0);
      }
      if (empty || err == TPETIME) {
        // the blocking dequeue is the idle wait; a new message wakes
        // it immediately, so no extra sleep here
        continue;
      }
      userlog("TMQFORWARD: dequeue from %s failed: %s", queue.c_str(),
              tpstrerror(err));
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }

    std::string msgid(ctl.msgid, fux::strnlen(ctl.msgid, TMMSGIDLEN));
    int fret = ::tpcall(const_cast<char *>(queue.c_str()), data, len,
                        reinterpret_cast<char **>(&data), &len,
                        g_notran ? TPNOTRAN : 0);
    if (fret == -1) {
      // the abort below resets tperrno: capture the reason first
      std::string why = tpstrerror(tperrno);
      tpabort(0);  // the message returns to the queue for a retry
      // -d: a failed service that still produced a reply ends the
      // message's life - it is taken off the queue and the reply goes
      // to its failure queue
      if (g_delete_on_fail && data != nullptr && len > 0) {
        TPQCTL del = {};
        del.flags = TPQGETBYMSGID;
        memcpy(del.msgid, msgid.c_str(),
               std::min(msgid.size(), sizeof(del.msgid)));
        char *gone = tpalloc(const_cast<char *>("CARRAY"), nullptr, 1024);
        long glen = 0;
        if (tpbegin(g_trantime, 0) != -1) {
          if (fux::tmq::exec_dequeue(g_qspace.c_str(), queue.c_str(), &del,
                                     &gone, &glen, 0) != -1) {
            tpcommit(0);
          } else {
            tpabort(0);
          }
        }
        tpfree(gone);
        dead_letter(&ctl, data, len);
        {
          std::lock_guard<std::mutex> lock(g_attempts_mu);
          g_attempts.erase(msgid);
        }
        tpfree(data);
        continue;
      }
      int att = 0;
      {
        std::lock_guard<std::mutex> lock(g_attempts_mu);
        att = ++g_attempts[msgid];
      }
      userlog("TMQFORWARD: forward to %s failed: %s (delivery %d)",
              queue.c_str(), why.c_str(), att);
      if (g_retries > 0 && att > g_retries) {
        {
          std::lock_guard<std::mutex> lock(g_attempts_mu);
          g_attempts.erase(msgid);
        }
        dead_letter(&ctl, data, len);
      } else {
        wait_between_deliveries();
      }
      tpfree(data);
      continue;
    }
    if (tpcommit(0) == -1) {
      userlog("TMQFORWARD: commit of %s forward failed: %s",
              queue.c_str(), tpstrerror(tperrno));
      tpfree(data);
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }
    {
      std::lock_guard<std::mutex> lock(g_attempts_mu);
      g_attempts.erase(msgid);
    }
    if (ctl.replyqueue[0] != '\0' && data != nullptr && len > 0) {
      // the reply goes to the queue named by the originator
      std::string wire;
      long used = fux::mem::bufsize(data, len);
      if (used > 0) {
        wire.resize(used);
        if (fux::mem::tpexport_raw(data, len, &wire[0], &used, 0) != -1) {
          wire.resize(used);
          TPQCTL rctl = {};
          fux::tmq::exec_enqueue(g_qspace.c_str(), ctl.replyqueue, &rctl,
                                 wire);
        }
      }
    }
    tpfree(data);
  }
}

// OPENINFO "TUXEDO/QM:<device>:<qspace>" -> QMCONFIG=<device>, qspace
static bool setup_qspace() {
  auto &m = getmib();
  auto groups = m.groups();
  for (size_t i = 0; i < groups.length(); i++) {
    auto &g = groups.at(i);
    if (g.grpno != fux::tx::grpno) {
      continue;
    }
    std::string info = g.openinfo;
    const std::string prefix = "TUXEDO/QM:";
    if (info.compare(0, prefix.size(), prefix) != 0) {
      userlog("TMQFORWARD requires OPENINFO starting with TUXEDO/QM:");
      return false;
    }
    auto rest = info.substr(prefix.size());
    auto colon = rest.find(':');
    if (colon == std::string::npos) {
      userlog("TMQFORWARD OPENINFO must be TUXEDO/QM:<device>:<qspace>");
      return false;
    }
    setenv("QMCONFIG", rest.substr(0, colon).c_str(), 1);
    g_qspace = rest.substr(colon + 1);
    fux::qm::validate_qspace_name(g_qspace);
    return true;
  }
  userlog("TMQFORWARD group %d not found", fux::tx::grpno);
  return false;
}

static int tmqforward_svrinit(int argc, char *argv[]) {
  for (int i = 0; i < argc; i++) {
    if (strcmp(argv[i], "-q") == 0 && i + 1 < argc) {
      // one or more queues; each gets its own forwarding loop
      std::string list = argv[++i];
      size_t pos = 0;
      while (pos <= list.size()) {
        auto comma = list.find(',', pos);
        auto q = list.substr(pos, comma == std::string::npos
                                      ? std::string::npos
                                      : comma - pos);
        if (!q.empty()) {
          g_queues.push_back(q);
        }
        pos = comma == std::string::npos ? list.size() + 1 : comma + 1;
      }
    } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
      g_trantime = atol(argv[++i]);
    } else if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
      g_idletime = atol(argv[++i]);
    } else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
      i++;  // block timeout: accepted for compatibility, no effect
    } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
      g_fwdelay = atol(argv[++i]);
    } else if (strcmp(argv[i], "-e") == 0) {
      g_exit_on_empty = true;
    } else if (strcmp(argv[i], "-d") == 0) {
      g_delete_on_fail = true;
    } else if (strcmp(argv[i], "-n") == 0) {
      g_notran = true;
    }
  }
  if (g_queues.empty()) {
    userlog("TMQFORWARD: -q <queue> is required");
    return -1;
  }
  g_queue = g_queues.front();
  if (!setup_qspace()) {
    return -1;
  }
  queue_limits();
  if (tpopen() == -1) {
    userlog("TMQFORWARD: tpopen failed: %s", tpstrerror(tperrno));
    return -1;
  }
  // one forwarding loop per queue, like the platform's server which
  // scans the -q list; each loop runs on its own thread here
  for (auto &q : g_queues) {
    std::thread t(g_fwdelay >= 0 ? forward_loop_noreply : forward_loop, q);
    t.detach();
  }
  return 0;
}

static void tmqforward_svrdone(void) { tpclose(); }

static struct tmdsptchtbl_t _tmdsptchtbl[] = {
    {NULL, NULL, NULL, 0, 0, NULL}};
static struct tmsvrargs_t tmsvrargs =
    fuxedo_server_args(&tuxq_switch, _tmdsptchtbl, true, tmqforward_svrinit, tmqforward_svrdone);
static struct tmsvrargs_t *_tmgetsvrargs() { return &tmsvrargs; }

extern "C" int _TMQFORWARD_main(int argc, char **argv) {
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, _tmgetsvrargs());
}
