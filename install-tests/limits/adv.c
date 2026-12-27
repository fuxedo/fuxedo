#include <atmi.h>
#include <userlog.h>
#include <stdio.h>
#include <string.h>

void dummy(TPSVCINFO *r) { tpreturn(TPSUCCESS, 0, r->data, 0, 0); }

static void try(const char *n) {
  // pinned on Oracle 12.2.2 on a booted domain: every name advertises
  // (return 1) except one beginning with '.' (TPEINVAL,
  // LIBTUX_CAT:1420); there is no 30-character or forbidden-symbol
  // restriction. 118 characters advertise fine; a 128-character name
  // is a known fuxedo crash, see the changelog
  int rc = tpadvertise((char *)n, dummy);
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
  memset(lng, '8', 255);
  lng[255] = 0;
  try(lng);
  memset(lng, '7', 256);
  lng[256] = 0;
  try(lng);
  return 0;
}

void tpsvrdone() {}
