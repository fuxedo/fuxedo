#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <fml32.h>

#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Minimal well-formed-XML reader plus the XML <-> FML32 conversion
// behind tpxmltofml32()/tpfml32toxml() and the *SERVICES BUFTYPECONV=
// XML2FML32 boundary conversion. The parser keeps element attributes;
// the FML32 conversion deliberately ignores them (pinned against the
// platform: attributes never become fields).

namespace fux::xml {

struct element {
  std::string name;
  std::string text;  // concatenated character data
  std::vector<std::pair<std::string, std::string>> attrs;
  std::vector<element> children;

  // attribute lookup by name, nullptr when absent
  const std::string *attr(const std::string &name) const;
};

// The grammar needs 2-4 character lookahead, which a streambuf cannot
// rewind, so the reader works over an in-memory string in the same
// combinator style as basic_parser.
struct parser {
  explicit parser(std::string in) : in_(std::move(in)) {}

  element parse_document() {
    skip_misc();
    element root = parse_element();
    skip_misc();
    if (!eof()) {
      throw std::runtime_error("trailing content");
    }
    return root;
  }

  bool eof() const { return pos_ >= in_.size(); }
  int sym() const { return eof() ? -1 : static_cast<unsigned char>(in_[pos_]); }

  bool accept(int ch) {
    if (sym() == ch) {
      ++pos_;
      return true;
    }
    return false;
  }

  bool seq(const char *lit) {  // expect and consume, throw on mismatch
    for (const char *p = lit; *p != '\0'; ++p) {
      if (!accept(static_cast<unsigned char>(*p))) {
        throw std::runtime_error(std::string("expected ") + lit);
      }
    }
    return true;
  }

  bool blank() {
    bool any = false;
    while (!eof() && (sym() == ' ' || sym() == '\t' || sym() == '\n' ||
                      sym() == '\r')) {
      ++pos_;
      any = true;
    }
    return any;
  }

  bool name(std::string *out) {
    if (eof() || !(isalpha(sym()) || sym() == '_' || sym() == ':')) {
      return false;
    }
    while (!eof() &&
           (isalnum(sym()) || sym() == '_' || sym() == '-' || sym() == ':' ||
            sym() == '.')) {
      *out += static_cast<char>(sym());
      ++pos_;
    }
    return true;
  }

  void scan_until(const char *lit) {
    size_t found = in_.find(lit, pos_);
    if (found == std::string::npos) {
      throw std::runtime_error(std::string("unterminated ") + lit);
    }
    pos_ = found + strlen(lit);
  }

  void skip_misc() {
    while (true) {
      blank();
      if (eof() || sym() != '<') {
        return;
      }
      if (in_.compare(pos_, 4, "<!--") == 0) {
        pos_ += 4;
        scan_until("-->");
      } else if (in_.compare(pos_, 2, "<?") == 0) {
        pos_ += 2;
        scan_until("?>");
      } else if (in_.compare(pos_, 2, "<!") == 0) {
        pos_ += 2;
        scan_until(">");
      } else {
        return;
      }
    }
  }

  element parse_element() {
    seq("<");
    element e;
    if (!name(&e.name)) {
      throw std::runtime_error("element name expected");
    }
    while (true) {
      blank();
      if (accept('/')) {
        seq(">");
        return e;
      }
      if (accept('>')) {
        break;
      }
      std::string attr;
      if (!name(&attr)) {
        throw std::runtime_error("attribute expected");
      }
      std::string value;
      blank();
      if (accept('=')) {
        blank();
        if (accept('"')) {
          size_t end = in_.find('"', pos_);
          if (end == std::string::npos) {
            throw std::runtime_error("unterminated attribute");
          }
          value = in_.substr(pos_, end - pos_);
          pos_ = end + 1;
        } else if (accept('\'')) {
          size_t end = in_.find('\'', pos_);
          if (end == std::string::npos) {
            throw std::runtime_error("unterminated attribute");
          }
          value = in_.substr(pos_, end - pos_);
          pos_ = end + 1;
        } else {
          throw std::runtime_error("attribute value expected");
        }
      }
      e.attrs.emplace_back(std::move(attr), std::move(value));
    }
    while (true) {
      if (eof()) {
        throw std::runtime_error("unterminated element " + e.name);
      }
      if (sym() == '<') {
        if (in_.compare(pos_, 4, "<!--") == 0 ||
            in_.compare(pos_, 2, "<?") == 0 ||
            (in_.compare(pos_, 2, "<!") == 0 &&
             in_.compare(pos_, 4, "<!--") != 0)) {
          skip_misc();
        } else if (in_.compare(pos_, 2, "</") == 0) {
          pos_ += 2;
          std::string close;
          if (!name(&close) || close != e.name) {
            throw std::runtime_error("mismatched close tag for " + e.name);
          }
          blank();
          seq(">");
          return e;
        } else {
          e.children.push_back(parse_element());
        }
      } else {
        e.text += static_cast<char>(sym());
        ++pos_;
      }
    }
  }

 private:
  std::string in_;
  size_t pos_ = 0;
};

inline const std::string *element::attr(const std::string &name) const {
  for (auto &a : attrs) {
    if (a.first == name) {
      return &a.second;
    }
  }
  return nullptr;
}

// Parses xmlbuf and rebuilds fmlbuf as FML32 fields. Returns 0 or -1
// with Ferror32 set.
int xml_to_fml32(char *xmlbuf, FBFR32 *fmlbuf, FBFR32 **out);

// Serializes fmlbuf into xmlbuf, at most maxlen bytes including the
// terminator. Returns 0 or -1 with Ferror32 set.
int fml32_to_xml(FBFR32 *fmlbuf, char *xmlbuf, long maxlen);

}  // namespace fux::xml
