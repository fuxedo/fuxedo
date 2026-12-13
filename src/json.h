#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <string>
#include <utility>
#include <vector>

// Minimal strict JSON parser and serializer used by the REST gateway.
// Bodies arrive as raw bytes and FML32 strings are byte strings, so
// string values are kept verbatim (no UTF-8 validation) and only
// escaped on output. Numbers become long when they look like integers
// and fit, double otherwise.

namespace fux::json {

struct Value {
  enum Type { Null, Bool, Long, Double, String, Array, Object };
  Type type = Null;

  bool boolean = false;
  long number = 0;
  double real = 0;
  std::string str;
  std::vector<Value> array;
  std::vector<std::pair<std::string, Value>> object;

  static Value make_bool(bool b);
  static Value make_long(long l);
  static Value make_double(double d);
  static Value make_string(std::string s);

  const Value *get(const std::string &key) const;  // object lookup
};

// Parses the complete input. On failure returns false and fills err
// and err_offset with the byte offset of the problem.
bool parse(const std::string &in, Value &out, std::string *err = nullptr,
           size_t *err_offset = nullptr);

// Serializes; with indent >= 0 the output is pretty-printed using that
// many spaces per level.
std::string dump(const Value &v, int indent = -1);

}  // namespace fux::json
