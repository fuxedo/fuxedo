// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "test-runner.h"

#include <fml32.h>
#include <xatmi.h>
#include <cstdlib>
#include <cstring>

#ifdef FUXEDO_TUX_COMPAT
#include "../../src/compat.h"
#endif

#include "misc.h"

TEST_CASE("invalid boolean expr", "[fml32]") {
  REQUIRE((Fboolco32(DECONST("(NAME == 'John'")) == nullptr &&
           Ferror32 == FSYNTAX));
  REQUIRE((Fboolco32(DECONST("NAME ==")) == nullptr && Ferror32 == FSYNTAX));
  REQUIRE(
      (Fboolco32(DECONST("NAME == 'John")) == nullptr && Ferror32 == FSYNTAX));
  REQUIRE((Fboolco32(DECONST("foobar == 'John'")) == nullptr &&
           Ferror32 == FBADNAME));
  REQUIRE((Fboolco32(DECONST("FFML32 == 'John'")) == nullptr &&
           Ferror32 == FEBADOP));
  REQUIRE(
      (Fboolco32(DECONST("NAME <> 'John'")) == nullptr && Ferror32 == FSYNTAX));
  REQUIRE((Fboolco32(DECONST("NAME[-1] == 'John'")) == nullptr &&
           Ferror32 == FSYNTAX));
  REQUIRE((Fboolco32(DECONST("NAME %% 1")) == nullptr && Ferror32 == FSYNTAX));
  REQUIRE(
      (Fboolco32(DECONST("1 %% 'John'")) == nullptr && Ferror32 == FSYNTAX));
  REQUIRE((Fboolco32(DECONST("1 >> 1")) == nullptr && Ferror32 == FSYNTAX));
}

static bool boolev(FBFR32 *fbfr, const std::string &expr) {
  char *tree;
  REQUIRE((tree = Fboolco32(DECONST(expr.c_str()))) != nullptr);
  int ret = Fboolev32(fbfr, tree);
  free(tree);
  return ret == 1;
}

static double numev(FBFR32 *fbfr, const std::string &expr) {
  char *tree;
  REQUIRE((tree = Fboolco32(DECONST(expr.c_str()))) != nullptr);
  auto ret = Ffloatev32(fbfr, tree);
  free(tree);
  return ret;
}

TEST_CASE("boolean expression conversions", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  auto VALUE = Fldid32(DECONST("VALUE"));

  REQUIRE(Fchg32(fbfr, VALUE, 0, DECONST("000001"), 0) == 1);

  // if one side is string field it is converted to number
  REQUIRE(boolev(fbfr, "VALUE == '000001'"));
  REQUIRE(boolev(fbfr, "VALUE == 1"));
  REQUIRE(boolev(fbfr, "VALUE == 1.0"));

  // if one side is string constant second is converted to string; 12.x
  // formats doubles with %f, 22.x with %g
  REQUIRE(boolev(fbfr, "'1' == 1"));
#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(boolev(fbfr, "'1.000000' == 1.0") == !fux::compat::is221);
#else
  boolev(fbfr, "'1.000000' == 1.0");
#endif
  boolev(fbfr, "'001' == 1");
  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression occurances", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  auto NAME = Fldid32(DECONST("NAME"));
  auto VALUE = Fldid32(DECONST("VALUE"));

  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("name1"), 0) == 1);
  REQUIRE(Fchg32(fbfr, VALUE, 0, DECONST("000001"), 0) == 1);
  REQUIRE(Fchg32(fbfr, NAME, 1, DECONST("name2"), 0) == 1);
  REQUIRE(Fchg32(fbfr, VALUE, 2, DECONST("000002"), 0) == 1);

  REQUIRE(boolev(fbfr, "NAME == 'name1'"));

  REQUIRE(boolev(fbfr, "NAME[0] == 'name1'"));

  REQUIRE(boolev(fbfr, "NAME[0] == 'name1' && VALUE[0] == '000001'"));
  REQUIRE(boolev(fbfr, "NAME[0] == 'name1' || VALUE[0] == '000002'"));
  REQUIRE(boolev(fbfr, "NAME[0] == 'name2' || VALUE[0] == '000001'"));
  REQUIRE(!boolev(fbfr, "NAME[1] == 'name1'"));
  REQUIRE(boolev(fbfr, "NAME[1] != 'name1'"));
  REQUIRE(boolev(fbfr, "NAME[1] == 'name2'"));

  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression '?' subscript", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  auto NAME = Fldid32(DECONST("NAME"));
  auto SALARY = Fldid32(DECONST("SALARY"));

  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("name1"), 0) == 1);
  REQUIRE(Fchg32(fbfr, NAME, 1, DECONST("name2"), 0) == 1);
  REQUIRE(Fchg32(fbfr, NAME, 2, DECONST("name3"), 0) == 1);

  float salary;
  salary = 100.0;
  REQUIRE(Fchg32(fbfr, SALARY, 0, reinterpret_cast<char *>(&salary), 0) == 1);
  salary = 200.0;
  REQUIRE(Fchg32(fbfr, SALARY, 0, reinterpret_cast<char *>(&salary), 0) == 1);
  salary = 300.0;
  REQUIRE(Fchg32(fbfr, SALARY, 0, reinterpret_cast<char *>(&salary), 0) == 1);

  REQUIRE(boolev(fbfr, "NAME[?] == 'name1'"));

  // 12.x decodes \hh hex escapes in string constants; 22.x quotes the next
  // character literally instead
#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(boolev(fbfr, "NAME[?] == '\\6Ea\\6de\\31'") == !fux::compat::is221);
  REQUIRE(boolev(fbfr, "NAME[?] == '\\6E\\61\\6d\\65\\31'") ==
          !fux::compat::is221);
#else
  boolev(fbfr, "NAME[?] == '\\6Ea\\6de\\31'");
  boolev(fbfr, "NAME[?] == '\\6E\\61\\6d\\65\\31'");
#endif

  REQUIRE(boolev(fbfr, "NAME[?] == 'name3'"));
  REQUIRE(!boolev(fbfr, "NAME[?] == 'name4'"));
  REQUIRE(boolev(fbfr, "NAME[?] != 'name4'"));

  REQUIRE(!boolev(fbfr, "SALARY[?] < 100"));
  REQUIRE(!boolev(fbfr, "SALARY[?] > 400"));
  REQUIRE(boolev(fbfr, "SALARY[?] > 222"));
  REQUIRE(boolev(fbfr, "SALARY[?] >= 300"));
  REQUIRE(boolev(fbfr, "SALARY[?] <= 300"));

  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression regex", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  auto NAME = Fldid32(DECONST("NAME"));

  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("foo"), 0) == 1);
  REQUIRE(Fchg32(fbfr, NAME, 1, DECONST("bar"), 0) == 1);
  REQUIRE(Fchg32(fbfr, NAME, 2, DECONST("foobar"), 0) == 1);

  REQUIRE(boolev(fbfr, "NAME[0] %% 'foo'"));
  REQUIRE(!boolev(fbfr, "NAME[0] %% 'fooBAR'"));
  REQUIRE(boolev(fbfr, "NAME[1] %% '.a.'"));
  REQUIRE(boolev(fbfr, "NAME[0] !% '.*r$'"));
  REQUIRE(boolev(fbfr, "NAME[?] %% '......'"));

  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression regex full string matching", "[fml32]") {
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  auto NAME = Fldid32(DECONST("NAME"));

  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("1234567890"), 0) == 1);

  REQUIRE(boolev(fbfr, "NAME %% '[0-1].*'"));
  REQUIRE(!boolev(fbfr, "NAME !% '[0-1].*'"));
  REQUIRE(!boolev(fbfr, "NAME %% '[2-3].*'"));
  REQUIRE(boolev(fbfr, "NAME !% '[2-3].*'"));

  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression unary", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  REQUIRE(!boolev(fbfr, "!(!NAME)"));
#ifdef FUXEDO_TUX_COMPAT
  // 22.x rejects adjacent unary operators at compile time (FSYNTAX)
  if (fux::compat::is221) {
    REQUIRE(Fboolco32(DECONST("!!NAME")) == nullptr);
    REQUIRE(Ferror32 == FSYNTAX);
  } else {
    char *tree = Fboolco32(DECONST("!!NAME"));
    REQUIRE(tree != nullptr);
    REQUIRE(Fboolev32(fbfr, tree) == 0);
    free(tree);
  }
#else
  if (Fboolco32(DECONST("!!NAME")) != nullptr) {
    REQUIRE(!boolev(fbfr, "!!NAME"));
  }
#endif

  auto NAME = Fldid32(DECONST("NAME"));
  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("13"), 0) == 1);

  REQUIRE(boolev(fbfr, "!(!NAME)"));

  Ffree32(fbfr);
}

TEST_CASE("boolean expression Ffloatev32", "[fml32]") {
  auto fbfr = Falloc32(100, 100);

  REQUIRE(numev(fbfr, "1+2") == 3);
#ifdef FUXEDO_TUX_COMPAT
  // 12.x applies nested ~ as an involution, 22.x evaluates it only once
  REQUIRE(numev(fbfr, "1+~(~2)") == (fux::compat::is221 ? -2 : 3));
#else
  numev(fbfr, "1+~(~2)");
#endif
  REQUIRE(numev(fbfr, "+1+2") == 3);
  REQUIRE(numev(fbfr, "1+-2") == -1);
  REQUIRE(numev(fbfr, "-1+-2") == -3);
  REQUIRE(numev(fbfr, "1+2+4-6") == 1);
  REQUIRE(numev(fbfr, "1*2*3*4/8") == 3);
  REQUIRE(numev(fbfr, "5%2") == 1);

  // 12.x evaluates a missing field as 0, 22.x yields 0 for the expression
#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(numev(fbfr, "1+SALARY") == (fux::compat::is221 ? 0 : 1));
#else
  numev(fbfr, "1+SALARY");
#endif

  auto SALARY = Fldid32(DECONST("SALARY"));
  float salary = 100.0;
  REQUIRE(Fchg32(fbfr, SALARY, 0, reinterpret_cast<char *>(&salary), 0) == 1);

  REQUIRE(numev(fbfr, "1+SALARY") == 101);

#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(numev(fbfr, "AGE + 1") == (fux::compat::is221 ? 0 : 1));
#else
  numev(fbfr, "AGE + 1");
#endif

  auto AGE = Fldid32(DECONST("AGE"));
  // AGE is an FLD_SHORT field; Fchg stores the field's type width from
  // the front of the value, so on big-endian a long's leading zero
  // bytes would store as 0
  short age = 18;
  REQUIRE(Fchg32(fbfr, AGE, 0, reinterpret_cast<char *>(&age), 0) == 1);

  REQUIRE(numev(fbfr, "AGE + 1") == 19);

  Ffree32(fbfr);
}

TEST_CASE("boolean eval", "[fml32]") {
  auto fbfr = Falloc32(100, 100);

  REQUIRE(boolev(fbfr, "1"));
  REQUIRE(boolev(fbfr, "1.2"));
  REQUIRE(!boolev(fbfr, "!1"));
  REQUIRE(!boolev(fbfr, "!1.2"));
  REQUIRE(boolev(fbfr, "1 == 1"));
  REQUIRE(!boolev(fbfr, "1 != 1"));
  REQUIRE(boolev(fbfr, "1 != -1"));
  REQUIRE(boolev(fbfr, "1 != ~1"));
#ifdef FUXEDO_TUX_COMPAT
  // 12.x applies nested ~ as an involution, 22.x evaluates it only once
  REQUIRE(boolev(fbfr, "1 == ~(~1)") == !fux::compat::is221);
#else
  boolev(fbfr, "1 == ~(~1)");
#endif

  Ffree32(fbfr);
}

TEST_CASE("invalid inputs", "[fml32]") {
  auto fbfr = Falloc32(100, 100);
  char *tree = nullptr;

  REQUIRE(Fboolco32(nullptr) == nullptr);
  REQUIRE(Ferror32 == FEINVAL);

  REQUIRE(Fboolev32(nullptr, tree) == -1);
  // 12.x sets FNOTFLD for NULL arguments; 22.x leaves Ferror unset
#ifdef FUXEDO_TUX_COMPAT
  if (fux::compat::is221) {
    REQUIRE(Ferror32 != FNOTFLD);
  } else {
    REQUIRE(Ferror32 == FNOTFLD);
  }
#endif

  REQUIRE(Fboolev32(fbfr, tree) == -1);
#ifdef FUXEDO_TUX_COMPAT
  if (fux::compat::is221) {
    REQUIRE(Ferror32 != FNOTFLD);
  } else {
    REQUIRE(Ferror32 == FNOTFLD);
  }
#endif
  REQUIRE(Ffloatev32(nullptr, tree) == -1);
  REQUIRE(Ffloatev32(fbfr, tree) == -1);

  Ffree32(fbfr);
}

static std::string squashed(std::string s) {
  std::string out;
  for (auto c : s) {
    if (c != ' ' && c != '\n') {
      out += c;
    }
  }
  return out;
}

static std::string compiled(const std::string &expr) {
  char *tree;

  REQUIRE((tree = Fboolco32(DECONST(expr.c_str()))) != nullptr);

  tempfile f(__LINE__);
  Fboolpr32(tree, f.f);
  fclose(f.f);
  free(tree);
  return squashed(read_file(f.name));
}

TEST_CASE("Fboolpr32", "[fml32]") {
  REQUIRE(compiled("1 == 1") == "((1)==(1))");
  REQUIRE(compiled("1 != -1") == "((1)!=(-(1)))");
  REQUIRE(compiled("1 != ~1") == "((1)!=(~(1)))");
  // 12.x prints doubles with %f, 22.x with %g
#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(compiled("1.0 == 1") ==
          (fux::compat::is221 ? "((1)==(1))" : "((1.000000)==(1))"));
#else
  auto one = compiled("1.0 == 1");
  REQUIRE((one == "((1.000000)==(1))" || one == "((1)==(1))"));
#endif
  REQUIRE(compiled("NAME == 1") == "((NAME[0])==(1))");
  REQUIRE(compiled("NAME[?] == 1") == "((NAME[?])==(1))");

  REQUIRE(compiled("FIRSTNAME %% 'J.*n' && SEX == 'M'") ==
          "(((FIRSTNAME[0])%%('J.*n'))&&((SEX[0])==('M')))");
}

TEST_CASE("boolean expression pattern matching", "[fml32]") {
  // %% and !% are extended regular expressions matched against the
  // whole field value, byte-based and case-sensitive (pinned on
  // Oracle 12.2.2, identical under LANG=C and en_US.UTF-8)
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto NAME = Fldid32(DECONST("NAME"));

  REQUIRE(Fadd32(fbfr, NAME, DECONST("ACQ_TOT"), 0) == 1);
  REQUIRE(boolev(fbfr, "NAME %% 'ACQ_TOT'"));
  REQUIRE(boolev(fbfr, "NAME %% 'ACQ.*'"));
  REQUIRE(boolev(fbfr, "NAME %% '.*TOT'"));
  REQUIRE(boolev(fbfr, "NAME %% '^ACQ_TOT$'"));
  REQUIRE(boolev(fbfr, "NAME %% '(ACQ_TOT|XYZ)'"));
  REQUIRE(!boolev(fbfr, "NAME %% 'ACQ'"));   // full match, not prefix
  REQUIRE(!boolev(fbfr, "NAME %% 'TOT'"));   // not substring
  REQUIRE(!boolev(fbfr, "NAME %% 'acq_tot'"));
  REQUIRE(boolev(fbfr, "NAME !% 'ACQ'"));
  REQUIRE(!boolev(fbfr, "NAME !% 'ACQ.*'"));

  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("AAB"), 0) == 1);
  REQUIRE(boolev(fbfr, "NAME %% 'A{2}B'"));
  REQUIRE(boolev(fbfr, "NAME %% 'A+B'"));
  REQUIRE(boolev(fbfr, "NAME %% 'A(A|X)B'"));
  REQUIRE(boolev(fbfr, "NAME %% 'A{1,}B'"));

  // 12.x keeps \\ verbatim in string constants, so the pattern reaches
  // the engine as an escaped (literal) plus; 22.x quotes the next
  // character instead and the plus becomes a quantifier
  REQUIRE(Fchg32(fbfr, NAME, 0, DECONST("A+"), 0) == 1);
#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(boolev(fbfr, "NAME %% 'A\\+'") == !fux::compat::is221);
#else
  boolev(fbfr, "NAME %% 'A\\+'");
#endif

  // an invalid pattern is rejected by Fboolco32 with FSYNTAX, not at
  // evaluation time
  REQUIRE((Fboolco32(DECONST("NAME %% '['")) == nullptr &&
           Ferror32 == FSYNTAX));
  // a numeric field on the left of %% is a compile-time FSYNTAX
  REQUIRE((Fboolco32(DECONST("SALARY %% '1.*'")) == nullptr &&
           Ferror32 == FSYNTAX));

  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression missing fields", "[fml32]") {
  // pinned on 12.2.2: a comparison against a field absent from the
  // buffer is false for every operator, including != and !%
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);

  REQUIRE(!boolev(fbfr, "NAME == 'x'"));
  REQUIRE(!boolev(fbfr, "NAME != 'x'"));
  REQUIRE(!boolev(fbfr, "NAME > 5"));
  REQUIRE(!boolev(fbfr, "NAME == 0"));
  REQUIRE(!boolev(fbfr, "NAME %% '.*'"));
  REQUIRE(!boolev(fbfr, "NAME !% 'x'"));

  // the rest of the expression still evaluates normally
  REQUIRE(boolev(fbfr, "NAME == 'x' || 1 == 1"));
  REQUIRE(!boolev(fbfr, "1 == 1 && NAME == 'x'"));
  REQUIRE(boolev(fbfr, "!(NAME == 'x')"));

  // arithmetic on a missing field yields 0 for the subexpression in
  // the boolean evaluator (Ffloatev32 treats the field as 0 instead,
  // pinned above)
  REQUIRE(!boolev(fbfr, "AGE + 5 == 5"));
  REQUIRE(!boolev(fbfr, "AGE + 5"));
  REQUIRE(boolev(fbfr, "!(AGE + 5)"));
  REQUIRE(boolev(fbfr, "(AGE + 5) == 5 || 1 == 1"));

  tpfree((char *)fbfr);
}

TEST_CASE("boolean expression string literals and trailing input", "[fml32]") {
  // 12.x string constants: only \hh (two hex digits) decodes to a
  // byte; every other backslash is an ordinary character and the
  // string still ends at the next quote (pinned on 12.2.2)
  auto fbfr = (FBFR32 *)tpalloc(DECONST("FML32"), DECONST("*"), 1024);
  auto NAME = Fldid32(DECONST("NAME"));

  REQUIRE(Fadd32(fbfr, NAME, DECONST("A\\B"), 0) == 1);
#ifdef FUXEDO_TUX_COMPAT
  REQUIRE(boolev(fbfr, "NAME == 'A\\B'") == !fux::compat::is221);
#else
  boolev(fbfr, "NAME == 'A\\B'");
#endif

  // tokens after a complete expression are a syntax error
  REQUIRE((Fboolco32(DECONST("1 == 1 extra")) == nullptr &&
           Ferror32 == FSYNTAX));
  REQUIRE((Fboolco32(DECONST("NAME == 'x' 'y'")) == nullptr &&
           Ferror32 == FSYNTAX));

  tpfree((char *)fbfr);
}
