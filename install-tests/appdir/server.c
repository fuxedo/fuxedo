#include <atmi.h>
#include <string.h>

void PING(TPSVCINFO *svcinfo) {
  strcpy(svcinfo->data, "PONG");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 5, 0);
}

int tpsvrinit(int argc, char **argv) {
  (void)argc;
  (void)argv;
  // tpadvertise answers 1 on success, tpsvrinit answers 0
  return tpadvertise("PING", PING) == 1 ? 0 : -1;
}

void tpsvrdone(void) {}
