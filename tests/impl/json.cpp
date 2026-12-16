// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "test-runner.h"

#include <cstring>
#include <string>

#include "../../src/json.h"

using fux::json::Value;

static Value parsed(const std::string &in) {
  Value v;
  std::string err;
  size_t off = 0;
  INFO("input: " << in);
  REQUIRE(fux::json::parse(in, v, &err, &off));
  return v;
}

TEST_CASE("json parses scalar values with typed numbers", "[json]") {
  Value v = parsed("null");
  CHECK(v.type == Value::Null);

  v = parsed("true");
  CHECK(v.type == Value::Bool);
  CHECK(v.boolean);

  v = parsed("false");
  CHECK(v.type == Value::Bool);
  CHECK(!v.boolean);

  v = parsed("42");
  CHECK(v.type == Value::Long);
  CHECK(v.number == 42);

  v = parsed("-7");
  CHECK(v.type == Value::Long);
  CHECK(v.number == -7);

  v = parsed("3.5");
  CHECK(v.type == Value::Double);
  CHECK(v.real == 3.5);

  v = parsed("1e3");
  CHECK(v.type == Value::Double);
  CHECK(v.real == 1000.0);

  v = parsed("\"hello\"");
  CHECK(v.type == Value::String);
  CHECK(v.str == "hello");
}

TEST_CASE("json strings decode escapes and surrogate pairs", "[json]") {
  Value v = parsed("\"a\\\"b\\\\c\\/d\\b\\f\\n\\r\\t\"");
  CHECK(v.str == "a\"b\\c/d\b\f\n\r\t");

  v = parsed("\"\\u0041\\u00e9\"");
  CHECK(v.str == "A\xc3\xa9");

  // U+1F4A9 as a surrogate pair
  v = parsed("\"\\ud83d\\udca9\"");
  CHECK(v.str == "\xf0\x9f\x92\xa9");
}

TEST_CASE("json dump escapes strings and keeps non-ascii verbatim",
          "[json]") {
  Value v = Value::make_string(std::string("a\"b\\c\x01\n", 7) +
                               std::string("\xc3\xa9", 2));
  CHECK(fux::json::dump(v) == "\"a\\\"b\\\\c\\u0001\\n\xc3\xa9\"");
}

TEST_CASE("json preserves object order and nests", "[json]") {
  Value v = parsed("{\"b\":1,\"a\":[1,2,{\"c\":null}]}");
  REQUIRE(v.type == Value::Object);
  REQUIRE(v.object.size() == 2);
  CHECK(v.object[0].first == "b");
  CHECK(v.object[1].first == "a");

  const Value *a = v.get("a");
  REQUIRE(a != nullptr);
  REQUIRE(a->type == Value::Array);
  REQUIRE(a->array.size() == 3);
  CHECK(a->array[0].number == 1);
  REQUIRE(a->array[2].type == Value::Object);
  CHECK(a->array[2].object[0].first == "c");
  CHECK(v.get("missing") == nullptr);
}

TEST_CASE("json round trips through dump and parse", "[json]") {
  std::string in =
      "{\"svc\":\"DEPOSIT\",\"amt\":100.25,\"acct\":12345,\"ok\":true,"
      "\"tags\":[\"x\",\"y\"],\"nested\":{\"f\":null}}";
  Value v = parsed(in);
  Value again = parsed(fux::json::dump(v));
  CHECK(fux::json::dump(again) == fux::json::dump(v));
}

TEST_CASE("json numbers keep precision through the round trip", "[json]") {
  for (const char *num : {"0.1", "3.141592653589793", "1e300", "-2.5e-9",
                          "0", "-0"}) {
    Value v = parsed(num);
    Value again = parsed(fux::json::dump(v));
    CHECK(again.type == v.type);
    if (v.type == Value::Double) {
      CHECK(again.real == v.real);
    } else {
      CHECK(again.number == v.number);
    }
  }

  Value v = parsed("9223372036854775807");
  CHECK(v.type == Value::Long);

  v = parsed("9223372036854775808");  // LONG_MAX + 1
  CHECK(v.type == Value::Double);
  CHECK(v.real == 9223372036854775808.0);
}

TEST_CASE("json rejects invalid documents", "[json]") {
  const char *bad[] = {"",     "tru",    "01",      "-",      "1.",
                       ".5",   "+1",     "1e",      "\"abc",  "\"\\x\"",
                       "'a'",  "{]",     "[1,]",    "{\"a\":1,}",
                       "\"\\ud800\"", "\"\\udc00\"", "1 2", "[1,2"};
  for (const char *in : bad) {
    Value v;
    std::string err;
    size_t off = 9999;
    INFO("input: " << in);
    CHECK(!fux::json::parse(in, v, &err, &off));
    CHECK(!err.empty());
    CHECK(off <= strlen(in));
  }

  // input validation must not die on deep nesting
  std::string deep(500, '[');
  deep.append(500, ']');
  Value v;
  CHECK(!fux::json::parse(deep, v));

  std::string ok(100, '[');
  ok.append(100, ']');
  CHECK(fux::json::parse(ok, v));
}

TEST_CASE("json dump pretty printing indents", "[json]") {
  Value v = parsed("{\"a\":[1,2]}");
  CHECK(fux::json::dump(v, 2) == "{\n  \"a\": [\n    1,\n    2\n  ]\n}");
}
