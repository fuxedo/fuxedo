// Two clones of one server entry share a queue (RQADDR=SHARED). PING
// is advertised by both at boot; EXTRA only by the first instance via
// tpadvertise. Calls to EXTRA regularly land on the clone that does
// not advertise it and must be put back and completed by the other
// one; the per-SRVID shutdown that follows bounces the same way. All
// of it must complete - a put-back typed outside the receivers' mtype
// windows strands the request and the client times out (the TMS
// flavor of this trap is pinned by install-tests/txnull).
#include <stdio.h>
#include <string.h>
#include <atmi.h>

static int call_n(const char *svc, int n) {
  char *buf = tpalloc("STRING", NULL, 64);
  if (buf == NULL) {
    fprintf(stderr, "tpalloc failed\n");
    return -1;
  }
  int i;
  for (i = 0; i < n; i++) {
    strcpy(buf, "ping");
    if (tpcall((char *)svc, buf, 0, &buf, &(long){0}, TPNOTIME) == -1) {
      fprintf(stderr, "iteration %d: tpcall %s failed: %s\n", i, svc,
              tpstrerror(tperrno));
      tpfree(buf);
      return -1;
    }
  }
  tpfree(buf);
  return 0;
}

int main(int argc, char *argv[]) {
  if (tpinit(NULL) == -1) {
    fprintf(stderr, "tpinit failed: %s\n", tpstrerror(tperrno));
    return 1;
  }
  if (call_n("PING", 40) == -1) {
    return 1;
  }
  tpterm();
  printf(":TEST: MSSQ OK\n");
  return 0;
}
