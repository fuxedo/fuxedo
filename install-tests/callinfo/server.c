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

void SVC_A(TPSVCINFO *rqst) {
    long blen = 0;
    report("SVC_A(in)", rqst->data);

    /* a tagged dispatch passes the tag on to every call it makes,
       even on fresh buffers (pinned against Oracle 12.2.2) */
    char *b = (char *)tpalloc("FML32", NULL, 512);
    if (tpcall("SVC_B", b, 0, &b, &blen, 0) == -1) {
        userlog("TEST: SVC_A tpcall SVC_B failed tperrno=%d", tperrno);
    }
    tpfree(b);

    b = (char *)tpalloc("FML32", NULL, 512);
    if (tpcall("SVC_C", b, 0, &b, &blen, 0) == -1) {
        userlog("TEST: SVC_A tpcall SVC_C failed tperrno=%d", tperrno);
    }
    tpfree(b);

    tpreturn(TPSUCCESS, 0, rqst->data, 0, 0);
}

void SVC_FWD(TPSVCINFO *rqst) {
    report("SVC_FWD", rqst->data);
    tpforward("SVC_B", rqst->data, rqst->len, 0);
}
