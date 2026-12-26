// Event recorder server: the RECORDER build advertises EVTREC and
// appends the event fields of every delivery to evrec.out; the plain
// build is an idle RESTART=Y victim that produces .SysServer* events.
#include <atmi.h>
#include <fml32.h>
#include <tpadm.h>
#include <evt_mib.h>
#include <userlog.h>

#include <stdio.h>
#include <string.h>

void EVTREC(TPSVCINFO *rqst);

int tpsvrinit(int argc, char **argv) {
  (void)argc;
  (void)argv;
#ifdef RECORDER
  if (tpadvertise((char *)"EVTREC", EVTREC) == -1) {
    return -1;
  }
#endif
  return 0;
}

void EVTREC(TPSVCINFO *rqst) {
  char name[128] = "", desc[512] = "", sev[64] = "", srv[64] = "";
  long srvid = 0;
  Fgets32((FBFR32 *)rqst->data, TA_EVENT_NAME, 0, name);
  Fgets32((FBFR32 *)rqst->data, TA_EVENT_DESCRIPTION, 0, desc);
  Fgets32((FBFR32 *)rqst->data, TA_EVENT_SEVERITY, 0, sev);
  Fgets32((FBFR32 *)rqst->data, TA_SERVERNAME, 0, srv);
  Fget32((FBFR32 *)rqst->data, TA_SRVID, 0, (char *)&srvid, 0);
  FILE *out = fopen("evrec.out", "a");
  if (out != nullptr) {
    fprintf(out, "name=[%s] sev=[%s] srv=[%s] srvid=%ld desc=[%s]\n", name,
            sev, srv, srvid, desc);
    fclose(out);
  }
  userlog(":TEST: EVTREC name=%s desc=%s", name, desc);
  tpreturn(TPSUCCESS, 0, rqst->data, 0, 0);
}

void tpsvrdone() {}
