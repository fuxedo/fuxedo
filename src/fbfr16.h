#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// The FML16 buffer layout and the typed-buffer hooks built on it, the
// 16-bit mirror of fbfr32.h: the allocator in mem.cpp and the FML16
// implementation in fml16.cpp share this one definition.
//
// Records follow the platform's encodings (pinned on Oracle 12.2.2)
// behind a leaner header - magic, used and allocated, 6 bytes against
// the platform's 12, so 16-bit buffers are strictly smaller and any
// content that fits without growing on the platform also fits here.

#include <fml.h>

#include <cstddef>
#include <cstring>

struct fbfr16 {
  unsigned short magic;
  unsigned short len;     // used bytes, including this header
  unsigned short buflen;  // allocated bytes, including this header
  char records[0];
};

constexpr unsigned short FML16_MAGIC = 0x5846;  // "FX"

// the platform rejects Finit with a buffer smaller than its own
// 12-byte header (pinned on 12.2.2); fuxedo headers are 6 bytes but
// the same floor keeps the observable behavior
constexpr long FML16_PLATFORM_MIN_BUFLEN = 12;

inline void fml16init(void *mem, size_t size) {
  auto *h = static_cast<fbfr16 *>(mem);
  h->magic = FML16_MAGIC;
  h->len = static_cast<unsigned short>(sizeof(fbfr16));
  h->buflen = static_cast<unsigned short>(
      size > 0xffff ? 0xffff : (size < sizeof(fbfr16) ? sizeof(fbfr16) : size));
}

inline void fml16reinit(void *mem, size_t size) {
  // tpimport calls reinit AFTER copying the wire bytes: the imported
  // record area is already the complete state, nothing to rebuild
  (void)mem;
  (void)size;
}

inline size_t fml16used(void *mem) {
  auto *h = static_cast<fbfr16 *>(mem);
  return h->len;
}

// 32-bit long narrowing for the machine-independent encoding; defined
// in fml16.cpp, -1 when a long value is out of range in sign mode
int fml16narrow32(void *mem, bool zero_extend);

// Byte-order fixup for a buffer from a peer of the other endianness;
// the magic doubles as the marker, host-order and foreign bytes are
// both recognized, anything else is left for validation to reject.
inline void fml16tohost(void *mem) {
  auto *h = static_cast<fbfr16 *>(mem);
  if (h->magic == FML16_MAGIC) {
    return;
  }
  if (h->magic != __builtin_bswap16(FML16_MAGIC)) {
    return;
  }
  h->magic = FML16_MAGIC;
  h->len = __builtin_bswap16(h->len);
  h->buflen = __builtin_bswap16(h->buflen);
  char *p = h->records;
  char *end = reinterpret_cast<char *>(h) + h->len;
  while (p < end) {
    unsigned short id;
    memcpy(&id, p, sizeof(id));
    id = __builtin_bswap16(id);
    memcpy(p, &id, sizeof(id));
    switch ((id >> 13) & 0x7) {
      case 0:  // short
      case 2: {  // char: single byte, nothing to swap
        if (((id >> 13) & 0x7) == 0) {
          unsigned short v;
          memcpy(&v, p + 2, sizeof(v));
          v = __builtin_bswap16(v);
          memcpy(p + 2, &v, sizeof(v));
        }
        p += 4;
        break;
      }
      case 3: {  // float
        unsigned int v;
        memcpy(&v, p + 2, sizeof(v));
        v = __builtin_bswap32(v);
        memcpy(p + 2, &v, sizeof(v));
        p += 6;
        break;
      }
      case 1:  // long
      case 4: {  // double
        unsigned long long v;
        memcpy(&v, p + 2, sizeof(v));
        v = __builtin_bswap64(v);
        memcpy(p + 2, &v, sizeof(v));
        p += 10;
        break;
      }
      default: {  // string/carray: totalsize swaps, data is opaque
        unsigned short total;
        memcpy(&total, p + 2, sizeof(total));
        total = __builtin_bswap16(total);
        memcpy(p + 2, &total, sizeof(total));
        auto data = total >= 4 ? total - 4 : 0;
        p += 4 + (data & 1 ? data + 1 : data);
        break;
      }
    }
  }
}
