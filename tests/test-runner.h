// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#ifndef FUXEDO_TEST_RUNNER_H
#define FUXEDO_TEST_RUNNER_H

// Minimal test framework for the fuxedo unit tests. The tests previously
// used Catch2 v2.13.10, whose single-implementation object breaks exception
// handling on AIX gcc; this runner covers the small macro surface the tests
// use and emits the same ":test-result:" lines make check parses.

#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace fuxtest {

struct test_failure {
  std::string expr;
  test_failure(std::string e);
  virtual ~test_failure();  // out-of-line: single typeinfo emission
};

struct test_case {
  std::string name;
  std::function<void()> run;
};

std::vector<test_case> &registry();

void report_failure(const char *file, int line, const char *expr);

// A test fails if a failure was reported or an exception escaped it.
extern bool current_failed;

// Section support: the runner re-executes a test once per leaf section
// path. enter_section returns a guard; convert it to bool to branch.
struct section_guard {
  bool entered;
  explicit section_guard(bool e) : entered(e) {}
  ~section_guard();
  explicit operator bool() const { return entered; }
};
section_guard enter_section(const char *name);

namespace detail {
struct section_state {
  std::vector<int> cur_path;  // section indices chosen for this run
  std::vector<int> counts;    // siblings seen per depth this run
  int depth = 0;
};
section_state &section_state_instance();
}  // namespace detail

struct registrar {
  registrar(std::function<void()> fn, const char *name);
};

// Scoped context lines shown with the next failure report.
struct info_stream {
  std::ostringstream os;
  template <typename T>
  info_stream &operator<<(const T &v) {
    os << v;
    return *this;
  }
  operator std::string() const { return os.str(); }
};

struct info_scope {
  explicit info_scope(std::string text);
  ~info_scope();
};

std::vector<std::string> &info_stack();

int run_all(int argc, char **argv);

struct approx {
  double value;
  double epsilon;
  explicit approx(double v) : value(v), epsilon(1.19e-5) {}
  approx &set_epsilon(double e) {
    epsilon = e;
    return *this;
  }
  friend bool operator==(double lhs, const approx &rhs) {
    double scale = std::fabs(rhs.value) > 1.0 ? std::fabs(rhs.value) : 1.0;
    return std::fabs(lhs - rhs.value) <= rhs.epsilon * scale;
  }
  friend bool operator==(const approx &lhs, double rhs) { return rhs == lhs; }
  friend bool operator!=(double lhs, const approx &rhs) { return !(lhs == rhs); }
  friend bool operator!=(const approx &lhs, double rhs) { return !(rhs == lhs); }
};

// fmemopen is missing on Solaris 10; tests stage through a scratch file
struct memfile {
  FILE *f;
  memfile();
  explicit memfile(const std::string &data);
  ~memfile();
  std::string str();
};

}  // namespace fuxtest

#define FUXTEST_CONCAT_(a, b) a##b
#define FUXTEST_CONCAT(a, b) FUXTEST_CONCAT_(a, b)

#define TEST_CASE(name, ...)                                              \
  static void FUXTEST_CONCAT(fuxtest_fn_, __LINE__)();                    \
  static ::fuxtest::registrar FUXTEST_CONCAT(fuxtest_reg_, __LINE__)(     \
      &FUXTEST_CONCAT(fuxtest_fn_, __LINE__), name);                      \
  static void FUXTEST_CONCAT(fuxtest_fn_, __LINE__)()

#define TEST_CASE_METHOD(fixture, name, ...)                              \
  struct FUXTEST_CONCAT(fuxtest_fix_, __LINE__) : fixture {               \
    void test();                                                          \
  };                                                                      \
  static ::fuxtest::registrar FUXTEST_CONCAT(fuxtest_reg_, __LINE__)(     \
      [] {                                                                \
        FUXTEST_CONCAT(fuxtest_fix_, __LINE__) fx;                        \
        fx.test();                                                        \
      },                                                                  \
      name);                                                              \
  void FUXTEST_CONCAT(fuxtest_fix_, __LINE__)::test()

#define REQUIRE(expr)                                                     \
  do {                                                                    \
    if (!(expr)) {                                                        \
      ::fuxtest::report_failure(__FILE__, __LINE__, #expr);               \
      throw ::fuxtest::test_failure(#expr);                               \
    }                                                                     \
  } while (0)

#define CHECK(expr)                                                       \
  do {                                                                    \
    if (!(expr)) {                                                        \
      ::fuxtest::report_failure(__FILE__, __LINE__, #expr);               \
    }                                                                     \
  } while (0)

#define SECTION(name)                                                     \
  if (auto fuxtest_sec_ = ::fuxtest::enter_section(name); fuxtest_sec_)
#define GIVEN(name) SECTION(name)
#define WHEN(name) SECTION(name)
#define THEN(name) SECTION(name)
#define AND_GIVEN(name) SECTION(name)
#define AND_WHEN(name) SECTION(name)
#define AND_THEN(name) SECTION(name)
#define SCENARIO(name, ...) TEST_CASE(name, __VA_ARGS__)

#define INFO(...)                                                         \
  ::fuxtest::info_scope FUXTEST_CONCAT(fuxtest_info_, __LINE__)(          \
      std::string(::fuxtest::info_stream() << __VA_ARGS__))

#define REQUIRE_FALSE(expr) REQUIRE(!(expr))
#define CHECK_FALSE(expr) CHECK(!(expr))

namespace fuxtest {
inline memfile::memfile() : f(std::tmpfile()) { REQUIRE(f != nullptr); }
inline memfile::memfile(const std::string &data) : f(std::tmpfile()) {
  REQUIRE(f != nullptr);
  if (!data.empty()) {
    std::fwrite(data.data(), 1, data.size(), f);
  }
  rewind(f);
}
inline memfile::~memfile() { std::fclose(f); }
inline std::string memfile::str() {
  long n = std::ftell(f);
  rewind(f);
  std::string out(n > 0 ? static_cast<size_t>(n) : 0, '\0');
  if (n > 0) {
    out.resize(std::fread(&out[0], 1, out.size(), f));
  }
  return out;
}
}  // namespace fuxtest

#define FAIL(msg)                                                         \
  do {                                                                    \
    ::fuxtest::report_failure(__FILE__, __LINE__, msg);                   \
    throw ::fuxtest::test_failure(msg);                                   \
  } while (0)

#define REQUIRE_THROWS(expr)                                              \
  do {                                                                    \
    bool fuxtest_thrown_ = false;                                         \
    try {                                                                 \
      static_cast<void>(expr);                                            \
    } catch (...) {                                                       \
      fuxtest_thrown_ = true;                                             \
    }                                                                     \
    if (!fuxtest_thrown_) {                                               \
      ::fuxtest::report_failure(__FILE__, __LINE__,                       \
                                "expected exception: " #expr);            \
      throw ::fuxtest::test_failure(#expr);                               \
    }                                                                     \
  } while (0)

#define CHECK_THROWS(expr)                                                \
  do {                                                                    \
    bool fuxtest_thrown_ = false;                                         \
    try {                                                                 \
      static_cast<void>(expr);                                            \
    } catch (...) {                                                       \
      fuxtest_thrown_ = true;                                             \
    }                                                                     \
    if (!fuxtest_thrown_) {                                               \
      ::fuxtest::report_failure(__FILE__, __LINE__,                       \
                                "expected exception: " #expr);            \
    }                                                                     \
  } while (0)

#define REQUIRE_THROWS_AS(expr, extype)                                   \
  do {                                                                    \
    bool fuxtest_thrown_ = false;                                         \
    try {                                                                 \
      static_cast<void>(expr);                                            \
    } catch (const extype &) {                                            \
      fuxtest_thrown_ = true;                                             \
    } catch (...) {                                                       \
    }                                                                     \
    if (!fuxtest_thrown_) {                                               \
      ::fuxtest::report_failure(__FILE__, __LINE__,                       \
                                "expected " #extype ": " #expr);          \
      throw ::fuxtest::test_failure(#expr);                               \
    }                                                                     \
  } while (0)

#define CHECK_THROWS_AS(expr, extype)                                     \
  do {                                                                    \
    bool fuxtest_thrown_ = false;                                         \
    try {                                                                 \
      static_cast<void>(expr);                                            \
    } catch (const extype &) {                                            \
      fuxtest_thrown_ = true;                                             \
    } catch (...) {                                                       \
    }                                                                     \
    if (!fuxtest_thrown_) {                                               \
      ::fuxtest::report_failure(__FILE__, __LINE__,                       \
                                "expected " #extype ": " #expr);          \
    }                                                                     \
  } while (0)

#define REQUIRE_THROWS_WITH(expr, whatsubstr)                             \
  do {                                                                    \
    bool fuxtest_thrown_ = false;                                         \
    try {                                                                 \
      static_cast<void>(expr);                                            \
    } catch (const std::exception &fuxtest_e_) {                          \
      fuxtest_thrown_ =                                                   \
          std::string(fuxtest_e_.what()).find(whatsubstr) !=              \
          std::string::npos;                                              \
    } catch (...) {                                                       \
    }                                                                     \
    if (!fuxtest_thrown_) {                                               \
      ::fuxtest::report_failure(__FILE__, __LINE__,                       \
                                "expected exception containing \""        \
                                whatsubstr "\": " #expr);                 \
      throw ::fuxtest::test_failure(#expr);                               \
    }                                                                     \
  } while (0)

#define CHECK_THROWS_WITH(expr, whatsubstr)                               \
  do {                                                                    \
    bool fuxtest_thrown_ = false;                                         \
    try {                                                                 \
      static_cast<void>(expr);                                            \
    } catch (const std::exception &fuxtest_e_) {                          \
      fuxtest_thrown_ =                                                   \
          std::string(fuxtest_e_.what()).find(whatsubstr) !=              \
          std::string::npos;                                              \
    } catch (...) {                                                       \
    }                                                                     \
    if (!fuxtest_thrown_) {                                               \
      ::fuxtest::report_failure(__FILE__, __LINE__,                       \
                                "expected exception containing \""        \
                                whatsubstr "\": " #expr);                 \
    }                                                                     \
  } while (0)

#endif  // FUXEDO_TEST_RUNNER_H
