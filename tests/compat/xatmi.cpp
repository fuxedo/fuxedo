// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>

#include <Uunix.h>
#include <cerrno>
#include <cstring>
#include <unistd.h>
#include <xatmi.h>
#define DECONST(x) const_cast<char *>(x)

TEST_CASE("tpstrerror", "[xatmi]") {
  const char *table[] = {
      "",
      "TPEABORT - transaction cannot commit",
      "TPEBADDESC - bad communication descriptor",
      "TPEBLOCK - blocking condition found",
      "TPEINVAL - invalid arguments given",
      "TPELIMIT - a system limit has been reached",
      "TPENOENT - no entry found",
      "TPEOS - operating system error",
      "TPEPERM - bad permissions",
      "TPEPROTO - protocol error",
      "TPESVCERR - server error while handling request",
      "TPESVCFAIL - application level service failure",
      "TPESYSTEM - internal system error",
      "TPETIME - timeout occured",
      "TPETRAN - error starting transaction",
      "TPGOTSIG - signal received and TPSIGRSTRT not specified",
      "TPERMERR - resource manager error",
      "TPEITYPE - type and/or subtype do not match service's",
      "TPEOTYPE - type and/or subtype do not match buffer's or unknown",
      "TPERELEASE - invalid release",
      "TPEHAZARD - hazard exists that transaction heuristically completed",
      "TPEHEURISTIC - transaction heuristically completed",
      "TPEEVENT - event occurred",
      "TPEMATCH - service name cannot be advertised due to matching conflict",
      "TPEDIAGNOSTIC - function failed - check diagnostic value",
      "TPEMIB - Management Information Base access error",
      "TPENOSINGLETON  - service name is already advertised for the other server instance in the current domain",
      "TPENOSECONDARYRQ - service name is advertised on the secondary request queue of server , but the secondary request queue does not exist",
      "",
  };
  for (int err = 0; err <= 28; err++) {
    REQUIRE(strcmp(tpstrerror(err), table[err]) == 0);
  }
  REQUIRE(strlen(tpstrerror(666)) == 0);
}

TEST_CASE("tpstrerrordetail", "[xatmi]") {
  // exact strings, identical on 12.2.2 and 22.1.1
  const char *table[] = {
      "",
      "TPED_SVCTIMEOUT - Service timeout occured",
      "TPED_TERM - Terminated from the application",
      "TPED_NOUNSOLHANDLER - No unsolicited handler set by client",
      "TPED_NOCLIENT - Specified client does not exist",
      "TPED_DOMAINUNREACHABLE - Remote domain is unreachable",
      "TPED_CLIENTDISCONNECTED - Specified client is logged on, but "
      "currently disconnected",
      "TPED_PERM - No permission for the operation",
      "TPED_OTS_INTERNAL - Object Transaction System internal error",
      "TPED_INVALID_CERTIFICATE - Invalid security certificate",
      "TPED_INVALID_SIGNATURE - Invalid security signature",
      "TPED_DECRYPTION_FAILURE - Decryption failure",
      "TPED_INVALIDCONTEXT - Context terminated by another thread",
      "TPED_INVALID_XA_TRANSACTION - NO_XA option set but transaction "
      "attempted",
      "TPED_MBCONV - An error occurred during multibyte conversion",
      "TPED_DECUTCM_FAILURE - Decode user TCM failure",
      "TPED_GROUP_FORBIDDEN - Service offered only by forbidden RAC groups",
      "TPED_RDMA_MSGQDAEMON - RDMA Msgq_daemon failure",
      "TPED_RDMA_INVALIDQUEUE - Invalid RDMA queue",
      "TPED_RDMA_NOMEMORY - No memory to handle RDMA request",
  };
  for (long i = TPED_MINVAL; i < TPED_MAXVAL; i++) {
    REQUIRE(strcmp(tpstrerrordetail(i, 0), table[i]) == 0);
  }
  // out-of-range codes give an empty string, not NULL
  REQUIRE(strcmp(tpstrerrordetail(-1, 0), "") == 0);
  REQUIRE(strcmp(tpstrerrordetail(TPED_MAXVAL, 0), "") == 0);
  REQUIRE(strcmp(tpstrerrordetail(1000, 0), "") == 0);
  // nonzero flags give NULL
  REQUIRE(tpstrerrordetail(TPED_SVCTIMEOUT, 1) == nullptr);
  REQUIRE(tpstrerrordetail(TPED_SVCTIMEOUT, -1) == nullptr);
}

TEST_CASE("tperrordetail", "[xatmi]") {
  // argument must be 0; anything else reports -1
  REQUIRE(tperrordetail(1) == -1);
  REQUIRE(tperrordetail(-1) == -1);
  // no failure so far in this process: detail is 0
  REQUIRE(tperrordetail(0) == 0);
}

TEST_CASE("tpalloc", "[tp-memory]") {
  GIVEN("NULL type") {
    WHEN("tpalloc is called") {
      char *ptr = tpalloc(NULL, DECONST("*"), 666);
      THEN("error is returned") {
        REQUIRE(ptr == nullptr);
        REQUIRE(tperrno == TPEINVAL);
        REQUIRE(strlen(tpstrerror(tperrno)) > 1);
      }
    }
  }

  GIVEN("STRING type") {
    WHEN("tpalloc is called") {
      char *ptr = tpalloc(DECONST("STRING"), DECONST("*"), 666);
      THEN("it succeeds") { REQUIRE(ptr != nullptr); }
      THEN("memory is writable") { memset(ptr, 0, 666); }
    }
  }

  GIVEN("CARRAY type") {
    WHEN("tpalloc is called") {
      char *ptr = tpalloc(DECONST("CARRAY"), DECONST("*"), 10);
      THEN("it succeeds") { REQUIRE(ptr != nullptr); }
      THEN("memory is writable") { memset(ptr, 0, 10); }
    }
  }

  GIVEN("any type (CARRAY in this case)") {
    WHEN("tpalloc is called") {
      char *ptr = tpalloc(DECONST("CARRAY"), DECONST("*"), 666);
      THEN("returns a buffer aligned on long workd") {
        REQUIRE(((long)ptr % sizeof(long)) == 0);
      }
    }
  }

  GIVEN("FOOBAR type") {
    WHEN("tpalloc is called") {
      char *ptr = tpalloc(DECONST("FOOBAR"), DECONST("*"), 666);
      THEN("error is returned") {
        REQUIRE(ptr == nullptr);
        REQUIRE(tperrno == TPENOENT);
        REQUIRE(strlen(tpstrerror(tperrno)) > 1);
      }
    }
  }
}

TEST_CASE("tptypes", "[tp-memory]") {
  GIVEN("NULL buffer") {
    char *ptr = NULL;
    WHEN("tptypes is called") {
      char type[8];
      char subtype[16];
      THEN("error is returned") {
        REQUIRE(tptypes(ptr, type, subtype) == -1);
        REQUIRE(tperrno == TPEINVAL);
        REQUIRE(strlen(tpstrerror(tperrno)) > 1);
      }
    }
  }

  GIVEN("STRING buffer") {
    char *ptr = tpalloc(DECONST("STRING"), DECONST("*"), 666);
    WHEN("tptypes is called") {
      char type[8];
      char subtype[16];
      THEN("STRING type is returned") {
        REQUIRE(tptypes(ptr, type, subtype) != -1);
        REQUIRE(strcmp(type, "STRING") == 0);
        REQUIRE(strcmp(subtype, "*") == 0);
      }
    }
  }
}

TEST_CASE("tprealloc inputs", "[tp-memory]") {
  GIVEN("NULL buffer") {
    char *ptr = NULL;
    WHEN("tprealloc is called") {
      THEN("error is returned") {
        REQUIRE(tprealloc(ptr, 100) == nullptr);
        REQUIRE(tperrno == TPEINVAL);
        REQUIRE(strlen(tpstrerror(tperrno)) > 1);
      }
    }
  }
  GIVEN("invalid buffer") {
    char tmp[128];
    memset(tmp, 0, sizeof(tmp));
    char *ptr = &tmp[64];
    WHEN("tprealloc is called") {
      THEN("error is returned") {
        REQUIRE(tprealloc(ptr, 100) == nullptr);
        REQUIRE(tperrno == TPENOENT);
        REQUIRE(strlen(tpstrerror(tperrno)) > 1);
      }
    }
  }
}

TEST_CASE("tperrno is reset by the buffer family and stale elsewhere",
          "[xatmi]") {
  // the pattern this pins: applications save tperrno after a failed
  // call before any cleanup because the next tp* call may clear it
  // (probed on 12.2.2: tpalloc/tpstrerror/the FML family leave it
  // stale; tpfree/tprealloc reset it on success)
  char *sndbuf = tpalloc(const_cast<char *>("STRING"), nullptr, 16);
  REQUIRE(sndbuf != nullptr);
  strcpy(sndbuf, "hi");
  char *rcvbuf = tpalloc(const_cast<char *>("STRING"), nullptr, 16);
  REQUIRE(rcvbuf != nullptr);

  // no session: fuxedo surfaces the context failure as TPESYSTEM
  // through the exception boundary, Oracle leaves tperrno untouched
  // (both pinned in flags.cpp); either answer seeds the matrix
  long rlen = 16;
  REQUIRE(tpcall(const_cast<char *>("no_such_service_x"), sndbuf, 0, &rcvbuf,
                 &rlen, 0) == -1);
  const int call_err = tperrno;
  REQUIRE((call_err == TPESYSTEM || call_err == 0));

  // tpalloc succeeds and leaves the stale error in place
  char *extra = tpalloc(const_cast<char *>("STRING"), nullptr, 8);
  REQUIRE(extra != nullptr);
  REQUIRE(tperrno == call_err);

  // the FML32 family does not touch tperrno either
  auto *fb = Falloc32(8, 512);
  REQUIRE(fb != nullptr);
  long v = 1;
  REQUIRE(Fadd32(fb, Fmkfldid32(FLD_LONG, 160),
                 reinterpret_cast<char *>(&v), 0) == 1);
  REQUIRE(tperrno == call_err);

  // tprealloc resets it on success
  char *grown = tprealloc(sndbuf, 32);
  REQUIRE(grown != nullptr);
  REQUIRE(tperrno == 0);

  // ...and a fresh error survives until the next buffer call
  REQUIRE(tpcall(const_cast<char *>("no_such_service_x"), grown, 0, &rcvbuf,
                 &rlen, 0) == -1);
  REQUIRE(tperrno == call_err);
  // saving before tpfree is the only way to keep it
  int saved = tperrno;
  tpfree(grown);
  REQUIRE(saved == call_err);
  REQUIRE(tperrno == 0);

  tpfree(rcvbuf);
  tpfree(extra);
  Ffree32(fb);
}

TEST_CASE("tuxenv family round trips", "[xatmi]") {
  // tuxputenv/tuxgetenv: the platform's env API used by servers that
  // must not touch the process environment directly
  REQUIRE(tuxputenv(const_cast<char *>("FUX_TUXENV_PIN=roundtrip")) == 0);
  auto *val = tuxgetenv("FUX_TUXENV_PIN");
  REQUIRE(val != nullptr);
  REQUIRE(std::string(val) == "roundtrip");

  // malformed assignments are rejected
  REQUIRE(tuxputenv(const_cast<char *>("NO_EQUALS_SIGN")) == -1);
  REQUIRE(tuxputenv(const_cast<char *>("=EMPTYNAME")) == -1);

  // tuxreadenv loads NAME=VALUE lines, skipping comments and junk,
  // with an optional name prefix
  char path[] = "/tmp/tuxenv-XXXXXX";
  int fd = mkstemp(path);
  REQUIRE(fd != -1);
  const char *lines = "# a comment\n"
                      "\n"
                      "noequalsign\n"
                      "PIN_A=one\n"
                      "PIN_B=two\n";
  REQUIRE(write(fd, lines, strlen(lines)) == (ssize_t)strlen(lines));
  close(fd);
  REQUIRE(tuxreadenv(path, "FUX_") == 0);
  unlink(path);
  val = tuxgetenv("FUX_PIN_A");
  REQUIRE(val != nullptr);
  REQUIRE(std::string(val) == "one");
  REQUIRE(tuxgetenv("PIN_A") == nullptr);  // the prefix applied

  // a missing file fails
  REQUIRE(tuxreadenv("/tmp/no-such-env-file", nullptr) == -1);

  // Uunix_err records the current error for the caller, Ustrerror
  // renders it
  errno = ENOENT;
  Uunix_err(const_cast<char *>("probe"));
  REQUIRE(Uunixerr == ENOENT);
  REQUIRE(std::string(Ustrerror(ENOENT)).find("No such file") !=
          std::string::npos);
  unsetenv("FUX_TUXENV_PIN");
  unsetenv("FUX_PIN_A");
  unsetenv("FUX_PIN_B");
}
