#include <atmi.h>
#include <fml32.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

void TOUPPER(TPSVCINFO *service) {
    char *reply = tpalloc("STRING", NULL, service->len + 1);
    long i;
    if (reply == NULL) {
        tpreturn(TPFAIL, 0, NULL, 0, 0);
    }
    for (i = 0; i < service->len; i++) {
        reply[i] = (char)toupper((unsigned char)service->data[i]);
    }
    tpreturn(TPSUCCESS, 0, reply, service->len, 0);
}

void INQUIRY(TPSVCINFO *service) {
    FBFR32 *input = (FBFR32 *)service->data;
    FBFR32 *reply = (FBFR32 *)tpalloc("FML32", NULL, 8192);
    long account = 0;
    double amount = 0;
    short active = 0;
    FLDLEN32 length;
    char *value;
    if (reply == NULL) {
        tpreturn(TPFAIL, 0, NULL, 0, 0);
    }
    length = sizeof(account);
    Fget32(input, Fldid32("ACCOUNT_ID"), 0, (char *)&account, &length);
    length = sizeof(amount);
    Fget32(input, Fldid32("AMOUNT"), 0, (char *)&amount, &length);
    length = sizeof(active);
    Fget32(input, Fldid32("ACTIVE"), 0, (char *)&active, &length);
    Fadd32(reply, Fldid32("ACCOUNT_ID"), (char *)&account, 0);
    Fadd32(reply, Fldid32("AMOUNT"), (char *)&amount, 0);
    Fadd32(reply, Fldid32("ACTIVE"), (char *)&active, 0);
    value = Ffind32(input, Fldid32("BANK_NAME"), 0, &length);
    if (value != NULL) {
        Fadd32(reply, Fldid32("BANK_NAME"), value, length);
    }
    value = Ffind32(input, Fldid32("DATA"), 0, &length);
    if (value != NULL) {
        Fadd32(reply, Fldid32("DATA"), value, length);
    }
    value = Ffind32(input, Fldid32("AUDIT"), 0, &length);
    if (value != NULL) {
        Fadd32(reply, Fldid32("AUDIT"), value, length);
    }
    value = "100.00";
    Fadd32(reply, Fldid32("SBALANCE"), value, (FLDLEN32)(strlen(value) + 1));
    value = "200.00";
    Fadd32(reply, Fldid32("SBALANCE"), value, (FLDLEN32)(strlen(value) + 1));
    tpreturn(TPSUCCESS, 0, (char *)reply, 0, 0);
}

void TXCHECK(TPSVCINFO *service) {
    (void)service;
    FBFR32 *reply = (FBFR32 *)tpalloc("FML32", NULL, 1024);
    long level = tpgetlev();
    Fadd32(reply, Fldid32("TXLEVEL"), (char *)&level, 0);
    tpreturn(TPSUCCESS, 7 + level, (char *)reply, 0, 0);
}

void FAIL(TPSVCINFO *service) {
    (void)service;
    FBFR32 *reply = (FBFR32 *)tpalloc("FML32", NULL, 1024);
    char *code = "2003";
    char *message = "rejected";
    Fadd32(reply, Fldid32("RESP_CODE"), code, (FLDLEN32)(strlen(code) + 1));
    Fadd32(reply, Fldid32("RESP_MSG"), message, (FLDLEN32)(strlen(message) + 1));
    tpreturn(TPFAIL, 42, (char *)reply, 0, 0);
}
