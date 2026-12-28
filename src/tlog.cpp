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

static const char *MAGIC = "FUXTLOG1";
static constexpr size_t TLOG_PAGE_SIZE = 512;
static constexpr size_t XID_MAX = 64;

struct meta {
  char magic[8];
  uint64_t offset;
  uint64_t size;
  uint64_t next;
};

// page slot i lives at sizeof(meta) + (i - offset) * TLOG_PAGE_SIZE,
// so every page number in [offset, offset + size) owns a fixed region
static off_t page_off(uint64_t offset, uint64_t page) {
  return static_cast<off_t>(sizeof(meta) +
                            (page - offset) * TLOG_PAGE_SIZE);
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
  // preallocate the whole [offset, offset + size) window so size is
  // honest and page slots never extend the file mid-transaction
  auto total = static_cast<off_t>(sizeof(meta) + size * TLOG_PAGE_SIZE);
  if (ftruncate(fd.get(), total) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sizing");
  }
  meta m = {};
  memcpy(m.magic, MAGIC, sizeof(m.magic));
  m.offset = offset;
  m.size = size;
  m.next = offset;
  full_write(fd.get(), &m, sizeof(m), 0);
  if (fsync(fd.get()) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sync");
  }
}

log log::open(const std::string &device) {
  std::error_code ec;
  if (fs::is_directory(device, ec)) {
    throw std::runtime_error(
        device +
        " is a legacy folder tlog device; remove it and re-create the log");
  }
  fd_holder fd(::open(device.c_str(), O_RDONLY));
  meta m = {};
  full_read(fd.get(), &m, sizeof(m), 0);
  if (memcmp(m.magic, MAGIC, sizeof(m.magic)) != 0) {
    throw std::runtime_error(device + " has a bad tlog meta");
  }
  log l;
  l.device_ = device;
  l.offset_ = m.offset;
  l.size_ = m.size;
  l.next_ = m.next;
  return l;
}

log log::open_or_create(const std::string &device, uint64_t size) {
  std::error_code ec;
  if (fs::is_regular_file(device, ec)) {
    try {
      return open(device);
    } catch (const std::exception &) {
      // a stale or corrupt file is reinitialized, matching the folder
      // device's old create-over-meta behavior
      fs::remove(device, ec);
    }
  }
  create(device, 0, size == 0 ? 100 : size);
  return open(device);
}

void log::append(record_type type, const XID *xid) {
  if (xid->gtrid_length > static_cast<long>(XID_MAX)) {
    throw std::invalid_argument("gtrid too long for tlog record");
  }
  fd_holder fd(::open(device_.c_str(), O_RDWR));
  if (flock(fd.get(), LOCK_EX) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog lock");
  }
  meta m = {};
  full_read(fd.get(), &m, sizeof(m), 0);
  if (memcmp(m.magic, MAGIC, sizeof(m.magic)) != 0) {
    throw std::runtime_error(device_ + " has a bad tlog meta");
  }
  uint64_t page_no = m.next;

  std::vector<char> page(TLOG_PAGE_SIZE, 0);
  full_read(fd.get(), page.data(), page.size(),
            page_off(m.offset, page_no));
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
    // page full: move to the next page in the circular window and start
    // it empty - whatever was there belongs to an older lap
    page_no = m.offset + (page_no + 1 - m.offset) % m.size;
    std::fill(page.begin(), page.end(), 0);
    pos = 0;
  }

  page[pos] = static_cast<char>(type);
  page[pos + 1] = static_cast<char>(xid->gtrid_length);
  memcpy(page.data() + pos + 2, xid->data, xid->gtrid_length);

  // page first, then the meta pointer to it: a crash in between leaves
  // the meta pointing at the older page, which is a valid prefix of the
  // log, exactly like the folder device's ordering
  full_write(fd.get(), page.data(), page.size(),
             page_off(m.offset, page_no));
  if (fdatasync(fd.get()) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sync");
  }
  m.next = page_no;
  full_write(fd.get(), &m.next, sizeof(m.next), offsetof(meta, next));
  if (fsync(fd.get()) == -1) {
    throw std::system_error(errno, std::system_category(), "tlog sync");
  }
  next_ = page_no;
}

static bool page_records(int fd, uint64_t offset, uint64_t page,
                         std::map<std::string, int> &out) {
  std::vector<char> buf(TLOG_PAGE_SIZE, 0);
  full_read(fd, buf.data(), buf.size(), page_off(offset, page));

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
  // Later pages carry newer records; within a page later slots are newer.
  // Replay in write order: oldest page first.
  std::map<std::string, int> merged;
  if (size_ == 0) {
    return {};
  }
  fd_holder fd(::open(device_.c_str(), O_RDONLY));
  uint64_t newest = next_ == offset_ ? offset_ + size_ - 1 : next_ - 1;
  for (uint64_t i = 0; i < size_; i++) {
    uint64_t p = offset_ + (newest + size_ - i - offset_) % size_;
    std::map<std::string, int> recs;
    page_records(fd.get(), offset_, p, recs);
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
