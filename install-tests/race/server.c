// race server: PING answers, TOGGLE unadvertises itself mid-call,
// RACE serves the parallel-boot target
#include <atmi.h>
#include <stdio.h>
#include <string.h>
#include <userlog.h>

void PING(TPSVCINFO *info) { tpreturn(TPSUCCESS, 0, NULL, 0, 0); }

void RACE(TPSVCINFO *info) { tpreturn(TPSUCCESS, 0, NULL, 0, 0); }

void TOGGLE(TPSVCINFO *info) {
  // every call flips the advertisement: the caller's next attempt
  // either succeeds or answers TPENOENT, never anything else
  tpunadvertise((char *)"TOGGLE");
  tpreturn(TPSUCCESS, 0, NULL, 0, 0);
}

int tpsvrinit(int argc, char **argv) {
  if (tpadvertise((char *)"PING", PING) == -1) return -1;
  if (tpadvertise((char *)"RACE", RACE) == -1) return -1;
  if (tpadvertise((char *)"TOGGLE", TOGGLE) == -1) return -1;
  return 0;
}
