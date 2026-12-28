// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "tlog.h"

#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <map>
#include <stdexcept>
#include <vector>

#include "fs.h"

namespace fux::tlog {

static const char *MAGIC = "FUXTLOG2";
static constexpr size_t TLOG_PAGE_SIZE = 512;
static constexpr size_t XID_MAX = 64;
static constexpr size_t MAX_ENTRIES = 64;
static constexpr size_t NAME_MAX = 32;

// meta header at offset 0, the directory right after it, and the page
// area behind both; page slot p lives at page_area + p * TLOG_PAGE_SIZE
struct meta {
  char magic[8];
  uint64_t page_area;
  uint64_t next_free;  // bump pointer, page numbers relative to page_area
  uint64_t entries;
};

struct entry {
  char name[NAME_MAX];
  uint64_t offset;
  uint64_t size;
  uint64_t next;
};

static constexpr off_t META_OFF = 0;
static constexpr off_t DIR_OFF = sizeof(meta);
static constexpr off_t PAGE_AREA =
    (sizeof(meta) + MAX_ENTRIES * sizeof(entry) + TLOG_PAGE_SIZE - 1) /
    TLOG_PAGE_SIZE * TLOG_PAGE_SIZE;

static off_t entry_off(size_t idx) {
  return DIR_OFF + static_cast<off_t>(idx * sizeof(entry));
}

static off_t page_off(uint64_t page) {
  return static_cast<off_t>(PAGE_AREA + page * TLOG_PAGE_SIZE);
}

static void full_write(int fd, const void *buf, size_t len, off_t at) {
  const char *p = static_cast<const char *>(buf);
  while (len > 0) {
    auto n = pwrite(fd, p, len, at);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      throw std::system_error(errno, std::system_category(), "tlog write");
    }
    p += n;
    len -= static_cast<size_t>(n);
    at += n;
  }
}

static void full_read(int fd, void *buf, size_t len, off_t at) {
  char *p = static_cast<char *>(buf);
  while (len > 0) {
    auto n = pread(fd, p, len, at);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      throw std::system_error(errno, std::system_category(), "tlog read");
    }
    if (n == 0) {
      std::memset(p, 0, len);
      return;
    }
    p += n;
    len -= static_cast<size_t>(n);
    at += n;
  }
}

class fd_holder {
 public:
  explicit fd_holder(int fd) : fd_(fd) {
    if (fd_ < 0) {
      throw std::system_error(errno, std::system_category(), "tlog open");
    }
  }
  ~fd_holder() {
    if (fd_ >= 0) {
      close(fd_);
    }
  }
  int get() const { return fd_; }

 private:
  int fd_;
};

static void write_meta(int fd, const meta &m) {
  full_write(fd, &m, sizeof(m), META_OFF);
}

static meta read_meta(int fd) {
  meta m = {};
  full_read(fd, &m, sizeof(m), META_OFF);
  if (memcmp(m.magic, MAGIC, sizeof(m.magic)) != 0) {
    throw std::runtime_error("bad tlog meta");
  }
  return m;
}

static entry read_entry(int fd, size_t idx) {
  entry e = {};
  full_read(fd, &e, sizeof(e), entry_off(idx));
  return e;
}

static void write_entry(int fd, size_t idx, const entry &e) {
  full_write(fd, &e, sizeof(e), entry_off(idx));
}

// linear scan is fine: the directory is tiny and lookups happen once
// per open, not per record
static ssize_t find_entry(int fd, const meta &m, const std::string &name) {
  for (size_t i = 0; i < m.entries; i++) {
    auto e = read_entry(fd, i);
    if (name == e.name) {
      return static_cast<ssize_t>(i);
    }
  }
  return -1;
}

void log::create(const std::string &device, uint64_t offset, uint64_t size) {
  // the platform's crlog expects an empty placeholder file to exist;
  // replace it instead of failing on the create
  std::error_code ec;
  if (fs::is_regular_file(device, ec) && fs::file_size(device, ec) == 0) {
    fs::remove(device, ec);
  }
  if (fs::is_directory(device, ec)) {
    throw std::runtime_error(device + " is a directory; the device is a file");
  }
  auto parent = fs::path(device).parent_path();
  if (!parent.empty()) {
    fs::create_directories(parent, ec);
  }
  int raw = ::open(device.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (raw < 0) {
    throw std::system_error(errno, std::system_category(),
                            "tlog create " + device);
  }
  fd_holder fd(raw);
  auto total = static_cast<off_t>(PAGE_AREA + (offset + size) * TLOG_PAGE_SIZE);
  if (ftruncate(fd.get(), total) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sizing");
  }
  meta m = {};
  memcpy(m.magic, MAGIC, sizeof(m.magic));
  m.page_area = PAGE_AREA;
  m.next_free = offset + size;
  m.entries = 1;
  write_meta(fd.get(), m);
  entry e = {};
  e.offset = offset;
  e.size = size;
  e.next = offset;
  write_entry(fd.get(), 0, e);
  if (fsync(fd.get()) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sync");
  }
}

log open_locked(const std::string &device, const std::string &name) {
  std::error_code ec;
  if (fs::is_directory(device, ec)) {
    throw std::runtime_error(
        device +
        " is a legacy folder tlog device; remove it and re-create the log");
  }
  fd_holder fd(::open(device.c_str(), O_RDONLY));
  auto m = read_meta(fd.get());
  auto idx = find_entry(fd.get(), m, name);
  if (idx < 0) {
    throw std::runtime_error(device + " has no log named " + name);
  }
  auto e = read_entry(fd.get(), static_cast<size_t>(idx));
  log l;
  l.device_ = device;
  l.name_ = name;
  l.offset_ = e.offset;
  l.size_ = e.size;
  l.next_ = e.next;
  return l;
}

log log::open(const std::string &device) {
  try {
    return open_locked(device, "");
  } catch (const std::system_error &) {
    throw std::runtime_error(device + " is not a tlog device");
  }
}

log log::open(const std::string &device, const std::string &name) {
  return open_locked(device, name);
}

log log::open_or_create(const std::string &device, const std::string &name,
                        uint64_t size) {
  std::error_code ec;
  if (fs::is_regular_file(device, ec)) {
    // a stale or corrupt file is reinitialized; a healthy device just
    // grows a new entry when the name is missing
    bool healthy = false;
    int probe = ::open(device.c_str(), O_RDONLY);
    if (probe >= 0) {
      char magic[8];
      auto n = pread(probe, magic, sizeof(magic), 0);
      close(probe);
      healthy = n == static_cast<ssize_t>(sizeof(magic)) &&
                memcmp(magic, MAGIC, sizeof(magic)) == 0;
    }
    if (healthy) {
      try {
        return open_locked(device, name);
      } catch (const std::runtime_error &) {
        // the device is valid; fall through to allocate the entry
      }
    } else {
      fs::remove(device, ec);
      create(device, 0, 100);
    }
  } else {
    // fresh device with the default machine window; the named entry is
    // allocated from the remaining pages below
    create(device, 0, 100);
  }
  fd_holder fd(::open(device.c_str(), O_RDWR));
  if (flock(fd.get(), LOCK_EX) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog lock");
  }
  auto m = read_meta(fd.get());
  auto idx = find_entry(fd.get(), m, name);
  if (idx < 0) {
    if (m.entries >= MAX_ENTRIES) {
      throw std::runtime_error(device + " tlog directory is full");
    }
    idx = static_cast<ssize_t>(m.entries++);
    entry e = {};
    strncpy(e.name, name.c_str(), NAME_MAX - 1);
    e.offset = m.next_free;
    e.size = size == 0 ? 100 : size;
    e.next = e.offset;
    m.next_free += e.size;
    if (ftruncate(fd.get(), static_cast<off_t>(PAGE_AREA +
                                               m.next_free * TLOG_PAGE_SIZE)) ==
        -1) {
      throw std::system_error(errno, std::system_category(), "tlog sizing");
    }
    write_entry(fd.get(), static_cast<size_t>(idx), e);
    write_meta(fd.get(), m);
    if (fsync(fd.get()) == -1) {
      throw std::system_error(errno, std::system_category(), "tlog sync");
    }
  }
  return open_locked(device, name);
}

void log::append(record_type type, const XID *xid) {
  if (xid->gtrid_length > static_cast<long>(XID_MAX)) {
    throw std::invalid_argument("gtrid too long for tlog record");
  }
  fd_holder fd(::open(device_.c_str(), O_RDWR));
  if (flock(fd.get(), LOCK_EX) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog lock");
  }
  auto m = read_meta(fd.get());
  auto idx = find_entry(fd.get(), m, name_);
  if (idx < 0) {
    throw std::runtime_error(device_ + " has no log named " + name_);
  }
  auto e = read_entry(fd.get(), static_cast<size_t>(idx));
  uint64_t page_no = e.next;

  std::vector<char> page(TLOG_PAGE_SIZE, 0);
  full_read(fd.get(), page.data(), page.size(), page_off(page_no));
  // find first free slot: records are [type:1][len:1][data:len]
  size_t pos = 0;
  while (pos + 2 < page.size()) {
    auto len = static_cast<size_t>(static_cast<uint8_t>(page[pos + 1]));
    if (page[pos] == 0 || len == 0 || pos + 2 + len > page.size()) {
      break;
    }
    pos += 2 + len;
  }
  size_t need = 2 + static_cast<size_t>(xid->gtrid_length);
  if (pos + need > page.size()) {
    // page full: move to the next page in the entry's circular window
    // and start it empty - whatever was there belongs to an older lap
    page_no = e.offset + (page_no + 1 - e.offset) % e.size;
    std::fill(page.begin(), page.end(), 0);
    pos = 0;
  }

  page[pos] = static_cast<char>(type);
  page[pos + 1] = static_cast<char>(xid->gtrid_length);
  memcpy(page.data() + pos + 2, xid->data, xid->gtrid_length);

  // page first, then the entry pointer to it: a crash in between leaves
  // the entry pointing at the older page, which is a valid prefix of
  // the log
  full_write(fd.get(), page.data(), page.size(), page_off(page_no));
  if (fdatasync(fd.get()) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sync");
  }
  e.next = page_no;
  write_entry(fd.get(), static_cast<size_t>(idx), e);
  if (fsync(fd.get()) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sync");
  }
  next_ = page_no;
}

static bool page_records(int fd, uint64_t page,
                         std::map<std::string, int> &out) {
  std::vector<char> buf(TLOG_PAGE_SIZE, 0);
  full_read(fd, buf.data(), buf.size(), page_off(page));

  size_t pos = 0;
  while (pos + 2 <= buf.size()) {
    int type = static_cast<uint8_t>(buf[pos]);
    auto len = static_cast<size_t>(static_cast<uint8_t>(buf[pos + 1]));
    if (type == 0 || len == 0 || pos + 2 + len > buf.size()) {
      break;
    }
    out[std::string(buf.data() + pos + 2, len)] = type;
    pos += 2 + len;
  }
  return true;
}

int log::outcome(const XID *xid) const {
  auto all = recent();
  std::string g(reinterpret_cast<const char *>(xid->data),
                xid->gtrid_length);
  for (auto it = all.rbegin(); it != all.rend(); ++it) {
    if (it->first == g) {
      return it->second;
    }
  }
  return 0;
}

std::vector<std::pair<std::string, int>> log::recent() const {
  // Later pages carry newer records; within a page later slots are
  // newer. Replay in write order: oldest page first.
  std::map<std::string, int> merged;
  if (size_ == 0) {
    return {};
  }
  fd_holder fd(::open(device_.c_str(), O_RDONLY));
  uint64_t newest = next_ == offset_ ? offset_ + size_ - 1 : next_ - 1;
  for (uint64_t i = 0; i < size_; i++) {
    uint64_t p = offset_ + (newest + size_ - i - offset_) % size_;
    std::map<std::string, int> recs;
    page_records(fd.get(), p, recs);
    for (auto &kv : recs) {
      if (merged.count(kv.first) == 0) {
        merged[kv.first] = kv.second;
      }
    }
  }
  std::vector<std::pair<std::string, int>> out(merged.begin(), merged.end());
  std::reverse(out.begin(), out.end());
  return out;
}

}  // namespace fux::tlog
