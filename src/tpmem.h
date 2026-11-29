#pragma once
// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

// The allocation header every typed buffer carries right before its
// data area. Internal to fuxedo (the platform's header layout is its
// own); shared between the allocator in mem.cpp and the type-specific
// "used" callbacks that receive the data pointer and reach back.
struct tpmem {
  long size;
  char **owner;
  char type[16];
  char subtype[16];
  char data[];
};
