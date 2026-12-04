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
