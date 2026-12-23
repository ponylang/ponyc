#include <gtest/gtest.h>
#include <platform.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "util.h"

// C headers and functions that would have the same name as another one.

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define C_NAMES_CHANGE \
  "C code then has to include other_export.h for it, and call functions that " \
  "start with other_"

class ExportNamesTest : public PassTest
{
protected:
  std::string dir;

  virtual void SetUp()
  {
    PassTest::SetUp();
    dir = testing::TempDir() + "ponyc_export_names_" +
      testing::UnitTest::GetInstance()->current_test_info()->name();
    remove_dir();
    ASSERT_TRUE(std::filesystem::create_directory(dir));
    opt.output = dir.c_str();
  }

  virtual void TearDown()
  {
    PassTest::TearDown();
    remove_dir();
  }

  void remove_dir()
  {
    std::error_code error;
    std::filesystem::remove_all(dir, error);
    EXPECT_FALSE(error) << error.message();
  }

  bool has_header(const char* name)
  {
    return std::filesystem::exists(dir + "/" + name);
  }

  std::string read_header(const char* name)
  {
    std::ifstream file(dir + "/" + name);
    return std::string(std::istreambuf_iterator<char>(file),
      std::istreambuf_iterator<char>());
  }

  // Checks the position of the error at `index`, and its line of source, which
  // tells the packages apart.
  void check_error_on(size_t index, size_t line, const char* source)
  {
    DO(check_error_at(index, line, 1));
    EXPECT_STREQ(source, nth_error(index)->source);
  }

  // The same for the Info line `info` of the first error.
  void check_info_on(const char* info, size_t line, const char* source)
  {
    DO(check_info_at(info, line, 1));
    EXPECT_STREQ(source, find_info(0, info)->source);
  }
};


TEST_F(ExportNamesTest, TwoPackagesWithSameHeader)
{
  add_module("a/util",
    "primitive \\c_api\\ FromA\n"
    "  fun go(): U8 => 1\n");
  add_module("b/util",
    "primitive \\c_api\\ FromB\n"
    "  fun go(): U8 => 2\n");
  add_module("sub",
    "\n"
    "\n"
    "use \"b/util\"\n"
    "primitive Sub\n");

  const char* src =
    "\n"
    "use \"a/util\"\n"
    "use \"sub\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "two packages have the same C header 'util_export.h': a/util and b/util");
  DO(check_error_on(0, 3, "use \"b/util\""));
  DO(check_info_count(0, 3));
  DO(check_info_on("the other package is used here", 2, "use \"a/util\""));
  DO(check_info_on(
    "use one of them by a different name, as in: use other = \"b/util\"",
    3, "use \"b/util\""));
  DO(check_info_on(C_NAMES_CHANGE, 3, "use \"b/util\""));

  std::string header = read_header("util_export.h");
  EXPECT_NE(std::string::npos, header.find("util_FromA_go")) << header;
  EXPECT_EQ(std::string::npos, header.find("util_FromB_go")) << header;
}


TEST_F(ExportNamesTest, TwoPackagesWithSameHeaderAtEachUse)
{
  add_module("a/util",
    "primitive \\c_api\\ FromA\n"
    "  fun go(): U8 => 1\n");
  add_module("b/util",
    "primitive \\c_api\\ FromB\n"
    "  fun go(): U8 => 2\n");
  add_module("sub1",
    "use \"b/util\"\n"
    "primitive Sub1\n");
  add_module("sub2",
    "\n"
    "use \"b/util\"\n"
    "primitive Sub2\n");

  const char* src =
    "use \"a/util\"\n"
    "use \"sub1\"\n"
    "use \"sub2\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  const char* err = "two packages have the same C header 'util_export.h': "
    "a/util and b/util";
  TEST_ERRORS_2(src, err, err);
  DO(check_error_on(0, 1, "use \"b/util\""));
  DO(check_error_on(1, 2, "use \"b/util\""));
}


TEST_F(ExportNamesTest, TwoPackagesWithSameUseAlias)
{
  add_module("first",
    "primitive \\c_api\\ First\n"
    "  fun go(): U8 => 1\n");
  add_module("second",
    "primitive \\c_api\\ Second\n"
    "  fun go(): U8 => 2\n");
  add_module("sub",
    "use lib = \"second\"\n"
    "primitive Sub\n");

  const char* src =
    "use lib = \"first\"\n"
    "use \"sub\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "two packages have the same C header 'lib_export.h': first and second");
}


TEST_F(ExportNamesTest, TwoPackagesUsedAsOther)
{
  // The suggested name isn't the one that the package already has.
  add_module("first",
    "primitive \\c_api\\ First\n"
    "  fun go(): U8 => 1\n");
  add_module("second",
    "primitive \\c_api\\ Second\n"
    "  fun go(): U8 => 2\n");
  add_module("sub",
    "use other = \"second\"\n"
    "primitive Sub\n");

  const char* src =
    "use other = \"first\"\n"
    "use \"sub\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "two packages have the same C header 'other_export.h': first and second");
  DO(check_info_on(
    "use one of them by a different name, as in: use another = \"second\"",
    1, "use other = \"second\""));
  DO(check_info_on("C code then has to include another_export.h for it, and "
    "call functions that start with another_", 1, "use other = \"second\""));
}


TEST_F(ExportNamesTest, TwoPackagesWithSameFunction)
{
  // The headers have different names, but `-` isn't valid in a C name.
  add_module("a-b",
    "class \\c_api\\ Calc\n"
    "  fun first(): U8 => 1\n"
    "  fun go(): U8 => 1\n");
  add_module("a_b",
    "class \\c_api\\ Calc\n"
    "  fun go(): U8 => 2\n"
    "  fun last(): U8 => 2\n");
  add_module("sub",
    "\n"
    "\n"
    "use \"a_b\"\n"
    "primitive Sub\n");

  const char* src =
    "\n"
    "use \"a-b\"\n"
    "use \"sub\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "two packages have the same C function 'a_b_Calc_go': a-b and a_b");
  DO(check_error_on(0, 3, "use \"a_b\""));
  DO(check_info_count(0, 3));
  DO(check_info_on("the other package is used here", 2, "use \"a-b\""));
  DO(check_info_on(
    "use one of them by a different name, as in: use other = \"a_b\"",
    3, "use \"a_b\""));
  DO(check_info_on(C_NAMES_CHANGE, 3, "use \"a_b\""));

  EXPECT_TRUE(has_header("a-b_export.h"));
  EXPECT_FALSE(has_header("a_b_export.h"));
}


TEST_F(ExportNamesTest, TwoPackagesWithSameGeneratedFunction)
{
  // Every primitive has `eq` and `ne`.
  add_module("a-b",
    "primitive \\c_api\\ Calc\n"
    "  fun first(): U8 => 1\n");
  add_module("a_b",
    "primitive \\c_api\\ Calc\n"
    "  fun second(): U8 => 2\n");
  add_module("sub",
    "use \"a_b\"\n"
    "primitive Sub\n");

  const char* src =
    "use \"a-b\"\n"
    "use \"sub\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "two packages have the same C function 'a_b_Calc_eq': a-b and a_b");
}


TEST_F(ExportNamesTest, PackageWithHeaderOfTheProgram)
{
  // The program's own package has no `use`, so the error is at the `use` of
  // `lib/prog`.
  add_module("lib/prog",
    "primitive \\c_api\\ Other\n"
    "  fun go(): U8 => 1\n");

  const char* src =
    "\n"
    "use \"lib/prog\"\n"

    "primitive \\c_api\\ Mine\n"
    "  fun go(): U8 => 2\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "package lib/prog has the same C header 'prog_export.h' as the program");
  DO(check_error_on(0, 2, "use \"lib/prog\""));
  DO(check_info_count(0, 3));
  DO(check_info_on(
    "use the package by a different name, as in: use other = \"lib/prog\"",
    2, "use \"lib/prog\""));
  DO(check_info_on(C_NAMES_CHANGE, 2, "use \"lib/prog\""));
  DO(check_info_on("or give the program a different name with --bin-name",
    2, "use \"lib/prog\""));
}


TEST_F(ExportNamesTest, PackageWithFunctionOfTheProgram)
{
  add_module("Calc_go",
    "primitive \\c_api\\ Lib\n"
    "  fun f(): U8 => 1\n");

  const char* src =
    "\n"
    "use \"Calc_go\"\n"

    "primitive \\c_api\\ Calc\n"
    "  fun go_Lib_f(): U8 => 2\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "package Calc_go has the same C function 'Calc_go_Lib_f' as the program");
  DO(check_error_on(0, 2, "use \"Calc_go\""));
  DO(check_info_count(0, 2));
  DO(check_info_on(
    "use the package by a different name, as in: use other = \"Calc_go\"",
    2, "use \"Calc_go\""));
  DO(check_info_on(C_NAMES_CHANGE, 2, "use \"Calc_go\""));

  EXPECT_TRUE(has_header("Calc_go_export.h"));
  EXPECT_FALSE(has_header("prog_export.h"));
}


TEST_F(ExportNamesTest, MethodWithTheNameThatTheRuntimeCalls)
{
  const char* src =
    "actor \\c_api\\ Main\n"
    "  new create(env: Env) => None\n"
    "  fun tag runtime_override_defaults_oo(): U8 => 1";

  TEST_ERRORS_1(src,
    "this method can't be exported to C as "
    "'Main_runtime_override_defaults_oo': the runtime calls Main's "
    "runtime_override_defaults method by that name");
  DO(check_info_count(0, 1));
  DO(check_info_at("give the method a different name", 3, 3));
  DO(check_error_at(0, 3, 3));
  EXPECT_FALSE(has_header("prog_export.h"));
}


TEST_F(ExportNamesTest, MethodsNearlyNamedLikeTheOneTheRuntimeCalls)
{
  // C calls the first one Other_runtime_override_defaults_oo. Main isn't
  // exported, so C can't call the second one.
  const char* src =
    "primitive \\c_api\\ Other\n"
    "  fun runtime_override_defaults_oo(): U8 => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun tag runtime_override_defaults_oo(): U8 => 1";

  TEST_COMPILE(src);
  EXPECT_TRUE(has_header("prog_export.h"));
}


TEST_F(ExportNamesTest, ProgramUsedByItsOwnPackage)
{
  add_module("sub",
    "use \"prog\"\n"
    "primitive Sub\n");

  const char* src =
    "use \"sub\"\n"

    "primitive \\c_api\\ Mine\n"
    "  fun go(): U8 => 2\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}
