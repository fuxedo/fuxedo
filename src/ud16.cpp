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

namespace {

struct kv {
  std::string name;
  std::string value;
};

void add(FBFR *fb, const kv &item) {
  auto id = Fldid(const_cast<char *>(item.name.c_str()));
  if (id == BADFLDID) {
    return;
  }
  const char *v = item.value.c_str();
  switch (Fldtype(id)) {
    case FLD_SHORT: {
      short s = static_cast<short>(atol(v));
      Fadd(fb, id, reinterpret_cast<char *>(&s), 0);
      break;
    }
    case FLD_LONG: {
      long l = atol(v);
      Fadd(fb, id, reinterpret_cast<char *>(&l), 0);
      break;
    }
    case FLD_CHAR: {
      char c = v[0];
      Fadd(fb, id, &c, 0);
      break;
    }
    case FLD_FLOAT: {
      float f = static_cast<float>(atof(v));
      Fadd(fb, id, reinterpret_cast<char *>(&f), 0);
      break;
    }
    case FLD_DOUBLE: {
      double d = atof(v);
      Fadd(fb, id, reinterpret_cast<char *>(&d), 0);
      break;
    }
    case FLD_CARRAY:
      Fadd(fb, id, const_cast<char *>(v), static_cast<FLDLEN>(item.value.size()));
      break;
    default:
      Fadd(fb, id, const_cast<char *>(v), 0);
      break;
  }
}

std::string field_value(char *at) {
  auto id = *reinterpret_cast<FLDID *>(at);
  auto len = *reinterpret_cast<FLDLEN *>(at + sizeof(FLDID));
  auto *value = at + sizeof(FLDID) + sizeof(FLDLEN);
  std::ostringstream os;
  switch (Fldtype(id)) {
    case FLD_SHORT:
      os << *reinterpret_cast<short *>(value);
      break;
    case FLD_LONG:
      os << *reinterpret_cast<long *>(value);
      break;
    case FLD_CHAR:
      os << *value;
      break;
    case FLD_FLOAT:
      os << *reinterpret_cast<float *>(value);
      break;
    case FLD_DOUBLE:
      os << *reinterpret_cast<double *>(value);
      break;
    default:
      os.write(value, len);
      break;
  }
  return os.str();
}

std::string field_name(FLDID id) {
  auto id32 = Fmkfldid32(Fldtype(id), Fldno(id));
  auto *n = Fname32(id32);
  if (n != nullptr) {
    return n;
  }
  return "#" + std::to_string(Fldno(id));
}

void print_field(char *at) {
  std::cout << field_name(*reinterpret_cast<FLDID *>(at)) << '\t'
            << field_value(at) << '\n';
}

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
  std::vector<kv> items;
  std::string line;
  auto process = [&]() {
    if (items.empty()) {
      return;
    }
    auto *fb = reinterpret_cast<FBFR *>(
        tpalloc(const_cast<char *>("FML"), nullptr, 8192));
    if (fb == nullptr) {
      std::cerr << "tpalloc FML failed " << tperrno << '\n';
      failures++;
      items.clear();
      return;
    }
    for (auto &item : items) {
      add(fb, item);
    }
    items.clear();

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
    if (noreply) {
      tpfree(reinterpret_cast<char *>(fb));
      tpfree(reply);
      return;
    }
    // print the reply buffer the same text way: walk it via Ffind
    // over id numbers and occurrences
    auto *rfb = reinterpret_cast<FBFR *>(reply);
    for (long no = 1; !noprint && no < 8192; no++) {
      for (int type = 0; type <= FLD_CARRAY; type++) {
        auto id = Fmkfldid(type, no);
        FLDOCC occ = 0;
        while (Ffind(rfb, id, occ, nullptr) != nullptr) {
          FLDLEN len = 0;
          auto *at = Ffind(rfb, id, occ, &len);
          // the record header sits right before the value
          print_field(at - sizeof(FLDID) - sizeof(FLDLEN));
          kv item;
          item.name = field_name(id);
          item.value = field_value(at - sizeof(FLDID) - sizeof(FLDLEN));
          items.push_back(std::move(item));
          occ++;
        }
      }
    }
    std::cout << '\n';
    tpfree(reinterpret_cast<char *>(fb));
    tpfree(reply);
    if (delay > 0) {
      sleep(static_cast<unsigned int>(delay));
    }
  };

  // the current buffer is sent on every blank line; an "n" line starts
  // a new buffer; input pending at EOF is dropped
  while (std::getline(std::cin, line)) {
    if (error_limit > 0 && failures >= error_limit) {
      break;
    }
    if (line.empty() || line == "\r") {
      process();
      continue;
    }
    if (line == "n") {
      items.clear();
      continue;
    }
    if (line[0] == '#') {
      continue;
    }
    auto sep = line.find_first_of("\t ");
    if (sep == std::string::npos) {
      continue;
    }
    auto end = line.find_last_not_of(" \t\r");
    kv item;
    item.name = line.substr(0, sep);
    item.value = line.substr(sep + 1, end - sep);
    items.push_back(std::move(item));
  }
  tpterm();
  return failures == 0 ? 0 : 1;
}
