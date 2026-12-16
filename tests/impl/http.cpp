// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "test-runner.h"

#include <cstring>
#include <string>

#include "../../src/http.h"

using fux::http::Request;
using fux::http::Response;

TEST_CASE("http parses a request with headers", "[http]") {
  fux::http::RequestParser p;
  const char *wire = "GET /svc?a=1 HTTP/1.1\r\nHost: x\r\nX-Thing:  yes\r\n\r\n";
  p.feed(wire, strlen(wire));
  Request r;
  REQUIRE(p.next(r));
  CHECK(r.method == "GET");
  CHECK(r.target == "/svc?a=1");
  CHECK(r.body.empty());
  REQUIRE(r.headers.get("host") != nullptr);
  CHECK(*r.headers.get("HOST") == "x");
  CHECK(*r.headers.get("x-thing") == "yes");
}

TEST_CASE("http request body waits for content-length bytes", "[http]") {
  std::string wire =
      fux::http::encode_request(
          [] {
            Request r;
            r.method = "POST";
            r.target = "/dep";
            r.body = "{\"amt\":100}";
            return r;
          }());
  fux::http::RequestParser p;
  Request r;
  // byte at a time must not lose or duplicate anything
  for (size_t i = 0; i < wire.size(); i++) {
    CHECK(!p.next(r));
    p.feed(wire.data() + i, 1);
  }
  REQUIRE(p.next(r));
  CHECK(r.method == "POST");
  CHECK(r.body == "{\"amt\":100}");
}

TEST_CASE("http decodes chunked request bodies incrementally", "[http]") {
  fux::http::RequestParser p;
  const char *head = "POST /x HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
  p.feed(head, strlen(head));
  const char *c1 = "5\r\nhello\r\n";
  p.feed(c1, strlen(c1));
  Request r;
  CHECK(!p.next(r));
  const char *c2 = "6\r\n world\r\n0\r\n\r\n";
  p.feed(c2, strlen(c2));
  REQUIRE(p.next(r));
  CHECK(r.body == "hello world");
}

TEST_CASE("http keeps pipelined requests apart", "[http]") {
  std::string wire;
  Request a;
  a.method = "GET";
  a.target = "/one";
  Request b;
  b.method = "GET";
  b.target = "/two";
  wire = fux::http::encode_request(a) + fux::http::encode_request(b);

  fux::http::RequestParser p;
  p.feed(wire.data(), wire.size());
  Request r;
  REQUIRE(p.next(r));
  CHECK(r.target == "/one");
  REQUIRE(p.next(r));
  CHECK(r.target == "/two");
  CHECK(!p.next(r));
}

TEST_CASE("http query parsing decodes and keeps order", "[http]") {
  auto q = fux::http::parse_query("a=1&b=x+y&a=2&flag&c=%7B%7D");
  REQUIRE(q.size() == 5);
  CHECK(q[0] == std::make_pair(std::string("a"), std::string("1")));
  CHECK(q[1] == std::make_pair(std::string("b"), std::string("x y")));
  CHECK(q[2] == std::make_pair(std::string("a"), std::string("2")));
  CHECK(q[3] == std::make_pair(std::string("flag"), std::string("")));
  CHECK(q[4] == std::make_pair(std::string("c"), std::string("{}")));

  CHECK(fux::http::url_decode("%41%4a", false) == "AJ");
  CHECK(fux::http::split_target("/p?q=1").second == "q=1");
  CHECK(fux::http::split_target("/p").first == "/p");
}

TEST_CASE("http response parser handles fixed and chunked bodies",
          "[http]") {
  fux::http::ResponseParser fixed;
  std::string wire = fux::http::encode_response([] {
    Response r;
    r.status = 200;
    r.body = "done";
    return r;
  }());
  fixed.feed(wire.data(), wire.size());
  Response r;
  REQUIRE(fixed.next(r));
  CHECK(r.status == 200);
  CHECK(r.body == "done");
  CHECK(*r.headers.get("content-length") == "4");

  fux::http::ResponseParser chunked;
  const char *head = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
  chunked.feed(head, strlen(head));
  const char *body = "4\r\ndone\r\n0\r\n\r\n";
  chunked.feed(body, strlen(body));
  REQUIRE(chunked.next(r));
  CHECK(r.body == "done");
}

TEST_CASE("http response without framing ends at eof", "[http]") {
  fux::http::ResponseParser p;
  const char *wire = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nrest of it";
  p.feed(wire, strlen(wire));
  Response r;
  CHECK(!p.next(r));
  p.eof();
  REQUIRE(p.next(r));
  CHECK(r.body == "rest of it");
}

TEST_CASE("http rejects malformed wire input", "[http]") {
  fux::http::RequestParser p;
  const char *bad_version = "GET / HTTP/9.9\r\n\r\n";
  p.feed(bad_version, strlen(bad_version));
  Request r;
  CHECK(!p.next(r));
  CHECK(p.failed());

  fux::http::RequestParser q;
  const char *bad_cl = "GET / HTTP/1.1\r\ncontent-length: 5x\r\n\r\n";
  q.feed(bad_cl, strlen(bad_cl));
  CHECK(!q.next(r));
  CHECK(q.failed());

  fux::http::ResponseParser s;
  const char *bad_status = "HTTP/1.1 abc OK\r\n\r\n";
  s.feed(bad_status, strlen(bad_status));
  Response resp;
  CHECK(!s.next(resp));
  CHECK(s.failed());
}

TEST_CASE("http head size limit trips", "[http]") {
  fux::http::RequestParser p;
  std::string big = "GET / HTTP/1.1\r\nX: " + std::string(128 * 1024, 'a');
  p.feed(big.data(), big.size());
  Request r;
  CHECK(!p.next(r));
  CHECK(p.failed());
  CHECK(p.error() == "head too large");
}
