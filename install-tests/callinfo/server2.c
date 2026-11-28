#include <stdio.h>
#include <string.h>
#include <atmi.h>
#include <fml32.h>
#include <tpadm.h>
#include <userlog.h>

static void report(const char *who, char *msg) {
    FBFR32 *ci = (FBFR32 *)tpalloc("FML32", NULL, 1024);
    if (tpgetcallinfo(msg, &ci, 0) == -1) {
        userlog("TEST: %s no callinfo tperrno=%d", who, tperrno);
        tpfree((char *)ci);
        return;
    }
    char *tag = Ffind32(ci, TA_MSGTAG, 0, NULL);
    userlog("TEST: %s msgtag=%s", who, tag ? tag : "(empty)");
    tpfree((char *)ci);
}

void SVC_B(TPSVCINFO *rqst) {
    report("SVC_B", rqst->data);
    tpreturn(TPSUCCESS, 0, rqst->data, 0, 0);
}

void SVC_C(TPSVCINFO *rqst) {
    report("SVC_C", rqst->data);
    tpreturn(TPSUCCESS, 0, rqst->data, 0, 0);
}
