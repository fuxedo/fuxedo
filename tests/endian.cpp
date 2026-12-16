// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Byte-order conversion for buffers imported from a peer of the other
// endianness (big-iron BBL, Linux workstation client). The receiver
// converts; the buffer magic doubles as the endianness marker. The
// golden blobs below are assembled with explicit big-endian writers,
// independent of the production walker, so the tests anchor the wire
// bytes rather than the implementation.

#include "test-runner.h"

#include <cstring>
#include <vector>
#include <string>

#include <atmi.h>
#include <fml.h>
#include <fml32.h>

namespace {

struct be {
  std::vector<char> b;
  void u16(uint16_t v) {
    b.push_back(static_cast<char>(v >> 8));
    b.push_back(static_cast<char>(v & 0xff));
  }
  void u32(uint32_t v) {
    u16(static_cast<uint16_t>(v >> 16));
    u16(static_cast<uint16_t>(v & 0xffff));
  }
  void u64(uint64_t v) {
    u32(static_cast<uint32_t>(v >> 32));
    u32(static_cast<uint32_t>(v & 0xffffffffu));
  }
  void raw(const char *p, size_t n) { b.insert(b.end(), p, p + n); }
  void pad4(size_t from) {
    while ((b.size() - from) % 4) {
      b.push_back(0);
    }
  }
  void pad2(size_t from) {
    if ((b.size() - from) % 2) {
      b.push_back(0);
    }
  }
};

constexpr uint32_t f32id(int type, long num) {
  return (static_cast<uint32_t>(type) << 25) | static_cast<uint32_t>(num);
}

// tpmem wire prefix: type[16] + subtype[16]
void wire_prefix(be &w, const char *type) {
  char t[16] = {};
  char st[16] = {};
  strncpy(t, type, sizeof(t) - 1);
  w.raw(t, sizeof(t));
  w.raw(st, sizeof(st));
}

}  // namespace

TEST_CASE("tpimport converts a big-endian FML32 buffer", "[endian]") {
  be w;
  wire_prefix(w, "FML32");

  // big-endian FML32: magic "FUX2" as a BE uint32, then len/buflen,
  // a long field (id, 8-byte value) and a string field (id, flen,
  // data padded to 4)
  size_t hdr = w.b.size();
  w.u32(0x46555832u);  // MAGIC in big-endian order
  size_t len_at = w.b.size();
  w.u32(0);            // len, patched below
  w.u32(1024);         // buflen
  w.u32(f32id(1, 7));  // FLD_LONG num 7
  w.u64(0x1122334455667788ull);
  w.u32(f32id(5, 9));  // FLD_STRING num 9
  w.u32(8);            // flen: "be-data" + NUL
  w.raw("be-data", 8);
  size_t end = w.b.size();
  uint32_t len = static_cast<uint32_t>(end - hdr);
  memcpy(&w.b[len_at], "\0\0\0\0", 4);
  w.b[len_at] = static_cast<char>(len >> 24);
  w.b[len_at + 1] = static_cast<char>((len >> 16) & 0xff);
  w.b[len_at + 2] = static_cast<char>((len >> 8) & 0xff);
  w.b[len_at + 3] = static_cast<char>(len & 0xff);

  char *buf = tpalloc(const_cast<char *>("CARRAY"), nullptr,
                      static_cast<long>(w.b.size()) + 1024);
  REQUIRE(buf != nullptr);
  long olen = 0;
  REQUIRE(tpimport(w.b.data(), static_cast<long>(w.b.size()), &buf, &olen,
                   0) != -1);

  FLDID32 fl = Fmkfldid32(FLD_LONG, 7);
  long lv = 0;
  REQUIRE(CFget32(reinterpret_cast<FBFR32 *>(buf), fl, 0,
                  reinterpret_cast<char *>(&lv), nullptr, FLD_LONG) != -1);
  REQUIRE(lv == 0x1122334455667788L);

  FLDID32 fs = Fmkfldid32(FLD_STRING, 9);
  char sv[16] = {};
  FLDLEN32 sl = sizeof(sv);
  REQUIRE(CFget32(reinterpret_cast<FBFR32 *>(buf), fs, 0, sv, &sl,
                  FLD_STRING) != -1);
  REQUIRE(std::string(sv) == "be-data");

  tpfree(buf);
}

TEST_CASE("tpimport converts a big-endian FML16 buffer", "[endian]") {
  be w;
  wire_prefix(w, "FML");

  size_t hdr = w.b.size();
  w.u16(0xd8f1 ^ 0x0000);  // placeholder, patched below to swapped magic
  // fbfr16 magic is 0x5846 ("FX"); big-endian memory holds 58 46
  w.b[hdr] = 0x58;
  w.b[hdr + 1] = 0x46;
  size_t len_at = w.b.size();
  w.u16(0);     // len, patched below
  w.u16(512);   // buflen
  w.u16(static_cast<uint16_t>((1 << 13) | 5));  // FLD_LONG num 5
  w.u64(0x0102030405060708ull);
  w.u16(static_cast<uint16_t>((5 << 13) | 6));  // FLD_STRING num 6
  w.u16(4 + 3);                                 // totalsize: "be" + NUL
  w.raw("be", 3);
  w.pad2(hdr);
  uint16_t len = static_cast<uint16_t>(w.b.size() - hdr);
  w.b[len_at] = static_cast<char>(len >> 8);
  w.b[len_at + 1] = static_cast<char>(len & 0xff);

  char *buf = tpalloc(const_cast<char *>("CARRAY"), nullptr,
                      static_cast<long>(w.b.size()) + 1024);
  REQUIRE(buf != nullptr);
  long olen = 0;
  REQUIRE(tpimport(w.b.data(), static_cast<long>(w.b.size()), &buf, &olen,
                   0) != -1);

  long lv = Fvall(reinterpret_cast<FBFR *>(buf),
                  Fmkfldid(FLD_LONG, 5), 0);
  REQUIRE(lv == 0x0102030405060708L);
  char *sv = Ffind(reinterpret_cast<FBFR *>(buf), Fmkfldid(FLD_STRING, 6),
                   0, nullptr);
  REQUIRE(sv != nullptr);
  REQUIRE(std::string(sv) == "be");

  tpfree(buf);
}

TEST_CASE("host-order import is untouched and nested converts", "[endian]") {
  // a host-order export/import round trip must not be disturbed
  FBFR32 *outer = (FBFR32 *)tpalloc(const_cast<char *>("FML32"), nullptr, 4096);
  FBFR32 *inner = (FBFR32 *)tpalloc(const_cast<char *>("FML32"), nullptr, 1024);
  FLDID32 NEST = Fmkfldid32(FLD_FML32, 3);
  FLDID32 NUM = Fmkfldid32(FLD_LONG, 4);
  FLDID32 STR = Fmkfldid32(FLD_STRING, 5);
  long fortytwo = 42;
  REQUIRE(Fadd32(inner, NUM, reinterpret_cast<char *>(&fortytwo), 0) == 1);
  REQUIRE(Fadd32(outer, STR, const_cast<char *>("top"), 0) == 1);
  REQUIRE(Fadd32(outer, NEST, reinterpret_cast<char *>(inner), 0) == 1);

  std::vector<char> exp(16384);
  long elen = static_cast<long>(exp.size());
  REQUIRE(tpexport(reinterpret_cast<char *>(outer), 0, exp.data(), &elen,
                   TPEX_STRING) == 1);

  char *imp = tpalloc(const_cast<char *>("CARRAY"), nullptr, 8192);
  REQUIRE(imp != nullptr);
  long ilen = 0;
  REQUIRE(tpimport(exp.data(), elen, &imp, &ilen, TPEX_STRING) != -1);
  long lv = 0;
  FBFR32 *sub = reinterpret_cast<FBFR32 *>(
      Ffind32(reinterpret_cast<FBFR32 *>(imp), NEST, 0, nullptr));
  REQUIRE(sub != nullptr);
  REQUIRE(CFget32(sub, NUM, 0, reinterpret_cast<char *>(&lv), nullptr,
                  FLD_LONG) != -1);
  REQUIRE(lv == 42);

  tpfree(imp);
  tpfree(reinterpret_cast<char *>(outer));
  tpfree((char *)inner);
}

TEST_CASE("big-endian nested FML32 converts recursively", "[endian]") {
  // outer: one embedded FML32 field whose inner buffer holds a long;
  // every multi-byte value is big-endian on the wire
  be inner;
  size_t ih = inner.b.size();
  inner.u32(0x46555832u);
  size_t ilen_at = inner.b.size();
  inner.u32(0);
  inner.u32(0);  // embedded buflen == len (flat storage)
  inner.u32(f32id(1, 4));
  inner.u64(0x0a0b0c0d0e0f1011ull);
  uint32_t ilen = static_cast<uint32_t>(inner.b.size() - ih);
  inner.b[ilen_at] = static_cast<char>(ilen >> 24);
  inner.b[ilen_at + 1] = static_cast<char>((ilen >> 16) & 0xff);
  inner.b[ilen_at + 2] = static_cast<char>((ilen >> 8) & 0xff);
  inner.b[ilen_at + 3] = static_cast<char>(ilen & 0xff);
  // embedded buffers claim no spare room
  inner.b[ilen_at + 4] = inner.b[ilen_at];
  inner.b[ilen_at + 5] = inner.b[ilen_at + 1];
  inner.b[ilen_at + 6] = inner.b[ilen_at + 2];
  inner.b[ilen_at + 7] = inner.b[ilen_at + 3];

  be w;
  wire_prefix(w, "FML32");
  size_t hdr = w.b.size();
  w.u32(0x46555832u);
  size_t len_at = w.b.size();
  w.u32(0);
  w.u32(4096);
  w.u32(f32id(10, 3));  // FLD_FML32 num 3
  w.u32(static_cast<uint32_t>(inner.b.size() - ih));
  w.raw(inner.b.data(), inner.b.size());
  uint32_t len = static_cast<uint32_t>(w.b.size() - hdr);
  w.b[len_at] = static_cast<char>(len >> 24);
  w.b[len_at + 1] = static_cast<char>((len >> 16) & 0xff);
  w.b[len_at + 2] = static_cast<char>((len >> 8) & 0xff);
  w.b[len_at + 3] = static_cast<char>(len & 0xff);

  char *buf = tpalloc(const_cast<char *>("CARRAY"), nullptr,
                      static_cast<long>(w.b.size()) + 1024);
  REQUIRE(buf != nullptr);
  long olen = 0;
  REQUIRE(tpimport(w.b.data(), static_cast<long>(w.b.size()), &buf, &olen,
                   0) != -1);

  FBFR32 *sub = reinterpret_cast<FBFR32 *>(Ffind32(
      reinterpret_cast<FBFR32 *>(buf), Fmkfldid32(FLD_FML32, 3), 0, nullptr));
  REQUIRE(sub != nullptr);
  long lv = 0;
  REQUIRE(CFget32(sub, Fmkfldid32(FLD_LONG, 4), 0,
                  reinterpret_cast<char *>(&lv), nullptr, FLD_LONG) != -1);
  REQUIRE(lv == 0x0a0b0c0d0e0f1011L);

  tpfree(buf);
}
