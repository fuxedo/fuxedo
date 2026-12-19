#include <assert.h>
#include <atmi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// tpurcode transport and lifetime, plus the tperrno clobber pattern:
// applications save tperrno before cleanup calls because tpfree
// resets it (pinned in tests/compat/xatmi.cpp)

static char *sndbuf;
static char *rcvbuf;
static long rcvlen;

static void reset_buffers() {
  strcpy(sndbuf, "HELLO");
  memset(rcvbuf, 0, rcvlen);
}

int main(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  sndbuf = tpalloc("STRING", NULL, 16);
  assert(sndbuf != NULL);
  rcvbuf = tpalloc("STRING", NULL, 16);
  assert(rcvbuf != NULL);
  rcvlen = 16;

  // rcode values: zero, small, negative, wider than 16 bits
  reset_buffers();
  assert(tpcall("RC_ZERO", sndbuf, 0, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == 0);
  assert(strcmp(rcvbuf, "HELLO") == 0);

  reset_buffers();
  assert(tpcall("RC_SMALL", sndbuf, 0, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == 42);

  reset_buffers();
  assert(tpcall("RC_NEG", sndbuf, 0, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == -7);

  reset_buffers();
  assert(tpcall("RC_BIG", sndbuf, 0, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == 65536);

  // tpacall delivers rcode at tpgetrply, not before: the code still
  // holds the previous reply's value (65536 from RC_BIG)
  reset_buffers();
  int cd = tpacall("RC_SMALL", sndbuf, 0, 0);
  assert(cd != -1);
  assert(tpurcode == 65536);
  assert(tpgetrply(&cd, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == 42);

  // a failing service still transports its rcode
  reset_buffers();
  assert(tpcall("RC_FAIL", sndbuf, 0, &rcvbuf, &rcvlen, 0) == -1);
  assert(tperrno == TPESVCFAIL);
  assert(tpurcode == -9);

  // TPEXIT surfaces as TPESVCERR, rcode intact
  reset_buffers();
  assert(tpcall("RC_EXIT", sndbuf, 0, &rcvbuf, &rcvlen, 0) == -1);
  assert(tperrno == TPESVCERR);
  assert(tpurcode == 11);

  // a later call replaces the code
  reset_buffers();
  assert(tpcall("RC_ZERO", sndbuf, 0, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == 0);
  reset_buffers();
  assert(tpcall("RC_SMALL", sndbuf, 0, &rcvbuf, &rcvlen, 0) == 0);
  assert(tpurcode == 42);

  // a transport failure does not touch it: still 42
  reset_buffers();
  assert(tpcall("NO_SUCH_SERVICE", sndbuf, 0, &rcvbuf, &rcvlen, 0) == -1);
  assert(tperrno == TPENOENT);
  assert(tpurcode == 42);

  // the clobber pattern: only a saved copy survives cleanup
  reset_buffers();
  assert(tpcall("RC_FAIL", sndbuf, 0, &rcvbuf, &rcvlen, 0) == -1);
  int saved = tperrno;
  assert(saved == TPESVCFAIL);
  tpfree(rcvbuf);
  assert(tperrno == 0);
  assert(saved == TPESVCFAIL);

  printf("URCODE TEST PASSED\n");
  return 0;
}
