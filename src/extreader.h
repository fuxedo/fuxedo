#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <memory>

#include <fml32.h>
#include "basic_parser.h"
#include "fux.h"

class extreader : public basic_parser {
 public:
  // thrown for a field name the tables do not know; the caller maps it
  // to FBADNAME like the platform does. Out-of-line destructor: key
  // function, one typeinfo emission (see basic_parser_error).
  struct unknown_field {
    virtual ~unknown_field();
  };
  extreader(std::istream &f) : basic_parser(f) {}
  extreader(FILE *f) : basic_parser(f) {}

  bool parse() {
    if (deferred_) {
      deferred_ = false;
      next();
    }
    if (eof()) {
      return false;
    }
    // the top-level blank line terminates the buffer and is NOT read
    // past: with a live pipe the read after it would block, and the
    // next Fextread32 on the same stream picks up right after it
    while (sym_ != EOF && sym_ != '\n') {
      parse_field(buf, 0, "");
    }
    if (sym_ == EOF) {
      throw basic_parser_error("incomplete input", row_, col_,
                               "expected blank line before end of input");
    }
    deferred_ = true;
    return true;
  }
  FBFR32 *get() { return buf.get(); }

  // ud tool protocol: field lines accumulate into fml, a line with just
  // "n" starts a new buffer, a blank line sends the current buffer and
  // returns true. At EOF the pending buffer is dropped.
  bool parse_ud(fux::fml32ptr &fml) {
    if (deferred_) {
      // a previous buffer ended at a blank line that was consumed
      // without reading ahead; read the next character now
      deferred_ = false;
      next();
    }
    while (sym_ != EOF) {
      if (sym_ == '\n') {
        // send: the blank line is consumed but the read-ahead is
        // deferred, so a held-open pipe does not block the completed
        // buffer and the next parse_ud resumes after the blank
        deferred_ = true;
        return true;
      }
      if (sym_ == 'n') {
        std::string tok;
        accept([](int c) { return c != '\t' && c != '\n' && c != EOF; }, &tok);
        if (tok == "n" && (sym_ == '\n' || sym_ == EOF)) {
          accept('\n');
          Finit32(fml.ptr(), Fsizeof32(fml.ptr()));
          continue;
        }
        parse_field(fml, 0, tok);
        continue;
      }
      parse_field(fml, 0, "");
    }
    return false;
  }

 private:
  bool deferred_ = false;
  fux::fml32ptr buf;
  fux::fml32ptr parse_buf(int indent) {
    auto fml = fux::fml32ptr();
    while (parse_line(fml, indent))
      ;
    return fml;
  }

  bool parse_line(fux::fml32ptr &fml, int indent) {
    if (sym_ == EOF) {
      throw basic_parser_error("incomplete input", row_, col_,
                               "expected blank line before end of input");
    }
    if (sym_ == '\n') {
      // empty line terminates this (nested) buffer; consume it, the
      // outer level continues with what follows
      next();
      return false;
    }
    return parse_field(fml, indent, "");
  }

  bool parse_field(fux::fml32ptr &fml, int indent,
                   const std::string &first_token) {
    for (int i = 0; i < indent; i++) {
      if (!accept('\t')) {
        throw basic_parser_error(
            "incomplete input", row_, col_,
            "expected tab, found '" + std::string(1, sym_) + "'");
      }
    }

    std::string f, fname, fvalue;

    if (!first_token.empty()) {
      fname = first_token;
    } else {
      flag(&f);
      if (!field_name(&fname)) {
        throw basic_parser_error(
            "field name not found", row_, col_,
            "expected field name, found '" + std::string(1, sym_) + "'");
      }
    }
    if (!accept('\t')) {
      throw basic_parser_error(
          "incomplete input", row_, col_,
          "expected tab, found '" + std::string(1, sym_) + "'");
    }

    value(&fvalue);

    if (!accept('\n')) {
      throw basic_parser_error(
          "incomplete input", row_, col_,
          "expected newline '\\n', found '" + std::string(1, sym_) + "'");
    }

    auto fieldid = Fldid32(const_cast<char *>(fname.c_str()));
    if (fieldid == BADFLDID) {
      throw unknown_field();
    }

    if (Fldtype32(fieldid) == FLD_FML32) {
      auto nested = parse_buf(indent + 1);
      fml.mutate([&](FBFR32 *fbfr) {
        return Fadd32(fbfr, fieldid, reinterpret_cast<char *>(nested.get()), 0);
      });
    } else {
      fml.mutate([&](FBFR32 *fbfr) {
        return CFadd32(fbfr, fieldid, const_cast<char *>(fvalue.c_str()), 0,
                       FLD_STRING);
      });
    }

    return true;
  }

  bool flag(std::string *s = nullptr) {
    if (accept([](int c) { return strchr("+-=", c) != nullptr; }, s)) {
      return true;
    }
    return false;
  }

  bool value(std::string *s = nullptr) {
    while (true) {
      if (accept('\\')) {
        hex(s);
      } else if (accept([](int c) { return c != '\n'; }, s)) {
      } else {
        break;
      }
    }
    // No value is fine as well
    return true;
  }
};
