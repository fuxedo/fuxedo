// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Implementation side of test-runner.h; compiled into every unit test
// binary. Prints one ":test-result: PASS|FAIL <name>" line per test, the
// format make check parses. Tests with sections run once per leaf section
// path, odometer-style over the sibling indices seen in each run.

#include "test-runner.h"

#include <cstdio>
#include <utility>

namespace fuxtest {

bool current_failed = false;

test_failure::test_failure(std::string e) : expr(std::move(e)) {}
test_failure::~test_failure() = default;

std::vector<test_case> &registry() {
  static std::vector<test_case> tests;
  return tests;
}

namespace detail {
section_state &section_state_instance() {
  static section_state st;
  return st;
}
}  // namespace detail

section_guard enter_section(const char *) {
  auto &st = detail::section_state_instance();
  if (st.depth >= static_cast<int>(st.counts.size())) {
    st.counts.push_back(0);
  }
  int idx = st.counts[st.depth]++;
  int want =
      st.depth < static_cast<int>(st.cur_path.size()) ? st.cur_path[st.depth] : 0;
  bool chosen = idx == want;
  if (chosen) {
    st.depth++;
  }
  return section_guard(chosen);
}

section_guard::~section_guard() {
  if (entered) {
    detail::section_state_instance().depth--;
  }
}

registrar::registrar(std::function<void()> fn, const char *name) {
  registry().push_back({name, std::move(fn)});
}

std::vector<std::string> &info_stack() {
  static std::vector<std::string> stack;
  return stack;
}

info_scope::info_scope(std::string text) { info_stack().push_back(std::move(text)); }
info_scope::~info_scope() { info_stack().pop_back(); }

void report_failure(const char *file, int line, const char *expr) {
  for (auto &info : info_stack()) {
    std::fprintf(stderr, "  info: %s\n", info.c_str());
  }
  std::fprintf(stderr, "%s:%d: FAILED: %s\n", file, line, expr);
  current_failed = true;
}

int run_all(int argc, char **argv) {
  std::vector<std::string> filters;
  bool list = false;
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    if (arg == "--list-tests") {
      list = true;
    } else if (arg == "-r" && i + 1 < argc) {
      i++;
    } else if (!arg.empty() && arg[0] != '-') {
      filters.push_back(arg);
    }
  }
  if (list) {
    for (auto &tc : registry()) {
      std::printf("%s\n", tc.name.c_str());
    }
    return 0;
  }

  int passed = 0;
  int failed = 0;
  for (auto &tc : registry()) {
    if (!filters.empty()) {
      bool matches = false;
      for (auto &f : filters) {
        if (tc.name.find(f) != std::string::npos) {
          matches = true;
        }
      }
      if (!matches) {
        continue;
      }
    }

    current_failed = false;
    std::vector<int> path;
    for (;;) {
      auto &st = detail::section_state_instance();
      st.cur_path = path;
      st.counts.clear();
      st.depth = 0;

      bool unexpected = false;
      try {
        tc.run();
      } catch (const test_failure &) {
        current_failed = true;  // already reported at the assertion
      } catch (const std::exception &e) {
        current_failed = true;
        unexpected = true;
        std::fprintf(stderr, "test '%s' escaped exception: %s\n",
                     tc.name.c_str(), e.what());
      } catch (...) {
        current_failed = true;
        unexpected = true;
        std::fprintf(stderr, "test '%s' escaped non-standard exception\n",
                     tc.name.c_str());
      }

      // Advance to the next unexecuted section path.
      std::vector<int> next = path;
      next.resize(st.counts.size(), 0);
      bool more = false;
      for (int d = static_cast<int>(st.counts.size()) - 1; d >= 0; d--) {
        if (next[d] + 1 < st.counts[d]) {
          next[d]++;
          next.resize(d + 1);
          more = true;
          break;
        }
      }
      if (!more || unexpected) {
        break;
      }
      path = next;
    }

    bool ok = !current_failed;
    std::printf(":test-result: %s %s\n", ok ? "PASS" : "FAIL", tc.name.c_str());
    if (ok) {
      passed++;
    } else {
      failed++;
    }
  }
  std::printf("test cases: %d | %d passed | %d failed\n",
              static_cast<int>(registry().size()), passed, failed);
  return failed > 255 ? 255 : failed;
}

}  // namespace fuxtest

int main(int argc, char **argv) { return fuxtest::run_all(argc, argv); }
