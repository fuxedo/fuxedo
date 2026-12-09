#include <atmi.h>
#include <string.h>

void PING(TPSVCINFO *svcinfo) {
  strcpy(svcinfo->data, "PONG");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 5, 0);
}

int tpsvrinit(int argc, char **argv) {
  (void)argc;
  (void)argv;
  return tpadvertise("PING", PING);
}

void tpsvrdone(void) {}
