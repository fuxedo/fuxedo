#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <map>
#include <shared_mutex>

#include <fml32.h>
#include "extreader.h"
#include "fbfr32.h"
#include "fieldtbl32.h"
#include "errors.h"
#include "misc.h"

#include <iostream>

#define FERROR32(err, fmt, args...)                                        \
  fux::fml32::set_Ferror32(err, "%s() in %s:%d: " fmt, __func__, __FILE__, \
                           __LINE__, ##args)

namespace fux {
namespace fml32 {
void set_Ferror32(int err, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void reset_Ferror32();
}  // namespace fml32
}  // namespace fux

struct Fbfr32fields {
  std::shared_timed_mutex mutex;
  std::map<long, std::string> id_to_name;
  std::map<std::string, FLDID32, std::less<>> name_to_id;
  std::atomic<bool> id_to_name_loaded;
  std::atomic<bool> name_to_id_loaded;
  // the 16-bit flavor loads the plain FLDTBLDIR/FIELDTBLS pair, matching
  // which environment variables the platform's 16-bit name lookups read
  bool flavor16;

  explicit Fbfr32fields(bool flavor16 = false)
      : id_to_name_loaded(false), name_to_id_loaded(false), flavor16(flavor16) {}

  static constexpr bool valid_fldtype32(int type) {
    return fux_valid_fldtype32(type);
  }

  static constexpr FLDID32 Fmkfldid32(int type, FLDID32 num) {
    // pinned on 12.2.2: a bad type answers BADFLDID + FTYPERR; the
    // number was validated by the caller, a valid call leaves Ferror
    // alone
    if (!valid_fldtype32(type)) {
      Ferror32 = FTYPERR;
      return BADFLDID;
    }

    return fux_fmkfldid32(type, num);
  }

  static constexpr int Fldtype32(FLDID32 fieldid) {
    return fux_fldtype32(fieldid);
  }
  static constexpr long Fldno32(FLDID32 fieldid) {
    return fux_fldno32(fieldid);
  }

  char *name(FLDID32 fieldid) {
    if (!id_to_name_loaded) {
      reload_fieldtbls32();
    }
    std::shared_lock<std::shared_timed_mutex> lock(mutex);
    // names resolve by field number: the type bits of the id are
    // ignored, so a re-typed field (e.g. a double stored under a
    // string-typed number) still names correctly (pinned against
    // Oracle 12.2.2)
    auto it = id_to_name.find(Fldno32(fieldid));
    if (it != id_to_name.end()) {
      return const_cast<char *>(it->second.c_str());
    }
    Ferror32 = FBADFLD;
    return nullptr;
  }

  FLDID32 fldid(const char *name) {
    if (!name_to_id_loaded) {
      reload_fieldtbls32();
    }
    std::shared_lock<std::shared_timed_mutex> lock(mutex);
    auto it = name_to_id.find(name);
    if (it != name_to_id.end()) {
      return it->second;
    }
    Ferror32 = FBADNAME;
    return BADFLDID;
  }

  void idnm_unload() {
    std::unique_lock<std::shared_timed_mutex> lock(mutex);
    id_to_name.clear();
    id_to_name_loaded = false;
  }

  void nmid_unload() {
    std::unique_lock<std::shared_timed_mutex> lock(mutex);
    name_to_id.clear();
    name_to_id_loaded = false;
  }

 private:
  bool read_fld32_file(const std::string &fname) {
    std::ifstream fields(fname);
    if (!fields) {
      return false;
    }

    field_table_parser p(fields);
    p.parse();
    for (auto field : p.fields()) {
      id_to_name[Fldno32(field.fieldid)] = field.name;
      name_to_id[field.name] = field.fieldid;
    }

    return true;
  }

  // both tables load together; a reader that finds its flag unset takes
  // the unique lock and re-checks so the tables parse exactly once per
  // unload, and the flags publish only after the parse completes
  void reload_fieldtbls32() {
    std::unique_lock<std::shared_timed_mutex> lock(mutex);
    if (id_to_name_loaded && name_to_id_loaded) {
      return;
    }
    // the 16-bit names apply when the 32-bit ones are absent: a
    // 16-bit application (bankapp) exports FLDTBLDIR/FIELDTBLS only,
    // and routing criteria resolution still needs the tables
    auto fieldtbls32 = getenv(flavor16 ? "FIELDTBLS" : "FIELDTBLS32");
    auto fldtbldir32 = getenv(flavor16 ? "FLDTBLDIR" : "FLDTBLDIR32");
    if (!flavor16 && fieldtbls32 == nullptr) {
      fieldtbls32 = getenv("FIELDTBLS");
    }
    if (!flavor16 && fldtbldir32 == nullptr) {
      fldtbldir32 = getenv("FLDTBLDIR");
    }

    if (fieldtbls32 == nullptr || fldtbldir32 == nullptr) {
      return;
    }

    auto files = fux::split(fieldtbls32, ",");
    auto dirs = fux::split(fldtbldir32, ":");

    id_to_name.clear();
    name_to_id.clear();

    for (auto &fname : files) {
      for (auto &dname : dirs) {
        if (read_fld32_file(dname + "/" + fname)) {
          break;
        }
      }
    }

    id_to_name_loaded = true;
    name_to_id_loaded = true;
  }
};
