// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// 16-bit ud(1): reads an FML16 buffer in Fprint text form from stdin,
// calls the service named by the SRVCNM field (or -s), and prints the
// reply the same way. The classic samples (bankapp populate) drive
// their services through this tool.

#include <atmi.h>
#include <fml.h>
#include <fml32.h>

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "extreader.h"
#include "fux.h"

namespace {

}  // namespace

static bool all_digits(const char *s) {
  if (*s == '\0') {
    return false;
  }
  for (; *s != '\0'; s++) {
    if (!isdigit(static_cast<unsigned char>(*s))) {
      return false;
    }
  }
  return true;
}

extern "C" int _ud_main(int argc, char **argv) {
  const char *svc = nullptr;
  long timeout = 0;
  long delay = 0;
  long sleeptime = 0;
  long error_limit = -1;
  long blocktime = 0;
  bool noreply = false;
  bool noprint = false;
  const char *usrname = nullptr;
  const char *cltname = nullptr;
  for (int i = 1; i < argc; i++) {
    auto arg = [&](const char *name) {
      return strcmp(argv[i], name) == 0 && i + 1 < argc;
    };
    if (arg("-s")) {
      // the platform's -s is the pre-first-call sleep; a non-numeric
      // value selects the service instead (fuxedo extension)
      auto v = argv[++i];
      if (all_digits(v)) {
        sleeptime = atol(v);
      } else {
        svc = v;
      }
    } else if (arg("-t")) {
      timeout = atol(argv[++i]);
    } else if (arg("-d")) {
      delay = atol(argv[++i]);
    } else if (arg("-e")) {
      error_limit = atol(argv[++i]);
    } else if (arg("-b")) {
      blocktime = atol(argv[++i]);
    } else if (arg("-U")) {
      usrname = argv[++i];
    } else if (arg("-C")) {
      cltname = argv[++i];
    } else if (arg("-u") || arg("-S") || arg("-E")) {
      i++;  // codeset, buffer size hint, environment label: no effect
    } else if (strcmp(argv[i], "-r") == 0) {
      noreply = true;
    } else if (strcmp(argv[i], "-p") == 0) {
      noprint = true;
    } else if (strcmp(argv[i], "-n") == 0) {
      // accepted for compatibility; no effect
    }
  }
  TPINIT tpinitrec = {};
  TPINIT *tpinitp = nullptr;
  if (usrname != nullptr || cltname != nullptr) {
    if (usrname != nullptr) {
      std::strncpy(tpinitrec.usrname, usrname, MAXTIDENT);
      tpinitrec.usrname[MAXTIDENT] = '\0';
    }
    if (cltname != nullptr) {
      std::strncpy(tpinitrec.cltname, cltname, MAXTIDENT);
      tpinitrec.cltname[MAXTIDENT] = '\0';
    }
    tpinitp = &tpinitrec;
  }
  if (tpinit(tpinitp) == -1) {
    std::cerr << "tpinit failed " << tperrno << '\n';
    return 1;
  }
  if (blocktime > 0) {
    tpsblktime(static_cast<int>(blocktime), TPBLK_ALL);
  }
  if (sleeptime > 0) {
    sleep(static_cast<unsigned int>(sleeptime));
  }

  int failures = 0;
  fux::fml32ptr acc;
  auto process = [&]() {
    auto *fb = reinterpret_cast<FBFR *>(
        tpalloc(const_cast<char *>("FML"), nullptr, 8192));
    if (fb == nullptr) {
      std::cerr << "tpalloc FML failed " << tperrno << '\n';
      failures++;
      return;
    }
    if (F32to16(fb, acc.ptr()) == -1) {
      std::cerr << "F32to16 failed\n";
      failures++;
      tpfree(reinterpret_cast<char *>(fb));
      return;
    }

    const char *target = svc;
    std::string srvnm;
    if (target == nullptr) {
      auto *v = Fvals(fb, Fldid(const_cast<char *>("SRVCNM")), 0);
      if (v == nullptr) {
        std::cerr << "no SRVCNM field and no -s\n";
        failures++;
        tpfree(reinterpret_cast<char *>(fb));
        return;
      }
      srvnm = v;
      target = srvnm.c_str();
    }

    if (!noprint) {
      Ffprint(fb, stdout);
    }
    if (timeout > 0) {
      tpbegin(timeout, 0);
    }
    char *reply = tpalloc(const_cast<char *>("FML"), nullptr, 8192);
    long rlen = 8192;
    bool ok;
    if (noreply) {
      ok = tpacall(const_cast<char *>(target), reinterpret_cast<char *>(fb),
                   0, TPNOFLAGS) != -1;
    } else {
      ok = tpcall(const_cast<char *>(target), reinterpret_cast<char *>(fb),
                  0, &reply, &rlen, 0) != -1;
    }
    if (!ok && tperrno != TPESVCFAIL) {
      std::cerr << "tpcall " << target << " failed " << tperrno << '\n';
      failures++;
      if (timeout > 0) {
        tpabort(0);
      }
      tpfree(reinterpret_cast<char *>(fb));
      tpfree(reply);
      return;
    }
    if (timeout > 0) {
      tpcommit(0);
    }
    if (!noreply) {
      if (!noprint) {
        Ffprint(reinterpret_cast<FBFR *>(reply), stdout);
      }
      Finit32(acc.ptr(), Fsizeof32(acc.ptr()));
      F16to32(acc.ptr(), reinterpret_cast<FBFR *>(reply));
      std::cout << '\n';
    }
    tpfree(reinterpret_cast<char *>(fb));
    tpfree(reply);
    if (delay > 0) {
      sleep(static_cast<unsigned int>(delay));
    }
  };

  try {
    extreader reader(stdin);
    while (reader.parse_ud(acc)) {
      process();
      if (error_limit > 0 && failures >= error_limit) {
        break;
      }
    }
  } catch (const extreader::unknown_field &) {
    std::cerr << "ud: unknown field name in input\n";
  } catch (const basic_parser_error &e) {
    std::cerr << "ud: " << e.what() << '\n';
  }
  tpterm();
  return failures == 0 ? 0 : 1;
}
