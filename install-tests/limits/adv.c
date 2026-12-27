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
  // long names: 118 advertises fine on 12.2.2 and fuxedo; 127 is the
  // longest name that fits the 128-byte service table field; 128 is
  // refused with TPEINVAL (verified against 12.2.2 in CI)
  static char lng[129];
  memset(lng, '7', 118);
  lng[118] = 0;
  try(lng);
  memset(lng, '8', 127);
  lng[127] = 0;
  try(lng);
  memset(lng, '9', 128);
  lng[128] = 0;
  try(lng);
  return 0;
}

void tpsvrdone() {}
