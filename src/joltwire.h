#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fux::jolt {

constexpr uint16_t lookup_operation = 0;
constexpr uint16_t call_operation = 1;

enum value_type : uint8_t {
  byte_value = 1,
  short_value = 2,
  int_value = 3,
  long_value = 4,
  float_value = 5,
  double_value = 6,
  boolean_value = 7,
  string_value = 8,
  bytes_value = 9,
  mbstring_value = 10,
  message_value = 11,
};

struct field {
  std::string name;
  uint8_t type = 0;
  uint32_t occurrence = 0;
  std::vector<char> data;
  std::vector<field> nested;
};

struct request {
  uint16_t operation = 0;
  std::string service;
  std::string encoding;
  std::vector<field> fields;
};

struct reply {
  uint32_t error = 0;
  uint64_t application_code = 0;
  uint32_t error_detail = 0;
  std::vector<field> fields;
};

request decode_request(const std::vector<char> &wire);
std::vector<char> encode_reply(const reply &reply);

struct parameter {
  std::string name;
  std::string type;
  std::string access = "inout";
  long count = 1;

  bool input() const { return access == "in" || access == "inout"; }
  bool output() const { return access == "out" || access == "inout"; }
};

struct service {
  std::string name;
  bool exported = false;
  std::string input_buffer = "FML32";
  std::string output_buffer = "FML32";
  std::map<std::string, parameter> parameters;

  const parameter *find_parameter(const std::string &name) const;
  const parameter *first_output() const;
};

class repository {
 public:
  void load(const std::string &path);
  const service *find(const std::string &name) const;

 private:
  std::map<std::string, service> services_;
};

}  // namespace fux::jolt
