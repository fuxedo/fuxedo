// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// API hardening: invalid arguments must fail cleanly (no crash) for the
// FML32, VIEW32, and XATMI entry points. Only safe invalid values are
// exercised - null pointers, -1/0, unknown names, bad flags - never
// dangling pointers. Runs against fuxedo and Oracle Tuxedo; assertions
// are tolerant where the platforms pin different error codes.

#include <catch.hpp>

#include <fml.h>
#include <fml32.h>
#include <tpadm.h>
#include <xatmi.h>
#include <xa.h>
#include <cstring>
#include <string>

#define DECONST(x) const_cast<char *>(x)

namespace {

FBFR32 *mkfbfr() {
  auto *fbfr = Falloc32(100, 100);
  REQUIRE(fbfr != nullptr);
  return fbfr;
}

// accepts the "invalid argument" Ferror codes seen across the
// platforms: FALIGNERR for null buffers (Oracle 12.2, probed),
// FNOTFLD on some paths, FEINVAL elsewhere
bool bad_args() {
  return Ferror32 == FALIGNERR || Ferror32 == FNOTFLD || Ferror32 == FEINVAL;
}

}  // namespace

TEST_CASE("FML32 argument validation", "[hardening]") {
  auto *fbfr = mkfbfr();
  auto NAME = Fldid32(DECONST("NAME"));
  char buf[64] = {};

  // null buffer
  REQUIRE(Fadd32(nullptr, NAME, DECONST("x"), 0) == -1);
  REQUIRE(bad_args());
  REQUIRE(Fchg32(nullptr, NAME, 0, DECONST("x"), 0) == -1);
  REQUIRE(Fget32(nullptr, NAME, 0, buf, nullptr) == -1);
  REQUIRE(Fdel32(nullptr, NAME, 0) == -1);
  REQUIRE(Foccur32(nullptr, NAME) == -1);
  REQUIRE(Fnext32(nullptr, nullptr, nullptr, nullptr, nullptr) == -1);
  REQUIRE(Fprint32(nullptr) == -1);
  REQUIRE(Fsizeof32(nullptr) == -1);
  REQUIRE(Fused32(nullptr) == -1);
  REQUIRE(Fchksum32(nullptr) == -1);

  // Fielded32 is a pure predicate (pinned on Oracle 22.1): 1 for a
  // live FML32 buffer, 0 for other typed buffers, never an error
  REQUIRE(Fielded32(nullptr) == 0);
  REQUIRE(Fielded32(fbfr) == 1);
  {
    char *strbuf = tpalloc(DECONST("STRING"), nullptr, 32);
    REQUIRE(Fielded32(reinterpret_cast<FBFR32 *>(strbuf)) == 0);
    tpfree(strbuf);
  }

  // bad field ids
  REQUIRE(Fadd32(fbfr, BADFLDID, DECONST("x"), 0) == -1);
  REQUIRE(Fadd32(fbfr, 0, DECONST("x"), 0) == -1);
  REQUIRE(Fget32(fbfr, BADFLDID, 0, buf, nullptr) == -1);

  // bad occurrence
  // a negative occurrence on Fchg32 appends (Fadd semantics), matching
  // the platform; Fdel32 with -1 fails (its Ferror is left unset there)
  REQUIRE(Fchg32(fbfr, NAME, -1, DECONST("x"), 0) == 1);
  REQUIRE(Foccur32(fbfr, NAME) == 1);
  REQUIRE(Fdel32(fbfr, NAME, -2) == -1);

  // null value where a value is required: Fadd/Fget reject it
  // null value where a value is required: Fadd rejects it
  REQUIRE(Fadd32(fbfr, NAME, nullptr, 0) == -1);

  // null value with null length is a presence check on the platform:
  // 1 when the field exists (this fbfr has NAME), -1 when it does not
  REQUIRE(Fget32(fbfr, NAME, 0, nullptr, nullptr) == 1);
  auto *fresh = mkfbfr();
  REQUIRE(Fget32(fresh, NAME, 0, nullptr, nullptr) == -1);
  Ffree32(fresh);

  // the CF* family the FmlWrapper-style bindings drive answers the
  // same contracts (pinned on Oracle 12.2.2; fuxedo's CFget32 used to
  // copy into a NULL buffer and segfault, and an unknown conversion
  // type used to answer FEBADOP where the platform answers FTYPERR)
  {
    auto id = Fmkfldid32(FLD_STRING, 160);
    auto *c = mkfbfr();
    REQUIRE(CFadd32(c, id, DECONST("v"), 0, FLD_STRING) == 1);
    REQUIRE(CFget32(c, id, 0, nullptr, nullptr, FLD_STRING) == 1);
    REQUIRE(CFget32(c, Fmkfldid32(FLD_STRING, 161), 0, nullptr, nullptr,
                    FLD_STRING) == -1);
    REQUIRE(CFget32(c, id, 0, nullptr, nullptr, 99) == -1);
    REQUIRE(Ferror32 == FTYPERR);
    Ffree32(c);
  }

  // the FML16 layer answers the same contracts (pinned on Oracle
  // 12.2.2; a customer's FinalizeOfeFee broke because the 16-bit
  // Fget presence probe returned -1/FNOSPACE there while the field
  // was present, driving a post-the-marker branch)
  {
    auto id = Fmkfldid(FLD_STRING, 150);
    auto *f16 = static_cast<FBFR *>(Falloc(10, 200));
    REQUIRE(Fadd(f16, id, DECONST("v"), 0) == 1);
    REQUIRE(Fget(f16, id, 0, nullptr, nullptr) == 1);
    REQUIRE(Fget(f16, Fmkfldid(FLD_STRING, 151), 0, nullptr, nullptr) ==
            -1);
    // Fchg with a NULL value deletes the occurrence: 1 on success,
    // -1/FNOTPRES when absent
    REQUIRE(Fchg(f16, id, 0, nullptr, 0) == 1);
    REQUIRE(Foccur(f16, id) == 0);
    REQUIRE(Fchg(f16, id, 0, nullptr, 0) == -1);
    Ffree(f16);
  }

  // Fchg32 with a null value deletes the occurrence and reports the
  // delete result (1 on success, pinned against Oracle 12.2)
  auto *fbfr2 = mkfbfr();
  REQUIRE(Fadd32(fbfr2, NAME, DECONST("v"), 0) == 1);
  REQUIRE(Fchg32(fbfr2, NAME, 0, nullptr, 0) == 1);
  REQUIRE(Foccur32(fbfr2, NAME) == 0);
  REQUIRE(Fchg32(fbfr2, NAME, 5, nullptr, 0) == -1);
  Ffree32(fbfr2);

  // null extra buffer arguments
  REQUIRE(Fcpy32(fbfr, nullptr) == -1);
  REQUIRE(Fcpy32(nullptr, fbfr) == -1);
  REQUIRE(Fconcat32(fbfr, nullptr) == -1);
  REQUIRE(Fjoin32(fbfr, nullptr) == -1);
  REQUIRE(Fojoin32(fbfr, nullptr) == -1);
  // NOTE: Fproj32(fbfr, NULL) segfaults on Oracle 12.2 itself (probed
  // in gdb); fuxedo returns -1 with FEINVAL. Not exercised here so the
  // suite stays runnable against both.

  // Fdel32 on a field that does not exist fails
  auto *fbfr3 = mkfbfr();
  REQUIRE(Fdel32(fbfr3, NAME, 0) == -1);
  Ffree32(fbfr3);

  // type helpers
  // a type-0 (FLD_SHORT) field id is accepted by both platforms; only
  // the bare fieldid 0 is rejected (pinned against Oracle 12.2)
  REQUIRE(Fadd32(fbfr, Fmkfldid32(0, 10), DECONST("1"), 0) == 1);
  REQUIRE(Fldid32(DECONST("no_such_field_anywhere")) == BADFLDID);
  REQUIRE(Fldno32(BADFLDID) == 0);

  // boolean expressions already pin null handling; here just the
  // unknown-field shape
  REQUIRE(Fboolco32(DECONST("no_such_field == 1")) == nullptr);
  REQUIRE(Ferror32 == FBADNAME);

  Ffree32(fbfr);
}


TEST_CASE("FML32 re-typed fields and name resolution", "[hardening]") {
  // names resolve by field number: the type bits of the id are ignored,
  // so a field stored under a re-typed id still names correctly (pinned
  // against Oracle 12.2.2)
  auto *fbfr = mkfbfr();
  auto NAME = Fldid32(DECONST("NAME"));
  auto NAME_AS_DOUBLE = Fmkfldid32(FLD_DOUBLE, Fldno32(NAME));

  REQUIRE(std::string(Fname32(NAME)) == "NAME");
  REQUIRE(std::string(Fname32(NAME_AS_DOUBLE)) == "NAME");
  REQUIRE(Fname32(Fmkfldid32(FLD_STRING, 9999999)) == nullptr);

  // a field stored under a re-typed id keeps its own type: lookups by
  // the table id do not see it (pinned against Oracle 12.2.2)
  double dval = 666.0;
  REQUIRE(Fadd32(fbfr, NAME_AS_DOUBLE, reinterpret_cast<char *>(&dval),
                 sizeof(dval)) == 1);
  REQUIRE(Fpres32(fbfr, NAME, 0) == 0);
  REQUIRE(Foccur32(fbfr, NAME) == 0);
  REQUIRE(Fpres32(fbfr, NAME_AS_DOUBLE, 0) == 1);
  REQUIRE(Foccur32(fbfr, NAME_AS_DOUBLE) == 1);

  FLDID32 f = FIRSTFLDID;
  FLDOCC32 oc = 0;
  char val[64] = {};
  FLDLEN32 len = sizeof(val);
  REQUIRE(Fnext32(fbfr, &f, &oc, val, &len) == 1);
  REQUIRE(f == NAME_AS_DOUBLE);
  REQUIRE(len == static_cast<FLDLEN32>(sizeof(double)));
  REQUIRE(*reinterpret_cast<double *>(val) == 666.0);

  // typed conversion into a re-typed field: a long stored into a double
  // field converts (pinned against Oracle 12.2.2)
  auto *fbfr2 = mkfbfr();
  long lval = 666;
  REQUIRE(CFchg32(fbfr2, NAME_AS_DOUBLE, 0, reinterpret_cast<char *>(&lval),
                  0, FLD_LONG) == 1);
  len = sizeof(val);
  REQUIRE(Fget32(fbfr2, NAME_AS_DOUBLE, 0, val, &len) == 1);
  REQUIRE(*reinterpret_cast<double *>(val) == 666.0);

  Ffree32(fbfr2);
  Ffree32(fbfr);
}

TEST_CASE("callinfo argument validation", "[hardening]") {
  // tpgetcallinfo/tpsetcallinfo attach out-of-band FML32 data to a
  // message buffer; no application context is needed (pinned against
  // Oracle 12.2.2, with and without tpinit)
  auto *msg = reinterpret_cast<FBFR32 *>(
      tpalloc(DECONST("FML32"), nullptr, 512));
  auto *ci = reinterpret_cast<FBFR32 *>(
      tpalloc(DECONST("FML32"), nullptr, 512));
  REQUIRE(msg != nullptr);
  REQUIRE(ci != nullptr);
  REQUIRE(Fchg32(ci, TA_MSGTAG, 0, DECONST("tag-1"), 5) == 1);

  REQUIRE(tpsetcallinfo(reinterpret_cast<char *>(msg), ci, 0) == 0);

  auto *ob = reinterpret_cast<FBFR32 *>(
      tpalloc(DECONST("FML32"), nullptr, 512));
  REQUIRE(ob != nullptr);
  REQUIRE(tpgetcallinfo(reinterpret_cast<char *>(msg), &ob, 0) == 0);
  char *tag = Ffind32(ob, TA_MSGTAG, 0, nullptr);
  REQUIRE(tag != nullptr);
  REQUIRE(std::string(tag) == "tag-1");

  // null arguments fail with TPEINVAL on both platforms
  REQUIRE(tpsetcallinfo(nullptr, ci, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpgetcallinfo(reinterpret_cast<char *>(msg), nullptr, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  FBFR32 *nullbuf = nullptr;
  REQUIRE(tpgetcallinfo(reinterpret_cast<char *>(msg), &nullbuf, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);

  // nothing attached: -1/TPEINVAL, not an empty buffer
  auto *fresh = reinterpret_cast<FBFR32 *>(
      tpalloc(DECONST("FML32"), nullptr, 512));
  REQUIRE(tpgetcallinfo(reinterpret_cast<char *>(fresh), &ob, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);

  // a second set overwrites with any flags (the 12.1.3 "needs FUPDATE"
  // quirk is fixed on 12.2, pinned there)
  REQUIRE(Fchg32(ci, TA_MSGTAG, 0, DECONST("tag-2"), 5) == 1);
  REQUIRE(tpsetcallinfo(reinterpret_cast<char *>(msg), ci, 0) == 0);
  REQUIRE(tpgetcallinfo(reinterpret_cast<char *>(msg), &ob, 0) == 0);
  tag = Ffind32(ob, TA_MSGTAG, 0, nullptr);
  REQUIRE(tag != nullptr);
  REQUIRE(std::string(tag) == "tag-2");

  // a null info buffer is refused (-1/TPESYSTEM on the platform,
  // pinned against Oracle 12.2.2); the attachment stays
  REQUIRE(tpsetcallinfo(reinterpret_cast<char *>(msg), nullptr, 0) == -1);
  REQUIRE(tperrno == TPESYSTEM);
  REQUIRE(tpgetcallinfo(reinterpret_cast<char *>(msg), &ob, 0) == 0);

  // any typed buffer carries the info, STRING included (pinned
  // against Oracle 12.2.2)
  char *strbuf = tpalloc(DECONST("STRING"), nullptr, 32);
  REQUIRE(strbuf != nullptr);
  REQUIRE(tpsetcallinfo(strbuf, ci, 0) == 0);
  REQUIRE(tpgetcallinfo(strbuf, &ob, 0) == 0);
  tag = Ffind32(ob, TA_MSGTAG, 0, nullptr);
  REQUIRE(tag != nullptr);
  REQUIRE(std::string(tag) == "tag-2");
  tpfree(strbuf);

  tpfree(reinterpret_cast<char *>(fresh));
  tpfree(reinterpret_cast<char *>(ob));
  tpfree(reinterpret_cast<char *>(ci));
  tpfree(reinterpret_cast<char *>(msg));
}

TEST_CASE("VIEW32 argument validation", "[hardening]") {
  char cstruct[4096] = {};

  // unknown views fail everywhere
  REQUIRE(Fvsinit32(cstruct, DECONST("no_such_view")) == -1);
  REQUIRE(Ferror32 == FBADVIEW);
  REQUIRE(Fvnull32(cstruct, nullptr, 0, DECONST("no_such_view")) == -1);
  REQUIRE(Fvopt32(nullptr, 0, DECONST("no_such_view")) == -1);
  REQUIRE(Fvneeded32(DECONST("no_such_view")) == -1);

  // null struct arguments
  REQUIRE(Fvsinit32(nullptr, DECONST("v_all")) == -1);
  REQUIRE(Fvftos32(nullptr, cstruct, DECONST("v_all")) == -1);
  REQUIRE(Fvstof32(nullptr, cstruct, 0, DECONST("v_all")) == -1);

  // null names
  REQUIRE(Fvsinit32(cstruct, nullptr) == -1);
  REQUIRE(Fvftos32(nullptr, cstruct, nullptr) == -1);
  REQUIRE(Fvstof32(nullptr, cstruct, 0, nullptr) == -1);

  // NOTE: Fvnull32(cstruct, NULL, 0, <valid view>) segfaults on Oracle
  // 12.2.2 itself (probed); fuxedo returns -1. Not exercised here so
  // the suite stays runnable against both.

  // invalid mode character for Fvstof32
  auto *vf = Falloc32(10, 100);
  REQUIRE(vf != nullptr);
  REQUIRE(Fvstof32(vf, DECONST("field=1"), 'Z', DECONST("v_all")) == -1);
  Ffree32(vf);

  // Fvboolco32 with a view that exists but a null expression
  REQUIRE(Fvboolco32(nullptr, DECONST("v_expr")) == nullptr);
  REQUIRE(Ferror32 == FEINVAL);
}

TEST_CASE("XATMI argument validation", "[hardening]") {
  // buffer management
  REQUIRE(tpalloc(nullptr, nullptr, 100) == nullptr);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpalloc(DECONST("NO_SUCH_TYPE"), nullptr, 100) == nullptr);
  REQUIRE(tperrno == TPENOENT);
  // negative sizes are clamped to the type default on the platform
  // too (verified against Oracle 12.2), so a buffer comes back
  auto *neg = tpalloc(DECONST("STRING"), nullptr, -1);
  REQUIRE(neg != nullptr);
  tpfree(neg);
  auto *buf = tpalloc(DECONST("STRING"), nullptr, 10);
  REQUIRE(buf != nullptr);
  // the platform leaves tperrno untouched on tpalloc success (probed);
  // the tptypes/tpfree/tpexport/tpimport family resets it
  tperrno = TPEINVAL;
  REQUIRE(tpalloc(DECONST("STRING"), nullptr, 10) != nullptr);
  REQUIRE(tperrno == TPEINVAL);
  tperrno = TPEINVAL;
  REQUIRE(tptypes(buf, nullptr, nullptr) != -1);
  REQUIRE(tperrno == 0);
  tperrno = TPEINVAL;
  REQUIRE(tprealloc(buf, -1) != nullptr);
  REQUIRE(tperrno == 0);
  tpfree(buf);
  tpfree(nullptr);  // must be a harmless no-op
  REQUIRE(tptypes(nullptr, nullptr, nullptr) == -1);

  // export/import round-trip guards beyond the fml32 suite
  long olen = 0;
  REQUIRE(tpexport(nullptr, 0, nullptr, &olen, 0) == -1);
  REQUIRE(tpimport(nullptr, 0, nullptr, &olen, 0) == -1);

  // a raw Falloc32 image is not a typed buffer: no bookkeeping header
  // behind the pointer, so the export must refuse cleanly (a wild
  // read crashed here before the validation)
  auto *raw = Falloc32(8, 256);
  REQUIRE(raw != nullptr);
  char wire[256];
  long wlen = sizeof(wire);
  REQUIRE(tpexport(reinterpret_cast<char *>(raw), 0, wire, &wlen, 0) == -1);
  Ffree32(raw);

  // never crash; the exact code depends on the platform state (fuxedo
  // without a domain answers -1), so only the failure itself is pinned
  char *call_buf = tpalloc(DECONST("STRING"), nullptr, 100);
  REQUIRE(call_buf != nullptr);
  strcpy(call_buf, "hi");
  long rlen = 0;
  REQUIRE(tpcall(DECONST(""), call_buf, 0, &call_buf, &rlen, 0) == -1);
  REQUIRE(tperrno != 0);
  REQUIRE(tpcall(DECONST("no_such_service_anywhere"), call_buf, 0, &call_buf,
                 &rlen, 0) == -1);
  REQUIRE((tperrno == -1 || tperrno == TPENOENT || tperrno == TPELIMIT ||
           tperrno == TPEPROTO || tperrno == TPESYSTEM));

  // over-long names beyond XATMI_SERVICE_NAME_LENGTH
  std::string longname(200, 'X');
  REQUIRE(tpcall(const_cast<char *>(longname.c_str()), call_buf, 0, &call_buf,
                 &rlen, 0) == -1);

  // invalid call flags
  REQUIRE(tpcall(DECONST("no_such_service_anywhere"), call_buf, 0, &call_buf,
                 &rlen, TPNOTRAN | TPSIGRSTRT) == -1);

  // tpacall without waiting: same name validation
  int cd = tpacall(DECONST("no_such_service_anywhere"), call_buf, 0, 0);
  if (cd != -1) {
    // accepted for later failure: the reply must still report an error
    REQUIRE(tpgetrply(&cd, &call_buf, &rlen, 0) == -1);
  }
  tpfree(call_buf);

  // transaction demarcation with no booted application: must not
  // crash. fuxedo with a readable TUXCONFIG allows client transactions
  // (the txq design); Oracle and config-less contexts refuse. Success
  // is != -1 on both platforms (pinned). tpgetlev answers -1 where no
  // RM state exists, 0 otherwise.
  if (tpbegin(30, 0) != -1) {
    REQUIRE(tpabort(0) != -1);
  } else {
    REQUIRE(tpcommit(0) == -1);
    REQUIRE(tpabort(0) == -1);
  }
  REQUIRE((tpgetlev() == 0 || tpgetlev() == -1));

  // administrative call surface (tpadmcall lives in libtmib on the
  // platform and is pinned by the online-updates probes);
  // tpstrerror must leave tperrno alone - code routinely calls it
  // several times while handling an error (pinned: Oracle untouched)
  tperrno = TPEINVAL;
  REQUIRE(tpstrerror(TPELIMIT) != nullptr);
  REQUIRE(tpstrerror(TPEBLOCK) != nullptr);
  REQUIRE(tperrno == TPEINVAL);

  // priority is API surface without scheduling effect (pinned against
  // Oracle 12.2.2, tmp/flagprobe/prio): the flag word is validated
  // (anything but 0/TPABSOLUTE is TPEINVAL) and any value is accepted
  // - all only observable with a live session on Oracle; fuxedo
  // validates flags eagerly, but the pins stay session-gated so this
  // compiles and passes on both platforms.
  if (tpbegin(30, 0) != -1) {
    tpabort(0);
    REQUIRE(tpsprio(1, TPNOBLOCK) == -1);
    REQUIRE(tperrno == TPEINVAL);
    REQUIRE(tpsprio(0, TPABSOLUTE) != -1);
    REQUIRE(tpsprio(101, TPABSOLUTE) != -1);
    REQUIRE(tpsprio(-7, TPABSOLUTE) != -1);
    REQUIRE(tpsprio(10, 0) != -1);  // relative mode, flags 0
    REQUIRE(tpsprio(60, TPABSOLUTE) != -1);
  }
}

TEST_CASE("tpconvert", "[hardening]") {
  char out[TPCONVMAXSTR];

  // CLIENTID: the four longs as space-separated 0x-prefixed hex,
  // strings pinned byte-for-byte on 12.2.2
  CLIENTID cid;
  memset(&cid, 0, sizeof(cid));
  cid.clientdata[0] = 0x11223344;
  cid.clientdata[1] = 0x55667788;
  cid.clientdata[2] = 100;
  cid.clientdata[3] = 200;
  REQUIRE(tpconvert(out, (char *)&cid, TPTOSTRING | TPCONVCLTID) == 0);
  REQUIRE(std::string(out) == "0x11223344 0x55667788 0x64 0xc8");

  memset(&cid, 0, sizeof(cid));
  REQUIRE(tpconvert(out, (char *)&cid, TPTOSTRING | TPCONVCLTID) == 0);
  REQUIRE(std::string(out) == "0x0 0x0 0x0 0x0");

  memset(&cid, 0, sizeof(cid));
  cid.clientdata[0] = -1;
  cid.clientdata[1] = -255;
  REQUIRE(tpconvert(out, (char *)&cid, TPTOSTRING | TPCONVCLTID) == 0);
  REQUIRE(std::string(out) == "0xffffffffffffffff 0xffffffffffffff01 0x0 0x0");

  // TPTRANID: six longs, same shape
  TPTRANID tid;
  for (int i = 0; i < 6; i++) {
    tid.info[i] = 0x1000 + i;
  }
  REQUIRE(tpconvert(out, (char *)&tid, TPTOSTRING | TPCONVTRANID) == 0);
  REQUIRE(std::string(out) == "0x1000 0x1001 0x1002 0x1003 0x1004 0x1005");

  // XID: formatID lands in the fourth token. The platform's XID branch
  // leaks stack residue into the other tokens for caller-built XIDs,
  // so only the formatID token is asserted here; fuxedo always emits
  // the deterministic "0xffffffff 0x0 0x0 <formatID> 0x0" form
  XID xid;
  memset(&xid, 0, sizeof(xid));
  xid.formatID = 0x5858;
  xid.gtrid_length = 4;
  xid.bqual_length = 3;
  memcpy(xid.data, "GTRID", 4);
  memcpy(xid.data + 4, "BQL", 3);
  REQUIRE(tpconvert(out, (char *)&xid, TPTOSTRING | TPCONVXID) == 0);
  REQUIRE(std::string(out).find("0x5858") != std::string::npos);

  // a successful call resets tperrno (pinned on 12.2.2)
  tperrno = 99;
  REQUIRE(tpconvert(out, (char *)&cid, TPTOSTRING | TPCONVCLTID) == 0);
  REQUIRE(tperrno == 0);

  // without TPTOSTRING the direction reverses: the FIRST argument is
  // the string, the second receives the struct (pinned on 12.2.2).
  // The parser is strtol base 16 with signed clamping, so values above
  // LONG_MAX do not round-trip: 0xffffffffffffffff comes back as
  // LONG_MAX. Round-trip with values that fit.
  CLIENTID pos;
  memset(&pos, 0, sizeof(pos));
  pos.clientdata[0] = 0x11223344;
  pos.clientdata[1] = 0x55667788;
  pos.clientdata[2] = 100;
  pos.clientdata[3] = 200;
  REQUIRE(tpconvert(out, (char *)&pos, TPTOSTRING | TPCONVCLTID) == 0);
  CLIENTID back;
  memset(&back, 0x7f, sizeof(back));
  REQUIRE(tpconvert(out, (char *)&back, TPCONVCLTID) == 0);
  REQUIRE(memcmp(&back, &pos, sizeof(back)) == 0);

  REQUIRE(tpconvert((char *)"0xffffffffffffffff 0x0 0x0 0x0", (char *)&back,
                    TPCONVCLTID) == 0);
  REQUIRE(back.clientdata[0] == 0x7fffffffffffffffL);

  TPTRANID tback;
  memset(&tback, 0, sizeof(tback));
  REQUIRE(tpconvert((char *)"0x2000 0x2001 0x2002 0x2003 0x2004 0x2005",
                    (char *)&tback, TPCONVTRANID) == 0);
  for (int i = 0; i < 6; i++) {
    REQUIRE(tback.info[i] == 0x2000 + i);
  }

  // parser shape (pinned on 12.2.2): %lx tokens, the 0x prefix and a
  // leading minus are accepted, extra tokens are ignored, a short
  // string fails but keeps the tokens already converted
  memset(&back, 0, sizeof(back));
  REQUIRE(tpconvert((char *)"1 2 3 4", (char *)&back, TPCONVCLTID) == 0);
  REQUIRE(back.clientdata[0] == 1);
  memset(&back, 0, sizeof(back));
  REQUIRE(tpconvert((char *)"-1 0x2 0x3 0x4", (char *)&back, TPCONVCLTID) ==
          0);
  REQUIRE(back.clientdata[0] == -1L);
  memset(&back, 0, sizeof(back));
  REQUIRE(tpconvert((char *)"0x1 0x2 0x3 0x4 0x5", (char *)&back,
                    TPCONVCLTID) == 0);
  REQUIRE(back.clientdata[3] == 4);
  memset(&back, 0, sizeof(back));
  REQUIRE(tpconvert((char *)"0x1 0x2", (char *)&back, TPCONVCLTID) == -1);
  REQUIRE(back.clientdata[0] == 1);
  REQUIRE(tperrno == TPEINVAL);

  // validation: NULLs and flag shapes (pinned on 12.2.2)
  REQUIRE(tpconvert(nullptr, (char *)&cid, TPTOSTRING | TPCONVCLTID) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpconvert(out, nullptr, TPTOSTRING | TPCONVCLTID) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpconvert((char *)"zz not hex", (char *)&back, TPCONVCLTID) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpconvert(out, (char *)&cid, 0) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpconvert(out, (char *)&cid, TPCONVCLTID | TPCONVXID) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpconvert(out, (char *)&cid,
                    TPTOSTRING | TPCONVCLTID | TPCONVXID) == -1);
  REQUIRE(tperrno == TPEINVAL);

  // the platform segfaults converting an XID string back to a struct,
  // so that direction cannot be exercised here; fuxedo parses the
  // five-token form and keeps the formatID instead of crashing
}
