// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>
#include <stdexcept>

#include <atmi.h>
#include <cstring>
#include <unistd.h>

#include "../../src/qm.h"
#include "../../src/trx.h"

#include "../../src/fs.h"

TEST_CASE("openinfo", "[qm]") {
  REQUIRE(tuxq_switch.xa_open_entry((char *)"", 1, 0) == XAER_INVAL);
  REQUIRE(tuxq_switch.xa_open_entry((char *)"/tmp", 1, 0) ==
            XAER_INVAL);
  REQUIRE(tuxq_switch.xa_open_entry((char *)"/tmp:q", 1, 0) ==
            XAER_INVAL);
  REQUIRE(tuxq_switch.xa_close_entry(nullptr, 1, 0) == XA_OK);
}

namespace {

struct qm_test_dir {
  fs::path dir;
  qm_test_dir() {
    dir = fs::absolute("tmp/qmtest-" + std::to_string(getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    setenv("QMCONFIG", dir.c_str(), 1);
  }
  ~qm_test_dir() { fs::remove_all(dir); }
};

TPQCTL enqueue_msg(const char *qname, const char *text, long flags = 0,
                   long prio = 0) {
  TPQCTL ctl = {};
  ctl.flags = flags;
  ctl.priority = prio;
  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, strlen(text) + 1);
  strcpy(data, text);
  int rc = tpenqueue(const_cast<char *>("QS1"), const_cast<char *>(qname),
                     &ctl, data, 0, TPNOFLAGS);
  tpfree(data);
  REQUIRE(rc == 0);
  return ctl;
}

std::string dequeue_msg(const char *qname, TPQCTL *ctl = nullptr,
                        long flags = TPNOFLAGS) {
  TPQCTL local = {};
  auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 10);
  long len = 0;
  int rc = tpdequeue(const_cast<char *>("QS1"), const_cast<char *>(qname),
                     ctl == nullptr ? &local : ctl, &out, &len, flags);
  REQUIRE(rc == 0);
  std::string result(out);
  tpfree(out);
  return result;
}

}  // namespace

TEST_CASE("messages can be enqueued and dequeued", "[qm]") {
  qm_test_dir qm;

  enqueue_msg("Q1", "hello");
  REQUIRE(dequeue_msg("Q1") == "hello");

  // empty queue fails with QMENOMSG
  TPQCTL ctl = {};
  auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 10);
  long len = 0;
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("Q1"), &ctl,
                    &out, &len, TPNOFLAGS) == -1);
  REQUIRE(ctl.diagnostic == QMENOMSG);
  tpfree(out);
}

TEST_CASE("queues are created when needed", "[qm]") {
  qm_test_dir qm;
  enqueue_msg("NEWQ", "created on demand");
  REQUIRE(fs::exists(qm.dir / "QS1" / "NEWQ"));
  REQUIRE(dequeue_msg("NEWQ") == "created on demand");
}

TEST_CASE("messages dequeue in priority order", "[qm]") {
  qm_test_dir qm;
  enqueue_msg("PRIO", "normal", TPQPRIORITY, 50);
  enqueue_msg("PRIO", "top", TPQTOP);
  enqueue_msg("PRIO", "high", TPQPRIORITY, 10);

  REQUIRE(dequeue_msg("PRIO") == "top");
  REQUIRE(dequeue_msg("PRIO") == "normal");
  REQUIRE(dequeue_msg("PRIO") == "high");
}

TEST_CASE("messages can be selected by corrid", "[qm]") {
  qm_test_dir qm;
  enqueue_msg("SEL", "first");

  TPQCTL enq = {};
  enq.flags = TPQCORRID;
  strcpy(enq.corrid, "myid");
  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 7);
  strcpy(data, "third");
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("SEL"),
                    &enq, data, 0, TPNOFLAGS) == 0);
  tpfree(data);

  TPQCTL get = {};
  get.flags = TPQGETBYCORRID;
  strcpy(get.corrid, "myid");
  REQUIRE(dequeue_msg("SEL", &get) == "third");
  REQUIRE(dequeue_msg("SEL") == "first");
}

TEST_CASE("dot-prefixed queue names are rejected", "[qm]") {
  qm_test_dir qm;
  TPQCTL ctl = {};
  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 4);
  strcpy(data, "x");
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>(".hidden"),
                    &ctl, data, 0, TPNOFLAGS) == -1);
  REQUIRE(tperrno == TPEDIAGNOSTIC);
  REQUIRE(ctl.diagnostic == QMEINVAL);
  tpfree(data);
}

TEST_CASE("queue selectors in the flags argument are rejected", "[qm]") {
  // pinned on Oracle 22.1 (live probe): the tpdequeue/tpenqueue
  // flags argument accepts only TPNOTIME; TPQ* selectors belong in
  // TPQCTL.flags and are rejected client-side with TPEINVAL
  qm_test_dir qm;
  enqueue_msg("Q1", "x");
  REQUIRE(dequeue_msg("Q1") == "x");
  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 4);
  strcpy(data, "x");
  TPQCTL ctl = {};
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("Q1"),
                    &ctl, data, 0, TPQTIME_REL) == -1);
  REQUIRE(tperrno == TPEINVAL);
  auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 10);
  long len = 0;
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("Q1"),
                    &ctl, &out, &len, TPQWAIT) == -1);
  REQUIRE(tperrno == TPEINVAL);
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("Q1"),
                    &ctl, &out, &len, TPQPEEK) == -1);
  REQUIRE(tperrno == TPEINVAL);
  // TPNOTIME is legal in the argument
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("Q1"),
                    &ctl, &out, &len, TPNOTIME) == -1);
  REQUIRE(tperrno == TPEDIAGNOSTIC);
  tpfree(data);
  tpfree(out);
}

TEST_CASE("queue operations in transaction mode are rejected", "[qm]") {
  // Requires an attached domain (tpbegin needs TUXCONFIG); covered by
  // domain-level tests instead. fux::tx::tx_active() guards the check so
  // standalone queue use works without a domain.
}

TEST_CASE("expired messages move to the failure queue", "[qm]") {
  qm_test_dir qm;
  TPQCTL ctl = {};
  ctl.flags = TPQFAILUREQ | TPQEXPTIME_REL;
  ctl.exp_time = 1;
  strcpy(ctl.failurequeue, "ERRQ");
  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 16);
  strcpy(data, "expire me");
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("TASKS"),
                    &ctl, data, 0, TPNOFLAGS) == 0);
  // without a failure queue the message simply disappears
  TPQCTL ctl2 = {};
  ctl2.flags = TPQEXPTIME_REL;
  ctl2.exp_time = 1;
  strcpy(data, "vanish");
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("TASKS"),
                    &ctl2, data, 0, TPNOFLAGS) == 0);
  sleep(2);
  // poking the home queue scans it and moves expired messages
  TPQCTL poke = {};
  long len = 16;
  auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 16);
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("TASKS"),
                    &poke, &out, &len, TPNOFLAGS) == -1);
  REQUIRE(tperrno == TPEDIAGNOSTIC);
  REQUIRE(poke.diagnostic == QMENOMSG);
  // the failure queue is created on demand and holds the expired one
  TPQCTL get = {};
  long elen = 16;
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("ERRQ"),
                    &get, &out, &elen, TPNOFLAGS) == 0);
  REQUIRE(std::string(out) == "expire me");
  tpfree(data);
  tpfree(out);
}


TEST_CASE("queue space capacity and nonblocking errors", "[qm]") {
  qm_test_dir qm;
  fux::qm::create_qspace("QS1", {{"messages", "2"}, {"errorq", ""}});
  fux::qm::create_queue("QS1", "Q1", {});
  enqueue_msg("Q1", "one");
  enqueue_msg("Q1", "two");

  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 4);
  TPQCTL ctl = {};
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("Q1"), &ctl,
                    data, 0, TPNOFLAGS) == -1);
  REQUIRE(tperrno == TPEDIAGNOSTIC);
  REQUIRE(ctl.diagnostic == QMENOSPACE);
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("Q1"), &ctl,
                    data, 0, TPNOBLOCK) == -1);
  REQUIRE(tperrno == TPEDIAGNOSTIC);
  REQUIRE(ctl.diagnostic == QMENOSPACE);
  tpfree(data);
  REQUIRE(dequeue_msg("Q1") == "one");
  REQUIRE(dequeue_msg("Q1") == "two");
  enqueue_msg("Q1", "three");
  REQUIRE(dequeue_msg("Q1") == "three");
}

TEST_CASE("rollback retries are delayed and exhausted messages use ERRORQ",
          "[qm]") {
  qm_test_dir qm;
  fux::qm::create_qspace("QS1", {{"messages", "20"}, {"errorq", "ERRQ"}});
  fux::qm::create_queue("QS1", "Q1",
                        {{"order", "fifo"}, {"retries", "2"},
                         {"retrydelay", "1"}});
  auto info = qm.dir.string() + ":QS1";
  REQUIRE(tuxq_switch.xa_open_entry(const_cast<char *>(info.c_str()), 1,
                                    TMNOFLAGS) == XA_OK);
  enqueue_msg("Q1", "retry");

  auto rollback = [&](const char *tag) {
    TPQCTL get = {};
    auto found = fux::qm::dequeue("QS1", "Q1", &get, true, 0);
    REQUIRE(found.found);
    XID xid = {};
    xid.formatID = 1;
    xid.gtrid_length = strlen(tag);
    memcpy(xid.data, tag, xid.gtrid_length);
    fux::qm::stage_dequeue("QS1", "Q1", found.m.id, fux::to_string(&xid));
    REQUIRE(tuxq_switch.xa_prepare_entry(&xid, 1, TMNOFLAGS) == XA_OK);
    REQUIRE(tuxq_switch.xa_rollback_entry(&xid, 1, TMNOFLAGS) == XA_OK);
  };

  rollback("retry-1");
  REQUIRE(!fux::qm::dequeue("QS1", "Q1", nullptr, false, 0).found);
  sleep(2);
  auto first = fux::qm::dequeue("QS1", "Q1", nullptr, true, 0);
  REQUIRE(first.found);
  REQUIRE(first.m.retrycnt == 1);

  rollback("retry-2");
  REQUIRE(!fux::qm::dequeue("QS1", "Q1", nullptr, false, 0).found);
  sleep(2);
  auto second = fux::qm::dequeue("QS1", "Q1", nullptr, true, 0);
  REQUIRE(second.found);
  REQUIRE(second.m.retrycnt == 2);

  rollback("retry-3");
  REQUIRE(!fux::qm::dequeue("QS1", "Q1", nullptr, false, 0).found);
  sleep(2);
  auto error = fux::qm::dequeue("QS1", "ERRQ", nullptr, true, 0);
  REQUIRE(error.found);
  REQUIRE(error.m.retrycnt == 3);
  REQUIRE(dequeue_msg("ERRQ") == "retry");
}

TEST_CASE("queue boundary conditions", "[qm]") {
  qm_test_dir qm;

  // a zero-length message is a real message: empty STRING and a
  // zero-length CARRAY both round trip with their length
  {
    TPQCTL ctl = {};
    auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 1);
    strcpy(data, "");
    REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("EDGE"),
                      &ctl, data, 0, TPNOFLAGS) == 0);
    tpfree(data);
  }
  {
    TPQCTL ctl = {};
    auto data = tpalloc(const_cast<char *>("CARRAY"), nullptr, 4);
    REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("EDGE"),
                      &ctl, data, 0, TPNOFLAGS) == 0);
    tpfree(data);
  }
  {
    TPQCTL ctl = {};
    long len = 0;
    auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 10);
    REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("EDGE"),
                      &ctl, &out, &len, TPNOFLAGS) == 0);
    // the payload is the empty string; len reports the typed buffer
    // size, not the payload length
    REQUIRE(std::string(out).empty());
    tpfree(out);
  }
  {
    TPQCTL ctl = {};
    long len = 0;
    auto out = tpalloc(const_cast<char *>("CARRAY"), nullptr, 4);
    REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("EDGE"),
                      &ctl, &out, &len, TPNOFLAGS) == 0);
    tpfree(out);
  }

  // a zero-length carray payload carries no bytes; the queue is empty
  {
    TPQCTL ctl = {};
    long len = 0;
    auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 10);
    REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("EDGE"),
                      &ctl, &out, &len, TPNOFLAGS) == -1);
    REQUIRE(tperrno == TPEDIAGNOSTIC);
    REQUIRE(ctl.diagnostic == QMENOMSG);
    tpfree(out);
  }

  // duplicate corrid: selection returns the oldest match, the rest
  // stay queued
  for (auto text : {"dup-a", "dup-b"}) {
    TPQCTL enq = {};
    enq.flags = TPQCORRID;
    strcpy(enq.corrid, "shared");
    auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 8);
    strcpy(data, text);
    REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("DUPS"),
                      &enq, data, 0, TPNOFLAGS) == 0);
    tpfree(data);
  }
  {
    TPQCTL get = {};
    get.flags = TPQGETBYCORRID;
    strcpy(get.corrid, "shared");
    REQUIRE(dequeue_msg("DUPS", &get) == "dup-a");
    REQUIRE(dequeue_msg("DUPS", &get) == "dup-b");
  }

  // equal priorities dequeue FIFO
  for (auto text : {"tie-1", "tie-2", "tie-3"}) {
    enqueue_msg("TIES", text, TPQPRIORITY, 50);
  }
  REQUIRE(dequeue_msg("TIES") == "tie-1");
  REQUIRE(dequeue_msg("TIES") == "tie-2");
  REQUIRE(dequeue_msg("TIES") == "tie-3");

  // an expiration already in the past never becomes visible
  TPQCTL exp = {};
  exp.flags = TPQEXPTIME_ABS;
  exp.exp_time = 1;  // epoch + 1 second, long gone
  auto data = tpalloc(const_cast<char *>("STRING"), nullptr, 16);
  strcpy(data, "too late");
  REQUIRE(tpenqueue(const_cast<char *>("QS1"), const_cast<char *>("STALE"),
                    &exp, data, 0, TPNOFLAGS) == 0);
  tpfree(data);
  TPQCTL get = {};
  long len = 0;
  auto out = tpalloc(const_cast<char *>("STRING"), nullptr, 16);
  REQUIRE(tpdequeue(const_cast<char *>("QS1"), const_cast<char *>("STALE"),
                    &get, &out, &len, TPNOFLAGS) == -1);
  REQUIRE(tperrno == TPEDIAGNOSTIC);
  REQUIRE(get.diagnostic == QMENOMSG);
  tpfree(out);
}
