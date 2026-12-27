// The tperrno/tpurcode preservation matrix, pinned against the
// platform libraries (12.2.2 and 22.1 agree on every case here):
// which calls clobber a latched failure and which leave it alone.
// This is the pattern customer code relies on when it copies tperrno
// to a variable right after a failing call.
#include <catch.hpp>

#include <atmi.h>
#include <fml32.h>

#include <cstring>

// FML failures latch Ferror, not tperrno
TEST_CASE("FML errors leave tperrno alone", "[errno]") {
  REQUIRE(tperrno == 0);
  FBFR32 *b = Falloc32(10, 1024);
  REQUIRE(b != nullptr);
  FLDID32 bad = Fmkfldid32(99, 1);
  REQUIRE(Fadd32(b, bad, (char *)"x", 2) == -1);
  // Fmkfldid32 rejects the bad type up front: the add fails on the
  // BADFLDID, not on a type check (pinned on 12.2.2/22.1)
  REQUIRE(Ferror32 == FBADFLD);
  REQUIRE(tperrno == 0);
  FLDID32 ok = Fmkfldid32(FLD_STRING, 105);
  REQUIRE(Fadd32(b, ok, (char *)"hi", 3) == 1);
  REQUIRE(tperrno == 0);
  Ffree32(b);
}

// the failure code of a call without a session, and which client
// calls clobber a latched failure
TEST_CASE("tperrno preservation across client calls", "[errno]") {
  char *buf = tpalloc((char *)"FML32", nullptr, 1024);
  REQUIRE(buf != nullptr);

  // pinned on 12.2.2/22.1: argument validation runs before the
  // session check, so a null olen answers TPEINVAL even without
  // tpinit(); a well-formed call without a session fails with the
  // context error - TPESYSTEM without a bulletin board, TPENOENT when
  // a configuration is loaded and the service genuinely is missing
  REQUIRE(tpcall((char *)"NOSVC", buf, 0, &buf, nullptr, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  long rlen = 1024;
  REQUIRE(tpcall((char *)"NOSVC", buf, 0, &buf, &rlen, 0) == -1);
  const int latched = tperrno;
  REQUIRE((latched == TPESYSTEM || latched == TPENOENT));

  // survives: a successful tpalloc
  char *nb = tpalloc((char *)"FML32", nullptr, 512);
  REQUIRE(nb != nullptr);
  REQUIRE(tperrno == latched);

  // survives: FML success and FML failure alike
  FLDID32 fid = Fmkfldid32(FLD_STRING, 105);
  REQUIRE(Fadd32(reinterpret_cast<FBFR32 *>(buf), fid, (char *)"hi", 3) == 1);
  REQUIRE(tperrno == latched);
  FLDID32 bad = Fmkfldid32(99, 1);
  REQUIRE(Fadd32(reinterpret_cast<FBFR32 *>(buf), bad, (char *)"x", 2) == -1);
  REQUIRE(Ferror32 == FBADFLD);
  REQUIRE(tperrno == latched);

  // clobbers: tpfree clears the latch (pinned on 12.2.2/22.1)
  tperrno = latched;
  tpfree(nb);
  REQUIRE(tperrno == 0);

  // a failing tpalloc reports its own error
  REQUIRE(tpalloc((char *)"BOGUS", nullptr, 512) == nullptr);
  REQUIRE(tperrno == TPENOENT);

  // clobbers: tprealloc success clears
  tperrno = latched;
  nb = tpalloc((char *)"FML32", nullptr, 512);
  REQUIRE(nb != nullptr);
  nb = tprealloc(nb, 2048);
  REQUIRE(nb != nullptr);
  REQUIRE(tperrno == 0);
  tpfree(nb);

  // clobbers: tptypes clears
  tperrno = latched;
  char ty[16] = {}, sy[16] = {};
  REQUIRE(tptypes(buf, ty, sy) > 0);
  REQUIRE(std::strcmp(ty, "FML32") == 0);
  REQUIRE(tperrno == 0);

  // clobbers: a successful tpexport clears
  tperrno = latched;
  char wire[8192];
  long olen = sizeof wire;
  REQUIRE(tpexport(buf, 0, wire, &olen, 0) == 1);
  REQUIRE(tperrno == 0);

  // a malformed binary import answers TPESYSTEM on both generations
  tperrno = latched;
  char garbage[64] = {0};
  char *ob = buf;
  long ilen = 0;
  REQUIRE(tpimport(garbage, 64, &ob, &ilen, 0) == -1);
  REQUIRE(tperrno == TPESYSTEM);

  // tpterm answers 1 and leaves the latch alone
  tperrno = latched;
  REQUIRE(tpterm() == 1);
  REQUIRE(tperrno == latched);

  // the latch is still the context error, not stale state
  rlen = 1024;
  REQUIRE(tpcall((char *)"NOSVC", buf, 0, &buf, &rlen, 0) == -1);
  REQUIRE(tperrno == latched);

  tpfree(buf);
}

// without a call there is no application return code to preserve
TEST_CASE("tpurcode stays 0 without a service call", "[errno]") {
  char *buf = tpalloc((char *)"FML32", nullptr, 512);
  REQUIRE(buf != nullptr);
  REQUIRE(tpurcode == 0);
  long rlen = 512;
  REQUIRE(tpcall((char *)"NOSVC", buf, 0, &buf, &rlen, 0) == -1);
  REQUIRE(tpurcode == 0);
  tpfree(buf);
  REQUIRE(tpurcode == 0);
}
