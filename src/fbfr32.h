#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "fuxstr.h"
#include <cctype>
#include <cstdarg>
#include <cstddef>
#include <cstdlib>
#include <cstring>

#include <fstream>
#include <string>

#include <algorithm>
#include <atomic>
#include <memory>

#include <fml32.h>
#include <regex.h>
#include "extreader.h"
#include "view32.h"

// FLDID32 bit layout: type in the high bits, 25-bit field number
inline constexpr FLDID32 fux_fmkfldid32(int type, long num) {
  return (FLDID32)(type << 25) | num;
}
inline constexpr int fux_fldtype32(FLDID32 fieldid) { return fieldid >> 25; }
inline constexpr long fux_fldno32(FLDID32 fieldid) {
  return fieldid & 0x1ffffff;
}
inline constexpr bool fux_valid_fldtype32(int type) {
  // pinned on 12.2.2: Fmkfldid32 accepts every known field type,
  // including the pointer and embedded-buffer flavors fuxedo buffers
  // do not store
  return type >= FLD_SHORT && type <= FLD_MBSTRING;
}
#include "errors.h"
#include "misc.h"

static unsigned int crc32b(unsigned char *data, size_t len) {
  unsigned crc = 0xFFFFFFFF;
  for (size_t i = 0; i < len; i++) {
    auto byte = data[i];
    crc = crc ^ byte;
    for (auto j = 7; j >= 0; j--) {
      auto mask = -(crc & 1);
      crc = (crc >> 1) ^ (0xEDB88320 & mask);
    }
  }
  return ~crc;
}

static char zeros[] {
  0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
  0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0
};

// FVIEWFLD descriptors live in fielded-buffer storage at 4-byte
// alignment; SPARC traps the raw 8-byte data-pointer access
inline char *fview_data(const FVIEWFLD *v) {
  char *p;
  memcpy(&p, &v->data, sizeof(p));
  return p;
}
inline void fview_set_data(FVIEWFLD *v, char *p) {
  memcpy(&v->data, &p, sizeof(p));
}

// Header bytes reserved in front of an embedded FVIEWFLD: the field
// data is 4-aligned and the descriptor (plus the view data after it)
// must be 8-aligned for the public dereference on SPARC. The pad is
// keyed to the field offset so it survives Fcpy/Fextread/endian
// swaps; relink_views only rewrites the data pointer.
static constexpr size_t fview_reserve = 4;

struct fieldhead {
  FLDID32 fieldid;
};

// short, char and float fields: id + 4 data bytes, 8 total
struct field8b : fieldhead {
  char data[4];

  short s() const {
    short v;
    memcpy(&v, data, sizeof(v));
    return v;
  }
  char c() const { return data[0]; }
  float f() const {
    float v;
    memcpy(&v, data, sizeof(v));
    return v;
  }
};
static_assert(sizeof(field8b) == 8, "Small fixed fields must be 8 bytes");

// long and double fields: id + 8 data bytes at 4-byte alignment, 12
// total; the value is not 8-aligned, hence the memcpy accessors
struct field16b : fieldhead {
  char data[8];

  long l() const {
    long v;
    memcpy(&v, data, sizeof(v));
    return v;
  }
  double d() const {
    double v;
    memcpy(&v, data, sizeof(v));
    return v;
  }
};
static_assert(sizeof(field16b) == 12, "Large fixed fields must be 12 bytes");

// string, carray and embedded buffers: id + data length + data padded
// to 4 bytes
struct fieldn : fieldhead {
  FLDLEN32 flen;
  char data[];

  FLDLEN32 size() { return size(flen); }
  static constexpr FLDLEN32 size(FLDLEN32 ilen) {
    if (ilen & 3) {
      ilen += 4 - (ilen & 3);
    }
    return ilen;
  }
};
static_assert(sizeof(fieldn) == 8, "Variable field header must be 8 bytes");

// FML32 buffer layout, the platform's field encodings (pinned on
// Oracle 12.2.2) behind a leaner header. Fields form one array sorted
// by fieldid; the type code in the high id bits keeps the per-type
// groups contiguous and ordered. Everything is 4-byte aligned:
//
//   header: magic_, len_ (used incl header), buflen_ (allocated incl
//           header) - 12 bytes total
//   short:  id + value(2) + pad(2)             -> 8
//   char:   id + value(1) + pad(3)             -> 8
//   float:  id + value(4)                      -> 8
//   long:   id + value(8)                      -> 12
//   double: id + value(8)                      -> 12
//   varlen: id + flen(4) + data + pad-to-4     -> 8 + pad4(flen)
//
// Buffers stay smaller than the platform's (their header is 24 bytes
// and fixed 8-byte values take 16), so any buffer content that fits
// without growing on the platform also fits here.
struct Fbfr32 {
 private:
  Fbfr32() = delete;
  Fbfr32(const Fbfr32 &) = delete;
  Fbfr32 &operator=(const Fbfr32 &) = delete;

 public:
  static constexpr uint32_t MAGIC = 0x46555832;  // "FUX2"

  // the platform rejects buffers smaller than its own 24-byte header
  // (Finit32(fbfr, 16) fails FNOSPACE on 12.2.2); fuxedo headers are
  // 12 bytes but the same floor keeps the observable behavior
  static constexpr long PLATFORM_MIN_BUFLEN = 24;

  static constexpr long needed(FLDOCC32 F, FLDLEN32 V) {
    return F * (sizeof(FLDID32) + sizeof(uint32_t) + fieldn::size(V)) +
           min_size();
  }

  int init(FLDLEN32 buflen) {
    if (buflen < PLATFORM_MIN_BUFLEN) {
      FERROR(FNOSPACE, "");
      return -1;
    }
    magic_ = MAGIC;
    len_ = min_size();
    buflen_ = buflen;
    return 1;
  }
  void reinit(FLDLEN32 buflen) { buflen_ = buflen; }
  void finit() {}

  long size() const { return buflen_; }
  long used() const { return len_; }
  long unused() const { return buflen_ - len_; }

  // raw record walk for the wire converter (src/impexp.cpp)
  char *wire_data() { return data_; }
  const char *wire_data() const { return data_; }
  long wire_used() const { return len_; }

  long chksum() {
    return crc32b(reinterpret_cast<unsigned char *>(data_), len_ - min_size());
  }

  static constexpr uint32_t swap32(uint32_t v) {
    return __builtin_bswap32(v);
  }
  static constexpr uint16_t swap16(uint16_t v) {
    return __builtin_bswap16(v);
  }

  // Make a buffer that arrived from a peer of the other byte order
  // readable: the magic doubles as the endianness marker, so a buffer
  // in host order is left alone and anything that is not a swapped
  // fuxedo buffer is left for the usual validation to reject.
  void to_host() {
    if (magic_ == MAGIC) {
      relink_views();
      return;
    }
    if (magic_ != swap32(MAGIC)) {
      return;
    }
    magic_ = MAGIC;
    len_ = swap32(len_);
    buflen_ = swap32(buflen_);
    char *p = data_;
    char *end = reinterpret_cast<char *>(this) + len_;
    while (p < end) {
      uint32_t id;
      memcpy(&id, p, sizeof(id));
      id = swap32(id);
      memcpy(p, &id, sizeof(id));
      auto t = fux_fldtype32(id);
      if (t < FLD_SHORT || t > FLD_FML32) {
        // not a storable field type: a corrupt or foreign buffer -
        // stop the walk and leave the rest for validation to reject
        break;
      }
      auto klass = fldclass(id);
      if (klass == FIELD8) {
        if (t == FLD_SHORT) {
          uint16_t v;
          memcpy(&v, p + sizeof(id), sizeof(v));
          v = swap16(v);
          memcpy(p + sizeof(id), &v, sizeof(v));
        } else if (t == FLD_FLOAT) {
          uint32_t v;
          memcpy(&v, p + sizeof(id), sizeof(v));
          v = swap32(v);
          memcpy(p + sizeof(id), &v, sizeof(v));
        }
        p += sizeof(field8b);
      } else if (klass == FIELD16) {
        uint64_t v;
        memcpy(&v, p + sizeof(id), sizeof(v));
        v = __builtin_bswap64(v);
        memcpy(p + sizeof(id), &v, sizeof(v));
        p += sizeof(field16b);
      } else {
        uint32_t flen;
        memcpy(&flen, p + sizeof(id), sizeof(flen));
        flen = swap32(flen);
        memcpy(p + sizeof(id), &flen, sizeof(flen));
        auto f = reinterpret_cast<fieldn *>(p);
        if (fux_fldtype32(id) == FLD_FML32) {
          reinterpret_cast<Fbfr32 *>(f->data)->to_host();
        }
        p = f->data + fieldn::size(flen);
      }
    }
    relink_views();
  }

  int cpy(FBFR32 *src) {
    if (buflen_ < src->len_) {
      FERROR(FNOSPACE, "");
      return -1;
    }
    len_ = src->len_;
    memcpy(data_, src->data_, len_ - min_size());
    relink_views();
    return 1;
  }

  int write(FILE *iop) {
    if (fwrite(&len_, 1, sizeof(len_), iop) != sizeof(len_) ||
        fwrite(data_, 1, len_ - min_size(), iop) != len_ - min_size()) {
      FERROR(FEUNIX, "");
      return -1;
    }
    return 1;
  }

  int read(FILE *iop) {
    uint32_t len;
    if (fread(&len, 1, sizeof(len), iop) != sizeof(len)) {
      FERROR(FEUNIX, "");
      return -1;
    }
    if (len < min_size() || len > buflen_) {
      FERROR(FNOSPACE, "");
      return -1;
    }

    len_ = len;
    if (fread(data_, 1, len_ - min_size(), iop) != len_ - min_size()) {
      FERROR(FEUNIX, "");
      return -1;
    }
    relink_views();
    return 1;
  }

  int chg(FLDID32 fieldid, FLDOCC32 oc, char *value, FLDLEN32 flen) {
    // value=NULL -> Fdel32
    if (value == nullptr) {
      return del(fieldid, oc);
    }

    // oc=-1 appends, matching the platform's Fadd-like semantics for a
    // negative occurrence (pinned against Oracle 12.2 with loaded
    // field tables)
    FLDID32 count = occur(fieldid);
    if (oc == -1) {
      oc = count;
    }
    if (oc < 0) {
      FERROR(FEINVAL, "negative occurrence");
      return -1;
    }

    // Fill missing occurances with default values
    for (FLDOCC32 o = count; o < oc; o++) {
      chg(fieldid, o, zeros, 0);
    }

    auto type = Fldtype32(fieldid);
    auto klass = fldclass(fieldid);

    // Fill in default values
    flen = value_len(type, value, flen);

    ssize_t need;
    if (klass == FIELD8) {
      need = sizeof(field8b);
    } else if (klass == FIELD16) {
      need = sizeof(field16b);
    } else if (klass == FIELDN) {
      need = sizeof(fieldn) + fieldn::size(flen);
    } else {
      __builtin_unreachable();  // LCOV_EXCL_LINE
    }

    auto field = where(fieldid, oc);
    size_t oldsz = 0;
    if (field == nullptr) {
      field = reinterpret_cast<fieldhead *>(data_end());
    } else if (field->fieldid == fieldid) {
      if (klass == FIELD8 || klass == FIELD16) {
        need = 0;
      } else if (klass == FIELDN) {
        oldsz = sizeof(fieldn) + reinterpret_cast<fieldn *>(field)->size();
        need -= oldsz;
      } else {
        __builtin_unreachable();  // LCOV_EXCL_LINE
      }
    }

    if (need != 0) {
      if (len_ + need > buflen_) {
        FERROR(FNOSPACE, "");
        return -1;
      }

      auto ptr = reinterpret_cast<char *>(field);
      if (need < 0) {
        memmove(ptr + need + oldsz, ptr + oldsz, data_end() - (ptr + oldsz));
      } else {
        memmove(ptr + need, ptr, data_end() - ptr);
      }
    }

    field->fieldid = fieldid;

    if (klass == FIELD8) {
      auto f = reinterpret_cast<field8b *>(field);
      // To avoid junk bytes in the buffer
      memset(f->data, 0x0, sizeof(f->data));
      memcpy(f->data, value, flen);
    } else if (klass == FIELD16) {
      memcpy(reinterpret_cast<field16b *>(field)->data, value, flen);
    } else if (klass == FIELDN) {
      auto f = reinterpret_cast<fieldn *>(field);
      f->flen = flen;
      if (type != FLD_VIEW32) {
        memcpy(f->data, value, flen);
      }
      if (type == FLD_FML32) {
        // an embedded buffer stored flat claims no spare room
        auto fbfr = reinterpret_cast<FBFR32 *>(f->data);
        fbfr->buflen_ = fbfr->len_;
      } else if (type == FLD_VIEW32) {
        auto source = reinterpret_cast<FVIEWFLD *>(value);
        auto pad = fview_pad(field);
        auto dest = reinterpret_cast<FVIEWFLD *>(f->data + pad);
        memset(f->data, 0, pad);
        dest->vflags = source->vflags;
        memcpy(dest->vname, source->vname, sizeof(dest->vname));
        fview_set_data(dest, reinterpret_cast<char *>(dest) + sizeof(FVIEWFLD));
        auto vsize = flen - fview_reserve - sizeof(FVIEWFLD);
        if (vsize > 0) {
          memcpy(fview_data(dest), source->data, vsize);
        }
        // zero the slack so copies and checksums stay deterministic
        auto used = pad + sizeof(FVIEWFLD) + vsize;
        memset(f->data + used, 0, flen - used);
      }
    } else {
      __builtin_unreachable();  // LCOV_EXCL_LINE
    }

    len_ += need;
    return 1;
  }

  FLDOCC32 findocc(FLDID32 fieldid, char *value, FLDLEN32 len) {
    auto it = where(fieldid, 0);
    FLDOCC32 oc = 0;
    auto type = Fldtype32(fieldid);

    regex_t re;
    // at scope exit delete regex if we created it
    std::unique_ptr<regex_t, decltype(&::regfree)> guard(nullptr, &::regfree);
    if (type == FLD_STRING && len != 0) {
      if (regcomp(&re, value, REG_EXTENDED | REG_NOSUB) != 0) {
        FERROR(FEINVAL, "");
        return -1;
      }
      guard = std::unique_ptr<regex_t, decltype(&::regfree)>(&re, &::regfree);
    }

    while (it != nullptr && it->fieldid == fieldid) {
      if (type == FLD_SHORT) {
        if (reinterpret_cast<field8b *>(it)->s() ==
            *reinterpret_cast<short *>(value)) {
          return oc;
        }
      } else if (type == FLD_CHAR) {
        if (reinterpret_cast<field8b *>(it)->c() ==
            *reinterpret_cast<char *>(value)) {
          return oc;
        }
      } else if (type == FLD_FLOAT) {
        if (reinterpret_cast<field8b *>(it)->f() ==
            *reinterpret_cast<float *>(value)) {
          return oc;
        }
      } else if (type == FLD_LONG) {
        if (reinterpret_cast<field16b *>(it)->l() ==
            *reinterpret_cast<long *>(value)) {
          return oc;
        }
      } else if (type == FLD_DOUBLE) {
        if (reinterpret_cast<field16b *>(it)->d() ==
            *reinterpret_cast<double *>(value)) {
          return oc;
        }
      } else if (type == FLD_STRING) {
        auto field = reinterpret_cast<fieldn *>(it);
        if (len == 0) {
          if (strcmp(field->data, value) == 0) {
            return oc;
          }
        } else {
          if (regexec(&re, field->data, 0, nullptr, 0) == 0) {
            return oc;
          }
        }

      } else if (type == FLD_CARRAY) {
        auto field = reinterpret_cast<fieldn *>(it);
        if (field->flen == len && memcmp(field->data, value, len) == 0) {
          return oc;
        }
      }

      it = next_(it);
      oc++;
    }
    FERROR(FNOTPRES, "");
    return -1;
  }

  char *find(FLDID32 fieldid, FLDOCC32 oc, FLDLEN32 *flen) {
    auto field = where(fieldid, oc);
    if (field == nullptr || field->fieldid != fieldid) {
      FERROR(FNOTPRES, "");
      return nullptr;
    }

    if (flen != nullptr) {
      *flen = flength(field);
    }
    return fvalue(field);
  }

  char *findlast(FLDID32 fieldid, FLDOCC32 *oc, FLDLEN32 *flen) {
    auto lastoc = occur(fieldid);
    if (lastoc == 0) {
      FERROR(FNOTPRES, "");
      return nullptr;
    }

    lastoc -= 1;
    auto field = where(fieldid, lastoc);

    if (oc != nullptr) {
      *oc = lastoc;
    }
    if (flen != nullptr) {
      *flen = flength(field);
    }
    return fvalue(field);
  }

  int pres(FLDID32 fieldid, FLDOCC32 oc) {
    auto field = where(fieldid, oc);
    if (field == nullptr || field->fieldid != fieldid) {
      return 0;
    }
    return 1;
  }

  FLDOCC32 fnum() {
    FLDOCC32 n = 0;
    iterate([&](auto, auto) {
      n++;
      return 0;
    });
    return n;
  }

  FLDOCC32 occur(FLDID32 fieldid) {
    auto field = where(fieldid, 0);
    FLDOCC32 oc = 0;
    while (field != nullptr && field->fieldid == fieldid) {
      oc++;
      field = next_(field);
    }
    return oc;
  }

  int next(FLDID32 *fieldid, FLDOCC32 *oc, char *value, FLDLEN32 *len) {
    if (fieldid == nullptr || oc == nullptr) {
      FERROR(FEINVAL, "");
      return -1;
    }

    auto it = begin_();

    if (*fieldid != BADFLDID) {
      it = where(*fieldid, *oc);
      if (it != nullptr) {
        it = next_(it);
      }
    }

    if (it != nullptr) {
      if (it->fieldid == *fieldid) {
        (*oc)++;
      } else {
        *fieldid = it->fieldid;
        *oc = 0;
      }

      if (len != nullptr) {
        auto flen = flength(it);
        auto type = Fldtype32(it->fieldid);
        auto required = flen + (type == FLD_VIEW32 ? sizeof(FVIEWFLD) : 0);
        if (*len < required) {
          *len = flen;
          FERROR(FNOSPACE, "");
          return -1;
        } else if (value != nullptr) {
          if (type == FLD_VIEW32) {
            auto source = reinterpret_cast<FVIEWFLD *>(fvalue(it));
            auto dest = reinterpret_cast<FVIEWFLD *>(value);
            dest->vflags = source->vflags;
            memcpy(dest->vname, source->vname, sizeof(dest->vname));
            if (flen > 0) memcpy(fview_data(dest), fview_data(source), flen);
          } else {
            std::copy_n(fvalue(it), flen, value);
          }
        }
        *len = flen;
      }
      return 1;
    }
    // end of buffer: the platform answers 0 (and leaves Ferror32
    // clear); -1 is reserved for errors, so walks terminate on != 1
    return 0;
  }

  long len(FLDID32 fieldid, FLDOCC32 oc) {
    auto field = where(fieldid, oc);
    if (field == nullptr || field->fieldid != fieldid) {
      FERROR(FNOTPRES, "");
      return -1;
    }

    return flength(field);
  }

  int fprint(FILE *iop, int indent = 0) {
    iterate([&](auto it, auto) {
      auto name = Fname32(it->fieldid);
      for (int i = 0; i < indent; i++) {
        fputc('\t', iop);
      }
      if (name != nullptr) {
        fprintf(iop, "%s\t", name);
      } else {
        fprintf(iop, "(FLDID32(%d))\t", it->fieldid);
      }

      auto type = Fldtype32(it->fieldid);
      if (type == FLD_SHORT) {
        fprintf(iop, "%d", reinterpret_cast<field8b *>(it)->s());
      } else if (type == FLD_CHAR) {
        char c = reinterpret_cast<field8b *>(it)->c();
        print_bytes(iop, &c, 1);
      } else if (type == FLD_FLOAT) {
        fprintf(iop, "%g", reinterpret_cast<field8b *>(it)->f());
      } else if (type == FLD_LONG) {
        fprintf(iop, "%ld", reinterpret_cast<field16b *>(it)->l());
      } else if (type == FLD_DOUBLE) {
        fprintf(iop, "%g", reinterpret_cast<field16b *>(it)->d());
      } else if (type == FLD_STRING) {
        auto field = reinterpret_cast<fieldn *>(it);
        print_bytes(iop, field->data, field->flen - 1);
      } else if (type == FLD_CARRAY) {
        auto field = reinterpret_cast<fieldn *>(it);
        print_bytes(iop, field->data, field->flen);
      } else if (type == FLD_FML32) {
        auto field = reinterpret_cast<fieldn *>(it);
        auto fbfr = reinterpret_cast<FBFR32 *>(field->data);
        fputc('\n', iop);
        fbfr->fprint(iop, indent + 1);
      } else if (type == FLD_VIEW32) {
        auto embedded = reinterpret_cast<FVIEWFLD *>(fvalue(it));
        auto view = fux::view::get(embedded->vname);
        fprintf(iop, "%s", embedded->vname);
        fputc('\n', iop);
        if (view != nullptr) {
          for (auto &m : view->members) {
            for (int32_t i = 0; i < m.count; i++) {
              for (int j = 0; j < indent + 1; j++) fputc('\t', iop);
              fprintf(iop, "%s\t", m.cname.c_str());
              auto el = fview_data(embedded) + m.off + i * m.elsize;
              switch (m.type) {
                case FLD_SHORT: {
                  short v;
                  memcpy(&v, el, sizeof(v));
                  fprintf(iop, "%d", v);
                  break;
                }
                case FLD_LONG: {
                  long v;
                  memcpy(&v, el, sizeof(v));
                  fprintf(iop, "%ld", v);
                  break;
                }
                case FLD_CHAR:
                  print_bytes(iop, el, 1);
                  break;
                case FLD_FLOAT: {
                  float v;
                  memcpy(&v, el, sizeof(v));
                  fprintf(iop, "%f", v);
                  break;
                }
                case FLD_DOUBLE: {
                  double v;
                  memcpy(&v, el, sizeof(v));
                  fprintf(iop, "%f", v);
                  break;
                }
                case FLD_STRING:
                  print_bytes(iop, el, fux::strnlen(el, m.elsize));
                  break;
                case FLD_CARRAY:
                  print_bytes(iop, el, m.elsize);
                  break;
              }
              fputc('\n', iop);
            }
          }
        }
      }

      fputc('\n', iop);
      return 0;
    });

    if (indent == 0) {
      fputc('\n', iop);
    }
    return 1;
  }

  int del(FLDID32 fieldid, FLDOCC32 oc) {
    auto field = where(fieldid, oc);

    while (field == nullptr || field->fieldid != fieldid) {
      FERROR(FNOTPRES, "");
      return -1;
    }

    auto next = next_(field);
    erase(field, next);
    return 1;  // the platform pins 1 for a successful delete
  }

  int delall(FLDID32 fieldid) {
    auto field = where(fieldid, 0);

    while (field == nullptr || field->fieldid != fieldid) {
      FERROR(FNOTPRES, "");
      return -1;
    }

    auto next = field;
    while (next != nullptr && next->fieldid == fieldid) {
      next = next_(next);
    }
    erase(field, next);
    return 1;
  }

  int get(FLDID32 fieldid, FLDOCC32 oc, char *loc, FLDLEN32 *maxlen) {
    auto field = where(fieldid, oc);

    while (field == nullptr || field->fieldid != fieldid) {
      FERROR(FNOTPRES, "");
      return -1;
    }

    auto len = flength(field);
    auto type = Fldtype32(fieldid);
    auto required = len + (type == FLD_VIEW32 ? sizeof(FVIEWFLD) : 0);
    if (maxlen != nullptr) {
      // a zero *maxlen means "no limit"; on FNOSPACE the platform
      // leaves *maxlen untouched (pinned on 12.2.2)
      if (*maxlen != 0 && *maxlen < required) {
        FERROR(FNOSPACE, "");
        return -1;
      }
      *maxlen = len;
    }
    if (loc != nullptr) {
      if (type == FLD_VIEW32) {
        auto source = reinterpret_cast<FVIEWFLD *>(fvalue(field));
        auto dest = reinterpret_cast<FVIEWFLD *>(loc);
        dest->vflags = source->vflags;
        memcpy(dest->vname, source->vname, sizeof(dest->vname));
        if (len > 0) memcpy(fview_data(dest), fview_data(source), len);
      } else if (type != FLD_FML32) {
        memcpy(loc, fvalue(field), len);
      } else {
        // an embedded buffer keeps the destination's magic and buflen,
        // only the used length and the field data travel
        memcpy(loc + offsetof(Fbfr32, len_),
               fvalue(field) + offsetof(Fbfr32, len_), sizeof(len_));
        memcpy(loc + min_size(), fvalue(field) + min_size(),
               len - min_size());
      }
    }
    return 1;  // the platform pins 1 for a successful get
  }

  int xdelete(FLDID32 *fieldid) {
    FLDID32 *badfld = sort(fieldid);

    iterate([&](auto it, auto) {
      if (std::find(fieldid, badfld, it->fieldid) != badfld) {
        delall(it->fieldid);
        return 1;
      }
      return 0;
    });
    return 1;
  }

  int projcpy(FBFR32 *src, FLDID32 *fieldid) {
    FLDID32 *badfld = sort(fieldid);
    init(size());

    return src->iterate([&](auto it, auto) {
      if (std::find(fieldid, badfld, it->fieldid) != badfld) {
        // chg() answers 1 on success; the walk protocol wants 0
        return chg(it->fieldid, occur(it->fieldid), src->fvalue(it),
                   src->flength(it)) == -1
                   ? -1
                   : 0;
      }
      return 0;
    });
  }

  int proj(FLDID32 *fieldid) {
    FLDID32 *badfld = sort(fieldid);

    return iterate([&](auto it, auto) {
      if (std::find(fieldid, badfld, it->fieldid) == badfld) {
        delall(it->fieldid);
        return 1;
      }
      return 0;
    });
  }

  int update(FBFR32 *src) {
    return src->iterate([&](auto it, auto oc) {
      return chg(it->fieldid, oc, src->fvalue(it), src->flength(it)) == -1
                 ? -1
                 : 0;
    });
  }

  int ojoin(FBFR32 *src) {
    return src->iterate([&](auto it, auto oc) {
      if (pres(it->fieldid, oc)) {
        return chg(it->fieldid, oc, src->fvalue(it), src->flength(it)) == -1
                   ? -1
                   : 0;
      }
      return 0;
    });
  }

  int iterate(std::function<int(fieldhead *, FLDOCC32)> func) {
    auto it = begin_();

    FLDOCC32 oc = 0;
    FLDID32 prev = BADFLDID;

    while (it != nullptr) {
      if (it->fieldid != prev) {
        oc = 0;
        prev = it->fieldid;
      } else {
        oc++;
      }

      int r = func(it, oc);
      if (r == -1) {
        return -1;
      } else if (r == 1) {
        // the buffer shrank: the same position now holds the next
        // field, unless the deletion ate the tail
        if (reinterpret_cast<char *>(it) >= data_end()) {
          it = nullptr;
        }
      } else {
        it = next_(it);
      }
    }
    return 1;
  }

  int join(FBFR32 *src) {
    iterate([&](auto it, auto oc) {
      if (src->pres(it->fieldid, oc)) {
        return 0;
      } else {
        del(it->fieldid, oc);
        return 1;
      }
    });

    return src->iterate([&](auto it, auto oc) {
      if (pres(it->fieldid, oc)) {
        return chg(it->fieldid, oc, src->fvalue(it), src->flength(it)) == -1
                   ? -1
                   : 0;
      }
      return 0;
    });
  }

  int concat(FBFR32 *src) {
    if (unused() < src->used() - static_cast<long>(min_size())) {
      FERROR(FNOSPACE, "");
      return -1;
    }

    return src->iterate([&](auto it, auto) {
      return chg(it->fieldid, occur(it->fieldid), src->fvalue(it),
                 src->flength(it)) == -1
                 ? -1
                 : 0;
    });
  }

  char *getalloc(FLDID32 fieldid, FLDOCC32 oc, FLDLEN32 *extralen) {
    auto field = where(fieldid, oc);

    while (field == nullptr || field->fieldid != fieldid) {
      FERROR(FNOTPRES, "");
      return nullptr;
    }

    auto len = flength(field);
    auto type = Fldtype32(fieldid);
    auto size = len + (type == FLD_VIEW32 ? sizeof(FVIEWFLD) : 0);
    if (extralen != nullptr) {
      size += *extralen;
      *extralen = len;
    }
    char *loc = (char *)malloc(size);
    if (type == FLD_VIEW32) {
      auto source = reinterpret_cast<FVIEWFLD *>(fvalue(field));
      auto dest = reinterpret_cast<FVIEWFLD *>(loc);
      dest->vflags = source->vflags;
      memcpy(dest->vname, source->vname, sizeof(dest->vname));
      fview_set_data(dest, loc + sizeof(FVIEWFLD));
      if (len > 0) memcpy(fview_data(dest), fview_data(source), len);
    } else {
      memcpy(loc, fvalue(field), len);
    }
    return loc;
  }

 private:
  void relink_views() {
    for (auto it = begin_(); it != nullptr; it = next_(it)) {
      if (fux_fldtype32(it->fieldid) == FLD_VIEW32) {
        auto view = reinterpret_cast<FVIEWFLD *>(fvalue(it));
        fview_set_data(view, reinterpret_cast<char *>(view) + sizeof(FVIEWFLD));
      }
    }
  }

  void print_bytes(FILE *iop, const char *s, int len) {
    for (int i = 0; i < len; i++, s++) {
      if (isprint(*s)) {
        fputc(*s, iop);
      } else {
        fprintf(iop, "\\%02x", *s);
      }
    }
  }

  char *data_end() { return reinterpret_cast<char *>(this) + len_; }

  fieldhead *begin_() {
    if (len_ <= min_size()) {
      return nullptr;
    }
    return reinterpret_cast<fieldhead *>(data_);
  }

  void erase(fieldhead *from, fieldhead *to) {
    if (to == nullptr) {
      to = reinterpret_cast<fieldhead *>(data_end());
    }

    auto diff = reinterpret_cast<char *>(to) - reinterpret_cast<char *>(from);
    memmove(from, to, data_end() - reinterpret_cast<char *>(to));
    len_ -= diff;
  }

  static constexpr size_t min_size() { return offsetof(Fbfr32, data_); }

  size_t value_len(int type, char *data, FLDLEN32 flen) {
    switch (type) {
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
      case FLD_STRING:
        return strlen(data) + 1;
      case FLD_CARRAY:
        return flen;
      case FLD_FML32:
        return Fused32(reinterpret_cast<FBFR32 *>(data));
      case FLD_VIEW32: {
        auto view = reinterpret_cast<FVIEWFLD *>(data);
        if (fview_data(view) == nullptr || view->vname[0] == '\0') {
          return fview_reserve + sizeof(FVIEWFLD);
        }
        auto def = fux::view::get(view->vname);
        if (def == nullptr) {
          throw std::runtime_error("embedded view not found");
        }
        return fview_reserve + sizeof(FVIEWFLD) + def->vsize;
      }
      default:
        throw std::runtime_error("unsupported field type");
    }
  }

  fieldhead *next_(fieldhead *head) {
    fieldhead *next;
    auto klass = fldclass(head->fieldid);
    if (klass == FIELD8) {
      next = reinterpret_cast<fieldhead *>(reinterpret_cast<field8b *>(head) + 1);
    } else if (klass == FIELD16) {
      next =
          reinterpret_cast<fieldhead *>(reinterpret_cast<field16b *>(head) + 1);
    } else if (klass == FIELDN) {
      auto field = reinterpret_cast<fieldn *>(head);
      next = reinterpret_cast<fieldhead *>(field->data + field->size());
    } else {
      __builtin_unreachable();  // LCOV_EXCL_LINE
    }

    if (reinterpret_cast<char *>(next) < data_end()) {
      return next;
    }
    return nullptr;
  }

  size_t flength(fieldhead *field) {
    switch (Fldtype32(field->fieldid)) {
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
      case FLD_STRING:
      case FLD_CARRAY:
      case FLD_FML32:
        return reinterpret_cast<fieldn *>(field)->flen;
      case FLD_VIEW32: {
        auto len = reinterpret_cast<fieldn *>(field)->flen;
        return len > fview_reserve + sizeof(FVIEWFLD)
                   ? len - fview_reserve - sizeof(FVIEWFLD)
                   : 0;
      }
      default:
        throw std::runtime_error("unsupported field type");
    }
  }

  char *fvalue(fieldhead *field) {
    auto klass = fldclass(field->fieldid);
    if (klass == FIELD8) {
      return reinterpret_cast<field8b *>(field)->data;
    } else if (klass == FIELD16) {
      return reinterpret_cast<field16b *>(field)->data;
    } else if (klass == FIELDN) {
      if (fux_fldtype32(field->fieldid) == FLD_VIEW32) {
        return reinterpret_cast<fieldn *>(field)->data + fview_pad(field);
      }
      return reinterpret_cast<fieldn *>(field)->data;
    }
    __builtin_unreachable();  // LCOV_EXCL_LINE
  }
  // pad before an embedded descriptor so it lands 8-aligned in an
  // 8-aligned buffer; keyed to the field offset so it stays put across
  // raw copies (Fcpy32/Fextread/endian swap)
  size_t fview_pad(fieldhead *field) {
    auto off =
        reinterpret_cast<char *>(field) - reinterpret_cast<char *>(this);
    return (8 - ((off + sizeof(fieldn)) & 7)) & 7;
  }


  // The buffer is one array sorted by fieldid (the type code in the
  // high bits keeps groups ordered), so a single walk finds both the
  // requested occurrence and the sorted insert position for a missing
  // field. Returns nullptr when the position is past the last field.
  fieldhead *where(FLDID32 fieldid, FLDOCC32 oc) {
    FLDOCC32 count = 0;
    for (auto it = begin_(); it != nullptr; it = next_(it)) {
      if (it->fieldid > fieldid) {
        return it;
      }
      if (it->fieldid == fieldid) {
        if (count == oc) {
          return it;
        }
        count++;
      }
    }
    return nullptr;
  }

  static FLDID32 *sort(FLDID32 *fieldid) {
    auto end = fieldid;
    while (*end != BADFLDID) {
      end++;
    }
    std::sort(fieldid, end);
    return end;
  }

 public:
  enum storage_class { FIELD8, FIELD16, FIELDN };

  static constexpr storage_class fldclass(FLDID32 fieldid) {
    switch (fux_fldtype32(fieldid)) {
      case FLD_SHORT:
      case FLD_CHAR:
      case FLD_FLOAT:
        return FIELD8;
      case FLD_LONG:
      case FLD_DOUBLE:
        return FIELD16;
      case FLD_STRING:
      case FLD_CARRAY:
      case FLD_FML32:
      case FLD_VIEW32:
        return FIELDN;
      default:                    // LCOV_EXCL_LINE
        __builtin_unreachable();  // LCOV_EXCL_LINE
    }
  }

  uint32_t magic_;
  uint32_t len_;
  uint32_t buflen_;
  char data_[];
};

// Hooks for buffer type below

inline void fml32init(void *mem, size_t size) {
  reinterpret_cast<Fbfr32 *>(mem)->init(size);
}

inline void fml32reinit(void *mem, size_t size) {
  reinterpret_cast<Fbfr32 *>(mem)->reinit(size);
}

inline void fml32finit(void *mem) { reinterpret_cast<Fbfr32 *>(mem)->finit(); }

inline size_t fml32used(void *mem) { return reinterpret_cast<Fbfr32 *>(mem)->used(); }

// The machine-independent buffer encoding (tpexport, /WS and /domain
// links) carries FLD_LONG as 32 bits. 12.x rejects values outside
// [-2^31, 2^32-1] and reads back sign-extended from bit 31; 22.x
// truncates silently and reads back zero-extended (both pinned, 12.2.2
// and 22.1.1). Rewrites every long in place; -1 when a value is out of
// range in sign mode and the buffer is left partially rewritten
// (callers stage a copy, never the caller's buffer).
inline int fml32narrow32(Fbfr32 *fb, bool zero_extend) {
  return fb->iterate([zero_extend](fieldhead *it, FLDOCC32) -> int {
    switch (fux_fldtype32(it->fieldid)) {
      case FLD_LONG: {
        auto f = reinterpret_cast<field16b *>(it);
        long v = f->l();
        if (!zero_extend && (v < -2147483648L || v > 4294967295L)) {
          return -1;
        }
        long nv = zero_extend
                      ? static_cast<long>(static_cast<uint32_t>(v))
                      : static_cast<long>(static_cast<int32_t>(v));
        memcpy(f->data, &nv, sizeof(nv));
        return 0;
      }
      case FLD_FML32: {
        auto f = reinterpret_cast<fieldn *>(it);
        // iterate reads 1 as "buffer shrank, stay put" - only -1 may
        // propagate
        return fml32narrow32(reinterpret_cast<Fbfr32 *>(f->data),
                             zero_extend) == -1
                   ? -1
                   : 0;
      }
      default:
        return 0;
    }
  });
}
