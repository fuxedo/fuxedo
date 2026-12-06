// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>

#include <xatmi.h>
#include <cstring>
#define DECONST(x) const_cast<char *>(x)

TEST_CASE("tpstrerror", "[xatmi]") {
  REQUIRE(strlen(tpstrerror(TPEABORT)) > 1);
  REQUIRE(strlen(tpstrerror(TPEBADDESC)) > 1);
  REQUIRE(strlen(tpstrerror(TPEBLOCK)) > 1);
  REQUIRE(strlen(tpstrerror(TPEINVAL)) > 1);
  REQUIRE(strlen(tpstrerror(TPELIMIT)) > 1);
  REQUIRE(strlen(tpstrerror(TPENOENT)) > 1);
  REQUIRE(strlen(tpstrerror(TPEOS)) > 1);
  REQUIRE(strlen(tpstrerror(TPEPERM)) > 1);
  REQUIRE(strlen(tpstrerror(TPEPROTO)) > 1);
  REQUIRE(strlen(tpstrerror(TPESVCERR)) > 1);
  REQUIRE(strlen(tpstrerror(TPESVCFAIL)) > 1);
  REQUIRE(strlen(tpstrerror(TPESYSTEM)) > 1);
  REQUIRE(strlen(tpstrerror(TPETIME)) > 1);
  REQUIRE(strlen(tpstrerror(TPETRAN)) > 1);
  REQUIRE(strlen(tpstrerror(TPGOTSIG)) > 1);
  REQUIRE(strlen(tpstrerror(TPERMERR)) > 1);
  REQUIRE(strlen(tpstrerror(TPEITYPE)) > 1);
  REQUIRE(strlen(tpstrerror(TPEOTYPE)) > 1);
  REQUIRE(strlen(tpstrerror(TPERELEASE)) > 1);
  REQUIRE(strlen(tpstrerror(TPEHAZARD)) > 1);
  REQUIRE(strlen(tpstrerror(TPEHEURISTIC)) > 1);
  REQUIRE(strlen(tpstrerror(TPEEVENT)) > 1);
  REQUIRE(strlen(tpstrerror(TPEMATCH)) > 1);
  REQUIRE(strlen(tpstrerror(TPEDIAGNOSTIC)) > 1);
  REQUIRE(strlen(tpstrerror(TPEMIB)) > 1);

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
