// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "http.h"

#include <cctype>
#include <cstdlib>

namespace fux::http {

namespace {

constexpr size_t kMaxHead = 64 * 1024;

std::string lower(std::string s) {
  for (auto &c : s) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

// Splits a header block (no trailing CRLFCRLF) into its start line and
// fields. Returns false when any line is malformed.
bool parse_head(const std::string &head, std::string &start,
                HeaderSet &headers, std::string &err) {
  size_t eol = head.find("\r\n");
  start = eol == std::string::npos ? head : head.substr(0, eol);
  if (start.empty()) {
    err = "empty start line";
    return false;
  }
  size_t pos = eol == std::string::npos ? head.size() : eol + 2;
  while (pos < head.size()) {
    eol = head.find("\r\n", pos);
    auto line =
        head.substr(pos, eol == std::string::npos ? std::string::npos
                                                  : eol - pos);
    pos = eol == std::string::npos ? head.size() : eol + 2;
    auto colon = line.find(':');
    if (colon == std::string::npos || colon == 0) {
      err = "malformed header line";
      return false;
    }
    auto name = line.substr(0, colon);
    if (name.find(' ') != std::string::npos ||
        name.find('\t') != std::string::npos) {
      err = "malformed header name";
      return false;
    }
    auto value = line.substr(colon + 1);
    while (!value.empty() &&
           (value.front() == ' ' || value.front() == '\t')) {
      value.erase(value.begin());
    }
    headers.add(name, value);
  }
  return true;
}

// Parses a strict decimal Content-Length; -1 when absent or invalid.
long content_length(const HeaderSet &headers, bool &present) {
  const std::string *cl = headers.get("content-length");
  present = false;
  if (cl == nullptr) {
    return -1;
  }
  present = true;
  if (cl->empty()) {
    return -1;
  }
  for (char c : *cl) {
    if (!std::isdigit(static_cast<unsigned char>(c))) {
      return -1;
    }
  }
  return strtol(cl->c_str(), nullptr, 10);
}

bool is_chunked(const HeaderSet &headers) {
  const std::string *te = headers.get("transfer-encoding");
  return te != nullptr && lower(*te).find("chunked") != std::string::npos;
}

void encode_head(std::string &out, const std::string &start,
                 const HeaderSet &headers) {
  out += start;
  out += "\r\n";
  for (auto &h : headers.items) {
    out += h.first;
    out += ": ";
    out += h.second;
    out += "\r\n";
  }
  out += "\r\n";
}

}  // namespace

const std::string *HeaderSet::get(const std::string &name) const {
  for (auto &h : items) {
    if (lower(h.first) == lower(name)) {
      return &h.second;
    }
  }
  return nullptr;
}

void HeaderSet::set(const std::string &name, const std::string &value) {
  for (auto it = items.begin(); it != items.end();) {
    if (lower(it->first) == lower(name)) {
      it = items.erase(it);
    } else {
      it++;
    }
  }
  items.emplace_back(name, value);
}

void HeaderSet::add(const std::string &name, const std::string &value) {
  items.emplace_back(name, value);
}

std::pair<std::string, std::string> split_target(const std::string &target) {
  auto q = target.find('?');
  if (q == std::string::npos) {
    return {target, ""};
  }
  return {target.substr(0, q), target.substr(q + 1)};
}

std::string url_decode(const std::string &in, bool plus_as_space) {
  std::string out;
  auto hexval = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < in.size(); i++) {
    if (in[i] == '%' && i + 2 < in.size() && hexval(in[i + 1]) >= 0 &&
        hexval(in[i + 2]) >= 0) {
      out += static_cast<char>((hexval(in[i + 1]) << 4) | hexval(in[i + 2]));
      i += 2;
    } else if (in[i] == '+' && plus_as_space) {
      out += ' ';
    } else {
      out += in[i];
    }
  }
  return out;
}

std::vector<std::pair<std::string, std::string>> parse_query(
    const std::string &query) {
  std::vector<std::pair<std::string, std::string>> out;
  size_t pos = 0;
  while (pos <= query.size()) {
    auto amp = query.find('&', pos);
    auto pair = query.substr(
        pos, amp == std::string::npos ? std::string::npos : amp - pos);
    if (!pair.empty()) {
      auto eq = pair.find('=');
      if (eq == std::string::npos) {
        out.emplace_back(url_decode(pair, true), "");
      } else {
        out.emplace_back(url_decode(pair.substr(0, eq), true),
                         url_decode(pair.substr(eq + 1), true));
      }
    }
    if (amp == std::string::npos) {
      break;
    }
    pos = amp + 1;
  }
  return out;
}

const char *reason_phrase(int status) {
  switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 502: return "Bad Gateway";
    case 503: return "Service Unavailable";
    case 504: return "Gateway Timeout";
    default: return "Status";
  }
}

std::string encode_request(const Request &r) {
  std::string out;
  Request copy = r;
  if (!copy.body.empty() && copy.headers.get("content-length") == nullptr &&
      copy.headers.get("transfer-encoding") == nullptr) {
    copy.headers.set("Content-Length", std::to_string(copy.body.size()));
  }
  encode_head(out, r.method + " " + r.target + " HTTP/1.1", copy.headers);
  out += copy.body;
  return out;
}

std::string encode_response(const Response &r) {
  std::string out;
  Response copy = r;
  // keep-alive replies always carry an explicit length, even empty ones
  if (copy.headers.get("content-length") == nullptr &&
      copy.headers.get("transfer-encoding") == nullptr) {
    copy.headers.set("Content-Length", std::to_string(copy.body.size()));
  }
  std::string reason = r.reason.empty() ? reason_phrase(r.status) : r.reason;
  encode_head(out, "HTTP/1.1 " + std::to_string(r.status) + " " + reason,
              copy.headers);
  out += copy.body;
  return out;
}

namespace detail {

void ChunkedDecoder::reset() {
  state = kSize;
  left = 0;
  body.clear();
}

int ChunkedDecoder::run(const std::string &buf, size_t &pos, size_t max_body,
                        std::string &err) {
  while (true) {
    switch (state) {
      case kSize: {
        auto eol = buf.find("\r\n", pos);
        if (eol == std::string::npos) {
          return 0;
        }
        auto line = buf.substr(pos, eol - pos);
        auto semi = line.find(';');
        auto hex = semi == std::string::npos ? line : line.substr(0, semi);
        if (hex.empty()) {
          err = "empty chunk size";
          return -1;
        }
        for (char c : hex) {
          if (!std::isxdigit(static_cast<unsigned char>(c))) {
            err = "bad chunk size";
            return -1;
          }
        }
        left = strtoull(hex.c_str(), nullptr, 16);
        pos = eol + 2;
        state = left == 0 ? kTrailers : kData;
        break;
      }
      case kData:
        if (buf.size() - pos < left) {
          return 0;
        }
        if (body.size() + left > max_body) {
          err = "body too large";
          return -1;
        }
        body.append(buf, pos, left);
        pos += left;
        state = kDataCrlf;
        break;
      case kDataCrlf:
        if (buf.size() - pos < 2) {
          return 0;
        }
        if (buf[pos] != '\r' || buf[pos + 1] != '\n') {
          err = "bad chunk terminator";
          return -1;
        }
        pos += 2;
        state = kSize;
        break;
      case kTrailers: {
        auto eol = buf.find("\r\n", pos);
        if (eol == std::string::npos) {
          return 0;
        }
        bool last = eol == pos;  // the empty line ends the body
        pos = eol + 2;
        if (last) {
          return 1;
        }
        break;
      }
    }
  }
}

}  // namespace detail

void RequestParser::feed(const char *data, size_t n) { buf_.append(data, n); }

bool RequestParser::fail(const std::string &msg) {
  failed_ = true;
  err_ = msg;
  return false;
}

bool RequestParser::next(Request &out) {
  if (failed_) {
    return false;
  }

  if (state_ == kHead) {
    auto hend = buf_.find("\r\n\r\n");
    if (hend == std::string::npos) {
      if (buf_.size() > kMaxHead) {
        return fail("head too large");
      }
      return false;
    }
    std::string head = buf_.substr(0, hend);

    partial_ = Request();
    std::string start;
    if (!parse_head(head, start, partial_.headers, err_)) {
      return fail(err_);
    }
    // METHOD SP TARGET SP VERSION
    auto sp1 = start.find(' ');
    auto sp2 = sp1 == std::string::npos ? std::string::npos
                                        : start.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos ||
        sp2 == sp1 + 1 ||
        start.find(' ', sp2 + 1) != std::string::npos) {
      return fail("malformed request line");
    }
    partial_.method = start.substr(0, sp1);
    partial_.target = start.substr(sp1 + 1, sp2 - sp1 - 1);
    auto version = start.substr(sp2 + 1);
    if (version != "HTTP/1.1" && version != "HTTP/1.0") {
      return fail("unsupported version");
    }

    bool cl_present = false;
    long cl = content_length(partial_.headers, cl_present);
    if (cl_present && cl < 0) {
      return fail("bad content-length");
    }
    body_begin_ = hend + 4;
    if (is_chunked(partial_.headers)) {
      state_ = kChunked;
      dec_.reset();
    } else if (cl_present && cl > 0) {
      if (static_cast<size_t>(cl) > max_body_) {
        return fail("body too large");
      }
      state_ = kFixed;
      body_left_ = static_cast<size_t>(cl);
    } else {
      // requests without body framing carry no body
      buf_.erase(0, body_begin_);
      state_ = kHead;
      out = std::move(partial_);
      return true;
    }
  }

  if (state_ == kFixed) {
    if (buf_.size() - body_begin_ < body_left_) {
      return false;
    }
    partial_.body.assign(buf_, body_begin_, body_left_);
    buf_.erase(0, body_begin_ + body_left_);
    state_ = kHead;
    out = std::move(partial_);
    return true;
  }

  // kChunked
  size_t pos = body_begin_;
  std::string err;
  int rc = dec_.run(buf_, pos, max_body_, err);
  if (rc == 0) {
    body_begin_ = pos;
    return false;
  }
  if (rc < 0) {
    return fail(err);
  }
  partial_.body = std::move(dec_.body);
  buf_.erase(0, pos);
  state_ = kHead;
  dec_.reset();
  out = std::move(partial_);
  return true;
}

void ResponseParser::feed(const char *data, size_t n) { buf_.append(data, n); }

void ResponseParser::eof() { eof_ = true; }

bool ResponseParser::fail(const std::string &msg) {
  failed_ = true;
  err_ = msg;
  return false;
}

bool ResponseParser::next(Response &out) {
  if (failed_) {
    return false;
  }

  if (state_ == kHead) {
    auto hend = buf_.find("\r\n\r\n");
    if (hend == std::string::npos) {
      if (buf_.size() > kMaxHead) {
        return fail("head too large");
      }
      return false;
    }
    std::string head = buf_.substr(0, hend);

    partial_ = Response();
    std::string start;
    if (!parse_head(head, start, partial_.headers, err_)) {
      return fail(err_);
    }
    // VERSION SP STATUS SP REASON
    auto sp1 = start.find(' ');
    auto sp2 = sp1 == std::string::npos ? std::string::npos
                                        : start.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos ||
        start.compare(0, 5, "HTTP/") != 0) {
      return fail("malformed status line");
    }
    partial_.status = atoi(start.substr(sp1 + 1, sp2 - sp1 - 1).c_str());
    partial_.reason = start.substr(sp2 + 1);
    if (partial_.status < 100 || partial_.status > 999) {
      return fail("bad status code");
    }

    bool no_body = (partial_.status >= 100 && partial_.status < 200) ||
                   partial_.status == 204 || partial_.status == 304;
    bool cl_present = false;
    long cl = content_length(partial_.headers, cl_present);
    body_begin_ = hend + 4;
    if (is_chunked(partial_.headers)) {
      state_ = kChunked;
      dec_.reset();
    } else if (cl_present && cl >= 0) {
      if (static_cast<size_t>(cl) > max_body_) {
        return fail("body too large");
      }
      state_ = kFixed;
      body_left_ = static_cast<size_t>(cl);
    } else if (no_body) {
      buf_.erase(0, body_begin_);
      state_ = kHead;
      out = std::move(partial_);
      return true;
    } else {
      // no framing: the body runs until the peer hangs up
      state_ = kUntilClose;
    }
  }

  if (state_ == kFixed) {
    if (buf_.size() - body_begin_ < body_left_) {
      return false;
    }
    partial_.body.assign(buf_, body_begin_, body_left_);
    buf_.erase(0, body_begin_ + body_left_);
    state_ = kHead;
    out = std::move(partial_);
    return true;
  }

  if (state_ == kChunked) {
    size_t pos = body_begin_;
    std::string err;
    int rc = dec_.run(buf_, pos, max_body_, err);
    if (rc == 0) {
      body_begin_ = pos;
      return false;
    }
    if (rc < 0) {
      return fail(err);
    }
    partial_.body = std::move(dec_.body);
    buf_.erase(0, pos);
    state_ = kHead;
    dec_.reset();
    out = std::move(partial_);
    return true;
  }

  // kUntilClose
  if (!eof_) {
    return false;
  }
  partial_.body.assign(buf_, body_begin_, std::string::npos);
  buf_.clear();
  state_ = kHead;
  out = std::move(partial_);
  return true;
}

}  // namespace fux::http
