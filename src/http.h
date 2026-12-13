#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// HTTP/1.1 wire codec for the REST gateway (src/http.cpp). Strict
// subset: Content-Length and chunked bodies, keep-alive, no gzip, no
// Expect handling. Parsers are incremental: feed() bytes from the
// socket, next() reports a complete message when one is assembled.

namespace fux::http {

struct HeaderSet {
  std::vector<std::pair<std::string, std::string>> items;

  const std::string *get(const std::string &name) const;
  void set(const std::string &name, const std::string &value);
  void add(const std::string &name, const std::string &value);
};

struct Request {
  std::string method;
  std::string target;
  HeaderSet headers;
  std::string body;
};

struct Response {
  int status = 0;
  std::string reason;
  HeaderSet headers;
  std::string body;
};

// Splits "/path?query" into path and query. The query has no leading '?'.
std::pair<std::string, std::string> split_target(const std::string &target);

// Percent-decoding; '+' becomes a space when plus_as_space.
std::string url_decode(const std::string &in, bool plus_as_space);

// Parses a query string into ordered pairs; keys may repeat.
std::vector<std::pair<std::string, std::string>> parse_query(
    const std::string &query);

std::string encode_request(const Request &r);
std::string encode_response(const Response &r);

const char *reason_phrase(int status);

namespace detail {

// Incremental chunked-body decoder. run() advances pos only over
// complete segments, so an unfinished attempt is retried after more
// feed() bytes arrive.
struct ChunkedDecoder {
  enum State { kSize, kData, kDataCrlf, kTrailers } state = kSize;
  size_t left = 0;
  std::string body;

  void reset();
  // 1 complete, 0 need more data, -1 error (err filled)
  int run(const std::string &buf, size_t &pos, size_t max_body,
          std::string &err);
};

}  // namespace detail

class RequestParser {
 public:
  explicit RequestParser(size_t max_body = 16 * 1024 * 1024)
      : max_body_(max_body) {}

  void feed(const char *data, size_t n);
  // true once a full request is assembled; consumes it from the buffer
  bool next(Request &out);
  bool failed() const { return failed_; }
  const std::string &error() const { return err_; }

 private:
  enum State { kHead, kFixed, kChunked };

  std::string buf_;
  size_t max_body_;
  State state_ = kHead;
  Request partial_;  // head parsed, body still arriving
  detail::ChunkedDecoder dec_;
  size_t body_begin_ = 0;  // body start inside buf_
  size_t body_left_ = 0;   // kFixed remaining bytes
  bool failed_ = false;
  std::string err_;

  bool fail(const std::string &msg);
};

class ResponseParser {
 public:
  explicit ResponseParser(size_t max_body = 16 * 1024 * 1024)
      : max_body_(max_body) {}

  void feed(const char *data, size_t n);
  // signals the peer closed the connection (body-until-close framing)
  void eof();
  bool next(Response &out);
  bool failed() const { return failed_; }
  const std::string &error() const { return err_; }

 private:
  enum State { kHead, kFixed, kChunked, kUntilClose };

  std::string buf_;
  size_t max_body_;
  State state_ = kHead;
  Response partial_;  // head parsed, body still arriving
  detail::ChunkedDecoder dec_;
  size_t body_begin_ = 0;
  size_t body_left_ = 0;
  bool eof_ = false;
  bool failed_ = false;
  std::string err_;

  bool fail(const std::string &msg);
};

}  // namespace fux::http
