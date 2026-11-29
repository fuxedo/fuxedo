#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// The FML16 buffer layout and the typed-buffer hooks built on it, the
// 16-bit mirror of fbfr32.h: the allocator in mem.cpp and the FML16
// implementation in fml16.cpp share this one definition.

#include <fml.h>

#include <cstddef>

struct fbfr16 {
  FLDLEN buflen;  // capacity of the record area, bytes
  FLDLEN used;    // bytes used by records
  FLDOCC count;   // number of records
  char records[0];
};

inline void fml16init(void *mem, size_t size) {
  auto *h = static_cast<fbfr16 *>(mem);
  h->buflen = static_cast<FLDLEN>(
      size > sizeof(fbfr16) ? size - sizeof(fbfr16) : 0);
  h->used = 0;
  h->count = 0;
}

inline void fml16reinit(void *mem, size_t size) {
  // tpimport calls reinit AFTER copying the wire bytes: the imported
  // record area is already the complete state, nothing to rebuild
  (void)mem;
  (void)size;
}

inline size_t fml16used(void *mem) {
  auto *h = static_cast<fbfr16 *>(mem);
  return sizeof(fbfr16) + h->used;
}
