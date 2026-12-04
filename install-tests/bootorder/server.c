#include <atmi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int argval(int argc, char **argv, const char *name, int dflt) {
  int i;
  for (i = 0; i < argc - 1; i++) {
    if (strcmp(argv[i], name) == 0) return atoi(argv[i + 1]);
  }
  return dflt;
}

int tpsvrinit(int argc, char **argv) {
  int s = argval(argc, argv, "-initsleep", 0);
  if (s) sleep(s);
  return 0;
}

void tpsvrdone(void) {
  int s = 0;
  FILE *f = fopen("done_sleep.txt", "r");
  if (f) {
    if (fscanf(f, "%d", &s) != 1) s = 0;
    fclose(f);
  }
  if (s) sleep(s);
}

void ECHO(TPSVCINFO *rq) { tpreturn(TPSUCCESS, 0, rq->data, 0, 0); }
