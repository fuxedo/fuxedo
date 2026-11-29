#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <set>
#include <string>

#include <xatmi.h>

#include "errors.h"
#include "ipc.h"
#include "mib.h"
class responses {
 private:
  enum struct flags : int { none = 0, buffered = 1 };
  struct response {
    flags status;
    fux::ipc::msg res;
  };
  std::map<int, response> calls_;
  // descriptors whose caller already gave up (timeout or cancel): the
  // number stays out of circulation until the service's late reply
  // arrives and is discarded, so a stale reply can never satisfy a
  // different call that reused the descriptor
  std::set<int> stale_;
  int seq_;

  // cycle [1..INT_MAX]
  // 0 is reserved as cd for tpacall(..., TPNOREPLY)
  int nextseq() {
    seq_++;
    if (seq_ == std::numeric_limits<int>::max()) {
      seq_ = 1;
    }
    return seq_;
  }

 public:
  responses() : seq_(0) {}

  int allocate() {
    // Tuxedo has larger messages, increase limits to have similar test results
    // if (calls_.size() > 128) {
    if (calls_.size() > 1024) {
      TPERROR(TPELIMIT, "No free call descriptors");
      return -1;
    }
    for (int attempts = 0; attempts < 100000; attempts++) {
      auto cd = nextseq();
      if (calls_.count(cd) == 0 && stale_.count(cd) == 0) {
        calls_[cd] = response{flags::none, {}};
        return cd;
      }
    }
    TPERROR(TPELIMIT, "No free call descriptors");
    return -1;
  }

  int check(int cd) {
    if (stale_.count(cd) != 0) {
      TPERROR(TPEBADDESC, "Not allocated");
      return -1;
    }
    auto it = calls_.find(cd);
    if (it == calls_.end()) {
      TPERROR(TPEBADDESC, "Not allocated");
      return -1;
    }
    return 0;
  }

  // the caller gave up on cd (timeout or cancel); protect its number
  // from reuse until the late reply, if any, is discarded
  void mark_stale(int cd) {
    calls_.erase(cd);
    if (stale_.size() > 4096) {
      // a reply that never arrives must not exhaust the descriptor
      // space; drop the oldest protection
      userlog("responses: dropping stale reply protection for cd=%d",
              *stale_.begin());
      stale_.erase(stale_.begin());
    }
    stale_.insert(cd);
  }

  bool is_stale(int cd) const { return stale_.count(cd) != 0; }

  // a late reply arrived: discard it and return the descriptor to
  // circulation
  void discard_late(int cd) { stale_.erase(cd); }

  int any_buffered() {
    for (auto it : calls_) {
      if (it.second.status == flags::buffered) {
        return it.first;
      }
    }
    return -1;
  }

  bool empty() const { return calls_.empty(); }

  void buffer(fux::ipc::msg &&res) {
    calls_[res->cd].res = res;
    calls_[res->cd].status = flags::buffered;
  }

  bool is_buffered(int cd) { return calls_[cd].status == flags::buffered; }

  fux::ipc::msg &buffered(int cd) { return calls_[cd].res; }

  int release(int cd) {
    stale_.erase(cd);
    auto it = calls_.find(cd);
    if (it == calls_.end()) {
      TPERROR(TPEBADDESC, "Not allocated");
      return -1;
    }
    calls_.erase(it);
    return 0;
  }
};

#include "svcrepo.h"

// An ATMI client context bound to the local bulletin board: one accesser
// slot and one reply queue. The free client functions in client.cpp route
// through a thread-local instance; multi-connection servers (WSL) hold one
// instance per remote client instead.
class client {
 public:
  client(mib &mibcon, const char *cltname = nullptr,
         const char *usrname = nullptr);
  ~client();

  int tpacall_group(int grpno, const char *svc, char *data, long len,
                    long flags);
  int tpacall_queue(queue_entry target, const char *svc, char *data, long len,
                    long flags);
  int tpgetrply(int *cd, char **data, long *len, long flags);
  int tpcancel(int cd);
  int tpsblktime(int blktime, long flags);
  int tpgblktime(long flags);

  using unsol_handler_t = void (*)(char *data, long len, long flags);
  unsol_handler_t setunsol(unsol_handler_t f) {
    auto prev = unsol_handler_;
    unsol_handler_ = f;
    return prev;
  }
  // deliver one unsolicited message to the installed handler; the count
  // delivered (0 when no handler is installed)
  size_t dispatch_unsol(fux::ipc::msg &res);
  // drain the reply queue for unsolicited messages, dispatching each;
  // replies and markers are kept or discarded like in drain_late_replies
  int chkunsol();

  // conversational client API
  int tpconnect(const char *svc, char *data, long len, long flags);
  int tpsend(int cd, char *data, long len, long flags, long *revent);
  int tprecv(int cd, char **data, long *len, long flags, long *revent);
  int tpdiscon(int cd);
  // best-effort DISCONIMM for every open conversation (tpterm cleanup)
  void disconnect_convs();

  queue_entry get_queue(const char *svc) { return repo_.get_queue(-1, svc); }

 private:
  // Data-dependent routing (*ROUTING): when the service names a routing
  // criteria and the request buffer type is covered by it, the field
  // value picks the target group. Returns the group number, or -1 when
  // routing does not apply. No matching range or a missing field fails
  // the call with TPESYSTEM, the way the platform does.
  int routed_group(const char *svc, char *data);

  fux::ipc::flags to_flags(long flags);
  long next_blocktime();
  // drain late replies and timeout markers out of the reply queue; the
  // platform sweeps on a cadence like this too (about every fifth call)
  void drain_late_replies();

  mib &mibcon_;
  size_t client_;
  service_repository repo_;
  fux::ipc::msg rq;
  int rpid;
  int sweep_ = 0;
  long blocktime_next;
  long blocktime_all;
  responses cds;
  // reply descriptors whose request went through an XML2FML32 boundary
  // conversion and must be converted back before the caller sees them
  std::set<int> xml_converted;
  unsol_handler_t unsol_handler_ = nullptr;
  // conversational connections owned by this context; descriptors start
  // at fux::ipc::conv_base so they never collide with reply descriptors
  // or their message types on the reply queue
  struct conv_state {
    int msqid;     // the service's request queue
    bool open;     // terminal event not yet received
    bool send_mine;  // half-duplex send permission
  };
  std::map<int, conv_state> convs_;
};
