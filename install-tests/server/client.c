#include <assert.h>
#include <atmi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char *argv[]) {
  char *sndbuf = tpalloc("STRING", NULL, 6);
  assert(sndbuf != NULL);
  strcpy(sndbuf, "HELLO");

  char *rcvbuf = tpalloc("STRING", NULL, 6);
  assert(rcvbuf != NULL);

  long rcvlen = 6;
  // tmboot on some vendors returns before the servers take calls
  int ret = -1;
  for (int i = 0; i < 50 && ret == -1; i++) {
    ret = tpcall("SERVICE", sndbuf, 0, &rcvbuf, &rcvlen, 0);
    if (ret == -1) {
      usleep(100 * 1000);
    }
  }
  if (ret == -1) {
    fprintf(stderr, "%s\n", tpstrerror(tperrno));
  }
  assert(ret != -1);

  assert(strcmp(rcvbuf, "HELLO") == 0);

  memset(rcvbuf, 0, rcvlen);
  ret = tpcall("MTSERVICE", sndbuf, 0, &rcvbuf, &rcvlen, 0);
  assert(ret != -1);
  assert(strcmp(rcvbuf, "HELLO") == 0);

  memset(rcvbuf, 0, rcvlen);
  ret = tpcall("DEFSERVICE", sndbuf, 0, &rcvbuf, &rcvlen, 0);
  assert(ret != -1);
  assert(strcmp(rcvbuf, "HELLO") == 0);

  memset(rcvbuf, 0, rcvlen);
  ret = tpcall("DEFMTSERVICE", sndbuf, 0, &rcvbuf, &rcvlen, 0);
  assert(ret != -1);
  assert(strcmp(rcvbuf, "HELLO") == 0);

  memset(rcvbuf, 0, rcvlen);

  ret = tpcall("FAILSERVICE", sndbuf, 0, &rcvbuf, &rcvlen, 0);
  assert(ret == -1);
  assert(tperrno == TPENOENT);

  // the same buffer may serve as request and reply; when the reply is
  // larger than the request the library reallocates in place and only
  // the returned pointer is valid (the documented platform shape)
  char *one = tpalloc("STRING", NULL, 6);
  assert(one != NULL);
  strcpy(one, "HELLO");
  long one_len = 6;
  ret = tpcall("SERVICE", one, 0, &one, &one_len, 0);
  assert(ret != -1);
  assert(strcmp(one, "HELLO") == 0);

  char *grow = tpalloc("STRING", NULL, 8);
  assert(grow != NULL);
  strcpy(grow, "HI");
  long grow_len = 8;
  ret = tpcall("GROWSERVICE", grow, 0, &grow, &grow_len, 0);
  assert(ret != -1);
  assert(grow_len == 600);
  assert(grow[0] == 'X' && grow[599] == '\0');

  char *gr2 = tpalloc("STRING", NULL, 8);
  assert(gr2 != NULL);
  strcpy(gr2, "HI");
  long gr2_len = 8;
  int cd = tpacall("GROWSERVICE", gr2, 0, TPNOFLAGS);
  assert(cd != -1);
  ret = tpgetrply(&cd, &gr2, &gr2_len, 0);
  assert(ret != -1);
  assert(gr2_len == 600);
  assert(gr2[0] == 'X' && gr2[599] == '\0');

  tpfree(one);
  tpfree(grow);
  tpfree(gr2);
  tpfree(sndbuf);
  tpfree(rcvbuf);
  return 0;
}
