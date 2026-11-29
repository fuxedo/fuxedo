#include <string.h>
#include <atmi.h>
#include <userlog.h>

// every dispatch thread fails its init: the server must still boot,
// stay alive, fail requests fast with TPESYSTEM and answer tmshutdown
int tpsvrthrinit(int argc, char **argv) {
  userlog("tpsvrthrinit returning -1");
  return -1;
}

void SVC(TPSVCINFO *svc) {
  char *r = (char *)tpalloc("STRING", NULL, 16);
  strcpy(r, "OK");
  tpreturn(TPSUCCESS, 0, r, 0, 0);
}
