#include <atmi.h>
#include <stdio.h>
#include <string.h>

void GROWSERVICE(TPSVCINFO *svcinfo) {
  char *big = tpalloc("STRING", NULL, 600);
  if (big == NULL) {
    tpreturn(TPFAIL, 0, svcinfo->data, 0, 0);
  }
  memset(big, 'X', 599);
  big[599] = 0;
  tpreturn(TPSUCCESS, 0, big, 0, 0);
}
