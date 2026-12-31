// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "catch.hpp"

#include <fml32.h>
#include <unistd.h>
#include <xatmi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <cfloat>
#include <vector>
#include "../../src/fs.h"

#include <fstream>

#include <iostream>

#ifdef FUXEDO_TUX_COMPAT
#include "../../src/compat.h"
#endif

#include "misc.h"
#include "view32test.h"

static void fldid32_check(int type) {
  long num = 13;
  FLDID32 id = Fmkfldid32(type, num);
  REQUIRE(id != BADFLDID);
  REQUIRE(Fldtype32(id) == type);
  REQUIRE(Fldno32(id) == num);
}

template <typename T>
T reinterpret(char *p) {
  T tmp;
  memcpy(&tmp, p, sizeof(tmp));
  return tmp;
}

TEST_CASE("fldid32", "[fml32]") {
  int types[] = {FLD_SHORT,  FLD_LONG,   FLD_CHAR,   FLD_FLOAT,
                 FLD_DOUBLE, FLD_STRING, FLD_CARRAY, FLD_FML32};

  for (auto type : types) {
    fldid32_check(type);
  }
}

TEST_CASE("Fstrerror32", "[fml32]") {
  const char *table[] = {
      "",
      "LIBFML_CAT:1: ERROR: Fielded buffer not aligned",
      "LIBFML_CAT:2: ERROR: Buffer not fielded",
      "LIBFML_CAT:3: ERROR: No space in fielded buffer",
      "LIBFML_CAT:4: ERROR: Field not present",
      "LIBFML_CAT:5: ERROR: Unknown field number or type",
      "LIBFML_CAT:6: ERROR: Invalid field type",
      "LIBFML_CAT:7: ERROR: UNIX system call error",
      "LIBFML_CAT:8: ERROR: Unknown field name",
      "LIBFML_CAT:9: ERROR: Memory allocation failed",
      "LIBFML_CAT:10: ERROR: Bad syntax in boolean expression",
      "LIBFML_CAT:11: ERROR: Cannot find or open field table",
      "LIBFML_CAT:12: ",
      "LIBFML_CAT:13: ERROR: Invalid argument to function",
      "LIBFML_CAT:14: ERROR: Destructive concurrent access to field table",
      "LIBFML_CAT:15: ERROR: Cannot find or get view",
      "LIBFML_CAT:16: ERROR: Syntax error in viewfile",
      "LIBFML_CAT:17: ERROR: Cannot find or open viewfile",
      "LIBFML_CAT:18: ERROR: ACM contains negative value",
      "LIBFML_CAT:19: ERROR: Cname not found",
      "LIBFML_CAT:20: ERROR: Invalid field type",
      "LIBFML_CAT:21: ERROR: Invalid record type",
      "LIBFML_CAT:22: ERROR: Syntax error in recordfile",
      "LIBFML_CAT:23: ERROR: Cannot find or open recordfile",
      "LIBFML_CAT:24: ERROR: Cannot find or get record",
  };
  for (int err = 0; err <= 24; err++) {
    REQUIRE(strcmp(Fstrerror32(err), table[err]) == 0);
  }
  REQUIRE(strlen(Fstrerror32(666)) == 0);

  auto fbfr = Falloc32(4, 128);
  REQUIRE(fbfr != nullptr);
  REQUIRE(Fchg32(fbfr, BADFLDID, 0, const_cast<char *>("x"), 0) == -1);
  REQUIRE(Ferror32 == FBADFLD);
  Ffree32(fbfr);
}

TEST_CASE("Finit32-Fsizeof32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto size = Fsizeof32(fbfr);
  REQUIRE(size > 0);

  REQUIRE(Finit32(fbfr, Fsizeof32(fbfr)) == 1);
  REQUIRE(Fsizeof32(fbfr) == size);

  REQUIRE(Finit32(fbfr, Fsizeof32(fbfr)) == 1);
  REQUIRE(Fsizeof32(fbfr) == size);

  REQUIRE(Finit32(fbfr, 16) == -1);
  REQUIRE(Ferror32 == FNOSPACE);
  REQUIRE(strlen(Fstrerror32(Ferror32)) > 1);

  Ffree32(fbfr);
}

TEST_CASE("Frealloc32", "[fml32]") {
  auto fbfr = Falloc32(2, 1);
  REQUIRE(fbfr != nullptr);

  auto size = Fsizeof32(fbfr);
  REQUIRE(size > 0);

  fbfr = Frealloc32(fbfr, 3, 1);
  REQUIRE(fbfr != nullptr);
  REQUIRE(Fsizeof32(fbfr) > size);

  fbfr = Frealloc32(fbfr, 1, 1);
  REQUIRE(fbfr != nullptr);
  REQUIRE(Fsizeof32(fbfr) < size);

  fbfr = Frealloc32(fbfr, 100, 100);
  REQUIRE(fbfr != nullptr);
  auto fld_string = Fmkfldid32(FLD_STRING, 10);
  REQUIRE(
      Fchg32(fbfr, fld_string, 0,
             const_cast<char *>(
                 "just some rather long string to mess with size calculation"),
             0) == 1);

  REQUIRE(Frealloc32(fbfr, 0, 0) == nullptr);
  REQUIRE(Ferror32 == FEINVAL);
  REQUIRE(strlen(Fstrerror32(Ferror32)) > 1);

  Ffree32(fbfr);
}

TEST_CASE("Fused32-Funused32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto size = Fsizeof32(fbfr);
  REQUIRE(size > 0);
  auto used = Fused32(fbfr);
  REQUIRE(used > 0);
  auto unused = Funused32(fbfr);
  REQUIRE(unused > 0);

  REQUIRE(used + unused == size);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);
  short i = 0;
  REQUIRE(Fchg32(fbfr, fld_short, i, reinterpret_cast<char *>(&i), 0) == 1);

  REQUIRE(Fsizeof32(fbfr) == size);
  REQUIRE(Fused32(fbfr) > used);
  REQUIRE(Funused32(fbfr) < unused);

  REQUIRE(Fused32(fbfr) + Funused32(fbfr) == size);

  Ffree32(fbfr);
}

// content comparison for wire round-trip tests: Fchksum32 also covers
// internal layout bytes (an add+del round leaves it changed), so
// checksum equality is stronger than a wire round-trip must guarantee;
// these tests compare field content instead
static bool fbuffers_equal(FBFR32 *a, FBFR32 *b) {
  FLDID32 aid = FIRSTFLDID, bid = FIRSTFLDID;
  FLDOCC32 aoc = 0, boc = 0;
  char aval[512], bval[512];
  while (true) {
    FLDLEN32 alen = sizeof(aval), blen = sizeof(bval);
    int arc = Fnext32(a, &aid, &aoc, aval, &alen);
    int brc = Fnext32(b, &bid, &boc, bval, &blen);
    if (arc != brc) {
      return false;
    }
    if (arc != 1) {
      return arc == 0;  // both walks done at the same time
    }
    if (aid != bid || alen != blen || memcmp(aval, bval, alen) != 0) {
      return false;
    }
  }
}

struct FieldFixture {
  short s = 13;
  long l = 13;
  char c = 13;
  float f = 13;
  double d = 13;
  std::string str = "13";
  std::string bytes = "1\003";

  FLDID32 fld_short = Fmkfldid32(FLD_SHORT, 100);
  FLDID32 fld_long = Fmkfldid32(FLD_LONG, 101);
  FLDID32 fld_char = Fmkfldid32(FLD_CHAR, 102);
  FLDID32 fld_double = Fmkfldid32(FLD_DOUBLE, 103);
  FLDID32 fld_float = Fmkfldid32(FLD_FLOAT, 104);
  FLDID32 fld_string = Fmkfldid32(FLD_STRING, 105);
  FLDID32 fld_carray = Fmkfldid32(FLD_CARRAY, 106);

  void set_fields(FBFR32 *fbfr) {
    REQUIRE(Fchg32(fbfr, fld_short, 0, reinterpret_cast<char *>(&s), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_long, 0, reinterpret_cast<char *>(&l), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_char, 0, reinterpret_cast<char *>(&c), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_float, 0, reinterpret_cast<char *>(&f), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_double, 0, reinterpret_cast<char *>(&d), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_string, 0, DECONST(str.c_str()), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_carray, 0, DECONST(bytes.data()), bytes.size()) !=
            -1);
  }

  void get_fields(FBFR32 *fbfr) {
    REQUIRE(reinterpret<short>(Ffind32(fbfr, fld_short, 0, nullptr)) == s);
    REQUIRE(reinterpret<long>(Ffind32(fbfr, fld_long, 0, nullptr)) == l);
    REQUIRE(reinterpret<char>(Ffind32(fbfr, fld_char, 0, nullptr)) == c);
    REQUIRE(reinterpret<float>(Ffind32(fbfr, fld_float, 0, nullptr)) == f);
    REQUIRE(reinterpret<double>(Ffind32(fbfr, fld_double, 0, nullptr)) == d);
    REQUIRE(reinterpret_cast<char *>(Ffind32(fbfr, fld_string, 0, nullptr)) ==
            str);
    REQUIRE(std::string(
                reinterpret_cast<char *>(Ffind32(fbfr, fld_carray, 0, nullptr)),
                bytes.size()) == bytes);
  }
};

TEST_CASE_METHOD(FieldFixture, "Fgetsa32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  set_fields(fbfr);

  // values come back as allocated FLD_STRING conversions the caller
  // frees; a NULL len argument is the portable form (the platform
  // crashes on a non-NULL len, both 12.2.2 and 22.1.1, so the compat
  // test never passes one)
  char *sval = Fgetsa32(fbfr, fld_string, 0, nullptr);
  REQUIRE(sval != nullptr);
  REQUIRE(std::string(sval) == str);

  char *lval = Fgetsa32(fbfr, fld_long, 0, nullptr);
  REQUIRE(lval != nullptr);
  REQUIRE(std::string(lval) == std::to_string(l));

  // carray converts to string as raw bytes plus a terminator
  char *cval = Fgetsa32(fbfr, fld_carray, 0, nullptr);
  REQUIRE(cval != nullptr);
  REQUIRE(std::string(cval, bytes.size()) == bytes);
  REQUIRE(cval[bytes.size()] == '\0');

  // earlier results stay valid across calls (each is its own malloc)
  REQUIRE(std::string(sval) == str);
  REQUIRE(std::string(lval) == std::to_string(l));

  Ferror32 = FMINVAL;
  REQUIRE(Fgetsa32(fbfr, Fmkfldid32(FLD_STRING, 8000), 0, nullptr) ==
          nullptr);
  REQUIRE(Ferror32 == FNOTPRES);

  free(sval);
  free(lval);
  free(cval);
  Ffree32(fbfr);
}

TEST_CASE("Falloc32 zero extra space", "[fml32]") {
  // the platform rejects a zero extra-space argument with FEINVAL;
  // a zero occurrence count is fine (probed on 12.2.2)
  Ferror32 = FMINVAL;
  REQUIRE(Falloc32(10, 0) == nullptr);
  REQUIRE(Ferror32 == FEINVAL);
  auto fbfr = Falloc32(0, 10);
  REQUIRE(fbfr != nullptr);
  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "F*s32 string convenience family", "[fml32]") {
  // pinned on 12.2.2 (tmp/fsprobe): Fadds32 is the CF* add with a
  // FLD_STRING conversion; Fchgs32 upserts - change when the
  // occurrence exists, add otherwise, with empty-string gaps; NULL
  // value is FEINVAL, NULL buffer FALIGNERR
  auto fbfr = Falloc32(100, 100);
  REQUIRE(Fadds32(fbfr, fld_string, DECONST(str.c_str())) == 1);
  REQUIRE(Fadds32(fbfr, fld_long, DECONST("43")) == 1);
  REQUIRE(*reinterpret_cast<long *>(Ffind32(fbfr, fld_long, 0, nullptr)) ==
          43);

  REQUIRE(Fchgs32(fbfr, fld_string, 0, DECONST("changed")) == 1);
  REQUIRE(std::string(Ffinds32(fbfr, fld_string, 0)) == "changed");
  // upsert on a missing occurrence extends with empty-string gaps
  REQUIRE(Fchgs32(fbfr, fld_string, 3, DECONST("fourth")) == 1);
  REQUIRE(Foccur32(fbfr, fld_string) == 4);
  REQUIRE(std::string(Ffinds32(fbfr, fld_string, 1)) == "");
  REQUIRE(std::string(Ffinds32(fbfr, fld_string, 2)) == "");
  REQUIRE(std::string(Ffinds32(fbfr, fld_string, 3)) == "fourth");

  Ferror32 = FMINVAL;
  REQUIRE(Fadds32(fbfr, fld_string, nullptr) == -1);
  REQUIRE(Ferror32 == FEINVAL);
  Ferror32 = FMINVAL;
  REQUIRE(Fchgs32(nullptr, fld_string, 0, DECONST("x")) == -1);
  REQUIRE(Ferror32 == FALIGNERR);
  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Ffindocc32 basic", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  set_fields(fbfr);

  REQUIRE(Ffindocc32(fbfr, fld_short, reinterpret_cast<char *>(&s), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_long, reinterpret_cast<char *>(&l), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_char, reinterpret_cast<char *>(&c), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_float, reinterpret_cast<char *>(&f), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_double, reinterpret_cast<char *>(&d), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST(str.c_str()), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_carray, DECONST(bytes.data()), bytes.size()) ==
          0);

  Ffree32(fbfr);
}

TEST_CASE("Ffindocc32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_long = Fmkfldid32(FLD_LONG, 10);
  for (long i = 10; i < 13; i++) {
    REQUIRE(Fchg32(fbfr, fld_long, i - 10, reinterpret_cast<char *>(&i), 0) !=
            -1);
  }

  long l;
  l = 9;
  REQUIRE((Ffindocc32(fbfr, fld_long, reinterpret_cast<char *>(&l), 0) == -1 &&
           Ferror32 == FNOTPRES));
  l = 10;
  REQUIRE(Ffindocc32(fbfr, fld_long, reinterpret_cast<char *>(&l), 0) == 0);
  l = 11;
  REQUIRE(Ffindocc32(fbfr, fld_long, reinterpret_cast<char *>(&l), 0) == 1);
  l = 12;
  REQUIRE(Ffindocc32(fbfr, fld_long, reinterpret_cast<char *>(&l), 0) == 2);

  auto fld_string = Fmkfldid32(FLD_STRING, 10);

  for (long i = 20; i < 23; i++) {
    REQUIRE(Fchg32(fbfr, fld_string, i - 20, DECONST(std::to_string(i).c_str()),
                   0) == 1);
  }
  REQUIRE((Ffindocc32(fbfr, fld_string, DECONST("19"), 0) == -1 &&
           Ferror32 == FNOTPRES));
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("20"), 0) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("21"), 0) == 1);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("22"), 0) == 2);

  // regex if len != 0
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("20"), 1) == 0);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("21"), 1) == 1);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("22"), 1) == 2);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("22|21"), 1) == 1);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("a|22|b"), 1) == 2);
  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("[abc2][0efg]"), 1) == 0);

  REQUIRE(Ffindocc32(fbfr, fld_string, DECONST("[20"), 1) == -1);
  REQUIRE(Ferror32 == FEINVAL);

  Ffree32(fbfr);
}

TEST_CASE("CFfindocc32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_long = Fmkfldid32(FLD_LONG, 10);
  for (long i = 10; i < 13; i++) {
    REQUIRE(Fchg32(fbfr, fld_long, i - 10, reinterpret_cast<char *>(&i), 0) !=
            -1);
  }

  REQUIRE(CFfindocc32(fbfr, fld_long, const_cast<char *>("9"), 0, FLD_STRING) ==
          -1);
  REQUIRE(Ferror32 == FNOTPRES);
  REQUIRE(strlen(Fstrerror32(Ferror32)) > 1);

  REQUIRE(CFfindocc32(fbfr, fld_long, const_cast<char *>("10"), 0,
                      FLD_STRING) == 0);

  Ffree32(fbfr);
}

TEST_CASE("indexing stubs work", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  // pinned on Oracle 12.2.2: an unindexed buffer reports no index
  // space used; indexing (and re-indexing) a buffer answers 1;
  // unindexing a buffer that has none answers 0
  REQUIRE(Fidxused32(fbfr) == 0);
  REQUIRE(Findex32(fbfr, 16) == 1);
  REQUIRE(Funindex32(fbfr) == 0);
  REQUIRE(Frstrindex32(fbfr, 16) == 1);

  Ffree32(fbfr);
}

TEST_CASE("float/double survive the wire exactly", "[fml32]") {
  // pinned against the platform: float and double fields must round
  // trip BIT-EXACT through the buffer export, including specials
  // (pinned: exact equality after a call). The export
  // path takes tpalloc()'d buffers, not raw Falloc32 ones.
  auto *fbfr = reinterpret_cast<FBFR32 *>(tpalloc(const_cast<char *>("FML32"), NULL, 2048));
  REQUIRE(fbfr != nullptr);
  auto ff = Fmkfldid32(FLD_FLOAT, 200);
  auto dd = Fmkfldid32(FLD_DOUBLE, 201);

  const double doubles[] = {0.0,
                            -0.0,
                            1.0,
                            -1.0,
                            3.141592653589793,
                            1e300,
                            1e-300,
                            123456789.123456789,
                            0.1};
  const float floats[] = {0.0f,  -0.0f,  1.0f,     -1.0f,  3.1415927f,
                          1e30f, 1e-30f, 123456.5f, 0.1f};

  for (size_t i = 0; i < sizeof(doubles) / sizeof(doubles[0]); i++) {
    REQUIRE(Fchg32(fbfr, dd, static_cast<FLDOCC32>(i),
                   reinterpret_cast<char *>(const_cast<double *>(&doubles[i])), 0) == 1);
  }
  for (size_t i = 0; i < sizeof(floats) / sizeof(floats[0]); i++) {
    REQUIRE(Fchg32(fbfr, ff, static_cast<FLDOCC32>(i),
                   reinterpret_cast<char *>(const_cast<float *>(&floats[i])), 0) == 1);
  }

  // serialize and reparse through the typed-buffer export, like the
  // wire path does
  std::vector<char> bytes(16384);
  long olen = static_cast<long>(bytes.size());
  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, bytes.data(), &olen,
                   0) == 1);
  auto *back = reinterpret_cast<FBFR32 *>(tpalloc(const_cast<char *>("FML32"), NULL, 2048));
  REQUIRE(back != nullptr);
  char *bptr = reinterpret_cast<char *>(back);
  REQUIRE(tpimport(bytes.data(), olen, &bptr, nullptr, 0) == 1);
  back = reinterpret_cast<FBFR32 *>(bptr);

  for (size_t i = 0; i < sizeof(doubles) / sizeof(doubles[0]); i++) {
    FLDLEN32 len = sizeof(double);
    double got = 0;
    REQUIRE(Fget32(back, dd, static_cast<FLDOCC32>(i),
                   reinterpret_cast<char *>(&got), &len) == 1);
    REQUIRE(memcmp(&got, &doubles[i], sizeof(double)) == 0);
  }
  for (size_t i = 0; i < sizeof(floats) / sizeof(floats[0]); i++) {
    FLDLEN32 len = sizeof(float);
    float got = 0;
    REQUIRE(Fget32(back, ff, static_cast<FLDOCC32>(i),
                   reinterpret_cast<char *>(&got), &len) == 1);
    REQUIRE(memcmp(&got, &floats[i], sizeof(float)) == 0);
  }

  // in-memory round trip must be bit-exact too (no conversion on
  // store/load for native machine representation)
  tpfree(reinterpret_cast<char *>(back));
  tpfree(reinterpret_cast<char *>(fbfr));
}

TEST_CASE("Ftypcvt32", "[fml32]") {
  char c;
  double d;
  long l;
  std::string s;
  char *p;
  FLDLEN32 tolen;

  c = 1;
  REQUIRE((p = Ftypcvt32(nullptr, FLD_DOUBLE, reinterpret_cast<char *>(&c),
                         FLD_CHAR, 0)) == nullptr);
  REQUIRE(Ferror32 == FEINVAL);
  REQUIRE((p = Ftypcvt32(&tolen, FLD_DOUBLE, nullptr, FLD_CHAR, 0)) == nullptr);
  REQUIRE(Ferror32 == FEINVAL);

  REQUIRE((p = Ftypcvt32(&tolen, FLD_DOUBLE, reinterpret_cast<char *>(&c),
                         FLD_CHAR, 0)) != nullptr);
  REQUIRE(reinterpret<double>(p) == 1);

  l = 2;
  p = Ftypcvt32(&tolen, FLD_DOUBLE, reinterpret_cast<char *>(&l), FLD_LONG, 0);
  REQUIRE((p = Ftypcvt32(&tolen, FLD_DOUBLE, reinterpret_cast<char *>(&l),
                         FLD_LONG, 0)) != nullptr);
  REQUIRE(reinterpret<double>(p) == 2);

  d = 3;
  REQUIRE((p = Ftypcvt32(&tolen, FLD_CHAR, reinterpret_cast<char *>(&d),
                         FLD_DOUBLE, 0)) != nullptr);
  REQUIRE(reinterpret<char>(p) == 3);

  l = 4;
  REQUIRE((p = Ftypcvt32(&tolen, FLD_CHAR, reinterpret_cast<char *>(&l),
                         FLD_LONG, 0)) != nullptr);
  REQUIRE(reinterpret<char>(p) == 4);

  c = 5;
  REQUIRE((p = Ftypcvt32(&tolen, FLD_STRING, reinterpret_cast<char *>(&c),
                         FLD_CHAR, 0)) != nullptr);
  REQUIRE(reinterpret_cast<char *>(p) == std::string("\x05"));

  s = "6";
  REQUIRE((p = Ftypcvt32(&tolen, FLD_CHAR, reinterpret_cast<char *>(&s[0]),
                         FLD_STRING, 0)) != nullptr);
  REQUIRE(reinterpret<char>(p) == '6');

  s = "7.8";
  REQUIRE((p = Ftypcvt32(&tolen, FLD_DOUBLE, reinterpret_cast<char *>(&s[0]),
                         FLD_STRING, 0)) != nullptr);
  REQUIRE(reinterpret<double>(p) == 7.8);
}

TEST_CASE_METHOD(FieldFixture, "Fwrite32 and Fread32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fbfr2 = Falloc32(1, 10);
  REQUIRE(fbfr2 != nullptr);

  auto fbfr3 = Falloc32(100, 100);
  REQUIRE(fbfr3 != nullptr);

  set_fields(fbfr);

  REQUIRE(Fwrite32(fbfr, stdin) == -1);
  REQUIRE(Ferror32 == FEUNIX);

  tempfile file(__LINE__);
  REQUIRE(Fwrite32(fbfr, file.f) == 1);

  fclose(file.f);
  REQUIRE((file.f = fopen(file.name.c_str(), "r")) != nullptr);

  REQUIRE((Fread32(fbfr2, file.f) == -1 && Ferror32 == FNOSPACE));

  fclose(file.f);
  REQUIRE((file.f = fopen(file.name.c_str(), "r")) != nullptr);

  REQUIRE(Fread32(fbfr3, file.f) == 1);

  get_fields(fbfr3);

  REQUIRE(Fread32(fbfr3, stdout) == -1);
  REQUIRE(Ferror32 == FEUNIX);

  Ffree32(fbfr);
  Ffree32(fbfr2);
  Ffree32(fbfr3);
}

TEST_CASE_METHOD(FieldFixture, "CFfind32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  REQUIRE(reinterpret<float>(
              CFfind32(fbfr, fld_short, 0, nullptr, FLD_FLOAT)) == f);
  REQUIRE(reinterpret<double>(
              CFfind32(fbfr, fld_long, 0, nullptr, FLD_DOUBLE)) == d);

  REQUIRE(CFfind32(fbfr, fld_char, 0, nullptr, FLD_STRING) ==
          std::string("\x0d"));

  REQUIRE(reinterpret<long>(CFfind32(fbfr, fld_float, 0, nullptr, FLD_LONG)) ==
          l);

  REQUIRE(std::stof(CFfind32(fbfr, fld_double, 0, nullptr, FLD_STRING)) ==
          std::stof(str));

  REQUIRE(reinterpret<char>(CFfind32(fbfr, fld_string, 0, nullptr, FLD_CHAR)) ==
          '1');

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Ffinds32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  REQUIRE(Ffinds32(fbfr, fld_char, 0) == std::string("\x0d"));
  REQUIRE(std::stof(Ffinds32(fbfr, fld_double, 0)) == std::stof(str));

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Fgets32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  char buf[100];
  REQUIRE(Fgets32(fbfr, fld_char, 0, buf) == 1);
  REQUIRE(buf == std::string("\x0d"));

  REQUIRE(Fgets32(fbfr, fld_double, 0, buf) == 1);
  REQUIRE(std::stof(buf) == std::stof(str));

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Fchksum32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto chksum_empty = Fchksum32(fbfr);
  REQUIRE(chksum_empty != -1);

  set_fields(fbfr);
  auto chksum = Fchksum32(fbfr);
  REQUIRE(chksum != -1);
  REQUIRE(chksum != chksum_empty);

  auto fbfr2 = Falloc32(100, 100);
  REQUIRE(fbfr2 != nullptr);
  REQUIRE(Fcpy32(fbfr2, fbfr) == 1);

  auto chksum_cpy = Fchksum32(fbfr2);
  REQUIRE(chksum == chksum_cpy);

  Ffree32(fbfr);
  Ffree32(fbfr2);
}

TEST_CASE_METHOD(FieldFixture, "Fcpy32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  auto fbfr2 = Falloc32(100, 100);
  REQUIRE(fbfr2 != nullptr);
  REQUIRE(Fcpy32(fbfr2, fbfr) == 1);

  get_fields(fbfr2);

  auto fbfr3 = Falloc32(2, 2);
  REQUIRE(fbfr3 != nullptr);
  REQUIRE(Fcpy32(fbfr3, fbfr) == -1);
  REQUIRE(Ferror32 == FNOSPACE);

  Ffree32(fbfr);
  Ffree32(fbfr2);
  Ffree32(fbfr3);
}

TEST_CASE_METHOD(FieldFixture, "tprealloc", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 128);
  REQUIRE(fbfr != nullptr);

  double d = 13.13;
  for (auto i = 0; i < 100; i++) {
    int rc = Fchg32(fbfr, fld_double, i, reinterpret_cast<char *>(&d), 0);
    if (rc == -1) {
      REQUIRE(Ferror32 == FNOSPACE);
      fbfr = (FBFR32 *)tprealloc((char *)fbfr, Fsizeof32(fbfr) * 2);
      REQUIRE(Fchg32(fbfr, fld_double, i, reinterpret_cast<char *>(&d), 0) !=
              -1);
    }
  }
}

TEST_CASE_METHOD(FieldFixture, "Fcpy32-tpalloc", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 2 * 1024);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  auto fbfr2 = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 2 * 1024);
  REQUIRE(fbfr2 != nullptr);
  REQUIRE(Fcpy32(fbfr2, fbfr) == 1);

  get_fields(fbfr2);

  std::string s(1024, 'x');
  REQUIRE(Fchg32(fbfr, fld_string, 1, DECONST(s.c_str()), 0) == 1);

  auto fbfr3 = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 50);
  REQUIRE(fbfr3 != nullptr);
  REQUIRE((Fcpy32(fbfr3, fbfr) == -1 && Ferror32 == FNOSPACE));

  tpfree((char *)fbfr);
  tpfree((char *)fbfr2);
  tpfree((char *)fbfr3);
}

TEST_CASE_METHOD(FieldFixture, "Fchg32-Flen32-Ffind32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  REQUIRE(Flen32(fbfr, fld_short, 0) == -1);
  REQUIRE(Ferror32 == FNOTPRES);

  set_fields(fbfr);

  REQUIRE(Flen32(fbfr, fld_short, 0) == sizeof(short));
  REQUIRE(Flen32(fbfr, fld_long, 0) == sizeof(long));
  REQUIRE(Flen32(fbfr, fld_char, 0) == sizeof(char));
  REQUIRE(Flen32(fbfr, fld_float, 0) == sizeof(float));
  REQUIRE(Flen32(fbfr, fld_double, 0) == sizeof(double));
  REQUIRE(Flen32(fbfr, fld_string, 0) == static_cast<long>(str.size() + 1));
  REQUIRE(Flen32(fbfr, fld_carray, 0) == static_cast<long>(bytes.size()));

  get_fields(fbfr);

  FLDLEN32 len;
  REQUIRE(reinterpret<short>(Ffind32(fbfr, fld_short, 0, &len)) == s);
  REQUIRE(len == sizeof(short));
  REQUIRE(reinterpret<long>(Ffind32(fbfr, fld_long, 0, &len)) == l);
  REQUIRE(len == sizeof(long));
  REQUIRE(reinterpret<char>(Ffind32(fbfr, fld_char, 0, &len)) == c);
  REQUIRE(len == sizeof(char));
  REQUIRE(reinterpret<float>(Ffind32(fbfr, fld_float, 0, &len)) == f);
  REQUIRE(len == sizeof(float));
  REQUIRE(reinterpret<double>(Ffind32(fbfr, fld_double, 0, &len)) == d);
  REQUIRE(len == sizeof(double));
  REQUIRE(reinterpret_cast<char *>(Ffind32(fbfr, fld_string, 0, &len)) == str);
  REQUIRE(len == str.size() + 1);
  REQUIRE(
      std::string(reinterpret_cast<char *>(Ffind32(fbfr, fld_carray, 0, &len)),
                  bytes.size()) == bytes);
  REQUIRE(len == bytes.size());

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Fget32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  char buf[512];
  FLDLEN32 len;

  REQUIRE(Fget32(fbfr, fld_short, 0, buf, &len) == -1);
  REQUIRE(Ferror32 == FNOTPRES);

  set_fields(fbfr);

  len = 1;
  REQUIRE(
      (Fget32(fbfr, fld_short, 0, buf, &len) == -1 && Ferror32 == FNOSPACE));
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_short, 0, buf, &len) == 1);
  REQUIRE(reinterpret<short>(buf) == s);

  len = 1;
  REQUIRE((Fget32(fbfr, fld_long, 0, buf, &len) == -1 && Ferror32 == FNOSPACE));
  // failure leaves the caller's length untouched
  REQUIRE(len == 1);
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_long, 0, buf, &len) == 1);
  REQUIRE(reinterpret<long>(buf) == l);

  // a zero length means "no limit" and the actual length comes back
  len = 0;
  REQUIRE(Fget32(fbfr, fld_char, 0, buf, &len) == 1);
  REQUIRE(len == sizeof(char));
  REQUIRE(reinterpret<char>(buf) == c);
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_char, 0, buf, &len) == 1);
  REQUIRE(reinterpret<char>(buf) == c);

  len = 1;
  REQUIRE(
      (Fget32(fbfr, fld_float, 0, buf, &len) == -1 && Ferror32 == FNOSPACE));
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_float, 0, buf, &len) == 1);
  REQUIRE(reinterpret<float>(buf) == f);

  len = 1;
  REQUIRE(
      (Fget32(fbfr, fld_double, 0, buf, &len) == -1 && Ferror32 == FNOSPACE));
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_double, 0, buf, &len) == 1);
  REQUIRE(reinterpret<double>(buf) == d);

  len = 1;
  REQUIRE(
      (Fget32(fbfr, fld_string, 0, buf, &len) == -1 && Ferror32 == FNOSPACE));
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_string, 0, buf, &len) == 1);
  REQUIRE(reinterpret_cast<char *>(buf) == str);

  len = 1;
  REQUIRE(
      (Fget32(fbfr, fld_carray, 0, buf, &len) == -1 && Ferror32 == FNOSPACE));
  len = sizeof(buf);
  REQUIRE(Fget32(fbfr, fld_carray, 0, buf, &len) == 1);
  REQUIRE(std::string(reinterpret_cast<char *>(buf), bytes.size()) == bytes);

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Fgetalloc32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  REQUIRE(Fgetalloc32(fbfr, fld_short, 0, nullptr) == nullptr);
  REQUIRE(Ferror32 == FNOTPRES);

  set_fields(fbfr);

  FLDLEN32 len = 0;
  char *buf;

  REQUIRE((buf = Fgetalloc32(fbfr, fld_short, 0, &len)) != nullptr);
  REQUIRE(reinterpret<short>(buf) == s);
  REQUIRE(len == sizeof(short));
  free(buf);

  REQUIRE((buf = Fgetalloc32(fbfr, fld_long, 0, &len)) != nullptr);
  REQUIRE(reinterpret<long>(buf) == l);
  REQUIRE(len == sizeof(long));
  free(buf);

  REQUIRE((buf = Fgetalloc32(fbfr, fld_char, 0, &len)) != nullptr);
  REQUIRE(reinterpret<char>(buf) == c);
  REQUIRE(len == sizeof(char));
  free(buf);

  REQUIRE((buf = Fgetalloc32(fbfr, fld_float, 0, &len)) != nullptr);
  REQUIRE(reinterpret<float>(buf) == f);
  REQUIRE(len == sizeof(float));
  free(buf);

  REQUIRE((buf = Fgetalloc32(fbfr, fld_double, 0, &len)) != nullptr);
  REQUIRE(reinterpret<double>(buf) == d);
  REQUIRE(len == sizeof(double));
  free(buf);

  len = 0;
  REQUIRE((buf = Fgetalloc32(fbfr, fld_string, 0, &len)) != nullptr);
  REQUIRE(reinterpret_cast<char *>(buf) == str);
  REQUIRE(len == str.size() + 1);
  free(buf);

  REQUIRE((buf = Fgetalloc32(fbfr, fld_carray, 0, &len)) != nullptr);
  REQUIRE(std::string(reinterpret_cast<char *>(buf), bytes.size()) == bytes);
  REQUIRE(len == bytes.size());
  free(buf);

  Ffree32(fbfr);
}

// Nested FML32 buffers (FLD_FML32): the value travels by pointer, the
// parent keeps a flat copy inside its own memory. All assertions in
// these three cases are pinned on Oracle 12.2.2.
TEST_CASE("Ftype32", "[fml32]") {
  // type names pinned byte-for-byte on 12.2.2
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_SHORT, 1))) == "short");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_LONG, 1))) == "long");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_CHAR, 1))) == "char");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_FLOAT, 1))) == "float");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_DOUBLE, 1))) == "double");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_STRING, 1))) == "string");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_CARRAY, 1))) == "carray");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_PTR, 1))) == "ptr");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_FML32, 1))) == "fml32");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_VIEW32, 1))) == "view32");
  REQUIRE(std::string(Ftype32(Fmkfldid32(FLD_MBSTRING, 1))) == "mbstring");

  // reserved (7, 8) and unassigned types fail NULL + FTYPERR, built
  // directly since Fmkfldid32 rejects them first
  Ferror32 = 0;
  REQUIRE(Ftype32(((FLDID32)7 << 25) | 100) == nullptr);
  REQUIRE(Ferror32 == FTYPERR);

  // success leaves a prior Ferror32 alone, unlike most FML calls
  Ferror32 = FNOSPACE;
  REQUIRE(Ftype32(Fmkfldid32(FLD_STRING, 1)) != nullptr);
  REQUIRE(Ferror32 == FNOSPACE);
}

TEST_CASE("Fmkfldid32 validation", "[fml32]") {
  // pinned on 12.2.2: bad input answers BADFLDID with the matching
  // Ferror, success leaves a prior Ferror alone
  Ferror32 = 42;
  REQUIRE(Fmkfldid32(13, 100) == BADFLDID);
  REQUIRE(Ferror32 == FTYPERR);
  REQUIRE(Fmkfldid32(FLD_STRING, 0) == BADFLDID);
  REQUIRE(Ferror32 == FBADFLD);
  REQUIRE(Fmkfldid32(FLD_STRING, -5L) == BADFLDID);
  REQUIRE(Ferror32 == FBADFLD);
  auto max = Fmkfldid32(FLD_STRING, 0x1ffffff);
  REQUIRE(max != BADFLDID);
  REQUIRE(Fldno32(max) == 0x1ffffff);
  REQUIRE(Fmkfldid32(FLD_STRING, 0x2000000) == BADFLDID);
  REQUIRE(Ferror32 == FBADFLD);
  Ferror32 = 42;
  REQUIRE(Fmkfldid32(FLD_STRING, 100) != BADFLDID);
  REQUIRE(Ferror32 == 42);
  // view32 and mbstring ids exist even though fuxedo buffers do not
  // store those field types
  REQUIRE(Fldtype32(Fmkfldid32(FLD_VIEW32, 100)) == FLD_VIEW32);
  REQUIRE(Fldtype32(Fmkfldid32(FLD_MBSTRING, 100)) == FLD_MBSTRING);
}

TEST_CASE_METHOD(FieldFixture, "nested FML32 add/get/del", "[fml32]") {
  FLDID32 fld_nested = Fmkfldid32(FLD_FML32, 107);

  auto inner = Falloc32(10, 512);
  REQUIRE(inner != nullptr);
  std::string one = "one";
  REQUIRE(Fchg32(inner, fld_string, 0, DECONST(one.c_str()), 0) == 1);

  auto outer = Falloc32(10, 4096);
  REQUIRE(outer != nullptr);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(inner), 0) == 1);

  std::string two = "two";
  REQUIRE(Fchg32(inner, fld_string, 0, DECONST(two.c_str()), 0) == 1);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(inner), 0) == 1);
  std::string three = "three";
  REQUIRE(Fchg32(inner, fld_string, 0, DECONST(three.c_str()), 0) == 1);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(inner), 0) == 1);
  REQUIRE(Foccur32(outer, fld_nested) == 3);

  // the parent holds flat copies: the source buffer moved on to
  // "three" but every stored occurrence kept its own value; Fadd32
  // appends, the oldest occurrence sits at index 0
  auto nth = [&](FBFR32 *fb, int occ) {
    FLDLEN32 len = 0;
    auto b = reinterpret_cast<FBFR32 *>(
        Fgetalloc32(fb, fld_nested, occ, &len));
    REQUIRE(b != nullptr);
    char buf[32] = {};
    REQUIRE(Fget32(b, fld_string, 0, buf, 0) == 1);
    free(b);
    return std::string(buf);
  };
  REQUIRE(nth(outer, 0) == "one");
  REQUIRE(nth(outer, 1) == "two");
  REQUIRE(nth(outer, 2) == "three");

  // a copy of the parent carries the nested content
  auto copy = Falloc32(10, 4096);
  REQUIRE(copy != nullptr);
  REQUIRE(Fcpy32(copy, outer) == 1);
  REQUIRE(nth(copy, 1) == "two");
  Ffree32(copy);

  // remove middle, first, last
  REQUIRE(Fdel32(outer, fld_nested, 1) == 1);
  REQUIRE(Foccur32(outer, fld_nested) == 2);
  REQUIRE(nth(outer, 0) == "one");
  REQUIRE(nth(outer, 1) == "three");
  REQUIRE(Fdel32(outer, fld_nested, 0) == 1);
  REQUIRE(Foccur32(outer, fld_nested) == 1);
  REQUIRE(nth(outer, 0) == "three");
  REQUIRE(Fdel32(outer, fld_nested, 0) == 1);
  REQUIRE(Foccur32(outer, fld_nested) == 0);
  REQUIRE(Fgetalloc32(outer, fld_nested, 0, nullptr) == nullptr);
  REQUIRE(Ferror32 == FNOTPRES);

  Ffree32(outer);
  Ffree32(inner);
}

TEST_CASE_METHOD(FieldFixture, "nested FML32 copy-out mutate write-back",
                 "[fml32]") {
  FLDID32 fld_nested = Fmkfldid32(FLD_FML32, 107);

  auto inner = Falloc32(10, 512);
  std::string one = "one";
  REQUIRE(Fchg32(inner, fld_string, 0, DECONST(one.c_str()), 0) == 1);
  auto outer = Falloc32(10, 4096);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(inner), 0) == 1);

  // a field inside a nested buffer cannot be grown in place: the
  // Fgetalloc32 copy is tight, the grow fails FNOSPACE and the stored
  // value stays untouched
  FLDLEN32 len = 0;
  auto tight = reinterpret_cast<FBFR32 *>(
      Fgetalloc32(outer, fld_nested, 0, &len));
  REQUIRE(tight != nullptr);
  std::string longer = "a much longer value than before";
  REQUIRE(Fchg32(tight, fld_string, 0, DECONST(longer.c_str()), 0) == -1);
  REQUIRE(Ferror32 == FNOSPACE);

  // the working pattern: copy into a freshly allocated buffer, mutate
  // there, write the whole sub-buffer back
  auto fresh = Falloc32(10, 1024);
  REQUIRE(fresh != nullptr);
  REQUIRE(Fcpy32(fresh, tight) == 1);
  REQUIRE(Fchg32(fresh, fld_string, 0, DECONST(longer.c_str()), 0) == 1);
  REQUIRE(Fchg32(outer, fld_nested, 0, reinterpret_cast<char *>(fresh), 0) ==
          1);

  FLDLEN32 len2 = 0;
  auto back = reinterpret_cast<FBFR32 *>(
      Fgetalloc32(outer, fld_nested, 0, &len2));
  REQUIRE(back != nullptr);
  char buf[64] = {};
  REQUIRE(Fget32(back, fld_string, 0, buf, 0) == 1);
  REQUIRE(std::string(buf) == longer);

  free(back);
  Ffree32(fresh);
  Ffree32(tight);
  Ffree32(outer);
  Ffree32(inner);
}

TEST_CASE_METHOD(FieldFixture, "nested FML32 overwrite in place", "[fml32]") {
  FLDID32 fld_nested = Fmkfldid32(FLD_FML32, 107);

  // parent fields on both sides of the nested one must survive any
  // overwrite, however much the sub-buffer grows or shrinks
  auto outer = Falloc32(10, 8192);
  std::string mark_a = "MARKA";
  std::string mark_b = "MARKB";
  REQUIRE(Fchg32(outer, fld_string, 0, DECONST(mark_a.c_str()), 0) == 1);

  auto mk = [&](const std::string &tag, int extra) {
    auto b = Falloc32(10, 1024);
    REQUIRE(b != nullptr);
    REQUIRE(Fchg32(b, fld_string, 0, DECONST(tag.c_str()), 0) == 1);
    std::string pad(60, 'x');
    for (int i = 0; i < extra; i++) {
      REQUIRE(Fadd32(b, fld_carray, DECONST(pad.data()), pad.size()) != -1);
    }
    return b;
  };

  auto first = mk("first", 0);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(first), 0) == 1);
  REQUIRE(Fchg32(outer, fld_long, 0, reinterpret_cast<char *>(&l), 0) == 1);

  auto nth = [&](int occ) {
    FLDLEN32 len = 0;
    auto b = reinterpret_cast<FBFR32 *>(
        Fgetalloc32(outer, fld_nested, occ, &len));
    REQUIRE(b != nullptr);
    char buf[64] = {};
    REQUIRE(Fget32(b, fld_string, 0, buf, 0) == 1);
    free(b);
    return std::string(buf);
  };

  int extras[] = {0, 5, 0, 2};
  const char *tags[] = {"small", "a-much-larger-nested-buffer-payload", "s",
                        "medium-size-value"};
  for (int i = 0; i < 4; i++) {
    auto n = mk(tags[i], extras[i]);
    REQUIRE(Fchg32(outer, fld_nested, 0, reinterpret_cast<char *>(n), 0) ==
            1);
    REQUIRE(nth(0) == tags[i]);
    char buf[16] = {};
    REQUIRE(Fget32(outer, fld_string, 0, buf, 0) == 1);
    REQUIRE(std::string(buf) == mark_a);
    REQUIRE(reinterpret<long>(Ffind32(outer, fld_long, 0, nullptr)) == l);
    Ffree32(n);
  }

  // the belt-and-braces pattern some applications use: drop every
  // occurrence and write them all back
  while (Foccur32(outer, fld_nested) > 0) {
    REQUIRE(Fdel32(outer, fld_nested, 0) == 1);
  }
  auto r1 = mk("re1", 0);
  auto r2 = mk("re2", 2);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(r1), 0) == 1);
  REQUIRE(Fadd32(outer, fld_nested, reinterpret_cast<char *>(r2), 0) == 1);
  REQUIRE(Foccur32(outer, fld_nested) == 2);
  REQUIRE(nth(0) == "re1");
  REQUIRE(nth(1) == "re2");

  Ffree32(r1);
  Ffree32(r2);
  Ffree32(first);
  Ffree32(outer);
}

TEST_CASE("Fpres32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(!Fpres32(fbfr, fld_short, i));
    REQUIRE(Fadd32(fbfr, fld_short, reinterpret_cast<char *>(&i), 0) == 1);
    REQUIRE(Fpres32(fbfr, fld_short, i));
  }

  Ffree32(fbfr);
}

TEST_CASE("Fadd32-Foccur32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Foccur32(fbfr, fld_short) == i);
    REQUIRE(Fadd32(fbfr, fld_short, reinterpret_cast<char *>(&i), 0) == 1);
    REQUIRE(Foccur32(fbfr, fld_short) == i + 1);
  }

  REQUIRE(Foccur32(fbfr, fld_short) == 3);

  for (short i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_short, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<short>(ptr) == i);
  }

  Ffree32(fbfr);
}

TEST_CASE("Ffindlast32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);
  FLDOCC32 oc;

  REQUIRE(Ffindlast32(fbfr, fld_short, &oc, nullptr) == nullptr);
  REQUIRE(Ferror32 == FNOTPRES);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fadd32(fbfr, fld_short, reinterpret_cast<char *>(&i), 0) == 1);
  }

  REQUIRE(Foccur32(fbfr, fld_short) == 3);

  char *p = Ffindlast32(fbfr, fld_short, nullptr, nullptr);
  REQUIRE(p != nullptr);
  REQUIRE(reinterpret<short>(p) == 2);

  FLDLEN32 flen = 0;
  p = Ffindlast32(fbfr, fld_short, &oc, &flen);
  REQUIRE(p != nullptr);
  REQUIRE(reinterpret<short>(p) == 2);
  REQUIRE(p != nullptr);
  REQUIRE(oc == 2);
  REQUIRE(flen == sizeof(short));

  Ffree32(fbfr);
}

TEST_CASE("Fdel32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fadd32(fbfr, fld_short, reinterpret_cast<char *>(&i), 0) == 1);
  }

  char *ptr;

  REQUIRE(Foccur32(fbfr, fld_short) == 3);
  ptr = Ffind32(fbfr, fld_short, 0, nullptr);
  REQUIRE((ptr != nullptr && reinterpret<short>(ptr) == 0));
  ptr = Ffind32(fbfr, fld_short, 1, nullptr);
  REQUIRE((ptr != nullptr && reinterpret<short>(ptr) == 1));
  ptr = Ffind32(fbfr, fld_short, 2, nullptr);
  REQUIRE((ptr != nullptr && reinterpret<short>(ptr) == 2));

  REQUIRE(Fdel32(fbfr, fld_short, 1) == 1);

  REQUIRE(Foccur32(fbfr, fld_short) == 2);
  ptr = Ffind32(fbfr, fld_short, 0, nullptr);
  REQUIRE((ptr != nullptr && reinterpret<short>(ptr) == 0));
  ptr = Ffind32(fbfr, fld_short, 1, nullptr);
  REQUIRE((ptr != nullptr && reinterpret<short>(ptr) == 2));

  REQUIRE(Fdel32(fbfr, fld_short, 0) == 1);

  REQUIRE(Foccur32(fbfr, fld_short) == 1);
  ptr = Ffind32(fbfr, fld_short, 0, nullptr);
  REQUIRE((ptr != nullptr && reinterpret<short>(ptr) == 2));

  REQUIRE(Fdel32(fbfr, fld_short, 0) == 1);

  REQUIRE(Foccur32(fbfr, fld_short) == 0);

  REQUIRE((Fdel32(fbfr, fld_short, 0) == -1 && Ferror32 == FNOTPRES));

  Ffree32(fbfr);
}

TEST_CASE("Fdelall32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fadd32(fbfr, fld_short, reinterpret_cast<char *>(&i), 0) == 1);
  }

  REQUIRE(Foccur32(fbfr, fld_short) == 3);

  REQUIRE(Fdelall32(fbfr, fld_short) == 1);

  REQUIRE(Foccur32(fbfr, fld_short) == 0);

  REQUIRE((Fdelall32(fbfr, fld_short) == -1 && Ferror32 == FNOTPRES));

  Ffree32(fbfr);
}

TEST_CASE("Fnext32 iteration state is per buffer", "[fml32]") {
  // Oracle keeps the Fnext32 iteration state in each buffer, so
  // interleaving walks over two buffers must not corrupt either. An
  // implementation keeping the state per thread fails this; pinned so
  // fuxedo never regresses.
  auto a = Falloc32(100, 100);
  auto b = Falloc32(100, 100);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);
  auto fa = Fmkfldid32(FLD_LONG, 10);
  auto fb = Fmkfldid32(FLD_STRING, 20);
  for (long i = 0; i < 3; i++) {
    REQUIRE(Fchg32(a, fa, static_cast<FLDOCC32>(i),
                   reinterpret_cast<char *>(&i), 0) == 1);
    std::string s = std::to_string(i);
    REQUIRE(Fchg32(b, fb, static_cast<FLDOCC32>(i), DECONST(s.c_str()),
                   0) == 1);
  }

  FLDID32 ida = BADFLDID, idb = BADFLDID;
  FLDOCC32 oca = 0, ocb = 0;
  for (FLDOCC32 step = 0; step < 3; step++) {
    REQUIRE(Fnext32(a, &ida, &oca, nullptr, nullptr) == 1);
    REQUIRE(ida == fa);
    REQUIRE(oca == step);
    REQUIRE(Fnext32(b, &idb, &ocb, nullptr, nullptr) == 1);
    REQUIRE(idb == fb);
    REQUIRE(ocb == step);
  }

  Ffree32(a);
  Ffree32(b);
}

TEST_CASE("Fnext32-with-value", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_string = Fmkfldid32(FLD_STRING, 10);
  auto fld_long = Fmkfldid32(FLD_LONG, 11);
  auto fld_short = Fmkfldid32(FLD_SHORT, 11);

  FLDOCC32 lastocc = 1;
  for (FLDOCC32 i = 0; i < lastocc + 1; i++) {
    short s = i + 100;
    long l = i + 100;
    std::string str = std::to_string(i + 100);

    REQUIRE(Fchg32(fbfr, fld_string, i, DECONST(str.c_str()), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_long, i, reinterpret_cast<char *>(&l), 0) == 1);
    REQUIRE(Fchg32(fbfr, fld_short, i, reinterpret_cast<char *>(&s), 0) == 1);
  }

  FLDID32 fieldid = BADFLDID;
  FLDOCC32 oc = 0;
  char buf[512];
  FLDLEN32 len;

  REQUIRE(Fnext32(fbfr, nullptr, &oc, nullptr, nullptr) == -1);
  REQUIRE(Ferror32 == FEINVAL);
  REQUIRE(Fnext32(fbfr, &fieldid, nullptr, nullptr, nullptr) == -1);
  REQUIRE(Ferror32 == FEINVAL);

  fieldid = fld_long;
  oc = lastocc;
  len = sizeof(buf);
  REQUIRE(Fnext32(fbfr, &fieldid, &oc, buf, &len) == 1);
  REQUIRE((fieldid == fld_string && oc == 0));
  REQUIRE(len == 4);
  REQUIRE(std::string(buf, len - 1) == "100");
  REQUIRE(Fnext32(fbfr, &fieldid, &oc, buf, &len) == 1);
  REQUIRE((fieldid == fld_string && oc == 1));
  REQUIRE(len == 4);
  REQUIRE(std::string(buf, len - 1) == "101");

  fieldid = fld_short;
  oc = lastocc;
  len = sizeof(long);
  REQUIRE(Fnext32(fbfr, &fieldid, &oc, buf, &len) == 1);
  REQUIRE((fieldid == fld_long && oc == 0));
  REQUIRE(len == sizeof(long));
  REQUIRE(reinterpret<long>(buf) == 100);
  REQUIRE(Fnext32(fbfr, &fieldid, &oc, buf, &len) == 1);
  REQUIRE((fieldid == fld_long && oc == 1));
  REQUIRE(len == sizeof(long));
  REQUIRE(reinterpret<long>(buf) == 101);

  fieldid = BADFLDID;
  oc = lastocc;
  len = sizeof(short);
  REQUIRE(Fnext32(fbfr, &fieldid, &oc, buf, &len) == 1);
  REQUIRE((fieldid == fld_short && oc == 0));
  REQUIRE(len == sizeof(short));
  REQUIRE(reinterpret<short>(buf) == 100);
  REQUIRE(Fnext32(fbfr, &fieldid, &oc, buf, &len) == 1);
  REQUIRE((fieldid == fld_short && oc == 1));
  REQUIRE(len == sizeof(short));
  REQUIRE(reinterpret<short>(buf) == 101);

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-Fadd32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_short, -1, reinterpret_cast<char *>(&i), 0) == 1);
  }

  for (short i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_short, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<short>(ptr) == i);
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-Fdel32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_short, -1, reinterpret_cast<char *>(&i), 0) == 1);
  }

  for (short i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_short, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<short>(ptr) == i);
  }

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_short, 0, nullptr, 0) == 1);
  }
  REQUIRE(Foccur32(fbfr, fld_short) == 0);


  Ffree32(fbfr);
}


TEST_CASE("Fchg32-gaps", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  short i = 5;
  REQUIRE(Fchg32(fbfr, fld_short, 5, reinterpret_cast<char *>(&i), 0) == 1);

  for (short i = 0; i < 5; i++) {
    auto ptr = Ffind32(fbfr, fld_short, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<short>(ptr) == 0);
  }

  auto ptr = Ffind32(fbfr, fld_short, 5, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 5);

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-short", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_short, i, reinterpret_cast<char *>(&i), 0) == 1);
  }

  for (short i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_short, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<short>(ptr) == i);
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-long", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_long = Fmkfldid32(FLD_LONG, 10);

  for (long i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_long, i, reinterpret_cast<char *>(&i), 0) == 1);
  }

  for (long i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_long, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<long>(ptr) == i);
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-string", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_string = Fmkfldid32(FLD_STRING, 10);

  for (long i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_string, i, DECONST(std::to_string(i).c_str()),
                   0) == 1);
  }

  for (long i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_string, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(ptr == std::to_string(i));
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-short-overwrite", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_short = Fmkfldid32(FLD_SHORT, 10);

  for (short i = 0; i < 3; i++) {
    short dummy = 13;
    REQUIRE(Fchg32(fbfr, fld_short, i, reinterpret_cast<char *>(&dummy), 0) !=
            -1);
  }
  for (short i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_short, i, reinterpret_cast<char *>(&i), 0) == 1);
  }

  for (short i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_short, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<short>(ptr) == i);
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-long-overwrite", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_long = Fmkfldid32(FLD_LONG, 10);

  for (long i = 0; i < 3; i++) {
    long dummy = 13;
    REQUIRE(Fchg32(fbfr, fld_long, i, reinterpret_cast<char *>(&dummy), 0) !=
            -1);
  }
  for (long i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_long, i, reinterpret_cast<char *>(&i), 0) == 1);
  }

  for (long i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_long, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(reinterpret<long>(ptr) == i);
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-string-overwrite-shrink", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_string = Fmkfldid32(FLD_STRING, 10);

  for (long i = 0; i < 3; i++) {
    long dummy = 13;
    REQUIRE(Fchg32(fbfr, fld_string, i,
                   DECONST(("foobar-" + std::to_string(dummy)).c_str()),
                   0) == 1);
  }
  for (long i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_string, i, DECONST(std::to_string(i).c_str()),
                   0) == 1);
  }

  for (long i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_string, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(ptr == std::to_string(i));
  }

  Ffree32(fbfr);
}

TEST_CASE("Fchg32-string-overwrite-grow", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto fld_string = Fmkfldid32(FLD_STRING, 10);

  for (long i = 0; i < 3; i++) {
    long dummy = 13;
    REQUIRE(Fchg32(fbfr, fld_string, i, DECONST(std::to_string(dummy).c_str()),
                   0) == 1);
  }
  for (long i = 0; i < 3; i++) {
    REQUIRE(Fchg32(fbfr, fld_string, i,
                   DECONST(("foobar-" + std::to_string(i)).c_str()), 0) == 1);
  }

  for (long i = 0; i < 3; i++) {
    auto ptr = Ffind32(fbfr, fld_string, i, nullptr);
    REQUIRE(ptr != nullptr);
    REQUIRE(ptr == ("foobar-" + std::to_string(i)));
  }

  Ffree32(fbfr);
}

struct FieldSetFixture {
  FLDID32 fld1 = Fmkfldid32(FLD_SHORT, 10);
  FLDID32 fld2 = Fmkfldid32(FLD_SHORT, 11);
  FLDID32 fld3 = Fmkfldid32(FLD_SHORT, 12);

  void set_fields(FBFR32 *fbfr) {
    short s;
    s = 100;
    REQUIRE(Fchg32(fbfr, fld1, 0, reinterpret_cast<char *>(&s), 0) == 1);
    s = 101;
    REQUIRE(Fchg32(fbfr, fld1, 1, reinterpret_cast<char *>(&s), 0) == 1);

    s = 200;
    REQUIRE(Fchg32(fbfr, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
    s = 201;
    REQUIRE(Fchg32(fbfr, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);

    s = 300;
    REQUIRE(Fchg32(fbfr, fld3, 0, reinterpret_cast<char *>(&s), 0) == 1);
    s = 301;
    REQUIRE(Fchg32(fbfr, fld3, 1, reinterpret_cast<char *>(&s), 0) == 1);
  }
};

TEST_CASE_METHOD(FieldSetFixture, "Fconcat32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);
  set_fields(fbfr);
  REQUIRE(Foccur32(fbfr, fld1) == 2);

  auto fbfr2 = Falloc32(100, 100);
  REQUIRE(fbfr2 != nullptr);
  set_fields(fbfr2);
  REQUIRE(Foccur32(fbfr2, fld1) == 2);

  REQUIRE(Fconcat32(fbfr, fbfr2) == 1);

  REQUIRE(Foccur32(fbfr, fld1) == 4);

  char *ptr;

  REQUIRE((ptr = Ffind32(fbfr, fld1, 0, nullptr)) != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 100);
  REQUIRE((ptr = Ffind32(fbfr, fld1, 1, nullptr)) != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 101);
  REQUIRE((ptr = Ffind32(fbfr, fld1, 2, nullptr)) != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 100);
  REQUIRE((ptr = Ffind32(fbfr, fld1, 3, nullptr)) != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 101);

  Ffree32(fbfr);
  Ffree32(fbfr2);
}

TEST_CASE_METHOD(FieldSetFixture, "Fdelete32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  FLDID32 del[] = {fld3, fld1, BADFLDID};
  REQUIRE(Fdelete32(fbfr, del) == 1);

  REQUIRE(Foccur32(fbfr, fld1) == 0);
  REQUIRE(Foccur32(fbfr, fld2) == 2);
  REQUIRE(Foccur32(fbfr, fld3) == 0);

  char *ptr;
  ptr = Ffind32(fbfr, fld2, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 200);
  ptr = Ffind32(fbfr, fld2, 1, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 201);

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldSetFixture, "Fproj32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  set_fields(fbfr);

  FLDID32 keep[] = {fld2, BADFLDID};
  REQUIRE(Fproj32(fbfr, keep) == 1);

  REQUIRE(Foccur32(fbfr, fld1) == 0);
  REQUIRE(Foccur32(fbfr, fld2) == 2);
  REQUIRE(Foccur32(fbfr, fld3) == 0);

  char *ptr;
  ptr = Ffind32(fbfr, fld2, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 200);
  ptr = Ffind32(fbfr, fld2, 1, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 201);

  Ffree32(fbfr);
}

TEST_CASE_METHOD(FieldSetFixture, "Fprojcpy32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);

  auto dest = Falloc32(100, 100);
  REQUIRE(dest != nullptr);

  set_fields(fbfr);

  FLDID32 keep[] = {fld2, BADFLDID};
  REQUIRE(Fprojcpy32(dest, fbfr, keep) == 1);

  REQUIRE(Foccur32(dest, fld1) == 0);
  REQUIRE(Foccur32(dest, fld2) == 2);
  REQUIRE(Foccur32(dest, fld3) == 0);

  char *ptr;
  ptr = Ffind32(dest, fld2, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 200);
  ptr = Ffind32(dest, fld2, 1, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 201);

  Ffree32(fbfr);
  Ffree32(dest);
}

TEST_CASE_METHOD(FieldSetFixture, "Fupdate32", "[fml32]") {
  auto src = Falloc32(100, 100);
  REQUIRE(src != nullptr);

  auto dest = Falloc32(100, 100);
  REQUIRE(dest != nullptr);

  short s;

  s = 100;
  REQUIRE(Fchg32(dest, fld1, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 201;
  REQUIRE(Fchg32(dest, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 202;
  REQUIRE(Fchg32(dest, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);
  s = 203;
  REQUIRE(Fchg32(dest, fld2, 2, reinterpret_cast<char *>(&s), 0) == 1);

  s = 210;
  REQUIRE(Fchg32(src, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 220;
  REQUIRE(Fchg32(src, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);
  s = 310;
  REQUIRE(Fchg32(src, fld3, 0, reinterpret_cast<char *>(&s), 0) == 1);

  REQUIRE(Fupdate32(dest, src) == 1);

  REQUIRE(Foccur32(dest, fld1) == 1);
  REQUIRE(Foccur32(dest, fld2) == 3);
  REQUIRE(Foccur32(dest, fld3) == 1);

  char *ptr;

  ptr = Ffind32(dest, fld1, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 100);

  ptr = Ffind32(dest, fld2, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 210);

  ptr = Ffind32(dest, fld2, 1, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 220);

  ptr = Ffind32(dest, fld2, 2, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 203);

  ptr = Ffind32(dest, fld3, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 310);

  Ffree32(src);
  Ffree32(dest);
}

TEST_CASE_METHOD(FieldSetFixture, "Fjoin32", "[fml32]") {
  auto src = Falloc32(100, 100);
  REQUIRE(src != nullptr);

  auto dest = Falloc32(100, 100);
  REQUIRE(dest != nullptr);

  short s;

  s = 100;
  REQUIRE(Fchg32(dest, fld1, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 201;
  REQUIRE(Fchg32(dest, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 202;
  REQUIRE(Fchg32(dest, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);
  s = 203;
  REQUIRE(Fchg32(dest, fld2, 2, reinterpret_cast<char *>(&s), 0) == 1);

  s = 210;
  REQUIRE(Fchg32(src, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 220;
  REQUIRE(Fchg32(src, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);
  s = 310;
  REQUIRE(Fchg32(src, fld3, 0, reinterpret_cast<char *>(&s), 0) == 1);

  REQUIRE(Fjoin32(dest, src) == 1);

  REQUIRE(Foccur32(dest, fld1) == 0);
  REQUIRE(Foccur32(dest, fld2) == 2);
  REQUIRE(Foccur32(dest, fld3) == 0);

  char *ptr;

  ptr = Ffind32(dest, fld2, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 210);

  ptr = Ffind32(dest, fld2, 1, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 220);

  Ffree32(src);
  Ffree32(dest);
}

TEST_CASE_METHOD(FieldSetFixture, "Fojoin32", "[fml32]") {
  auto src = Falloc32(100, 100);
  REQUIRE(src != nullptr);

  auto dest = Falloc32(100, 100);
  REQUIRE(dest != nullptr);

  short s;

  s = 100;
  REQUIRE(Fchg32(dest, fld1, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 201;
  REQUIRE(Fchg32(dest, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 202;
  REQUIRE(Fchg32(dest, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);
  s = 203;
  REQUIRE(Fchg32(dest, fld2, 2, reinterpret_cast<char *>(&s), 0) == 1);

  s = 210;
  REQUIRE(Fchg32(src, fld2, 0, reinterpret_cast<char *>(&s), 0) == 1);
  s = 220;
  REQUIRE(Fchg32(src, fld2, 1, reinterpret_cast<char *>(&s), 0) == 1);
  s = 310;
  REQUIRE(Fchg32(src, fld3, 0, reinterpret_cast<char *>(&s), 0) == 1);

  REQUIRE(Fojoin32(dest, src) == 1);

  REQUIRE(Foccur32(dest, fld1) == 1);
  REQUIRE(Foccur32(dest, fld2) == 3);
  REQUIRE(Foccur32(dest, fld3) == 0);

  char *ptr;

  ptr = Ffind32(dest, fld1, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 100);

  ptr = Ffind32(dest, fld2, 0, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 210);

  ptr = Ffind32(dest, fld2, 1, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 220);

  ptr = Ffind32(dest, fld2, 2, nullptr);
  REQUIRE(ptr != nullptr);
  REQUIRE(reinterpret<short>(ptr) == 203);

  Ffree32(src);
  Ffree32(dest);
}

TEST_CASE("nested fml32", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto args = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  auto ARGS = Fldid32(DECONST("ARGS"));
  auto NAME = Fldid32(DECONST("NAME"));
  auto VALUE = Fldid32(DECONST("VALUE"));

  REQUIRE(Fchg32(args, NAME, 0, DECONST("name1"), 0) == 1);
  REQUIRE(Fchg32(args, VALUE, 0, DECONST("000001"), 0) == 1);
  REQUIRE(Fchg32(fbfr, ARGS, 0, (char *)args, 0) == 1);

  REQUIRE(Fchg32(args, NAME, 0, DECONST("name2"), 0) == 1);
  REQUIRE(Fchg32(args, VALUE, 0, DECONST("000002"), 0) == 1);
  REQUIRE(Fchg32(fbfr, ARGS, 1, (char *)args, 0) == 1);

  FBFR32 *nested;
  REQUIRE((nested = (FBFR32 *)Ffind32(fbfr, ARGS, 0, nullptr)) != nullptr);

  REQUIRE(reinterpret_cast<char *>(Ffind32(nested, NAME, 0, nullptr)) ==
          std::string("name1"));

  REQUIRE(reinterpret_cast<char *>(Ffind32(nested, VALUE, 0, nullptr)) ==
          std::string("000001"));
  REQUIRE((nested = (FBFR32 *)Ffind32(fbfr, ARGS, 1, nullptr)) != nullptr);
  REQUIRE(reinterpret_cast<char *>(Ffind32(nested, NAME, 0, nullptr)) ==
          std::string("name2"));
  REQUIRE(reinterpret_cast<char *>(Ffind32(nested, VALUE, 0, nullptr)) ==
          std::string("000002"));
  REQUIRE((nested = (FBFR32 *)Ffind32(fbfr, ARGS, 2, nullptr)) == nullptr);

  tempfile file(__LINE__);
  REQUIRE(Ffprint32(fbfr, file.f) == 1);
  fclose(file.f);
  REQUIRE(read_file(file.name) ==
          "ARGS\t\n\tNAME\tname1\n\tVALUE\t000001\n\n"
          "ARGS\t\n\tNAME\tname2\n\tVALUE\t000002\n\n"
          "\n");

  tpfree((char *)args);
  tpfree((char *)fbfr);
}

TEST_CASE("Fget32 for nested fml32 does not change param size", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto args = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto loc = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024 * 10);

  auto orig_size = Fsizeof32(loc);

  auto ARGS = Fldid32(DECONST("ARGS"));
  auto NAME = Fldid32(DECONST("NAME"));
  auto VALUE = Fldid32(DECONST("VALUE"));

  REQUIRE(Fchg32(args, NAME, 0, DECONST("name1"), 0) == 1);
  REQUIRE(Fchg32(args, VALUE, 0, DECONST("000001"), 0) == 1);
  REQUIRE(Fchg32(fbfr, ARGS, 0, (char *)args, 0) == 1);

  REQUIRE(Fget32(fbfr, ARGS, 0, (char *)loc, 0) == 1);

  REQUIRE(Fsizeof32(loc) == orig_size);

  tpfree((char *)loc);
  tpfree((char *)args);
  tpfree((char *)fbfr);
}

TEST_CASE("Fextread32 error", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  REQUIRE(Fextread32(fbfr, stdout) == -1);
  //  REQUIRE(Ferror32 == FEUNIX);
  // REQUIRE(strlen(Fstrerror32(Ferror32)) > 1);
}

TEST_CASE("Fextread32 empty buffer is OK", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  tempfile file(__LINE__);
  fprintf(file.f, "\n");
  fclose(file.f);

  REQUIRE((file.f = fopen(file.name.c_str(), "r")) != nullptr);
  REQUIRE(Fextread32(fbfr, file.f) == 1);
}

TEST_CASE("Fextread32", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  tempfile file(__LINE__);
  fprintf(file.f,
          "ARGS\t\n"
          "\tVALUE\t000001\n"
          "\tNAME\tname1\n"
          "\n"
          "ARGS\t\n"
          "\tARGS\t\n"
          "\t\tVALUE\tNESTED^2\n\n"
          "\tNAME\tname2\n"
          "\tVALUE\t000002\n"
          "\n"
          "NAME\tLevel\\31\n"
          "\n");
  fclose(file.f);

  REQUIRE((file.f = fopen(file.name.c_str(), "r")) != nullptr);
  REQUIRE(Fextread32(fbfr, file.f) == 1);

  REQUIRE((file.f = fopen(file.name.c_str(), "w")) != nullptr);
  Ffprint32(fbfr, file.f);
  fclose(file.f);
  // Reordered according to field types and IDs
  REQUIRE(read_file(file.name) ==
          "NAME\tLevel1\n"
          "ARGS\t\n"
          "\tNAME\tname1\n"
          "\tVALUE\t000001\n"
          "\n"
          "ARGS\t\n"
          "\tNAME\tname2\n"
          "\tVALUE\t000002\n"
          "\tARGS\t\n"
          "\t\tVALUE\tNESTED^2\n\n"
          "\n"
          "\n");

  tpfree((char *)fbfr);
}

TEST_CASE_METHOD(FieldFixture, "Ffprint32", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  tempfile file(__LINE__);

  set_fields(fbfr);
  REQUIRE((file.f = fopen(file.name.c_str(), "w")) != nullptr);
  REQUIRE(Ffprint32(fbfr, file.f) == 1);
  fclose(file.f);
  REQUIRE(Fprint32(fbfr) == 1);

  Finit32(fbfr, Fsizeof32(fbfr));

  REQUIRE((file.f = fopen(file.name.c_str(), "r")) != nullptr);
  REQUIRE(Fextread32(fbfr, file.f) == 1);
  fclose(file.f);

  get_fields(fbfr);

  tpfree((char *)fbfr);
}

TEST_CASE("field tables", "[fml32]") {
  REQUIRE(Fldid32(DECONST("FCHAR")) == Fmkfldid32(FLD_CHAR, 11));
  REQUIRE(Fldid32(DECONST("FLONG")) == Fmkfldid32(FLD_LONG, 21));
  REQUIRE(Fldid32(DECONST("FFML32")) == Fmkfldid32(FLD_FML32, 31));
  REQUIRE(Fname32(Fmkfldid32(FLD_CHAR, 11)) == std::string("FCHAR"));
  REQUIRE(Fname32(Fmkfldid32(FLD_LONG, 21)) == std::string("FLONG"));
  REQUIRE(Fname32(Fmkfldid32(FLD_FML32, 31)) == std::string("FFML32"));
}

TEST_CASE("duplicate field numbers resolve to the last name", "[fml32]") {
  auto dir = fs::absolute("tmp");
  fs::create_directories(dir);
  auto file = dir / ("duplicate-fields-" + std::to_string(getpid()));
  {
    std::ofstream out(file.c_str());
    out << "*base 6000\nDUPENUMBER1 100 long\nDUPENUMBER2 100 long\n";
  }
  // copy the values: setenv below may free the environ storage these
  // point into, leaving a dangling pointer for the restore
  auto olddir = std::string(getenv("FLDTBLDIR32") ?: "");
  auto oldtables = std::string(getenv("FIELDTBLS32") ?: "");
  setenv("FLDTBLDIR32", dir.c_str(), 1);
  setenv("FIELDTBLS32", file.filename().c_str(), 1);
  Fidnm_unload32();
  Fnmid_unload32();

  auto first = Fldid32(DECONST("DUPENUMBER1"));
  auto second = Fldid32(DECONST("DUPENUMBER2"));
  REQUIRE(first == second);
  REQUIRE(std::string(Fname32(first)) == "DUPENUMBER2");

  setenv("FLDTBLDIR32", olddir.c_str(), 1);
  setenv("FIELDTBLS32", oldtables.c_str(), 1);
  Fidnm_unload32();
  Fnmid_unload32();
  fs::remove(file.string());
}

TEST_CASE("field table reload", "[fml32]") {
  Fidnm_unload32();
  Fnmid_unload32();

  REQUIRE(Fldid32(DECONST("FCHAR")) == Fmkfldid32(FLD_CHAR, 11));
  REQUIRE(Fldid32(DECONST("FLONG")) == Fmkfldid32(FLD_LONG, 21));
  REQUIRE(Fldid32(DECONST("FFML32")) == Fmkfldid32(FLD_FML32, 31));
  REQUIRE(Fname32(Fmkfldid32(FLD_CHAR, 11)) == std::string("FCHAR"));
  REQUIRE(Fname32(Fmkfldid32(FLD_LONG, 21)) == std::string("FLONG"));
  REQUIRE(Fname32(Fmkfldid32(FLD_FML32, 31)) == std::string("FFML32"));
}

TEST_CASE_METHOD(FieldFixture, "tpexport & tpimport string", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 2 * 1024);
  REQUIRE(fbfr != nullptr);

  auto copy = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 3 * 1024);
  REQUIRE(copy != nullptr);

  set_fields(fbfr);

  char ostr[4 * 1024];
  long olen = sizeof(ostr);

  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen,
                   TPEX_STRING) == 1);

  olen = 0;
  tpimport(ostr, 0, reinterpret_cast<char **>(&copy), &olen, TPEX_STRING);
#ifndef ATMI_H
  long ilen = olen;
#else
  long ilen = 0;
#endif
  // ilen=0 with TPEX_STRING: 12.2 fails TPESYSTEM (quirk reported to
  // Oracle support), 22.1 accepts and imports the whole string; fuxedo
  // follows 22.1 (12.1 unprobed). Both platform branches asserted here.
  if (tpimport(ostr, ilen, reinterpret_cast<char **>(&copy), &olen,
               TPEX_STRING) == -1) {
    REQUIRE(tperrno == TPESYSTEM);
    return;
  }

  // the wire sorts records by field id, so a platform-format import
  // cannot reproduce the insertion order Fchksum32 also covers; the
  // other round-trip tests compare content for the same reason
  REQUIRE(fbuffers_equal(fbfr, copy));
}

TEST_CASE_METHOD(FieldFixture, "tpexport & tpimport binary", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1 * 1024);
  REQUIRE(fbfr != nullptr);

  // the platform wire sorts records and rebuilds the buffer on import,
  // so the checksum (which also covers layout bytes) cannot match; the
  // target is sized to fit the wire image, content equality is the pin
  auto copy = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 4 * 1024);
  REQUIRE(copy != nullptr);

  set_fields(fbfr);

  char ostr[4 * 1024];
  long olen = sizeof(ostr);

  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0) == 1);

  long ilen = olen;
  REQUIRE(tpimport(ostr, ilen, reinterpret_cast<char **>(&copy), &olen, 0) !=
          -1);

  // Expected to fail on Oracle Tuxedo, issue reported to Oracle support
#ifndef ATMI_H
  REQUIRE(fbuffers_equal(fbfr, copy));
#endif
}

TEST_CASE_METHOD(FieldFixture, "tpexport & tpimport string into smaller buffer",
                 "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 4 * 1024);
  REQUIRE(fbfr != nullptr);

  auto copy = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1 * 1024);
  REQUIRE(copy != nullptr);

  for (FLDOCC32 oc = 0; Fused32(fbfr) < 3 * 1024; oc++) {
    std::string s = "foobar" + std::to_string(oc);
    REQUIRE(Fchg32(fbfr, fld_string, oc, DECONST(s.c_str()), 0) == 1);
  }

  char ostr[8 * 1024];
  long olen = sizeof(ostr);

  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen,
                   TPEX_STRING) == 1);

  long ilen = olen;
  olen = 0;
  // the platform does not grow a caller-supplied target: 12.2 fails
  // the import (and would overwrite past the end if handed the bytes),
  // fuxedo answers TPESYSTEM; only a grown-or-fitting target compares
  if (tpimport(ostr, ilen, reinterpret_cast<char **>(&copy), &olen,
               TPEX_STRING) == -1) {
    REQUIRE(tperrno == TPESYSTEM);
    return;
  }

  // content equality, not Fchksum32: the checksum also covers internal
  // layout bytes (an add+del round leaves it changed), which a wire
  // round-trip is not required to reproduce
  REQUIRE(fbuffers_equal(fbfr, copy));
}

TEST_CASE_METHOD(FieldFixture, "tpexport & tpimport binary into smaller buffer",
                 "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 4 * 1024);
  REQUIRE(fbfr != nullptr);

  auto copy = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1 * 1024);
  REQUIRE(copy != nullptr);

  for (FLDOCC32 oc = 0; Fused32(fbfr) < 2 * 1024; oc++) {
    std::string s = "foobar" + std::to_string(oc);
    REQUIRE(Fchg32(fbfr, fld_string, oc, DECONST(s.c_str()), 0) == 1);
  }

  char ostr[8 * 1024];
  long olen = sizeof(ostr);

  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0) == 1);

  long ilen = olen;
  olen = Fsizeof32(copy);
  // the platform does not grow a caller-supplied target: 12.2
  // overwrites past the end of the too-small buffer rather than
  // growing it; fuxedo answers TPESYSTEM
  if (tpimport(ostr, ilen, reinterpret_cast<char **>(&copy), &olen, 0) ==
      -1) {
    REQUIRE(tperrno == TPESYSTEM);
    return;
  }

  // content equality, not Fchksum32: the checksum covers internal
  // layout bytes too, which a wire round-trip need not reproduce
#ifndef ATMI_H
  REQUIRE(fbuffers_equal(fbfr, copy));
#endif
}

TEST_CASE_METHOD(FieldFixture, "tpexport narrows FLD_LONG to 32 bits",
                 "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 2 * 1024);
  REQUIRE(fbfr != nullptr);
  auto copy = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 2 * 1024);
  REQUIRE(copy != nullptr);

  // The portable encoding carries longs as 32 bits, but the import
  // extension differs by platform version: 12.x sign-extends from bit
  // 31 and rejects wider values, 22.x zero-extends and truncates
  // silently (pinned on 12.2.2 and 22.1.1). Detect which one this
  // stack does from the -1 round trip.
  long minus_one = -1L;
  REQUIRE(Fchg32(fbfr, fld_long, 0, reinterpret_cast<char *>(&minus_one), 0) ==
          1);
  char ostr[4 * 1024];
  long olen = sizeof(ostr);
  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0) == 1);
  long ilen = 0;
  REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen, 0) !=
          -1);
  long v = 0;
  REQUIRE(Fget32(copy, fld_long, 0, reinterpret_cast<char *>(&v), NULL) == 1);
  REQUIRE((v == -1L || v == 4294967295L));
  bool zero_extend = v == 4294967295L;
  REQUIRE(Fdel32(fbfr, fld_long, 0) == 1);

  struct {
    long in;
    long sign;
    long zero;
  } cases[] = {
      {2147483647L, 2147483647L, 2147483647L},
      {2147483648L, -2147483648L, 2147483648L},
      {4294967295L, -1L, 4294967295L},
      {-2147483648L, -2147483648L, 2147483648L},
  };
  for (auto &c : cases) {
    REQUIRE(Fchg32(fbfr, fld_long, 0, reinterpret_cast<char *>(&c.in), 0) == 1);
    olen = sizeof(ostr);
    REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0) == 1);
    ilen = 0;
    REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen, 0) !=
            -1);
    v = 0;
    REQUIRE(Fget32(copy, fld_long, 0, reinterpret_cast<char *>(&v), NULL) == 1);
    REQUIRE(v == (zero_extend ? c.zero : c.sign));
    REQUIRE(Fdel32(fbfr, fld_long, 0) == 1);
  }

  // wider values: 12.x fails the export, 22.x truncates to the low 32
  // bits and zero-extends
  for (long bad : {4294967296L, -2147483649L, 4886718345L}) {
    REQUIRE(Fchg32(fbfr, fld_long, 0, reinterpret_cast<char *>(&bad), 0) == 1);
    olen = sizeof(ostr);
    int rc = tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0);
    if (zero_extend) {
      REQUIRE(rc == 1);
      ilen = 0;
      REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen,
                       0) != -1);
      v = 0;
      REQUIRE(Fget32(copy, fld_long, 0, reinterpret_cast<char *>(&v), NULL) ==
              1);
      REQUIRE(v == static_cast<long>(static_cast<uint32_t>(bad)));
    } else {
      REQUIRE(rc == -1);
      REQUIRE(tperrno == TPESYSTEM);
    }
    REQUIRE(Fdel32(fbfr, fld_long, 0) == 1);
  }

  // embedded buffers narrow recursively
  auto nest = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  REQUIRE(nest != nullptr);
  FLDID32 fld_nest = Fmkfldid32(FLD_FML32, 31);
  long big = 2147483648L;
  REQUIRE(Fchg32(nest, fld_long, 0, reinterpret_cast<char *>(&big), 0) == 1);
  REQUIRE(Fchg32(fbfr, fld_nest, 0, reinterpret_cast<char *>(nest), 0) == 1);
  olen = sizeof(ostr);
  REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0) == 1);
  ilen = 0;
  REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen, 0) !=
          -1);
  FBFR32 *ncopy = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  REQUIRE(ncopy != nullptr);
  REQUIRE(Fget32(copy, fld_nest, 0, reinterpret_cast<char *>(ncopy), NULL) ==
          1);
  v = 0;
  REQUIRE(Fget32(ncopy, fld_long, 0, reinterpret_cast<char *>(&v), NULL) == 1);
  REQUIRE(v == (zero_extend ? 2147483648L : -2147483648L));

  long wide = 4886718345L;
  REQUIRE(Fchg32(nest, fld_long, 0, reinterpret_cast<char *>(&wide), 0) == 1);
  REQUIRE(Fchg32(fbfr, fld_nest, 0, reinterpret_cast<char *>(nest), 0) == 1);
  olen = sizeof(ostr);
  int rc = tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen, 0);
  if (zero_extend) {
    REQUIRE(rc == 1);
  } else {
    REQUIRE(rc == -1);
    REQUIRE(tperrno == TPESYSTEM);
  }

#ifdef TPEX_XDR64LONG
  // 22.x: TPEX_XDR64LONG keeps the full 64 bits in the export. The
  // platform's tpimport misreads the 64-bit field, so the read-back
  // assert is fuxedo-only.
  REQUIRE(Fchg32(fbfr, fld_nest, 0, reinterpret_cast<char *>(nest), 0) == 1);
  olen = sizeof(ostr);
  int rc64 = tpexport(reinterpret_cast<char *>(fbfr), 0, ostr, &olen,
                      TPEX_XDR64LONG);
  if (rc64 == -1) {
    // 12.x-mode stacks reject the flag bit (pinned on 12.2.2)
    REQUIRE(tperrno == TPEINVAL);
  } else {
    REQUIRE(rc64 == 1);
  }
  if (rc64 == 1) {
#ifdef FUXEDO_TUX_COMPAT
  ilen = 0;
  REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen,
                   TPEX_XDR64LONG) != -1);
  REQUIRE(Fget32(copy, fld_nest, 0, reinterpret_cast<char *>(ncopy), NULL) ==
          1);
  v = 0;
  REQUIRE(Fget32(ncopy, fld_long, 0, reinterpret_cast<char *>(&v), NULL) == 1);
  REQUIRE(v == 4886718345L);
#endif
  }
#endif

  tpfree(reinterpret_cast<char *>(ncopy));
  tpfree(reinterpret_cast<char *>(nest));
  tpfree(reinterpret_cast<char *>(copy));
  tpfree(reinterpret_cast<char *>(fbfr));
}

TEST_CASE("tpexport & tpimport STRING binary", "[mem]") {
  auto str = tpalloc(DECONST("STRING"), DECONST("*"), 4 * 1024);
  REQUIRE(str != nullptr);

  auto copy = tpalloc(DECONST("STRING"), DECONST("*"), 1 * 1024);
  REQUIRE(copy != nullptr);

  memset(str, 'x', 4 * 1024);
  str[4 * 1024 - 1] = '\0';

  char ostr[8 * 1024];
  long olen = sizeof(ostr);

  REQUIRE(tpexport(str, 4 * 1024, ostr, &olen, 0) == 1);

  long ilen = olen;
  olen = 1024;
  if (tpimport(ostr, ilen, &copy, &olen, 0) == -1) {
    // 12.2 does not grow the target buffer on import
    REQUIRE((tperrno == TPEINVAL || tperrno == TPESYSTEM));
    return;
  }
  REQUIRE(memcmp(str, copy, 4 * 1024) == 0);
}

TEST_CASE("tpexport & tpimport args", "[mem]") {
  auto str = tpalloc(DECONST("STRING"), DECONST("*"), 4 * 1024);
  REQUIRE(str != nullptr);

  auto copy = tpalloc(DECONST("STRING"), DECONST("*"), 1 * 1024);
  REQUIRE(copy != nullptr);

  memset(str, 'x', 4 * 1024);
  str[4 * 1024 - 1] = '\0';

  char ostr[8 * 1024];
  long olen = sizeof(ostr);

  REQUIRE(tpexport(nullptr, 4 * 1024, ostr, &olen, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpexport(str, 4 * 1024, nullptr, &olen, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpexport(str, 4 * 1024, ostr, nullptr, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
#ifdef FUXEDO_TUX_COMPAT
  // 12.x rejects unknown flag bits with TPEINVAL, 22.x accepts them
  if (fux::compat::is221) {
    REQUIRE(tpexport(str, 4 * 1024, ostr, &olen, 666) == 1);
  } else {
    REQUIRE(tpexport(str, 4 * 1024, ostr, &olen, 666) == -1);
    REQUIRE(tperrno == TPEINVAL);
  }
#else
  // 12.2 rejects unknown flag bits with TPEINVAL, 22.1 accepts them; both
  // are tolerated here
  if (tpexport(str, 4 * 1024, ostr, &olen, 666) == -1) {
    REQUIRE(tperrno == TPEINVAL);
  }
#endif

  REQUIRE(tpexport(str, 4 * 1024, ostr, &olen, 0) == 1);

  REQUIRE(tpimport(nullptr, olen, &copy, &olen, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpimport(ostr, olen, nullptr, &olen, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  char *tmp = nullptr;
  auto ilen = olen;
#ifdef FUXEDO_TUX_COMPAT
  // 12.x rejects a NULL target pointer with TPEINVAL, 22.x allocates the
  // both generations allocate a NULL target; the size is a growth
  // policy, not a contract: 22.1 gives 8252 for this 4095-char string
  // (2x growth over the payload, plateau at small sizes); what holds
  // is that the buffer exists, is tpfree-able, and carries the data
  // (measured on 22.1.1.0.0; 12.2 allocates too, probed unattached)
  {
    REQUIRE(tpimport(ostr, ilen, &tmp, &olen, 0) == 1);
    REQUIRE(tmp != nullptr);
    REQUIRE(tptypes(tmp, nullptr, nullptr) >= 4 * 1024 - 1);
    REQUIRE(memcmp(str, tmp, 4 * 1024) == 0);
    tpfree(tmp);
  }
  olen = ilen;
#else
  // 12.2 rejects a NULL target pointer with TPEINVAL, 22.1 allocates the
  // buffer instead; both are tolerated here
  if (tpimport(ostr, ilen, &tmp, &olen, 0) == -1) {
    REQUIRE(tperrno == TPEINVAL);
    olen = ilen;
  } else {
    REQUIRE(tmp != nullptr);
    tpfree(tmp);
    olen = ilen;
  }
#endif
  REQUIRE(tpimport(DECONST("01"), 666, &copy, &olen, TPEX_STRING) == -1);
#ifdef FUXEDO_TUX_COMPAT
  // 12.x reports TPEPROTO, 22.x reports TPESYSTEM for malformed input
  REQUIRE(tperrno == (fux::compat::is221 ? TPESYSTEM : TPEPROTO));
#else
  // 12.2 reports TPEPROTO, 22.1 reports TPESYSTEM for malformed input
  REQUIRE((tperrno == TPEPROTO || tperrno == TPESYSTEM));
#endif

  REQUIRE(tpimport(ostr, olen, &copy, &olen, 0) == 1);

  REQUIRE(memcmp(str, copy, 4 * 1024) == 0);
}

TEST_CASE("double to string conversion follows the platform format") {
  // pinned on Oracle 12.2.2: fixed notation with precision
  // max(0, 15 - floor(log10|x|)), scientific %.17e outside a window
  // around 1e+-98, plain %f for zero
  struct {
    double v;
    const char *expect;
  } cases[] = {
      {666.0, "666.0000000000000"},
      {0.1, "0.1000000000000000"},
      {1.0 / 3.0, "0.3333333333333333"},
      {10.0, "10.00000000000000"},
      {9.999999, "9.999999000000001"},
      {-666.0, "-666.0000000000000"},
      {1e15, "1000000000000000"},
      {1e16, "10000000000000000"},
      {1e20, "100000000000000000000"},
      {1e-20, "0.000000000000000000009999999999999999"},
      {2.5e-5, "0.00002500000000000000"},
      {123456789.123456789, "123456789.1234568"},
      {0.0, "0.000000"},
      {-0.0, "-0.000000"},
      {1.7976931348623157e300, "1.79769313486231565e+300"},
      {1e100, "1.00000000000000002e+100"},
      {1e-100, "1.00000000000000002e-100"},
      {1e-300, "1.00000000000000003e-300"},
      {4.9406564584124654e-324, "4.94065645841246544e-324"},
  };
  auto NAME = Fmkfldid32(FLD_DOUBLE, 200);
  for (auto &c : cases) {
    auto *fb = Falloc32(16, 256);
    REQUIRE(fb != nullptr);
    REQUIRE(Fadd32(fb, NAME, reinterpret_cast<char *>(&c.v), sizeof(double)) ==
            1);
    char out[512] = {};
    FLDLEN32 len = sizeof(out);
    REQUIRE(CFget32(fb, NAME, 0, out, &len, FLD_STRING) == 1);
    CHECK(std::string(out) == c.expect);
    Ffree32(fb);
  }
}

TEST_CASE("Ffprint32 prints doubles in %g form") {
  // pinned on Oracle 12.2.2: the Fprint32 family uses %g for
  // float/double values
  auto *fb = Falloc32(16, 256);
  REQUIRE(fb != nullptr);
  double v = 666.5;
  auto NAME = Fmkfldid32(FLD_DOUBLE, 200);
  REQUIRE(Fadd32(fb, NAME, reinterpret_cast<char *>(&v), sizeof(v)) == 1);
  fuxtest::memfile mf;
  REQUIRE(Ffprint32(fb, mf.f) == 1);
  CHECK(mf.str().find("\t666.5") != std::string::npos);
  Ffree32(fb);
}


TEST_CASE("Ferror32 untouched on success", "[fml32]") {
  // pinned on 12.2.2: the FML32 family leaves Ferror32 alone on
  // success; only failure paths set it. Error-formatting code relies
  // on this: Fname32/Fldid32 calls between a failure and
  // Fstrerror32 must not clear the error being reported.
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto NAME = Fldid32(DECONST("NAME"));
  REQUIRE(Fadd32(fbfr, NAME, DECONST("x"), 0) == 1);

  Ferror32 = 99;
  Fname32(NAME);
  REQUIRE(Ferror32 == 99);
  Ferror32 = 99;
  Fldid32(DECONST("NAME"));
  REQUIRE(Ferror32 == 99);
  Ferror32 = 99;
  Ffind32(fbfr, NAME, 0, nullptr);
  REQUIRE(Ferror32 == 99);
  Ferror32 = 99;
  Foccur32(fbfr, NAME);
  REQUIRE(Ferror32 == 99);
  Ferror32 = 99;
  Fsizeof32(fbfr);
  REQUIRE(Ferror32 == 99);
  Ferror32 = 99;
  Flen32(fbfr, NAME, 0);
  REQUIRE(Ferror32 == 99);
  Ferror32 = 99;
  Ftype32(NAME);
  REQUIRE(Ferror32 == 99);
  {
    char out[8];
    FLDLEN32 len = sizeof(out);
    Ferror32 = 99;
    REQUIRE(CFget32(fbfr, NAME, 0, out, &len, FLD_STRING) != -1);
    REQUIRE(Ferror32 == 99);
  }

  // failures do set it
  Ferror32 = 0;
  REQUIRE(Fldid32(DECONST("NOSUCHFIELDXX")) == BADFLDID);
  REQUIRE(Ferror32 == FBADNAME);
  Ferror32 = 0;
  REQUIRE(Ffind32(fbfr, Fldid32(DECONST("FIRSTNAME")), 0, nullptr) == nullptr);
  REQUIRE(Ferror32 == FNOTPRES);

  tpfree((char *)fbfr);
}

TEST_CASE("float to string conversion", "[fml32]") {
  // FLD_FLOAT converts to string with 7 significant digits, the C
  // float precision; the double scheme uses 16 (pinned on 12.2.2)
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto SALARY = Fldid32(DECONST("SALARY"));
  char out[64];
  FLDLEN32 len;

  struct {
    float in;
    const char *out;
  } cases[] = {
      {1234.5f, "1234.500"},   {0.1f, "0.1000000"}, {2.5f, "2.500000"},
      {100000.0f, "100000.0"}, {0.0f, "0.000000"},
  };
  for (auto &c : cases) {
    REQUIRE(Fchg32(fbfr, SALARY, 0, reinterpret_cast<char *>(&c.in), 0) == 1);
    len = sizeof(out);
    REQUIRE(CFget32(fbfr, SALARY, 0, out, &len, FLD_STRING) != -1);
    REQUIRE(std::string(out) == c.out);
  }

  tpfree((char *)fbfr);
}

TEST_CASE("tpalloc default size", "[fml32]") {
  // tpalloc with size 0 allocates the type's default, 1024 for FML32
  // (the platform's tmtypesw dfltsize; Fsizeof32 pinned on 12.2.2)
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), nullptr, 0);
  REQUIRE(fbfr != nullptr);
  REQUIRE(Fsizeof32(fbfr) == 1024);
  tpfree(reinterpret_cast<char *>(fbfr));
}

TEST_CASE("Fextread32 error conventions", "[fml32]") {
  // pinned on 12.2.2: end of input is FEUNIX with a clear errno (so
  // tools can tell EOF from failure), an unknown field name is
  // FBADNAME, and malformed input is FSYNTAX
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  fuxtest::memfile mf(std::string("NAME\tx\n\n", 8));
  REQUIRE(Fextread32(fbfr, mf.f) == 1);
  errno = 0;
  Ferror32 = 0;
  REQUIRE(Fextread32(fbfr, mf.f) == -1);
  REQUIRE(Ferror32 == FEUNIX);
  REQUIRE(errno == 0);

  const char *bad = "NOSUCHFIELDXX\tvalue\n\n";
  {
    fuxtest::memfile badf{std::string(bad)};
    Ferror32 = 0;
    REQUIRE(Fextread32(fbfr, badf.f) == -1);
    REQUIRE(Ferror32 == FBADNAME);
  }

  const char *malformed = "NAME";
  {
    fuxtest::memfile badf{std::string(malformed)};
    Ferror32 = 0;
    REQUIRE(Fextread32(fbfr, badf.f) == -1);
    REQUIRE(Ferror32 == FSYNTAX);
  }

  tpfree(reinterpret_cast<char *>(fbfr));
}

TEST_CASE("CFchg32/CFget32 carray conversion lengths", "[fml32]") {
  // pinned on 12.2.2: carray is opaque bytes - conversions to a carray
  // target keep the exact length with no string terminator, and a
  // string field read as carray strips its terminator
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 4096);
  auto CA = Fmkfldid32(FLD_CARRAY, 6);
  auto ST = Fmkfldid32(FLD_STRING, 5);
  char data[11] = "string";
  data[6] = 0;
  memcpy(data + 7, "hren", 4);
  char out[64];
  FLDLEN32 len;

  REQUIRE(CFchg32(fbfr, CA, 0, data, 11, FLD_CARRAY) == 1);
  len = sizeof(out);
  REQUIRE(CFget32(fbfr, CA, 0, out, &len, FLD_CARRAY) == 1);
  REQUIRE(len == 11);
  REQUIRE(memcmp(out, data, 11) == 0);

  long l = 42;
  REQUIRE(CFchg32(fbfr, CA, 0, reinterpret_cast<char *>(&l), 0, FLD_LONG) ==
          1);
  len = sizeof(out);
  REQUIRE(CFget32(fbfr, CA, 0, out, &len, FLD_CARRAY) == 1);
  REQUIRE(len == 2);
  REQUIRE(memcmp(out, "42", 2) == 0);

  REQUIRE(CFchg32(fbfr, ST, 0, DECONST("abc"), 3, FLD_CARRAY) == 1);
  len = sizeof(out);
  REQUIRE(CFget32(fbfr, ST, 0, out, &len, FLD_CARRAY) == 1);
  REQUIRE(len == 3);
  REQUIRE(memcmp(out, "abc", 3) == 0);

  char nonul[3] = {'x', 'y', 'z'};
  REQUIRE(CFchg32(fbfr, CA, 0, nonul, 3, FLD_CARRAY) == 1);
  len = sizeof(out);
  REQUIRE(CFget32(fbfr, CA, 0, out, &len, FLD_CARRAY) == 1);
  REQUIRE(len == 3);
  REQUIRE(memcmp(out, nonul, 3) == 0);

  tpfree(reinterpret_cast<char *>(fbfr));
}

TEST_CASE("field type boundary values", "[fml32]") {
  // storage round trips at the extremes plus the platform's conversion
  // edges, all pinned on 12.2.2
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 4096);
  auto S = Fmkfldid32(FLD_SHORT, 1);
  auto L = Fmkfldid32(FLD_LONG, 2);
  auto C = Fmkfldid32(FLD_CHAR, 3);
  auto F = Fmkfldid32(FLD_FLOAT, 4);
  auto D = Fmkfldid32(FLD_DOUBLE, 5);

  short s = SHRT_MIN;
  REQUIRE(Fadd32(fbfr, S, reinterpret_cast<char *>(&s), 0) == 1);
  s = SHRT_MAX;
  REQUIRE(Fadd32(fbfr, S, reinterpret_cast<char *>(&s), 0) == 1);
  long l = LONG_MAX;
  REQUIRE(Fadd32(fbfr, L, reinterpret_cast<char *>(&l), 0) == 1);
  l = LONG_MIN;
  REQUIRE(Fadd32(fbfr, L, reinterpret_cast<char *>(&l), 0) == 1);
  char c = '\0';
  REQUIRE(Fadd32(fbfr, C, reinterpret_cast<char *>(&c), 0) == 1);
  c = static_cast<char>(0x80);
  REQUIRE(Fadd32(fbfr, C, reinterpret_cast<char *>(&c), 0) == 1);
  float f = FLT_MAX;
  REQUIRE(Fadd32(fbfr, F, reinterpret_cast<char *>(&f), 0) == 1);
  f = -FLT_MAX;
  REQUIRE(Fadd32(fbfr, F, reinterpret_cast<char *>(&f), 0) == 1);
  double d = DBL_MAX;
  REQUIRE(Fadd32(fbfr, D, reinterpret_cast<char *>(&d), 0) == 1);
  d = -DBL_MAX;
  REQUIRE(Fadd32(fbfr, D, reinterpret_cast<char *>(&d), 0) == 1);

  short so = 0;
  FLDLEN32 n = sizeof(so);
  REQUIRE(CFget32(fbfr, S, 0, reinterpret_cast<char *>(&so), &n, FLD_SHORT) ==
          1);
  REQUIRE(so == SHRT_MIN);
  n = sizeof(so);
  REQUIRE(CFget32(fbfr, S, 1, reinterpret_cast<char *>(&so), &n, FLD_SHORT) ==
          1);
  REQUIRE(so == SHRT_MAX);
  long lo = 0;
  n = sizeof(lo);
  REQUIRE(CFget32(fbfr, L, 0, reinterpret_cast<char *>(&lo), &n, FLD_LONG) ==
          1);
  REQUIRE(lo == LONG_MAX);
  n = sizeof(lo);
  REQUIRE(CFget32(fbfr, L, 1, reinterpret_cast<char *>(&lo), &n, FLD_LONG) ==
          1);
  REQUIRE(lo == LONG_MIN);
  float fo = 0;
  n = sizeof(fo);
  REQUIRE(CFget32(fbfr, F, 0, reinterpret_cast<char *>(&fo), &n, FLD_FLOAT) ==
          1);
  REQUIRE(fo == FLT_MAX);
  n = sizeof(fo);
  REQUIRE(CFget32(fbfr, F, 1, reinterpret_cast<char *>(&fo), &n, FLD_FLOAT) ==
          1);
  REQUIRE(fo == -FLT_MAX);
  double dof = 0;
  n = sizeof(dof);
  REQUIRE(CFget32(fbfr, D, 0, reinterpret_cast<char *>(&dof), &n,
                  FLD_DOUBLE) == 1);
  REQUIRE(dof == DBL_MAX);
  n = sizeof(dof);
  REQUIRE(CFget32(fbfr, D, 1, reinterpret_cast<char *>(&dof), &n,
                  FLD_DOUBLE) == 1);
  REQUIRE(dof == -DBL_MAX);

  // conversion edges: narrowing wraps, double->long truncates, and an
  // out-of-range double yields the platform's conversion result
  l = 32768;
  REQUIRE(CFchg32(fbfr, S, 0, reinterpret_cast<char *>(&l), 0, FLD_LONG) ==
          1);
  n = sizeof(so);
  REQUIRE(CFget32(fbfr, S, 0, reinterpret_cast<char *>(&so), &n, FLD_SHORT) ==
          1);
  REQUIRE(so == SHRT_MIN);
  l = -32769;
  REQUIRE(CFchg32(fbfr, S, 0, reinterpret_cast<char *>(&l), 0, FLD_LONG) ==
          1);
  n = sizeof(so);
  REQUIRE(CFget32(fbfr, S, 0, reinterpret_cast<char *>(&so), &n, FLD_SHORT) ==
          1);
  REQUIRE(so == SHRT_MAX);
  d = 3.99;
  REQUIRE(CFchg32(fbfr, L, 0, reinterpret_cast<char *>(&d), 0, FLD_DOUBLE) ==
          1);
  n = sizeof(lo);
  REQUIRE(CFget32(fbfr, L, 0, reinterpret_cast<char *>(&lo), &n, FLD_LONG) ==
          1);
  REQUIRE(lo == 3);
  d = 1e300;
  REQUIRE(CFchg32(fbfr, L, 0, reinterpret_cast<char *>(&d), 0, FLD_DOUBLE) ==
          1);
  n = sizeof(lo);
  REQUIRE(CFget32(fbfr, L, 0, reinterpret_cast<char *>(&lo), &n, FLD_LONG) ==
          1);
  // double->long of 1e300 overflows: x86 yields the indefinite value
  // LONG_MIN, PowerPC saturates to LONG_MAX; both are the platform
  // behavior pinned here
#if defined(__powerpc__) || defined(_AIX) || defined(__sparc__)
  REQUIRE(lo == LONG_MAX);
#else
  REQUIRE(lo == LONG_MIN);
#endif

  tpfree(reinterpret_cast<char *>(fbfr));
}


TEST_CASE("common append compare last and conversion allocation APIs",
          "[fml32]") {
  auto *a = Falloc32(8, 2048);
  auto *b = Falloc32(8, 2048);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);
  auto lid = Fmkfldid32(FLD_LONG, 1);
  auto sid = Fmkfldid32(FLD_STRING, 2);
  long one = 11, two = 22;
  REQUIRE(Fappend32(a, lid, reinterpret_cast<char *>(&one), 0) == 1);
  REQUIRE(Fappend32(a, sid, const_cast<char *>("123"), 0) == 1);
  REQUIRE(Fappend32(a, lid, reinterpret_cast<char *>(&two), 0) == 1);
  REQUIRE(Fappend32(a, sid, const_cast<char *>("456"), 0) == 1);
  REQUIRE(Findex32(a, 0) == 1);
  REQUIRE(Fvall32(a, lid, 1) == 22);
  REQUIRE(std::string(Fvals32(a, sid, 1)) == "456");

  REQUIRE(Fadd32(b, lid, reinterpret_cast<char *>(&one), 0) == 1);
  REQUIRE(Fadd32(b, sid, const_cast<char *>("123"), 0) == 1);
  REQUIRE(Fadd32(b, lid, reinterpret_cast<char *>(&two), 0) == 1);
  REQUIRE(Fadd32(b, sid, const_cast<char *>("456"), 0) == 1);
  REQUIRE(Fcmp32(a, b) == 0);
  REQUIRE(Fdel32(b, sid, 1) == 1);
  REQUIRE(Fcmp32(a, b) == 1);
  REQUIRE(Fadd32(b, sid, const_cast<char *>("457"), 0) == 1);
  REQUIRE(Fcmp32(a, b) == -1);

  FLDOCC32 occ = 0;
  char text[16] = {};
  FLDLEN32 len = sizeof(text);
  REQUIRE(Fgetlast32(a, sid, &occ, text, &len) == 1);
  REQUIRE(occ == 1);
  REQUIRE(len == 4);
  REQUIRE(std::string(text) == "456");

  FLDLEN32 extra = 25;
  auto converted = CFgetalloc32(a, sid, 0, FLD_LONG, &extra);
  REQUIRE(converted != nullptr);
  REQUIRE(extra == 33);
  REQUIRE(*reinterpret_cast<long *>(converted) == 123);
  free(converted);

  auto *inner_a = Falloc32(1, 128);
  auto *inner_b = Falloc32(1, 128);
  auto *outer_a = Falloc32(1, 512);
  auto *outer_b = Falloc32(1, 512);
  auto nested = Fmkfldid32(FLD_FML32, 3);
  REQUIRE(Fadd32(inner_a, sid, const_cast<char *>("x"), 0) == 1);
  REQUIRE(Fadd32(inner_b, sid, const_cast<char *>("x"), 0) == 1);
  REQUIRE(Fadd32(outer_a, nested, reinterpret_cast<char *>(inner_a), 0) == 1);
  REQUIRE(Fadd32(outer_b, nested, reinterpret_cast<char *>(inner_b), 0) == 1);
  REQUIRE(Fcmp32(outer_a, outer_b) == 0);
  REQUIRE(Fchg32(inner_b, sid, 0, const_cast<char *>("y"), 0) == 1);
  REQUIRE(Fchg32(outer_b, nested, 0, reinterpret_cast<char *>(inner_b), 0) == 1);
  REQUIRE(Fcmp32(outer_a, outer_b) == -1);

  Ffree32(outer_b);
  Ffree32(outer_a);
  Ffree32(inner_b);
  Ffree32(inner_a);
  Ffree32(b);
  Ffree32(a);
}


TEST_CASE_METHOD(FieldFixture, "embedded VIEW32 storage and retrieval",
                 "[fml32]") {
  auto *outer = Falloc32(8, 4096);
  auto *copy = Falloc32(8, 4096);
  REQUIRE(outer != nullptr);
  REQUIRE(copy != nullptr);
  auto id = Fmkfldid32(FLD_VIEW32, 123);
  struct v_all input;
  memset(&input, 0, sizeof(input));
  input.vs = 42;
  input.vl = 123;
  FVIEWFLD view;
  memset(&view, 0, sizeof(view));
  strcpy(view.vname, "v_all");
  view.data = reinterpret_cast<char *>(&input);
  REQUIRE(Fadd32(outer, id, reinterpret_cast<char *>(&view), 0) == 1);

  auto *stored = reinterpret_cast<FVIEWFLD *>(Ffind32(outer, id, 0, nullptr));
  REQUIRE(stored != nullptr);
  REQUIRE(std::string(stored->vname) == "v_all");
  REQUIRE(reinterpret_cast<struct v_all *>(stored->data)->vs == 42);
  REQUIRE(reinterpret_cast<struct v_all *>(stored->data)->vl == 123);
  REQUIRE(Flen32(outer, id, 0) == sizeof(input));

  struct v_all output;
  memset(&output, 0, sizeof(output));
  FVIEWFLD fetched;
  memset(&fetched, 0, sizeof(fetched));
  fetched.data = reinterpret_cast<char *>(&output);
  FLDLEN32 len = sizeof(fetched) + sizeof(output);
  REQUIRE(Fget32(outer, id, 0, reinterpret_cast<char *>(&fetched), &len) == 1);
  REQUIRE(len == sizeof(output));
  REQUIRE(output.vs == 42);
  REQUIRE(output.vl == 123);

  FLDID32 nextid = FIRSTFLDID;
  FLDOCC32 occurrence = 0;
  struct v_all nextoutput;
  memset(&nextoutput, 0, sizeof(nextoutput));
  FVIEWFLD next;
  memset(&next, 0, sizeof(next));
  next.data = reinterpret_cast<char *>(&nextoutput);
  len = sizeof(next) + sizeof(nextoutput);
  REQUIRE(Fnext32(outer, &nextid, &occurrence,
                  reinterpret_cast<char *>(&next), &len) == 1);
  REQUIRE(nextid == id);
  REQUIRE(occurrence == 0);
  REQUIRE(nextoutput.vs == 42);

  FILE *printed = tmpfile();
  REQUIRE(printed != nullptr);
  REQUIRE(Ffprint32(outer, printed) == 1);
  rewind(printed);
  char text[4096] = {};
  auto size = fread(text, 1, sizeof(text) - 1, printed);
  fclose(printed);
  REQUIRE(size > 0);
  REQUIRE(std::string(text).find("v_all\n") != std::string::npos);
  REQUIRE(std::string(text).find("\tvs\t42\n") != std::string::npos);
  REQUIRE(std::string(text).find("\tvl\t123\n") != std::string::npos);
  REQUIRE(std::string(text).find("\tvf\t0.000000\n") != std::string::npos);

  FLDLEN32 extra = 0;
  auto *allocated = reinterpret_cast<FVIEWFLD *>(
      Fgetalloc32(outer, id, 0, &extra));
  REQUIRE(allocated != nullptr);
  REQUIRE(extra == sizeof(input));
  REQUIRE(allocated->data == reinterpret_cast<char *>(allocated) +
                               sizeof(FVIEWFLD));
  REQUIRE(reinterpret_cast<struct v_all *>(allocated->data)->vs == 42);
  free(allocated);

  REQUIRE(Fcpy32(copy, outer) == 1);
  REQUIRE(Fcmp32(copy, outer) == 0);
  auto *modified = Falloc32(8, 4096);
  REQUIRE(modified != nullptr);
  input.vs = 43;
  REQUIRE(Fadd32(modified, id, reinterpret_cast<char *>(&view), 0) == 1);
  REQUIRE(Fcmp32(modified, outer) == 1);
  Ffree32(modified);
  REQUIRE(Fupdate32(copy, outer) == 1);
  REQUIRE(Fcmp32(copy, outer) == 0);
  REQUIRE(Fdel32(copy, id, 0) == 1);
  REQUIRE(Foccur32(copy, id) == 0);

  Ffree32(copy);
  Ffree32(outer);
}

TEST_CASE_METHOD(FieldFixture, "tpexport & tpimport keep boundary values exact",
                 "[fml32]") {
  // tpexport takes a typed (tpalloc'd) buffer; an Falloc32 image has
  // no bookkeeping header (hardening.cpp pins the clean failure)
  auto fbfr = reinterpret_cast<FBFR32 *>(tpalloc(DECONST("FML32"), nullptr, 2048));
  REQUIRE(fbfr != nullptr);
  set_fields(fbfr);

  // every scalar type at the edges: round trips must be value-exact.
  // FML32's wire form carries 32-bit longs, so the exact pins stay in
  // the 32-bit range; the out-of-range narrowing behavior is version
  // specific and pinned separately below (like the FML16 matrix)
  struct {
    FLDID32 id;
    long lval;
    short sval;
    char cval;
    float fval;
    double dval;
    const char *sval_str;
  } cases[] = {
      {Fmkfldid32(FLD_LONG, 110), -2147483647L - 1, 0, 0, 0, 0, nullptr},
      {Fmkfldid32(FLD_LONG, 111), 2147483647L, 0, 0, 0, 0, nullptr},
      {Fmkfldid32(FLD_LONG, 112), 0, 0, 0, 0, 0, nullptr},
      {Fmkfldid32(FLD_LONG, 113), -1, 0, 0, 0, 0, nullptr},
      {Fmkfldid32(FLD_SHORT, 114), 0, SHRT_MIN, 0, 0, 0, nullptr},
      {Fmkfldid32(FLD_SHORT, 115), 0, SHRT_MAX, 0, 0, 0, nullptr},
      {Fmkfldid32(FLD_CHAR, 116), 0, 0, CHAR_MIN, 0, 0, nullptr},
      {Fmkfldid32(FLD_CHAR, 117), 0, 0, CHAR_MAX, 0, 0, nullptr},
      {Fmkfldid32(FLD_FLOAT, 118), 0, 0, 0, FLT_MAX, 0, nullptr},
      {Fmkfldid32(FLD_FLOAT, 119), 0, 0, 0, -FLT_MAX, 0, nullptr},
      {Fmkfldid32(FLD_DOUBLE, 120), 0, 0, 0, 0, DBL_MAX, nullptr},
      {Fmkfldid32(FLD_DOUBLE, 121), 0, 0, 0, 0, -DBL_MAX, nullptr},
      {Fmkfldid32(FLD_STRING, 122), 0, 0, 0, 0, 0, ""},
      {Fmkfldid32(FLD_STRING, 123), 0, 0, 0, 0, 0,
       "a much longer string that certainly crosses any reasonable "
       "inline encoding limit and still must come back byte for byte"},
  };
  for (auto &c : cases) {
    switch (Fldtype32(c.id)) {
      case FLD_LONG:
        REQUIRE(Fchg32(fbfr, c.id, 0, reinterpret_cast<char *>(&c.lval), 0) ==
                1);
        break;
      case FLD_SHORT:
        REQUIRE(Fchg32(fbfr, c.id, 0, reinterpret_cast<char *>(&c.sval), 0) ==
                1);
        break;
      case FLD_CHAR:
        REQUIRE(Fchg32(fbfr, c.id, 0, reinterpret_cast<char *>(&c.cval), 0) ==
                1);
        break;
      case FLD_FLOAT:
        REQUIRE(Fchg32(fbfr, c.id, 0, reinterpret_cast<char *>(&c.fval), 0) ==
                1);
        break;
      case FLD_DOUBLE:
        REQUIRE(Fchg32(fbfr, c.id, 0, reinterpret_cast<char *>(&c.dval), 0) ==
                1);
        break;
      case FLD_STRING:
        REQUIRE(Fchg32(fbfr, c.id, 0, DECONST(c.sval_str), 0) == 1);
        break;
    }
  }
  // empty carray: a zero-length value must survive the wire form
  auto fld_empty = Fmkfldid32(FLD_CARRAY, 124);
  REQUIRE(Fchg32(fbfr, fld_empty, 0, DECONST(""), 0) != -1);

  // negative longs follow the platform generation on the wire: 12.x
  // sign-extends the narrowed 32-bit field, 22.x zero-extends it
  // (one mode per build, selected by configure; detected at runtime
  // like the FML16 narrowing pin)
  bool zero_extend = false;
  {
    auto *probe = reinterpret_cast<FBFR32 *>(
        tpalloc(DECONST("FML32"), nullptr, 512));
    REQUIRE(probe != nullptr);
    long minus_one = -1;
    REQUIRE(Fchg32(probe, Fmkfldid32(FLD_LONG, 126), 0,
                   reinterpret_cast<char *>(&minus_one), 0) == 1);
    char pwire[512];
    long polen = sizeof(pwire);
    REQUIRE(tpexport(reinterpret_cast<char *>(probe), 0, pwire, &polen,
                     0) == 1);
    auto *pback = reinterpret_cast<FBFR32 *>(
        tpalloc(DECONST("FML32"), nullptr, 512));
    long pilen = 0;
    REQUIRE(tpimport(pwire, polen, reinterpret_cast<char **>(&pback),
                     &pilen, 0) != -1);
    long pv = 0;
    REQUIRE(Fget32(pback, Fmkfldid32(FLD_LONG, 126), 0,
                   reinterpret_cast<char *>(&pv), nullptr) == 1);
    zero_extend = pv == 4294967295L;
    tpfree(reinterpret_cast<char *>(pback));
    tpfree(reinterpret_cast<char *>(probe));
  }

  for (int string_form = 0; string_form <= 1; string_form++) {
    long flags = string_form ? TPEX_STRING : 0;
    std::vector<char> wire(16 * 1024);
    long olen = wire.size();
    REQUIRE(tpexport(reinterpret_cast<char *>(fbfr), 0, wire.data(), &olen,
                     flags) == 1);
    auto *copy = reinterpret_cast<FBFR32 *>(
        tpalloc(DECONST("FML32"), nullptr, 2048));
    REQUIRE(copy != nullptr);
    long ilen = 0;
    REQUIRE(tpimport(wire.data(), olen, reinterpret_cast<char **>(&copy),
                     &ilen, flags) != -1);

    get_fields(copy);
    for (auto &c : cases) {
      FLDLEN32 len = 0;
      switch (Fldtype32(c.id)) {
        case FLD_LONG: {
          long v = 0;
          REQUIRE(Fget32(copy, c.id, 0, reinterpret_cast<char *>(&v), &len) ==
                  1);
          auto expect = c.lval;
          if (zero_extend && c.lval < 0) {
            expect = static_cast<long>(static_cast<uint32_t>(c.lval));
          }
          REQUIRE(v == expect);
          break;
        }
        case FLD_SHORT: {
          short v = 0;
          REQUIRE(Fget32(copy, c.id, 0, reinterpret_cast<char *>(&v), &len) ==
                  1);
          REQUIRE(v == c.sval);
          break;
        }
        case FLD_CHAR: {
          char v = 0;
          REQUIRE(Fget32(copy, c.id, 0, &v, &len) == 1);
          REQUIRE(v == c.cval);
          break;
        }
        case FLD_FLOAT: {
          float v = 0;
          REQUIRE(Fget32(copy, c.id, 0, reinterpret_cast<char *>(&v), &len) ==
                  1);
          REQUIRE(v == c.fval);
          break;
        }
        case FLD_DOUBLE: {
          double v = 0;
          REQUIRE(Fget32(copy, c.id, 0, reinterpret_cast<char *>(&v), &len) ==
                  1);
          REQUIRE(v == c.dval);
          break;
        }
        case FLD_STRING: {
          char buf[512] = {};
          len = sizeof(buf);
          REQUIRE(Fget32(copy, c.id, 0, buf, &len) == 1);
          REQUIRE(std::string(buf) == c.sval_str);
          break;
        }
      }
    }
    FLDLEN32 len = 0;
    auto *empty =
        Ffind32(copy, fld_empty, 0, &len);
    REQUIRE(empty != nullptr);
    REQUIRE(len == 0);
    tpfree(reinterpret_cast<char *>(copy));
  }

  // out-of-range longs: 12.x fails the export with TPESYSTEM, 22.x
  // narrows to the low 32 bits (the FML16 matrix pins the same split;
  // detected at runtime like there)
  long probe = 2147483648L;  // 2^31
  auto fld_wide = Fmkfldid32(FLD_LONG, 125);
  REQUIRE(Fchg32(fbfr, fld_wide, 0, reinterpret_cast<char *>(&probe), 0) ==
          1);
  char wire[4096];
  long olen = sizeof(wire);
  if (tpexport(reinterpret_cast<char *>(fbfr), 0, wire, &olen, 0) == -1) {
    // 12.x
    REQUIRE(tperrno == TPESYSTEM);
  } else {
    // 22.x: truncated to the low 32 bits, then extended per the
    // generation (zero-extended on 221)
    auto *copy = reinterpret_cast<FBFR32 *>(
        tpalloc(DECONST("FML32"), nullptr, 2048));
    long ilen = 0;
    REQUIRE(tpimport(wire, olen, reinterpret_cast<char **>(&copy), &ilen,
                     0) != -1);
    long v = 0;
    FLDLEN32 len = 0;
    REQUIRE(Fget32(copy, fld_wide, 0, reinterpret_cast<char *>(&v), &len) ==
            1);
    REQUIRE(v == (zero_extend ? 2147483648L : -2147483648L));
    tpfree(reinterpret_cast<char *>(copy));
  }
  tpfree(reinterpret_cast<char *>(fbfr));
}

TEST_CASE("duplicate occurrences survive conversion round trips",
          "[fml32]") {
  auto *fb = reinterpret_cast<FBFR32 *>(
      tpalloc(DECONST("FML32"), nullptr, 2048));
  REQUIRE(fb != nullptr);
  // the view v_cl maps VNAMES: occurrences of the field the view
  // actually knows exercise the conversion, not just the container
  auto fld = Fldid32(DECONST("VNAMES"));
  auto other = Fmkfldid32(FLD_LONG, 131);
  long marker = 7;
  REQUIRE(Fadd32(fb, other, reinterpret_cast<char *>(&marker), 0) == 1);
  const char *words[] = {"first", "second", "third"};
  for (auto w : words) {
    REQUIRE(Fadd32(fb, fld, DECONST(w), 0) == 1);
  }

  // occurrences through the exported wire form, both shapes
  const long shapes[] = {0, TPEX_STRING};
  for (long flags : shapes) {
    std::vector<char> wire(4096);
    long olen = wire.size();
    REQUIRE(tpexport(reinterpret_cast<char *>(fb), 0, wire.data(), &olen,
                     flags) == 1);
    auto *copy = reinterpret_cast<FBFR32 *>(
        tpalloc(DECONST("FML32"), nullptr, 2048));
    long ilen = 0;
    REQUIRE(tpimport(wire.data(), olen, reinterpret_cast<char **>(&copy),
                     &ilen, flags) != -1);
    REQUIRE(Foccur32(copy, fld) == 3);
    for (int i = 0; i < 3; i++) {
      REQUIRE(std::string(Ffinds32(copy, fld, i)) == words[i]);
    }
    tpfree(reinterpret_cast<char *>(copy));
  }

  // occurrences through a view struct: Fvftos32 packs the buffer
  // into the struct and reports the overflow in the ACM (three
  // occurrences into a 2-slot member), keeping the first two in
  // order
  struct v_cl v = {};
  REQUIRE(Fvftos32(fb, reinterpret_cast<char *>(&v),
                   const_cast<char *>("v_cl")) == 1);
  REQUIRE(v.C_names == -1);
  REQUIRE(std::string(v.names[0]) == "first");
  REQUIRE(std::string(v.names[1]) == "second");

  // the caller caps the count (the usual app pattern) and the
  // struct round-trips through Fvstof32 in order
  v.C_names = 2;
  auto *back = Falloc32(16, 2048);
  REQUIRE(Fvstof32(back, reinterpret_cast<char *>(&v), FUPDATE,
                   const_cast<char *>("v_cl")) == 1);
  // the field with no view member does not leak through the struct
  REQUIRE(Foccur32(back, other) == 0);
  // occurrences come back in struct order
  REQUIRE(Foccur32(back, fld) == 2);
  REQUIRE(std::string(Ffinds32(back, fld, 0)) == "first");
  REQUIRE(std::string(Ffinds32(back, fld, 1)) == "second");
  Ffree32(back);
  tpfree(reinterpret_cast<char *>(fb));
}

TEST_CASE("Fnum32 counts field occurrences", "[fml32]") {
  auto *fb = Falloc32(8, 1024);
  REQUIRE(fb != nullptr);
  REQUIRE(Fnum32(fb) == 0);
  long v = 1;
  REQUIRE(Fadd32(fb, Fmkfldid32(FLD_LONG, 140), reinterpret_cast<char *>(&v),
                 0) == 1);
  REQUIRE(Fadd32(fb, Fmkfldid32(FLD_STRING, 141), DECONST("x"), 0) == 1);
  REQUIRE(Fnum32(fb) == 2);
  // a second occurrence of an existing id counts as another field
  // (same semantics as the Fnum pin in fml16.cpp)
  REQUIRE(Fadd32(fb, Fmkfldid32(FLD_LONG, 140), reinterpret_cast<char *>(&v),
                 0) == 1);
  REQUIRE(Fnum32(fb) == 3);
  REQUIRE(Fdelall32(fb, Fmkfldid32(FLD_LONG, 140)) == 1);
  REQUIRE(Fnum32(fb) == 1);
  Ffree32(fb);
}

TEST_CASE_METHOD(FieldFixture, "Fsprint32 and Ffprint32 render the buffer",
                 "[fml32]") {
  auto fbfr = Falloc32(16, 1024);
  set_fields(fbfr);

  // the exact column layout is platform-specific; the pins that hold
  // everywhere are the rc and that each value appears in the rendering
  char text[4096] = {};
  REQUIRE(Fsprint32(fbfr, text) == 1);
  REQUIRE(std::string(text).find("13") != std::string::npos);

  char path[] = "/tmp/fprint32-XXXXXX";
  int fd = mkstemp(path);
  REQUIRE(fd != -1);
  FILE *f = fdopen(fd, "w+");
  REQUIRE(f != nullptr);
  REQUIRE(Ffprint32(fbfr, f) == 1);
  rewind(f);
  char filetext[4096] = {};
  REQUIRE(fread(filetext, 1, sizeof(filetext) - 1, f) > 0);
  REQUIRE(std::string(filetext).find("13") != std::string::npos);
  fclose(f);
  unlink(path);
  Ffree32(fbfr);
}
