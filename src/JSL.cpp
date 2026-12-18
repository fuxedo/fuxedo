// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "fuxstr.h"
#include <arpa/inet.h>
#include <atmi.h>
#include <fml32.h>
#include <userlog.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "joltwire.h"
#include "servermain.h"
#include "jsl.h"

namespace {

fux::jolt::repository definitions;

uint16_t be16(const std::vector<char> &data) {
  if (data.size() != 2) throw std::runtime_error("invalid 16-bit value");
  uint16_t value;
  std::memcpy(&value, data.data(), 2);
  return ntohs(value);
}

uint32_t be32(const std::vector<char> &data) {
  if (data.size() != 4) throw std::runtime_error("invalid 32-bit value");
  uint32_t value;
  std::memcpy(&value, data.data(), 4);
  return ntohl(value);
}

uint64_t be64(const std::vector<char> &data) {
  if (data.size() != 8) throw std::runtime_error("invalid 64-bit value");
  uint64_t high = be32(std::vector<char>(data.begin(), data.begin() + 4));
  uint64_t low = be32(std::vector<char>(data.begin() + 4, data.end()));
  return (high << 32) | low;
}

std::string text(const fux::jolt::field &field) {
  return std::string(field.data.begin(), field.data.end());
}

long long integer(const fux::jolt::field &field) {
  switch (field.type) {
    case fux::jolt::byte_value:
      if (field.data.size() != 1) break;
      return static_cast<int8_t>(field.data[0]);
    case fux::jolt::short_value:
      return static_cast<int16_t>(be16(field.data));
    case fux::jolt::int_value:
      return static_cast<int32_t>(be32(field.data));
    case fux::jolt::long_value:
      return static_cast<int64_t>(be64(field.data));
    case fux::jolt::boolean_value:
      if (field.data.size() != 1) break;
      return field.data[0] != 0;
    case fux::jolt::string_value:
    case fux::jolt::mbstring_value:
      return std::stoll(text(field));
    default:
      break;
  }
  throw std::runtime_error("field " + field.name + " is not an integer");
}

double floating(const fux::jolt::field &field) {
  if (field.type == fux::jolt::float_value) {
    uint32_t bits = be32(field.data);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  }
  if (field.type == fux::jolt::double_value) {
    uint64_t bits = be64(field.data);
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  }
  if (field.type == fux::jolt::string_value ||
      field.type == fux::jolt::mbstring_value) {
    return std::stod(text(field));
  }
  return static_cast<double>(integer(field));
}

std::string string_value(const fux::jolt::field &field) {
  if (field.type == fux::jolt::string_value ||
      field.type == fux::jolt::mbstring_value ||
      field.type == fux::jolt::bytes_value) {
    return text(field);
  }
  if (field.type == fux::jolt::float_value ||
      field.type == fux::jolt::double_value) {
    return std::to_string(floating(field));
  }
  if (field.type == fux::jolt::boolean_value) {
    return integer(field) != 0 ? "true" : "false";
  }
  return std::to_string(integer(field));
}

void add_fml(char **buffer, long *capacity, FLDID32 id, char *value,
             FLDLEN32 length) {
  while (Fadd32(reinterpret_cast<FBFR32 *>(*buffer), id, value, length) == -1) {
    if (Ferror32 != FNOSPACE) {
      throw std::runtime_error("cannot add field to FML32 buffer");
    }
    *capacity *= 2;
    *buffer = tprealloc(*buffer, *capacity);
    if (*buffer == nullptr) {
      throw std::runtime_error("cannot grow FML32 buffer");
    }
  }
}

void add_nested(char **buffer, long *capacity, const fux::jolt::field &field);

void add_fml_field(char **buffer, long *capacity,
                   const fux::jolt::parameter &parameter,
                   const fux::jolt::field &field) {
  FLDID32 id = Fldid32(const_cast<char *>(parameter.name.c_str()));
  if (id == BADFLDID) {
    throw std::runtime_error("unknown FML32 field " + parameter.name);
  }
  const auto &type = parameter.type;
  if (type == "byte") {
    if (Fldtype32(id) != FLD_CHAR) throw std::runtime_error("field type mismatch");
    char value = static_cast<char>(integer(field));
    add_fml(buffer, capacity, id, &value, 0);
  } else if (type == "short" || type == "boolean") {
    if (Fldtype32(id) != FLD_SHORT) throw std::runtime_error("field type mismatch");
    short value = static_cast<short>(integer(field));
    add_fml(buffer, capacity, id, reinterpret_cast<char *>(&value), 0);
  } else if (type == "integer" || type == "long") {
    if (Fldtype32(id) != FLD_LONG) throw std::runtime_error("field type mismatch");
    long value = static_cast<long>(integer(field));
    add_fml(buffer, capacity, id, reinterpret_cast<char *>(&value), 0);
  } else if (type == "float") {
    if (Fldtype32(id) != FLD_FLOAT) throw std::runtime_error("field type mismatch");
    float value = static_cast<float>(floating(field));
    add_fml(buffer, capacity, id, reinterpret_cast<char *>(&value), 0);
  } else if (type == "double") {
    if (Fldtype32(id) != FLD_DOUBLE) throw std::runtime_error("field type mismatch");
    double value = floating(field);
    add_fml(buffer, capacity, id, reinterpret_cast<char *>(&value), 0);
  } else if (type == "string") {
    if (Fldtype32(id) != FLD_STRING) throw std::runtime_error("field type mismatch");
    auto value = string_value(field);
    value.push_back('\0');
    add_fml(buffer, capacity, id, value.data(), static_cast<FLDLEN32>(value.size()));
  } else if (type == "carray") {
    if (Fldtype32(id) != FLD_CARRAY) throw std::runtime_error("field type mismatch");
    add_fml(buffer, capacity, id, const_cast<char *>(field.data.data()),
            static_cast<FLDLEN32>(field.data.size()));
  } else if (type == "fml32") {
    if (Fldtype32(id) != FLD_FML32) throw std::runtime_error("field type mismatch");
    add_nested(buffer, capacity, field);
  } else {
    throw std::runtime_error("unsupported repository type " + type);
  }
}

void add_nested(char **buffer, long *capacity, const fux::jolt::field &field) {
  FLDID32 id = Fldid32(const_cast<char *>(field.name.c_str()));
  long nested_capacity = 1024;
  for (auto &child : field.nested) {
    nested_capacity += static_cast<long>(child.data.size() + 64);
  }
  char *nested = tpalloc(const_cast<char *>("FML32"), nullptr, nested_capacity);
  if (nested == nullptr) throw std::runtime_error("cannot allocate nested FML32");
  try {
    for (auto &child : field.nested) {
      fux::jolt::parameter parameter;
      parameter.name = child.name;
      FLDID32 child_id = Fldid32(const_cast<char *>(child.name.c_str()));
      if (child_id == BADFLDID) {
        throw std::runtime_error("unknown nested FML32 field " + child.name);
      }
      switch (Fldtype32(child_id)) {
        case FLD_CHAR: parameter.type = "byte"; break;
        case FLD_SHORT:
          parameter.type = child.type == fux::jolt::boolean_value ? "boolean" : "short";
          break;
        case FLD_LONG:
          parameter.type = child.type == fux::jolt::int_value ? "integer" : "long";
          break;
        case FLD_FLOAT: parameter.type = "float"; break;
        case FLD_DOUBLE: parameter.type = "double"; break;
        case FLD_STRING: parameter.type = "string"; break;
        case FLD_CARRAY: parameter.type = "carray"; break;
        case FLD_FML32: parameter.type = "fml32"; break;
        default: throw std::runtime_error("unsupported nested FML32 field type");
      }
      add_fml_field(&nested, &nested_capacity, parameter, child);
    }
    add_fml(buffer, capacity, id, nested,
            Fused32(reinterpret_cast<FBFR32 *>(nested)));
    tpfree(nested);
  } catch (...) {
    tpfree(nested);
    throw;
  }
}

char *make_input(const fux::jolt::service &service,
                 const std::vector<fux::jolt::field> &fields, long *capacity,
                 long *length) {
  if (service.input_buffer == "FML32") {
    *capacity = 1024;
    for (auto &field : fields) {
      *capacity += static_cast<long>(field.data.size() + 64);
    }
    char *buffer = tpalloc(const_cast<char *>("FML32"), nullptr, *capacity);
    if (buffer == nullptr) throw std::runtime_error("cannot allocate FML32 buffer");
    try {
      for (auto &field : fields) {
        auto parameter = service.find_parameter(field.name);
        if (parameter == nullptr || !parameter->input()) {
          throw std::runtime_error("field is not accepted as input: " + field.name);
        }
        add_fml_field(&buffer, capacity, *parameter, field);
      }
      *length = Fused32(reinterpret_cast<FBFR32 *>(buffer));
      return buffer;
    } catch (...) {
      tpfree(buffer);
      throw;
    }
  }

  if (service.input_buffer != "STRING" && service.input_buffer != "CARRAY" &&
      service.input_buffer != "XML" && service.input_buffer != "X_OCTET") {
    throw std::runtime_error("unsupported input buffer " + service.input_buffer);
  }
  if (fields.size() != 1) {
    throw std::runtime_error("single-value buffer requires exactly one field");
  }
  auto &field = fields.front();
  auto parameter = service.find_parameter(field.name);
  if (parameter == nullptr || !parameter->input()) {
    throw std::runtime_error("field is not accepted as input: " + field.name);
  }
  bool character = service.input_buffer == "STRING" || service.input_buffer == "XML";
  auto value = character ? string_value(field) : text(field);
  *length = static_cast<long>(value.size()) + (character ? 1 : 0);
  *capacity = std::max<long>(*length, 1);
  char *buffer = tpalloc(const_cast<char *>(service.input_buffer.c_str()), nullptr,
                         *capacity);
  if (buffer == nullptr) throw std::runtime_error("cannot allocate input buffer");
  if (!value.empty()) std::memcpy(buffer, value.data(), value.size());
  if (character) buffer[value.size()] = '\0';
  return buffer;
}

void be16_field(fux::jolt::field &field, short input) {
  uint16_t value = htons(static_cast<uint16_t>(input));
  field.data.resize(2);
  std::memcpy(field.data.data(), &value, 2);
}

void be32_field(fux::jolt::field &field, uint32_t input) {
  uint32_t value = htonl(input);
  field.data.resize(4);
  std::memcpy(field.data.data(), &value, 4);
}

void be64_field(fux::jolt::field &field, uint64_t input) {
  be32_field(field, static_cast<uint32_t>(input >> 32));
  uint32_t low = htonl(static_cast<uint32_t>(input & 0xffffffffu));
  field.data.resize(8);
  std::memcpy(field.data.data() + 4, &low, 4);
}

std::vector<fux::jolt::field> fml_output(FBFR32 *buffer,
                                         const fux::jolt::service *service) {
  std::vector<fux::jolt::field> fields;
  FLDID32 id = BADFLDID;
  FLDOCC32 occurrence = 0;
  for (;;) {
    FLDLEN32 needed = 0;
    int rc = Fnext32(buffer, &id, &occurrence, nullptr, &needed);
    if (rc == 0) break;
    if (rc == -1 && Ferror32 != FNOSPACE) {
      throw std::runtime_error("cannot iterate FML32 reply");
    }
    char *name = Fname32(id);
    if (name == nullptr) continue;
    if (service != nullptr) {
      auto parameter = service->find_parameter(name);
      if (parameter == nullptr || !parameter->output()) continue;
    }
    FLDLEN32 length = 0;
    char *value = Ffind32(buffer, id, occurrence, &length);
    if (value == nullptr) throw std::runtime_error("cannot read FML32 reply");
    fux::jolt::field field;
    field.name = name;
    field.occurrence = static_cast<uint32_t>(occurrence);
    switch (Fldtype32(id)) {
      case FLD_CHAR:
        field.type = fux::jolt::byte_value;
        field.data.assign(value, value + 1);
        break;
      case FLD_SHORT: {
        short native;
        std::memcpy(&native, value, sizeof(native));
        field.type = fux::jolt::short_value;
        be16_field(field, native);
        break;
      }
      case FLD_LONG: {
        long native;
        std::memcpy(&native, value, sizeof(native));
        field.type = fux::jolt::long_value;
        be64_field(field, static_cast<uint64_t>(native));
        break;
      }
      case FLD_FLOAT: {
        float native;
        std::memcpy(&native, value, sizeof(native));
        uint32_t bits;
        std::memcpy(&bits, &native, sizeof(bits));
        field.type = fux::jolt::float_value;
        be32_field(field, bits);
        break;
      }
      case FLD_DOUBLE: {
        double native;
        std::memcpy(&native, value, sizeof(native));
        uint64_t bits;
        std::memcpy(&bits, &native, sizeof(bits));
        field.type = fux::jolt::double_value;
        be64_field(field, bits);
        break;
      }
      case FLD_STRING:
        if (length > 0 && value[length - 1] == '\0') length--;
        field.type = fux::jolt::string_value;
        field.data.assign(value, value + length);
        break;
      case FLD_CARRAY:
        field.type = fux::jolt::bytes_value;
        field.data.assign(value, value + length);
        break;
      case FLD_FML32:
        field.type = fux::jolt::message_value;
        field.nested = fml_output(reinterpret_cast<FBFR32 *>(value), nullptr);
        break;
      default:
        throw std::runtime_error("unsupported FML32 output type");
    }
    fields.push_back(std::move(field));
  }
  return fields;
}

void append_fml_output(fux::jolt::reply &reply, FBFR32 *buffer,
                       const fux::jolt::service &service) {
  reply.fields = fml_output(buffer, &service);
}

void make_output(fux::jolt::reply &reply, char *buffer, long length,
                 const fux::jolt::service &service) {
  if (service.output_buffer == "FML32") {
    append_fml_output(reply, reinterpret_cast<FBFR32 *>(buffer), service);
    return;
  }
  auto parameter = service.first_output();
  if (parameter == nullptr) return;
  fux::jolt::field field;
  field.name = parameter->name;
  field.occurrence = 0;
  if (service.output_buffer == "STRING" || service.output_buffer == "XML") {
    field.type = fux::jolt::string_value;
    field.data.assign(buffer, buffer + fux::strnlen(buffer, static_cast<size_t>(length)));
  } else if (service.output_buffer == "CARRAY" ||
             service.output_buffer == "X_OCTET") {
    field.type = fux::jolt::bytes_value;
    field.data.assign(buffer, buffer + length);
  } else {
    throw std::runtime_error("unsupported output buffer " + service.output_buffer);
  }
  reply.fields.push_back(std::move(field));
}

void handle(fux::jolt::reply &reply, const fux::jolt::request &request) {
  auto service = definitions.find(request.service);
  if (service == nullptr) {
    reply.error = TPENOENT;
    return;
  }
  if (request.operation == fux::jolt::lookup_operation) return;

  long capacity = 0;
  long length = 0;
  char *buffer = make_input(*service, request.fields, &capacity, &length);
  long output_length = capacity;
  int rc = tpcall(const_cast<char *>(request.service.c_str()), buffer, length,
                  &buffer, &output_length, 0);
  reply.application_code = static_cast<uint64_t>(tpurcode);
  if (rc == -1) {
    reply.error = static_cast<uint32_t>(tperrno);
    reply.error_detail = static_cast<uint32_t>(tperrordetail(0));
  }
  if (buffer != nullptr) {
    try {
      if (rc == 0 || reply.error == TPESVCFAIL) {
        make_output(reply, buffer, output_length, *service);
      }
    } catch (...) {
      tpfree(buffer);
      throw;
    }
    tpfree(buffer);
  }
}

void jolt_service(TPSVCINFO *request) {
  fux::jolt::reply reply;
  try {
    std::vector<char> wire(request->data, request->data + request->len);
    handle(reply, fux::jolt::decode_request(wire));
  } catch (const std::exception &error) {
    userlog("JSL: %s", error.what());
    reply.fields.clear();
    reply.error = TPESYSTEM;
  }
  auto wire = fux::jolt::encode_reply(reply);
  char *buffer = tpalloc(const_cast<char *>("CARRAY"), nullptr,
                         static_cast<long>(wire.size()));
  if (buffer == nullptr) {
    tpreturn(TPFAIL, 0, request->data, 0, 0);
  }
  std::memcpy(buffer, wire.data(), wire.size());
  tpreturn(reply.error == 0 ? TPSUCCESS : TPFAIL,
           static_cast<long>(reply.application_code), buffer,
           static_cast<long>(wire.size()), 0);
}

int jolt_svrinit(int argc, char *argv[]) {
  std::string path;
  int first = 0;
  while (first < argc && std::strcmp(argv[first], "--") != 0) first++;
  for (int i = first; i < argc; i++) {
    if (std::strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
      path = argv[++i];
    }
  }
  if (path.empty()) {
    const char *environment = std::getenv("JOLTREPO");
    if (environment != nullptr) path = environment;
  }
  if (path.empty()) {
    userlog("JSL: no repository, use CLOPT=\"-A -- -r path\"");
    return -1;
  }
  try {
    definitions.load(path);
  } catch (const std::exception &error) {
    userlog("JSL: %s", error.what());
    return -1;
  }
  return 0;
}

int jsl_svrinit(int argc, char *argv[]) {
  if (jolt_svrinit(argc, argv) != 0) return -1;
  return wsl_server_init(argc, argv, true);
}

struct tmdsptchtbl_t dispatch[] = {
    {const_cast<char *>(".FUXJOLT"), const_cast<char *>("JOLT"), jolt_service, 0,
     0, nullptr},
    {nullptr, nullptr, nullptr, 0, 0, nullptr}};
struct tmsvrargs_t args =
    fuxedo_server_args(nullptr, dispatch, false, jsl_svrinit, wsl_server_done);
struct tmsvrargs_t *get_args() { return &args; }

}  // namespace

void fuxjolt_service(TPSVCINFO *request) { jolt_service(request); }
int fuxjolt_init(int argc, char *argv[]) { return jolt_svrinit(argc, argv); }

extern "C" int _JSL_main(int argc, char **argv) {
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, get_args());
}
