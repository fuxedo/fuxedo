#include <string.h>
#include <atmi.h>
void PING(TPSVCINFO *svc) {
  char *r = (char *)tpalloc("STRING", NULL, 8);
  strcpy(r, "pong");
  tpreturn(TPSUCCESS, 0, r, 0, 0);
}
