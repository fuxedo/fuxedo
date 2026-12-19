#include <atmi.h>
#include <stdio.h>
#include <string.h>
#include <userlog.h>

// every service echoes the request and returns a pinned application
// code through tpreturn's rcode; the client side asserts tpurcode
// transport, update, and stale semantics

static void echo(TPSVCINFO *svcinfo, long rcode) {
  tpreturn(TPSUCCESS, rcode, svcinfo->data, 0, 0);
}

void RC_ZERO(TPSVCINFO *svcinfo) { echo(svcinfo, 0); }
void RC_SMALL(TPSVCINFO *svcinfo) { echo(svcinfo, 42); }

// negative: sign must survive the wire, not truncate to 0 or a huge
// unsigned
void RC_NEG(TPSVCINFO *svcinfo) { echo(svcinfo, -7); }

// wider than 16 bits: the historical truncation class
void RC_BIG(TPSVCINFO *svcinfo) { echo(svcinfo, 65536); }

void RC_FAIL(TPSVCINFO *svcinfo) {
  tpreturn(TPFAIL, -9, svcinfo->data, 0, 0);
}

// TPEXIT remaps to TPESVCERR at the client, rcode travels with it
void RC_EXIT(TPSVCINFO *svcinfo) {
  tpreturn(TPEXIT, 11, svcinfo->data, 0, 0);
}
