// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "joltwire.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

#include "wire.h"

namespace fux::jolt {
namespace {

constexpr uint32_t magic = 0x464a5831;

long fixed_size(uint8_t type) {
  switch (type) {
    case byte_value:
    case boolean_value:
      return 1;
    case short_value:
      return 2;
    case int_value:
    case float_value:
      return 4;
    case long_value:
    case double_value:
      return 8;
    case string_value:
    case bytes_value:
    case mbstring_value:
      return -1;
    case message_value:
      return -2;
    default:
      throw std::runtime_error("unknown Jolt value type");
  }
}

std::string trim(std::string value) {
  auto blank = [](unsigned char c) { return std::isspace(c) != 0; };
  value.erase(value.begin(), std::find_if_not(value.begin(), value.end(), blank));
  value.erase(std::find_if_not(value.rbegin(), value.rend(), blank).base(),
              value.end());
  return value;
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

bool enabled(const std::string &value) {
  auto v = lower(trim(value));
  return v == "y" || v == "yes" || v == "true" || v == "1";
}

}  // namespace

std::vector<field> decode_fields(fux::wire::reader &r) {
  uint32_t count;
  if (!r.u32(count) || count > 10000000) {
    throw std::runtime_error("invalid Jolt field count");
  }
  std::vector<field> fields;
  fields.reserve(count);
  for (uint32_t i = 0; i < count; i++) {
    field f;
    if (!r.str(f.name) || !r.u8(f.type) || !r.u32(f.occurrence)) {
      throw std::runtime_error("truncated Jolt field");
    }
    long size = fixed_size(f.type);
    if (size == -2) {
      f.nested = decode_fields(r);
    } else {
      bool ok = size >= 0 ? r.raw(f.data, static_cast<size_t>(size))
                          : r.bytes(f.data);
      if (!ok) {
        throw std::runtime_error("truncated Jolt field value");
      }
    }
    fields.push_back(std::move(f));
  }
  return fields;
}

request decode_request(const std::vector<char> &wire) {
  fux::wire::reader r(wire);
  uint32_t signature;
  request result;
  if (!r.u32(signature) || signature != magic || !r.u16(result.operation) ||
      !r.str(result.service) || !r.str(result.encoding)) {
    throw std::runtime_error("invalid Jolt request header");
  }
  if (result.operation != lookup_operation && result.operation != call_operation) {
    throw std::runtime_error("unknown Jolt operation");
  }
  result.fields = decode_fields(r);
  if (!r.done()) {
    throw std::runtime_error("trailing Jolt request data");
  }
  return result;
}

void encode_fields(fux::wire::writer &w, const std::vector<field> &fields) {
  w.u32(static_cast<uint32_t>(fields.size()));
  for (auto &f : fields) {
    w.str(f.name);
    w.u8(f.type);
    w.u32(f.occurrence);
    if (f.type == message_value) {
      encode_fields(w, f.nested);
    } else if (fixed_size(f.type) >= 0) {
      w.raw(f.data.data(), f.data.size());
    } else {
      w.bytes(f.data.data(), f.data.size());
    }
  }
}

std::vector<char> encode_reply(const reply &reply) {
  std::vector<char> wire;
  fux::wire::writer w(wire);
  w.u32(magic);
  w.u32(reply.error);
  w.u64(reply.application_code);
  w.u32(reply.error_detail);
  encode_fields(w, reply.fields);
  return wire;
}

const parameter *service::find_parameter(const std::string &name) const {
  auto it = parameters.find(name);
  return it == parameters.end() ? nullptr : &it->second;
}

const parameter *service::first_output() const {
  for (auto &entry : parameters) {
    if (entry.second.output()) {
      return &entry.second;
    }
  }
  return nullptr;
}

void repository::load(const std::string &path) {
  std::ifstream in(path);
  if (!in) {
    throw std::runtime_error("cannot open Jolt repository " + path);
  }
  std::map<std::string, service> loaded;
  service *current_service = nullptr;
  parameter *current_parameter = nullptr;
  std::string line;
  size_t lineno = 0;
  while (std::getline(in, line)) {
    lineno++;
    auto text = trim(line);
    auto equal = text.find('=');
    if (equal == std::string::npos) {
      continue;
    }
    auto key = lower(trim(text.substr(0, equal)));
    auto value = trim(text.substr(equal + 1));
    try {
      if (key == "service") {
        if (value.empty()) {
          throw std::runtime_error("empty service name");
        }
        current_service = &loaded[value];
        current_service->name = value;
        current_parameter = nullptr;
      } else if (key == "param") {
        if (current_service == nullptr || value.empty()) {
          throw std::runtime_error("parameter outside a service");
        }
        current_parameter = &current_service->parameters[value];
        current_parameter->name = value;
      } else if (key == "export" && current_service != nullptr) {
        current_service->exported = enabled(value);
      } else if ((key == "inbuf" || key == "outbuf") && current_service != nullptr) {
        auto &target = key == "inbuf" ? current_service->input_buffer
                                      : current_service->output_buffer;
        target = value;
      } else if (key == "type" && current_parameter != nullptr) {
        current_parameter->type = lower(value);
      } else if (key == "access" && current_parameter != nullptr) {
        current_parameter->access = lower(value);
        if (current_parameter->access != "in" &&
            current_parameter->access != "out" &&
            current_parameter->access != "inout" &&
            current_parameter->access != "noaccess") {
          throw std::runtime_error("invalid parameter access");
        }
      } else if (key == "count" && current_parameter != nullptr) {
        current_parameter->count = std::stol(value);
      }
    } catch (const std::exception &e) {
      throw std::runtime_error(path + ":" + std::to_string(lineno) + ": " + e.what());
    }
  }
  services_ = std::move(loaded);
}

const service *repository::find(const std::string &name) const {
  auto it = services_.find(name);
  if (it == services_.end() || !it->second.exported) {
    return nullptr;
  }
  return &it->second;
}

}  // namespace fux::jolt
