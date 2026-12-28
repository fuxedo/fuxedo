// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <stdarg.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

#include "Uunix.h"
#include "misc.h"

namespace fux {
bool threaded = false;
}

static thread_local int uunixerr = 0;

int *Uunixerr_addr(void) { return &uunixerr; }

const char *Uunixmsg[] = {"success", "general failure", nullptr};

void Uunix_err(const char *opname) {
  (void)opname;
  uunixerr = errno;
}

// namespace scope, like the other TLS scratch in this tree: gcc 7.3 on
// Solaris mis-serves function-local thread_local arrays (the buffer
// reads back empty), while namespace-scope TLS with an initializer is
// the shape proven on that toolchain
static thread_local char usterror_buf[128] = {0};

char *Ustrerror(int err) {
  auto *msg = strerror(err);
  // length-then-copy, not strncpy(dst, msg, sizeof-1): gcc <= 7.3
  // miscompiles the constant-size strncpy into overlapping stores that
  // zero over the copied bytes (seen on Solaris, gcc 7.3.0)
  size_t n = std::strlen(msg);
  if (n >= sizeof(usterror_buf)) {
    n = sizeof(usterror_buf) - 1;
  }
  std::memcpy(usterror_buf, msg, n);
  usterror_buf[n] = '\0';
  return usterror_buf;
}

char *tuxgetenv(const char *name) { return std::getenv(name); }

namespace fux {
bool apply_envfile(const std::string &path, bool replace_loader_paths) {
  std::ifstream env(path);
  if (!env) {
    return false;
  }
  std::string line;
  while (std::getline(env, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    auto eq = line.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    auto name = line.substr(0, eq);
    auto value = line.substr(eq + 1);
    if (name == "TUXDIR" || name == "TUXCONFIG" || name == "APPDIR") {
      std::cerr << "ENVFILE cannot override " << name << std::endl;
      continue;
    }
    // environment wins over the ENVFILE, like the platform: the file
    // provides defaults for booted servers and joining clients, and a
    // caller that already exported FLDTBLDIR32 and friends (bankapp's
    // ud, monitoring agents over .TMIB) keeps them. tmboot alone replaces
    // inherited loader paths so the file can add runtime dependencies.
    bool loader_path = name == "PATH" || name == "LD_LIBRARY_PATH";
    setenv(name.c_str(), value.c_str(),
           replace_loader_paths && loader_path ? 1 : 0);
  }
  return true;
}
}  // namespace fux

int tuxputenv(const char *str) {
  auto *eq = std::strchr(str, '=');
  if (eq == nullptr || eq == str) {
    return -1;
  }
  std::string name(str, eq - str);
  return setenv(name.c_str(), eq + 1, 1);
}

int tuxreadenv(const char *file, const char *prefix) {
  std::ifstream in(file);
  if (!in) {
    return -1;
  }
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    auto eq = line.find('=');
    if (eq == std::string::npos || eq == 0) {
      continue;
    }
    std::string name = prefix ? std::string(prefix) + line.substr(0, eq)
                              : line.substr(0, eq);
    setenv(name.c_str(), line.substr(eq + 1).c_str(), 1);
  }
  return 0;
}

std::string string_format(const char *fmt, ...) {
  std::string out(128, 0);

  va_list ap;
  va_start(ap, fmt);
  int size = vsnprintf(&out[0], out.size(), fmt, ap);

  if (static_cast<size_t>(size) >= out.size()) {
    out.resize(size + 1);  // Including \0
    va_end(ap);
    va_start(ap, fmt);
    size = vsnprintf(&out[0], out.size(), fmt, ap);
  }
  va_end(ap);
  if (static_cast<size_t>(size) < out.size()) {
    out.resize(size);
  } else if (size == -1) {
    throw new std::runtime_error("Invalid string format");
  }
  return out;
}

std::vector<std::string> split_clopt(const std::string &clopt) {
  std::vector<std::string> tokens;
  std::string cur;
  bool inq = false;
  for (char c : clopt) {
    if (c == '"') {
      inq = !inq;
      continue;
    }
    if (::isspace(c) && !inq) {
      if (!cur.empty()) {
        tokens.push_back(cur);
        cur.clear();
      }
    } else {
      cur += c;
    }
  }
  if (!cur.empty()) {
    tokens.push_back(cur);
  }
  return tokens;
}

namespace fux::banner {
void print() {
  auto tuxdir = fux::util::getenv("TUXDIR", "");
  if (tuxdir.empty()) {
    return;
  }
  std::ifstream in(tuxdir + "/udataobj/banner.txt");
  if (!in) {
    return;
  }
  std::cerr << in.rdbuf();
}
}  // namespace fux::banner
