#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <cstdint>
#include <string>
#include <vector>

#include <xa.h>

namespace fux::tlog {

enum class record_type : uint8_t {
  commit = 1,
  rollback = 2,
  // the branch completed without the transaction manager's decision
  // being logged (completed externally while in doubt); recovery treats
  // it as terminal, like the platform's heuristic completions
  heuristic = 3,
  // a subordinate branch voted prepared and no decision record follows
  // yet; domain gateways use it to find in-doubt remote branches at boot
  prepared = 4,
};

// A transaction log device is one file: a meta header, a small
// directory of named logs, and a page area of fixed 512-byte slots.
// The unnamed entry ("") is the machine log sized by crdl; domain
// gateways allocate their own named entry (DMTLOGNAME) inside the
// DMTLOGDEV file at boot. TLOGOFFSET/TLOGSIZE keep the platform's
// first-page/window semantics per entry. Pages are written circularly
// inside an entry's window and the file is preallocated as entries are
// created, so sizes are honest. The platform's devices are single
// files too, which keeps file-based cleanup (unlink/rm) working.
class log {
 public:
  // Creates the device file with the unnamed machine log entry.
  // Throws if the path already exists.
  static void create(const std::string &device, uint64_t offset,
                     uint64_t size);

  // Opens the unnamed machine log. Throws on a legacy folder device,
  // an unknown device, or bad meta.
  static log open(const std::string &device);

  // Opens a named log, throwing when the device or the name is
  // missing.
  static log open(const std::string &device, const std::string &name);

  // Opens a named log, allocating its page window from the device when
  // missing - the way the platform auto-creates a DMTLOG table at
  // gateway boot when no -N was given. A stale or corrupt file is
  // reinitialized.
  static log open_or_create(const std::string &device,
                            const std::string &name, uint64_t size);

  uint64_t offset() const { return offset_; }
  uint64_t size() const { return size_; }

  // Appends a record and fdatasyncs the page before the entry pointer
  // that reaches it. Concurrent appenders are serialized with flock.
  void append(record_type type, const XID *xid);

  // Scans the log backwards and returns the most recent outcome for the
  // gtrid part of xid, or 0 when there is none.
  int outcome(const XID *xid) const;

  // All gtrids with their latest outcome (for recovery and inspection).
  std::vector<std::pair<std::string, int>> recent() const;

 private:
  friend log open_locked(const std::string &device, const std::string &name);

  std::string device_;
  std::string name_;
  uint64_t offset_ = 0;
  uint64_t size_ = 0;
  uint64_t next_ = 0;
};

}  // namespace fux::tlog
