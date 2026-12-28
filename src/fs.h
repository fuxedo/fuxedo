#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Pull in the configure results when building in tree; install tests
// compile this header from a checkout without config.h, in which case
// the compiler-macro fallbacks below pick the backend.
#if defined(__has_include)
#if __has_include("config.h")
#include "config.h"
#endif
#else
#include "config.h"
#endif

// One filesystem alias for the whole tree, over whichever
// implementation the toolchain actually links:
//   std::filesystem            gcc 8+
//   std::experimental::filesystem  gcc 7 with libstdc++fs
//   fuxfs POSIX shim           everything else (Solaris 11 gcc 7.3
//                              ships the TS headers without the library)

#if defined(HAVE_CXX_FILESYSTEM)
#include <filesystem>
namespace fs = std::filesystem;
#elif defined(HAVE_CXX_FILESYSTEM_TS)
#include <experimental/filesystem>
namespace fs = std::experimental::filesystem;
#elif !defined(FUX_FS_CONFIGURED) && \
    (defined(__cpp_lib_filesystem) || \
     (defined(__GNUC__) && __GNUC__ >= 8))
#include <filesystem>
namespace fs = std::filesystem;
#elif !defined(FUX_FS_CONFIGURED) && defined(__has_include) && \
    __has_include(<experimental/filesystem>)
#include <experimental/filesystem>
namespace fs = std::experimental::filesystem;
#else

#include <sys/stat.h>
#include <sys/types.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <stdexcept>
#include <string>
#include <memory>
#include <system_error>
#include <unistd.h>
#include <utility>

// the POSIX shim backend is active; TUs that provide out-of-line
// definitions for shim-only types (errors.cpp) key off this
#define FUX_FS_SHIM 1

namespace fuxfs {

class filesystem_error : public std::runtime_error {
 public:
  // Out-of-line destructor: key function, one typeinfo emission
  // (see basic_parser_error).
  virtual ~filesystem_error();

  filesystem_error(const std::string &msg, const std::string &path, int err)
      : std::runtime_error(msg + ": " + path + ": " + std::strerror(err)) {}
};

class path {
 public:
  path() = default;
  path(const char *p) : s_(p != nullptr ? p : "") {}
  path(std::string p) : s_(std::move(p)) {}

  const char *c_str() const { return s_.c_str(); }
  const std::string &string() const { return s_; }
  // std::filesystem::path converts implicitly to its string type, and
  // callers rely on that for stream constructors
  operator const std::string &() const { return s_; }
  bool empty() const { return s_.empty(); }

  path filename() const {
    auto pos = s_.find_last_of('/');
    return pos == std::string::npos ? path(s_) : path(s_.substr(pos + 1));
  }
  path parent_path() const {
    auto pos = s_.find_last_of('/');
    if (pos == std::string::npos) {
      return path();
    }
    if (pos == 0) {
      return path("/");
    }
    return path(s_.substr(0, pos));
  }

  path operator/(const path &other) const {
    if (other.empty()) {
      return *this;
    }
    if (s_.empty() || other.s_[0] == '/') {
      return other;
    }
    if (s_.back() == '/') {
      return path(s_ + other.s_);
    }
    return path(s_ + "/" + other.s_);
  }
  path &operator/=(const path &other) {
    *this = *this / other;
    return *this;
  }

  bool operator==(const path &other) const { return s_ == other.s_; }
  bool operator!=(const path &other) const { return s_ != other.s_; }

 private:
  std::string s_;
};

enum class perms : unsigned {
  owner_read = 0400,
  owner_write = 0200,
  owner_exec = 0100,
  group_read = 040,
  group_write = 020,
  group_exec = 010,
  others_read = 04,
  others_write = 02,
  others_exec = 01,
};
inline unsigned operator|(perms a, perms b) {
  return static_cast<unsigned>(a) | static_cast<unsigned>(b);
}

namespace detail {
inline bool stat_into(const path &p, struct stat &st, std::error_code &ec) {
  if (stat(p.c_str(), &st) == -1) {
    ec.assign(errno, std::system_category());
    return false;
  }
  ec.clear();
  return true;
}
}  // namespace detail

inline path absolute(const path &p) {
  if (!p.string().empty() && p.string()[0] == '/') {
    return p;
  }
  char buf[4096];
  if (getcwd(buf, sizeof(buf)) == nullptr) {
    throw filesystem_error("absolute", p.string(), errno);
  }
  return path(buf) / p;
}
inline bool exists(const path &p, std::error_code &ec) {
  struct stat st;
  return detail::stat_into(p, st, ec);
}
inline bool exists(const path &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0;
}
inline bool is_directory(const path &p, std::error_code &ec) {
  struct stat st;
  return detail::stat_into(p, st, ec) && S_ISDIR(st.st_mode);
}
inline bool is_directory(const path &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
inline bool is_regular_file(const path &p, std::error_code &ec) {
  struct stat st;
  return detail::stat_into(p, st, ec) && S_ISREG(st.st_mode);
}
inline bool is_regular_file(const path &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}
inline uintmax_t file_size(const path &p, std::error_code &ec) {
  struct stat st;
  if (!detail::stat_into(p, st, ec)) {
    return static_cast<uintmax_t>(-1);
  }
  return static_cast<uintmax_t>(st.st_size);
}
inline bool is_empty(const path &p, std::error_code &ec) {
  struct stat st;
  if (!detail::stat_into(p, st, ec)) {
    return false;
  }
  if (S_ISDIR(st.st_mode)) {
    DIR *d = opendir(p.c_str());
    if (d == nullptr) {
      ec.assign(errno, std::system_category());
      return false;
    }
    bool empty = true;
    struct dirent *e;
    while ((e = readdir(d)) != nullptr) {
      if (std::strcmp(e->d_name, ".") != 0 &&
          std::strcmp(e->d_name, "..") != 0) {
        empty = false;
        break;
      }
    }
    closedir(d);
    ec.clear();
    return empty;
  }
  return st.st_size == 0;
}

inline bool is_empty(const path &p) {
  std::error_code ec;
  bool empty = is_empty(p, ec);
  if (ec) {
    throw filesystem_error("is_empty", p.string(), ec.value());
  }
  return empty;
}
inline uintmax_t file_size(const path &p) {
  std::error_code ec;
  uintmax_t size = file_size(p, ec);
  if (ec) {
    throw filesystem_error("file_size", p.string(), ec.value());
  }
  return size;
}
inline bool create_directories(const path &p, std::error_code &ec) {
  if (p.empty()) {
    ec.assign(EINVAL, std::system_category());
    return false;
  }
  if (is_directory(p, ec)) {
    return false;  // already there, like the standard says
  }
  path parent = p.parent_path();
  if (!parent.empty() && parent != p && !is_directory(parent, ec)) {
    create_directories(parent, ec);
    if (ec) {
      return false;
    }
  }
  if (mkdir(p.c_str(), 0777) == -1 && errno != EEXIST) {
    ec.assign(errno, std::system_category());
    return false;
  }
  ec.clear();
  return true;
}
inline void create_directories(const path &p) {
  std::error_code ec;
  create_directories(p, ec);
  if (ec) {
    throw filesystem_error("create_directories", p.string(), ec.value());
  }
}

inline bool remove(const path &p, std::error_code &ec) {
  struct stat st;
  int rc;
  if (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
    rc = rmdir(p.c_str());
  } else {
    rc = unlink(p.c_str());
  }
  if (rc == -1) {
    ec.assign(errno, std::system_category());
    return false;
  }
  ec.clear();
  return true;
}
inline bool remove(const path &p) {
  std::error_code ec;
  bool ok = remove(p, ec);
  if (ec) {
    throw filesystem_error("remove", p.string(), ec.value());
  }
  return ok;
}

inline void rename(const path &from, const path &to, std::error_code &ec) {
  if (::rename(from.c_str(), to.c_str()) == -1) {
    ec.assign(errno, std::system_category());
    return;
  }
  ec.clear();
}
inline void rename(const path &from, const path &to) {
  std::error_code ec;
  rename(from, to, ec);
  if (ec) {
    throw filesystem_error("rename", from.string(), ec.value());
  }
}

inline void permissions(const path &p, unsigned mask, std::error_code &ec) {
  if (chmod(p.c_str(), static_cast<mode_t>(mask)) == -1) {
    ec.assign(errno, std::system_category());
    return;
  }
  ec.clear();
}
inline void permissions(const path &p, unsigned mask) {
  std::error_code ec;
  permissions(p, mask, ec);
  if (ec) {
    throw filesystem_error("permissions", p.string(), ec.value());
  }
}

class directory_entry {
 public:
  // declared first: naming the accessor after the path type shadows it
  // for the rest of the class, and gcc warns when a later use changes
  // the meaning back
  const fuxfs::path &path() const { return p_; }

  directory_entry() = default;
  explicit directory_entry(fuxfs::path p) : p_(std::move(p)) {}

 private:
  fuxfs::path p_;
};

// Single-pass iterator over a directory; copies (including the one
// range-for makes for begin()) share the underlying DIR stream.
class directory_iterator {
 public:
  directory_iterator() = default;  // end iterator
  explicit directory_iterator(const path &p) : root_(p) {
    DIR *d = opendir(p.c_str());
    if (d != nullptr) {
      dir_.reset(d, &closedir);
      advance();
    }
  }

  directory_iterator begin() const { return *this; }
  directory_iterator end() const { return directory_iterator(); }

  directory_iterator &operator++() {
    advance();
    return *this;
  }
  const directory_entry &operator*() const { return entry_; }

  friend bool operator!=(const directory_iterator &a,
                         const directory_iterator &b) {
    return a.dir_.get() != b.dir_.get();
  }
  friend bool operator==(const directory_iterator &a,
                         const directory_iterator &b) {
    return a.dir_.get() == b.dir_.get();
  }

 private:
  void advance() {
    if (!dir_) {
      return;
    }
    struct dirent *e;
    while ((e = readdir(dir_.get())) != nullptr) {
      if (std::strcmp(e->d_name, ".") != 0 &&
          std::strcmp(e->d_name, "..") != 0) {
        entry_ = directory_entry(root_ / e->d_name);
        return;
      }
    }
    dir_.reset();
  }

  path root_;
  std::shared_ptr<DIR> dir_;
  directory_entry entry_;
};

inline uintmax_t remove_all(const path &p) {
  uintmax_t count = 0;
  std::error_code ec;
  struct stat st;
  if (!detail::stat_into(p, st, ec)) {
    return 0;
  }
  if (S_ISDIR(st.st_mode)) {
    for (const auto &e : directory_iterator(p)) {
      count += remove_all(e.path());
    }
  }
  if (remove(p, ec)) {
    count++;
  }
  return count;
}


}  // namespace fuxfs

namespace fs = fuxfs;
#endif
