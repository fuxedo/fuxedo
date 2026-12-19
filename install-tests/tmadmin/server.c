#include <atmi.h>
#include <string.h>
#include <userlog.h>

void ECHO(TPSVCINFO *svcinfo) {
  userlog(":TEST: ECHO called");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 0, 0);
}
