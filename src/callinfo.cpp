// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "callinfo.h"

#include <cstring>
#include <map>
#include <mutex>

namespace {

std::mutex registry_mutex;
std::map<char *, std::vector<char>> registry;

thread_local std::vector<char> dispatch_ci;
thread_local bool dispatch_ci_set = false;

}  // namespace

void fux::callinfo::set(char *buf, const FBFR32 *ci) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  if (ci == nullptr) {
    registry.erase(buf);
    return;
  }
  auto len = Fsizeof32(const_cast<FBFR32 *>(ci));
  registry[buf] = std::vector<char>(reinterpret_cast<const char *>(ci),
                                    reinterpret_cast<const char *>(ci) + len);
}

bool fux::callinfo::get(char *buf, std::vector<char> &out) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  auto it = registry.find(buf);
  if (it == registry.end()) {
    return false;
  }
  out = it->second;
  return true;
}

void fux::callinfo::erase(char *buf) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  registry.erase(buf);
}

void fux::callinfo::move(char *from, char *to) {
  if (from == to) {
    return;
  }
  std::lock_guard<std::mutex> lock(registry_mutex);
  auto it = registry.find(from);
  if (it != registry.end()) {
    registry[to] = std::move(it->second);
    registry.erase(it);
  }
}

void fux::callinfo::set_dispatch(const std::vector<char> *ci) {
  if (ci == nullptr) {
    dispatch_ci_set = false;
    dispatch_ci.clear();
    return;
  }
  dispatch_ci = *ci;
  dispatch_ci_set = true;
}

bool fux::callinfo::dispatch_context(std::vector<char> &out) {
  if (!dispatch_ci_set) {
    return false;
  }
  out = dispatch_ci;
  return true;
}

void fux::callinfo::stash(fux::ipc::msg &m, char *buf) {
  std::vector<char> ci;
  if (buf != nullptr && get(buf, ci)) {
    m.set_callinfo(ci.data(), static_cast<long>(ci.size()));
    return;
  }
  if (dispatch_context(ci)) {
    m.set_callinfo(ci.data(), static_cast<long>(ci.size()));
  }
}

void fux::callinfo::stash_reply(fux::ipc::msg &m, char *buf) {
  std::vector<char> ci;
  if (buf != nullptr && get(buf, ci)) {
    m.set_callinfo(ci.data(), static_cast<long>(ci.size()));
  }
}

void fux::callinfo::fetch(fux::ipc::msg &m, char *buf) {
  if (buf == nullptr) {
    return;
  }
  if (m.callinfo_size() > 0) {
    std::lock_guard<std::mutex> lock(registry_mutex);
    registry[buf] =
        std::vector<char>(m.callinfo(), m.callinfo() + m.callinfo_size());
  } else {
    erase(buf);
  }
}
