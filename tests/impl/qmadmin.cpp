// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "../../src/qm.h"

extern "C" int _qmadmin_main(int argc, char **argv);

#include "../../src/fs.h"

namespace {

struct qmadmin_test_dir {
  fs::path dir;

  explicit qmadmin_test_dir(const std::string &name) {
    dir = fs::absolute("tmp/" + name + "-" + std::to_string(getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    setenv("QMCONFIG", dir.c_str(), 1);
  }

  ~qmadmin_test_dir() { fs::remove_all(dir); }
};

std::string qmadmin(const std::string &script) {
  std::istringstream input(script);
  std::ostringstream output;
  auto old_in = std::cin.rdbuf(input.rdbuf());
  auto old_out = std::cout.rdbuf(output.rdbuf());
  std::cin.clear();
  std::cout.clear();

  char program[] = "qmadmin";
  char *argv[] = {program, nullptr};
  int rc;
  try {
    rc = _qmadmin_main(1, argv);
  } catch (...) {
    std::cin.rdbuf(old_in);
    std::cout.rdbuf(old_out);
    throw;
  }
  std::cin.rdbuf(old_in);
  std::cout.rdbuf(old_out);
  std::cin.clear();
  std::cout.clear();
  REQUIRE(rc == 0);
  return output.str();
}

size_t occurrences(const std::string &text, const std::string &needle) {
  size_t count = 0;
  size_t pos = 0;
  while ((pos = text.find(needle, pos)) != std::string::npos) {
    count++;
    pos += needle.size();
  }
  return count;
}

}  // namespace

TEST_CASE("qmadmin preserves empty and quoted arguments", "[qmadmin]") {
  qmadmin_test_dir tmp("qmadmin-args");
  auto out = qmadmin(
      "crdl \"" +
      tmp.dir.string() + "\" 0 512\n"
      "qspacecreate MAIN 42101 128 8 4 4 16 \"\" n 8\n"
      "qcreate JOBS fifo none 2 3 90% 10% \"\"\n"
      "qinfo\n"
      "crdl \"device with spaces\" 4 512\n"
      "lidl\n"
      "q\n");

  INFO(out);
  REQUIRE(out.find("Blocking factor") == std::string::npos);
  REQUIRE(out.find("Queue space MAIN created") != std::string::npos);
  REQUIRE(out.find("Queue JOBS created") != std::string::npos);
  REQUIRE(out.find("name: device with spaces") != std::string::npos);
  REQUIRE(fs::exists(tmp.dir / "MAIN" / "JOBS" / fux::qm::META_FILE));

  auto space = fux::qm::read_meta(tmp.dir / "MAIN" / fux::qm::META_FILE);
  REQUIRE(space["errorq"].empty());
  REQUIRE(space["blocking"] == "8");
  auto queue = fux::qm::read_meta(tmp.dir / "MAIN" / "JOBS" /
                                  fux::qm::META_FILE);
  REQUIRE(queue["retries"] == "2");
  REQUIRE(queue["retrydelay"] == "3");
  REQUIRE(queue["cmd"].empty());
}

TEST_CASE("qmadmin tracks the open queue space through state changes",
          "[qmadmin]") {
  qmadmin_test_dir tmp("qmadmin-state");
  auto out = qmadmin(
      "crdl \"" +
      tmp.dir.string() + "\" 0 512\n"
      "qclose\n"
      "qcreate BEFORE fifo none 0 0 100% 0% \"\"\n"
      "qspacecreate ALPHA 42102 128 8 4 4 16 '' n 16\n"
      "qcreate A1 fifo none 0 0 100% 0% \"\"\n"
      "qspacecreate BETA 42103 128 8 4 4 16 \"\" n 16\n"
      "qcreate B1 fifo none 0 0 100% 0% \"\"\n"
      "qopen MISSING\n"
      "qcreate B2 fifo none 0 0 100% 0% \"\"\n"
      "qopen ALPHA\n"
      "qspacedelete -y BETA\n"
      "qcreate A2 fifo none 0 0 100% 0% \"\"\n"
      "qclose\n"
      "qcreate CLOSED fifo none 0 0 100% 0% \"\"\n"
      "qopen ALPHA\n"
      "qspacedelete -y ALPHA\n"
      "qcreate AFTER fifo none 0 0 100% 0% \"\"\n"
      "q\n");

  INFO(out);
  REQUIRE(out.find("Queue A1 created") != std::string::npos);
  REQUIRE(out.find("Queue B2 created") != std::string::npos);
  REQUIRE(out.find("Queue A2 created") != std::string::npos);
  REQUIRE(out.find("Queue BEFORE created") == std::string::npos);
  REQUIRE(out.find("Queue CLOSED created") == std::string::npos);
  REQUIRE(out.find("Queue AFTER created") == std::string::npos);
  REQUIRE(occurrences(out, "QMENOTOPEN") == 3);
  REQUIRE_FALSE(fs::exists(tmp.dir / "ALPHA"));
  REQUIRE_FALSE(fs::exists(tmp.dir / "BETA"));
}

TEST_CASE("qmadmin reports Oracle-shaped queue manager diagnostics",
          "[qmadmin]") {
  qmadmin_test_dir tmp("qmadmin-qcat");
  auto out = qmadmin(
      "qopen NOSUCH\n"
      "qspacecreate QS1 42104 128 8 4 4 16 ERR y 16\n"
      "qspacecreate QS2 42104 128 8 4 4 16 ERR y 16\n"
      "qopen QS1\n"
      "qset NOSUCHQ\n"
      "qcreate BAD/NAME fifo none 0 0 100% 0% \"\"\n"
      "qcreate .dot fifo none 0 0 100% 0% \"\"\n"
      "q\n");

  INFO(out);
  REQUIRE(out.find("Q_CAT:1241: ERROR: Failed to open queue space NOSUCH "
                   "on config " +
                   tmp.dir.string()) != std::string::npos);
  REQUIRE(out.find("Q_CAT:1473: ERROR: Queue space creation - ipckey is "
                   "already used -- choose another one or check existing "
                   "semaphores") != std::string::npos);
  REQUIRE(occurrences(out, "Q_CAT:1574: ERROR: Invalid queue name") == 3);
  REQUIRE_FALSE(fs::exists(tmp.dir / "QS2"));
}

TEST_CASE("qmadmin qspacecreate failure reports Q_CAT:1428", "[qmadmin]") {
  qmadmin_test_dir tmp("qmadmin-qcat-1428");
  // a regular file where a directory component is expected fails mkdir
  // with ENOTDIR for any user, root included
  std::ofstream blocker((tmp.dir / "blocker").c_str());
  blocker.close();
  auto config = tmp.dir / "blocker" / "qdev";
  setenv("QMCONFIG", config.c_str(), 1);
  auto out = qmadmin("qspacecreate QS3 42105 128 8 4 4 16 ERR y 16\nq\n");

  INFO(out);
  REQUIRE(out.find("Q_CAT:1428: ERROR: Queue space creation - failed to "
                   "create table QS3.00, size 128 on config " +
                   config.string()) != std::string::npos);
  REQUIRE(out.find("Q_CAT:1295: ERROR: Queue space creation failed") !=
          std::string::npos);
  REQUIRE_FALSE(fs::exists(tmp.dir / "QS3"));
}
