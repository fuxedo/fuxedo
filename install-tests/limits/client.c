#include <atmi.h>
#include <stdio.h>
#include <string.h>

int main() {
  if (tpinit(NULL) == -1) {
    return 1;
  }
  static char n[256];
  memset(n, '8', 255);
  n[255] = 0;
  char *p = tpalloc((char *)"STRING", NULL, 16);
  strcpy(p, "hi");
  char *q = tpalloc((char *)"STRING", NULL, 16);
  long rl = 16;
  int rc = tpcall(n, p, 0, &q, &rl, 0);
  printf("call300 rc=%d tperrno=%d\n", rc, tperrno);
  tpterm();
  return rc != 0;
}
