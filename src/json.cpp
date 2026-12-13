// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "json.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace fux::json {

Value Value::make_bool(bool b) {
  Value v;
  v.type = Bool;
  v.boolean = b;
  return v;
}

Value Value::make_long(long l) {
  Value v;
  v.type = Long;
  v.number = l;
  return v;
}

Value Value::make_double(double d) {
  Value v;
  v.type = Double;
  v.real = d;
  return v;
}

Value Value::make_string(std::string s) {
  Value v;
  v.type = String;
  v.str = std::move(s);
  return v;
}

const Value *Value::get(const std::string &key) const {
  if (type != Object) {
    return nullptr;
  }
  for (auto &kv : object) {
    if (kv.first == key) {
      return &kv.second;
    }
  }
  return nullptr;
}

namespace {

// nesting guard: deeply nested documents would otherwise overflow the
// stack long before any buffer limit kicks in
constexpr int kMaxDepth = 200;

class Parser {
 public:
  Parser(const char *p, const char *end) : p_(p), end_(end) {}

  bool run(Value &out) {
    skip_ws();
    if (!value(out, 0)) {
      return false;
    }
    skip_ws();
    if (p_ != end_) {
      return fail("trailing data");
    }
    return true;
  }

  size_t offset() const { return static_cast<size_t>(p_ - start_); }
  const std::string &error() const { return err_; }

 private:
  const char *p_;
  const char *end_;
  const char *const start_ = p_;
  std::string err_;

  bool fail(const char *msg) {
    if (err_.empty()) {
      err_ = msg;
    }
    return false;
  }

  char peek() const { return p_ < end_ ? *p_ : '\0'; }

  bool take(char c) {
    if (peek() == c) {
      p_++;
      return true;
    }
    return false;
  }

  void skip_ws() {
    while (p_ < end_ &&
           (*p_ == ' ' || *p_ == '\t' || *p_ == '\n' || *p_ == '\r')) {
      p_++;
    }
  }

  bool literal(const char *word) {
    size_t n = strlen(word);
    if (static_cast<size_t>(end_ - p_) < n || memcmp(p_, word, n) != 0) {
      return fail("invalid literal");
    }
    p_ += n;
    return true;
  }

  bool value(Value &out, int depth) {
    if (depth > kMaxDepth) {
      return fail("nesting too deep");
    }
    switch (peek()) {
      case '\0':
        return fail("unexpected end of input");
      case 'n':
        if (!literal("null")) {
          return false;
        }
        out = Value();
        return true;
      case 't':
        if (!literal("true")) {
          return false;
        }
        out = Value::make_bool(true);
        return true;
      case 'f':
        if (!literal("false")) {
          return false;
        }
        out = Value::make_bool(false);
        return true;
      case '"':
        out = Value::make_string("");
        return string(out.str);
      case '[':
        return array(out, depth);
      case '{':
        return object(out, depth);
      default:
        if (peek() == '-' || (peek() >= '0' && peek() <= '9')) {
          return number(out);
        }
        return fail("unexpected character");
    }
  }

  bool hex4(unsigned &cp) {
    cp = 0;
    for (int i = 0; i < 4; i++) {
      char c = peek();
      p_++;
      cp <<= 4;
      if (c >= '0' && c <= '9') {
        cp |= static_cast<unsigned>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        cp |= static_cast<unsigned>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        cp |= static_cast<unsigned>(c - 'A' + 10);
      } else {
        return fail("bad \\u escape");
      }
    }
    return true;
  }

  void encode_utf8(std::string &out, unsigned cp) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xc0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
      out += static_cast<char>(0xe0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (cp & 0x3f));
    } else {
      out += static_cast<char>(0xf0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (cp & 0x3f));
    }
  }

  bool string(std::string &out) {
    if (!take('"')) {
      return fail("expected string");
    }
    while (true) {
      if (p_ >= end_) {
        return fail("unterminated string");
      }
      char c = *p_++;
      if (c == '"') {
        return true;
      }
      if (static_cast<unsigned char>(c) < 0x20) {
        return fail("control character in string");
      }
      if (c != '\\') {
        out += c;
        continue;
      }
      if (p_ >= end_) {
        return fail("unterminated escape");
      }
      char e = *p_++;
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned cp;
          if (!hex4(cp)) {
            return false;
          }
          if (cp >= 0xd800 && cp <= 0xdbff) {
            // high surrogate: a low one must follow
            if (!take('\\') || !take('u')) {
              return fail("lone surrogate");
            }
            unsigned lo;
            if (!hex4(lo)) {
              return false;
            }
            if (lo < 0xdc00 || lo > 0xdfff) {
              return fail("lone surrogate");
            }
            cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
          } else if (cp >= 0xdc00 && cp <= 0xdfff) {
            return fail("lone surrogate");
          }
          encode_utf8(out, cp);
          break;
        }
        default:
          return fail("bad escape");
      }
    }
  }

  bool number(Value &out) {
    const char *begin = p_;
    take('-');
    if (take('0')) {
      // leading zeros are not allowed
    } else if (peek() >= '1' && peek() <= '9') {
      while (peek() >= '0' && peek() <= '9') {
        p_++;
      }
    } else {
      return fail("bad number");
    }
    bool is_double = false;
    if (take('.')) {
      is_double = true;
      if (!(peek() >= '0' && peek() <= '9')) {
        return fail("bad number");
      }
      while (peek() >= '0' && peek() <= '9') {
        p_++;
      }
    }
    if (peek() == 'e' || peek() == 'E') {
      is_double = true;
      p_++;
      if (peek() == '+' || peek() == '-') {
        p_++;
      }
      if (!(peek() >= '0' && peek() <= '9')) {
        return fail("bad number");
      }
      while (peek() >= '0' && peek() <= '9') {
        p_++;
      }
    }
    std::string tok(begin, p_);
    if (!is_double) {
      errno = 0;
      char *stop = nullptr;
      long l = strtol(tok.c_str(), &stop, 10);
      if (errno != ERANGE && stop != nullptr && *stop == '\0') {
        out = Value::make_long(l);
        return true;
      }
    }
    char *stop = nullptr;
    double d = strtod(tok.c_str(), &stop);
    if (stop == nullptr || *stop != '\0') {
      return fail("bad number");
    }
    out = Value::make_double(d);
    return true;
  }

  bool array(Value &out, int depth) {
    take('[');
    out.type = Value::Array;
    skip_ws();
    if (take(']')) {
      return true;
    }
    while (true) {
      Value item;
      if (!value(item, depth + 1)) {
        return false;
      }
      out.array.push_back(std::move(item));
      skip_ws();
      if (take(',')) {
        skip_ws();
        continue;
      }
      if (take(']')) {
        return true;
      }
      return fail("expected ',' or ']'");
    }
  }

  bool object(Value &out, int depth) {
    take('{');
    out.type = Value::Object;
    skip_ws();
    if (take('}')) {
      return true;
    }
    while (true) {
      skip_ws();
      if (peek() != '"') {
        return fail("expected object key");
      }
      std::string key;
      if (!string(key)) {
        return false;
      }
      skip_ws();
      if (!take(':')) {
        return fail("expected ':'");
      }
      skip_ws();
      Value item;
      if (!value(item, depth + 1)) {
        return false;
      }
      out.object.emplace_back(std::move(key), std::move(item));
      skip_ws();
      if (take(',')) {
        skip_ws();
        continue;
      }
      if (take('}')) {
        return true;
      }
      return fail("expected ',' or '}'");
    }
  }
};

void dump_into(std::string &out, const Value &v, int indent, int depth) {
  auto newline = [&](int d) {
    if (indent < 0) {
      return;
    }
    out += '\n';
    out.append(static_cast<size_t>(indent) * static_cast<size_t>(d), ' ');
  };
  auto space = [&]() {
    if (indent >= 0) {
      out += ' ';
    }
  };

  switch (v.type) {
    case Value::Null:
      out += "null";
      break;
    case Value::Bool:
      out += v.boolean ? "true" : "false";
      break;
    case Value::Long: {
      char buf[32];
      snprintf(buf, sizeof(buf), "%ld", v.number);
      out += buf;
      break;
    }
    case Value::Double: {
      // shortest of %g precisions that round-trips through strtod
      char buf[32];
      snprintf(buf, sizeof(buf), "%.15g", v.real);
      if (strtod(buf, nullptr) != v.real) {
        snprintf(buf, sizeof(buf), "%.17g", v.real);
      }
      out += buf;
      break;
    }
    case Value::String: {
      out += '"';
      for (unsigned char c : v.str) {
        switch (c) {
          case '"': out += "\\\""; break;
          case '\\': out += "\\\\"; break;
          case '\b': out += "\\b"; break;
          case '\f': out += "\\f"; break;
          case '\n': out += "\\n"; break;
          case '\r': out += "\\r"; break;
          case '\t': out += "\\t"; break;
          default:
            if (c < 0x20) {
              char buf[8];
              snprintf(buf, sizeof(buf), "\\u%04x", c);
              out += buf;
            } else {
              out += static_cast<char>(c);
            }
        }
      }
      out += '"';
      break;
    }
    case Value::Array: {
      if (v.array.empty()) {
        out += "[]";
        break;
      }
      out += '[';
      for (size_t i = 0; i < v.array.size(); i++) {
        if (i > 0) {
          out += ',';
        }
        newline(depth + 1);
        dump_into(out, v.array[i], indent, depth + 1);
      }
      newline(depth);
      out += ']';
      break;
    }
    case Value::Object: {
      if (v.object.empty()) {
        out += "{}";
        break;
      }
      out += '{';
      for (size_t i = 0; i < v.object.size(); i++) {
        if (i > 0) {
          out += ',';
        }
        newline(depth + 1);
        dump_into(out, Value::make_string(v.object[i].first), indent, -1);
        out += ':';
        space();
        dump_into(out, v.object[i].second, indent, depth + 1);
      }
      newline(depth);
      out += '}';
      break;
    }
  }
}

}  // namespace

bool parse(const std::string &in, Value &out, std::string *err,
           size_t *err_offset) {
  Parser p(in.data(), in.data() + in.size());
  bool ok = p.run(out);
  if (!ok) {
    if (err != nullptr) {
      *err = p.error();
    }
    if (err_offset != nullptr) {
      *err_offset = p.offset();
    }
  }
  return ok;
}

std::string dump(const Value &v, int indent) {
  std::string out;
  dump_into(out, v, indent, 0);
  return out;
}

}  // namespace fux::json
