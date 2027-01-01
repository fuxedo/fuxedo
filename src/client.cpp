// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "fuxstr.h"
#include <userlog.h>
#include <xa.h>
#include <xatmi.h>

#include <fml.h>
#include <fml32.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <vector>

#include "compat.h"
#include "fux.h"
#include "callinfo.h"
#include "ipc.h"
#include "mib.h"
#include "errors.h"
#include "misc.h"
#include "routing.h"
#include "svcrepo.h"
#include "trace.h"
#include "trx.h"

#include "svcrepo.h"
#include "trace.h"

#include <thread>

#include "client.h"
#include "probes.h"
#include "ws.h"
#include "xml.h"

namespace {
// Service priority is API surface without scheduling effect: the
// platform accepts the calls, validates the flag word, and lets the
// value be read back, but dispatch order is unaffected. Pinned against
// Oracle 12.2.2 (tmp/flagprobe/prio): any priority value (0, 101,
// negative) with flags 0 or TPABSOLUTE succeeds; any other flag is
// TPEINVAL; client-side tpgprio() reads -1 there.
thread_local long g_prio = -1;
}  // namespace

namespace fux {
bool is_server();

struct suspend_guard {
  suspend_guard(bool suspend = true) : suspended(false) {
    if (suspend && fux::tx::transactional()) {
      suspended = true;
      fux::tx_suspend();
    }
  }
  ~suspend_guard() {
    if (suspended) {
      fux::tx_resume();
    }
  }
  bool suspended;
};

}  // namespace fux

client::client(mib &mibcon, const char *cltname, const char *usrname)
    : mibcon_(mibcon), repo_(mibcon), blocktime_next(0), blocktime_all(0) {
  auto lock = mibcon_.data_lock();
  client_ = mibcon_.make_accesser(getpid(), cltname, usrname);
  rpid = mibcon_.accessers().at(client_).rpid = fux::ipc::qcreate();
}

client::~client() {
  // Best-effort unregister: at process exit the application may
  // already be shut down and the bulletin board IPC gone; a throwing
  // destructor here would terminate the whole process.
  try {
    disconnect_convs();
    auto lock = mibcon_.data_lock();
    fux::ipc::qdelete(mibcon_.accessers().at(client_).rpid);
    mibcon_.accessers().at(client_).invalidate();
  } catch (const std::exception &) {
  }
}

int client::routed_group(const char *svc, char *data) {
  auto sidx = mibcon_.find_service(svc);
  if (sidx == mib::badoff) {
    return -1;
  }
  auto &svc_rec = mibcon_.services().at(sidx);
  if (svc_rec.routingname[0] == '\0') {
    return -1;
  }
  char type[16] = {};
  char subtype[16] = {};
  if (tptypes(data, type, subtype) == -1) {
    return -1;
  }
  auto rt = mibcon_.routings();
  for (size_t i = 0; i < rt->len; i++) {
    auto &e = rt.at(i);
    if (strcmp(e.name, svc_rec.routingname) != 0 ||
        !fux::routing::buftype_matches(e.buftype, type, subtype)) {
      continue;
    }
    std::string value;
    fux::routing::field_kind kind = fux::routing::field_kind::string;
    if (e.view_off >= 0) {
      // VIEW-buffer criteria: the value sits at a struct offset
      auto *base = data + e.view_off;
      if (e.fldtype == FLD_SHORT) {
        value = std::to_string(*reinterpret_cast<short *>(base));
        kind = fux::routing::field_kind::integer;
      } else if (e.fldtype == FLD_LONG) {
        value = std::to_string(*reinterpret_cast<long *>(base));
        kind = fux::routing::field_kind::integer;
      } else if (e.fldtype == FLD_FLOAT) {
        value = std::to_string(*reinterpret_cast<float *>(base));
        kind = fux::routing::field_kind::floating;
      } else if (e.fldtype == FLD_DOUBLE) {
        value = std::to_string(*reinterpret_cast<double *>(base));
        kind = fux::routing::field_kind::floating;
      } else if (e.fldtype == FLD_CHAR) {
        value = std::to_string(static_cast<unsigned char>(*base));
        kind = fux::routing::field_kind::integer;
      } else {
        value = base;
      }
    } else {
      if (strcmp(type, "FML") == 0) {
        // 16-bit fielded buffer: read the routing value in its stored
        // flavor (the 16-bit Fget copies raw bytes, no conversion)
        auto *fb = reinterpret_cast<FBFR *>(data);
        FLDLEN flen = 0;
        auto *raw = Ffind(fb, static_cast<FLDID>(e.fieldid), 0, &flen);
        if (raw == nullptr) {
          TPERROR(TPESYSTEM, "Routing field %s null", e.field);
          return -2;
        }
        switch (e.fldtype) {
          case FLD_SHORT:
            value = std::to_string(*reinterpret_cast<short *>(raw));
            kind = fux::routing::field_kind::integer;
            break;
          case FLD_LONG:
            value = std::to_string(*reinterpret_cast<long *>(raw));
            kind = fux::routing::field_kind::integer;
            break;
          case FLD_FLOAT:
            value = std::to_string(*reinterpret_cast<float *>(raw));
            kind = fux::routing::field_kind::floating;
            break;
          case FLD_DOUBLE:
            value = std::to_string(*reinterpret_cast<double *>(raw));
            kind = fux::routing::field_kind::floating;
            break;
          case FLD_STRING:
          case FLD_CHAR:
            value.assign(raw, fux::strnlen(raw, flen));
            break;
          default:
            TPERROR(TPESYSTEM, "Routing field %s has unsupported type",
                    e.field);
            return -2;
        }
      } else {
        if (strcmp(type, "FML32") != 0) {
          return -1;  // only fielded buffers carry routing fields
        }
      auto fb = reinterpret_cast<FBFR32 *>(data);
      if (e.fldtype == FLD_SHORT || e.fldtype == FLD_LONG) {
        long v = 0;
        if (Fget32(fb, static_cast<FLDID32>(e.fieldid), 0,
                   reinterpret_cast<char *>(&v), 0) == -1) {
          TPERROR(TPESYSTEM, "Routing field %s null", e.field);
          return -2;
        }
        value = std::to_string(v);
        kind = fux::routing::field_kind::integer;
      } else if (e.fldtype == FLD_FLOAT || e.fldtype == FLD_DOUBLE) {
        double v = 0;
        if (Fget32(fb, static_cast<FLDID32>(e.fieldid), 0,
                   reinterpret_cast<char *>(&v), 0) == -1) {
          TPERROR(TPESYSTEM, "Routing field %s null", e.field);
          return -2;
        }
        value = std::to_string(v);
        kind = fux::routing::field_kind::floating;
      } else if (e.fldtype == FLD_STRING || e.fldtype == FLD_CHAR) {
        char buf[256] = {};
        FLDLEN32 len = sizeof(buf);
        if (Fget32(fb, static_cast<FLDID32>(e.fieldid), 0, buf, &len) ==
            -1) {
          TPERROR(TPESYSTEM, "Routing field %s null", e.field);
          return -2;
        }
        value.assign(buf, fux::strnlen(buf, sizeof(buf)));
      } else {
        TPERROR(TPESYSTEM, "Routing field %s has unsupported type", e.field);
        return -2;
      }
      }
    }
    auto ranges = fux::routing::parse_ranges(e.ranges);
    auto *hit = fux::routing::match(ranges, value, kind);
    if (hit == nullptr) {
      TPERROR(TPESYSTEM, "Routing field value %s not valid", e.field);
      return -2;
    }
    int found = -1;
    for (auto g = hit->groups.rbegin(); g != hit->groups.rend(); ++g) {
      if (*g == "*") {
        return -1;  // any group
      }
      auto gidx = mibcon_.group_index(*g);
      if (gidx == mib::badoff) {
        continue;
      }
      if (found == -1) {
        found = gidx;
      }
      // prefer a listed group whose servers actually offer the service
      // right now (a not-yet-booted rollout target must fall through)
      auto adv = mibcon_.advertisements();
      for (size_t i = 0; i < adv->len; i++) {
        auto &a = adv.at(i);
        if (a.service == sidx && a.state != state_t::INValid &&
            mibcon_.servers().at(a.server).group_idx == gidx) {
          return mibcon_.groups().at(gidx).grpno;
        }
      }
    }
    if (found != -1) {
      return mibcon_.groups().at(found).grpno;
    }
    TPERROR(TPENOENT, "Routing group not found");
    return -2;
  }
  return -1;
}

int client::tpacall_group(int grpno, const char *svc, char *data, long len,
                          long flags) try {
  int routed = -1;
  if (grpno == -1 && data != nullptr) {
    routed = routed_group(svc, data);
    if (routed == -2) {
      return -1;
    }
    grpno = routed;
  }
  queue_entry target{};
  try {
    target = repo_.get_queue(grpno, svc);
  } catch (const std::out_of_range &) {
    if (routed != -1 && repo_.has_queue(svc)) {
      // routed to a group that has no server for the service while
      // other groups serve it: the platform reports TPESYSTEM here
      TPERROR(TPESYSTEM, "Cannot route request to service %s", svc);
    } else {
      TPERROR(TPENOENT, "Service %s does not exist", svc);
    }
    return -1;
  }
  auto conv = repo_.buftypeconv(svc);

  // the platform forbids no-reply calls inside a transaction
  if ((flags & TPNOREPLY) && fux::tx::transactional()) {
    TPERROR(TPEPROTO, "TPNOREPLY in transaction mode");
    return -1;
  }
  // a group without a transaction manager cannot join a transaction:
  // reject with TPETRAN unless the caller opts out with TPNOTRAN.
  // Exception: a domain gateway group has no RM of its own - the
  // transaction passes through to the peer's resource managers, so
  // services imported through GWTDOMAIN stay callable in a transaction.
  if (!(flags & TPNOTRAN) && fux::tx::transactional() && target.grpno > 0) {
    if (fux::tx::expired()) {
      TPERROR(TPETIME, "transaction timed out");
      return -1;
    }
    auto gidx = mibcon_.find_group(static_cast<uint16_t>(target.grpno));
    if (gidx != mib::badoff &&
        mibcon_.groups().at(gidx).tmsname[0] == '\0' &&
        !mibcon_.is_gateway_group(gidx)) {
      TPERROR(TPETRAN,
              "service %s is in a group without a transaction manager",
              svc);
      return -1;
    }
  }

  if (data != nullptr && conv == "XML2FML32") {
    // *SERVICES BUFTYPECONV=XML2FML32: the service sees FML32; the
    // reply is converted back to XML before the caller sees it
    char type[8];
    if (tptypes(data, type, nullptr) != -1 && strcmp(type, "XML") == 0) {
      char *fml = tpalloc(const_cast<char *>("FML32"), nullptr,
                          std::max(len, 4096L));
      if (fml == nullptr) {
        return -1;
      }
      if (fux::xml::xml_to_fml32(data, reinterpret_cast<FBFR32 *>(fml),
                                 nullptr) == -1) {
        tpfree(fml);
        return -1;
      }
      int cd = tpacall_queue(target, svc, fml, 0, flags);
      tpfree(fml);
      if (cd != -1 && !(flags & TPNOREPLY)) {
        xml_converted.insert(cd);
      }
      return cd;
    }
  }
  return tpacall_queue(target, svc, data, len, flags);
} catch (const std::out_of_range &e) {
  TPERROR(TPENOENT, "Service %s does not exist", svc);
  return -1;
}

int client::tpacall_queue(queue_entry target, const char *svc, char *data,
                          long len, long flags) {
  // the platform sweeps the reply queue for late replies and timeout
  // markers every few calls; do the same so stragglers do not pile up
  if (--sweep_ <= 0) {
    sweep_ = 5;
    drain_late_replies();
  }

  if (data != nullptr) {
    if (tptypes(data, nullptr, nullptr) == -1) {
      return -1;
    }
  }

  rq.set_data(data, len);
  fux::callinfo::stash(rq, data);
  rq->mtype = fux::ipc::request_mtype();
  rq->caller = getpid();
  rq->caller_slot = static_cast<long>(client_);
  checked_copy(svc, rq->servicename);
  if (flags & TPNOREPLY) {
    rq->replyq = -1;
    rq->cd = 0;
  } else {
    rq->replyq = rpid;
    rq->cd = cds.allocate();
    if (rq->cd == -1) {
      return -1;
    }
  }
  if (!(flags & TPNOTRAN) && fux::tx::transactional()) {
    rq->flags |= TPTRAN;
    rq->gttid = fux::tx::gttid();
  } else {
    rq->flags = 0;
    rq->gttid = fux::bad_gttid;
  }
  // the priority attribute rides with the call and is readable in the
  // service via tpgprio(); 50 is the documented default (pinned). the
  // docs: the value applies to the NEXT call, so it is spent here
  rq->priority = g_prio >= 0 ? g_prio : 50;
  g_prio = -1;

  if (fux::ipc::qsend(target.msqid, rq, next_blocktime(), to_flags(flags))) {
    fux::atmi::reset_tperrno();
    return rq->cd;
  }

  if (flags & TPNOBLOCK) {
    TPERROR(TPEBLOCK, "Request queue is full");
  } else {
    TPERROR(TPETIME, "Failed to send within timeout");
  }

  if (rq->cd != 0) {
    cds.release(rq->cd);
  }
  return -1;
}

int client::tpgetrply(int *cd, char **data, long *len, long flags) {
  constexpr long valid =
      TPNOBLOCK | TPGETANY | TPNOTIME | TPSIGRSTRT | TPNOCHANGE;
  if (flags & ~valid) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpgetrply");
    return -1;
  }
  if (data == nullptr) {
    TPERROR(TPEINVAL, "data is null");
  }
  if (tptypes(*data, nullptr, nullptr) == -1) {
    return -1;
  }

  while (true) {
    fux::ipc::msg res;

    // Lookup buffered responses first
    bool has_res = false;
    if (flags & TPGETANY) {
      int c = cds.any_buffered();
      if (c != -1) {
        res = std::move(cds.buffered(c));
        has_res = true;
      }
    } else {
      if (cds.check(*cd) == -1) {
        return -1;
      }
      if (cds.is_buffered(*cd)) {
        res = std::move(cds.buffered(*cd));
        has_res = true;
      }
    }

    if (!has_res) {
      // TPGETANY with nothing outstanding is a protocol error on the
      // platform (pinned against Oracle 12.2.2), never a wait
      if ((flags & TPGETANY) && cds.empty()) {
        TPERROR(TPEPROTO, "No outstanding calls for TPGETANY");
        return -1;
      }
      // TPNOTIME waits without a deadline: leave the accesser without
      // a reply-wait timeout so the reaper never fires. A transaction
      // with a timeout caps the wait regardless: when the tx deadline
      // passes mid-call the reaper's marker ends the call with TPETIME
      // (pinned on Oracle 12.2.2: a 1s tx around a 2s service fails
      // the call with TPETIME; tpcommit then answers TPETIME and rolls
      // back)
      long tx_left = fux::tx::time_left_ms();
      if ((flags & TPNOTIME) && tx_left < 0) {
        mibcon_.accessers().at(client_).rpid_timeout = INVALID_TIME;
      } else {
        auto now = std::chrono::steady_clock::now();
        // a TPNOTIME wait never blocks, so it must not consume a
        // TPBLK_NEXT value either; only a timed wait does
        auto wait_end = (flags & TPNOTIME)
                            ? now
                            : now + std::chrono::milliseconds(next_blocktime());
        if (tx_left >= 0) {
          auto tx_end = now + std::chrono::milliseconds(tx_left);
          if ((flags & TPNOTIME) || tx_end < wait_end) {
            wait_end = tx_end;
          }
        }
        mibcon_.accessers().at(client_).rpid_timeout = wait_end;
      }
      try {
        if (flags & TPNOBLOCK) {
          fux::ipc::qrecv(rpid, res, -fux::ipc::reply_limit, IPC_NOWAIT);
        } else if (flags & TPSIGRSTRT) {
          // restartable wait: a caught signal just re-arms the wait
          fux::ipc::qrecv(rpid, res, -fux::ipc::reply_limit, 0);
        } else {
          // a caught signal ends the wait with TPGOTSIG (pinned
          // against Oracle 12.2.2)
          if (!fux::ipc::qrecv_wait(rpid, res, -fux::ipc::reply_limit, 0)) {
            mibcon_.accessers().at(client_).rpid_timeout = INVALID_TIME;
            TPERROR(TPGOTSIG, "Wait interrupted by signal");
            return -1;
          }
        }
      } catch (const std::system_error &) {
        mibcon_.accessers().at(client_).rpid_timeout = INVALID_TIME;
        TPERROR(TPEBLOCK, "No reply available");
        return -1;
      }
      mibcon_.accessers().at(client_).rpid_timeout = INVALID_TIME;
    }

    if (res->cat == fux::ipc::unsol) {
      // an event or notification arrived while waiting for a reply;
      // deliver it and keep waiting
      dispatch_unsol(res);
      continue;
    }

    if (res->cat == fux::ipc::unblock) {
      // the marker is client-scoped (the BBL does not know the call).
      // A timed-out call stays outstanding: it can be waited again and
      // its late reply is still deliverable to that wait (pinned by
      // install-tests/blocktime). Abandonment is tpcancel's job - that
      // is what protects the descriptor from reuse and makes the late
      // reply discardable.
      if (flags & TPGETANY) {
        *cd = 0;
      } else {
        userlog("Received time-out for cd=%d", *cd);
      }
      TPERROR(TPETIME, "Timeout message received");
      return -1;
    }

    // a late reply for a call the caller already abandoned: discard it,
    // free the descriptor, and keep waiting
    if (cds.is_stale(res->cd)) {
      userlog("discarding late reply for call descriptor %d", res->cd);
      cds.discard_late(res->cd);
      continue;
    }

    // Did not receive the correct response, try again
    if (!(flags & TPGETANY)) {
      if (*cd != res->cd) {
        cds.buffer(std::move(res));
        continue;
      }
    }

    bool backconvert = xml_converted.erase(res->cd) > 0;
    if (backconvert) {
      char *tmp = tpalloc(const_cast<char *>("FML32"), nullptr,
                          static_cast<long>(res.size_data()) + 1024);
      if (tmp == nullptr) {
        return -1;
      }
      res.get_data(&tmp);
      if (fux::xml::fml32_to_xml(reinterpret_cast<FBFR32 *>(tmp), *data,
                                 fux::mem::allocsize(*data)) == -1) {
        tpfree(tmp);
        return -1;
      }
      tpfree(tmp);
    } else if (static_cast<long>(res.size_data()) >
               fux::mem::headersize()) {
      if (flags & TPNOCHANGE) {
        // the wire payload starts with the type/subtype pair; a
        // mismatch against the caller's buffer is TPEOTYPE and the
        // buffer is left alone (pinned against Oracle 12.2.2)
        char rtype[8] = {};
        char rsub[16] = {};
        std::copy_n(res->data, sizeof(rtype), rtype);
        std::copy_n(res->data + sizeof(rtype), sizeof(rsub), rsub);
        char ctype[8] = {};
        char csub[16] = {};
        if (tptypes(*data, ctype, csub) == -1) {
          return -1;
        }
        if (strncmp(rtype, ctype, sizeof(rtype)) != 0 ||
            strncmp(rsub, csub, sizeof(rsub)) != 0) {
          TPERROR(TPEOTYPE, "Reply type %.8s/%.16s does not match the "
                            "caller buffer %.8s/%.16s",
                  rtype, rsub, ctype, csub);
          return -1;
        }
      }
      res.get_data(data);
      fux::callinfo::fetch(res, *data);
    }
    // an empty reply (tpreturn with NULL data) leaves the caller's
    // buffer pointer alone and reports len 0, like the platform
    tpurcode = res->rcode;
    *cd = res->cd;
    cds.release(*cd);
    if (len != nullptr) {
      // the wire carries the typed-buffer export (header + data); the
      // caller gets the logical data length, like the platform
      *len = std::max(0L, static_cast<long>(res.size_data()) -
                               fux::mem::headersize());
      if (backconvert) {
        *len = static_cast<long>(strlen(*data)) + 1;
      }
    }
    if (res->rval == TPMINVAL) {
      fux::atmi::reset_tperrno();
      return 0;
    } else {
      TPERROR(res->rval, "Service failed with %d", res->rval);
      if (res->errdetail != 0) {
        fux::atmi::set_tperrordetail(res->errdetail);
      }
    }
    return -1;
  }
}

int client::tpcancel(int cd) {
  xml_converted.erase(cd);
  if (cds.is_stale(cd)) {
    // already abandoned; cancelling again is a harmless no-op
    fux::atmi::reset_tperrno();
    return 0;
  }
  if (cds.check(cd) == -1) {
    return -1;
  }
  // the service may still reply: protect the descriptor until the
  // late reply is discarded
  cds.mark_stale(cd);
  fux::atmi::reset_tperrno();
  return 0;
}

size_t client::dispatch_unsol(fux::ipc::msg &res) {
  if (unsol_handler_ == nullptr) {
    return 0;
  }
  auto *buf = tpalloc(const_cast<char *>("CARRAY"), nullptr,
                      static_cast<long>(res.size_data()) + 64);
  if (buf == nullptr) {
    return 0;
  }
  long olen = 0;
  if (fux::mem::import_raw(res->data, res.size_data(), &buf, &olen, 0) ==
        -1) {
    userlog("tpchkunsol: cannot import unsolicited message: %s",
            tpstrerror(tperrno));
    tpfree(buf);
    return 0;
  }
  unsol_handler_(buf, olen, 0);
  tpfree(buf);
  return 1;
}

int client::chkunsol() {
  int delivered = 0;
  while (true) {
    fux::ipc::msg res;
    try {
      fux::ipc::qrecv(rpid, res, -fux::ipc::reply_limit, IPC_NOWAIT);
    } catch (const std::system_error &) {
      break;  // nothing queued right now
    }
    if (res->cat == fux::ipc::unsol) {
      delivered += static_cast<int>(dispatch_unsol(res));
    } else if (res->cat == fux::ipc::unblock) {
      // a raced time-out marker for a wait that already abandoned its
      // descriptor; drop it like drain_late_replies does
    } else if (cds.is_stale(res->cd)) {
      userlog("discarding late reply for call descriptor %d", res->cd);
      cds.discard_late(res->cd);
    } else {
      cds.buffer(std::move(res));
    }
  }
  fux::atmi::reset_tperrno();
  return delivered;
}

int client::tpconnect(const char *svc, char *data, long len, long flags) {
  if (svc == nullptr || svc[0] == '\0') {
    TPERROR(TPEINVAL, "svc is null or empty");
    return -1;
  }
  // pinned against Oracle 12.2.2 (install-tests/flags + conv): ONLY an
  // explicit single direction is accepted - one of the mode bits;
  // flags=0 is rejected outright, both bits together are rejected, as
  // are the timing/call flags
  if (flags != TPSENDONLY && flags != TPRECVONLY) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpconnect");
    return -1;
  }
  try {
    auto target = repo_.get_queue(-1, svc);

    // a service must be configured CONV=Y to accept tpconnect (pinned
    // against Oracle 12.2.2: TPEINVAL otherwise)
    auto sidx = mibcon_.find_service(svc);
    if (sidx == mib::badoff || !mibcon_.services().at(sidx).conv) {
      TPERROR(TPEINVAL, "Service %s is not configured CONV=Y", svc);
      return -1;
    }

    // descriptor ids come from the bulletin board counter so a stale
    // message from a dead conversation can never alias a new one
    int cd = fux::ipc::conv_base +
             static_cast<int>(mibcon_.genuid() % (1 << 20));
    conv_state st{target.msqid, true, !(flags & TPRECVONLY)};
    convs_.emplace(cd, st);

    fux::ipc::msg m;
    m->mtype = fux::ipc::request_mtype();
    m->cat = fux::ipc::application;
    m->caller = getpid();
    m->caller_slot = static_cast<long>(client_);
    m->flags = TPCONV;
    if (flags & TPRECVONLY) {
      m->flags |= TPRECVONLY;
    }
    m->cd = cd;
    m->replyq = rpid;
    checked_copy(svc, m->servicename);
    m.set_data(data, len);
    fux::callinfo::stash(m, data);
    if (!fux::ipc::qsend(target.msqid, m, next_blocktime(), to_flags(flags))) {
      convs_.erase(cd);
      if (flags & TPNOBLOCK) {
        TPERROR(TPEBLOCK, "Request queue is full");
      } else {
        TPERROR(TPETIME, "Failed to send within timeout");
      }
      return -1;
    }
    fux::atmi::reset_tperrno();
    return cd;
  } catch (const std::out_of_range &) {
    TPERROR(TPENOENT, "Service %s does not exist", svc);
    return -1;
  }
}

int client::tpsend(int cd, char *data, long len, long flags, long *revent) {
  // pinned against Oracle 12.2.2: send flags plus the mode flip to
  // receive-only; TPSENDONLY is not honored here (it describes the
  // state the peer put the conversation into)
  constexpr long valid = TPSIGRSTRT | TPNOBLOCK | TPNOTIME | TPRECVONLY;
  if (flags & ~valid) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpsend");
    return -1;
  }
  if (revent != nullptr) {
    *revent = 0;
  }
  auto it = convs_.find(cd);
  if (it == convs_.end() || !it->second.open) {
    TPERROR(TPEBADDESC, "Unknown or closed conversation %d", cd);
    return -1;
  }
  if (!it->second.send_mine) {
    TPERROR(TPEPROTO, "No send permission on conversation %d", cd);
    return -1;
  }

  fux::ipc::msg m;
  m->mtype = fux::ipc::conv_mtype(cd);
  m->cat = fux::ipc::application;
  m->flags = 0;
  m->cd = cd;
  m->revent = (flags & TPRECVONLY) ? TPEV_SENDONLY : 0;
  m.set_data(data, len);
  fux::callinfo::stash(m, data);
  if (!fux::ipc::qsend(it->second.msqid, m, next_blocktime(), to_flags(flags))) {
    if (flags & TPNOBLOCK) {
      TPERROR(TPEBLOCK, "Request queue is full");
    } else {
      TPERROR(TPETIME, "Failed to send within timeout");
    }
    return -1;
  }
  if (flags & TPRECVONLY) {
    it->second.send_mine = false;
  }
  fux::atmi::reset_tperrno();
  return 0;
}

int client::tprecv(int cd, char **data, long *len, long flags, long *revent) {
  if (revent == nullptr) {
    TPERROR(TPEINVAL, "revent is null");
    return -1;
  }
  *revent = 0;
  // pinned against Oracle 12.2.2: TPNOCHANGE is honored on receive in
  // addition to the timing flags; TPACK is rejected (isolated probe -
  // an earlier sequence-dependent run showed it accepted, see the
  // flags investigation note)
  constexpr long valid = TPSIGRSTRT | TPNOBLOCK | TPNOTIME | TPNOCHANGE;
  if (flags & ~valid) {
    TPERROR(TPEINVAL, "Invalid flags passed to tprecv");
    return -1;
  }
  auto it = convs_.find(cd);
  if (it == convs_.end() || !it->second.open) {
    TPERROR(TPEBADDESC, "Unknown or closed conversation %d", cd);
    return -1;
  }

  fux::ipc::msg res;
  try {
    if (flags & TPNOBLOCK) {
      fux::ipc::qrecv(rpid, res, cd, IPC_NOWAIT);
    } else if (flags & TPSIGRSTRT) {
      fux::ipc::qrecv(rpid, res, cd, 0);
    } else if (!fux::ipc::qrecv_wait(rpid, res, cd, 0)) {
      TPERROR(TPGOTSIG, "Wait interrupted by signal");
      return -1;
    }
  } catch (const std::system_error &) {
    TPERROR(TPEBLOCK, "No message available");
    return -1;
  }

  tpurcode = res->rcode;
  if (res->revent != 0) {
    *revent = res->revent;
    if (res->revent & TPEV_SENDONLY) {
      it->second.send_mine = true;
    }
    if (res->revent &
        (TPEV_SVCSUCC | TPEV_SVCFAIL | TPEV_SVCERR | TPEV_DISCONIMM)) {
      it->second.open = false;
    }
  }
  if (static_cast<long>(res.size_data()) > fux::mem::headersize()) {
    if (data == nullptr || *data == nullptr) {
      TPERROR(TPEINVAL, "data must point to a buffer allocated with tpalloc");
      return -1;
    }
    long olen = 0;
    if (fux::mem::import_raw(res->data, res.size_data(), data, &olen, 0) ==
        -1) {
      return -1;
    }
    if (len != nullptr) {
      *len = std::max(0L, static_cast<long>(res.size_data()) -
                              fux::mem::headersize());
    }
  } else if (len != nullptr) {
    *len = 0;
  }
  // pinned on Oracle 22.1: a received event is reported as -1 with
  // tperrno=TPEEVENT; the data that rode with the event is still
  // delivered into the caller's buffer
  if (*revent != 0) {
    TPERROR(TPEEVENT, "event 0x%lx on conversation %d", *revent, cd);
    return -1;
  }
  fux::atmi::reset_tperrno();
  return 0;
}

int client::tpdiscon(int cd) {
  auto it = convs_.find(cd);
  if (it == convs_.end() || !it->second.open) {
    TPERROR(TPEBADDESC, "Unknown or closed conversation %d", cd);
    return -1;
  }
  fux::ipc::msg m;
  m->mtype = fux::ipc::conv_mtype(cd);
  m->cat = fux::ipc::application;
  m->cd = cd;
  m->revent = TPEV_DISCONIMM;
  m.set_data(nullptr, 0);
  if (!fux::ipc::qsend(it->second.msqid, m, 0, fux::ipc::flags::notime)) {
    TPERROR(TPEOS, "Cannot disconnect conversation %d: %s", cd,
            strerror(errno));
    return -1;
  }
  it->second.open = false;
  fux::atmi::reset_tperrno();
  return 0;
}

void client::disconnect_convs() {
  for (auto &kv : convs_) {
    if (!kv.second.open) {
      continue;
    }
    fux::ipc::msg m;
    m->mtype = fux::ipc::conv_mtype(kv.first);
    m->cat = fux::ipc::application;
    m->cd = kv.first;
    m->revent = TPEV_DISCONIMM;
    m.set_data(nullptr, 0);
    fux::ipc::qsend(kv.second.msqid, m, 0, fux::ipc::flags::notime);
    kv.second.open = false;
  }
}

void client::drain_late_replies() {
  while (true) {
    fux::ipc::msg res;
    try {
      fux::ipc::qrecv(rpid, res, -fux::ipc::reply_limit, IPC_NOWAIT);
    } catch (const std::system_error &) {
      break;  // nothing queued right now
    }
    if (res->cat == fux::ipc::unsol) {
      // event delivery piggybacks on the periodic sweep so a busy caller
      // never has to wait for a tpchkunsol to see notifications
      dispatch_unsol(res);
    } else if (res->cat == fux::ipc::unblock) {
      // client-scoped marker without a call descriptor; the wait that
      // timed out already abandoned its descriptor when it consumed
      // its own marker, so a straggler here only means a raced one -
      // drop it
    } else if (cds.is_stale(res->cd)) {
      userlog("discarding late reply for call descriptor %d", res->cd);
      cds.discard_late(res->cd);
    } else {
      // a reply for a live call: keep it for its waiter
      cds.buffer(std::move(res));
    }
  }
}

int client::tpsblktime(int blktime, long flags) {
  long units = flags & TPBLK__MASK;
  long what = flags & ~TPBLK__MASK;
  long timeout;

  // range pinned on 12.2.2: 0..32767, anything outside is TPEINVAL
  if (blktime < 0 || blktime > 32767) {
    TPERROR(TPEINVAL, "Invalid blktime passed to tpsblktime(%d, ...)",
            blktime);
    return -1;
  }
  // the unit flag must match the domain's SCANUNIT flavor (pinned on
  // 12.2.2 and 22.1.1): TPBLK_MILLISECOND is accepted only when
  // SCANUNIT is in milliseconds, TPBLK_SECOND (no unit bits) only when
  // it is in seconds; a unitless value on an ms domain reads as seconds
  bool scan_ms = mibcon_.mach().scanunit_ms_units != 0;
  if (units == TPBLK_SECOND) {
    timeout = blktime * 1000;
  } else if (units == TPBLK_MILLISECOND) {
    if (!scan_ms) {
      TPERROR(TPEINVAL, "Invalid flags passed to tpsblktime(..., %ld)", flags);
      return -1;
    }
    timeout = blktime;
  } else {
    TPERROR(TPEINVAL, "Invalid flags passed to tpsblktime(..., %ld)", flags);
    return -1;
  }

  if (what == TPBLK_NEXT) {
    blocktime_next = timeout;
  } else if (what == TPBLK_ALL) {
    blocktime_all = timeout;
  } else {
    TPERROR(TPEINVAL, "Invalid flags passed to tpsblktime(..., %ld)", flags);
    return -1;
  }

  fux::atmi::reset_tperrno();
  return 0;
}

int client::tpgblktime(long flags) {
  long units = flags & TPBLK__MASK;
  long what = flags & ~TPBLK__MASK;
  long timeout;

  // no target bits means the TPBLK_ALL value, with or without a
  // unit (tpgblktime(TPBLK_MILLISECOND) reads the ALL value in ms)
  if (what == 0 || what == TPBLK_ALL) {
    timeout = blocktime_all;
  } else if (what == TPBLK_NEXT) {
    timeout = blocktime_next;
  } else {
    TPERROR(TPEINVAL, "Invalid flags passed to tpgblktime(%ld)", flags);
    return -1;
  }

  // unit handling pinned on 12.2.2 and 22.1.1: TPBLK_MILLISECOND reads
  // convert to milliseconds on any domain; a unitless read answers in
  // seconds but is rejected on a millisecond-SCANUNIT domain;
  // TPBLK_MICROSECOND reads behave like unitless ones
  bool scan_ms = mibcon_.mach().scanunit_ms_units != 0;
  if (units == TPBLK_SECOND || units == TPBLK_MICROSECOND) {
    if (scan_ms) {
      TPERROR(TPEINVAL, "Invalid flags passed to tpgblktime(%ld)", flags);
      return -1;
    }
    timeout /= 1000;
  } else if (units == TPBLK_MILLISECOND) {
    // stored internally in milliseconds already
  } else {
    TPERROR(TPEINVAL, "Invalid flags passed to tpgblktime(%ld)", flags);
    return -1;
  }

  fux::atmi::reset_tperrno();
  return timeout;
}

long client::next_blocktime() {
  long blocktime = 0;
  if (blocktime_next != 0) {
    blocktime = blocktime_next;
    blocktime_next = 0;
  } else if (blocktime_all != 0) {
    blocktime = blocktime_all;
  } else {
    blocktime = mibcon_.mach().blocktime;
  }
  return blocktime;
}

fux::ipc::flags client::to_flags(long flags) {
  // send disposition is orthogonal to TPNOTIME (which governs the
  // reply wait, honored in tpgetrply): TPNOBLOCK always wins here
  if (flags & TPNOBLOCK) {
    return fux::ipc::flags::noblock;
  }
  if (flags & TPNOTIME) {
    return fux::ipc::flags::notime;
  }
  return fux::ipc::flags::noflags;
}

static thread_local std::shared_ptr<client> current_client;

// the TxRPC entry points ask whether this thread joined the
// application at all: tx_open() before tpinit() answers TX_FAIL like
// the platform even when a configuration is loadable
namespace fux {
bool fux_client_attached() { return current_client.get() != nullptr; }
}
static client &getclient(const char *cltname = nullptr,
                         const char *usrname = nullptr) {
  if (!current_client.get()) {
    auto &m = getmib();
    // the machine ENVFILE applies to joining clients too, not only to
    // booted servers (pinned on Oracle 12.2.2): bankapp's ud inherits
    // FLDTBLDIR from it at tpinit
    static bool envfile_applied = [&m] {
      if (m.mach().envfile[0] != '\0') {
        fux::apply_envfile(m.mach().envfile);
      }
      return true;
    }();
    (void)envfile_applied;
    current_client = std::make_shared<client>(m, cltname, usrname);
  }
  return *current_client;
}

int tpinit(TPINIT *tpinfo) {
  if (fux::is_server()) {
    TPERROR(TPEPROTO, "%s called from server", __func__);
    return -1;
  }
  if (fux::ws::ws_naddr() != nullptr) {
    // workstation mode: connect to the WSL listener instead of the
    // local bulletin board
    return fux::atmi::exception_boundary(
        [&] {
          return fux::ws::get_wsconn().login(
              tpinfo != nullptr ? tpinfo->cltname : nullptr,
              tpinfo != nullptr ? tpinfo->usrname : nullptr,
              tpinfo != nullptr ? tpinfo->grpname : nullptr,
              tpinfo != nullptr ? tpinfo->passwd : nullptr);
        },
        -1);
  }
  fux::trace::event("{ tpinit(0)");
  int rc = fux::atmi::exception_boundary(
      [&] {
        getclient(tpinfo != nullptr ? tpinfo->cltname : nullptr,
                  tpinfo != nullptr ? tpinfo->usrname : nullptr);
        return 0;
      },
      -1);
  fux::trace::event("} tpinit = %d", rc);
  return rc;
}

int tpterm() {
  if (fux::is_server()) {
    TPERROR(TPEPROTO, "%s called from server", __func__);
    return -1;
  }
  if (fux::ws::ws_naddr() != nullptr) {
    fux::ws::get_wsconn().logout();
    fux::atmi::reset_tperrno();
    // the platform answers 1 on success
    return 1;
  }
  fux::trace::event("{ tpterm()");
  int rc = fux::atmi::exception_boundary(
      [&] {
        current_client.reset();
        // a later tpinit may join a different application; the cached
        // configuration and bulletin board must not leak across
        resetmib();
        // the platform answers 1 on success and leaves tperrno alone
        return 1;
      },
      -1);
  fux::trace::event("} tpterm = %d", rc);
  return rc;
}

int tpappthrinit(TPINIT * /*tpinfo*/) {
  if (!fux::is_server()) {
    TPERROR(TPEPROTO, "%s called from client", __func__);
    return -1;
  }
  fux::atmi::exception_boundary([&] { getclient(); });
  return 0;
}

int tpappthrterm() {
  if (!fux::is_server()) {
    TPERROR(TPEPROTO, "%s called from client", __func__);
    return -1;
  }
  fux::atmi::exception_boundary([&] { current_client.reset(); });
  return 0;
}

int tpcancel(int cd) {
  int rc;
  if (fux::ws::ws_naddr() != nullptr) {
    rc = fux::atmi::exception_boundary(
        [&] { return fux::ws::get_wsconn().tpcancel(cd); }, -1);
  } else {
    rc = fux::atmi::exception_boundary(
        [&] { return getclient().tpcancel(cd); }, -1);
  }
  FUX_PROBE2(tpcancel, cd, rc);
  return rc;
}

int tpacall_group(int grpno, char *svc, char *data, long len, long flags) {
  return fux::atmi::exception_boundary(
      [&] { return getclient().tpacall_group(grpno, svc, data, len, flags); },
      -1);
}

int tpacall_queue(int msqid, const char *svc, char *data, long len,
                  long flags) {
  queue_entry target{0, msqid, 1};
  return fux::atmi::exception_boundary(
      [&] {
        return getclient().tpacall_queue(target, svc, data, len, flags);
      },
      -1);
}

int tpacall(char *svc, char *data, long len, long flags) {
  fux::trace::event("{ tpacall(\"%s\", %ld)", svc, len);
  FUX_PROBE3(tpacall__entry, svc, len, flags);
  // pinned against Oracle 12.2.2 on a booted domain (probe
  // tmp/flagprobe/mask3): the call flags plus TPNOREPLY only - notably
  // NOT TPNOCHANGE/TPNOCOPY, which tpcall alone accepts
  constexpr long valid =
      TPNOBLOCK | TPSIGRSTRT | TPNOREPLY | TPNOTRAN | TPNOTIME;
  if (flags & ~valid) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpacall");
    return -1;
  }
  int rc = 0;
  if (fux::ws::ws_naddr() != nullptr) {
    rc = fux::atmi::exception_boundary(
        [&] { return fux::ws::get_wsconn().tpacall(svc, data, len, flags); },
        -1);
  } else {
    rc = fux::atmi::exception_boundary(
        [&] { return getclient().tpacall_group(-1, svc, data, len, flags); },
        -1);
  }
  fux::trace::event("} tpacall = %d", rc);
  return rc;
}

int tpgetrply(int *cd, char **data, long *len, long flags) {
  fux::trace::event("{ tpgetrply(%d)", cd != nullptr ? *cd : -1);
  constexpr long valid =
      TPNOBLOCK | TPGETANY | TPNOTIME | TPSIGRSTRT | TPNOCHANGE;
  if (flags & ~valid) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpgetrply");
    return -1;
  }
  int rc = 0;
  if (fux::ws::ws_naddr() != nullptr) {
    rc = fux::atmi::exception_boundary(
        [&] { return fux::ws::get_wsconn().tpgetrply(cd, data, len, flags); },
        -1);
  } else {
    rc = fux::atmi::exception_boundary(
        [&] {
          // suspends the current transaction for the wait; the guard
          // short-circuits when this thread has none
          fux::suspend_guard g(true);
          return getclient().tpgetrply(cd, data, len, flags);
        },
        -1);
  }
  fux::trace::event("} tpgetrply = %d", rc);
  FUX_PROBE2(tpgetrply__return, cd != nullptr ? *cd : -1, rc);
  return rc;
}
int tpcall(char *svc, char *idata, long ilen, char **odata, long *olen,
           long flags) {
  fux::trace::event("{ tpcall(\"%s\", %ld)", svc, ilen);
  FUX_PROBE2(tpcall__entry, svc, ilen);
  // pinned against Oracle 12.2.2 (probe tmp/flagprobe/mask): the
  // documented tpcall flags plus TPNOCOPY; TPNOREPLY is tpacall-only
  constexpr long valid = TPNOBLOCK | TPSIGRSTRT | TPNOTRAN | TPNOTIME |
                         TPNOCHANGE | TPNOCOPY;
  if (flags & ~valid) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpcall");
    return -1;
  }
  // pinned on 12.2.2/22.1: argument validation comes before the
  // session check - a null olen answers TPEINVAL even with no
  // tpinit(), while a valid call without a session fails TPESYSTEM
  if (olen == nullptr) {
    TPERROR(TPEINVAL, "olen is null");
    return -1;
  }
  int rc = 0;
  if (fux::ws::ws_naddr() != nullptr) {
    rc = fux::atmi::exception_boundary(
        [&] {
          int cd = fux::ws::get_wsconn().tpacall(svc, idata, ilen, flags);
          if (cd == -1 || (flags & TPNOREPLY)) {
            return cd == -1 ? -1 : 0;
          }
          // TPNOBLOCK is send-side only in tpcall (see the native path):
          // a queued call still waits for its reply
          return fux::ws::get_wsconn().tpgetrply(
              &cd, odata, olen,
              flags & (TPNOTIME | TPSIGRSTRT | TPNOCHANGE));
        },
        -1);
  } else {
    rc = fux::atmi::exception_boundary(
        [&] {
          fux::suspend_guard g(!(flags & TPNOTRAN));
          int cd = getclient().tpacall_group(-1, svc, idata, ilen, flags);
          if (cd == -1) {
            return -1;
          }
          if (flags & TPNOREPLY) {
            return 0;
          }
          // the internal wait takes the reply-side subset only (a plain
          // tpgetrply would reject TPNOTRAN et al., pinned 12.2.2), and
          // TPNOBLOCK stays behind: it may TPEBLOCK the queueing, but a
          // queued call still waits for its reply (pinned on the
          // platform)
          return getclient().tpgetrply(
              &cd, odata, olen,
              flags & (TPNOTIME | TPSIGRSTRT | TPNOCHANGE));
        },
        -1);
  }
  fux::trace::event("} tpcall = %d", rc);
  return rc;
}

int tpsblktime(int blktime, long flags) {
  if (fux::ws::ws_naddr() != nullptr) {
    return fux::atmi::exception_boundary(
        [&] { return fux::ws::get_wsconn().tpsblktime(blktime, flags); }, -1);
  }
  return fux::atmi::exception_boundary(
      [&] { return getclient().tpsblktime(blktime, flags); }, -1);
}

int tpchkauth() {
  // SECURITY USERAUTH/APPAUTH are not implemented; every domain is
  // SECURITY NONE today, which the platform reports as TPNOAUTH
  fux::atmi::reset_tperrno();
  return TPNOAUTH;
}

int tpgblktime(long flags) {
  if (fux::ws::ws_naddr() != nullptr) {
    return fux::atmi::exception_boundary(
        [&] { return fux::ws::get_wsconn().tpgblktime(flags); }, -1);
  }
  return fux::atmi::exception_boundary(
      [&] { return getclient().tpgblktime(flags); }, -1);
}

int tpsprio(int prio, long flags) {
  if (flags != 0 && flags != TPABSOLUTE) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpsprio");
    return -1;
  }
  if (flags == TPABSOLUTE) {
    g_prio = prio;
  } else {
    // relative: adjust from the current base, defaulting to the
    // documented 50; the value has no scheduling effect either way
    long base = g_prio == -1 ? 50 : g_prio;
    g_prio = base + prio;
  }
  fux::atmi::reset_tperrno();
  return 0;
}

int tpgprio() {
  fux::atmi::reset_tperrno();
  return static_cast<int>(g_prio);
}

int tpconvert(char *dest, char *src, long flags) {
  if (dest == nullptr || src == nullptr) {
    TPERROR(TPEINVAL, "dest and src are required");
    return -1;
  }
  // the first argument is always the string, the second the struct;
  // TPTOSTRING converts struct to string, its absence parses the
  // string into the struct (pinned on 12.2.2, including the flag
  // shapes: exactly one type selector bit is required either way)
  long type = flags & (TPCONVCLTID | TPCONVTRANID | TPCONVXID);
  if (type == 0 || (type & (type - 1)) != 0) {
    TPERROR(TPEINVAL, "Invalid flags passed to tpconvert");
    return -1;
  }
  int n = type == TPCONVTRANID ? 6 : 4;

  if ((flags & TPTOSTRING) == 0) {
    // string -> struct; tokens parse like strtol base 16 (0x prefix
    // optional, leading minus allowed, overflow clamps to LONG_MAX),
    // and like the platform a short string fails but keeps the tokens
    // already converted
    auto *xid = reinterpret_cast<XID *>(src);
    auto *cid = reinterpret_cast<CLIENTID *>(src);
    auto *tid = reinterpret_cast<TPTRANID *>(src);
    long v[6] = {};
    int want = type == TPCONVXID ? 5 : n;
    const char *p = dest;
    int got = 0;
    while (got < want) {
      while (isspace(static_cast<unsigned char>(*p))) {
        p++;
      }
      if (*p == '\0') {
        break;
      }
      char *end = nullptr;
      v[got] = strtol(p, &end, 16);
      if (end == p) {
        break;
      }
      got++;
      p = end;
    }
    if (type == TPCONVXID) {
      // the platform crashes on this direction; fuxedo parses the
      // five-token form and keeps the formatID (fourth token)
      if (got < 5) {
        TPERROR(TPEINVAL, "unparseable XID string");
        return -1;
      }
      memset(xid, 0, sizeof(*xid));
      xid->formatID = v[3];
      fux::atmi::reset_tperrno();
      return 0;
    }
    long *out = type == TPCONVCLTID ? cid->clientdata : tid->info;
    for (int i = 0; i < (got < n ? got : n); i++) {
      out[i] = v[i];
    }
    if (got < n) {
      TPERROR(TPEINVAL, "unparseable %s string",
              type == TPCONVCLTID ? "CLIENTID" : "TPTRANID");
      return -1;
    }
    fux::atmi::reset_tperrno();
    return 0;
  }

  std::string out;
  auto put = [&](unsigned long v) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%s0x%lx", out.empty() ? "" : " ", v);
    out += tmp;
  };
  if (type == TPCONVCLTID) {
    auto *cid = reinterpret_cast<CLIENTID *>(src);
    for (long v : cid->clientdata) {
      put(static_cast<unsigned long>(v));
    }
  } else if (type == TPCONVTRANID) {
    auto *tid = reinterpret_cast<TPTRANID *>(src);
    for (long v : tid->info) {
      put(static_cast<unsigned long>(v));
    }
  } else {
    // the platform's XID branch reads an internal layout and leaks
    // stack residue into two tokens for caller-built XIDs; fuxedo
    // always emits the deterministic form, formatID in the fourth
    // token (pinned on 12.2.2)
    auto *xid = reinterpret_cast<XID *>(src);
    put(0xffffffffUL);
    put(0);
    put(0);
    put(static_cast<unsigned long>(xid->formatID));
    put(0);
  }
  snprintf(dest, TPCONVMAXSTR, "%s", out.c_str());
  fux::atmi::reset_tperrno();
  return 0;
}

namespace fux::atmi {
// the dispatch loop sets the per-request priority before invoking a
// service so tpgprio() inside the service reads the caller's value
// (50 default, pinned); the longjmp past tpreturn lands back in the
// dispatch loop, which resets it after the service frame
void set_dispatch_prio(long prio) { g_prio = prio; }
}  // namespace fux::atmi

queue_entry get_queue(const char *svc) { return getclient().get_queue(svc); }

int tpgetctxt(TPCONTEXT_T *context, long /*flags*/) {
  // Single-context implementation: the context is always 0, but a
  // thread that never joined has no context at all, like Oracle Tuxedo
  // without TPMULTICONTEXTS. Language bindings probe tpgetctxt to
  // decide whether to run their own tpinit with a client name; an
  // unconditional success leaves them without one.
  bool attached = fux::is_server() || fux::fux_client_attached();
  if (!attached && fux::ws::ws_naddr() != nullptr) {
    attached = fux::ws::get_wsconn().connected();
  }
  if (!attached) {
    TPERROR(TPEPROTO, "no current context");
    return -1;
  }
  if (context != nullptr) {
    *context = 0;
  }
  fux::atmi::reset_tperrno();
  return 0;
}

int tpsetctxt(TPCONTEXT_T context, long /*flags*/) {
  if (context != 0) {
    TPERROR(TPEPROTO, "only the initial context is supported");
    return -1;
  }
  fux::atmi::reset_tperrno();
  return 0;
}

// Call info: out-of-band FML32 data attached to a message buffer, the
// hook the platform's call path monitoring (and the tracing agents
// built on it) uses to carry metadata across calls. Semantics pinned
// against Oracle 12.2.2: the attachment is per buffer instance, it
// rides the request/reply envelope, and a server dispatching a tagged
// request passes the tag on to every call it makes.
int tpgetcallinfo(char *msg, FBFR32 **obuf, long /*flags*/) {
  if (obuf == nullptr || *obuf == nullptr) {
    TPERROR(TPEINVAL, "obuf must point at an allocated FML32 buffer");
    return -1;
  }
  std::vector<char> ci;
  if (msg == nullptr || !fux::callinfo::get(msg, ci)) {
    TPERROR(TPEINVAL, "no call info attached to the message");
    return -1;
  }
  if (Fsizeof32(*obuf) < static_cast<long>(ci.size())) {
    *obuf = reinterpret_cast<FBFR32 *>(
        tprealloc(reinterpret_cast<char *>(*obuf),
                  static_cast<long>(ci.size())));
    if (*obuf == nullptr) {
      return -1;
    }
  }
  memcpy(*obuf, ci.data(), ci.size());
  fux::atmi::reset_tperrno();
  return 0;
}

int tpsetcallinfo(char *msg, FBFR32 *ibuf, long /*flags*/) {
  if (msg == nullptr || ibuf == nullptr) {
    // the platform refuses a null info buffer outright (pinned against
    // Oracle 12.2.2: -1/TPESYSTEM); there is no detach operation
    TPERROR(ibuf == nullptr ? TPESYSTEM : TPEINVAL,
            "msg and ibuf must be valid buffers");
    return -1;
  }
  // any typed buffer can carry the info (pinned against Oracle
  // 12.2.2: STRING buffers attach and retrieve like FML32)
  fux::callinfo::set(msg, ibuf);
  fux::atmi::reset_tperrno();
  return 0;
}

void (*tpsetunsol(void (*func)(char *data, long len, long flags)))(char *,
                                                                    long,
                                                                    long) {
  if (fux::ws::ws_naddr() != nullptr) {
    TPERROR(TPESYSTEM, "tpsetunsol is not available in workstation mode");
    return nullptr;
  }
  // the API never throws: without a bulletin board the handler cannot
  // be registered and the platform-style answer is nullptr + TPESYSTEM
  return fux::atmi::exception_boundary(
      [&]() -> void (*)(char *, long, long) {
        auto prev = getclient().setunsol(func);
        fux::atmi::reset_tperrno();
        return prev;
      },
      static_cast<void (*)(char *, long, long)>(nullptr));
}

int tpchkunsol() {
  if (fux::ws::ws_naddr() != nullptr) {
    // no unsolicited channel over a workstation link yet
    fux::atmi::reset_tperrno();
    return 0;
  }
  return fux::atmi::exception_boundary([&] { return getclient().chkunsol(); },
                                       -1);
}

namespace fux::clnt {
int tpconnect(char *svc, char *data, long len, long flags) {
  if (fux::ws::ws_naddr() != nullptr) {
    TPERROR(TPESYSTEM, "tpconnect is not available in workstation mode");
    return -1;
  }
  return fux::atmi::exception_boundary(
      [&] { return getclient().tpconnect(svc, data, len, flags); }, -1);
}

int tpsend(int cd, char *data, long len, long flags, long *revent) {
  if (fux::ws::ws_naddr() != nullptr) {
    TPERROR(TPESYSTEM, "tpsend is not available in workstation mode");
    return -1;
  }
  return fux::atmi::exception_boundary(
      [&] { return getclient().tpsend(cd, data, len, flags, revent); }, -1);
}

int tprecv(int cd, char **data, long *len, long flags, long *revent) {
  if (fux::ws::ws_naddr() != nullptr) {
    TPERROR(TPESYSTEM, "tprecv is not available in workstation mode");
    return -1;
  }
  return fux::atmi::exception_boundary(
      [&] { return getclient().tprecv(cd, data, len, flags, revent); }, -1);
}

int tpdiscon(int cd) {
  if (fux::ws::ws_naddr() != nullptr) {
    TPERROR(TPESYSTEM, "tpdiscon is not available in workstation mode");
    return -1;
  }
  return fux::atmi::exception_boundary(
      [&] { return getclient().tpdiscon(cd); }, -1);
}
}  // namespace fux::clnt

int tpconnect(char *svc, char *data, long len, long flags) {
  return fux::clnt::tpconnect(svc, data, len, flags);
}
