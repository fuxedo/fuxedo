// corrupt message files in a /Q queue folder: readers must quarantine
// them (dot-prefixed .bad- rename, ULOG line) and keep serving the
// remaining good messages instead of delivering empties or wedging
// the queue head
#include <atmi.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
  if (tpinit((TPINIT *)0) == -1) {
    fprintf(stderr, "tpinit: %s\n", tpstrerror(tperrno));
    return 1;
  }
  char mode = argc > 1 ? argv[1][0] : 'd';

  if (mode == 'e') {
    char *buf = tpalloc("STRING", NULL, 100);
    strcpy(buf, "good message");
    TPQCTL ctl = {};
    if (tpenqueue("QSPACE", "DQ", &ctl, buf, 0, 0) == -1) {
      fprintf(stderr, "enqueue: %s\n", tpstrerror(tperrno));
      return 1;
    }
    return 0;
  }

  char *buf = tpalloc("STRING", NULL, 4096);
  long len = 4096;
  TPQCTL ctl = {};
  int rc = tpdequeue("QSPACE", "DQ", &ctl, &buf, &len, 0);
  int err = tperrno;
  if (mode == 'g') {
    if (rc == -1 || strncmp(buf, "good message", 12) != 0) {
      printf("FAIL: want the good message, got rc=%d errno=%d\n", rc, err);
      return 1;
    }
    printf("ok good message delivered\n");
    return 0;
  }
  // mode 'x': nothing left but quarantined files
  if (rc != -1 || err != TPEDIAGNOSTIC || ctl.diagnostic != QMENOMSG) {
    printf("FAIL: want QMENOMSG, got rc=%d errno=%d diag=%ld\n", rc, err,
           ctl.diagnostic);
    return 1;
  }
  printf("ok queue drained\n");
  return 0;
}
