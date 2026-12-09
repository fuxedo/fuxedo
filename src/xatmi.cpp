// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <xatmi.h>

#include <cstdarg>
#include <cstdio>

#include <userlog.h>

#include "errors.h"

namespace fux {
namespace atmi {

static thread_local int tperrno_ = 0;
static thread_local long tpurcode_ = 0;
static thread_local long tperrordetail_ = 0;

static thread_local char tplasterr_[1024] = {0};

void set_tperrno(int err, const char *fmt, ...) {
  tperrno_ = err;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(tplasterr_, sizeof(tplasterr_), fmt, ap);
  va_end(ap);
  FUXEDO_DETAILED_TPSTRERROR(tplasterr_);
}

void reset_tperrno() {
  tperrno_ = 0;
  tperrordetail_ = 0;
  tplasterr_[0] = '\0';
}
void set_tperrordetail(long detail) { tperrordetail_ = detail; }
}  // namespace atmi
}  // namespace fux

int *_tls_tperrno() { return &fux::atmi::tperrno_; }
long *_tls_tpurcode() { return &fux::atmi::tpurcode_; }

// The same TLS accessors under the platform's link names, so binaries
// built against Oracle headers (which define tperrno/tpurcode through
// _tmget_*_addr) load against fuxedo unchanged. C linkage matters:
// Oracle headers declare these as C symbols.
extern "C" {
int *_tmget_tperrno_addr(void) { return &fux::atmi::tperrno_; }
long *_tmget_tpurcode_addr(void) { return &fux::atmi::tpurcode_; }
}

static const char *tpstrerror_(int err) {
  switch (err) {
    case TPEABORT:
      return "TPEABORT - transaction cannot commit";
    case TPEBADDESC:
      return "TPEBADDESC - bad communication descriptor";
    case TPEBLOCK:
      return "TPEBLOCK - blocking condition found";
    case TPEINVAL:
      return "TPEINVAL - invalid arguments given";
    case TPELIMIT:
      return "TPELIMIT - a system limit has been reached";
    case TPENOENT:
      return "TPENOENT - no entry found";
    case TPEOS:
      return "TPEOS - operating system error";
    case TPEPERM:
      return "TPEPERM - bad permissions";
    case TPEPROTO:
      return "TPEPROTO - protocol error";
    case TPESVCERR:
      return "TPESVCERR - server error while handling request";
    case TPESVCFAIL:
      return "TPESVCFAIL - application level service failure";
    case TPESYSTEM:
      return "TPESYSTEM - internal system error";
    case TPETIME:
      return "TPETIME - timeout occured";
    case TPETRAN:
      return "TPETRAN - error starting transaction";
    case TPGOTSIG:
      return "TPGOTSIG - signal received and TPSIGRSTRT not specified";
    case TPERMERR:
      return "TPERMERR - resource manager error";
    case TPEITYPE:
      return "TPEITYPE - type and/or subtype do not match service's";
    case TPEOTYPE:
      return "TPEOTYPE - type and/or subtype do not match buffer's or unknown";
    case TPERELEASE:
      return "TPERELEASE - invalid release";
    case TPEHAZARD:
      return "TPEHAZARD - hazard exists that transaction heuristically completed";
    case TPEHEURISTIC:
      return "TPEHEURISTIC - transaction heuristically completed";
    case TPEEVENT:
      return "TPEEVENT - event occurred";
    case TPEMATCH:
      return "TPEMATCH - service name cannot be advertised due to matching conflict";
    case TPEDIAGNOSTIC:
      return "TPEDIAGNOSTIC - function failed - check diagnostic value";
    case TPEMIB:
      return "TPEMIB - Management Information Base access error";
    case TPENOSINGLETON:
      return "TPENOSINGLETON  - service name is already advertised for the other server instance in the current domain";
    case TPENOSECONDARYRQ:
      return "TPENOSECONDARYRQ - service name is advertised on the secondary request queue of server , but the secondary request queue does not exist";
    default:
      return "";
  }
}
char *tpstrerror(int err) { return const_cast<char *>(tpstrerror_(err)); }

long tperrordetail(long flags) {
  if (flags != 0) {
    return -1;
  }
  return fux::atmi::tperrordetail_;
}

// the table matches the platform word for word (probed identical on
// 12.2.2 and 22.1.1); codes outside 1..19 give an empty string, a
// nonzero flags argument gives NULL
char *tpstrerrordetail(long errdetail, long flags) {
  if (flags != 0) {
    return nullptr;
  }
  const char *msg = "";
  switch (errdetail) {
    case TPED_SVCTIMEOUT:
      msg = "TPED_SVCTIMEOUT - Service timeout occured";
      break;
    case TPED_TERM:
      msg = "TPED_TERM - Terminated from the application";
      break;
    case TPED_NOUNSOLHANDLER:
      msg = "TPED_NOUNSOLHANDLER - No unsolicited handler set by client";
      break;
    case TPED_NOCLIENT:
      msg = "TPED_NOCLIENT - Specified client does not exist";
      break;
    case TPED_DOMAINUNREACHABLE:
      msg = "TPED_DOMAINUNREACHABLE - Remote domain is unreachable";
      break;
    case TPED_CLIENTDISCONNECTED:
      msg = "TPED_CLIENTDISCONNECTED - Specified client is logged on, but "
            "currently disconnected";
      break;
    case TPED_PERM:
      msg = "TPED_PERM - No permission for the operation";
      break;
    case TPED_OTS_INTERNAL:
      msg = "TPED_OTS_INTERNAL - Object Transaction System internal error";
      break;
    case TPED_INVALID_CERTIFICATE:
      msg = "TPED_INVALID_CERTIFICATE - Invalid security certificate";
      break;
    case TPED_INVALID_SIGNATURE:
      msg = "TPED_INVALID_SIGNATURE - Invalid security signature";
      break;
    case TPED_DECRYPTION_FAILURE:
      msg = "TPED_DECRYPTION_FAILURE - Decryption failure";
      break;
    case TPED_INVALIDCONTEXT:
      msg = "TPED_INVALIDCONTEXT - Context terminated by another thread";
      break;
    case TPED_INVALID_XA_TRANSACTION:
      msg = "TPED_INVALID_XA_TRANSACTION - NO_XA option set but transaction "
            "attempted";
      break;
    case TPED_MBCONV:
      msg = "TPED_MBCONV - An error occurred during multibyte conversion";
      break;
    case TPED_DECUTCM_FAILURE:
      msg = "TPED_DECUTCM_FAILURE - Decode user TCM failure";
      break;
    case TPED_GROUP_FORBIDDEN:
      msg = "TPED_GROUP_FORBIDDEN - Service offered only by forbidden RAC "
            "groups";
      break;
    case TPED_RDMA_MSGQDAEMON:
      msg = "TPED_RDMA_MSGQDAEMON - RDMA Msgq_daemon failure";
      break;
    case TPED_RDMA_INVALIDQUEUE:
      msg = "TPED_RDMA_INVALIDQUEUE - Invalid RDMA queue";
      break;
    case TPED_RDMA_NOMEMORY:
      msg = "TPED_RDMA_NOMEMORY - No memory to handle RDMA request";
      break;
    default:
      break;
  }
  return const_cast<char *>(msg);
}
