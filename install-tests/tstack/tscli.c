#include <stdio.h>
#include <atmi.h>
int main(int argc, char **argv) {
  if (tpinit(NULL) == -1) return 1;
  char *b = tpalloc("STRING", NULL, 64);
  long len = 0;
  b[0] = 0;
  if (tpcall(argv[1], b, 0, &b, &len, 0) == -1) return 1;
  printf("%s\n", b);
  tpterm();
  return 0;
}
