// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "jsonfml.h"

#include <cctype>
#include <stdexcept>
#include <vector>

#include "misc.h"

namespace fux::jsonfml {

namespace {

void grow(FBFR32 *&f) {
  auto grown = Frealloc32(f, 16, Fsizeof32(f) * 2);
  if (grown == nullptr) {
    throw std::runtime_error("out of memory");
  }
  f = grown;
}

// Numbers keep their shortest round-trip form when stringified, so a
// string field receiving a JSON number keeps what the client sent.
std::string scalar_string(const json::Value &v) {
  if (v.type == json::Value::String) {
    return v.str;
  }
  return json::dump(v);
}

long parse_long(const std::string &s) {
  size_t pos = 0;
  long value = std::stol(s, &pos);
  if (pos != s.size()) {
    throw std::invalid_argument("trailing characters");
  }
  return value;
}

double parse_double(const std::string &s) {
  size_t pos = 0;
  double value = std::stod(s, &pos);
  if (pos != s.size()) {
    throw std::invalid_argument("trailing characters");
  }
  return value;
}

bool add_bytes(FBFR32 *&f, FLDID32 fid, const char *data, FLDLEN32 len) {
  while (Fadd32(f, fid, const_cast<char *>(data), len) == -1) {
    if (Ferror32 != FNOSPACE) {
      return false;
    }
    grow(f);
  }
  return true;
}

bool add_value(FBFR32 *&f, FLDID32 fid, const json::Value &v,
               std::string *err);

// One occurrence of an embedded FML32 field from a JSON object.
bool add_nested(FBFR32 *&f, FLDID32 fid, const json::Value &v,
                std::string *err) {
  while (true) {
    FBFR32 *sub = to_fml32(v, err);
    if (sub == nullptr) {
      return false;
    }
    int rc = Fadd32(f, fid, reinterpret_cast<char *>(sub), 0);
    int fmlerr = Ferror32;
    Ffree32(sub);
    if (rc != -1) {
      return true;
    }
    if (fmlerr != FNOSPACE) {
      if (err != nullptr) {
        *err = "cannot add nested buffer";
      }
      return false;
    }
    grow(f);
  }
}

bool fail(std::string *err, const std::string &name, const char *why) {
  if (err != nullptr) {
    *err = "field '" + name + "': " + why;
  }
  return false;
}

bool add_value(FBFR32 *&f, FLDID32 fid, const json::Value &v,
               std::string *err) {
  const std::string name = Fname32(fid) != nullptr ? Fname32(fid) : "?";
  try {
    switch (Fldtype32(fid)) {
      case FLD_STRING:
      case FLD_CARRAY: {
        std::string s;
        if (v.type == json::Value::Bool) {
          s = v.boolean ? "Y" : "N";
        } else if (v.type == json::Value::Long ||
                   v.type == json::Value::Double) {
          s = scalar_string(v);
        } else if (v.type == json::Value::String) {
          s = v.str;
        } else {
          return fail(err, name, "expected a scalar");
        }
        return add_bytes(f, fid, s.data(), static_cast<FLDLEN32>(s.size()));
      }
      case FLD_CHAR: {
        char c = 0;
        if (v.type == json::Value::Bool) {
          c = v.boolean ? 'Y' : 'N';
        } else if (v.type == json::Value::String) {
          c = v.str.empty() ? '\0' : v.str[0];
        } else if (v.type == json::Value::Long) {
          c = static_cast<char>(v.number);
        } else if (v.type == json::Value::Double) {
          c = static_cast<char>(v.real);
        } else {
          return fail(err, name, "expected a scalar");
        }
        return add_bytes(f, fid, &c, 0);
      }
      case FLD_SHORT: {
        short n = 0;
        if (v.type == json::Value::Bool) {
          n = v.boolean ? 1 : 0;
        } else if (v.type == json::Value::String) {
          n = static_cast<short>(parse_long(v.str));
        } else if (v.type == json::Value::Long) {
          n = static_cast<short>(v.number);
        } else if (v.type == json::Value::Double) {
          n = static_cast<short>(v.real);
        } else {
          return fail(err, name, "expected a scalar");
        }
        return add_bytes(f, fid, reinterpret_cast<char *>(&n), 0);
      }
      case FLD_LONG: {
        long n = 0;
        if (v.type == json::Value::Bool) {
          n = v.boolean ? 1 : 0;
        } else if (v.type == json::Value::String) {
          n = parse_long(v.str);
        } else if (v.type == json::Value::Long) {
          n = v.number;
        } else if (v.type == json::Value::Double) {
          n = static_cast<long>(v.real);
        } else {
          return fail(err, name, "expected a scalar");
        }
        return add_bytes(f, fid, reinterpret_cast<char *>(&n), 0);
      }
      case FLD_FLOAT: {
        double n = 0;
        if (v.type == json::Value::Bool) {
          n = v.boolean ? 1 : 0;
        } else if (v.type == json::Value::String) {
          n = parse_double(v.str);
        } else if (v.type == json::Value::Long) {
          n = static_cast<double>(v.number);
        } else if (v.type == json::Value::Double) {
          n = v.real;
        } else {
          return fail(err, name, "expected a scalar");
        }
        float fl = static_cast<float>(n);
        return add_bytes(f, fid, reinterpret_cast<char *>(&fl), 0);
      }
      case FLD_DOUBLE: {
        double n = 0;
        if (v.type == json::Value::Bool) {
          n = v.boolean ? 1 : 0;
        } else if (v.type == json::Value::String) {
          n = parse_double(v.str);
        } else if (v.type == json::Value::Long) {
          n = static_cast<double>(v.number);
        } else if (v.type == json::Value::Double) {
          n = v.real;
        } else {
          return fail(err, name, "expected a scalar");
        }
        return add_bytes(f, fid, reinterpret_cast<char *>(&n), 0);
      }
      case FLD_FML32: {
        if (v.type != json::Value::Object) {
          return fail(err, name, "expected an object");
        }
        return add_nested(f, fid, v, err);
      }
      default:
        return fail(err, name, "unsupported field type");
    }
  } catch (const std::invalid_argument &) {
    return fail(err, name, "bad numeric value");
  } catch (const std::out_of_range &) {
    return fail(err, name, "numeric value out of range");
  }
}

// Appends one JSON value as field occurrences: arrays fan out into
// repeated occurrences, null is omitted, everything else is one
// occurrence.
bool add_field(FBFR32 *&f, const std::string &key, const json::Value &v,
               std::string *err) {
  FLDID32 fid = Fldid32(const_cast<char *>(key.c_str()));
  if (fid == BADFLDID) {
    return fail(err, key, "unknown field name");
  }
  if (v.type == json::Value::Null) {
    return true;
  }
  if (v.type == json::Value::Array) {
    for (auto &item : v.array) {
      if (item.type == json::Value::Null) {
        continue;
      }
      if (!add_value(f, fid, item, err)) {
        return false;
      }
    }
    return true;
  }
  return add_value(f, fid, v, err);
}

json::Value field_value(FLDID32 fid, char *val, FLDLEN32 len) {
  switch (Fldtype32(fid)) {
    case FLD_STRING:
    case FLD_MBSTRING: {
      // FML strings are NUL-terminated; len counts the terminator
      if (len > 0 && val[len - 1] == '\0') {
        len--;
      }
      return json::Value::make_string(std::string(val, len));
    }
    case FLD_CARRAY: {
      std::vector<char> encoded(base64chars(len) + 1);
      size_t n = base64encode(val, len, encoded.data(), encoded.size());
      return json::Value::make_string(std::string(encoded.data(), n));
    }
    case FLD_CHAR:
      return json::Value::make_long(*val);
    case FLD_SHORT:
      return json::Value::make_long(*reinterpret_cast<short *>(val));
    case FLD_LONG:
      return json::Value::make_long(*reinterpret_cast<long *>(val));
    case FLD_FLOAT:
      return json::Value::make_double(*reinterpret_cast<float *>(val));
    case FLD_DOUBLE:
      return json::Value::make_double(*reinterpret_cast<double *>(val));
    case FLD_FML32: {
      auto sub = reinterpret_cast<FBFR32 *>(val);
      return sub != nullptr ? to_json(sub) : json::Value();
    }
    default:
      return json::Value();
  }
}

}  // namespace

FBFR32 *to_fml32(const json::Value &v, std::string *err) {
  if (v.type != json::Value::Object) {
    if (err != nullptr) {
      *err = "top-level value must be a JSON object";
    }
    return nullptr;
  }
  FBFR32 *f = Falloc32(16, 1024);
  if (f == nullptr) {
    if (err != nullptr) {
      *err = "out of memory";
    }
    return nullptr;
  }
  try {
    for (auto &kv : v.object) {
      if (!add_field(f, kv.first, kv.second, err)) {
        Ffree32(f);
        return nullptr;
      }
    }
  } catch (const std::exception &e) {
    if (err != nullptr) {
      *err = e.what();
    }
    Ffree32(f);
    return nullptr;
  }
  return f;
}

json::Value to_json(FBFR32 *fbfr) {
  json::Value out;
  out.type = json::Value::Object;
  if (fbfr == nullptr) {
    return out;
  }

  FLDID32 fid = FIRSTFLDID;
  FLDOCC32 oc = 0;
  std::vector<char> scratch;
  // one occurrence cannot exceed the buffer itself
  scratch.resize(Fsizeof32(fbfr));

  FLDID32 last = FIRSTFLDID;
  bool have_last = false;
  json::Value *last_slot = nullptr;

  // Fnext32 copies the value into scratch and reports its length; len
  // is in/out capacity, so it is reset before every call
  FLDLEN32 cap = static_cast<FLDLEN32>(scratch.size());
  FLDLEN32 len = cap;
  fid = FIRSTFLDID;
  oc = 0;
  while (true) {
    len = cap;
    if (Fnext32(fbfr, &fid, &oc, scratch.data(), &len) <= 0) {
      break;
    }
    const char *fname = Fname32(fid);
    if (fname == nullptr) {
      continue;  // unnamed fields are skipped, as in the XML mapping
    }
    json::Value item = field_value(fid, scratch.data(), len);
    if (have_last && fid == last && last_slot != nullptr) {
      if (last_slot->type != json::Value::Array) {
        json::Value first = *last_slot;
        last_slot->type = json::Value::Array;
        last_slot->array = {first};
      }
      last_slot->array.push_back(std::move(item));
      continue;
    }
    out.object.emplace_back(fname, std::move(item));
    last = fid;
    have_last = true;
    last_slot = &out.object.back().second;
  }
  return out;
}

}  // namespace fux::jsonfml
