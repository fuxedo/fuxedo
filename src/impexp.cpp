// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// tpimport/tpexport in the platform's portable wire format.
//
// Exported bytes are a DER wrapper (pinned against 12.2.2 goldens):
//   FML32, FML, STRING, XML, views:
//                  SEQUENCE { OID 1.3.6.1.4.1...7.1,
//                    [0] { SEQUENCE { INTEGER 0, PrintableString type,
//                       PrintableString view name (views only),
//                       OCTET STRING image } } }
//   CARRAY, X_OCTET:
//                  SEQUENCE { OID 1.2.840.113549.1.7.1,
//                    [0] { OCTET STRING raw } }
// The whole export is zero-padded to a multiple of 8. TPEX_STRING
// base64-encodes the DER. FML32/FML images are big-endian record
// streams sorted by field id; view images hold big-endian member
// words; STRING images carry a big-endian length word; CARRAY and
// X_OCTET carry raw bytes with an explicit export length.

#include "impexp.h"

#include <arpa/inet.h>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include <fml.h>

#include "misc.h"
#include "fbfr32.h"
#include "fbfr16.h"
#include "view32.h"
#include "errors.h"
#include "tpmem.h"

namespace fux::impexp {

// the internal header in front of every tpalloc'd buffer (src/tpmem.h)
static tpmem *memhdr(char *ptr) {
  return reinterpret_cast<tpmem *>(ptr) - 1;
}

// a caller-supplied target becomes the wire type: the content is
// replaced wholesale, and callers (tuxedo-python preallocates FML32,
// the gateways CARRAY) rely on the platform's replace-the-buffer
// semantics the raw image used to give them
void retarget(char *buf, const char *type, const char *subtype) {
  auto *mem = memhdr(buf);
  memset(mem->type, 0, sizeof(mem->type));
  strncat(mem->type, type, sizeof(mem->type) - 1);
  memset(mem->subtype, 0, sizeof(mem->subtype));
  if (subtype != nullptr) {
    strncat(mem->subtype, subtype, sizeof(mem->subtype) - 1);
  }
}

long oracle_buflen(long n) {
  if (n <= 1024) {
    return 1024;
  }
  return (n + 3) & ~3L;
}

namespace {

// DER tag+len pre-encoded OIDs as they appear on the wire
const char oid_fml[] = "\x06\x0a\x2b\x06\x01\x04\x01\xa3\x7a\x01\x07\x01";
const char oid_carray[] = "\x06\x09\x2a\x86\x48\x86\xf7\x0d\x01\x07\x01";

void put_len(std::string &o, size_t n) {
  if (n < 0x80) {
    o += static_cast<char>(n);
  } else if (n <= 0xff) {
    o += static_cast<char>(0x81);
    o += static_cast<char>(n);
  } else if (n <= 0xffff) {
    o += static_cast<char>(0x82);
    o += static_cast<char>(n >> 8);
    o += static_cast<char>(n);
  } else if (n <= 0xffffff) {
    o += static_cast<char>(0x83);
    o += static_cast<char>(n >> 16);
    o += static_cast<char>(n >> 8);
    o += static_cast<char>(n);
  } else {
    o += static_cast<char>(0x84);
    o += static_cast<char>(n >> 24);
    o += static_cast<char>(n >> 16);
    o += static_cast<char>(n >> 8);
    o += static_cast<char>(n);
  }
}

void put_tlv(std::string &o, char tag, const std::string &v) {
  o += tag;
  put_len(o, v.size());
  o += v;
}

void put_be32(std::string &o, uint32_t v) {
  o += static_cast<char>(v >> 24);
  o += static_cast<char>(v >> 16);
  o += static_cast<char>(v >> 8);
  o += static_cast<char>(v);
}

void put_be64(std::string &o, uint64_t v) {
  for (int i = 7; i >= 0; i--) {
    o += static_cast<char>(v >> (i * 8));
  }
}

void pad4(std::string &o) {
  while (o.size() % 4) {
    o += '\0';
  }
}

struct wire_rec {
  uint32_t id;
  std::string bytes;
};

void var_rec(std::string &o, uint32_t id, const std::string &data) {
  put_be32(o, id);
  put_be32(o, static_cast<uint32_t>(data.size() + 8));
  put_be32(o, static_cast<uint32_t>(data.size()));
  o += data;
  pad4(o);
}

// narrow a 64-bit long the way the pinned export does: 12.x fails
// values outside [-2^31, 2^32-1] and sign-extends on read; 22.x
// truncates silently and zero-extends
bool narrow_long(long v, bool is221, uint32_t &out, long &err) {
  if (!is221 && (v < -2147483648L || v > 4294967295L)) {
    err = TPESYSTEM;
    return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

// build the platform image of an FML32 buffer; `top` distinguishes the
// outer buffer from embedded copies (the 6th header word is written
// host-order in embedded copies, pinned on 12.2.2)
bool fml32_wire(Fbfr32 *f, bool narrow, bool is221, bool top,
                std::string &img) {
  std::vector<wire_rec> recs;
  bool has_nested = false;
  char *p = f->wire_data();
  // used() covers the 12-byte fuxedo header too; records start after it
  char *end = f->wire_data() + f->wire_used() - 12;
  while (p < end) {
    uint32_t id;
    memcpy(&id, p, sizeof(id));
    auto t = fux_fldtype32(id);
    auto klass = Fbfr32::fldclass(id);
    wire_rec r;
    r.id = id;
    if (klass == Fbfr32::FIELD8) {
      auto fd = reinterpret_cast<field8b *>(p);
      put_be32(r.bytes, id);
      if (t == FLD_SHORT) {
        put_be32(r.bytes, static_cast<uint32_t>(static_cast<int32_t>(fd->s())));
      } else if (t == FLD_CHAR) {
        put_be32(r.bytes, static_cast<unsigned char>(fd->c()));
      } else {
        float fv = fd->f();
        uint32_t bits;
        memcpy(&bits, &fv, sizeof(bits));
        put_be32(r.bytes, bits);
      }
      p += sizeof(field8b);
    } else if (klass == Fbfr32::FIELD16) {
      auto fd = reinterpret_cast<field16b *>(p);
      put_be32(r.bytes, id);
      if (t == FLD_DOUBLE) {
        double dv = fd->d();
        uint64_t bits;
        memcpy(&bits, &dv, sizeof(bits));
        put_be64(r.bytes, bits);
      } else {
        if (narrow) {
          uint32_t nv;
          long err = 0;
          if (!narrow_long(fd->l(), is221, nv, err)) {
            TPERROR(static_cast<int>(err),
                    "FLD_LONG value does not fit 32 bits");
            return false;
          }
          put_be32(r.bytes, nv);
        } else {
          // 22.x TPEX_XDR64LONG keeps longs at 64 bits
          put_be64(r.bytes, static_cast<uint64_t>(fd->l()));
        }
      }
      p += sizeof(field16b);
    } else {
      auto fd = reinterpret_cast<fieldn *>(p);
      uint32_t flen = fd->flen;
      if (t == FLD_FML32) {
        has_nested = true;
        // embedded buffers are self-delimiting: id + raw child image,
        // no length words (pinned)
        put_be32(r.bytes, id);
        if (!fml32_wire(reinterpret_cast<Fbfr32 *>(fd->data), narrow, is221,
                        false, r.bytes)) {
          return false;
        }
      } else {
        std::string rec;
        var_rec(rec, id, std::string(fd->data, flen));
        r.bytes = std::move(rec);
      }
      p = fd->data + fieldn::size(flen);
    }
    recs.push_back(std::move(r));
  }
  std::stable_sort(recs.begin(), recs.end(),
                   [](auto &a, auto &b) { return a.id < b.id; });

  std::string body;
  for (auto &r : recs) {
    body += r.bytes;
  }
  put_be32(img, 0xffffd8f0u);
  put_be32(img, static_cast<uint32_t>(24 + body.size()));
  // a top-level buffer carrying embedded FML32 reports 4000 on 12.x
  // regardless of its allocation class (pinned)
  put_be32(img, static_cast<uint32_t>(
                    top && has_nested ? 4000 : oracle_buflen(f->size())));
  put_be32(img, static_cast<uint32_t>(recs.size()));
  put_be32(img, 0);
  put_be32(img, 16);
  img += body;
  return true;
}

// the 16-bit FML image (pinned on 12.2.2): the FML32 shape with magic
// ffffd8f1, 4-byte ids keeping the 16-bit packing (type in bits 13-15)
// and 4-byte value words for every fixed type but double (8)
bool fml16_wire(fbfr16 *h, bool narrow, bool is221, std::string &img) {
  std::vector<wire_rec> recs;
  char *p = reinterpret_cast<char *>(h + 1);
  char *end = reinterpret_cast<char *>(h) + h->len;
  while (p + 4 <= end) {
    uint16_t id;
    memcpy(&id, p, 2);
    auto t = (id >> 13) & 7;
    wire_rec r;
    r.id = id;
    put_be32(r.bytes, id);
    if (t == 0) {  // short
      short sv;
      memcpy(&sv, p + 2, 2);
      put_be32(r.bytes, static_cast<uint32_t>(static_cast<int32_t>(sv)));
      p += 4;
    } else if (t == 2) {  // char
      put_be32(r.bytes, static_cast<unsigned char>(p[2]));
      p += 4;
    } else if (t == 3) {  // float
      float fv;
      memcpy(&fv, p + 2, 4);
      uint32_t bits;
      memcpy(&bits, &fv, sizeof(bits));
      put_be32(r.bytes, bits);
      p += 6;
    } else if (t == 1) {  // long
      long lv;
      memcpy(&lv, p + 2, 8);
      if (narrow) {
        uint32_t nv;
        long err = 0;
        if (!narrow_long(lv, is221, nv, err)) {
          TPERROR(static_cast<int>(err),
                  "FLD_LONG value does not fit 32 bits");
          return false;
        }
        put_be32(r.bytes, nv);
      } else {
        // 22.x TPEX_XDR64LONG keeps longs at 64 bits
        put_be64(r.bytes, static_cast<uint64_t>(lv));
      }
      p += 10;
    } else if (t == 4) {  // double
      double dv;
      memcpy(&dv, p + 2, 8);
      uint64_t bits;
      memcpy(&bits, &dv, sizeof(bits));
      put_be64(r.bytes, bits);
      p += 10;
    } else {  // string/carray
      uint16_t total;
      memcpy(&total, p + 2, 2);
      uint32_t len = total >= 4 ? total - 4 : 0;
      // the 16-bit wire counts one length word: len + 4 (pinned)
      put_be32(r.bytes, len + 4);
      put_be32(r.bytes, len);
      r.bytes.append(p + 4, len);
      pad4(r.bytes);
      p += 4 + (len & 1 ? len + 1 : len);
    }
    recs.push_back(std::move(r));
  }
  std::stable_sort(recs.begin(), recs.end(),
                   [](auto &a, auto &b) { return a.id < b.id; });

  std::string body;
  for (auto &r : recs) {
    body += r.bytes;
  }
  put_be32(img, 0xffffd8f1u);
  put_be32(img, static_cast<uint32_t>(24 + body.size()));
  put_be32(img, static_cast<uint32_t>(oracle_buflen(h->buflen)));
  put_be32(img, static_cast<uint32_t>(recs.size()));
  put_be32(img, 0);
  put_be32(img, 16);
  img += body;
  return true;
}

namespace {

// the platform's machine-independent view image (pinned on 12.2.2):
// fixed members are big-endian words (short sign-extended and char
// zero-extended into 4 bytes, long 4 bytes, float 4, double 8),
// string/carray members are a 4-byte length word (the declared element
// size) followed by the raw element bytes; every member block pads to
// 4, doubles align to 8. Counted (C/L flag) members have no recorded
// wire format and are rejected.
struct wireview {
  std::vector<int32_t> offs;
  int32_t size = 0;
};

bool view_wire_layout(const fux::view::viewdef &v, wireview &w, bool narrow) {
  int32_t off = 0;
  for (const auto &m : v.members) {
    if ((m.flags & (F_COUNT | F_LENGTH)) != 0) {
      TPERROR(TPESYSTEM, "counted view members have no wire format");
      return false;
    }
    // 22.x TPEX_XDR64LONG carries longs at 64 bits (the 22.x view image
    // layout is unrecorded until the CI golden pass; wide longs align
    // to 8 here)
    int align =
        (m.type == FLD_DOUBLE || (m.type == FLD_LONG && !narrow)) ? 8 : 4;
    off = (off + align - 1) & ~(align - 1);
    w.offs.push_back(off);
    int32_t span;
    switch (m.type) {
      case FLD_SHORT:
      case FLD_CHAR:
      case FLD_FLOAT:
        span = 4 * m.count;
        break;
      case FLD_LONG:
        span = (narrow ? 4 : 8) * m.count;
        break;
      case FLD_DOUBLE:
        span = 8 * m.count;
        break;
      default:
        span = m.count * (4 + m.elsize);
    }
    off += span;
    off = (off + 3) & ~3;
  }
  w.size = off;
  return true;
}

void put_be32_at(std::string &s, size_t at, uint32_t v) {
  s[at] = static_cast<char>(v >> 24);
  s[at + 1] = static_cast<char>(v >> 16);
  s[at + 2] = static_cast<char>(v >> 8);
  s[at + 3] = static_cast<char>(v);
}

void put_be64_at(std::string &s, size_t at, uint64_t v) {
  for (int i = 7; i >= 0; i--) {
    s[at + (7 - i)] = static_cast<char>(v >> (i * 8));
  }
}

bool view_wire(const fux::view::viewdef &v, const char *data, bool narrow,
               bool is221, std::string &img) {
  wireview w;
  if (!view_wire_layout(v, w, narrow)) {
    return false;
  }
  img.assign(static_cast<size_t>(w.size), '\0');
  for (size_t i = 0; i < v.members.size(); i++) {
    const auto &m = v.members[i];
    size_t at = static_cast<size_t>(w.offs[i]);
    const char *base = data + m.off;
    for (int32_t k = 0; k < m.count; k++) {
      switch (m.type) {
        case FLD_SHORT: {
          short sv;
          memcpy(&sv, base + k * m.elsize, 2);
          put_be32_at(img, at + 4 * static_cast<size_t>(k),
                      static_cast<uint32_t>(static_cast<int32_t>(sv)));
          break;
        }
        case FLD_CHAR:
          img[at + 4 * static_cast<size_t>(k) + 3] = base[k * m.elsize];
          break;
        case FLD_FLOAT: {
          float fv;
          memcpy(&fv, base + k * m.elsize, 4);
          uint32_t bits;
          memcpy(&bits, &fv, sizeof(bits));
          put_be32_at(img, at + 4 * static_cast<size_t>(k), bits);
          break;
        }
        case FLD_DOUBLE: {
          double dv;
          memcpy(&dv, base + k * m.elsize, 8);
          uint64_t bits;
          memcpy(&bits, &dv, sizeof(bits));
          put_be64_at(img, at + 8 * static_cast<size_t>(k), bits);
          break;
        }
        case FLD_LONG: {
          long lv;
          memcpy(&lv, base + k * m.elsize, 8);
          if (narrow) {
            uint32_t nv;
            long err = 0;
            if (!narrow_long(lv, is221, nv, err)) {
              TPERROR(static_cast<int>(err),
                      "FLD_LONG value does not fit 32 bits");
              return false;
            }
            put_be32_at(img, at + 4 * static_cast<size_t>(k), nv);
          } else {
            put_be64_at(img, at + 8 * static_cast<size_t>(k),
                        static_cast<uint64_t>(lv));
          }
          break;
        }
        default: {  // string/carray
          size_t b = at + static_cast<size_t>(k) * (4 + m.elsize);
          put_be32_at(img, b, static_cast<uint32_t>(m.elsize));
          img.replace(b + 4, m.elsize, base + k * m.elsize, m.elsize);
        }
      }
    }
  }
  return true;
}

}  // namespace

// wrap payload in the DER envelope. `physical` is emitted in the
// OCTET STRING position while `declared` feeds every length field
// (they differ for an empty STRING, pinned); `name` is the second
// PrintableString views carry. The export zero-pads to a multiple of
// 8 (pinned on the 12.2.2 goldens)
std::string wrap_der(const char *oid, const std::string &type,
                     const std::string &name, const std::string &physical,
                     size_t declared) {
  std::string inner;
  // INTEGER 0 (the flags word: tpexport flag bits are transport
  // hints, the stored value is always 0)
  inner += std::string("\x02\x01", 2);
  inner += '\x00';
  put_tlv(inner, '\x13', type);
  if (!name.empty()) {
    put_tlv(inner, '\x13', name);
  }
  inner += '\x04';
  put_len(inner, declared);
  inner += physical;
  std::string a0;
  put_tlv(a0, '\x30', inner);
  std::string out(oid, oid[1] + 2);
  put_tlv(out, '\xa0', a0);
  std::string seq;
  put_tlv(seq, '\x30', out);
  seq.append((8 - seq.size() % 8) % 8, '\0');
  return seq;
}

}  // namespace

int export_buffer(char *ibuf, long ilen, char *ostr, long *olen, long flags,
                  bool narrow, bool is221) {
  auto mem = memhdr(ibuf);
  const char *type = mem->type;

  std::string payload;
  std::string oid;
  std::string name;
  size_t declared = 0;
  if (strncmp(type, "FML32", 6) == 0) {
    if (!fml32_wire(reinterpret_cast<Fbfr32 *>(mem->data), narrow, is221, true,
                    payload)) {
      return -1;
    }
    declared = payload.size();
    oid.assign(oid_fml, sizeof(oid_fml) - 1);
  } else if (strncmp(type, "FML", 4) == 0) {
    if (!fml16_wire(reinterpret_cast<fbfr16 *>(mem->data), narrow, is221,
                    payload)) {
      return -1;
    }
    declared = payload.size();
    oid.assign(oid_fml, sizeof(oid_fml) - 1);
  } else if (strncmp(type, "STRING", 7) == 0) {
    size_t slen = strlen(mem->data);
    put_be32(payload, static_cast<uint32_t>(slen));
    if (slen > 0) {
      // data with its NUL, padded to 4; an empty string carries the
      // length word alone (pinned)
      payload.append(mem->data, slen + 1);
      pad4(payload);
    }
    // declared covers the data only for non-empty strings (pinned)
    declared = 4 + (slen > 0 ? (slen + 1 + 3) / 4 * 4 : 0);
    oid.assign(oid_fml, sizeof(oid_fml) - 1);
  } else if (strncmp(type, "VIEW32", 7) == 0 || strncmp(type, "VIEW", 5) == 0) {
    const bool is32 = strncmp(type, "VIEW32", 7) == 0;
    auto v = is32 ? fux::view::get(mem->subtype)
                  : fux::view::get16(mem->subtype);
    if (v == nullptr) {
      TPERROR(TPESYSTEM, "unknown VIEW %.16s", mem->subtype);
      return -1;
    }
    if (!view_wire(*v, mem->data, narrow, is221, payload)) {
      return -1;
    }
    name = v->name;
    declared = payload.size();
    oid.assign(oid_fml, sizeof(oid_fml) - 1);
  } else if (strncmp(type, "XML", 4) == 0) {
    // the platform wants an explicit length for XML (ilen 0 answers
    // TPESYSTEM) and stores the raw bytes (pinned on 12.2.2)
    if (ilen == 0) {
      TPERROR(TPESYSTEM, "XML export requires a length");
      return -1;
    }
    payload.assign(mem->data, static_cast<size_t>(ilen));
    declared = payload.size();
    oid.assign(oid_fml, sizeof(oid_fml) - 1);
  } else if (strncmp(type, "CARRAY", 7) == 0 ||
             strncmp(type, "X_OCTET", 8) == 0) {
    const bool octet = strncmp(type, "X_OCTET", 8) == 0;
    if (octet && ilen == 0) {
      // X_OCTET has no used-length function (pinned on 12.2.2)
      TPERROR(TPESYSTEM, "X_OCTET export requires a length");
      return -1;
    }
    long used = ilen != 0 ? ilen : fux::mem::bufsize(ibuf, 0);
    payload.assign(mem->data, static_cast<size_t>(used));
    declared = payload.size();
    oid.assign(oid_carray, sizeof(oid_carray) - 1);
  } else {
    // X_COMMON and anything else the platform does not export
    TPERROR(TPESYSTEM, "type %.8s does not export", type);
    return -1;
  }

  std::string der;
  if (oid == std::string(oid_carray, sizeof(oid_carray) - 1)) {
    // bare [0] { OCTET STRING }, the export pads to 8
    std::string a0;
    put_tlv(a0, '\x04', payload);
    std::string out(oid.data(), oid[1] + 2);
    put_tlv(out, '\xa0', a0);
    put_tlv(der, '\x30', out);
    der.append((8 - der.size() % 8) % 8, '\0');
  } else {
    der = wrap_der(oid.data(), type, name, payload, declared);
  }

  if (flags & TPEX_STRING) {
    long need = static_cast<long>(base64chars(der.size())) + 1;
    if (*olen < need) {
      TPERROR(TPELIMIT, "Output buffer too small");
      *olen = need;
      return -1;
    }
    auto n = base64encode(der.data(), der.size(), ostr, *olen);
    ostr[n] = '\0';
    *olen = need;
  } else {
    if (*olen < static_cast<long>(der.size())) {
      TPERROR(TPELIMIT, "Output buffer too small");
      *olen = static_cast<long>(der.size());
      return -1;
    }
    memcpy(ostr, der.data(), der.size());
    *olen = static_cast<long>(der.size());
  }
  fux::atmi::reset_tperrno();
  return 1;
}

namespace {

struct cursor {
  const char *p;
  const char *end;
  bool ok = true;

  uint8_t byte() {
    if (p >= end) {
      ok = false;
      return 0;
    }
    return static_cast<uint8_t>(*p++);
  }
  uint32_t len() {
    uint8_t b = byte();
    if (!ok) {
      return 0;
    }
    if (!(b & 0x80)) {
      return b;
    }
    int n = b & 0x7f;
    if (n > 4) {
      ok = false;
      return 0;
    }
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
      v = (v << 8) | byte();
    }
    return v;
  }
  std::string take(uint32_t n) {
    if (static_cast<size_t>(end - p) < n) {
      ok = false;
      return "";
    }
    std::string out(p, n);
    p += n;
    return out;
  }
};

// parse an FML32 image (big-endian records) into a fresh fuxedo buffer
bool fml32_from_wire(const std::string &img, bool narrow, bool is221,
                     char **obuf) {
  if (img.size() < 24 ||
      (static_cast<uint32_t>(static_cast<uint8_t>(img[0])) << 24 |
       static_cast<uint32_t>(static_cast<uint8_t>(img[1])) << 16 |
       static_cast<uint32_t>(static_cast<uint8_t>(img[2])) << 8 |
       static_cast<uint32_t>(static_cast<uint8_t>(img[3]))) != 0xffffd8f0u) {
    TPERROR(TPESYSTEM, "Malformed FML32 import buffer");
    return false;
  }
  uint32_t count = static_cast<uint32_t>(static_cast<uint8_t>(img[12])) << 24 |
                   static_cast<uint32_t>(static_cast<uint8_t>(img[13])) << 16 |
                   static_cast<uint32_t>(static_cast<uint8_t>(img[14])) << 8 |
                   static_cast<uint32_t>(static_cast<uint8_t>(img[15]));
  if (*obuf == nullptr) {
    *obuf = ::tpalloc((char *)"FML32", nullptr,
                      oracle_buflen(static_cast<long>(img.size())));
    if (*obuf == nullptr) {
      return false;
    }
  } else {
    // the platform does not grow a caller-supplied target: too small
    // is an error (pinned: 12.2 answers TPEINVAL/TPESYSTEM)
    if (static_cast<size_t>(memhdr(*obuf)->size) < img.size()) {
      TPERROR(TPESYSTEM, "import target buffer too small");
      return false;
    }
    // the content replaces whatever the buffer held; reset it to an
    // empty buffer over the same data capacity (mem->size is the data
    // capacity)
    auto nf = reinterpret_cast<Fbfr32 *>(memhdr(*obuf)->data);
    nf->init(static_cast<FLDLEN32>(memhdr(*obuf)->size));
  }
  Fbfr32 *f = reinterpret_cast<Fbfr32 *>(memhdr(*obuf)->data);

  auto be32 = [&img](size_t off) {
    return static_cast<uint32_t>(static_cast<uint8_t>(img[off])) << 24 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 1])) << 16 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 2])) << 8 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 3]));
  };

  size_t off = 24;
  for (uint32_t i = 0; i < count && off + 4 <= img.size(); i++) {
    uint32_t id = be32(off);
    off += 4;
    auto t = fux_fldtype32(id);
    auto klass = Fbfr32::fldclass(id);
    if (klass == Fbfr32::FIELD8) {
      uint32_t v = be32(off);
      off += 4;
      if (t == FLD_SHORT) {
        short sv = static_cast<short>(static_cast<int16_t>(v));
        Fadd32(reinterpret_cast<FBFR32 *>(f), id, reinterpret_cast<char *>(&sv),
               0);
      } else if (t == FLD_CHAR) {
        char cv = static_cast<char>(v);
        Fadd32(reinterpret_cast<FBFR32 *>(f), id, &cv, 0);
      } else {
        // assembling the big-endian bytes into an integer leaves the
        // value in host order for a straight memcpy
        float fv;
        memcpy(&fv, &v, sizeof(fv));
        Fadd32(reinterpret_cast<FBFR32 *>(f), id, reinterpret_cast<char *>(&fv),
               0);
      }
    } else if (klass == Fbfr32::FIELD16) {
      if (t == FLD_DOUBLE) {
        uint64_t bits = 0;
        for (int j = 0; j < 8; j++) {
          bits = (bits << 8) | static_cast<uint8_t>(img[off + j]);
        }
        double dv;
        memcpy(&dv, &bits, sizeof(dv));
        Fadd32(reinterpret_cast<FBFR32 *>(f), id, reinterpret_cast<char *>(&dv),
               0);
        off += 8;
      } else {
        long v;
        if (narrow) {
          uint32_t nv = be32(off);
          off += 4;
          if (is221) {
            v = static_cast<long>(nv);  // zero-extend (pinned 22.x)
          } else {
            v = static_cast<long>(static_cast<int32_t>(nv));  // sign-extend
          }
        } else {
          uint64_t bits = 0;
          for (int j = 0; j < 8; j++) {
            bits = (bits << 8) | static_cast<uint8_t>(img[off + j]);
          }
          v = static_cast<long>(bits);
          off += 8;
        }
        Fadd32(reinterpret_cast<FBFR32 *>(f), id, reinterpret_cast<char *>(&v),
               0);
      }
    } else if (t == FLD_FML32) {
      // embedded buffers are self-delimiting: id + raw child image
      if (off + 8 > img.size()) {
        tpfree(*obuf);
        *obuf = nullptr;
        TPERROR(TPESYSTEM, "Malformed FML32 import buffer");
        return false;
      }
      uint32_t clen = be32(off + 4);  // child length follows its magic
      if (off + clen > img.size()) {
        tpfree(*obuf);
        *obuf = nullptr;
        TPERROR(TPESYSTEM, "Malformed FML32 import buffer");
        return false;
      }
      char *child = nullptr;
      if (!fml32_from_wire(img.substr(off, clen), narrow, is221, &child)) {
        tpfree(*obuf);
        *obuf = nullptr;
        return false;
      }
      auto cdata = reinterpret_cast<FBFR32 *>(memhdr(child)->data);
      Fadd32(reinterpret_cast<FBFR32 *>(f), id,
             reinterpret_cast<char *>(cdata), Fsizeof32(cdata));
      tpfree(child);
      off += clen;
    } else {
      uint32_t datalen = be32(off + 4);
      off += 8;  // skip reclen and datalen words  // skip id, reclen and datalen words
      if (off + datalen > img.size()) {
        tpfree(*obuf);
        *obuf = nullptr;
        TPERROR(TPESYSTEM, "Malformed FML32 import buffer");
        return false;
      }
      Fadd32(reinterpret_cast<FBFR32 *>(f), id,
             const_cast<char *>(img.data()) + off, static_cast<FLDLEN32>(datalen));
      off += datalen;
      off = (off + 3) & ~size_t(3);
    }
  }
  fux::atmi::reset_tperrno();
  return true;
}

// parse a 16-bit FML image (big-endian records) into a fresh buffer
bool fml16_from_wire(const std::string &img, bool narrow, bool is221,
                     char **obuf) {
  if (img.size() < 24 ||
      (static_cast<uint32_t>(static_cast<uint8_t>(img[0])) << 24 |
       static_cast<uint32_t>(static_cast<uint8_t>(img[1])) << 16 |
       static_cast<uint32_t>(static_cast<uint8_t>(img[2])) << 8 |
       static_cast<uint32_t>(static_cast<uint8_t>(img[3]))) != 0xffffd8f1u) {
    TPERROR(TPESYSTEM, "Malformed FML import buffer");
    return false;
  }
  uint32_t count = static_cast<uint32_t>(static_cast<uint8_t>(img[12])) << 24 |
                   static_cast<uint32_t>(static_cast<uint8_t>(img[13])) << 16 |
                   static_cast<uint32_t>(static_cast<uint8_t>(img[14])) << 8 |
                   static_cast<uint32_t>(static_cast<uint8_t>(img[15]));
  if (*obuf == nullptr) {
    *obuf = ::tpalloc((char *)"FML", nullptr,
                      oracle_buflen(static_cast<long>(img.size())));
    if (*obuf == nullptr) {
      return false;
    }
  } else if (static_cast<size_t>(memhdr(*obuf)->size) < img.size()) {
    TPERROR(TPESYSTEM, "import target buffer too small");
    return false;
  } else {
    fml16init(memhdr(*obuf)->data, memhdr(*obuf)->size);
  }

  auto be32 = [&img](size_t off) {
    return static_cast<uint32_t>(static_cast<uint8_t>(img[off])) << 24 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 1])) << 16 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 2])) << 8 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 3]));
  };

  size_t off = 24;
  for (uint32_t i = 0; i < count && off + 8 <= img.size(); i++) {
    uint32_t id = be32(off);
    off += 4;
    auto t = (id >> 13) & 7;
    if (t == 0) {  // short
      short sv = static_cast<short>(static_cast<int16_t>(be32(off)));
      Fadd(reinterpret_cast<FBFR *>(memhdr(*obuf)->data),
           static_cast<FLDID>(id), reinterpret_cast<char *>(&sv), 0);
      off += 4;
    } else if (t == 2) {  // char
      char cv = static_cast<char>(be32(off));
      Fadd(reinterpret_cast<FBFR *>(memhdr(*obuf)->data),
           static_cast<FLDID>(id), &cv, 0);
      off += 4;
    } else if (t == 3) {  // float
      uint32_t v = be32(off);
      float fv;
      memcpy(&fv, &v, sizeof(fv));
      Fadd(reinterpret_cast<FBFR *>(memhdr(*obuf)->data),
           static_cast<FLDID>(id), reinterpret_cast<char *>(&fv), 0);
      off += 4;
    } else if (t == 1) {  // long
      long v;
      if (narrow) {
        uint32_t nv = be32(off);
        off += 4;
        if (is221) {
          v = static_cast<long>(nv);  // zero-extend (pinned 22.x)
        } else {
          v = static_cast<long>(static_cast<int32_t>(nv));  // sign-extend
        }
      } else {
        uint64_t bits = 0;
        for (int j = 0; j < 8; j++) {
          bits = (bits << 8) | static_cast<uint8_t>(img[off + j]);
        }
        v = static_cast<long>(bits);
        off += 8;
      }
      Fadd(reinterpret_cast<FBFR *>(memhdr(*obuf)->data),
           static_cast<FLDID>(id), reinterpret_cast<char *>(&v), 0);
    } else if (t == 4) {  // double
      uint64_t bits = 0;
      for (int j = 0; j < 8; j++) {
        bits = (bits << 8) | static_cast<uint8_t>(img[off + j]);
      }
      double dv;
      memcpy(&dv, &bits, sizeof(dv));
      Fadd(reinterpret_cast<FBFR *>(memhdr(*obuf)->data),
           static_cast<FLDID>(id), reinterpret_cast<char *>(&dv), 0);
      off += 8;
    } else {  // string/carray
      uint32_t datalen = be32(off + 4);
      off += 8;
      if (off + datalen > img.size()) {
        tpfree(*obuf);
        *obuf = nullptr;
        TPERROR(TPESYSTEM, "Malformed FML import buffer");
        return false;
      }
      Fadd(reinterpret_cast<FBFR *>(memhdr(*obuf)->data),
           static_cast<FLDID>(id),
           const_cast<char *>(img.data()) + off, static_cast<FLDLEN>(datalen));
      off += datalen;
      off = (off + 3) & ~size_t(3);
    }
  }
  fux::atmi::reset_tperrno();
  return true;
}

// parse a view image into a fresh view-typed buffer
bool view_from_wire(const std::string &img, fux::view::viewdef &v, bool is16,
                    bool narrow, bool is221, char **obuf) {
  wireview w;
  if (!view_wire_layout(v, w, narrow)) {
    return false;
  }
  if (img.size() < static_cast<size_t>(w.size)) {
    TPERROR(TPESYSTEM, "Malformed view import buffer");
    return false;
  }
  if (*obuf == nullptr) {
    *obuf = ::tpalloc(const_cast<char *>(is16 ? "VIEW" : "VIEW32"),
                      const_cast<char *>(v.name.c_str()), v.vsize);
    if (*obuf == nullptr) {
      return false;
    }
  }
  char *data = memhdr(*obuf)->data;

  auto be32 = [&img](size_t off) {
    return static_cast<uint32_t>(static_cast<uint8_t>(img[off])) << 24 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 1])) << 16 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 2])) << 8 |
           static_cast<uint32_t>(static_cast<uint8_t>(img[off + 3]));
  };

  memset(data, 0, static_cast<size_t>(v.vsize));
  for (size_t i = 0; i < v.members.size(); i++) {
    const auto &m = v.members[i];
    size_t at = static_cast<size_t>(w.offs[i]);
    for (int32_t k = 0; k < m.count; k++) {
      char *dst = data + m.off + k * m.elsize;
      switch (m.type) {
        case FLD_SHORT: {
          short sv = static_cast<short>(
              static_cast<int16_t>(be32(at + 4 * static_cast<size_t>(k))));
          memcpy(dst, &sv, 2);
          break;
        }
        case FLD_CHAR:
          dst[0] = img[at + 4 * static_cast<size_t>(k) + 3];
          break;
        case FLD_FLOAT: {
          uint32_t v32 = be32(at + 4 * static_cast<size_t>(k));
          memcpy(dst, &v32, 4);
          break;
        }
        case FLD_DOUBLE: {
          uint64_t bits = 0;
          for (int j = 0; j < 8; j++) {
            bits = (bits << 8) |
                   static_cast<uint8_t>(img[at + 8 * static_cast<size_t>(k) + j]);
          }
          memcpy(dst, &bits, 8);
          break;
        }
        case FLD_LONG: {
          long lv;
          if (narrow) {
            uint32_t nv = be32(at + 4 * static_cast<size_t>(k));
            if (is221) {
              lv = static_cast<long>(nv);  // zero-extend (pinned 22.x)
            } else {
              lv = static_cast<long>(static_cast<int32_t>(nv));  // sign-extend
            }
          } else {
            uint64_t bits = 0;
            for (int j = 0; j < 8; j++) {
              bits = (bits << 8) |
                     static_cast<uint8_t>(img[at + 8 * static_cast<size_t>(k) + j]);
            }
            lv = static_cast<long>(bits);
          }
          memcpy(dst, &lv, 8);
          break;
        }
        default: {  // string/carray
          size_t b = at + static_cast<size_t>(k) * (4 + m.elsize);
          memcpy(dst, img.data() + b + 4, m.elsize);
        }
      }
    }
  }
  fux::atmi::reset_tperrno();
  return true;
}

}  // namespace

int import_buffer(const char *wire, long wlen, char **obuf, long *olen,
                  bool text, bool narrow, bool is221) {
  std::string der;
  if (text) {
    // the export length counts a terminating NUL; the actual alphabet
    // is strlen-bound
    wlen = static_cast<long>(strlen(wire));
    size_t n = (static_cast<size_t>(wlen) + 3) / 4 * 3 + 4;
    der.resize(n);
    auto used = base64decode(wire, static_cast<size_t>(wlen), &der[0], n);
    der.resize(used);
  } else {
    der.assign(wire, static_cast<size_t>(wlen));
  }

  cursor c{der.data(), der.data() + der.size()};
  if (c.byte() != 0x30) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  c.len();  // outer SEQUENCE length (ignored; trailing pad tolerated)
  std::string oid = c.take(2);
  uint8_t olen_b = static_cast<uint8_t>(oid[1]);
  oid += c.take(olen_b);
  if (!c.ok) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }

  if (oid == std::string(oid_carray, sizeof(oid_carray) - 1)) {
    if (c.byte() != 0xa0) {
      TPERROR(TPESYSTEM, "Malformed import buffer");
      return -1;
    }
    c.len();
    if (c.byte() != 0x04) {
      TPERROR(TPESYSTEM, "Malformed import buffer");
      return -1;
    }
    auto n = c.len();
    std::string payload = c.take(n);
    if (!c.ok) {
      TPERROR(TPESYSTEM, "Malformed import buffer");
      return -1;
    }
    // X_OCTET exports are anonymous and import as CARRAY (pinned on
    // 12.2.2)
    long size = fux::impexp::oracle_buflen(static_cast<long>(payload.size()));
    if (*obuf == nullptr) {
      *obuf = ::tpalloc((char *)"CARRAY", nullptr, size);
      if (*obuf == nullptr) {
        return -1;
      }
    } else if (static_cast<size_t>(memhdr(*obuf)->size) < payload.size()) {
      *obuf = ::tprealloc(*obuf, static_cast<long>(payload.size()));
      if (*obuf == nullptr) {
        return -1;
      }
    }
    memcpy(memhdr(*obuf)->data, payload.data(), payload.size());
    retarget(*obuf, "CARRAY", nullptr);
    if (olen != nullptr) {
      *olen = static_cast<long>(payload.size());
    }
    fux::atmi::reset_tperrno();
    return 1;
  }

  if (oid != std::string(oid_fml, sizeof(oid_fml) - 1)) {
    TPERROR(TPESYSTEM, "Unknown import buffer format");
    return -1;
  }
  if (c.byte() != 0xa0) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  c.len();
  if (c.byte() != 0x30) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  c.len();
  if (c.byte() != 0x02) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  c.take(c.len());  // INTEGER flags: advisory, ignored
  if (c.byte() != 0x13) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  auto tlen = c.len();
  std::string type = c.take(tlen);
  std::string name;
  uint8_t tag = c.byte();
  if (tag == 0x13) {
    // views carry a second PrintableString with the view name
    auto nlen = c.len();
    name = c.take(nlen);
    tag = c.byte();
  }
  if (tag != 0x04) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  auto plen = c.len();
  std::string payload = c.take(plen);
  if (!c.ok) {
    TPERROR(TPESYSTEM, "Malformed import buffer");
    return -1;
  }
  if (type == "FML32") {
    char *buf = nullptr;
    char **target = *obuf == nullptr ? &buf : obuf;
    if (!fml32_from_wire(payload, narrow, is221, target)) {
      return -1;
    }
    if (*obuf == nullptr) {
      *obuf = buf;
    } else {
      retarget(*obuf, "FML32", nullptr);
    }
    if (olen != nullptr) {
      *olen = static_cast<long>(payload.size());
    }
    fux::atmi::reset_tperrno();
    return 1;
  }
  if (type == "FML") {
    char *buf = nullptr;
    char **target = *obuf == nullptr ? &buf : obuf;
    if (!fml16_from_wire(payload, narrow, is221, target)) {
      return -1;
    }
    if (*obuf == nullptr) {
      *obuf = buf;
    } else {
      retarget(*obuf, "FML", nullptr);
    }
    if (olen != nullptr) {
      *olen = static_cast<long>(payload.size());
    }
    fux::atmi::reset_tperrno();
    return 1;
  }
  if (type == "STRING") {
    if (payload.size() < 4) {
      TPERROR(TPESYSTEM, "Malformed import buffer");
      return -1;
    }
    uint32_t slen = static_cast<uint32_t>(static_cast<uint8_t>(payload[0]))
                        << 24 |
                    static_cast<uint32_t>(static_cast<uint8_t>(payload[1]))
                        << 16 |
                    static_cast<uint32_t>(static_cast<uint8_t>(payload[2]))
                        << 8 |
                    static_cast<uint32_t>(static_cast<uint8_t>(payload[3]));
    size_t avail = payload.size() - 4;
    size_t copy = slen == 0 ? 0 : std::min(avail, static_cast<size_t>(slen) + 1);
    if (*obuf == nullptr) {
      *obuf = ::tpalloc((char *)"STRING", nullptr,
                        oracle_buflen(static_cast<long>(copy)));
      if (*obuf == nullptr) {
        return -1;
      }
    } else if (static_cast<size_t>(memhdr(*obuf)->size) < copy + 1) {
      // STRING targets grow on import where an FML32 target fails
      // (pinned on 12.2.2)
      *obuf = ::tprealloc(*obuf, static_cast<long>(copy + 1));
      if (*obuf == nullptr) {
        return -1;
      }
    }
    memcpy(memhdr(*obuf)->data, payload.data() + 4, copy);
    memhdr(*obuf)->data[copy] = '\0';
    retarget(*obuf, "STRING", nullptr);
    if (olen != nullptr) {
      *olen = static_cast<long>(copy);
    }
    fux::atmi::reset_tperrno();
    return 1;
  }
  if (type == "VIEW32" || type == "VIEW") {
    const bool is16 = type == "VIEW";
    auto v = is16 ? fux::view::get16(name) : fux::view::get(name);
    if (v == nullptr) {
      // the registry answered Ferror32; tpimport reports TPESYSTEM
      // for an unknown view (the platform answer is unprobed)
      TPERROR(TPESYSTEM, "unknown VIEW %s", name.c_str());
      return -1;
    }
    if (!view_from_wire(payload, *v, is16, narrow, is221, obuf)) {
      return -1;
    }
    if (*obuf != nullptr) {
      retarget(*obuf, type.c_str(), v->name.c_str());
    }
    if (olen != nullptr) {
      *olen = static_cast<long>(payload.size());
    }
    fux::atmi::reset_tperrno();
    return 1;
  }
  if (type == "XML") {
    if (*obuf == nullptr) {
      *obuf = ::tpalloc((char *)"XML", nullptr,
                        oracle_buflen(static_cast<long>(payload.size())));
      if (*obuf == nullptr) {
        return -1;
      }
    } else if (static_cast<size_t>(memhdr(*obuf)->size) < payload.size() + 1) {
      *obuf = ::tprealloc(*obuf, static_cast<long>(payload.size()) + 1);
      if (*obuf == nullptr) {
        return -1;
      }
    }
    memcpy(memhdr(*obuf)->data, payload.data(), payload.size());
    memhdr(*obuf)->data[payload.size()] = '\0';
    retarget(*obuf, "XML", nullptr);
    if (olen != nullptr) {
      *olen = static_cast<long>(payload.size());
    }
    fux::atmi::reset_tperrno();
    return 1;
  }
  TPERROR(TPESYSTEM, "Unsupported import buffer type");
  return -1;
}

}  // namespace fux::impexp
