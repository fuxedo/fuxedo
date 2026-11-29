#include <string.h>
#include <atmi.h>

void SVC(TPSVCINFO *svc) {
  char *r = (char *)tpalloc("STRING", NULL, 16);
  strcpy(r, "OK");
  tpreturn(TPSUCCESS, 0, r, 0, 0);
}
