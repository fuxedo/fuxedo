// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <regex.h>
#include <locale.h>
#include <cstring>

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <sstream>

#include <fml32.h>
#include "basic_parser.h"
#include "compat.h"
#include "errors.h"
#include "misc.h"
#include "view32.h"
#include "fml16conv.h"

#include <iostream>

static bool pattern_ok(const char *pattern);

// unary plus is recognized and ignored
enum tree_op {
  first_invalid = 0,
  const_long,
  const_double,
  const_string,
  field,
  field_any,
  unary_minus,
  logical_negation,
  bitwise_negation,
  multiplication,
  division,
  modulus,
  addition,
  substraction,
  exclusive_or,
  logical_and,
  logical_or,
  less_than,
  greater_than,
  less_or_equal,
  greater_or_equal,
  equal,
  not_equal,
  matches,
  not_matches,
  last_invalid,
};

const char *tree_ops[] = {
    "inv", "long", "double", "string", "field", "field_any", "-",  "!",  "~",
    "*",   "/",    "%",      "+",      "-",     "^",         "&&", "||", "<",
    ">",   "<=",   ">=",     "==",     "!=",    "%%",        "!%", "inv"};

// AST tree as a flat data structure
// Unlike Fbfr32 where users exprect some alignment of data this is optimized
// for size to hold as big AST tree as possible (16bit length)
// Evaluator takes care of alignment
class ast_tree {
 public:
  // first and second byte are reserved for length (Tuxedo API)
  // reserve next two bytes as well to support longer expressions
  ast_tree() : size_(1024), len_(4) { tree_ = (char *)malloc(size_); }
  ~ast_tree() { free(tree_); }

  char *take_tree() {
    // The first and second characters of the tree array form the least
    // significant byte and the most significant byte, respectively, of an
    // unsigned 16-bit quantity that gives the length, in bytes, of the entire
    // array.
    reinterpret_cast<unsigned char *>(tree_)[0] = len_ & 0xff;
    reinterpret_cast<unsigned char *>(tree_)[1] = len_ >> 8;
    auto ret = tree_;
    tree_ = nullptr;
    return ret;
  }

  void insert(uint32_t where, const char *data, uint32_t len) {
    if (size_ - len_ < len) {
      size_ *= 2;
      tree_ = (char *)realloc(tree_, size_);
    }
    memmove(tree_ + where + len, tree_ + where, len_ - where);
    std::copy_n(data, len, tree_ + where);
    len_ += len;
  }

  void erase(uint32_t where, uint32_t len) {
    memmove(tree_ + where, tree_ + where + len, len_ - where - len);
    len_ -= len;
  }

  char peek(uint32_t where) { return tree_[where]; }

  const char *data() const { return tree_; }

  uint32_t append(char op) {
    auto ret = len_;
    insert(len_, &op, sizeof(op));
    return ret;
  }
  uint32_t append(char op, const char *data, uint32_t len) {
    auto ret = len_;
    insert(len_, &op, sizeof(op));
    insert(len_, data, len);
    return ret;
  }

  uint32_t append(FLDID32 fieldid, FLDOCC32 oc) {
    auto ret = len_;
    char op = field;
    insert(len_, &op, sizeof(op));
    insert(len_, reinterpret_cast<char *>(&fieldid), sizeof(fieldid));
    insert(len_, reinterpret_cast<char *>(&oc), sizeof(oc));
    return ret;
  }

  auto len() const { return len_; }

 private:
  uint32_t size_;
  uint32_t len_;
  char *tree_;
};

class unknown_field_name : public basic_parser_error {
 public:
  unknown_field_name(const char *what, int row, int col, std::string extra)
      : basic_parser_error(what, row, col, extra) {}
};
class invalid_field_type : public basic_parser_error {
 public:
  invalid_field_type(const char *what, int row, int col, std::string extra)
      : basic_parser_error(what, row, col, extra) {}
};

class expression_parser : public basic_parser {
 public:
  using resolver =
      std::function<uint32_t(const std::string &, int, int)>;

  expression_parser(std::istream &f, resolver resolve)
      : basic_parser(f), resolve_(std::move(resolve)) {}

  char *parse() {
    if (parse_expr()) {
      // trailing tokens after a complete expression are a syntax error,
      // matching the platform
      space();
      if (!eof()) {
        throw basic_parser_error("Unexpected input after expression", row_,
                                 col_, " '" + std::string(1, sym_) + "'");
      }
      return tree_.take_tree();
    }
    return nullptr;
  }

 private:
  struct binop {
    int prec;
    char opcode;
  };

  const binop &which(const std::string &op) {
#define MAKE_OP(prec, opcode)          \
  {                                    \
    tree_ops[opcode], { prec, opcode } \
  }
    static const std::map<std::string, binop> binops = {
        MAKE_OP(70, multiplication),   MAKE_OP(70, division),
        MAKE_OP(70, modulus),          MAKE_OP(60, addition),
        MAKE_OP(60, substraction),     MAKE_OP(50, less_than),
        MAKE_OP(50, greater_than),     MAKE_OP(50, less_or_equal),
        MAKE_OP(50, greater_or_equal), MAKE_OP(50, equal),
        MAKE_OP(50, not_equal),        MAKE_OP(40, matches),
        MAKE_OP(40, not_matches),      MAKE_OP(30, exclusive_or),
        MAKE_OP(20, logical_and),      MAKE_OP(10, logical_or)};

    auto it = binops.find(op);
    if (it == binops.end()) {
      static const binop not_found{-1, first_invalid};
      return not_found;
    }
    return it->second;
  }

  uint32_t parse_expr() {
    auto e = parse_primary();
    if (!e) {
      return 0;
    }
    return parse_binop(0, e);
  }

  uint32_t parse_binop(int expr_prec, uint32_t lhs) {
    while (true) {
      space();

      std::string ops;
      if (!op(&ops)) {
        return lhs;
      }

      auto tok = which(ops);
      if (tok.opcode == first_invalid) {
        throw basic_parser_error("Unknown binary operator", row_, col_,
                                 "operator '" + ops + "' not supported");
      } else if (tok.prec < expr_prec) {
        unget(ops);
        return lhs;
      }

      auto rhs = parse_primary();
      if (!rhs) {
        return 0;
      }

      std::string next_ops;
      if (op(&next_ops)) {
        unget(next_ops);
        auto next = which(next_ops);
        if (tok.prec < next.prec) {
          rhs = parse_binop(tok.prec + 1, (rhs));
          if (!rhs) {
            return 0;
          }
        }
      }

      char op = tok.opcode;
      if (op == matches || op == not_matches) {
        // LHS: field or string constant; RHS: string constant;
        if (tree_.peek(lhs) != const_string && tree_.peek(lhs) != field &&
            tree_.peek(lhs) != field_any) {
          throw basic_parser_error(
              "Right hand side of %% and !% must be a field or a string", row_,
              col_, "");
        }
        if (tree_.peek(rhs) != const_string) {
          throw basic_parser_error(
              "Left hand side of %% and !% must be a string", row_, col_, "");
        }
        // a field on the left must be string or carray typed; the
        // platform rejects numeric fields at compile time
        if (tree_.peek(lhs) == field || tree_.peek(lhs) == field_any) {
          FLDID32 fid;
          std::copy_n(tree_.data() + lhs + 1, sizeof(fid),
                      reinterpret_cast<char *>(&fid));
          auto t = Fldtype32(fid);
          if (t != FLD_STRING && t != FLD_CARRAY) {
            throw basic_parser_error(
                "Left hand side of %% and !% must be a string", row_, col_,
                "");
          }
        }
        // the platform validates the pattern at compile time and fails
        // Fboolco32 with FSYNTAX on a bad one
        if (!pattern_ok(tree_.data() + rhs + 1)) {
          throw basic_parser_error("Invalid regular expression", row_, col_,
                                   "");
        }
      }
      tree_.insert(lhs, &op, sizeof(op));
    }
  }

  uint32_t parse_primary() {
    space();

    std::string tok;

    uint32_t e;
    if (unary(&tok)) {
      if (fux::compat::is221) {
        // 22.x rejects adjacent unary operators at compile time (FSYNTAX)
        space();
        if (strchr("+-!~", sym_) != nullptr) {
          throw basic_parser_error("Adjacent unary operators", row_, col_,
                                   "operator '" + tok + "' cannot be followed "
                                   "by another unary operator");
        }
      }
      if (tok == "-") {
        e = tree_.append(unary_minus);
      } else if (tok == "!") {
        e = tree_.append(logical_negation);
      } else if (tok == "~") {
        e = tree_.append(bitwise_negation);
      } else {
        // unary + is ignored
        e = tree_.len();
      }
      auto child = parse_primary();
      if (fux::compat::is221 && tok == "~" &&
          tree_.peek(child) == bitwise_negation) {
        // 22.x evaluates a nested ~ only once: ~(~x) compiles to a single
        // negation instead of an involution
        tree_.erase(e, sizeof(char));
        return e;
      }
      return e;
    }

    if (field_name(&tok)) {
      std::string oc;
      if (accept('[')) {
        if (unsigned_number(&oc)) {
        } else if (accept('?')) {
          oc = "?";
        }
        if (!accept(']')) {
          throw basic_parser_error("Invalid field subscript", row_, col_,
                                   "found '" + std::string(1, sym_) + "'");
        }
      } else {
        oc = "0";
      }
      auto id = resolve_(tok, row_, col_);
      if (oc == "?") {
        e = tree_.append(field_any, reinterpret_cast<char *>(&id), sizeof(id));
      } else {
        e = tree_.append(id, std::stol(oc));
      }
    } else if (unsigned_number(&tok)) {
      if (tok.find('.') != std::string::npos) {
        double value = std::stof(tok);
        e = tree_.append(const_double, reinterpret_cast<char *>(&value),
                         sizeof(value));
      } else {
        long value = std::stol(tok);
        e = tree_.append(const_long, reinterpret_cast<char *>(&value),
                         sizeof(value));
      }
    } else if (string(&tok)) {
      e = tree_.append(const_string, tok.c_str(), tok.size() + 1);
    } else if (accept('(')) {
      e = parse_expr();
      if (!accept(')')) {
        throw basic_parser_error("Missing closing )", row_, col_, "");
      }
    } else {
      throw basic_parser_error(
          "Unknown token", row_, col_,
          " invalid character '" + std::string(1, sym_) + "'");
    }
    space();
    return e;
  }

  bool string(std::string *s = nullptr) {
    if (accept('\'')) {
      while (true) {
        if (accept('\\')) {
          if (fux::compat::is221) {
            // 22.x does not decode hex/octal escapes in string constants;
            // the backslash quotes the next character literally
            if (s != nullptr && !eof()) {
              s->push_back(static_cast<char>(sym_));
              next();
            }
          } else {
            // 12.x decodes \hh (two hex digits) into one byte; any other
            // backslash sequence stays in the string verbatim, and the
            // string still ends at the next quote (pinned on 12.2.2)
            char high = static_cast<char>(sym_);
            if (!eof() &&
                strchr("0123456789abcdefABCDEF", high) != nullptr) {
              next();
              if (!eof() && strchr("0123456789abcdefABCDEF", sym_) != nullptr) {
                if (s != nullptr) {
                  auto nib = [](int c) {
                    return c <= '9' ? c - '0' : (c | 32) - 'a' + 10;
                  };
                  s->push_back(static_cast<char>(nib(high) << 4 | nib(sym_)));
                }
                next();
              } else if (s != nullptr) {
                s->push_back('\\');
                s->push_back(high);
              }
            } else if (s != nullptr) {
              s->push_back('\\');
            }
          }
        } else if (!accept([](int c) { return c != '\''; }, s)) {
          break;
        }
      }
      if (!accept('\'')) {
        throw basic_parser_error("Invalid string literal", row_, col_,
                                 " invalid character '" + std::string(1, sym_) +
                                     "', expected '\\''");
      }
      return true;
    }
    return false;
  }

  void unget(std::string op) { op_ = op; }
  bool op(std::string *s = nullptr) {
    if (!op_.empty()) {
      if (s != nullptr) {
        *s = op_;
        op_.clear();
      }
      return true;
    }
    if (accept([](int c) { return strchr("+-!~*/%<>=^&|", c) != nullptr; },
               s)) {
      accept([](int c) { return strchr("=%&|", c) != nullptr; }, s);
      return true;
    }
    return false;
  }

  bool unary(std::string *s = nullptr) {
    if (accept([](int c) { return strchr("+-!~", c) != nullptr; }, s)) {
      return true;
    }
    return false;
  }

  // FIXME: to emulate lookahead/advance of binops because we don't have a lexer
  std::string op_;
  ast_tree tree_;
  resolver resolve_;
};

char *Fboolco32(char *expression) {
  if (expression == nullptr) {
    Ferror32 = FEINVAL;
    return nullptr;
  }
  try {
    std::istringstream s(expression);
    expression_parser p(s, [](const std::string &tok, int row, int col) {
      auto fieldid = Fldid32(const_cast<char *>(tok.c_str()));
      if (fieldid == BADFLDID) {
        throw unknown_field_name("Unknown field name", row, col,
                                 "field name '" + tok + "'");
      }
      switch (Fldtype32(fieldid)) {
        case FLD_SHORT:
        case FLD_LONG:
        case FLD_FLOAT:
        case FLD_DOUBLE:
        case FLD_CHAR:
        case FLD_STRING:
        case FLD_CARRAY:
          break;
        default:
          throw invalid_field_type("Invalid field type", row, col,
                                   "field name '" + tok + "'");
      }
      return fieldid;
    });
    return p.parse();
  } catch (const unknown_field_name &e) {
    Ferror32 = FBADNAME;
  } catch (const invalid_field_type &e) {
    Ferror32 = FEBADOP;
  } catch (const basic_parser_error &e) {
    Ferror32 = FSYNTAX;
  } catch (...) {
    Ferror32 = FSYNTAX;
  }
  return nullptr;
}

class eval_value {
 public:
  char *tree;
  long l;
  double d;
  const char *s;

  eval_value(char *tree, int value)
      : tree(tree), l(value), type_(eval_type::is_long) {}
  eval_value(char *tree, long value)
      : tree(tree), l(value), type_(eval_type::is_long) {}
  eval_value(char *tree, double value)
      : tree(tree), d(value), type_(eval_type::is_double) {}
  eval_value(char *tree, const char *value, bool is_const = false)
      : tree(tree),
        s(value),
        type_(eval_type::is_string),
        is_const_(is_const) {}

  bool is_long() const { return type_ == eval_type::is_long; }
  bool is_double() const { return type_ == eval_type::is_double; }
  bool is_string() const { return type_ == eval_type::is_string; }
  bool is_const_string() const {
    return type_ == eval_type::is_string && is_const_;
  }

  // true when the value stands for a field that is not present in the
  // buffer; 22.x arithmetic on a missing field yields 0 for the whole
  // expression instead of treating the field as 0
  bool missing() const { return missing_; }
  void set_missing() { missing_ = true; }

  double to_double() const {
    if (type_ == eval_type::is_long) {
      return l;
    } else if (type_ == eval_type::is_double) {
      return d;
    } else if (type_ == eval_type::is_string) {
      return atof(s);
    }
    __builtin_unreachable();  // LCOV_EXCL_LINE
  }
  long to_long() const {
    if (type_ == eval_type::is_long) {
      return l;
    } else if (type_ == eval_type::is_double) {
      return d;
    } else if (type_ == eval_type::is_string) {
      return atol(s);
    }
    __builtin_unreachable();  // LCOV_EXCL_LINE
  }

  const char *to_string(char *buf, size_t n) const {
    if (type_ == eval_type::is_long) {
      snprintf(buf, n, "%ld", l);
      return buf;
    } else if (type_ == eval_type::is_double) {
      snprintf(buf, n, fux::compat::is221 ? "%g" : "%f", d);
      return buf;
    }
    return s;
  }

 private:
  enum class eval_type { is_long, is_double, is_string } type_;
  bool is_const_;
  bool missing_ = false;
};

template <template <class> class Op>
// C++17 std::variant ?
eval_value apply(char *tree, eval_value &lhs, eval_value &rhs) {
  auto use_double = lhs.is_double() || rhs.is_double();
  if (use_double) {
    return eval_value(tree, Op<double>()(lhs.to_double(), rhs.to_double()));
  } else {
    return eval_value(tree, Op<long>()(lhs.to_long(), rhs.to_long()));
  }
}

static eval_value boolev_field(FBFR32 *fbfr, char *tree, FLDID32 fieldid,
                               FLDOCC32 oc) {
  eval_value missing(tree, 0L);
  missing.set_missing();
  switch (Fldtype32(fieldid)) {
    case FLD_SHORT:
    case FLD_LONG: {
      auto value = reinterpret_cast<long *>(
          CFfind32(fbfr, fieldid, oc, nullptr, FLD_LONG));
      if (value != nullptr) {
        return eval_value(tree, *value);
      } else {
        return missing;
      }
    }
    case FLD_FLOAT:
    case FLD_DOUBLE: {
      auto value = reinterpret_cast<double *>(
          CFfind32(fbfr, fieldid, oc, nullptr, FLD_DOUBLE));
      if (value != nullptr) {
        return eval_value(tree, *value);
      } else {
        return missing;
      }
    }
    case FLD_CHAR:
    case FLD_STRING:
    case FLD_CARRAY: {
      auto value = reinterpret_cast<char *>(
          CFfind32(fbfr, fieldid, oc, nullptr, FLD_STRING));
      if (value != nullptr) {
        return eval_value(tree, value);
      } else {
        return missing;
      }
    }
    default:
      throw std::runtime_error("unsupported field type");
  }
}

// Maps tree field nodes to values: FML fields for Fboolco32(), view members
// for Fvboolco32().
class field_source {
 public:
  virtual ~field_source() = default;
  virtual eval_value read(char *tree, uint32_t id, FLDOCC32 oc) = 0;
  virtual FLDOCC32 count(uint32_t id) = 0;
  virtual const char *name(uint32_t id) const = 0;
  // Fboolev32 evaluates truthiness, Ffloatev32 numbers; the platforms
  // treat missing fields differently in arithmetic between the two
  virtual bool boolean_context() const { return true; }
};

class fml_source : public field_source {
 public:
  explicit fml_source(FBFR32 *fbfr, bool boolean_context = true)
      : fbfr_(fbfr), boolean_(boolean_context) {}

  eval_value read(char *tree, uint32_t id, FLDOCC32 oc) override {
    return boolev_field(fbfr_, tree, id, oc);
  }

  FLDOCC32 count(uint32_t id) override { return Foccur32(fbfr_, id); }

  const char *name(uint32_t id) const override { return Fname32(id); }

  bool boolean_context() const override { return boolean_; }

 private:
  FBFR32 *fbfr_;
  bool boolean_;
};

static thread_local std::array<char, 2> char_buf_storage;

class view_source : public field_source {
 public:
  view_source(char *cstruct, fux::view::viewdef &view)
      : cstruct_(cstruct), view_(view) {}

  eval_value read(char *tree, uint32_t id, FLDOCC32 oc) override {
    auto &m = view_.members[id];
    const char *el = cstruct_ + m.off + oc * m.elsize;
    switch (m.type) {
      case FLD_SHORT:
        return eval_value(tree, static_cast<long>(
                                     *reinterpret_cast<const int16_t *>(el)));
      case FLD_LONG:
        return eval_value(tree, *reinterpret_cast<const long *>(el));
      case FLD_FLOAT:
        return eval_value(tree, static_cast<double>(
                                    *reinterpret_cast<const float *>(el)));
      case FLD_DOUBLE:
        return eval_value(tree, *reinterpret_cast<const double *>(el));
      case FLD_CHAR: {
        char_buf()[0] = el[0];
        char_buf()[1] = 0;
        return eval_value(tree, char_buf().data());
      }
      case FLD_STRING:
      case FLD_CARRAY:
        return eval_value(tree, el);
      default:
        throw std::runtime_error("unsupported member type");
    }
  }

  FLDOCC32 count(uint32_t id) override { return view_.members[id].count; }

  const char *name(uint32_t id) const override {
    return view_.members[id].cname.c_str();
  }

 private:
  static std::array<char, 2> &char_buf() { return char_buf_storage; }

  char *cstruct_;
  fux::view::viewdef &view_;
};

static char *boolpr(field_source &src, char *tree, FILE *iop) {
  uint8_t op = static_cast<uint8_t>(*tree++);
  if (op == const_long) {
    long value;
    std::copy_n(tree, sizeof(value), reinterpret_cast<char *>(&value));
    tree += sizeof(value);
    fprintf(iop, "( %ld ) ", value);
  } else if (op == const_double) {
    double value;
    std::copy_n(tree, sizeof(value), reinterpret_cast<char *>(&value));
    tree += sizeof(value);
    fprintf(iop, fux::compat::is221 ? "( %g ) " : "( %f ) ", value);
  } else if (op == const_string) {
    auto len = strlen(tree);
    fprintf(iop, "( '%s' ) ", tree);
    tree += len + 1;
  } else if (op == field) {
    uint32_t id;
    std::copy_n(tree, sizeof(id), reinterpret_cast<char *>(&id));
    tree += sizeof(id);
    FLDOCC32 oc;
    std::copy_n(tree, sizeof(oc), reinterpret_cast<char *>(&oc));
    tree += sizeof(oc);
    fprintf(iop, "( %s[%d] ) ", src.name(id), oc);
  } else if (op == field_any) {
    uint32_t id;
    std::copy_n(tree, sizeof(id), reinterpret_cast<char *>(&id));
    tree += sizeof(id);
    fprintf(iop, "( %s[?] ) ", src.name(id));
  } else if (op == unary_minus || op == logical_negation ||
             op == bitwise_negation) {
    fprintf(iop, "( %s", tree_ops[op]);
    tree = boolpr(src, tree, iop);
    fprintf(iop, ") ");
  } else if (op > first_invalid && op < last_invalid) {
    fprintf(iop, "( ");
    tree = boolpr(src, tree, iop);
    fprintf(iop, "%s ", tree_ops[op]);
    tree = boolpr(src, tree, iop);
    fprintf(iop, ") ");
  }
  return tree;
}

void Fboolpr32(char *tree, FILE *iop) {
  if (tree != nullptr) {
    fml_source src(nullptr);
    boolpr(src, tree + 4, iop);
    fprintf(iop, "\n");
  }
}

namespace {

std::shared_ptr<fux::view::viewdef> expression_view(char *viewname,
                                                    bool flavor16) {
  return flavor16 ? fux::view::get16(viewname) : fux::view::get(viewname);
}

void expression_error(bool flavor16, int err) {
  if (flavor16) {
    fux::fml16::error(err);
  } else {
    Ferror32 = err;
  }
}

int fvboolpr(char *tree, FILE *iop, char *viewname, bool flavor16) {
  if (tree == nullptr || iop == nullptr || viewname == nullptr) {
    expression_error(flavor16, FEINVAL);
    return -1;
  }
  return fux::fml32::exception_boundary(
      [&]() -> int {
        auto view = expression_view(viewname, flavor16);
        if (view == nullptr) return -1;
        view_source src(nullptr, *view);
        boolpr(src, tree + 4, iop);
        fprintf(iop, "\n");
        return 0;
      },
      -1);
}

}  // namespace

int Fvboolpr32(char *tree, FILE *iop, char *viewname) {
  return fvboolpr(tree, iop, viewname, false);
}

int Fvboolpr(char *tree, FILE *iop, char *viewname) {
  return fvboolpr(tree, iop, viewname, true);
}

// The platform's pattern matcher for %% and !%: extended regular
// expressions, matched against the whole field value, byte-based and
// unaffected by the process locale. Both stacks agree on that much; a
// few engine-specific corners differ and are listed in the compat
// notes (POSIX [[:classes:]] and \< \> anchors are not supported by
// the platform engine).
// Solaris 10 has no locale_t; there the match runs in the process
// locale, same as the platform engine on that OS
#ifdef HAVE_NEWLOCALE
static locale_t pattern_locale() {
  static locale_t loc = newlocale(LC_ALL_MASK, "C", (locale_t)0);
  return loc;
}
#endif

static bool pattern_ok(const char *pattern) {
  regex_t re;
#ifdef HAVE_NEWLOCALE
  locale_t prev = uselocale(pattern_locale());
#endif
  int rc = regcomp(&re, pattern, REG_EXTENDED);
#ifdef HAVE_NEWLOCALE
  uselocale(prev);
#endif
  if (rc == 0) {
    regfree(&re);
  }
  return rc == 0;
}

static bool pattern_full_match(const char *pattern, const char *value) {
  regex_t re;
#ifdef HAVE_NEWLOCALE
  locale_t prev = uselocale(pattern_locale());
#endif
  int rc = regcomp(&re, pattern, REG_EXTENDED);
  bool full = false;
  if (rc == 0) {
    regmatch_t m[1];
    if (regexec(&re, value, 1, m, 0) == 0 && m[0].rm_so == 0 &&
        m[0].rm_eo == (regoff_t)strlen(value)) {
      full = true;
    }
    regfree(&re);
  }
#ifdef HAVE_NEWLOCALE
  uselocale(prev);
#endif
  return full;
}

static eval_value boolev_cmp(char *tree, char op, eval_value lhs,
                             eval_value rhs) {
  if (lhs.missing() || rhs.missing()) {
    // a comparison with a missing field is false, whatever the
    // operator - including != and !% (pinned on 12.2.2)
    return eval_value(tree, 0L);
  }
  auto lexical_compare = lhs.is_const_string() || rhs.is_const_string() ||
                         (lhs.is_string() && rhs.is_string());
  if (lexical_compare && op != matches && op != not_matches) {
    // %f of a huge double needs 300+ bytes; keep this off the stack
    auto as_string = [](const eval_value &v) -> std::string {
      char buf[512];
      return v.to_string(buf, sizeof(buf));
    };
    lhs = eval_value(nullptr,
                     strcmp(as_string(lhs).c_str(), as_string(rhs).c_str()));
    rhs = eval_value(nullptr, 0);
  }

  if (op == less_than) {
    return apply<std::less>(tree, lhs, rhs);
  } else if (op == greater_than) {
    return apply<std::greater>(tree, lhs, rhs);
  } else if (op == less_or_equal) {
    return apply<std::less_equal>(tree, lhs, rhs);
  } else if (op == greater_or_equal) {
    return apply<std::greater_equal>(tree, lhs, rhs);
  } else if (op == equal) {
    return apply<std::equal_to>(tree, lhs, rhs);
  } else if (op == not_equal) {
    return apply<std::not_equal_to>(tree, lhs, rhs);
  } else if (op == matches) {
    return eval_value(tree, pattern_full_match(rhs.s, lhs.s));
  } else if (op == not_matches) {
    return eval_value(tree, !pattern_full_match(rhs.s, lhs.s));
  }
  throw std::runtime_error("unsupported comparison operator");
}

eval_value boolev(field_source &src, char *tree) {
  char op = *tree++;
  if (op == const_long) {
    long value;
    std::copy_n(tree, sizeof(value), reinterpret_cast<char *>(&value));
    return eval_value(tree + sizeof(value), value);
  } else if (op == const_double) {
    double value;
    std::copy_n(tree, sizeof(value), reinterpret_cast<char *>(&value));
    return eval_value(tree + sizeof(value), value);
  } else if (op == const_string) {
    auto len = strlen(tree);
    return eval_value(tree + len + 1, tree, /*is_const=*/true);
  } else if (op == field) {
    uint32_t id;
    std::copy_n(tree, sizeof(id), reinterpret_cast<char *>(&id));
    tree += sizeof(id);
    FLDOCC32 oc;
    std::copy_n(tree, sizeof(oc), reinterpret_cast<char *>(&oc));
    tree += sizeof(oc);

    return src.read(tree, id, oc);
  } else if (op == field_any) {
    throw std::runtime_error("unsupported use of '?' field subscript");
  } else if (op >= unary_minus && op <= bitwise_negation) {
    auto val = boolev(src, tree);
    tree = val.tree;
    if (op == unary_minus) {
      return eval_value(tree, -val.to_long());
    } else if (op == logical_negation) {
      return eval_value(tree, !val.to_long());
    } else if (op == bitwise_negation) {
      return eval_value(tree, ~val.to_long());
    }
  } else if (op >= multiplication && op < less_than) {
    auto lhs = boolev(src, tree);
    tree = lhs.tree;
    auto rhs = boolev(src, tree);
    tree = rhs.tree;

    if (lhs.missing() || rhs.missing()) {
      // 22.x yields 0 for the whole expression. 12.x does the same in
      // the boolean evaluator but treats the missing field as 0 in
      // numeric evaluation (Ffloatev32)
      if (fux::compat::is221 || src.boolean_context()) {
        return eval_value(tree, 0L);
      }
    }

    if (op == multiplication) {
      return apply<std::multiplies>(tree, lhs, rhs);
    } else if (op == division) {
      return apply<std::divides>(tree, lhs, rhs);
    } else if (op == modulus) {
      // Fail on double?
      return eval_value(tree, lhs.to_long() % rhs.to_long());
    } else if (op == addition) {
      return apply<std::plus>(tree, lhs, rhs);
    } else if (op == substraction) {
      return apply<std::minus>(tree, lhs, rhs);

    } else if (op == exclusive_or) {
      // Fail on double?
      return eval_value(tree, lhs.to_long() ^ rhs.to_long());
    } else if (op == logical_and) {
      return apply<std::logical_and>(tree, lhs, rhs);
    } else if (op == logical_or) {
      return apply<std::logical_or>(tree, lhs, rhs);
    }
  } else if (op >= less_than && op < last_invalid) {
    // Try many LHS values until TRUE
    if (*tree == field_any) {
      tree++;
      uint32_t id;
      std::copy_n(tree, sizeof(id), reinterpret_cast<char *>(&id));
      tree += sizeof(id);
      auto rhs = boolev(src, tree);
      tree = rhs.tree;

      FLDOCC32 count = src.count(id);
      for (FLDOCC32 oc = 0; oc < count; oc++) {
        auto lhs = src.read(nullptr, id, oc);
        auto ret = boolev_cmp(tree, op, lhs, rhs);
        if (ret.to_long() != 0) {
          return ret;
        }
      }
      return eval_value(tree, 0);
    } else {
      auto lhs = boolev(src, tree);
      tree = lhs.tree;
      auto rhs = boolev(src, tree);
      tree = rhs.tree;

      return boolev_cmp(tree, op, lhs, rhs);
    }
  }
  throw std::runtime_error("Unsupported opcode");
}

int Fboolev32(FBFR32 *fbfr, char *tree) {
  if (fbfr == nullptr) {
    // 22.x does not set Ferror here; 12.x reports FNOTFLD
    if (!fux::compat::is221) {
      FERROR(FNOTFLD, "fbfr is NULL");
    }
    return -1;
  }
  if (tree == nullptr) {
    if (!fux::compat::is221) {
      FERROR(FNOTFLD, "tree is NULL");
    }
    return -1;
  }
  fml_source src(fbfr);
  auto v = boolev(src, tree + 4);
  return v.to_long() != 0;
}

double Ffloatev32(FBFR32 *fbfr, char *tree) {
  if (fbfr == nullptr) {
    if (!fux::compat::is221) {
      FERROR(FNOTFLD, "fbfr is NULL");
    }
    return -1;
  }
  if (tree == nullptr) {
    if (!fux::compat::is221) {
      FERROR(FNOTFLD, "tree is NULL");
    }
    return -1;
  }
  fml_source src(fbfr, false);
  auto v = boolev(src, tree + 4);
  return v.to_double();
}

static char *fvboolco(char *expression, char *viewname, bool flavor16) {
  if (expression == nullptr || viewname == nullptr) {
    expression_error(flavor16, FEINVAL);
    return nullptr;
  }
  auto view = expression_view(viewname, flavor16);
  if (view == nullptr) return nullptr;
  try {
    std::istringstream s(expression);
    expression_parser p(s, [&view](const std::string &tok, int row, int col) {
      auto *m = fux::view::find_member(*view, tok);
      if (m == nullptr || (m->flags & (F_COUNT | F_LENGTH)) != 0) {
        throw unknown_field_name("Unknown field name", row, col,
                                 "member name '" + tok + "'");
      }
      switch (m->type) {
        case FLD_SHORT:
        case FLD_LONG:
        case FLD_FLOAT:
        case FLD_DOUBLE:
        case FLD_CHAR:
        case FLD_STRING:
        case FLD_CARRAY:
          break;
        default:
          throw invalid_field_type("Invalid field type", row, col,
                                   "member name '" + tok + "'");
      }
      return static_cast<uint32_t>(m - view->members.data());
    });
    return p.parse();
  } catch (const unknown_field_name &e) {
    expression_error(flavor16, FBADNAME);
  } catch (const invalid_field_type &e) {
    expression_error(flavor16, FEBADOP);
  } catch (const basic_parser_error &e) {
    expression_error(flavor16, FSYNTAX);
  } catch (...) {
    expression_error(flavor16, FSYNTAX);
  }
  return nullptr;
}

char *Fvboolco32(char *expression, char *viewname) {
  return fvboolco(expression, viewname, false);
}

char *Fvboolco(char *expression, char *viewname) {
  return fvboolco(expression, viewname, true);
}

static int fvboolev(char *cstruct, char *tree, char *viewname, bool flavor16) {
  if (cstruct == nullptr || tree == nullptr) {
    expression_error(flavor16, FEINVAL);
    return -1;
  }
  return fux::fml32::exception_boundary(
      [&]() -> int {
        auto view = expression_view(viewname, flavor16);
        if (view == nullptr) return -1;
        view_source src(cstruct, *view);
        auto v = boolev(src, tree + 4);
        return v.to_long() != 0;
      },
      -1);
}

int Fvboolev32(char *cstruct, char *tree, char *viewname) {
  return fvboolev(cstruct, tree, viewname, false);
}

int Fvboolev(char *cstruct, char *tree, char *viewname) {
  return fvboolev(cstruct, tree, viewname, true);
}

static double fvfloatev(char *cstruct, char *tree, char *viewname,
                        bool flavor16) {
  if (cstruct == nullptr || tree == nullptr) {
    expression_error(flavor16, FEINVAL);
    return -1;
  }
  return fux::fml32::exception_boundary(
      [&]() -> double {
        auto view = expression_view(viewname, flavor16);
        if (view == nullptr) return -1;
        view_source src(cstruct, *view);
        auto v = boolev(src, tree + 4);
        return v.to_double();
      },
      -1);
}

double Fvfloatev32(char *cstruct, char *tree, char *viewname) {
  return fvfloatev(cstruct, tree, viewname, false);
}

double Fvfloatev(char *cstruct, char *tree, char *viewname) {
  return fvfloatev(cstruct, tree, viewname, true);
}
