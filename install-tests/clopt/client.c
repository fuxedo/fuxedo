#include <assert.h>
#include <atmi.h>
#include <string.h>

int main(void) {
  char *request = tpalloc("STRING", NULL, 6);
  char *reply = tpalloc("STRING", NULL, 6);
  assert(request != NULL);
  assert(reply != NULL);
  strcpy(request, "HELLO");
  long len = 6;
  int rc = tpcall("IMPLICIT", request, 0, &reply, &len, 0);
  assert(rc != -1);
  assert(strcmp(reply, "PONG") == 0);
  tpfree(request);
  tpfree(reply);
  return 0;
}
