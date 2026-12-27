#include "fuxstr.h"
#include <userlog.h>
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

// Solaris 10 names no O_DIRECTORY; callers pass real queue dirs
#ifndef O_DIRECTORY
#define O_DIRECTORY 0
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <system_error>
#include <thread>

#include <atmi.h>

#include "misc.h"
#include "probes.h"
#include "qm.h"
#include "trx.h"

namespace fux::qm {

namespace {

std::string hex_encode(const char *data, size_t len) {
  static const char digits[] = "0123456789abcdef";
  std::string out(len * 2, '0');
  for (size_t i = 0; i < len; i++) {
    out[i * 2] = digits[(data[i] >> 4) & 0xf];
    out[i * 2 + 1] = digits[data[i] & 0xf];
  }
  return out;
}

std::string hex_decode(const std::string &hex) {
  auto val = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;
  };
  std::string out(hex.size() / 2, '\0');
  for (size_t i = 0; i < out.size(); i++) {
    out[i] = (val(hex[i * 2]) << 4) | val(hex[i * 2 + 1]);
  }
  return out;
}

void validate_name(const std::string &name, size_t maxlen,
                   const std::string &what) {
  if (name.empty() || name.size() > maxlen) {
    throw qm_error(QMEINVAL, what + " name must be 1-" +
                                 std::to_string(maxlen) + " characters");
  }
  if (name[0] == '.') {
    throw qm_error(QMEINVAL, what + " name must not start with '.'");
  }
  for (char c : name) {
    if (c == '/' || c == '\\' || static_cast<unsigned char>(c) < 0x21 ||
        c == 0x7f) {
      throw qm_error(QMEINVAL, what + " name contains invalid character");
    }
  }
}

#ifdef HAVE_FLOCK
#include <sys/file.h>
#endif

// flock(2) is a BSDism Solaris never had; fcntl record locks give the
// same whole-file exclusive/shared semantics there
class flock_guard {
 public:
  explicit flock_guard(const fs::path &lockfile, bool exclusive) {
    fd_ = open(lockfile.c_str(), O_CREAT | O_RDWR, 0600);
    if (fd_ == -1) {
      throw std::system_error(errno, std::system_category(), "open lock");
    }
    if (!lock(exclusive)) {
      close(fd_);
      throw std::system_error(errno, std::system_category(), "flock");
    }
  }
  ~flock_guard() {
    unlock();
    close(fd_);
  }

 private:
  bool lock(bool exclusive) {
#ifdef HAVE_FLOCK
    return flock(fd_, exclusive ? LOCK_EX : LOCK_SH) == 0;
#else
    struct flock fl = {};
    fl.l_type = exclusive ? F_WRLCK : F_RDLCK;
    fl.l_whence = SEEK_SET;
    return fcntl(fd_, F_SETLKW, &fl) == 0;
#endif
  }
  void unlock() {
#ifdef HAVE_FLOCK
    flock(fd_, LOCK_UN);
#else
    struct flock fl = {};
    fl.l_type = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fcntl(fd_, F_SETLK, &fl);
#endif
  }

  int fd_;
};

void write_all(int fd, const char *data, size_t len) {
  size_t off = 0;
  while (off < len) {
    ssize_t n = write(fd, data + off, len - off);
    if (n == -1) {
      throw std::system_error(errno, std::system_category(), "write");
    }
    off += n;
  }
}

constexpr const char *MSG_MAGIC = "FUXQ1";

// a message file that cannot be parsed (torn write, disk damage,
// tampering): readers quarantine it instead of delivering an empty
// message or wedging the queue head
struct qm_corrupt : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::string serialize(const msg &m) {
  std::string out;
  out += MSG_MAGIC;
  out += "\ncorrid:" + hex_encode(m.corrid.data(), m.corrid.size());
  out += "\nreplyq:" + m.replyq;
  out += "\nfailq:" + m.failureq;
  out += "\npriority:" + std::to_string(m.priority);
  out += "\nretrycnt:" + std::to_string(m.retrycnt);
  out += "\nenq:" + std::to_string(m.enqtime);
  out += "\ndeq:" + std::to_string(m.deqtime);
  out += "\nexp:" + std::to_string(m.exptime);
  out += "\n\n";
  return out;
}

msg parse(const std::string &file, const std::string &content,
          bool with_payload) {
  msg m;
  m.id = file;
  if (content.compare(0, strlen(MSG_MAGIC), MSG_MAGIC) != 0) {
    throw qm_corrupt("message " + file + " has no " + MSG_MAGIC + " header");
  }
  bool terminated = false;
  try {
    size_t pos = strlen(MSG_MAGIC) + 1;
    while (pos < content.size()) {
      size_t eol = content.find('\n', pos);
      if (eol == std::string::npos) break;
      std::string line = content.substr(pos, eol - pos);
      pos = eol + 1;
      if (line.empty()) {
        terminated = true;
        if (with_payload) {
          m.payload = content.substr(pos);
        }
        break;
      }
      auto colon = line.find(':');
      if (colon == std::string::npos) continue;
      auto key = line.substr(0, colon);
      auto value = line.substr(colon + 1);
      if (key == "corrid") {
        m.corrid = hex_decode(value);
      } else if (key == "replyq") {
        m.replyq = value;
      } else if (key == "failq") {
        m.failureq = value;
      } else if (key == "priority") {
        m.priority = std::stol(value);
      } else if (key == "retrycnt") {
        m.retrycnt = std::stol(value);
      } else if (key == "enq") {
        m.enqtime = std::stol(value);
      } else if (key == "deq") {
        m.deqtime = std::stol(value);
      } else if (key == "exp") {
        m.exptime = std::stol(value);
      }
    }
  } catch (const std::exception &e) {
    throw qm_corrupt("message " + file + ": " + e.what());
  }
  if (!terminated) {
    throw qm_corrupt("message " + file + " is truncated");
  }
  return m;
}

bool is_msg_file(const std::string &name) {
  return !name.empty() && name[0] != '.';
}

long now() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

kv default_qspace_meta(const std::string &qspace) {
  return {{"name", qspace}, {"ipckey", "0"}, {"pages", "0"}, {"errorq", ""}};
}

kv default_queue_meta() {
  return {{"order", "priority"}, {"retries", "0"}, {"retrydelay", "0"},
          {"hi", "100m"},       {"lo", "0m"},      {"cmd", ""}};
}

void ensure_queue(const std::string &qspace, const std::string &qname) {
  auto qdir = queue_dir(qspace, qname);
  std::error_code ec;
  fs::create_directories(qdir, ec);
  if (ec) {
    throw std::system_error(ec, "create queue " + qdir.string());
  }
  auto meta = qdir / META_FILE;
  if (!fs::exists(meta)) {
    write_meta(meta, default_queue_meta());
    fsync_dir(qdir);
  }
}

std::vector<std::string> scan_msg_ids(const fs::path &qdir) {
  std::vector<std::string> ids;
  for (const auto &e : fs::directory_iterator(qdir)) {
    if (fs::is_regular_file(e.path()) && is_msg_file(e.path().filename().string())) {
      ids.push_back(e.path().filename().string());
    }
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

long seq_no(const std::string &id) {
  auto dot = id.find('.');
  return dot == std::string::npos ? 0 : std::stol(id.substr(dot + 1));
}

long next_seq(const std::vector<std::string> &ids) {
  long seq = 0;
  for (const auto &id : ids) {
    seq = std::max(seq, seq_no(id));
  }
  return seq + 1;
}

void move_to_queue(const std::string &qspace, const fs::path &qdir,
                   const msg &m, const std::string &destination) {
  if (destination.empty()) {
    fs::remove(qdir / m.id);
    return;
  }
  ensure_queue(qspace, destination);
  auto to = queue_dir(qspace, destination);
  fs::rename(qdir / m.id, to / m.id);
  fsync_dir(to);
}

void move_to_failureq(const std::string &qspace, const fs::path &qdir,
                      const msg &m) {
  move_to_queue(qspace, qdir, m, m.failureq);
}

// a corrupt message file leaves the live set: renamed to a dot-prefixed
// name the scans skip, kept on disk for the operator to inspect
void quarantine(const fs::path &qdir, const std::string &id,
                const std::string &why) {
  std::error_code ec;
  fs::rename(qdir / id, qdir / (".bad-" + id), ec);
  userlog("corrupt queue message %s quarantined: %s", id.c_str(),
          why.c_str());
  if (!ec) {
    fsync_dir(qdir);
  }
}

// Returns false if the message is not visible now (wrong id/corrid, not
// yet available); messages past expiry are moved to the failure queue and
// skipped.
bool visible(const std::string &qspace, const fs::path &qdir,
             const std::string &id, const TPQCTL *ctl, msg *out) {
  auto m = read_msg(qdir / id, true);
  if (ctl != nullptr) {
    if ((ctl->flags & TPQGETBYMSGID) != 0 &&
        id != std::string(ctl->msgid, fux::strnlen(ctl->msgid, TMMSGIDLEN))) {
      return false;
    }
    if ((ctl->flags & TPQGETBYCORRID) != 0) {
      std::string want(ctl->corrid, fux::strnlen(ctl->corrid, TMCORRIDLEN));
      if (m.corrid != want) {
        return false;
      }
    }
  }
  long t = now();
  if (m.deqtime > t) {
    return false;
  }
  // an expired message moves to its failure queue - unless it already
  // sits there (the move keeps the original expiry, which must not
  // retrigger on the failure queue itself)
  if (m.exptime != 0 && m.exptime <= t &&
      qdir.filename() != m.failureq) {
    move_to_failureq(qspace, qdir, m);
    fsync_dir(qdir);
    return false;
  }
  *out = std::move(m);
  return true;
}

}  // namespace

void fsync_dir(const fs::path &dir) {
  int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY);
  if (fd == -1) {
    throw std::system_error(errno, std::system_category(), "open dir");
  }
  if (fsync(fd) == -1) {
    int err = errno;
    close(fd);
    // AIX rejects fsync on read-only fds (EISDIR blocks O_RDWR opens), so
    // directory entry durability is best-effort there; queue files are
    // fsync'd separately after every write.
    if (err == EBADF || err == EINVAL || err == EACCES || err == EPERM ||
        err == ENOTSUP) {
      return;
    }
    throw std::system_error(err, std::system_category(), "fsync dir");
  }
  close(fd);
}

msg read_msg(const fs::path &file, bool with_payload) {
  struct stat st;
  if (stat(file.c_str(), &st) == -1) {
    throw std::system_error(errno, std::system_category(),
                            "stat " + file.string());
  }
  std::string content(st.st_size, '\0');
  int fd = open(file.c_str(), O_RDONLY);
  if (fd == -1) {
    throw std::system_error(errno, std::system_category(),
                            "open " + file.string());
  }
  size_t off = 0;
  while (off < content.size()) {
    ssize_t n = read(fd, &content[off], content.size() - off);
    if (n <= 0) break;
    off += n;
  }
  close(fd);
  return parse(file.filename().string(), content, with_payload);
}

void write_msg(const fs::path &file, const msg &m) {
  std::string content = serialize(m);
  content += m.payload;
  int fd = open(file.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
  if (fd == -1) {
    throw std::system_error(errno, std::system_category(), "open msg");
  }
  write_all(fd, content.data(), content.size());
  fsync(fd);
  close(fd);
}

void validate_qspace_name(const std::string &name) {
  validate_name(name, TMQSNAMELEN, "queue space");
}

void validate_queue_name(const std::string &name) {
  validate_name(name, TMQNAMELEN, "queue");
}

fs::path qmconfig() {
  auto value = std::getenv("QMCONFIG");
  if (value == nullptr || *value == '\0') {
    throw qm_error(QMEINVAL, "QMCONFIG environment variable not set");
  }
  return fs::path(value);
}

fs::path qspace_dir(const std::string &qspace) {
  validate_qspace_name(qspace);
  return qmconfig() / qspace;
}

fs::path queue_dir(const std::string &qspace, const std::string &qname) {
  validate_queue_name(qname);
  return qspace_dir(qspace) / qname;
}

kv read_meta(const fs::path &file) {
  kv meta;
  std::ifstream in(file.c_str());
  std::string line;
  while (std::getline(in, line)) {
    auto pos = line.find('=');
    if (pos != std::string::npos) {
      meta[line.substr(0, pos)] = line.substr(pos + 1);
    }
  }
  return meta;
}

void write_meta(const fs::path &file, const kv &meta) {
  std::string tmp = file.string() + TMP_PREFIX;
  int fd = open(tmp.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
  if (fd == -1) {
    throw std::system_error(errno, std::system_category(), "open meta");
  }
  for (const auto &[k, v] : meta) {
    write_all(fd, k.c_str(), k.size());
    write_all(fd, "=", 1);
    write_all(fd, v.c_str(), v.size());
    write_all(fd, "\n", 1);
  }
  fsync(fd);
  close(fd);
  fs::rename(tmp, file);
  fsync_dir(file.parent_path());
}

void create_qspace(const std::string &qspace, const kv &meta) {
  auto dir = qspace_dir(qspace);
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) {
    throw std::system_error(ec, "create queue space " + dir.string());
  }
  write_meta(dir / META_FILE, meta);
}

void remove_qspace(const std::string &qspace) {
  auto dir = qspace_dir(qspace);
  if (!fs::exists(dir)) {
    throw qm_error(QMEBADQUEUE, "queue space " + qspace + " does not exist");
  }
  fs::remove_all(dir);
  fsync_dir(qmconfig());
}

void create_queue(const std::string &qspace, const std::string &qname,
                  const kv &meta) {
  validate_queue_name(qname);
  auto qsdir = qspace_dir(qspace);
  if (!fs::exists(qsdir / META_FILE)) {
    create_qspace(qspace, default_qspace_meta(qspace));
  }
  auto qdir = qsdir / qname;
  std::error_code ec;
  fs::create_directories(qdir, ec);
  if (ec) {
    throw std::system_error(ec, "create queue " + qdir.string());
  }
  write_meta(qdir / META_FILE, meta);
}

void remove_queue(const std::string &qspace, const std::string &qname) {
  auto qdir = queue_dir(qspace, qname);
  if (!fs::exists(qdir)) {
    throw qm_error(QMEBADQUEUE, "queue " + qname + " does not exist");
  }
  fs::remove_all(qdir);
  fsync_dir(qspace_dir(qspace));
}

void rename_queue(const std::string &qspace, const std::string &from,
                  const std::string &to) {
  auto fromdir = queue_dir(qspace, from);
  if (!fs::exists(fromdir)) {
    throw qm_error(QMEBADQUEUE, "queue " + from + " does not exist");
  }
  fs::rename(fromdir, queue_dir(qspace, to));
  fsync_dir(qspace_dir(qspace));
}

void check_capacity(const std::string &qspace) {
  auto meta = read_meta(qspace_dir(qspace) / META_FILE);
  auto limit = atol(meta["messages"].c_str());
  if (limit <= 0) return;
  long count = 0;
  for (const auto &queue : list_queues(qspace)) {
    count += scan_msg_ids(queue_dir(qspace, queue)).size();
  }
  if (count >= limit) {
    throw qm_error(QMENOSPACE, "queue space message limit reached");
  }
}

std::string enqueue(const std::string &qspace, const std::string &qname,
                    const TPQCTL *ctl, const std::string &payload) {
  auto qdir = queue_dir(qspace, qname);
  ensure_queue(qspace, qname);

  flock_guard lock(qdir / LOCK_FILE, true);
  check_capacity(qspace);

  msg m;
  m.enqtime = now();
  long priority = 50;
  if (ctl != nullptr) {
    if ((ctl->flags & TPQPRIORITY) != 0) {
      priority = ctl->priority;
      if (priority < 1 || priority > 100) {
        throw qm_error(QMEINVAL, "priority must be in range 1-100");
      }
    }
    if ((ctl->flags & TPQTOP) != 0) {
      priority = 0;
    }
    if ((ctl->flags & TPQCORRID) != 0) {
      m.corrid.assign(ctl->corrid, fux::strnlen(ctl->corrid, TMCORRIDLEN));
    }
    if ((ctl->flags & TPQREPLYQ) != 0) {
      m.replyq = ctl->replyqueue;
    }
    if ((ctl->flags & TPQFAILUREQ) != 0) {
      m.failureq = ctl->failurequeue;
    }
    if ((ctl->flags & TPQTIME_ABS) != 0) {
      m.deqtime = ctl->deq_time;
    } else if ((ctl->flags & TPQTIME_REL) != 0) {
      m.deqtime = now() + ctl->deq_time;
    }
    if ((ctl->flags & TPQEXPTIME_ABS) != 0) {
      m.exptime = ctl->exp_time;
    } else if ((ctl->flags & TPQEXPTIME_REL) != 0) {
      m.exptime = now() + ctl->exp_time;
    } else if ((ctl->flags & TPQEXPTIME_NONE) != 0) {
      m.exptime = 0;  // never expires
    }
    // fuxedo queues are always persistent: the QoS selectors are
    // validated and then satisfied by the one policy there is
    if ((ctl->flags & TPQDELIVERYQOS) != 0 &&
        ctl->delivery_qos != TPQQOSDEFAULTPERSIST &&
        ctl->delivery_qos != TPQQOSPERSISTENT &&
        ctl->delivery_qos != TPQQOSNONPERSISTENT) {
      throw qm_error(QMEINVAL, "invalid delivery quality of service");
    }
    if ((ctl->flags & TPQREPLYQOS) != 0 &&
        ctl->reply_qos != TPQQOSDEFAULTPERSIST &&
        ctl->reply_qos != TPQQOSPERSISTENT &&
        ctl->reply_qos != TPQQOSNONPERSISTENT) {
      throw qm_error(QMEINVAL, "invalid reply quality of service");
    }
  }
  m.priority = priority;

  auto ids = scan_msg_ids(qdir);
  long seq = next_seq(ids);
  char idbuf[64];
  snprintf(idbuf, sizeof(idbuf), "%03ld.%016ld", priority, seq);
  m.id = idbuf;

  std::string content = serialize(m);
  content += payload;

  auto tmp = qdir / (TMP_PREFIX + m.id);
  int fd = open(tmp.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
  if (fd == -1) {
    throw std::system_error(errno, std::system_category(), "open msg");
  }
  write_all(fd, content.data(), content.size());
  fsync(fd);
  close(fd);
  fs::rename(tmp, qdir / m.id);
  fsync_dir(qdir);
  return m.id;
}


fs::path tx_dir(const std::string &qspace, const std::string &gtrid) {
  return qspace_dir(qspace) / ".tx" / gtrid;
}

std::string stage_enqueue(const std::string &qspace, const std::string &qname,
                          const TPQCTL *ctl, const std::string &payload,
                          const std::string &gtrid) {
  ensure_queue(qspace, qname);
  auto dir = tx_dir(qspace, gtrid);
  fs::create_directories(dir);
  flock_guard lock(queue_dir(qspace, qname) / LOCK_FILE, true);
  check_capacity(qspace);

  msg m;
  m.enqtime = now();
  long priority = 50;
  if (ctl != nullptr) {
    if ((ctl->flags & TPQPRIORITY) != 0) {
      priority = ctl->priority;
    }
    if ((ctl->flags & TPQTOP) != 0) {
      priority = 0;
    }
    if ((ctl->flags & TPQCORRID) != 0) {
      m.corrid.assign(ctl->corrid, fux::strnlen(ctl->corrid, TMCORRIDLEN));
    }
    if ((ctl->flags & TPQREPLYQ) != 0) {
      m.replyq = ctl->replyqueue;
    }
    if ((ctl->flags & TPQFAILUREQ) != 0) {
      m.failureq = ctl->failurequeue;
    }
    if ((ctl->flags & TPQTIME_ABS) != 0) {
      m.deqtime = ctl->deq_time;
    } else if ((ctl->flags & TPQTIME_REL) != 0) {
      m.deqtime = now() + ctl->deq_time;
    }
    if ((ctl->flags & TPQEXPTIME_ABS) != 0) {
      m.exptime = ctl->exp_time;
    } else if ((ctl->flags & TPQEXPTIME_REL) != 0) {
      m.exptime = now() + ctl->exp_time;
    } else if ((ctl->flags & TPQEXPTIME_NONE) != 0) {
      m.exptime = 0;  // never expires
    } else if ((ctl->flags & TPQEXPTIME_NONE) != 0) {
      m.exptime = 0;  // never expires
    }
    // fuxedo queues are always persistent: the QoS selectors are
    // validated and then satisfied by the one policy there is
    if ((ctl->flags & TPQDELIVERYQOS) != 0 &&
        ctl->delivery_qos != TPQQOSDEFAULTPERSIST &&
        ctl->delivery_qos != TPQQOSPERSISTENT &&
        ctl->delivery_qos != TPQQOSNONPERSISTENT) {
      throw qm_error(QMEINVAL, "invalid delivery quality of service");
    }
    if ((ctl->flags & TPQREPLYQOS) != 0 &&
        ctl->reply_qos != TPQQOSDEFAULTPERSIST &&
        ctl->reply_qos != TPQQOSPERSISTENT &&
        ctl->reply_qos != TPQQOSNONPERSISTENT) {
      throw qm_error(QMEINVAL, "invalid reply quality of service");
    }
  }
  m.priority = priority;

  auto ids = scan_msg_ids(queue_dir(qspace, qname));
  auto prefix = "enq_" + qname + "_";
  for (const auto &entry : fs::directory_iterator(dir)) {
    auto name = entry.path().filename().string();
    if (name.rfind(prefix, 0) == 0) {
      ids.push_back(name.substr(prefix.size()));
    }
  }
  char idbuf[64];
  snprintf(idbuf, sizeof(idbuf), "%03ld.%016ld", priority, next_seq(ids));
  m.id = idbuf;

  m.payload = payload;
  auto target = dir / ("enq_" + qname + "_" + m.id);
  write_msg(target, m);
  fsync_dir(dir);
  return m.id;
}

void stage_dequeue(const std::string &qspace, const std::string &qname,
                   const std::string &msgid, const std::string &gtrid) {
  auto dir = tx_dir(qspace, gtrid);
  fs::create_directories(dir);
  auto from = queue_dir(qspace, qname) / msgid;
  auto to = dir / ("deq_" + qname + "_" + msgid);
  fs::rename(from, to);
  fsync_dir(dir);
  fsync_dir(queue_dir(qspace, qname));
}

dequeue_result dequeue(const std::string &qspace, const std::string &qname,
                       const TPQCTL *ctl, bool peek, long wait_ms) {
  auto qdir = queue_dir(qspace, qname);
  if (!fs::exists(qdir)) {
    throw qm_error(QMEBADQUEUE, "queue " + qname + " does not exist");
  }

  auto deadline = std::chrono::steady_clock::now() +
                  std::chrono::milliseconds(wait_ms);
  for (;;) {
    {
      flock_guard lock(qdir / LOCK_FILE, true);
      auto ids = scan_msg_ids(qdir);
      std::vector<msg> available;
      for (const auto &id : ids) {
        msg m;
        try {
          if (visible(qspace, qdir, id, ctl, &m)) {
            available.push_back(std::move(m));
          }
        } catch (const qm_corrupt &e) {
          quarantine(qdir, id, e.what());
        }
      }
      if (!available.empty()) {
        auto meta = read_meta(qdir / META_FILE);
        auto order = meta.find("order");
        auto policy = order == meta.end() ? "priority" : order->second;
        auto selected = available.begin();
        if (policy == "lifo") {
          selected = std::max_element(
              available.begin(), available.end(),
              [](const msg &a, const msg &b) {
                return seq_no(a.id) < seq_no(b.id);
              });
        } else {
          selected = std::min_element(
              available.begin(), available.end(),
              [&](const msg &a, const msg &b) {
                if (policy == "priority" && a.priority != b.priority) {
                  if ((a.priority == 0) != (b.priority == 0)) {
                    return a.priority == 0;
                  }
                  return a.priority > b.priority;
                }
                if (policy == "time" && a.deqtime != b.deqtime) {
                  return a.deqtime < b.deqtime;
                }
                return seq_no(a.id) < seq_no(b.id);
              });
        }
        dequeue_result result;
        result.found = true;
        result.m = std::move(*selected);
        if (!peek) {
          fs::remove(qdir / result.m.id);
          fsync_dir(qdir);
        }
        return result;
      }
    }
    if (wait_ms <= 0 || std::chrono::steady_clock::now() >= deadline) {
      return {};
    }
    // one-second quantum, like the platform's queue servers
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
}

bool delete_msg(const std::string &qspace, const std::string &qname,
                const std::string &id) {
  auto qdir = queue_dir(qspace, qname);
  if (!is_msg_file(id)) {
    return false;
  }
  flock_guard lock(qdir / LOCK_FILE, true);
  std::error_code ec;
  return fs::remove(qdir / id, ec) && !ec;
}

std::vector<msg> list_msgs(const std::string &qspace, const std::string &qname,
                           bool with_payload) {
  auto qdir = queue_dir(qspace, qname);
  if (!fs::exists(qdir)) {
    throw qm_error(QMEBADQUEUE, "queue " + qname + " does not exist");
  }
  flock_guard lock(qdir / LOCK_FILE, false);
  std::vector<msg> out;
  for (const auto &id : scan_msg_ids(qdir)) {
    try {
      out.push_back(read_msg(qdir / id, with_payload));
    } catch (qm_error &) {
      // expired while listing
    } catch (const qm_corrupt &e) {
      quarantine(qdir, id, e.what());
    }
  }
  return out;
}

std::vector<std::string> list_queues(const std::string &qspace) {
  auto qsdir = qspace_dir(qspace);
  if (!fs::exists(qsdir)) {
    throw qm_error(QMEBADQUEUE, "queue space " + qspace + " does not exist");
  }
  std::vector<std::string> out;
  for (const auto &e : fs::directory_iterator(qsdir)) {
    if (fs::is_directory(e.path()) && e.path().filename().string()[0] != '.') {
      out.push_back(e.path().filename().string());
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

std::vector<std::string> list_qspaces() {
  auto root = qmconfig();
  std::vector<std::string> out;
  for (const auto &e : fs::directory_iterator(root)) {
    if (fs::is_directory(e.path()) && e.path().filename().string()[0] != '.') {
      out.push_back(e.path().filename().string());
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

long purge_expired(const std::string &qspace, const std::string &qname) {
  auto qdir = queue_dir(qspace, qname);
  if (!fs::exists(qdir)) {
    return 0;
  }
  flock_guard lock(qdir / LOCK_FILE, true);
  long purged = 0;
  long t = now();
  for (const auto &id : scan_msg_ids(qdir)) {
    msg m;
    try {
      m = read_msg(qdir / id, false);
    } catch (const qm_corrupt &e) {
      quarantine(qdir, id, e.what());
      continue;
    }
    if (m.exptime != 0 && m.exptime <= t) {
      move_to_failureq(qspace, qdir, m);
      purged++;
    }
  }
  if (purged > 0) {
    fsync_dir(qdir);
  }
  return purged;
}

}  // namespace fux::qm

// ---- XA resource manager for the /Q device (was qmxa.cpp) ----
using namespace fux::qm;


// XA resource manager for the file-based /Q device. Operations performed
// under a global transaction are staged in
//   <device>/<qspace>/.tx/<gtrid>/
// as enq_<queue>_<msgid> / deq_<queue>_<msgid> files. prepare fsyncs the
// staging area; commit applies the staged effects; rollback undoes them.
// After a crash, staged directories left behind are in-doubt branches and
// are resolved by the recovery scan against the TLOG.

static fs::path g_base;

static fs::path txdir(const XID *xid) {
  XID gtrid = *xid;
  gtrid.bqual_length = 0;
  return g_base / ".tx" / fux::to_string(&gtrid);
}

static int xa_open(char *xa_info, int, long) {
  if (xa_info == nullptr) {
    return TMER_INVAL;
  }
  FUX_PROBE1(qm__open, xa_info);
  auto parts = fux::split(xa_info, ":");
  if (parts.size() != 2) {
    userlog("Require DEVICE:QSPACE in OPENINFO");
    return XAER_INVAL;
  }
  if (!fs::is_directory(parts[0])) {
    userlog("DEVICE %s must be a directory", parts[0].c_str());
    return XAER_INVAL;
  }
  g_base = fs::path(parts[0]) / parts[1];
  if (!fs::is_directory(g_base)) {
    userlog("QSPACE %s must exist under %s", parts[1].c_str(),
            parts[0].c_str());
    return XAER_INVAL;
  }
  return XA_OK;
}

static int xa_close(char *, int, long) { return XA_OK; }
static int xa_start(XID *, int, long) { return XA_OK; }
static int xa_end(XID *, int, long) { return XA_OK; }

static int xa_prepare(XID *xid, int, long) {
  auto gtrid = fux::to_string(xid);
  FUX_PROBE1(qm__prepare, gtrid.c_str());
  auto dir = txdir(xid);
  if (!fs::is_directory(dir)) {
    return XA_RDONLY;
  }
  if (fs::is_empty(dir)) {
    return XA_RDONLY;
  }
  // fsync staged files so a commit decision can be replayed after a crash
  for (auto &p : fs::directory_iterator(dir)) {
    int fd = ::open(p.path().c_str(), O_RDONLY);
    if (fd != -1) {
      fsync(fd);
      close(fd);
    }
  }
  FUX_PROBE1(qm__prepare_return, XA_OK);
  return XA_OK;
}

static void rollback_dequeue(const fs::path &base, const fs::path &home,
                             const fs::path &staged) {
  auto m = read_msg(staged, true);
  auto meta = read_meta(home.parent_path() / META_FILE);
  auto retries = atol(meta["retries"].c_str());
  auto delay = atol(meta["retrydelay"].c_str());
  m.retrycnt++;
  // retries 0 means unlimited, not "drop on the first abort"
  if (retries > 0 && m.retrycnt > retries) {
    auto qspace = base.filename().string();
    auto qspace_meta = read_meta(base / META_FILE);
    auto destination = qspace_meta["errorq"];
    if (destination.empty()) destination = m.failureq;
    write_msg(staged, m);
    move_to_queue(qspace, staged.parent_path(), m, destination);
  } else {
    m.deqtime = delay > 0 ? now() + delay : 0;
    write_msg(staged, m);
    fs::rename(staged, home);
  }
  fsync_dir(staged.parent_path());
  fsync_dir(home.parent_path());
}

// Applies or undoes the staged effects. Returns false when the staging
// directory is missing (nothing to do).
static bool apply(XID *xid, bool commit) {
  auto dir = txdir(xid);
  if (!fs::is_directory(dir)) {
    return false;
  }
  for (auto &p : fs::directory_iterator(dir)) {
    try {
      auto name = p.path().filename().string();
      if (name.rfind("enq_", 0) == 0) {
        auto rest = name.substr(4);
        auto sep = rest.find('_');
        auto target = g_base / rest.substr(0, sep) / rest.substr(sep + 1);
        if (commit) {
          fs::rename(p.path(), target);
        } else {
          fs::remove(p.path());
        }
      } else if (name.rfind("deq_", 0) == 0) {
        auto rest = name.substr(4);
        auto sep = rest.find('_');
        auto home = g_base / rest.substr(0, sep) / rest.substr(sep + 1);
        if (commit) {
          fs::remove(p.path());
        } else {
          rollback_dequeue(g_base, home, p.path());
        }
      }
    } catch (const fs::filesystem_error &) {
      // a concurrent recovery may have applied the same effect; both
      // commit and rollback are idempotent here
    }
  }
  fs::remove_all(dir);
  return true;
}

namespace fux::qm {
bool qm_branch_staged_empty(const XID *xid) {
  auto dir = txdir(xid);
  std::error_code ec;
  return fs::is_directory(dir, ec) && fs::is_empty(dir, ec);
}
}  // namespace fux::qm

static int xa_commit(XID *xid, int, long) {
  FUX_PROBE1(qm__commit, fux::to_string(xid).c_str());
  apply(xid, true);
  return XA_OK;
}

static int xa_rollback(XID *xid, int, long) {
  FUX_PROBE1(qm__rollback, fux::to_string(xid).c_str());
  apply(xid, false);
  return XA_OK;
}

static int xa_complete(int *, int *, int, long) { return XA_OK; }
static int xa_forget(XID *, int, long) { return XA_OK; }

static int xa_recover(XID *xids, long count, int, long) {
  // staged directories are the in-doubt branches of this resource
  auto txroot = g_base / ".tx";
  if (!fs::is_directory(txroot)) {
    return 0;
  }
  int n = 0;
  for (auto &p : fs::directory_iterator(txroot)) {
    if (!fs::is_directory(p.path()) || n >= count) {
      continue;
    }
    try {
      xids[n++] = fux::to_xid(p.path().filename().string());
    } catch (const std::exception &) {
      userlog("skipping unparseable tlog staging dir %s",
              p.path().filename().string().c_str());
    }
  }
  FUX_PROBE1(qm__recover, n);
  return n;
}

extern "C" {
struct xa_switch_t tuxq_switch {
  "TUXEDO/QM", TMNOFLAGS, 0, xa_open, xa_close, xa_start, xa_end, xa_rollback,
      xa_prepare, xa_commit, xa_recover, xa_forget, xa_complete
};
}
