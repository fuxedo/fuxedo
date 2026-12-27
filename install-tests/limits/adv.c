#include <atmi.h>
#include <userlog.h>
#include <stdio.h>
#include <string.h>

static char longname[256];

void svc(TPSVCINFO *r) {
  // pinned on 12.2.2: TPSVCINFO.name silently truncates to
  // XATMI_SERVICE_NAME_LENGTH-1 characters + NUL, while a tpcall
  // with the full advertised name dispatches fine
  userlog(":TEST: CALLED name_len=%zu", strlen(r->name));
  tpreturn(TPSUCCESS, 0, r->data, 0, 0);
}

static void try(const char *n) {
  // pinned on Oracle 12.2.2 on a booted domain: every name advertises
  // (return 1) except one beginning with '.' (TPEINVAL,
  // LIBTUX_CAT:1420); there is no 30-character or forbidden-symbol
  // restriction. 118 characters advertise fine; a 128-character name
  // is a known fuxedo crash, see the changelog
  int rc = tpadvertise((char *)n, svc);
  userlog(":TEST: ADV rc=%d len=%zu name=[%s]", rc, strlen(n), n);
}

int tpsvrinit(int argc, char **argv) {
  (void)argc;
  (void)argv;
  try("OKSVC");
  try("A,B");
  try("A@B");
  try("A/B");
  try(".DOT");
  try("A B");
  try("A-B");
  try("A_B");
  try("AB.");
  try("1234567890123456789012345678901");
  try("12345678901234567890123456789012");
  try("123456789012345678901234567890123");
  // long names, verified against 12.2.2 on a booted domain: 128
  // advertises fine (the 128-byte XATMI_SERVICE_NAME_LENGTH is the
  // API struct size, not the service table limit), 255 advertises
  // fine on both, 256 exceeds the fuxedo table and is refused with
  // TPEINVAL (12.2.2 accepts even 300+; the tail is unpinned)
  static char lng[257];
  memset(lng, '9', 128);
  lng[128] = 0;
  try(lng);
  // a 255-character name advertises (with the truncating service, so
  // client.c can pin the dispatch) and dispatches; the caller calls
  // it by the full name. keep exactly one >127-char name per server:
  // a second one answers -1 on 12.2.2 once the table carries a full
  // advertisement set (verified on a booted domain), an Oracle-side
  // quirk at the far edge
  memset(lng, '8', 255);
  lng[255] = 0;
  userlog(":TEST: ADV rc=%d len=255 name=[255-of-8]",
          tpadvertise(lng, svc));
  memset(lng, '7', 256);
  lng[256] = 0;
  try(lng);
  return 0;
}

void tpsvrdone() {}
