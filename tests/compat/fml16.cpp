// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>

#include <fml32.h>
#include <fml.h>
#include <xatmi.h>

#include <cmath>
#include <climits>
#include <cstdio>
#include <cstring>

// Success returns are pinned against Oracle 12.2.2 and asserted
// exactly: the FML family answers 1 on success (fuxedo matches), so
// success below is == 1 and failure == -1 with a specific Ferror.

static FLDID mk(int type, long num) { return Fmkfldid(type, num); }

// the platform's FML16 table loader loses the fld_string entry when its
// first lookup happens after Catch's startup allocations; load the cache
// before Catch runs
static const FLDID warmup_fldid = Fldid(const_cast<char *>("fld_string"));

template <typename T>
T repack(char *p) {
  T tmp;
  memcpy(&tmp, p, sizeof(tmp));
  return tmp;
}

TEST_CASE("fldid16 packing", "[fml16]") {
  int types[] = {FLD_SHORT, FLD_LONG,  FLD_CHAR,   FLD_FLOAT,
                 FLD_DOUBLE, FLD_STRING, FLD_CARRAY};
  for (auto type : types) {
    FLDID id = mk(type, 13);
    REQUIRE(id != BADFLDID);
    REQUIRE(Fldtype(id) == type);
    REQUIRE(Fldno(id) == 13);
  }
  // field number space is 13 bits
  REQUIRE(Fldno(mk(FLD_LONG, 0x1FFF)) == 0x1FFF);
  Ferror = 42;
  REQUIRE(mk(FLD_LONG, 0) == BADFLDID);
  REQUIRE(Ferror == FBADFLD);
  REQUIRE(mk(FLD_LONG, 0x2000) == BADFLDID);
  REQUIRE(Ferror == FBADFLD);
  REQUIRE(mk(7, 1) == BADFLDID);
  REQUIRE(Ferror == FTYPERR);
  Ferror = 42;
  REQUIRE(mk(FLD_LONG, 1) != BADFLDID);
  REQUIRE(Ferror == 42);
  // the iteration sentinel equals the invalid id, like the platform
  REQUIRE(FIRSTFLDID == BADFLDID);
}

TEST_CASE("FML16 error numbers match the shared catalog", "[fml16]") {
  REQUIRE(FSYNTAX == 10);
  REQUIRE(FEINVAL == 13);
  REQUIRE(FBADTBL == 14);
  REQUIRE(FBADVIEW == 15);
  REQUIRE(FVFSYNTAX == 16);
  REQUIRE(FVFOPEN == 17);
  REQUIRE(FBADACM == 18);
  REQUIRE(FNOCNAME == 19);
  REQUIRE(FEBADOP == 20);
}

TEST_CASE("Fadd/Fget all base types", "[fml16]") {
  auto *fb = Falloc(16, 2048);
  REQUIRE(fb != nullptr);

  short sv = -7;
  REQUIRE(Fadd(fb, mk(FLD_SHORT, 1), reinterpret_cast<char *>(&sv), 0) == 1);
  long lv = 123456;
  REQUIRE(Fadd(fb, mk(FLD_LONG, 2), reinterpret_cast<char *>(&lv), 0) == 1);
  char cv = 'x';
  REQUIRE(Fadd(fb, mk(FLD_CHAR, 3), &cv, 0) == 1);
  float fv = 1.5f;
  REQUIRE(Fadd(fb, mk(FLD_FLOAT, 4), reinterpret_cast<char *>(&fv), 0) == 1);
  double dv = -2.25;
  REQUIRE(Fadd(fb, mk(FLD_DOUBLE, 5), reinterpret_cast<char *>(&dv), 0) !=
          -1);
  REQUIRE(Fadd(fb, mk(FLD_STRING, 6), const_cast<char *>("hello"), 0) == 1);
  char carr[] = {1, 2, 3, 4};
  REQUIRE(Fadd(fb, mk(FLD_CARRAY, 7), carr, sizeof(carr)) == 1);

  FLDLEN len = sizeof(sv);
  short out_s = 0;
  REQUIRE(Fget(fb, mk(FLD_SHORT, 1), 0, reinterpret_cast<char *>(&out_s),
                &len) == 1);
  CHECK(out_s == sv);
  CHECK(len == sizeof(sv));

  len = sizeof(dv);
  double out_d = 0;
  REQUIRE(Fget(fb, mk(FLD_DOUBLE, 5), 0, reinterpret_cast<char *>(&out_d),
                &len) == 1);
  CHECK(out_d == Approx(dv));

  // a string keeps its terminator in the stored length
  char buf[16] = {0};
  len = sizeof(buf);
  REQUIRE(Fget(fb, mk(FLD_STRING, 6), 0, buf, &len) == 1);
  CHECK(strcmp(buf, "hello") == 0);
  CHECK(len == 6);

  len = sizeof(buf);
  REQUIRE(Fget(fb, mk(FLD_CARRAY, 7), 0, buf, &len) == 1);
  CHECK(len == 4);
  CHECK(memcmp(buf, carr, 4) == 0);

  // a too-small value buffer is FNOSPACE
  len = 2;
  CHECK(Fget(fb, mk(FLD_STRING, 6), 0, buf, &len) == -1);
  CHECK(Ferror == FNOSPACE);

  Ffree(fb);
}

TEST_CASE("occurrences, Foccur, Fdel, Fdelall", "[fml16]") {
  auto *fb = Falloc(16, 1024);
  REQUIRE(fb != nullptr);
  auto id = mk(FLD_LONG, 10);
  CHECK(Foccur(fb, id) == 0);
  for (long n = 1; n <= 3; n++) {
    REQUIRE(Fadd(fb, id, reinterpret_cast<char *>(&n), 0) == 1);
  }
  CHECK(Foccur(fb, id) == 3);
  CHECK(Fvall(fb, id, 2) == 3);
  CHECK(Fvals(fb, id, 0) != nullptr);

  // delete the middle occurrence, the rest slides down
  REQUIRE(Fdel(fb, id, 1) == 1);
  CHECK(Foccur(fb, id) == 2);
  CHECK(Fvall(fb, id, 1) == 3);
  CHECK(Fvall(fb, id, 0) == 1);
  CHECK(Fdel(fb, id, 5) == -1);
  CHECK(Ferror == FNOTPRES);

  // pinned on Oracle 12.2.2 and 22.1: Fdelall deletes every occurrence
  // but answers 1 (not the count); an absent field is -1/FNOTPRES
  CHECK(Fdelall(fb, id) == 1);
  CHECK(Foccur(fb, id) == 0);
  Ferror = 0;
  CHECK(Fdelall(fb, id) == -1);
  CHECK(Ferror == FNOTPRES);
  Ffree(fb);
}

TEST_CASE("Fchg changes in place and appends on new occurrences",
          "[fml16]") {
  auto *fb = Falloc(16, 1024);
  REQUIRE(fb != nullptr);
  auto id = mk(FLD_STRING, 20);
  REQUIRE(Fadd(fb, id, const_cast<char *>("first"), 0) == 1);
  REQUIRE(Fadd(fb, id, const_cast<char *>("second"), 0) == 1);

  // change in place, also shrinking
  REQUIRE(Fchg(fb, id, 0, const_cast<char *>("f"), 0) == 1);
  CHECK(strcmp(Fvals(fb, id, 0), "f") == 0);
  CHECK(strcmp(Fvals(fb, id, 1), "second") == 0);
  CHECK(Foccur(fb, id) == 2);

  // change on a fresh occurrence appends rather than failing
  REQUIRE(Fchg(fb, id, 2, const_cast<char *>("third"), 0) == 1);
  CHECK(Foccur(fb, id) == 3);
  CHECK(strcmp(Fvals(fb, id, 2), "third") == 0);

  // changing a missing field adds it
  auto other = mk(FLD_LONG, 21);
  long v = 9;
  REQUIRE(Fchg(fb, other, 0, reinterpret_cast<char *>(&v), 0) == 1);
  CHECK(Fvall(fb, other, 0) == 9);
  Ffree(fb);
}

TEST_CASE("Fsizeof/Fused/Finit", "[fml16]") {
  auto *fb = Falloc(16, 1024);
  REQUIRE(fb != nullptr);
  auto size = Fsizeof(fb);
  REQUIRE(size >= 1024);
  auto empty_used = Fused(fb);
  REQUIRE(Fused(fb) < size);
  long v = 42;
  REQUIRE(Fadd(fb, mk(FLD_LONG, 30), reinterpret_cast<char *>(&v), 0) == 1);
  CHECK(Fused(fb) > empty_used);
  CHECK(Fused(fb) < size);

  REQUIRE(Finit(fb, size) == 1);
  CHECK(Fsizeof(fb) == size);
  CHECK(Fused(fb) == empty_used);
  CHECK(Foccur(fb, mk(FLD_LONG, 30)) == 0);
  Ffree(fb);
}

TEST_CASE("Ferror is set on failures and Fstrerror covers the codes",
          "[fml16]") {
  auto *fb = Falloc(16, 256);
  REQUIRE(fb != nullptr);
  Ferror = 0;
  char buf[8];
  FLDLEN len = sizeof(buf);
  CHECK(Fget(fb, mk(FLD_LONG, 40), 0, buf, &len) == -1);
  CHECK(Ferror == FNOTPRES);

  Ferror = 0;
  CHECK(Fadd(nullptr, mk(FLD_LONG, 40), buf, 0) == -1);
  CHECK(Ferror != 0);

  Ferror = 0;
  // Fmkfldid masks the type to 3 bits, so an invalid type is built raw:
  // type 7 has no meaning in FML16
  auto bad = static_cast<FLDID>((7u << 13) | 40);
  CHECK(Fadd(fb, bad, buf, 0) == -1);
  CHECK(Ferror != 0);

  Ffree(fb);
}

TEST_CASE("Falloc rejects a size that overflows the 16-bit header",
          "[fml16]") {
  Ferror = 0;
  REQUIRE(Falloc(1, 65535) == nullptr);
  REQUIRE(Ferror == FEINVAL);
}

TEST_CASE("F16to32/F32to16 in-place conversion roundtrip", "[fml16]") {
  auto *fb = Falloc(16, 1024);
  REQUIRE(fb != nullptr);
  short s = -3;
  REQUIRE(Fadd(fb, mk(FLD_SHORT, 1), reinterpret_cast<char *>(&s), 0) == 1);
  REQUIRE(Fadd(fb, mk(FLD_STRING, 2), const_cast<char *>("swap"), 0) == 1);
  long l = 777;
  REQUIRE(Fadd(fb, mk(FLD_LONG, 2), reinterpret_cast<char *>(&l), 0) == 1);

  auto *fb32 = Falloc32(16, 2048);
  REQUIRE(fb32 != nullptr);
  REQUIRE(F16to32(fb32, fb) == 1);
  FLDLEN32 len = 0;
  auto *p32 = Ffind32(fb32, Fmkfldid32(FLD_LONG, 2), 0, &len);
  REQUIRE(p32 != nullptr);
  CHECK(repack<long>(p32) == 777);
  CHECK(Ffind32(fb32, Fmkfldid32(FLD_STRING, 2), 0, nullptr) != nullptr);
  CHECK(Foccur32(fb32, Fmkfldid32(FLD_SHORT, 1)) == 1);

  auto *back = Falloc(16, 1024);
  REQUIRE(back != nullptr);
  REQUIRE(F32to16(back, fb32) == 1);
  CHECK(Fvall(back, mk(FLD_LONG, 2), 0) == 777);
  CHECK(strcmp(Fvals(back, mk(FLD_STRING, 2), 0), "swap") == 0);
  CHECK(Fvall(back, mk(FLD_SHORT, 1), 0) == -3);

  Ferror = 0;
  Ferror32 = 0;
  CHECK(F16to32(nullptr, fb) == -1);
  CHECK(F32to16(nullptr, fb32) == -1);

  Ffree(back);
  Ffree32(fb32);
  Ffree(fb);
}

TEST_CASE("F32to16 rejects nested buffers without truncating their type",
          "[fml16]") {
  auto *inner = Falloc32(1, 128);
  auto *outer = Falloc32(2, 512);
  auto *out = Falloc(2, 512);
  REQUIRE(inner != nullptr);
  REQUIRE(outer != nullptr);
  REQUIRE(out != nullptr);
  REQUIRE(Fadd32(outer, Fmkfldid32(FLD_FML32, 1),
                 reinterpret_cast<char *>(inner), 0) == 1);
  Ferror = 0;
  REQUIRE(F32to16(out, outer) == -1);
  REQUIRE((Ferror == FBADFLD || Ferror == FNOSPACE));
  REQUIRE(Foccur(out, mk(FLD_STRING, 1)) == 0);
  Ffree(out);
  Ffree32(outer);
  Ffree32(inner);
}

TEST_CASE("CF* counted variants mirror the plain calls", "[fml16]") {
  auto *fb = Falloc(16, 512);
  REQUIRE(fb != nullptr);
  long v = 5150;
  REQUIRE(CFadd(fb, mk(FLD_LONG, 50), reinterpret_cast<char *>(&v),
                sizeof(v), FLD_LONG) == 1);
  FLDLEN len = sizeof(v);
  long out = 0;
  REQUIRE(CFget(fb, mk(FLD_LONG, 50), 0, reinterpret_cast<char *>(&out),
                &len, FLD_LONG) == 1);
  CHECK(out == 5150);
  len = 0;
  auto *p = CFfind(fb, mk(FLD_LONG, 50), 0, &len, FLD_LONG);
  REQUIRE(p != nullptr);
  CHECK(repack<long>(p) == 5150);
  CHECK(len == sizeof(v));
  Ffree(fb);
}

TEST_CASE("Fldid resolves names through the field tables", "[fml16]") {
  Ferror = 0;
  FLDID id = Fldid(const_cast<char *>("NAME"));
  REQUIRE(id != BADFLDID);
  CHECK(Fldtype(id) == FLD_STRING);
  // table numbers are relative to the last *base directive: 205 + 30
  CHECK(Fldno(id) == 235);
  Ferror = 0;
  CHECK(Fldid(const_cast<char *>("NO_SUCH_FIELD_XYZ")) == BADFLDID);
  CHECK(Ferror == FBADNAME);
}

TEST_CASE("tpalloc FML buffers are fielded buffers", "[fml16]") {
  auto *buf = tpalloc(const_cast<char *>("FML"), nullptr, 0);
  REQUIRE(buf != nullptr);
  char type[16] = {0};
  char subtype[16] = {0};
  // pinned on Oracle 12.2.2: tptypes answers the allocated size, and
  // a default FML buffer is 1024 bytes
  REQUIRE(tptypes(buf, type, subtype) == 1024);
  CHECK(strcmp(type, "FML") == 0);

  auto *fb = reinterpret_cast<FBFR *>(buf);
  long v = 314;
  REQUIRE(Fadd(fb, mk(FLD_LONG, 60), reinterpret_cast<char *>(&v), 0) == 1);
  CHECK(Fvall(fb, mk(FLD_LONG, 60), 0) == 314);

  auto * grown = tprealloc(buf, 4 * 1024);
  REQUIRE(grown != nullptr);
  CHECK(Fvall(reinterpret_cast<FBFR *>(grown), mk(FLD_LONG, 60), 0) == 314);
  tpfree(grown);
}

TEST_CASE("Ftype", "[fml16]") {
  REQUIRE(std::string(Ftype(Fmkfldid(FLD_STRING, 5))) == "string");
  REQUIRE(std::string(Ftype(Fmkfldid(FLD_CARRAY, 5))) == "carray");
  // reserved type 7 fails NULL + FTYPERR, built directly: the
  // platform's Fmkfldid rejects it first and answers 0 (a function
  // with validation, where fuxedo's is a plain packing macro)
  Ferror = 42;
  REQUIRE(Ftype((FLDID)((7 << 13) | 5)) == nullptr);
  REQUIRE(Ferror == FTYPERR);
}

TEST_CASE("Finit floor, default size and function exports", "[fml16]") {
  auto fb = (FBFR *)tpalloc(const_cast<char *>("FML"), nullptr, 0);
  REQUIRE(fb != nullptr);
  // tpalloc with size 0 gives the type's 1024-byte default (pinned on
  // 12.2.2, same tmtypesw dfltsize as FML32)
  REQUIRE(Fsizeof(fb) == 1024);

  // the platform refuses Finit below its own 12-byte header
  REQUIRE(Finit(fb, 11) == -1);
  REQUIRE(Finit(fb, 12) == 1);
  tpfree(reinterpret_cast<char *>(fb));

  // Fldtype and Fldno are real exported functions in the platform
  // ABI, not macros: taking their address must compile
  int (*ft)(FLDID) = Fldtype;
  FLDOCC (*fn)(FLDID) = Fldno;
  auto id = Fmkfldid(FLD_LONG, 3);
  REQUIRE(ft(id) == FLD_LONG);
  REQUIRE(fn(id) == 3);
}

TEST_CASE("16-bit field boundary values", "[fml16]") {
  auto fb = Falloc(8, 1024);
  REQUIRE(fb != nullptr);
  auto S = Fmkfldid(FLD_SHORT, 1);
  auto L = Fmkfldid(FLD_LONG, 2);

  short s = SHRT_MIN;
  REQUIRE(Fadd(fb, S, reinterpret_cast<char *>(&s), 0) == 1);
  s = SHRT_MAX;
  REQUIRE(Fadd(fb, S, reinterpret_cast<char *>(&s), 0) == 1);
  long l = LONG_MAX;
  REQUIRE(Fadd(fb, L, reinterpret_cast<char *>(&l), 0) == 1);
  l = LONG_MIN;
  REQUIRE(Fadd(fb, L, reinterpret_cast<char *>(&l), 0) == 1);

  FLDLEN len = sizeof(s);
  REQUIRE(Fget(fb, S, 0, reinterpret_cast<char *>(&s), &len) == 1);
  REQUIRE(s == SHRT_MIN);
  len = sizeof(s);
  REQUIRE(Fget(fb, S, 1, reinterpret_cast<char *>(&s), &len) == 1);
  REQUIRE(s == SHRT_MAX);
  len = sizeof(l);
  REQUIRE(Fget(fb, L, 0, reinterpret_cast<char *>(&l), &len) == 1);
  REQUIRE(l == LONG_MAX);
  len = sizeof(l);
  REQUIRE(Fget(fb, L, 1, reinterpret_cast<char *>(&l), &len) == 1);
  REQUIRE(l == LONG_MIN);

  Ffree(fb);
}

TEST_CASE("tpexport narrows FLD_LONG to 32 bits", "[fml16]") {
  auto *fb = (FBFR *)tpalloc((char *)"FML", (char *)"*", 2048);
  REQUIRE(fb != nullptr);
  auto *copy = (FBFR *)tpalloc((char *)"FML", (char *)"*", 2048);
  REQUIRE(copy != nullptr);

  // same 32-bit wire encoding as FML32; the import extension differs
  // by platform version (12.x sign, 22.x zero - pinned on 12.2.2 and
  // 22.1.1), detected from the -1 round trip
  FLDID id = mk(FLD_LONG, 21);
  long minus_one = -1L;
  REQUIRE(Fchg(fb, id, 0, reinterpret_cast<char *>(&minus_one), 0) == 1);
  char ostr[4 * 1024];
  long olen = sizeof(ostr);
  REQUIRE(tpexport((char *)fb, 0, ostr, &olen, 0) == 1);
  long ilen = 0;
  REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen, 0) !=
          -1);
  long v = 0;
  FLDLEN len = 0;
  REQUIRE(Fget(copy, id, 0, reinterpret_cast<char *>(&v), &len) == 1);
  REQUIRE((v == -1L || v == 4294967295L));
  bool zero_extend = v == 4294967295L;
  REQUIRE(Fdel(fb, id, 0) == 1);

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
    REQUIRE(Fchg(fb, id, 0, reinterpret_cast<char *>(&c.in), 0) == 1);
    olen = sizeof(ostr);
    REQUIRE(tpexport((char *)fb, 0, ostr, &olen, 0) == 1);
    ilen = 0;
    REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen, 0) !=
            -1);
    v = 0;
    len = 0;
    REQUIRE(Fget(copy, id, 0, reinterpret_cast<char *>(&v), &len) == 1);
    REQUIRE(v == (zero_extend ? c.zero : c.sign));
    REQUIRE(Fdel(fb, id, 0) == 1);
  }

  // wider values: 12.x fails the export, 22.x truncates and
  // zero-extends
  for (long bad : {4294967296L, -2147483649L, 4886718345L}) {
    REQUIRE(Fchg(fb, id, 0, reinterpret_cast<char *>(&bad), 0) == 1);
    olen = sizeof(ostr);
    int rc = tpexport((char *)fb, 0, ostr, &olen, 0);
    if (zero_extend) {
      REQUIRE(rc == 1);
      ilen = 0;
      REQUIRE(tpimport(ostr, olen, reinterpret_cast<char **>(&copy), &ilen,
                       0) != -1);
      v = 0;
      len = 0;
      REQUIRE(Fget(copy, id, 0, reinterpret_cast<char *>(&v), &len) == 1);
      REQUIRE(v == static_cast<long>(static_cast<uint32_t>(bad)));
    } else {
      REQUIRE(rc == -1);
      REQUIRE(tperrno == TPESYSTEM);
    }
    REQUIRE(Fdel(fb, id, 0) == 1);
  }

  tpfree((char *)fb);
  tpfree((char *)copy);
}

TEST_CASE("Fwrite/Fread binary round-trip", "[fml16]") {
  auto *fb = Falloc(16, 2048);
  REQUIRE(fb != nullptr);
  long lv = 987654;
  REQUIRE(Fadd(fb, mk(FLD_LONG, 2), reinterpret_cast<char *>(&lv), 0) == 1);
  REQUIRE(Fadd(fb, mk(FLD_STRING, 6), const_cast<char *>("roundtrip"), 0) ==
          1);

  FILE *tmp = tmpfile();
  REQUIRE(tmp != nullptr);
  // pinned on Oracle 12.2.2: success answers 1
  REQUIRE(Fwrite(fb, tmp) == 1);
  rewind(tmp);

  auto *copy = Falloc(16, 2048);
  REQUIRE(copy != nullptr);
  REQUIRE(Fread(copy, tmp) == 1);
  fclose(tmp);

  CHECK(Fvall(copy, mk(FLD_LONG, 2), 0) == 987654);
  auto *s = Ffind(copy, mk(FLD_STRING, 6), 0, nullptr);
  REQUIRE(s != nullptr);
  CHECK(std::string(s) == "roundtrip");
  Ffree(fb);
  Ffree(copy);
}

TEST_CASE("Fread rejects garbage and reports end of input", "[fml16]") {
  auto *fb = Falloc(16, 512);
  REQUIRE(fb != nullptr);
  FILE *tmp = tmpfile();
  REQUIRE(tmp != nullptr);
  fputs("not a buffer dump at all", tmp);
  rewind(tmp);
  Ferror = 0;
  CHECK(Fread(fb, tmp) == -1);
  CHECK(Ferror != 0);
  fclose(tmp);
  Ffree(fb);
}

TEST_CASE("Ffprint prints name and value per occurrence", "[fml16]") {
  auto name_id = Fldid(const_cast<char *>("NAME"));
  REQUIRE(name_id != BADFLDID);
  auto *fb = Falloc(16, 2048);
  REQUIRE(fb != nullptr);
  REQUIRE(Fadd(fb, name_id, const_cast<char *>("Ada"), 0) == 1);
  REQUIRE(Fadd(fb, name_id, const_cast<char *>("Grace"), 0) == 1);
  long lv = 42;
  REQUIRE(Fadd(fb, mk(FLD_LONG, 2), reinterpret_cast<char *>(&lv), 0) == 1);

  FILE *tmp = tmpfile();
  REQUIRE(tmp != nullptr);
  REQUIRE(Ffprint(fb, tmp) == 1);
  fflush(tmp);
  rewind(tmp);
  std::string out;
  char buf[256];
  while (fgets(buf, sizeof(buf), tmp) != nullptr) {
    out += buf;
  }
  fclose(tmp);
  // one NAME<TAB>value line per occurrence, in insertion order
  auto first = out.find("NAME\tAda\n");
  auto second = out.find("NAME\tGrace\n");
  REQUIRE(first != std::string::npos);
  REQUIRE(second != std::string::npos);
  CHECK(first < second);
  Ffree(fb);
}

TEST_CASE("Fstrerror uses the catalog strings", "[fml16]") {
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
  };
  for (int err = 0; err <= 20; err++) {
    REQUIRE(strcmp(Fstrerror(err), table[err]) == 0);
  }
  REQUIRE(strlen(Fstrerror(21)) == 0);
  REQUIRE(strlen(Fstrerror(666)) == 0);
}

TEST_CASE("Fextread builds all base field types", "[fml16]") {
  FILE *f = tmpfile();
  REQUIRE(f != nullptr);
  fprintf(f,
          "fld_short\t-7\n"
          "fld_long\t123456\n"
          "fld_char\tx\n"
          "fld_float\t1.5\n"
          "fld_double\t-2.25\n"
          "fld_string\thello\n"
          "fld_carray\t\\01\\02\n"
          "\n");
  rewind(f);
  auto *fb = Falloc(16, 2048);
  auto ext_rc = Fextread(fb, f);
  fclose(f);
  REQUIRE(ext_rc == 1);

  short sv = 0;
  FLDLEN len = sizeof(sv);
  REQUIRE(Fget(fb, mk(FLD_SHORT, 100), 0, reinterpret_cast<char *>(&sv), &len) == 1);
  REQUIRE(sv == -7);
  long lv = 0;
  len = sizeof(lv);
  REQUIRE(Fget(fb, mk(FLD_LONG, 101), 0, reinterpret_cast<char *>(&lv), &len) == 1);
  REQUIRE(lv == 123456);
  char cv = 0;
  len = 1;
  REQUIRE(Fget(fb, mk(FLD_CHAR, 102), 0, &cv, &len) == 1);
  REQUIRE(cv == 'x');
  float fv = 0;
  len = sizeof(fv);
  REQUIRE(Fget(fb, mk(FLD_FLOAT, 104), 0, reinterpret_cast<char *>(&fv), &len) == 1);
  REQUIRE(fv == 1.5f);
  double dv = 0;
  len = sizeof(dv);
  REQUIRE(Fget(fb, mk(FLD_DOUBLE, 103), 0, reinterpret_cast<char *>(&dv), &len) == 1);
  REQUIRE(dv == -2.25);
  char str[16] = {};
  len = sizeof(str);
  REQUIRE(Fget(fb, mk(FLD_STRING, 105), 0, str, &len) == 1);
  REQUIRE(std::string(str) == "hello");
  char bytes[2] = {};
  len = sizeof(bytes);
  REQUIRE(Fget(fb, mk(FLD_CARRAY, 106), 0, bytes, &len) == 1);
  REQUIRE(bytes[0] == 1);
  REQUIRE(bytes[1] == 2);
  Ffree(fb);
}

TEST_CASE("Fextread rejects unknown fields and unterminated input", "[fml16]") {
  auto *fb = Falloc(16, 1024);
  FILE *f = tmpfile();
  fprintf(f, "NO_SUCH_FIELD_XYZ\tvalue\n\n");
  rewind(f);
  REQUIRE(Fextread(fb, f) == -1);
  REQUIRE(Ferror == FBADNAME);
  fclose(f);

  f = tmpfile();
  fprintf(f, "fld_short\t2\n");
  rewind(f);
  REQUIRE(Fextread(fb, f) == -1);
  REQUIRE(Ferror == FSYNTAX);
  fclose(f);
  Ffree(fb);
}

TEST_CASE("Fextread accepts an empty buffer and rejects nested FML32", "[fml16]") {
  auto *fb = Falloc(16, 1024);
  FILE *f = tmpfile();
  fprintf(f, "\n");
  rewind(f);
  REQUIRE(Fextread(fb, f) == 1);
  REQUIRE(Foccur(fb, mk(FLD_SHORT, 1)) == 0);
  fclose(f);

  f = tmpfile();
  fprintf(f, "FFML32\t\n\tfld_short\t2\n\n\n");
  rewind(f);
  REQUIRE(Fextread(fb, f) == -1);
  REQUIRE(Ferror == FBADNAME);
  fclose(f);
  Ffree(fb);
}


TEST_CASE("common FML16 comparison retrieval and CF conversion APIs",
          "[fml16]") {
  auto *a = Falloc(8, 2048);
  auto *b = Falloc(8, 2048);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);
  auto lid = Fmkfldid(FLD_LONG, 1);
  auto sid = Fmkfldid(FLD_STRING, 2);
  long one = 11, two = 22;
  REQUIRE(Fappend(a, lid, reinterpret_cast<char *>(&one), 0) == 1);
  REQUIRE(Fappend(a, sid, const_cast<char *>("123"), 0) == 1);
  REQUIRE(Fappend(a, lid, reinterpret_cast<char *>(&two), 0) == 1);
  REQUIRE(Fappend(a, sid, const_cast<char *>("456"), 0) == 1);
  REQUIRE(Findex(a, 0) == 1);
  REQUIRE(Fadd(b, lid, reinterpret_cast<char *>(&one), 0) == 1);
  REQUIRE(Fadd(b, sid, const_cast<char *>("123"), 0) == 1);
  REQUIRE(Fadd(b, lid, reinterpret_cast<char *>(&two), 0) == 1);
  REQUIRE(Fadd(b, sid, const_cast<char *>("456"), 0) == 1);
  REQUIRE(Fcmp(a, b) == 0);
  REQUIRE(Fdel(b, sid, 1) == 1);
  REQUIRE(Fcmp(a, b) == 1);
  REQUIRE(Fadd(b, sid, const_cast<char *>("457"), 0) == 1);
  REQUIRE(Fcmp(a, b) == -1);

  FLDOCC occ = 0;
  char text[16] = {};
  FLDLEN len = sizeof(text);
  REQUIRE(Fgetlast(a, sid, &occ, text, &len) == 1);
  REQUIRE(occ == 1);
  REQUIRE(len == 4);
  REQUIRE(std::string(text) == "456");

  len = 25;
  auto raw = Fgetalloc(a, sid, 0, &len);
  REQUIRE(raw != nullptr);
  REQUIRE(len == 4);
  REQUIRE(std::string(raw) == "123");
  free(raw);
  len = 25;
  auto converted = CFgetalloc(a, sid, 0, FLD_LONG, &len);
  REQUIRE(converted != nullptr);
  REQUIRE(len == 33);
  REQUIRE(*reinterpret_cast<long *>(converted) == 123);
  free(converted);

  REQUIRE(CFchg(a, lid, 0, const_cast<char *>("7"), 0, FLD_STRING) == 1);
  REQUIRE(Fvall(a, lid, 0) == 7);
  REQUIRE(CFadd(a, sid, reinterpret_cast<char *>(&one), 0, FLD_LONG) == 1);
  REQUIRE(Ffindocc(a, sid, const_cast<char *>("11"), 0) == 2);
  REQUIRE(CFfindocc(a, sid, reinterpret_cast<char *>(&one), 0, FLD_LONG) == 2);
  len = sizeof(text);
  REQUIRE(CFget(a, sid, 2, text, &len, FLD_STRING) == 1);
  REQUIRE(std::string(text) == "11");
  len = 0;
  auto number = CFfind(a, sid, 2, &len, FLD_LONG);
  REQUIRE(number != nullptr);
  REQUIRE(*reinterpret_cast<long *>(number) == 11);
  REQUIRE(len == sizeof(long));

  auto *sum_buffer = Falloc(1, 128);
  REQUIRE(sum_buffer != nullptr);
  REQUIRE(Fadd(sum_buffer, Fmkfldid(FLD_STRING, 10),
               const_cast<char *>("123"), 0) == 1);
  auto chksum = Fchksum(sum_buffer);
  REQUIRE(Fchksum(sum_buffer) == chksum);
  REQUIRE(Fchg(sum_buffer, Fmkfldid(FLD_STRING, 10), 0,
               const_cast<char *>("124"), 0) == 1);
  // The checksum covers in-memory record bytes, so the absolute value is
  // platform-specific; stability and sensitivity must hold everywhere.
  REQUIRE(Fchksum(sum_buffer) != chksum);
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  REQUIRE(chksum == -11658);
  REQUIRE(Fchksum(sum_buffer) == -11657);
#endif
  Ffree(sum_buffer);
  Ffree(b);
  Ffree(a);
}


TEST_CASE("FML16 iteration projection joins and buffer operations", "[fml16]") {
  auto *src = Falloc(16, 4096);
  auto *dest = Falloc(16, 4096);
  REQUIRE(src != nullptr);
  REQUIRE(dest != nullptr);
  auto one = Fmkfldid(FLD_LONG, 1);
  auto two = Fmkfldid(FLD_STRING, 2);
  auto three = Fmkfldid(FLD_STRING, 3);
  long ten = 10, twenty = 20, ninety_nine = 99, five = 5;
  REQUIRE(Fadd(src, one, reinterpret_cast<char *>(&ten), 0) == 1);
  REQUIRE(Fadd(src, two, const_cast<char *>("a"), 0) == 1);
  REQUIRE(Fadd(src, one, reinterpret_cast<char *>(&twenty), 0) == 1);
  REQUIRE(Fadd(src, two, const_cast<char *>("b"), 0) == 1);
  long old = 1;
  REQUIRE(Fadd(dest, one, reinterpret_cast<char *>(&old), 0) == 1);
  REQUIRE(Fadd(dest, two, const_cast<char *>("old"), 0) == 1);
  REQUIRE(Fadd(dest, three, const_cast<char *>("remove"), 0) == 1);

  REQUIRE(Fupdate(dest, src) == 1);
  REQUIRE(Fvall(dest, one, 0) == 10);
  REQUIRE(Fvall(dest, one, 1) == 20);
  REQUIRE(std::string(Ffinds(dest, three, 0)) == "remove");
  REQUIRE(Fconcat(dest, src) == 1);
  REQUIRE(Foccur(dest, one) == 4);
  REQUIRE(Foccur(dest, two) == 4);
  REQUIRE(Fnum(dest) == 9);
  REQUIRE(Flen(dest, two, 1) == 2);
  REQUIRE(Fpres(dest, two, 1) == 1);
  REQUIRE(Funused(dest) >= 0);

  auto *replacement = Falloc(4, 512);
  REQUIRE(replacement != nullptr);
  REQUIRE(Fadd(replacement, one, reinterpret_cast<char *>(&ninety_nine), 0) == 1);
  REQUIRE(Fojoin(dest, replacement) == 1);
  REQUIRE(Fvall(dest, one, 0) == 99);
  REQUIRE(Foccur(dest, three) == 1);

  REQUIRE(Finit(replacement, Fsizeof(replacement)) == 1);
  REQUIRE(Fadd(replacement, one, reinterpret_cast<char *>(&five), 0) == 1);
  REQUIRE(Fjoin(dest, replacement) == 1);
  REQUIRE(Fnum(dest) == 1);
  REQUIRE(Fvall(dest, one, 0) == 5);

  REQUIRE(Fadd(dest, two, const_cast<char *>("keep"), 0) == 1);
  REQUIRE(Fadd(dest, three, const_cast<char *>("drop"), 0) == 1);
  FLDID keep[] = {two, BADFLDID};
  REQUIRE(Fproj(dest, keep) == 1);
  REQUIRE(Fnum(dest) == 1);
  REQUIRE(std::string(Ffinds(dest, two, 0)) == "keep");

  REQUIRE(Fadd(dest, two, const_cast<char *>("last"), 0) == 1);
  FLDOCC occ = 0;
  FLDLEN len = 0;
  REQUIRE(std::string(Ffindlast(dest, two, &occ, &len)) == "last");
  REQUIRE(occ == 1);
  REQUIRE(len == 5);
  REQUIRE(Fdelete(dest, keep) == 1);
  REQUIRE(Fnum(dest) == 0);

  auto *copy = Falloc(16, 4096);
  REQUIRE(copy != nullptr);
  REQUIRE(Fcpy(copy, src) == 1);
  REQUIRE(Fcmp(copy, src) == 0);
  auto *raw = Falloc(16, 4096);
  REQUIRE(raw != nullptr);
  REQUIRE(Fmove(reinterpret_cast<char *>(raw), src) == 1);
  REQUIRE(Fcmp(raw, src) == 0);
  REQUIRE(Fprojcpy(copy, src, keep) == 1);
  REQUIRE(Fnum(copy) == 2);
  copy = Frealloc(copy, 32, 8192);
  REQUIRE(copy != nullptr);
  REQUIRE(Foccur(copy, two) == 2);
  REQUIRE(Fneeded(1, 16) > 0);

  FLDID id = FIRSTFLDID;
  occ = 0;
  int count = 0;
  while (Fnext(src, &id, &occ, nullptr, nullptr) == 1) count++;
  REQUIRE(count == 4);
  REQUIRE(Fname(mk(FLD_STRING, 235)) != nullptr);
  REQUIRE(std::string(Fname(mk(FLD_STRING, 235))) == "NAME");

  Ffree(raw);
  Ffree(copy);
  Ffree(replacement);
  Ffree(dest);
  Ffree(src);
}

TEST_CASE("FML16 string helpers and expression evaluation", "[fml16]") {
  auto *fb = Falloc(8, 2048);
  REQUIRE(fb != nullptr);
  auto sid = Fmkfldid(FLD_STRING, 235);
  auto lid = Fmkfldid(FLD_LONG, 21);
  long number = 42;
  REQUIRE(Fadds(fb, sid, const_cast<char *>("hello")) == 1);
  REQUIRE(Fadd(fb, lid, reinterpret_cast<char *>(&number), 0) == 1);
  REQUIRE(std::string(Ffinds(fb, sid, 0)) == "hello");
  char text[16] = {};
  REQUIRE(Fgets(fb, sid, 0, text) == 1);
  REQUIRE(std::string(text) == "hello");
  FLDLEN extra = 4;
  auto allocated = Fgetsa(fb, sid, 0, &extra);
  REQUIRE(allocated != nullptr);
  REQUIRE(std::string(allocated) == "hello");
  REQUIRE(extra == 10);
  free(allocated);
  REQUIRE(Fchgs(fb, sid, 0, const_cast<char *>("changed")) == 1);
  REQUIRE(std::string(Ffinds(fb, sid, 0)) == "changed");

  auto *tree = Fboolco(const_cast<char *>("NAME == 'changed' && FLONG * 2 == 84"));
  REQUIRE(tree != nullptr);
  REQUIRE(Fboolev(fb, tree) == 1);
  auto *numeric = Fboolco(const_cast<char *>("FLONG * 2"));
  REQUIRE(numeric != nullptr);
  REQUIRE(Ffloatev(fb, numeric) == 84);
  FILE *out = tmpfile();
  REQUIRE(out != nullptr);
  Fboolpr(tree, out);
  fclose(out);
  free(numeric);
  free(tree);
  FLDLEN len = 0;
  auto converted = Ftypcvt(&len, FLD_LONG, const_cast<char *>("42"),
                           FLD_STRING, 0);
  REQUIRE(converted != nullptr);
  REQUIRE(*reinterpret_cast<long *>(converted) == 42);
  REQUIRE(len == sizeof(long));
  Ffree(fb);
}

TEST_CASE("system fields are loaded from udataobj", "[fml16]") {
  const char *old = getenv("TUXDIR");
  const char *srcdir = getenv("FUXEDO_SRCDIR");
  setenv("TUXDIR", srcdir != nullptr ? srcdir : old != nullptr ? old : ".", 1);
  CHECK(Fldid(const_cast<char *>("INITMSK")) == 40961);
  CHECK(Fldid(const_cast<char *>("CURSID")) == 8194);
  CHECK(Fldid(const_cast<char *>("SRVCNM")) == 40968);
  CHECK(Fldid(const_cast<char *>("UPDTMOD")) == 7);
  CHECK(Fldid(const_cast<char *>("VALONENTRY")) == 40979);
  CHECK(Fldid(const_cast<char *>("NOT_A_SYSTEM_FIELD")) == BADFLDID);
  if (old == nullptr) {
    unsetenv("TUXDIR");
  } else {
    setenv("TUXDIR", old, 1);
  }
}

TEST_CASE("buffer introspection and index family", "[fml16]") {
  auto *fb = Falloc(50, 2048);
  REQUIRE(fb != nullptr);

  REQUIRE(Fielded(fb) == 1);
  long not_buf = 0;
  REQUIRE(Fielded(reinterpret_cast<FBFR *>(&not_buf)) == 0);

  auto lid = Fmkfldid(FLD_LONG, 150);
  auto sid = Fmkfldid(FLD_STRING, 151);
  long v = 1;
  REQUIRE(Fadd(fb, lid, reinterpret_cast<char *>(&v), 0) == 1);
  REQUIRE(Fadd(fb, lid, reinterpret_cast<char *>(&v), 0) == 1);
  REQUIRE(Fadd(fb, sid, const_cast<char *>("x"), 0) == 1);

  // the index family mirrors the FML32 pins in fml32.cpp; Fidxused is
  // the space the index occupies, still zero with nothing indexed
  REQUIRE(Fidxused(fb) == 0);
  REQUIRE(Findex(fb, 16) == 1);
  REQUIRE(Fidxused(fb) == 0);
  REQUIRE(Funindex(fb) == 0);
  REQUIRE(Fidxused(fb) == 0);
  REQUIRE(Frstrindex(fb, 16) == 1);

  // Fprint renders to stdout: the rc is the portable pin
  REQUIRE(Fprint(fb) == 1);
  Ffree(fb);
}
