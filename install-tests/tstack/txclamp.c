#include <stdio.h>
#include <stdlib.h>
#include <tx.h>
#include <atmi.h>
int main() {
  if (tpinit(NULL) == -1) return 1;
  int rc = tpbegin(atoi(getenv("TT")), 0);
  if (rc == -1) { printf("begin failed %d\n", tperrno); return 1; }
  TXINFO info;
  if (tx_info(&info) == -1) return 1;
  printf("%ld\n", info.transaction_timeout);
  tpabort(0);
  tpterm();
  return 0;
}
