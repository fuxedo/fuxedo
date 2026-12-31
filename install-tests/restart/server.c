#include <atmi.h>
#include <userlog.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

void PING(TPSVCINFO *svcinfo) {
  strcpy(svcinfo->data, "PONG");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 5, 0);
}

int tpsvrinit(int argc, char **argv) {
  userlog("TEST: tpsvrinit called");
  // every boot (tmboot and BBL respawns alike) records its argv: a
  // restart must re-exec the server with the full CLOPT, application
  // arguments included
  FILE *f = fopen("restartme.argv", "a");
  if (f != NULL) {
    int i;
    for (i = 0; i < argc; i++) {
      fprintf(f, "%s%c", argv[i], i + 1 < argc ? ' ' : '\n');
    }
    fclose(f);
  }
  if (tpadvertise("PING", PING) == -1) {
    return -1;
  }
  return 0;
}

void tpsvrdone(void) { userlog("TEST: tpsvrdone called"); }
