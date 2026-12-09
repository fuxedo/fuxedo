// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <catch.hpp>

#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "../../src/qm.h"

extern "C" int _qmadmin_main(int argc, char **argv);

namespace fs = std::filesystem;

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
