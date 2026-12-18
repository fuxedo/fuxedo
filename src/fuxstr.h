#pragma once
// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <cstddef>

namespace fux {
// Solaris 10 has no strnlen; one spelling for every platform
inline size_t strnlen(const char *s, size_t maxlen) {
  const char *p = s;
  while (maxlen != 0 && *p != 0) {
    ++p;
    --maxlen;
  }
  return static_cast<size_t>(p - s);
}
}  // namespace fux
