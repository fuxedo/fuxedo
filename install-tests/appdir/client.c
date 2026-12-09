#include <assert.h>
#include <atmi.h>
#include <string.h>
#include <unistd.h>

int main(void) {
  char *request = tpalloc("STRING", NULL, 6);
  char *reply = tpalloc("STRING", NULL, 6);
  assert(request != NULL);
  assert(reply != NULL);
  strcpy(request, "HELLO");

  long len = 6;
  int rc = -1;
  for (int i = 0; i < 100 && rc == -1; i++) {
    rc = tpcall("PING", request, 0, &reply, &len, 0);
    if (rc == -1) {
      usleep(100000);
    }
  }
  assert(rc != -1);
  assert(strcmp(reply, "PONG") == 0);
  tpfree(request);
  tpfree(reply);
  return 0;
}
