// Data-dependent routing behavior, pinned on 12.2.2:
//   phase 1 (all servers up):
//     - a buffer type the ROUTING entry does not cover routes anywhere
//     - FML32 without the routing field fails TPESYSTEM
//     - a value outside every range fails TPESYSTEM
//     - a value in a range succeeds
//     - an unknown service name fails TPENOENT
//     - tpcall with *odata == NULL fails TPEINVAL
//   phase 2 (GROUP2 server down):
//     - routed to the down group fails TPESYSTEM (served elsewhere)
//     - routed to the live group still succeeds
//   phase 3 (all servers down):
//     - the same routed call fails TPENOENT (served nowhere)
#include <stdio.h>
#include <string.h>
#include <atmi.h>
#include <fml32.h>

static int failures = 0;
static int last_err = 0;

static void expect(const char *what, int rc, int err, int want_rc,
                   int want_errno) {
  if (rc != want_rc || (want_rc == -1 && err != want_errno)) {
    printf("FAIL %s: rc=%d tperrno=%d (want rc=%d tperrno=%d)\n", what, rc,
           err, want_rc, want_errno);
    failures++;
  } else {
    printf("ok %s\n", what);
  }
}

static int call_fml(long routing_value, int set_field) {
  char *data = (char *)tpalloc("FML32", NULL, 1024);
  char *out = (char *)tpalloc("STRING", NULL, 64);
  long olen = 64;
  if (set_field) {
    FLDID32 fid = Fldid32("FLD_ROUTING");
    Fchg32((FBFR32 *)data, fid, 0, (char *)&routing_value, 0);
  }
  int rc = tpcall("SVC", data, 0, &out, &olen, 0);
  int err = tperrno;
  tpfree(data);
  if (rc != -1) {
    tpfree(out);
  }
  last_err = err;
  return rc;
}

int main(int argc, char **argv) {
  int phase = argc > 1 ? argv[1][0] : '1';

  if (phase == '1') {
    char *data = (char *)tpalloc("STRING", NULL, 32);
    char *out = (char *)tpalloc("STRING", NULL, 64);
    long olen = 64;
    strcpy(data, "hello");
    int rc = tpcall("SVC", data, 0, &out, &olen, 0);
    expect("string buffer routes anywhere", rc, tperrno, 0, 0);
    tpfree(data);
    if (rc != -1) {
      tpfree(out);
    }

    { int rc = call_fml(0, 0);
    expect("missing routing field", rc, last_err, -1, TPESYSTEM); }
    { int rc = call_fml(999, 1);
    expect("value out of ranges", rc, last_err, -1, TPESYSTEM); }
    { int rc = call_fml(5, 1);
    expect("value in range", rc, last_err, 0, 0); }

    data = (char *)tpalloc("STRING", NULL, 32);
    out = (char *)tpalloc("STRING", NULL, 64);
    olen = 64;
    strcpy(data, "hi");
    rc = tpcall("NOSUCHSVC", data, 0, &out, &olen, 0);
    expect("unknown service", rc, tperrno, -1, TPENOENT);
    tpfree(data);
    if (rc != -1) {
      tpfree(out);
    }

    data = (char *)tpalloc("STRING", NULL, 32);
    out = NULL;
    olen = 0;
    strcpy(data, "hi");
    rc = tpcall("SVC", data, 0, &out, &olen, 0);
    expect("null *odata", rc, tperrno, -1, TPEINVAL);
    tpfree(data);
  } else if (phase == '2') {
    { int rc = call_fml(50, 1);
    expect("routed to down group", rc, last_err, -1, TPESYSTEM); }
    { int rc = call_fml(5, 1);
    expect("routed to live group", rc, last_err, 0, 0); }
  } else {
    { int rc = call_fml(50, 1);
    expect("routed, service nowhere", rc, last_err, -1, TPENOENT); }
  }

  printf("phase %c %s\n", phase, failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
