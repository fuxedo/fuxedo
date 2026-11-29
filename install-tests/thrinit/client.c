#include <stdio.h>
#include <string.h>
#include <atmi.h>

// every dispatch thread failed tpsvrthrinit: the platform's main
// thread takes over dispatch, so the call is still served
int main() {
  char *data = (char *)tpalloc("STRING", NULL, 32);
  char *out = (char *)tpalloc("STRING", NULL, 64);
  long olen = 64;
  strcpy(data, "hi");
  int rc = tpcall("SVC", data, 0, &out, &olen, 0);
  int err = tperrno;
  printf("call rc=%d tperrno=%d\n", rc, err);
  if (rc != 0) {
    printf("FAIL: want rc=0\n");
    return 1;
  }
  printf("PASS\n");
  return 0;
}
