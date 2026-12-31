// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// tpimport/tpexport in the platform's portable wire format.
//
// Exported bytes are a DER wrapper (pinned against 12.2.2):
//   FML32, STRING: SEQUENCE { OID 1.3.6.1.4.1...7.1,
//                    [0] { SEQUENCE { INTEGER 0, PrintableString type,
//                                     OCTET STRING image } } }
//   CARRAY:        SEQUENCE { OID 1.2.840.113549.1.7.1,
//                    [0] { OCTET STRING raw } }, whole DER zero-padded
//                    to a 4-byte boundary
// TPEX_STRING base64-encodes the DER. FML32 images are big-endian
// records sorted by field id; STRING images carry a big-endian length
// word; CARRAY carries raw bytes with an explicit export length.

#include "impexp.h"

#include <arpa/inet.h>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include "misc.h"
#include "fbfr32.h"
#include "errors.h"
#include "tpmem.h"

namespace fux::impexp {

// the internal header in front of every tpalloc'd buffer (src/tpmem.h)
static tpmem *memhdr(char *ptr) {
  return reinterpret_cast<tpmem *>(ptr) - 1;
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
  } else {
    o += static_cast<char>(0x82);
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
                std::string &img, bool &padded) {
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
        // the trailer carries 4 extra zero bytes for a DOUBLE field
        // (host record size differs from the wire; pinned)
        padded = true;
        double dv = fd->d();
        uint64_t bits;
        memcpy(&bits, &dv, sizeof(bits));
        put_be64(r.bytes, bits);
      } else {
        uint32_t nv;
        long err = 0;
        if (!narrow_long(fd->l(), is221, nv, err)) {
          TPERROR(static_cast<int>(err),
                  "FLD_LONG value does not fit 32 bits");
          return false;
        }
        put_be32(r.bytes, nv);
      }
      p += sizeof(field16b);
    } else {
      auto fd = reinterpret_cast<fieldn *>(p);
      uint32_t flen = fd->flen;
      if (t == FLD_FML32) {
        has_nested = true;
        // the trailer carries 4 extra zero bytes when the buffer holds
        // a STRING, DOUBLE or FML32 field (their host record size
        // differs from the wire; pinned against 12.2.2 goldens)
        padded = true;
        // embedded buffers are self-delimiting: id + raw child image,
        // no length words (pinned)
        put_be32(r.bytes, id);
        if (!fml32_wire(reinterpret_cast<Fbfr32 *>(fd->data), narrow, is221,
                        false, r.bytes, padded)) {
          return false;
        }
      } else {
        if (t == FLD_STRING || t == FLD_DOUBLE) {
          padded = true;
        }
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

// wrap payload in the DER envelope. `physical` is emitted in the
// OCTET STRING position while `declared` feeds every length field
// (they differ for an empty STRING, pinned); `payload_pad` records
// whether the payload needed 4-byte alignment inside, which adds 4
// bytes to the trailer (pinned against the 12.2.2 goldens)
std::string wrap_der(const char *oid, const std::string &type,
                     const std::string &physical, size_t declared,
                     bool payload_pad) {
  std::string inner;
  // INTEGER 0 (the flags word: tpexport flag bits are transport
  // hints, the stored value is always 0)
  inner += std::string("\x02\x01", 2);
  inner += '\x00';
  put_tlv(inner, '\x13', type);
  inner += '\x04';
  put_len(inner, declared);
  inner += physical;
  std::string a0;
  put_tlv(a0, '\x30', inner);
  std::string out(oid, oid[1] + 2);
  put_tlv(out, '\xa0', a0);
  std::string seq;
  put_tlv(seq, '\x30', out);
  // trailing zeros: to the 4-byte boundary, plus 4 whenever the
  // payload carried internal padding
  size_t pad = (4 - seq.size() % 4) % 4;
  seq.append(pad + (payload_pad ? 4 : 0), '\x00');
  return seq;
}

}  // namespace

bool der_type(const char *type) {
  return strncmp(type, "FML32", 6) == 0 || strncmp(type, "STRING", 7) == 0 ||
         strncmp(type, "CARRAY", 7) == 0;
}

int export_buffer(char *ibuf, long ilen, char *ostr, long *olen, long flags,
                  bool narrow, bool is221) {
  auto mem = memhdr(ibuf);
  const char *type = mem->type;

  std::string payload;
  std::string oid;
  size_t declared = 0;
  bool payload_pad = false;
  if (strncmp(type, "FML32", 6) == 0) {
    if (!fml32_wire(reinterpret_cast<Fbfr32 *>(mem->data), narrow, is221, true,
                    payload, payload_pad)) {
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
    payload_pad = ((slen + 1) % 4) != 0;
    oid.assign(oid_fml, sizeof(oid_fml) - 1);
  } else {  // CARRAY
    long used = ilen != 0 ? ilen : fux::mem::bufsize(ibuf, 0);
    payload.assign(mem->data, static_cast<size_t>(used));
    declared = payload.size();
    oid.assign(oid_carray, sizeof(oid_carray) - 1);
  }

  std::string der;
  if (strncmp(type, "CARRAY", 7) == 0) {
    // bare [0] { OCTET STRING }, trailer pads the DER to 4
    std::string a0;
    put_tlv(a0, '\x04', payload);
    std::string out(oid.data(), oid[1] + 2);
    put_tlv(out, '\xa0', a0);
    put_tlv(der, '\x30', out);
    der.append((4 - der.size() % 4) % 4, '\x00');
  } else {
    der = wrap_der(oid.data(), type, payload, declared, payload_pad);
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

}  // namespace

bool looks_like_der(const char *data, long len, bool text) {
  if (len < 4) {
    return false;
  }
  if (text) {
    // one block group is enough for the signature; decoding the whole
    // string would need the full output capacity (base64decode throws
    // otherwise)
    char probe[24] = {};
    size_t chars = static_cast<size_t>(len);
    if (chars > sizeof(probe) / 3 * 4) {
      chars = sizeof(probe) / 3 * 4;
    }
    base64decode(data, chars, probe, sizeof(probe));
    return static_cast<uint8_t>(probe[0]) == 0x30;
  }
  return static_cast<uint8_t>(data[0]) == 0x30 &&
         (static_cast<uint8_t>(data[1]) == 0x81 ||
          static_cast<uint8_t>(data[1]) == 0x82 ||
          static_cast<uint8_t>(data[1]) < 0x80);
}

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
  if (c.byte() != 0x04) {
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
      // STRING targets grow like the legacy path (pinned: 12.2 grows
      // a too-small STRING buffer on import, where an FML32 target
      // fails)
      *obuf = ::tprealloc(*obuf, static_cast<long>(copy + 1));
      if (*obuf == nullptr) {
        return -1;
      }
    }
    memcpy(memhdr(*obuf)->data, payload.data() + 4, copy);
    memhdr(*obuf)->data[copy] = '\0';
    if (olen != nullptr) {
      *olen = static_cast<long>(copy);
    }
    fux::atmi::reset_tperrno();
    return 1;
  }
  TPERROR(TPESYSTEM, "Unsupported import buffer type");
  return -1;
}

}  // namespace fux::impexp
