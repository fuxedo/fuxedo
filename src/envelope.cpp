// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "envelope.h"

#include <atmi.h>
#include <fml32.h>

#include <cstring>

#include "impexp.h"

namespace fux::envl {

namespace {
void add_str(FBFR32 *f, FLDID32 id, const std::string &s) {
  if (!s.empty()) {
    Fadd32(f, id, const_cast<char *>(s.data()),
           static_cast<FLDLEN32>(s.size()));
  }
}

void add_long(FBFR32 *f, FLDID32 id, long v) {
  if (v != 0) {
    Fadd32(f, id, reinterpret_cast<char *>(&v), 0);
  }
}

bool get_str(const FBFR32 *f, FLDID32 id, std::string &out) {
  FLDLEN32 l = 0;
  auto *p = Ffind32(const_cast<FBFR32 *>(f), id, 0, &l);
  if (p == nullptr) {
    return true;  // absent is fine
  }
  out.assign(p, static_cast<size_t>(l));
  // a stored FLD_STRING keeps its terminator in the length (pinned
  // Oracle behavior); envelope readers want the bare bytes
  if (Fldtype32(id) == FLD_STRING && !out.empty() && out.back() == '\0') {
    out.pop_back();
  }
  return true;
}

bool get_long(const FBFR32 *f, FLDID32 id, long &out) {
  auto *p = Ffind32(const_cast<FBFR32 *>(f), id, 0, nullptr);
  if (p == nullptr) {
    return true;
  }
  out = *reinterpret_cast<long *>(p);
  return true;
}
}  // namespace

bool encode(const message &m, std::vector<char> &out) {
  // the payload carray dominates: size the envelope for it up front
  auto *env = tpalloc(const_cast<char *>("FML32"), nullptr,
                      static_cast<long>(m.payload.size()) + 2048);
  if (env == nullptr) {
    return false;
  }
  auto *f = reinterpret_cast<FBFR32 *>(env);
  Ferror32 = 0;  // the Fadd checks below read a clean error slot
  add_long(f, F_TYPE, m.type);
  add_long(f, F_CD, m.cd);
  add_long(f, F_RVAL, m.rval);
  add_long(f, F_RCODE, m.rcode);
  add_long(f, F_ERRDETAIL, m.errdetail);
  add_long(f, F_FLAGS, m.flags);
  add_long(f, F_TXOP, m.txop);
  add_long(f, F_SCANUNIT, m.scanunit);
  add_long(f, F_UNITS, m.units);
  add_long(f, F_TXTIMEOUT, m.txtimeout);
  add_str(f, F_SERVICE, m.service);
  add_str(f, F_CLTNAME, m.cltname);
  add_str(f, F_USRNAME, m.usrname);
  add_str(f, F_GRPNAME, m.grpname);
  add_str(f, F_PASSWD, m.passwd);
  add_str(f, F_ACCESSPOINT, m.accesspoint);
  for (auto &s : m.services) {
    add_str(f, F_SERVICES, s);
  }
  add_str(f, F_PAYLOAD_TYPE, m.payload_type);
  add_str(f, F_PAYLOAD_SUBTYPE, m.payload_subtype);
  if (!m.xid.empty()) {
    Fadd32(f, F_XID, const_cast<char *>(m.xid.data()),
           static_cast<FLDLEN32>(m.xid.size()));
  }
  if (m.has_payload) {
    // the image already carries the type; the explicit fields let the
    // receiver rebuild the buffer without a trial import
    Fadd32(f, F_PAYLOAD, const_cast<char *>(m.payload.data()),
           static_cast<FLDLEN32>(m.payload.size()));
  }
  if (Ferror32 != 0) {
    tpfree(env);
    return false;
  }
  out.assign(Fsizeof32(f) + 64, '\0');
  long olen = static_cast<long>(out.size());
  // internal link: keep 64-bit longs even under a 12.x emulation
  bool ok = fux::impexp::export_buffer(env, 0, out.data(), &olen, 0, false,
                                       false) == 1;
  if (ok) {
    out.resize(static_cast<size_t>(olen));
  }
  tpfree(env);
  return ok;
}

bool decode(const char *data, size_t len, message &m) {
  char *buf = nullptr;
  long ilen = 0;
  if (fux::impexp::import_buffer(data, static_cast<long>(len), &buf, &ilen,
                                 false, false, false) == -1 ||
      buf == nullptr) {
    return false;
  }
  auto *f = reinterpret_cast<FBFR32 *>(buf);
  bool ok = get_long(f, F_TYPE, m.type) && get_long(f, F_CD, m.cd) &&
            get_long(f, F_RVAL, m.rval) && get_long(f, F_RCODE, m.rcode) &&
            get_long(f, F_ERRDETAIL, m.errdetail) &&
            get_long(f, F_FLAGS, m.flags) && get_long(f, F_TXOP, m.txop) &&
            get_long(f, F_SCANUNIT, m.scanunit) &&
            get_long(f, F_UNITS, m.units) &&
            get_long(f, F_TXTIMEOUT, m.txtimeout) &&
            get_str(f, F_SERVICE, m.service) &&
            get_str(f, F_ACCESSPOINT, m.accesspoint) &&
            get_str(f, F_CLTNAME, m.cltname) &&
            get_str(f, F_USRNAME, m.usrname) &&
            get_str(f, F_GRPNAME, m.grpname) &&
            get_str(f, F_PASSWD, m.passwd) &&
            get_str(f, F_PAYLOAD_TYPE, m.payload_type) &&
            get_str(f, F_PAYLOAD_SUBTYPE, m.payload_subtype) &&
            get_str(f, F_XID, m.xid);
  if (ok) {
    FLDLEN32 l = 0;
    m.services.clear();
    auto n = Foccur32(f, F_SERVICES);
    for (FLDOCC32 i = 0; i < n; i++) {
      auto *p = Ffind32(f, F_SERVICES, i, &l);
      if (p == nullptr) {
        ok = false;
        break;
      }
      m.services.emplace_back(p, static_cast<size_t>(l));
      if (!m.services.back().empty() &&
          m.services.back().back() == '\0') {
        m.services.back().pop_back();
      }
    }
  }
  if (ok) {
    FLDLEN32 l = 0;
    auto *p = Ffind32(f, F_PAYLOAD, 0, &l);
    if (p != nullptr) {
      m.has_payload = true;
      m.payload.assign(p, p + l);
    }
  }
  tpfree(buf);
  return ok;
}

}  // namespace fux::envl
