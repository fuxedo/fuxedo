// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <userlog.h>

#include "config.h"

#if defined(_AIX) && defined(HAVE_PERFSTAT)
#include <libperfstat.h>
#endif

#include <stdarg.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <string>

#include "misc.h"

// Resolved from /proc/self/comm at first use; an application may still
// assign proc_name to override it (public contract from userlog.h).
static char proc_name_buf[64] = {};
char *proc_name = proc_name_buf;

static const char *proc_name_get() {
  if (proc_name != proc_name_buf) {
    return proc_name;
  }
#if defined(__sun)
  // no /proc/self/comm on Solaris; getexecname answers the exec'd path
  const char *exe = getexecname();
  if (exe != nullptr) {
    const char *base = strrchr(exe, '/');
    snprintf(proc_name_buf, sizeof(proc_name_buf), "%s",
             base != nullptr ? base + 1 : exe);
  }
#elif defined(_AIX)
  // AIX has no /proc/self, and /proc/<pid>/object/a.out is not a link
  // on every level, so neither the Linux nor the Solaris trick works.
  // Primary: libperfstat's kernel-side process name. Fallback: scan
  // the psinfo record for the argument vector's first word (the binary
  // time fields can themselves read as text, so that scan is only a
  // fallback: a ticking field once resolved the BBL as "OTHER").
#if defined(HAVE_PERFSTAT)
  {
    perfstat_id_t id;
    perfstat_process_t ps;
    snprintf(id.name, sizeof(id.name), "%d", static_cast<int>(getpid()));
    if (perfstat_process(&id, &ps, sizeof(ps), 1) == 1 &&
        ps.proc_name[0] != 0) {
      snprintf(proc_name_buf, sizeof(proc_name_buf), "%.*s",
               static_cast<int>(sizeof(proc_name_buf)) - 1, ps.proc_name);
    }
  }
#endif
  if (proc_name_buf[0] == 0) {
    // The psinfo record fills the exec-name region only on some exec
    // shapes; the argument vector's first word is always there, so scan
    // printable runs and basename their first token (absolute path beats
    // relative beats bare name, and the constant a.out object name is
    // never a process name).
    char pspath[64];
    snprintf(pspath, sizeof(pspath), "/proc/%d/psinfo",
             static_cast<int>(getpid()));
    FILE *f = fopen(pspath, "r");
    if (f != nullptr) {
      char b[4096];
      size_t n = fread(b, 1, sizeof(b) - 1, f);
      fclose(f);
      b[n] = 0;
      int best_score = 0;
      const char *best = nullptr;
      size_t best_len = 0;
      for (size_t i = 48; i < n; i++) {
        if (b[i] < 32 || b[i] > 126) {
          continue;
        }
        const size_t rs = i;
        size_t j = i;
        while (j < n && b[j] >= 32 && b[j] <= 126) {
          j++;
        }
        size_t te = rs;
        while (te < j && b[te] != ' ') {
          te++;
        }
        const char *tail = b + rs;
        size_t tlen = te - rs;
        for (size_t k = rs; k < te; k++) {
          if (b[k] == '/') {
            tail = b + k + 1;
            tlen = te - k - 1;
          }
        }
        i = j;
        if (tlen < 2 || tlen > 16 || memcmp(tail, "a.out", 5) == 0) {
          continue;
        }
        int s = b[rs] == '/' ? 3 : (tail != b + rs ? 2 : 1);
        if (s > best_score ||
            (s == best_score && s > 0 && tlen > best_len)) {
          best_score = s;
          best = tail;
          best_len = tlen;
        }
      }
      if (best != nullptr) {
        snprintf(proc_name_buf, sizeof(proc_name_buf), "%.*s",
                 static_cast<int>(
                     best_len < sizeof(proc_name_buf) - 1
                         ? best_len
                         : sizeof(proc_name_buf) - 1),
                 best);
      }
    }
  }
#else
  FILE *f = fopen("/proc/self/comm", "r");
  if (f != nullptr) {
    if (fgets(proc_name_buf, sizeof(proc_name_buf), f) != nullptr) {
      size_t n = strlen(proc_name_buf);
      if (n > 0 && proc_name_buf[n - 1] == '\n') {
        proc_name_buf[n - 1] = 0;
      }
    }
    fclose(f);
  }
#endif
  if (proc_name_buf[0] == 0) {
    strcpy(proc_name_buf, "unknown");
  }
  return proc_name_buf;
}

static std::string getname() {
  struct utsname buf;
  if (uname(&buf) == -1) {
    return "<unknown>";
  }
  return buf.nodename;
}

int userlog(const char *fmt, ...) {
  static std::string nodename = getname();

  auto ULOGPFX = fux::util::getenv("ULOGPFX", "ULOG");
  bool millisec = fux::util::getenv("ULOGMILLISEC", "n") == "y";

  struct timeval tv;
  struct tm timeinfo;

  gettimeofday(&tv, nullptr);
  localtime_r(&tv.tv_sec, &timeinfo);

  char logfile[FILENAME_MAX + 1];
  snprintf(logfile, sizeof(logfile), "%s.%02d%02d%02d", ULOGPFX.c_str(),
           timeinfo.tm_mon + 1, timeinfo.tm_mday, timeinfo.tm_year % 100);

  FILE *fout = fopen(logfile, "a");
  if (fout == nullptr) {
    return -1;
  }
  struct scope_exit {
    FILE *f;
    ~scope_exit() { fclose(f); }
  } close_fout{fout};

  char buf[BUFSIZ];
  ssize_t n;
  if (millisec) {
    n = snprintf(buf, sizeof(buf),
                 "%02d%02d%02d.%03d.%s!%s.%d: ", timeinfo.tm_hour,
                 timeinfo.tm_min, timeinfo.tm_sec, int(tv.tv_usec / 1000),
                 nodename.c_str(), proc_name_get(), getpid());
  } else {
    n = snprintf(buf, sizeof(buf), "%02d%02d%02d.%s!%s.%d: ", timeinfo.tm_hour,
                 timeinfo.tm_min, timeinfo.tm_sec, nodename.c_str(),
                 proc_name_get(), getpid());
  }

  va_list ap;
  va_start(ap, fmt);
  n += vsnprintf(buf + n, sizeof(buf) - n - 1, fmt, ap);
  va_end(ap);
  buf[n++] = '\n';
  buf[n] = 0;
  fwrite(buf, n, 1, fout);

  return 0;
}
