#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <atmi.h>
#include <userlog.h>

void PING(TPSVCINFO *svcinfo) {
  userlog(":TEST: PING called");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 0, TPNOFLAGS);
}

void EXTRA(TPSVCINFO *svcinfo) {
  userlog(":TEST: EXTRA called");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 0, TPNOFLAGS);
}

// Both clones of the one server entry advertise PING, the only shape
// the platform allows for a shared RQADDR: members of an MSSQ set must
// serve the same services (tmloadcf rejects differently named servers
// on one RQADDR and runtime advertisements are set-wide). The
// per-SRVID shutdown that follows the calls bounces .stop requests
// between the clones - the put-back semantics this suite pins.
int tpsvrinit(int argc, char *argv[]) {
  int srvid = 0;
  int i;
  for (i = 1; i < argc - 1; i++) {
    if (strcmp(argv[i], "-i") == 0) {
      srvid = atoi(argv[i + 1]);
    }
  }
  userlog(":TEST: tpsvrinit srvid=%d", srvid);
  return 0;
}
