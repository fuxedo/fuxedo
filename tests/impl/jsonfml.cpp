// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "test-runner.h"

#include <cstring>
#include <string>

#include <fml32.h>

#include "../../src/json.h"
#include "../../src/jsonfml.h"

using fux::json::Value;

static Value jobj(const std::string &in) {
  Value v;
  REQUIRE(fux::json::parse(in, v));
  return v;
}

TEST_CASE("jsonfml builds all scalar field types", "[jsonfml]") {
  FBFR32 *f = fux::jsonfml::to_fml32(jobj(
      "{\"fld_long\": 42, \"fld_short\": 7, \"fld_double\": 2.5, "
      "\"fld_float\": 1.25, \"fld_string\": \"hi\", \"fld_char\": \"A\"}"));
  REQUIRE(f != nullptr);

  long l = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("fld_long")), 0,
                 reinterpret_cast<char *>(&l), nullptr) != -1);
  CHECK(l == 42);

  short s = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("fld_short")), 0,
                 reinterpret_cast<char *>(&s), nullptr) != -1);
  CHECK(s == 7);

  double d = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("fld_double")), 0,
                 reinterpret_cast<char *>(&d), nullptr) != -1);
  CHECK(d == 2.5);

  float fl = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("fld_float")), 0,
                 reinterpret_cast<char *>(&fl), nullptr) != -1);
  CHECK(fl == 1.25f);

  char *str = Ffind32(f, Fldid32(const_cast<char *>("fld_string")), 0, nullptr);
  REQUIRE(str != nullptr);
  CHECK(std::string(str) == "hi");

  char c = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("fld_char")), 0, &c,
                 nullptr) != -1);
  CHECK(c == 'A');

  Ffree32(f);
}

TEST_CASE("jsonfml coerces values to the declared field type",
          "[jsonfml]") {
  FBFR32 *f = fux::jsonfml::to_fml32(
      jobj("{\"fld_long\": \"42\", \"fld_string\": 7, \"AGE\": 2.9}"));
  REQUIRE(f != nullptr);

  long l = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("fld_long")), 0,
                 reinterpret_cast<char *>(&l), nullptr) != -1);
  CHECK(l == 42);

  char *str = Ffind32(f, Fldid32(const_cast<char *>("fld_string")), 0, nullptr);
  REQUIRE(str != nullptr);
  CHECK(std::string(str) == "7");

  // numeric fields take the truncated value of a JSON double
  short s = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("AGE")), 0,
                 reinterpret_cast<char *>(&s), nullptr) != -1);
  CHECK(s == 2);

  Ffree32(f);

  std::string err;
  CHECK(fux::jsonfml::to_fml32(jobj("{\"fld_long\": \"4x\"}"), &err) ==
        nullptr);
  CHECK(err.find("fld_long") != std::string::npos);

  CHECK(fux::jsonfml::to_fml32(
            jobj("{\"fld_long\": \"99999999999999999999\"}"), &err) ==
        nullptr);
  CHECK(err.find("fld_long") != std::string::npos);
}

TEST_CASE("jsonfml omits null and maps booleans", "[jsonfml]") {
  FBFR32 *f = fux::jsonfml::to_fml32(
      jobj("{\"fld_string\": true, \"NAME\": false, \"DEPT\": null, "
           "\"AGE\": true}"));
  REQUIRE(f != nullptr);

  char *str = Ffind32(f, Fldid32(const_cast<char *>("fld_string")), 0, nullptr);
  REQUIRE(str != nullptr);
  CHECK(std::string(str) == "Y");

  str = Ffind32(f, Fldid32(const_cast<char *>("NAME")), 0, nullptr);
  REQUIRE(str != nullptr);
  CHECK(std::string(str) == "N");

  CHECK(Ffind32(f, Fldid32(const_cast<char *>("DEPT")), 0, nullptr) ==
        nullptr);

  short s = 0;
  REQUIRE(Fget32(f, Fldid32(const_cast<char *>("AGE")), 0,
                 reinterpret_cast<char *>(&s), nullptr) != -1);
  CHECK(s == 1);

  Ffree32(f);
}

TEST_CASE("jsonfml arrays become repeated occurrences", "[jsonfml]") {
  FBFR32 *f =
      fux::jsonfml::to_fml32(jobj("{\"NAME\": [\"a\", \"b\", \"c\"]}"));
  REQUIRE(f != nullptr);
  FLDID32 name = Fldid32(const_cast<char *>("NAME"));
  REQUIRE(Foccur32(f, name) == 3);
  CHECK(std::string(Ffind32(f, name, 0, nullptr)) == "a");
  CHECK(std::string(Ffind32(f, name, 1, nullptr)) == "b");
  CHECK(std::string(Ffind32(f, name, 2, nullptr)) == "c");
  Ffree32(f);
}

TEST_CASE("jsonfml nested objects become embedded FML32", "[jsonfml]") {
  FBFR32 *f = fux::jsonfml::to_fml32(
      jobj("{\"ARGS\": {\"DEPT\": 5, \"NAME\": \"x\"}, "
           "\"FFML32\": {\"ARGS\": {\"DEPT\": 1}}}"));
  REQUIRE(f != nullptr);

  FLDID32 args = Fldid32(const_cast<char *>("ARGS"));
  FLDLEN32 len = 0;
  auto sub = reinterpret_cast<FBFR32 *>(
      Ffind32(f, args, 0, &len));
  REQUIRE(sub != nullptr);

  long dept = 0;
  REQUIRE(Fget32(sub, Fldid32(const_cast<char *>("DEPT")), 0,
                 reinterpret_cast<char *>(&dept), nullptr) != -1);
  CHECK(dept == 5);
  CHECK(std::string(Ffind32(sub, Fldid32(const_cast<char *>("NAME")), 0,
                            nullptr)) == "x");

  // one more level down
  FLDID32 ffml32 = Fldid32(const_cast<char *>("FFML32"));
  auto sub2 =
      reinterpret_cast<FBFR32 *>(Ffind32(f, ffml32, 0, &len));
  REQUIRE(sub2 != nullptr);
  auto sub3 = reinterpret_cast<FBFR32 *>(Ffind32(sub2, args, 0, &len));
  REQUIRE(sub3 != nullptr);
  REQUIRE(Fget32(sub3, Fldid32(const_cast<char *>("DEPT")), 0,
                 reinterpret_cast<char *>(&dept), nullptr) != -1);
  CHECK(dept == 1);

  Ffree32(f);
}

TEST_CASE("jsonfml rejects unknown fields and non-object input",
          "[jsonfml]") {
  std::string err;
  CHECK(fux::jsonfml::to_fml32(jobj("{\"nosuchfield\": 1}"), &err) ==
        nullptr);
  CHECK(err.find("nosuchfield") != std::string::npos);

  CHECK(fux::jsonfml::to_fml32(jobj("[1, 2]"), &err) == nullptr);
  CHECK(err.find("object") != std::string::npos);
}

TEST_CASE("jsonfml serializes scalars and groups occurrences", "[jsonfml]") {
  FBFR32 *f = Falloc32(16, 256);
  long one = 1;
  Fadd32(f, Fldid32(const_cast<char *>("fld_long")),
         reinterpret_cast<char *>(&one), 0);
  Fadd32(f, Fldid32(const_cast<char *>("NAME")), const_cast<char *>("a"), 0);
  Fadd32(f, Fldid32(const_cast<char *>("NAME")), const_cast<char *>("b"), 0);

  Value v = fux::jsonfml::to_json(f);
  CHECK(fux::json::dump(v) ==
        "{\"fld_long\":1,\"NAME\":[\"a\",\"b\"]}");
  Ffree32(f);
}

TEST_CASE("jsonfml serializes nested buffers and carray as base64",
          "[jsonfml]") {
  FBFR32 *sub = Falloc32(16, 128);
  long dept = 5;
  Fadd32(sub, Fldid32(const_cast<char *>("DEPT")),
         reinterpret_cast<char *>(&dept), 0);

  FBFR32 *f = Falloc32(16, 256);
  Fadd32(f, Fldid32(const_cast<char *>("ARGS")),
         reinterpret_cast<char *>(sub), 0);
  char bin[] = {static_cast<char>(1), static_cast<char>(2)};
  Fadd32(f, Fldid32(const_cast<char *>("EMPID")), bin, sizeof(bin));
  Ffree32(sub);

  Value v = fux::jsonfml::to_json(f);
  const Value *args = v.get("ARGS");
  REQUIRE(args != nullptr);
  CHECK(fux::json::dump(*args) == "{\"DEPT\":5}");
  const Value *empid = v.get("EMPID");
  REQUIRE(empid != nullptr);
  CHECK(empid->str == "AQI=");
  Ffree32(f);
}

TEST_CASE("jsonfml round trips a document", "[jsonfml]") {
  std::string in =
      "{\"fld_long\":42,\"fld_double\":2.5,\"NAME\":[\"a\",\"b\"],"
      "\"ARGS\":{\"DEPT\":5,\"fld_string\":\"y\"}}";
  FBFR32 *f = fux::jsonfml::to_fml32(jobj(in));
  REQUIRE(f != nullptr);
  CHECK(fux::json::dump(fux::jsonfml::to_json(f)) == in);
  Ffree32(f);
}
