#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// The API error boundary: tperrno/Ferror setters and the exception
// trampolines every public entry point wraps itself in. Split from
// misc.h so the utility header stays free of API plumbing.

#include <xatmi.h>
#include <userlog.h>

#include <cstdarg>
#include <cstdio>
#include <exception>
#include <string>
#include <utility>

#ifdef FUXEDO_DETAILED_ERRORS
#define FUXEDO_DETAILED_FSTRERROR32(message) userlog("FML32 detail: %s", message)
#define FUXEDO_DETAILED_TPSTRERROR(message) userlog("ATMI detail: %s", message)
#else
#define FUXEDO_DETAILED_FSTRERROR32(message) ((void)0)
#define FUXEDO_DETAILED_TPSTRERROR(message) ((void)0)
#endif

#define FERROR(err, fmt, args...)                                          \
  fux::fml32::set_Ferror32(err, "%s() in %s:%d: " fmt, __func__, __FILE__, \
                           __LINE__, ##args)

#define TPERROR(err, fmt, args...)                                       \
  fux::atmi::set_tperrno(err, "%s() in %s:%d: " fmt, __func__, __FILE__, \
                         __LINE__, ##args)

namespace fux::fml32 {
void set_Ferror32(int err, const char *fmt, ...);
void reset_Ferror32();

template <typename F>
void exception_boundary(F &&f) noexcept {
  try {
    // no Ferror reset at entry: the platform leaves Ferror untouched
    // on success across the FML32 family (probed: Fname32, Fldid32,
    // Ffind32, CFget32, Foccur32, Fsizeof32, Flen32) and only failure
    // paths set it, via FERROR
    f();
  } catch (const std::exception &e) {
    FERROR(-1, "Unhandled exception [%s]", e.what());
  }
}

template <typename F, typename R>
auto exception_boundary(F &&f, R &&r) noexcept -> decltype(f()) {
  try {
    return f();
  } catch (const std::exception &e) {
    FERROR(-1, "Unhandled exception [%s]", e.what());
    return r;
  }
}
}  // namespace fux::fml32

namespace fux::atmi {
void set_tperrno(int err, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void reset_tperrno();
// detail companion of tperrno (TPED_* codes); cleared by reset_tperrno
void set_tperrordetail(long detail);
// the dispatch loop sets the per-request priority (tpsprio value,
// 50 default) before a service runs, so tpgprio() reads it in-service
void set_dispatch_prio(long prio);

template <typename F>
void exception_boundary(F &&f) noexcept {
  try {
    // no tperrno reset at entry: the platform leaves tperrno stale on
    // most calls (probed: tpalloc, tpstrerror, the whole FML32 family)
    // and only the buffer-management family resets it - those set it
    // explicitly on their success paths
    f();
  } catch (const std::exception &e) {
    // an internal failure surfaces as TPESYSTEM, the platform's answer
    // for calls made without a usable context (probed: Oracle 12.2.2
    // returns TPESYSTEM for tp* calls issued before tpinit); the text
    // also goes to the ULOG, the platform writes an equivalent internal
    // error line for these
    userlog("internal error surfacing as TPESYSTEM: %s", e.what());
    TPERROR(TPESYSTEM, "Unhandled exception [%s]", e.what());
  }
}

template <typename F, typename R>
auto exception_boundary(F &&f, R &&r) noexcept -> decltype(f()) {
  try {
    return f();
  } catch (const std::exception &e) {
    userlog("internal error surfacing as TPESYSTEM: %s", e.what());
    TPERROR(TPESYSTEM, "Unhandled exception [%s]", e.what());
    return r;
  }
}

}  // namespace fux::atmi
