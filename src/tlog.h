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

// A transaction log is one file: a fixed-size meta header followed by
// TLOGSIZE fixed 512-byte page slots, slot i holding page number
// offset + i (TLOGOFFSET keeps the platform's first-page-number
// semantics). Pages are written circularly inside [offset, offset +
// size) and the file is preallocated at creation, so the size is
// honest. The platform's TLOGDEVICE is likewise a single file, which
// keeps file-based device cleanup (unlink/rm) working on it.
class log {
 public:
  // Creates the device: a fresh file with the meta header and all page
  // slots allocated. Throws if the path already exists.
  static void create(const std::string &device, uint64_t offset,
                     uint64_t size);

  // Opens an existing device. Throws on a legacy folder device or bad
  // meta.
  static log open(const std::string &device);

  // Opens the device, creating it when missing - the way the platform
  // auto-creates a DMTLOG table at gateway boot when no -N was given.
  // A stale or corrupt file is reinitialized.
  static log open_or_create(const std::string &device, uint64_t size);

  uint64_t offset() const { return offset_; }
  uint64_t size() const { return size_; }

  // Appends a record and fdatasyncs the page before the meta pointer
  // that reaches it. Pages are written circularly inside [offset,
  // offset + size); concurrent appenders are serialized with flock.
  void append(record_type type, const XID *xid);

  // Scans the log backwards and returns the most recent outcome for the
  // gtrid part of xid, or 0 when there is none.
  int outcome(const XID *xid) const;

  // All gtrids with their latest outcome (for recovery and inspection).
  std::vector<std::pair<std::string, int>> recent() const;

 private:
  std::string device_;
  uint64_t offset_ = 0;
  uint64_t size_ = 0;
  uint64_t next_ = 0;
};

}  // namespace fux::tlog
