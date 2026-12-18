// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Concurrent buffer management: tpalloc/tprealloc/tpfree/tptypes and
// FML32 field access from many threads at once must not corrupt the
// heap or another thread's buffer. Catch2 assertions are not
// thread-safe, so the workers count failures and the test thread
// asserts on the totals.

#include <atmi.h>
#include <fml32.h>

#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

#include "test-runner.h"

namespace {

void worker(int id, int iterations, std::atomic<long> *failures) {
  char fill = static_cast<char>('A' + id % 26);
  FLDID32 fid = Fldid32(const_cast<char *>("FLONG"));
  for (int i = 0; i < iterations; i++) {
    long size = 64 + (i * 37 + id * 11) % 4096;
    char *p = tpalloc((char *)"STRING", nullptr, size);
    if (p == nullptr) {
      (*failures)++;
      continue;
    }
    memset(p, fill, size - 1);
    p[size - 1] = '\0';

    char type[16] = {};
    char subtype[16] = {};
    if (tptypes(p, type, subtype) == -1 || strcmp(type, "STRING") != 0) {
      (*failures)++;
    }

    char *q = tprealloc(p, size * 2);
    if (q == nullptr) {
      (*failures)++;
      continue;
    }
    for (long k = 0; k < size - 1; k++) {
      if (q[k] != fill) {
        (*failures)++;
        break;
      }
    }
    tpfree(q);

    FBFR32 *fb = (FBFR32 *)tpalloc((char *)"FML32", nullptr, 2048);
    if (fb == nullptr) {
      (*failures)++;
      continue;
    }
    long v = i * 1000L + id;
    if (Fchg32(fb, fid, 0, (char *)&v, 0) == -1) {
      (*failures)++;
    }
    long out = 0;
    if (Fget32(fb, fid, 0, (char *)&out, 0) == -1 || out != v) {
      (*failures)++;
    }
    tpfree((char *)fb);
  }
}

}  // namespace

TEST_CASE("concurrent tpalloc/tprealloc/tpfree", "[mt]") {
  std::atomic<long> failures{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; t++) {
    threads.emplace_back(worker, t, 20000, &failures);
  }
  for (auto &th : threads) {
    th.join();
  }
  REQUIRE(failures.load() == 0);
}
