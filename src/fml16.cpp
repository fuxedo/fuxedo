// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// 16-bit FML implementation: a small header plus the platform's record
// encodings (pinned on Oracle 12.2.2), one array sorted by field id:
//   short:  id(2) + value(2)                    -> 4
//   char:   id(2) + value(1) + pad(1)           -> 4
//   float:  id(2) + value(4)                    -> 6
//   long:   id(2) + value(8)                    -> 10
//   double: id(2) + value(8)                    -> 10
//   string/carray: id(2) + totalsize(2, 4+len) + data + pad-to-2
// Occurrences of a field stay adjacent in insertion order. Semantics
// follow the platform (Fadd appends an occurrence, Fchg updates in
// place or appends when the field/occurrence is new, FNOSPACE when the
// value cannot fit).

#include <fml.h>
#include <fml1632.h>
#include <fml32.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>

#include "fbfr16.h"
#include "fml16conv.h"
#include "extreader.h"
#include "fieldtbl32.h"

#include "errors.h"
#include "misc.h"

// defined in fml32.cpp: the 16-bit-flavor field table cache behind
// Fldid()/Fname(), resolving through FLDTBLDIR/FIELDTBLS
const char *fux_fml16_field_name(FLDID32 fieldid);
FLDID32 fux_fml16_field_id(const char *name);

static thread_local int f16_error = 0;
int Ferror;  // ABI-visible; the TLS copy is authoritative

// internal occurrence counter behind Foccur; not part of the public
// contract (the platform's fml.h declares no Fcount)
static FLDOCC fml16_count(FBFR *fb, FLDID fieldid);

// ABI aliases for code compiled against the platform's fml.h
extern "C" int *_Fget_Ferror_addr(void) { return &f16_error; }
extern "C" void setFerror(int err) {
  f16_error = err;
  Ferror = err;
}
#define F16ERROR(e, msg)                        \
  do {                                        \
    f16_error = e;                            \
    Ferror = e;                               \
    fux::fml32::set_Ferror32(e, "FML16: %s", msg); \
  } while (0)

namespace {

fbfr16 *hdr(FBFR *fb) { return reinterpret_cast<fbfr16 *>(fb); }

bool varlen(int type) { return type == FLD_STRING || type == FLD_CARRAY; }

unsigned short rd16(const char *p) {
  unsigned short v;
  memcpy(&v, p, sizeof(v));
  return v;
}

void wr16(char *p, unsigned short v) { memcpy(p, &v, sizeof(v)); }

// total bytes of the record at p, derived from its id and, for
// variable records, its stored totalsize
size_t recsize(const char *p) {
  switch ((rd16(p) >> 13) & 0x7) {
    case FLD_SHORT:
    case FLD_CHAR:
      return 4;
    case FLD_FLOAT:
      return 6;
    case FLD_LONG:
    case FLD_DOUBLE:
      return 10;
    default: {
      auto total = rd16(p + 2);
      auto data = total >= 4 ? total - 4 : 0;
      return 4 + (data & 1 ? data + 1 : data);
    }
  }
}

// total bytes a record of this type and data length will occupy
size_t recsize_new(int type, FLDLEN datalen) {
  switch (type) {
    case FLD_SHORT:
    case FLD_CHAR:
      return 4;
    case FLD_FLOAT:
      return 6;
    case FLD_LONG:
    case FLD_DOUBLE:
      return 10;
    default:
      return 4 + (datalen & 1 ? datalen + 1 : datalen);
  }
}

// data length of the record at p
FLDLEN datalen(const char *p) {
  switch ((rd16(p) >> 13) & 0x7) {
    case FLD_SHORT:
      return sizeof(short);
    case FLD_CHAR:
      return sizeof(char);
    case FLD_FLOAT:
      return sizeof(float);
    case FLD_LONG:
      return sizeof(long);
    case FLD_DOUBLE:
      return sizeof(double);
    default: {
      auto total = rd16(p + 2);
      return total >= 4 ? static_cast<FLDLEN>(total - 4) : 0;
    }
  }
}

char *recdata(char *p) {
  return p + (varlen((rd16(p) >> 13) & 0x7) ? 4 : 2);
}

void write_rec(char *p, FLDID id, char *value, FLDLEN want) {
  auto type = (id >> 13) & 0x7;
  wr16(p, id);
  if (varlen(type)) {
    wr16(p + 2, static_cast<unsigned short>(4 + want));
    memcpy(p + 4, value, want);
    if (want & 1) {
      p[4 + want] = 0;
    }
  } else {
    memcpy(p + 2, value, want);
    if (type == FLD_CHAR) {
      p[3] = 0;
    }
  }
}

char *endp(FBFR *fb) {
  auto *h = hdr(fb);
  return h->records + (h->len - sizeof(fbfr16));
}

// locate occurrence occ of id; returns a pointer to the record or
// nullptr
char *scan(FBFR *fb, FLDID id, FLDOCC occ) {
  char *end = endp(fb);
  int seen = 0;
  for (char *p = hdr(fb)->records; p < end; p += recsize(p)) {
    if (rd16(p) == id) {
      if (seen == occ) {
        return p;
      }
      seen++;
    }
  }
  return nullptr;
}

// where a record with this id belongs: before the first record with a
// bigger id, so ids stay sorted and occurrences stay adjacent
char *inspos(FBFR *fb, FLDID id) {
  char *end = endp(fb);
  char *p = hdr(fb)->records;
  while (p < end && rd16(p) <= id) {
    p += recsize(p);
  }
  return p;
}

FLDLEN value_len(int type, const char *value, FLDLEN len) {
  switch (type) {
    case FLD_SHORT:
      return sizeof(short);
    case FLD_LONG:
      return sizeof(long);
    case FLD_CHAR:
      return sizeof(char);
    case FLD_FLOAT:
      return sizeof(float);
    case FLD_DOUBLE:
      return sizeof(double);
    case FLD_STRING:
      return static_cast<FLDLEN>(strlen(value) + 1);
    case FLD_CARRAY:
      return len;
    default:
      return len;
  }
}

int put(FBFR *fb, FLDID id, FLDOCC occ, char *value, FLDLEN vlen, bool add) {
  if (fb == nullptr || id == BADFLDID || value == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  auto *h = hdr(fb);
  auto type = Fldtype(id);
  if (type > FLD_CARRAY) {
    F16ERROR(FBADFLD, "bad field type");
    return -1;
  }
  auto want = value_len(type, value, vlen);
  auto need = recsize_new(type, want);

  char *ins = nullptr;
  if (!add) {
    char *at = scan(fb, id, occ);
    if (at != nullptr) {
      if (recsize(at) == need) {
        write_rec(at, id, value, want);
        return 1;
      }
      // resizing keeps the occurrence slot: drop the old record and
      // re-insert exactly where it stood
      auto sz = recsize(at);
      memmove(at, at + sz, static_cast<size_t>(endp(fb) - (at + sz)));
      h->len = static_cast<unsigned short>(h->len - sz);
      ins = at;
    } else if (occ > fml16_count(fb, id)) {
      // like the platform, a change beyond the last occurrence
      // materializes the gap with default (zero) values first
      static const char zeros[sizeof(double)] = {0};
      for (FLDOCC o = fml16_count(fb, id); o < occ; o++) {
        if (put(fb, id, o, const_cast<char *>(zeros), 0, false) == -1) {
          return -1;
        }
      }
    }
  }

  if (h->len + need > h->buflen) {
    F16ERROR(FNOSPACE, "no space in fielded buffer");
    return -1;
  }
  if (ins == nullptr) {
    ins = inspos(fb, id);
  }
  memmove(ins + need, ins, static_cast<size_t>(endp(fb) - ins));
  write_rec(ins, id, value, want);
  h->len = static_cast<unsigned short>(h->len + need);
  return 1;
}

template <typename T>
int compare_scalar16(const char *a, const char *b) {
  T av, bv;
  memcpy(&av, a, sizeof(av));
  memcpy(&bv, b, sizeof(bv));
  return av < bv ? -1 : av > bv ? 1 : 0;
}

int compare_values16(FLDID id, const char *av, const char *bv, FLDLEN alen,
                     FLDLEN blen) {
  switch (Fldtype(id)) {
    case FLD_SHORT:
      return compare_scalar16<short>(av, bv);
    case FLD_LONG:
      return compare_scalar16<long>(av, bv);
    case FLD_CHAR:
      return compare_scalar16<unsigned char>(av, bv);
    case FLD_FLOAT:
      return compare_scalar16<float>(av, bv);
    case FLD_DOUBLE:
      return compare_scalar16<double>(av, bv);
    case FLD_STRING:
      return strcmp(av, bv);
    case FLD_CARRAY: {
      auto common = std::min(alen, blen);
      auto cmp = memcmp(av, bv, common);
      if (cmp != 0) return cmp;
      return alen < blen ? -1 : alen > blen ? 1 : 0;
    }
    default:
      return -2;
  }
}

}  // namespace

int Fadd(FBFR *fb, FLDID fieldid, char *value, FLDLEN len) {
  return put(fb, fieldid, 0, value, len, true);
}

int Fappend(FBFR *fb, FLDID fieldid, char *value, FLDLEN len) {
  return Fadd(fb, fieldid, value, len);
}

int Fcmp(FBFR *fb1, FBFR *fb2) {
  if (fb1 == nullptr || fb2 == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -2;
  }
  char *p1 = hdr(fb1)->records;
  char *p2 = hdr(fb2)->records;
  auto *end1 = endp(fb1);
  auto *end2 = endp(fb2);
  while (p1 < end1 && p2 < end2) {
    auto id1 = rd16(p1);
    auto id2 = rd16(p2);
    if (id1 != id2) return id1 < id2 ? -1 : 1;
    auto len1 = datalen(p1);
    auto len2 = datalen(p2);
    auto cmp = compare_values16(id1, recdata(p1), recdata(p2), len1, len2);
    if (cmp != 0) return cmp < 0 ? -1 : 1;
    p1 += recsize(p1);
    p2 += recsize(p2);
  }
  return p1 == end1 && p2 == end2 ? 0 : p1 == end1 ? -1 : 1;
}

long Fchksum(FBFR *fb) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  int32_t sum = 0;
  for (char *p = hdr(fb)->records; p < endp(fb); p += 2) {
    sum += static_cast<int16_t>(rd16(p));
  }
  return static_cast<int16_t>(sum & 0xffff);
}

int Fchg(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value, FLDLEN len) {
  if (value == nullptr) {
    // pinned on Oracle 12.2.2: a NULL value turns Fchg into a delete of
    // the occurrence - 1 on success, -1/FNOTPRES when the occurrence is
    // absent; the length is ignored (classic code deletes this way)
    return Fdel(fb, fieldid, occ);
  }
  return put(fb, fieldid, occ, value, len, false);
}

int Fdel(FBFR *fb, FLDID fieldid, FLDOCC occ) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  auto *h = hdr(fb);
  char *at = scan(fb, fieldid, occ);
  if (at == nullptr) {
    F16ERROR(FNOTPRES, "field not present");
    return -1;
  }
  auto sz = recsize(at);
  memmove(at, at + sz, static_cast<size_t>(endp(fb) - (at + sz)));
  h->len = static_cast<unsigned short>(h->len - sz);
  return 1;
}

FLDOCC Fdelall(FBFR *fb, FLDID fieldid) {
  // pinned on Oracle 12.2.2 and 22.1: Fdelall deletes every occurrence
  // but answers 1 (not the count), and -1 with Ferror=FNOTPRES when
  // the field is absent
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  if (fml16_count(fb, fieldid) == 0) {
    F16ERROR(FNOTPRES, "field not present");
    return -1;
  }
  while (Fdel(fb, fieldid, 0) != -1) {
  }
  f16_error = 0;
  Ferror = 0;
  return 1;
}

char *Ffind(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *len) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return nullptr;
  }
  char *at = scan(fb, fieldid, occ);
  if (at == nullptr) {
    F16ERROR(FNOTPRES, "field not present");
    return nullptr;
  }
  if (len != nullptr) {
    *len = datalen(at);
  }
  return recdata(at);
}

int Fget(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value, FLDLEN *len) {
  FLDLEN vlen = 0;
  auto *v = Ffind(fb, fieldid, occ, &vlen);
  if (v == nullptr) {
    return -1;
  }
  // pinned on Oracle 12.2.2: a NULL value with a NULL length is the
  // presence-check form and answers 1 for a present field (classic
  // code such as bankapp relies on it); a NULL value with a real
  // length stays an error
  if (value == nullptr && len == nullptr) {
    return 1;
  }
  if (value == nullptr) {
    F16ERROR(FNOSPACE, "value buffer too small");
    return -1;
  }
  // pinned on Oracle 12.2.2: a NULL length pointer is accepted for
  // every type (classic code such as bankapp relies on it), a zero
  // *len means "no limit", and a failure leaves *len untouched
  if (len == nullptr) {
    memcpy(value, v, vlen);
    return 1;
  }
  if (*len != 0 && *len < vlen) {
    F16ERROR(FNOSPACE, "value buffer too small");
    return -1;
  }
  memcpy(value, v, vlen);
  *len = vlen;
  return 1;
}

int Fgetlast(FBFR *fb, FLDID fieldid, FLDOCC *occ, char *value, FLDLEN *len) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  auto count = fml16_count(fb, fieldid);
  if (count <= 0) {
    F16ERROR(FNOTPRES, "field not present");
    return -1;
  }
  if (occ != nullptr) *occ = count - 1;
  return Fget(fb, fieldid, count - 1, value, len);
}

char *Fgetalloc(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *extralen) {
  FLDLEN len = 0;
  auto value = Ffind(fb, fieldid, occ, &len);
  if (value == nullptr) return nullptr;
  auto extra = extralen == nullptr ? 0 : *extralen;
  auto out = static_cast<char *>(malloc(len + extra));
  if (out == nullptr) {
    F16ERROR(FMALLOC, "allocation failed");
    return nullptr;
  }
  memcpy(out, value, len);
  if (extralen != nullptr) *extralen = len;
  return out;
}

char *Fvals(FBFR *fb, FLDID fieldid, FLDOCC occ) {
  return Ffind(fb, fieldid, occ, nullptr);
}

long Fvall(FBFR *fb, FLDID fieldid, FLDOCC occ) {
  auto *v = Ffind(fb, fieldid, occ, nullptr);
  if (v == nullptr) {
    return -1;
  }
  switch (Fldtype(fieldid)) {
    case FLD_SHORT: {
      short s;
      memcpy(&s, v, sizeof(s));
      return s;
    }
    case FLD_LONG: {
      long l;
      memcpy(&l, v, sizeof(l));
      return l;
    }
    case FLD_CHAR:
      return static_cast<unsigned char>(*v);
    case FLD_FLOAT: {
      float f;
      memcpy(&f, v, sizeof(f));
      return static_cast<long>(f);
    }
    case FLD_DOUBLE: {
      double d;
      memcpy(&d, v, sizeof(d));
      return static_cast<long>(d);
    }
    case FLD_STRING:
      return atol(v);
    default:
      F16ERROR(FTYPERR, "no long conversion for the field type");
      return -1;
  }
}

long Fsizeof(FBFR *fb) {
  if (fb == nullptr) {
    return -1;
  }
  return hdr(fb)->buflen;
}

// the 16-bit flavor of Fielded32: 1 for a live FML buffer, 0 otherwise
int Fielded(FBFR *fb) {
  return fux::mem::is_fielded(reinterpret_cast<char *>(fb), "FML", true)
             ? 1
             : 0;
}

long Fused(FBFR *fb) {
  if (fb == nullptr) {
    return -1;
  }
  return hdr(fb)->len;
}

static FLDOCC fml16_count(FBFR *fb, FLDID fieldid) {
  if (fb == nullptr) {
    return -1;
  }
  char *end = endp(fb);
  FLDOCC n = 0;
  for (char *p = hdr(fb)->records; p < end; p += recsize(p)) {
    if (rd16(p) == fieldid) {
      n++;
    }
  }
  return n;
}

FLDOCC Foccur(FBFR *fb, FLDID fieldid) { return fml16_count(fb, fieldid); }

int Finit(FBFR *fb, FLDLEN buflen) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  // the platform refuses buffers smaller than its own 12-byte header
  if (buflen > 0 && buflen < FML16_PLATFORM_MIN_BUFLEN) {
    F16ERROR(FNOSPACE, "no space in fielded buffer");
    return -1;
  }
  auto *h = hdr(fb);
  if (buflen > 0) {
    h->buflen = buflen;
  }
  h->len = static_cast<unsigned short>(sizeof(fbfr16));
  return 1;
}

int Findex(FBFR *fb, FLDOCC /*intvl*/) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  return 1;
}

FLDOCC Funindex(FBFR *fb) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  return 0;
}

FBFR *Falloc(FLDOCC /*flds*/, FLDLEN len) {
  auto total = sizeof(fbfr16) + (len == 0 ? 512 : len);
  if (total > 0xffff) {
    F16ERROR(FEINVAL, "buffer size exceeds the 16-bit limit");
    return nullptr;
  }
  auto *fb = static_cast<FBFR *>(calloc(1, total));
  if (fb == nullptr) {
    F16ERROR(FMALLOC, "out of memory");
    return nullptr;
  }
  auto *h = hdr(fb);
  h->magic = FML16_MAGIC;
  h->len = static_cast<unsigned short>(sizeof(fbfr16));
  h->buflen = static_cast<unsigned short>(total);
  return fb;
}

void Ffree(FBFR *fb) { free(fb); }

const char *Fstrerror(int err) {
#define FML16_ERROR(code, text) "LIBFML_CAT:" #code ": ERROR: " text
  switch (err) {
    case FALIGNERR:
      return FML16_ERROR(1, "Fielded buffer not aligned");
    case FNOTFLD:
      return FML16_ERROR(2, "Buffer not fielded");
    case FNOSPACE:
      return FML16_ERROR(3, "No space in fielded buffer");
    case FNOTPRES:
      return FML16_ERROR(4, "Field not present");
    case FBADFLD:
      return FML16_ERROR(5, "Unknown field number or type");
    case FTYPERR:
      return FML16_ERROR(6, "Invalid field type");
    case FEUNIX:
      return FML16_ERROR(7, "UNIX system call error");
    case FBADNAME:
      return FML16_ERROR(8, "Unknown field name");
    case FMALLOC:
      return FML16_ERROR(9, "Memory allocation failed");
    case FALIGNMENT:
      return FML16_ERROR(10, "Bad syntax in boolean expression");
    case FFTOPEN:
      return FML16_ERROR(11, "Cannot find or open field table");
    case FFTSYNTAX:
      return "LIBFML_CAT:12: ";
    case FEINVAL:
      return FML16_ERROR(13, "Invalid argument to function");
    case FBADTBL:
      return FML16_ERROR(14, "Destructive concurrent access to field table");
    case FBADVIEW:
      return FML16_ERROR(15, "Cannot find or get view");
    case FVFSYNTAX:
      return FML16_ERROR(16, "Syntax error in viewfile");
    case FVFOPEN:
      return FML16_ERROR(17, "Cannot find or open viewfile");
    case FBADACM:
      return FML16_ERROR(18, "ACM contains negative value");
    case FNOCNAME:
      return FML16_ERROR(19, "Cname not found");
    case FEBADOP:
      return FML16_ERROR(20, "Invalid field type");
    default:
      return "";
  }
#undef FML16_ERROR
}

static std::map<std::string, FLDID> load_system_fields() {
  std::vector<std::string> paths;
  if (const char *tuxdir = getenv("TUXDIR")) {
    paths.push_back(std::string(tuxdir) + "/udataobj/Usysflds");
    paths.push_back(std::string(tuxdir) + "/udataobj/Usysfl32");
  }
  if (const char *dirs = getenv("FLDTBLDIR32")) {
    std::string all(dirs);
    size_t pos = 0;
    while (pos <= all.size()) {
      auto colon = all.find(':', pos);
      auto dir = all.substr(pos, colon == std::string::npos
                                       ? std::string::npos
                                       : colon - pos);
      if (!dir.empty()) {
        paths.push_back(dir + "/Usysflds");
        paths.push_back(dir + "/Usysfl32");
      }
      if (colon == std::string::npos) {
        break;
      }
      pos = colon + 1;
    }
  }

  std::map<std::string, FLDID> fields;
  for (const auto &path : paths) {
    std::ifstream in(path);
    if (!in) {
      continue;
    }
    try {
      field_table_parser parser(in);
      parser.parse();
      for (const auto &field : parser.fields()) {
        fields[field.name] = Fmkfldid(Fldtype32(field.fieldid),
                                      static_cast<long>(Fldno32(field.fieldid)));
      }
    } catch (const std::exception &) {
      fields.clear();
      continue;
    }
    break;
  }
  return fields;
}

static std::map<std::string, FLDID> system_fields() {
  return load_system_fields();
}

static const char *name_of(FLDID id) {
  // pinned on 12.2.2: Ffprint resolves names through the field tables
  // only - a built-in system field like CURSID prints as (FLDID(n))
  return fux_fml16_field_name(Fmkfldid32(Fldtype(id), Fldno(id)));
}

FLDID Fldid(char *name) {
  if (name == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return BADFLDID;
  }
  // 16-bit name lookup reads FLDTBLDIR/FIELDTBLS (the 32-bit pair is
  // not consulted), then the system field list the platform resolves
  // without tables
  auto id32 = fux_fml16_field_id(name);
  if (id32 != 0) {
    return Fmkfldid(Fldtype32(id32), static_cast<long>(Fldno32(id32)));
  }
  auto fields = system_fields();
  auto system = fields.find(name);
  if (system != fields.end()) {
    return system->second;
  }
  F16ERROR(FBADNAME, "unknown field name");
  return BADFLDID;
}

// name of a 16-bit field id: the built-in system list first, then the
// shared field tables through the 32-bit numbering (the same mapping
// Fldid() uses in reverse)
static const char *name_of(FLDID id);

int Fwrite(FBFR *fb, FILE *iop) {
  if (fb == nullptr || iop == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  auto *h = hdr(fb);
  if (fwrite(fb, 1, h->len, iop) != h->len) {
    F16ERROR(FEUNIX, "write failed");
    return -1;
  }
  return 1;
}

int Fread(FBFR *fb, FILE *iop) {
  if (fb == nullptr || iop == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  auto *h = hdr(fb);
  auto room = h->buflen;
  fbfr16 in = {};
  if (fread(&in, 1, sizeof(in), iop) != sizeof(in)) {
    F16ERROR(FEUNIX, "read failed");
    return -1;
  }
  if (in.magic != FML16_MAGIC || in.len < sizeof(fbfr16) ||
      in.len > room) {
    F16ERROR(FNOTFLD, "not an FML buffer dump");
    return -1;
  }
  if (fread(h->records, 1, in.len - sizeof(fbfr16), iop) !=
      in.len - sizeof(fbfr16)) {
    F16ERROR(FEUNIX, "read failed");
    return -1;
  }
  h->len = in.len;
  h->buflen = room;
  return 1;
}

long Fneeded(FLDOCC fields, FLDLEN size) {
  if (fields < 0) {
    F16ERROR(FEINVAL, "negative field count");
    return -1;
  }
  return sizeof(fbfr16) + fields * (4 + ((size + 1) & ~1));
}

long Funused(FBFR *fb) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  return hdr(fb)->buflen - hdr(fb)->len;
}

long Fidxused(FBFR *fb) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  return 0;
}

int Frstrindex(FBFR *fb, FLDOCC /*numidx*/) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  return 1;
}

FLDOCC Fnum(FBFR *fb) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDOCC count = 0;
  for (char *p = hdr(fb)->records; p < endp(fb); p += recsize(p)) count++;
  return count;
}

long Flen(FBFR *fb, FLDID fieldid, FLDOCC occ) {
  char *at = scan(fb, fieldid, occ);
  if (at == nullptr) {
    F16ERROR(FNOTPRES, "field not present");
    return -1;
  }
  return datalen(at);
}

char *Fname(FLDID fieldid) { return const_cast<char *>(name_of(fieldid)); }

int Fnext(FBFR *fb, FLDID *fieldid, FLDOCC *occ, char *value, FLDLEN *len) {
  if (fb == nullptr || fieldid == nullptr || occ == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  char *at = hdr(fb)->records;
  if (*fieldid != FIRSTFLDID) {
    at = scan(fb, *fieldid, *occ);
    if (at != nullptr) at += recsize(at);
  }
  if (at >= endp(fb)) return 0;
  if (rd16(at) == *fieldid) {
    (*occ)++;
  } else {
    *fieldid = rd16(at);
    *occ = 0;
  }
  if (len != nullptr) {
    auto need = datalen(at);
    if (*len < need) {
      *len = need;
      F16ERROR(FNOSPACE, "destination is too small");
      return -1;
    }
    if (value != nullptr) memcpy(value, recdata(at), need);
    *len = need;
  }
  return 1;
}

int Fconcat(FBFR *dest, FBFR *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(src, &id, &occ, nullptr, nullptr) == 1) {
    FLDLEN len = 0;
    auto value = Ffind(src, id, occ, &len);
    if (value == nullptr || Fadd(dest, id, value, len) == -1) return -1;
  }
  return 1;
}

int Fcpy(FBFR *dest, FBFR *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  if (hdr(dest)->buflen < hdr(src)->len) {
    F16ERROR(FNOSPACE, "destination is too small");
    return -1;
  }
  hdr(dest)->len = hdr(src)->len;
  memcpy(hdr(dest)->records, hdr(src)->records,
         hdr(src)->len - sizeof(fbfr16));
  return 1;
}

static bool listed(FLDID id, FLDID *ids) {
  if (ids == nullptr) return false;
  for (; *ids != BADFLDID; ids++) {
    if (*ids == id) return true;
  }
  return false;
}

int Fdelete(FBFR *fb, FLDID *fieldids) {
  if (fb == nullptr || fieldids == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(fb, &id, &occ, nullptr, nullptr) == 1) {
    if (listed(id, fieldids)) {
      if (Fdel(fb, id, occ) == -1) return -1;
      id = FIRSTFLDID;
      occ = 0;
    }
  }
  return 1;
}

char *Ffindlast(FBFR *fb, FLDID fieldid, FLDOCC *occ, FLDLEN *len) {
  auto count = fml16_count(fb, fieldid);
  if (count <= 0) {
    F16ERROR(FNOTPRES, "field not present");
    return nullptr;
  }
  if (occ != nullptr) *occ = count - 1;
  return Ffind(fb, fieldid, count - 1, len);
}

int Fupdate(FBFR *dest, FBFR *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(src, &id, &occ, nullptr, nullptr) == 1) {
    FLDLEN len = 0;
    auto value = Ffind(src, id, occ, &len);
    if (value == nullptr || Fchg(dest, id, occ, value, len) == -1) return -1;
  }
  return 1;
}

int Fojoin(FBFR *dest, FBFR *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(src, &id, &occ, nullptr, nullptr) == 1) {
    if (fml16_count(dest, id) <= occ) continue;
    FLDLEN len = 0;
    auto value = Ffind(src, id, occ, &len);
    if (value == nullptr || Fchg(dest, id, occ, value, len) == -1) return -1;
  }
  return 1;
}

int Fjoin(FBFR *dest, FBFR *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(dest, &id, &occ, nullptr, nullptr) == 1) {
    if (fml16_count(src, id) <= occ) {
      if (Fdel(dest, id, occ) == -1) return -1;
      id = FIRSTFLDID;
      occ = 0;
    }
  }
  return Fupdate(dest, src);
}

int Fproj(FBFR *fb, FLDID *fieldids) {
  if (fb == nullptr || fieldids == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(fb, &id, &occ, nullptr, nullptr) == 1) {
    if (!listed(id, fieldids)) {
      if (Fdel(fb, id, occ) == -1) return -1;
      id = FIRSTFLDID;
      occ = 0;
    }
  }
  return 1;
}

int Fprojcpy(FBFR *dest, FBFR *src, FLDID *fieldids) {
  if (dest == nullptr || src == nullptr || fieldids == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  if (Finit(dest, Fsizeof(dest)) == -1) return -1;
  FLDID id = FIRSTFLDID;
  FLDOCC occ = 0;
  while (Fnext(src, &id, &occ, nullptr, nullptr) == 1) {
    if (!listed(id, fieldids)) continue;
    FLDLEN len = 0;
    auto value = Ffind(src, id, occ, &len);
    if (value == nullptr || Fadd(dest, id, value, len) == -1) return -1;
  }
  return 1;
}

int Fpres(FBFR *fb, FLDID fieldid, FLDOCC occ) {
  if (fb == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  return scan(fb, fieldid, occ) != nullptr ? 1 : 0;
}

FBFR *Frealloc(FBFR *fb, FLDOCC fields, FLDLEN size) {
  if (fb == nullptr || fields == 0 || size == 0) {
    F16ERROR(FEINVAL, "bad argument");
    return nullptr;
  }
  auto needed = Fneeded(fields, size);
  if (needed < Fused(fb)) {
    F16ERROR(FNOSPACE, "new size is smaller than used data");
    return nullptr;
  }
  auto out = static_cast<FBFR *>(realloc(fb, needed));
  if (out == nullptr) {
    F16ERROR(FMALLOC, "allocation failed");
    return nullptr;
  }
  hdr(out)->buflen = needed;
  return out;
}

int Fmove(char *dest, FBFR *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  memcpy(dest, src, Fsizeof(src));
  return 1;
}

static void cf_conversion_error();

char *Ftypcvt(FLDLEN *tolen, int totype, char *fromval, int fromtype,
              FLDLEN fromlen) {
  FLDLEN32 outlen = 0;
  auto out = Ftypcvt32(&outlen, totype, fromval, fromtype, fromlen);
  if (out == nullptr) {
    cf_conversion_error();
    return nullptr;
  }
  if (tolen != nullptr) *tolen = static_cast<FLDLEN>(outlen);
  return out;
}

int Fadds(FBFR *fb, FLDID fieldid, char *value) {
  return CFadd(fb, fieldid, value, 0, FLD_STRING);
}

int Fchgs(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value) {
  return CFchg(fb, fieldid, occ, value, 0, FLD_STRING);
}

char *Ffinds(FBFR *fb, FLDID fieldid, FLDOCC occ) {
  return CFfind(fb, fieldid, occ, nullptr, FLD_STRING);
}

int Fgets(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value) {
  return CFget(fb, fieldid, occ, value, nullptr, FLD_STRING);
}

char *Fgetsa(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *extralen) {
  return CFgetalloc(fb, fieldid, occ, FLD_STRING, extralen);
}

void Fidnm_unload() { Fidnm_unload32(); }
void Fnmid_unload() { Fnmid_unload32(); }

void F_error(char *msg) {
  if (Ferror == 0) return;
  if (msg != nullptr) {
    fprintf(stderr, "%s: %s\n", msg, Fstrerror(Ferror));
  } else {
    fprintf(stderr, "%s\n", Fstrerror(Ferror));
  }
}

int Fextread(FBFR *fbfr, FILE *iop) {
  if (fbfr == nullptr || iop == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  try {
    extreader reader(iop);
    try {
      if (!reader.parse()) {
        F16ERROR(FEUNIX, "end of input");
        return -1;
      }
    } catch (const extreader::unknown_field &) {
      F16ERROR(FBADNAME, "unknown field name");
      return -1;
    } catch (const basic_parser_error &) {
      F16ERROR(FSYNTAX, "invalid input");
      return -1;
    }
    FLDID32 id = BADFLDID;
    FLDOCC32 occ = 0;
    while (Fnext32(reader.get(), &id, &occ, nullptr, nullptr) == 1) {
      if (Fldtype32(id) > FLD_CARRAY) {
        F16ERROR(FBADNAME, "field type is not available in FML16");
        return -1;
      }
    }
    if (Finit(fbfr, Fsizeof(fbfr)) == -1) {
      return -1;
    }
    return F32to16(fbfr, reader.get());
  } catch (const std::exception &e) {
    F16ERROR(FSYNTAX, e.what());
    return -1;
  }
}

static void print_bytes16(FILE *iop, const char *v, long len) {
  for (long i = 0; i < len; i++, v++) {
    if (isprint(static_cast<unsigned char>(*v))) {
      fputc(*v, iop);
    } else {
      fprintf(iop, "\\%02x", *v & 0xff);
    }
  }
}

int Ffprint(FBFR *fb, FILE *iop) {
  if (fb == nullptr || iop == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  char *end = endp(fb);
  for (char *p = hdr(fb)->records; p < end; p += recsize(p)) {
    auto id = rd16(p);
    auto *name = name_of(id);
    if (name != nullptr) {
      fprintf(iop, "%s\t", name);
    } else {
      fprintf(iop, "(FLDID(%d))\t", id);
    }
    auto *v = recdata(p);
    switch (Fldtype(id)) {
      case FLD_SHORT: {
        short sv;
        memcpy(&sv, v, sizeof(sv));
        fprintf(iop, "%d", sv);
        break;
      }
      case FLD_LONG: {
        long lv;
        memcpy(&lv, v, sizeof(lv));
        fprintf(iop, "%ld", lv);
        break;
      }
      case FLD_CHAR:
        print_bytes16(iop, v, 1);
        break;
      case FLD_FLOAT: {
        float fv;
        memcpy(&fv, v, sizeof(fv));
        fprintf(iop, "%g", static_cast<double>(fv));
        break;
      }
      case FLD_DOUBLE: {
        double dv;
        memcpy(&dv, v, sizeof(dv));
        fprintf(iop, "%g", dv);
        break;
      }
      case FLD_STRING: {
        auto dl = datalen(p);
        print_bytes16(iop, v, dl > 0 ? dl - 1 : 0);
        break;
      }
      case FLD_CARRAY:
        print_bytes16(iop, v, datalen(p));
        break;
    }
    fputc('\n', iop);
  }
  fputc('\n', iop);
  return 1;
}

int Fprint(FBFR *fb) { return Ffprint(fb, stdout); }

FLDID Fmkfldid(int type, FLDID num) {
  if (num < 1 || num > 0x1fff) {
    F16ERROR(FBADFLD, "bad field number");
    return BADFLDID;
  }
  if (type < FLD_SHORT || type > FLD_CARRAY) {
    F16ERROR(FTYPERR, "bad field type");
    return BADFLDID;
  }
  return (FLDID)(((unsigned short)(type) << 13) | num);
}

int Fldtype(FLDID id) { return (int)(((unsigned short)(id) >> 13) & 0x7); }

FLDOCC Fldno(FLDID id) { return (FLDOCC)((unsigned short)(id)&0x1FFF); }

char *Ftype(FLDID fieldid) {
  // same contract as the 32-bit Ftype32: known types answer with
  // their name, reserved type 7 fails FTYPERR
  static char *const names[] = {const_cast<char *>("short"),
                                const_cast<char *>("long"),
                                const_cast<char *>("char"),
                                const_cast<char *>("float"),
                                const_cast<char *>("double"),
                                const_cast<char *>("string"),
                                const_cast<char *>("carray")};
  auto type = Fldtype(fieldid);
  if (type <= FLD_CARRAY) {
    return names[type];
  }
  Ferror = FTYPERR;
  return nullptr;
}

// 16<->32 conversion, the platform's in-place shape: the caller
// provides the destination buffer and receives a status
int F16to32(FBFR32 *out, FBFR *fb16) {
  if (out == nullptr || fb16 == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  char *end = endp(fb16);
  for (char *p = hdr(fb16)->records; p < end; p += recsize(p)) {
    auto id = rd16(p);
    auto id32 = Fmkfldid32((id >> 13) & 0x7, id & 0x1FFF);
    if (Fadd32(out, id32, recdata(p), datalen(p)) == -1) {
      return -1;
    }
  }
  return 1;
}

int F32to16(FBFR *out, FBFR32 *fb32) {
  if (out == nullptr || fb32 == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  auto id = static_cast<FLDID32>(0);
  FLDOCC32 occ = 0;
  while (Fnext32(fb32, &id, &occ, nullptr, nullptr) == 1) {
    FLDLEN32 len = 0;
    auto *v = Ffind32(fb32, id, occ, &len);
    if (Fldtype32(id) >= FLD_PTR) {
      F16ERROR(FNOSPACE, "embedded field types cannot be stored in FML16");
      return -1;
    }
    if (v == nullptr ||
        Fadd(out, Fmkfldid(Fldtype32(id), Fldno32(id)),
             const_cast<char *>(v), static_cast<FLDLEN>(len)) == -1) {
      return -1;
    }
  }
  return 1;
}

namespace fux::fml16 {

void error(int err) { F16ERROR(err, "FML16 API error"); }

int map_error() {
  auto err = Ferror32;
  F16ERROR(err == 0 ? FEINVAL : err, "FML32 conversion failed");
  return -1;
}

FBFR32 *to_fml32(FBFR *src) {
  if (src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return nullptr;
  }
  auto out = Falloc32(16, std::max<long>(2048, Fused(src) * 4));
  if (out == nullptr) {
    map_error();
    return nullptr;
  }
  if (F16to32(out, src) == -1) {
    Ffree32(out);
    map_error();
    return nullptr;
  }
  return out;
}

int from_fml32(FBFR *dest, FBFR32 *src) {
  if (dest == nullptr || src == nullptr) {
    F16ERROR(FEINVAL, "bad argument");
    return -1;
  }
  if (Finit(dest, Fsizeof(dest)) == -1) return -1;
  return F32to16(dest, src);
}

}  // namespace fux::fml16

static void cf_conversion_error() {
  auto err = Ferror32;
  F16ERROR(err == 0 ? FEINVAL : err, "type conversion failed");
}

int CFadd(FBFR *fb, FLDID fieldid, char *value, FLDLEN len, int usrdtyp) {
  FLDLEN32 converted_len = 0;
  auto converted = Ftypcvt32(&converted_len, Fldtype(fieldid), value, usrdtyp,
                             len);
  if (converted == nullptr) {
    cf_conversion_error();
    return -1;
  }
  return Fadd(fb, fieldid, converted, static_cast<FLDLEN>(converted_len));
}

int CFchg(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value, FLDLEN len,
          int usrdtyp) {
  FLDLEN32 converted_len = 0;
  auto converted = Ftypcvt32(&converted_len, Fldtype(fieldid), value, usrdtyp,
                             len);
  if (converted == nullptr) {
    cf_conversion_error();
    return -1;
  }
  return Fchg(fb, fieldid, occ, converted,
              static_cast<FLDLEN>(converted_len));
}

char *CFfind(FBFR *fb, FLDID fieldid, FLDOCC occ, FLDLEN *len,
             int usrdtyp) {
  FLDLEN native_len = 0;
  auto value = Ffind(fb, fieldid, occ, &native_len);
  if (value == nullptr) return nullptr;
  FLDLEN32 converted_len = 0;
  auto converted = Ftypcvt32(&converted_len, usrdtyp, value, Fldtype(fieldid),
                             native_len);
  if (converted == nullptr) {
    cf_conversion_error();
    return nullptr;
  }
  if (len != nullptr) *len = static_cast<FLDLEN>(converted_len);
  return converted;
}

FLDOCC Ffindocc(FBFR *fb, FLDID fieldid, char *value, FLDLEN len) {
  auto count = fml16_count(fb, fieldid);
  for (FLDOCC occ = 0; occ < count; occ++) {
    FLDLEN native_len = 0;
    auto native = Ffind(fb, fieldid, occ, &native_len);
    if (compare_values16(fieldid, native, value, native_len, len) == 0) {
      return occ;
    }
  }
  F16ERROR(FNOTPRES, "field value not present");
  return -1;
}

FLDOCC CFfindocc(FBFR *fb, FLDID fieldid, char *value, FLDLEN len,
                 int usrdtyp) {
  FLDLEN32 converted_len = 0;
  auto converted = Ftypcvt32(&converted_len, Fldtype(fieldid), value, usrdtyp,
                             len);
  if (converted == nullptr) {
    cf_conversion_error();
    return -1;
  }
  return Ffindocc(fb, fieldid, converted,
                  static_cast<FLDLEN>(converted_len));
}

int CFget(FBFR *fb, FLDID fieldid, FLDOCC occ, char *value, FLDLEN *len,
          int usrdtyp) {
  FLDLEN available = 0;
  FLDLEN converted_len = 0;
  auto converted = CFfind(fb, fieldid, occ, &converted_len, usrdtyp);
  if (converted == nullptr) return -1;
  if (len != nullptr) {
    available = *len;
    *len = converted_len;
  }
  if (len != nullptr && available != 0 && converted_len > available) {
    F16ERROR(FNOSPACE, "destination is too small");
    return -1;
  }
  memcpy(value, converted, converted_len);
  return 1;
}

char *CFgetalloc(FBFR *fb, FLDID fieldid, FLDOCC occ, int usrdtyp,
                 FLDLEN *extralen) {
  FLDLEN len = 0;
  auto value = CFfind(fb, fieldid, occ, &len, usrdtyp);
  if (value == nullptr) return nullptr;
  auto extra = extralen == nullptr ? 0 : *extralen;
  auto out = static_cast<char *>(malloc(len + extra));
  if (out == nullptr) {
    F16ERROR(FMALLOC, "allocation failed");
    return nullptr;
  }
  memcpy(out, value, len);
  if (extralen != nullptr) *extralen = len + extra;
  return out;
}

char *Fboolco(char *expression) { return Fboolco32(expression); }

void Fboolpr(char *tree, FILE *iop) { Fboolpr32(tree, iop); }

int Fboolev(FBFR *fb, char *tree) {
  auto converted = fux::fml16::to_fml32(fb);
  if (converted == nullptr) return -1;
  auto rc = Fboolev32(converted, tree);
  Ffree32(converted);
  return rc == -1 ? fux::fml16::map_error() : rc;
}

double Ffloatev(FBFR *fb, char *tree) {
  auto converted = fux::fml16::to_fml32(fb);
  if (converted == nullptr) return -1;
  auto rc = Ffloatev32(converted, tree);
  Ffree32(converted);
  return rc;
}

// see fml32narrow32 in fbfr32.h for the encoding contract; FML16 longs
// narrow the same way (pinned on 12.2.2 and 22.1.1)
int fml16narrow32(void *mem, bool zero_extend) {
  auto *h = static_cast<fbfr16 *>(mem);
  char *end = reinterpret_cast<char *>(h) + h->len;
  for (char *p = h->records; p < end; p += recsize(p)) {
    if (((rd16(p) >> 13) & 0x7) == FLD_LONG) {
      long v;
      memcpy(&v, p + 2, sizeof(v));
      if (!zero_extend && (v < -2147483648L || v > 4294967295L)) {
        return -1;
      }
      long nv = zero_extend ? static_cast<long>(static_cast<uint32_t>(v))
                            : static_cast<long>(static_cast<int32_t>(v));
      memcpy(p + 2, &nv, sizeof(nv));
    }
  }
  return 1;
}
