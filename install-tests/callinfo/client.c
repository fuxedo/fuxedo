#include <stdio.h>
#include <string.h>
#include <atmi.h>
#include <fml32.h>
#include <tpadm.h>

static int failures = 0;
static int last_get_errno = 0;

#define CHECK(cond, name)                                    \
    do {                                                     \
        if (cond) {                                          \
            printf("TEST: %s ok\n", name);                   \
        } else {                                             \
            printf("TEST: %s FAILED\n", name);               \
            failures++;                                      \
        }                                                    \
    } while (0)

static const char *local_tag(char *msg) {
    static char tag[64];
    FBFR32 *ci = (FBFR32 *)tpalloc("FML32", NULL, 1024);
    tag[0] = 0;
    if (tpgetcallinfo(msg, &ci, 0) == -1) {
        last_get_errno = tperrno;
        tpfree((char *)ci);
        return NULL;
    }
    char *t = Ffind32(ci, TA_MSGTAG, 0, NULL);
    if (t != NULL) {
        snprintf(tag, sizeof(tag), "%s", t);
    }
    tpfree((char *)ci);
    return t != NULL ? tag : NULL;
}

static void set_tag(char *msg, const char *tag, long flags) {
    FBFR32 *ci = (FBFR32 *)tpalloc("FML32", NULL, 512);
    Fchg32(ci, TA_MSGTAG, 0, (char *)tag, strlen(tag));
    if (tpsetcallinfo(msg, ci, flags) == -1) {
        printf("TEST: tpsetcallinfo(%s) FAILED tperrno=%d\n", tag, tperrno);
        failures++;
    }
    tpfree((char *)ci);
}

int main() {
    long rlen = 0;
    if (tpinit(NULL) == -1) {
        printf("TEST: tpinit FAILED tperrno=%d\n", tperrno);
        return 1;
    }

    /* error semantics first */
    {
        char *req = (char *)tpalloc("FML32", NULL, 512);
        const char *tag = local_tag(req);
        CHECK(tag == NULL && last_get_errno == TPEINVAL, "get on unattached buffer is TPEINVAL");
        FBFR32 *nullbuf = NULL;
        CHECK(tpgetcallinfo(req, &nullbuf, 0) == -1 && tperrno == TPEINVAL,
              "get with NULL *obuf is TPEINVAL");
        tpfree(req);
    }

    /* tagged call: the tag rides the request and the reply */
    char *req = (char *)tpalloc("FML32", NULL, 512);
    set_tag(req, "cli-tag-1", 0);
    const char *tag = local_tag(req);
    CHECK(tag != NULL && strcmp(tag, "cli-tag-1") == 0, "local get after set");
    if (tpcall("SVC_A", req, 0, &req, &rlen, 0) == -1) {
        printf("TEST: tpcall SVC_A FAILED tperrno=%d\n", tperrno);
        failures++;
    } else {
        tag = local_tag(req);
        CHECK(tag != NULL && strcmp(tag, "cli-tag-1") == 0, "reply buffer carries the tag");
    }
    tpfree(req);

    /* a fresh buffer in the same client carries nothing */
    req = (char *)tpalloc("FML32", NULL, 512);
    tag = local_tag(req);
    CHECK(tag == NULL, "fresh buffer has no callinfo");
    if (tpcall("SVC_A", req, 0, &req, &rlen, 0) == -1) {
        printf("TEST: tpcall SVC_A (untagged) FAILED tperrno=%d\n", tperrno);
        failures++;
    }
    tpfree(req);

    /* overwrite: flags=0 overwrites on 12.2.2; FUPDATE accepted */
    req = (char *)tpalloc("FML32", NULL, 512);
    set_tag(req, "first", 0);
    set_tag(req, "second", 0);
    tag = local_tag(req);
    CHECK(tag != NULL && strcmp(tag, "second") == 0, "second set overwrites with flags=0");
    set_tag(req, "third", FUPDATE);
    tag = local_tag(req);
    CHECK(tag != NULL && strcmp(tag, "third") == 0, "FUPDATE overwrites");

    /* tpforward carries the tag */
    set_tag(req, "fwd-tag", FUPDATE);
    if (tpcall("SVC_FWD", req, 0, &req, &rlen, 0) == -1) {
        printf("TEST: tpcall SVC_FWD FAILED tperrno=%d\n", tperrno);
        failures++;
    }
    tpfree(req);

    tpterm();
    printf("TEST: client done failures=%d\n", failures);
    return failures == 0 ? 0 : 1;
}
