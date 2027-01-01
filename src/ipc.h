#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/types.h>
#include <unistd.h>

#include <system_error>
#include <thread>
#include <vector>

#include <atmidefs.h>

#include "misc.h"

namespace fux {
namespace ipc {

int seminit(key_t key, int nsems);
// Creates a fresh semaphore set at key, replacing a leftover first.
// Only for keys fuxedo owns deterministically (derived from the board
// key): a leftover can then only be a killed predecessor's, never a
// recycled foreign id, so removing it is safe
int semforce(key_t key, int nsems);
void semlock(int semid, int num);
void semunlock(int semid, int num);
void semrm(int semid);

class scoped_semlock {
 public:
  scoped_semlock(int semid, int num) : semid_(semid), num_(num) {
    semlock(semid_, num_);
  }
  ~scoped_semlock() { semunlock(semid_, num_); }
  scoped_semlock(scoped_semlock &&) = default;
  scoped_semlock &operator=(scoped_semlock &&) = default;

 private:
  int semid_;
  int num_;
  scoped_semlock(const scoped_semlock &) = delete;
  scoped_semlock &operator=(const scoped_semlock &) = delete;
};

}  // namespace ipc

namespace ipc {

enum transport : char { queue, file };
enum category : char { application, admin, unblock, unsol };
enum flags : char { noflags = 0, noblock, notime };

struct msgbase {
  long mtype;
  enum transport ttype;
  enum category cat;
};

struct msgfile : msgbase {
  char filename[PATH_MAX];
};

struct msgmem : msgbase {
  char servicename[256];
  fux::gttid gttid;
  long flags;
  int cd;
  int replyq;
  int rval;
  long rcode;
  long revent;  // conversational events (TPEV_*), 0 for plain traffic
  pid_t caller;  // originating client, surfaced as svcinfo->cltid
  // the caller's accesser-table slot (its tpinit context): the .TMIB
  // admin check reads the cltname of THIS context, not of whichever
  // context shares the pid - one process may join with several names
  // (a tool's admin and monitoring identities), and Oracle admits the
  // SET by the calling context's name. -1 when the originator has no
  // slot (server-originated traffic), falling back to a pid scan
  long caller_slot;
  // the caller's tpsprio() value (50 when unset); readable in the
  // service through tpgprio() - it does NOT affect dispatch order
  // (pinned against Oracle 12.2.2 and 22.1)
  long priority;
  // tperrordetail companion for error replies (TPED_*); 0 = none.
  // The BBL uses it to tell a killed caller TPED_SVCTIMEOUT apart
  // from an ordinary service error
  long errdetail;
  // out-of-band call info (tpsetcallinfo): raw FML32 bytes trailing
  // the exported payload
  long callinfo_len;
  char data[0];
};

class msg {
 public:
  msg() {
    bytes_.resize(sizeof(msgmem));
    as_msgmem().mtype = 1;
    as_msgmem().callinfo_len = 0;
    as_msgmem().errdetail = 0;
    as_msgmem().caller_slot = -1;
  }
  msgfile &as_msgfile() { return *reinterpret_cast<msgfile *>(buf()); }
  msgmem &as_msgmem() { return *reinterpret_cast<msgmem *>(buf()); }
  msgmem *operator->() { return reinterpret_cast<msgmem *>(buf()); }
  char *buf() { return &bytes_[0]; }
  const char *buf() const { return bytes_.data(); }
  size_t size() { return bytes_.size(); }
  void resize(size_t n) { bytes_.resize(n); }
  void resize_data(size_t n) {
    as_msgmem().callinfo_len = 0;
    bytes_.resize(n + sizeof(msgmem));
  }
  size_t size() const { return bytes_.size(); }
  size_t size_data() const {
    return bytes_.size() - sizeof(msgmem) - callinfo_size();
  }

  // the callinfo blob trails the exported payload; resize_data resets
  // it, so attach after set_data
  void set_callinfo(const char *ci, long len) {
    size_t data_len = size_data();
    bytes_.resize(sizeof(msgmem) + data_len + len);
    if (len > 0) {
      memcpy(&bytes_[sizeof(msgmem) + data_len], ci, len);
    }
    as_msgmem().callinfo_len = len;
  }
  const char *callinfo() const {
    return callinfo_size() > 0 ? buf() + bytes_.size() - callinfo_size()
                               : nullptr;
  }
  long callinfo_size() const {
    return reinterpret_cast<const msgmem *>(buf())->callinfo_len;
  }

  void set_data(char *data, long len);
  void get_data(char **data);

 private:
  std::vector<char> bytes_;
};

// Conversational descriptors start above the reply descriptor range, so
// server->client conversation messages (mtype = cd) on the reply queue
// are distinguishable from call replies (mtype = reply cd) and the
// reply-path drains can leave them alone. Client->server conversation
// messages use 2^30 + cd, above the dispatch window, so only the
// service's own tprecv ever sees them.
constexpr int conv_base = 100000;
inline long conv_mtype(int cd) { return (1L << 30) + cd; }
// reply-path receives take everything at or below this magnitude
constexpr long reply_limit = conv_base - 1;
// requests share one mtype: the platform dispatches a request queue
// FIFO and service priorities are API surface without scheduling effect
// (pinned against Oracle 12.2.2), so there is nothing to prioritize by
inline long request_mtype() { return 1; }

int qcreate();
bool qsend(int msqid, msg &data, long timeout, enum flags flags);
void qrecv(int msqid, msg &data, long msgtype, int flags);
// Blocking receive that returns false instead of throwing when interrupted
// by a signal (EINTR). Used by server dispatch loops.
bool qrecv_intr(int msqid, msg &data, long msgtype);
// Client-wait variant: like qrecv (honors flags) but returns false on
// EINTR so the caller can answer TPGOTSIG; with TPSIGRSTRT the caller
// retries. This is how the platform surfaces caught signals that arrive
// mid-wait (pinned against Oracle 12.2.2).
bool qrecv_wait(int msqid, msg &data, long msgtype, int flags);
// nonblocking best-effort receive: true when a message was taken,
// false when the queue is empty or the receive fails
bool qrecv_nb(int msqid, msg &data);
void qdelete(int msqid);

}  // namespace ipc
}  // namespace fux
