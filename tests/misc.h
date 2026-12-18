#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>
#include <cstdio>
#include <fstream>
#include <string>

#define DECONST(x) const_cast<char *>(x)

struct [[maybe_unused]] tempfile {
  tempfile(int line) {
    name = __FILE__ + std::to_string(line) + ".tmp";
    f = fopen(name.c_str(), "w");
    REQUIRE(f != nullptr);
  }

  ~tempfile() { remove(name.c_str()); }
  std::string name;
  FILE *f;
};

[[maybe_unused]] static std::string read_file(const std::string &fname) {
  std::ifstream file(fname, std::ios::binary | std::ios::ate);
  std::streamsize size = file.tellg();
  file.seekg(0, std::ios::beg);

  std::string buffer(size, '\0');
  if (file.read(&buffer[0], size)) {
    return buffer;
  }
  return "";
}



namespace fuxtest {
// fmemopen is missing on some targets (Solaris 10); tests stage
// through a scratch file instead
struct [[maybe_unused]] memfile {
  FILE *f;
  memfile();
  explicit memfile(const std::string &data);
  ~memfile();
  std::string str();
};

inline memfile::memfile() : f(std::tmpfile()) { REQUIRE(f != nullptr); }
inline memfile::memfile(const std::string &data) : f(std::tmpfile()) {
  REQUIRE(f != nullptr);
  if (!data.empty()) {
    std::fwrite(data.data(), 1, data.size(), f);
  }
  rewind(f);
}
inline memfile::~memfile() { std::fclose(f); }
inline std::string memfile::str() {
  long n = std::ftell(f);
  rewind(f);
  std::string out(n > 0 ? static_cast<size_t>(n) : 0, '\0');
  if (n > 0) {
    out.resize(std::fread(&out[0], 1, out.size(), f));
  }
  return out;
}
}  // namespace fuxtest
