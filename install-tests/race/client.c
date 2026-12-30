// load client for the advertise-under-load race: calls TOGGLE until it
// disappears, then calls PING (always advertised) to prove the server
// stays healthy; exits 2 on any unexpected error, 3 on a crash-level
// return
#include <atmi.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
  if (tpinit((TPINIT *)0) == -1) return 1;
  char *b = tpalloc((char *)"STRING", 0, 8);
  strcpy(b, "x");
  char *o = nullptr;
  long len = 0;
  int toggles = 0;
  // TOGGLE unadvertises itself on every call, so each successful call
  // is the last until something re-advertises it; TPENOENT is the
  // expected race outcome, anything else is a failure
  for (int i = 0; i < 300; i++) {
    o = b;
    len = 0;
    if (tpcall((char *)"TOGGLE", b, 0, &o, &len, 0) == 0) {
      toggles++;
      continue;
    }
    if (tperrno != TPENOENT) {
      printf("TOGGLE failed unexpectedly: %s\n", tpstrerror(tperrno));
      return 2;
    }
  }
  o = b;
  len = 0;
  if (tpcall((char *)"PING", b, 0, &o, &len, 0) == -1) {
    printf("PING failed: %s\n", tpstrerror(tperrno));
    return 2;
  }
  printf("toggles=%d\n", toggles);
  return 0;
}
