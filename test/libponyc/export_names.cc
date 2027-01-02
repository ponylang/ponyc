#include <gtest/gtest.h>
#include <platform.h>

#include <ast/stringtab.h>
#include <codegen/genexport.h>
#include <pkg/package.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "util.h"

// The C headers for \c_api\ types, and the names in them.

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define USE_OTHER \
  "the C files beside this file then have to include p_other_export.h, and " \
  "call functions whose names start with p_other_"

#define DECLARED_AGAIN(name, file) \
  "'" name "' is also the name in C of a \\c_api\\ method, and C treats this " \
  "function and the method as one function in " file

#define SAME_SYMBOL(name, file) \
  "'" name "' has the same symbol as a \\c_api\\ method, so a call to the " \
  "method in " file " can use this instead"

#define CLASH(method, name) \
  "the C function for this type's method '" method "' has the same name as a " \
  "C function that the program declares: '" name "'"

#define CHANGE_CAPABILITY(method, type, cap, object) \
  "C can't call '" method "': " type " is never " cap ", so change the " \
  "method to a 'fun box', 'fun " object "' or 'fun tag'"

class ExportNamesTest : public PassTest
{
protected:
  std::string dir;
  std::string output;

  virtual void SetUp()
  {
    PassTest::SetUp();
    dir = make_test_dir(testing::TempDir() + "ponyc_export_names");
    ASSERT_TRUE(std::filesystem::create_directory(dir + "/out"));
    output = dir + "/out";
    opt.output = output.c_str();
  }

  virtual void TearDown()
  {
    PassTest::TearDown();

    std::error_code error;
    std::filesystem::remove_all(dir, error);
    EXPECT_FALSE(error) << error.message();
  }

  void write_file(const std::string& path, const std::string& text)
  {
    std::filesystem::create_directories(
      std::filesystem::path(path).parent_path());
    // Text mode would put a \r at the end of each line on Windows.
    std::ofstream file(path, std::ios::binary);
    file << text;
    ASSERT_TRUE(file.good()) << path;
  }

  // Adds a package with files on disk. A package only gets headers if it has a
  // C file.
  void add_files(const char* package,
    const std::map<std::string, std::string>& files)
  {
    std::string path = dir + "/src/" + package;

    for(const auto& file : files)
      DO(write_file(path + "/" + file.first, file.second));

    add_module_path(package, path.c_str());
  }

  // Loads the program package from disk so ponyc compiles its own C files
  // through the C pass, then checks that it fails with `errs`.
  void test_program_files_errors(
    const std::map<std::string, std::string>& files, const char** errs)
  {
    DO(add_files("prog", files));
    add_module("builtin", default_builtin());
    ASSERT_TRUE(limit_passes(&opt, "c"));
    program = program_load(stringtab(opt.strtab, "prog"), &opt);
    ASSERT_EQ((ast_t*)NULL, program);
    DO(check_expected_errors(errs));
  }

  bool has_header(const std::string& name)
  {
    return std::filesystem::exists(output + "/" + name);
  }

  std::string read_header(const std::string& name)
  {
    std::ifstream file(output + "/" + name);
    EXPECT_TRUE(file.good()) << name;
    return std::string(std::istreambuf_iterator<char>(file),
      std::istreambuf_iterator<char>());
  }

  void check_header_has(const std::string& name, const char* text)
  {
    std::string header = read_header(name);
    EXPECT_NE(std::string::npos, header.find(text)) << header;
  }

  // The C functions that the header declares, without eq and ne.
  std::set<std::string> functions_in(const std::string& name)
  {
    std::string header = read_header(name);
    std::regex function("(\\w+)\\([^)]*\\);");
    std::set<std::string> found;

    for(std::sregex_iterator i(header.begin(), header.end(), function), end;
      i != end; ++i)
    {
      std::string f = (*i)[1];

      if(!std::regex_search(f, std::regex("_(eq|ne)$")))
        found.insert(f);
    }

    return found;
  }

  // Checks the position of the error at `index`, and its line of source, which
  // tells the packages apart.
  void check_error_on(size_t index, size_t line, const char* source)
  {
    DO(check_error_at(index, line, 1));
    EXPECT_STREQ(source, nth_error(index)->source);
  }

  // Checks the position of the error at `index`, and the name of its file.
  void check_error_in(size_t index, const char* file, size_t line, size_t pos)
  {
    DO(check_error_at(index, line, pos));
    ASSERT_NE((void*)NULL, nth_error(index)->file);
    EXPECT_EQ(file,
      std::filesystem::path(nth_error(index)->file).filename().string());
  }

  // Checks the position of the Info line `info` of the first error, and its
  // line of source.
  void check_info_on(const char* info, size_t line, const char* source)
  {
    DO(check_info_at(info, line, 1));
    EXPECT_STREQ(source, find_info(0, info)->source);
  }
};

static const char* const main_uses_sub =
  "use \"sub\"\n"
  "actor Main\n"
  "  new create(env: Env) => None";

static const char* const calc =
  "primitive \\c_api\\ Calc\n"
  "  fun go(): U8 => 1\n";


TEST_F(ExportNamesTest, PackageUsesTwoPackagesWithSameHeader)
{
  add_module("a/util", calc);
  add_module("b/util",
    "primitive \\c_api\\ Other\n"
    "  fun go(): U8 => 2\n");
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "\nuse \"a/util\"\n"},
    {"2.pony", "\n\nuse \"b/util\"\n"}}));

  TEST_ERRORS_1(main_uses_sub, "two packages have the same C header "
    "'p_util_export.h': a/util and b/util");
  DO(check_error_on(0, 3, "use \"b/util\""));
  DO(check_info_count(0, 3));
  DO(check_info_on("the other name comes from this use", 2,
    "use \"a/util\""));
  DO(check_info_on("use the package by a different name, as in: "
    "use other = \"b/util\"", 3, "use \"b/util\""));
  DO(check_info_on(USE_OTHER, 3, "use \"b/util\""));
}


TEST_F(ExportNamesTest, PackagesUseDifferentPackagesWithSameHeader)
{
  // Every primitive has `eq`, so these have the same functions too.
  add_module("a/util", calc);
  add_module("b/util", calc);
  DO(add_files("sub1", {{"shim.c", "int x;\n"}, {"1.pony",
    "use \"a/util\"\n"}}));
  DO(add_files("sub2", {{"shim.c", "int y;\n"}, {"1.pony",
    "use \"b/util\"\n"}}));

  const char* src =
    "use \"sub1\"\n"
    "use \"sub2\"\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("prog.sub1.c_api/p_util_export.h",
    "extern uint8_t p_util_Calc_go(void) "));
  DO(check_header_has("prog.sub2.c_api/p_util_export.h",
    "extern uint8_t p_util_Calc_go(void) "));
  EXPECT_NE(read_header("prog.sub1.c_api/p_util_export.h"),
    read_header("prog.sub2.c_api/p_util_export.h"));
}


TEST_F(ExportNamesTest, PackageWithoutCFiles)
{
  // The names would be the same in C, but there's no C code that uses them.
  add_module("a/util", calc);
  add_module("b/util", calc);
  add_module("sub", "use \"b/util\"\n");
  add_module("a-b", calc);
  add_module("a_b", calc);

  const char* src =
    "use \"a/util\"\n"
    "use \"sub\"\n"
    "use one = \"a-b\"\n"
    "use two = \"a_b\"\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_TRUE(std::filesystem::is_empty(output));
}


TEST_F(ExportNamesTest, HeadersOfTwoPackagesDifferInCase)
{
  add_module("a/foo", calc);
  add_module("b/Foo", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"a/foo\"\n"},
    {"2.pony", "use \"b/Foo\"\n"}}));

  TEST_ERRORS_1(main_uses_sub, "two C headers have names that differ only "
    "in case, which some file systems ignore: 'p_foo_export.h' for a/foo and "
    "'p_Foo_export.h' for b/Foo");
  DO(check_error_on(0, 1, "use \"b/Foo\""));
  DO(check_info_count(0, 3));
}


TEST_F(ExportNamesTest, HeadersOfOnePackageDifferInCase)
{
  add_module("lib", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use foo = \"lib\"\n"},
    {"2.pony", "use fOo = \"lib\"\n"}}));

  TEST_ERRORS_1(main_uses_sub, "two C headers have names that differ only "
    "in case, which some file systems ignore: 'p_foo_export.h' for lib and "
    "'p_fOo_export.h' for lib");
  DO(check_error_on(0, 1, "use fOo = \"lib\""));
}


TEST_F(ExportNamesTest, TwoPackagesWithSameFunction)
{
  add_module("lib1",
    "primitive \\c_api\\ B\n"
    "  fun c_D_go(): U8 => 1\n"
    "  fun c_D_run(): U8 => 1\n");
  add_module("lib2",
    "primitive \\c_api\\ D\n"
    "  fun go(): U8 => 2\n"
    "  fun run(): U8 => 2\n");
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use a = \"lib1\"\n"},
    {"2.pony", "use a_B_c = \"lib2\"\n"}}));

  // One error for the `use`, not one for each function.
  TEST_ERRORS_1(main_uses_sub, "two methods have the same C name "
    "'p_a_B_c_D_go': B.c_D_go in lib1 and D.go in lib2");
  DO(check_error_on(0, 1, "use a_B_c = \"lib2\""));
  DO(check_info_count(0, 3));
  DO(check_info_on("the other name comes from this use", 1,
    "use a = \"lib1\""));
}


TEST_F(ExportNamesTest, OnePackageUsedByTwoNamesWithSameFunction)
{
  add_module("lib",
    "primitive \\c_api\\ B\n"
    "  fun c_D_go(): U8 => 1\n"
    "primitive \\c_api\\ D\n"
    "  fun go(): U8 => 2\n");
  DO(add_files("sub", {{"shim.c", "int x;\n"}, {"1.pony",
    "use a = \"lib\"\n"
    "use a_B_c = \"lib\"\n"}}));

  TEST_ERRORS_1(main_uses_sub, "two methods have the same C name "
    "'p_a_B_c_D_go': B.c_D_go in lib and D.go in lib");
  DO(check_error_on(0, 2, "use a_B_c = \"lib\""));
}


TEST_F(ExportNamesTest, OnePackageUsedByTwoNames)
{
  add_module("lib", calc);
  DO(add_files("sub", {{"shim.c",
      "#include \"p_a_export.h\"\n"
      "#include \"p_b_export.h\"\n"
      "uint8_t x(void) { return p_a_Calc_go() + p_b_Calc_go(); }\n"},
    {"1.pony",
      "use a = \"lib\"\n"
      "use b = \"lib\"\n"}}));

  TEST_COMPILE(main_uses_sub);
}


TEST_F(ExportNamesTest, OnePackageUsedByNamesWithSameHeader)
{
  add_module("a-b", calc);
  DO(add_files("sub", {{"shim.c", "#include \"p_a_b_export.h\"\n"},
    {"1.pony", "use \"a-b\"\n"},
    {"2.pony", "use \"a-b\"\n"},
    {"3.pony", "use a_b = \"a-b\"\n"}}));

  TEST_COMPILE(main_uses_sub);
}


TEST_F(ExportNamesTest, OtherIsAlreadyTheName)
{
  add_module("first", calc);
  add_module("second", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use other = \"first\"\n"},
    {"2.pony", "use other = \"second\"\n"}}));

  TEST_ERRORS_1(main_uses_sub, "two packages have the same C header "
    "'p_other_export.h': first and second");
  DO(check_info_on("use the package by a different name, as in: "
    "use other2 = \"second\"", 1, "use other = \"second\""));
  DO(check_info_on("the C files beside this file then have to include "
    "p_other2_export.h, and call functions whose names start with "
    "p_other2_", 1, "use other = \"second\""));
}


TEST_F(ExportNamesTest, NamesFromUse)
{
  struct name_t { const char* path; const char* use; const char* prefix; };
  const std::vector<name_t> names = {
    {"mathlib", "use math = \"mathlib\"", "p_math"},
    {"a/util", "use \"a/util\"", "p_util"},
    {"a/util2", "use \"package:a/util2\"", "p_util2"},
    {"package", "use \"package\"", "p_package"},
    {"a/slash/", "use \"a/slash/\"", "p_slash"},
    {"a/slashes//", "use \"a/slashes//\"", "p_slashes"},
    {"a\\back", "use \"a\\\\back\"", "p_back"},
    {"a\\back2\\", "use \"a\\\\back2\\\\\"", "p_back2"},
    {"a-b", "use \"a-b\"", "p_a_b"},
    {"2d", "use \"2d\"", "p_2d"},
    {"dot/.", "use \"dot/.\"", "p__"},
    {"..", "use \"..\"", "p___"},
    {"/", "use \"package:/\"", "p_"},
    {"\xC3\xA9", "use \"\xC3\xA9\"", "p___"}};

  for(size_t i = 0; i < names.size(); i++)
  {
    SCOPED_TRACE(names[i].use);
    add_module(names[i].path, calc);
    std::string sub = "sub" + std::to_string(i);
    DO(add_files(sub.c_str(), {{"shim.c", "int x;\n"},
      {"1.pony", std::string(names[i].use) + "\n"}}));

    std::string src = "use \"" + sub + "\"\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    TEST_COMPILE(src.c_str());

    std::string prefix = names[i].prefix;
    DO(check_header_has("prog." + sub + ".c_api/" + prefix + "_export.h",
      ("extern uint8_t " + prefix + "_Calc_go(void) ").c_str()));
  }
}


TEST_F(ExportNamesTest, PackageWithItsOwnExports)
{
  // A package's own C code uses the names of the types.
  DO(add_files("sub", {{"shim.c",
      "#include \"export.h\"\n"
      "uint8_t x(void) { return Calc_go(); }\n"},
    {"1.pony", calc}}));

  const char* src =
    "use lib = \"sub\"\n"
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("prog.sub.c_api/export.h",
    "extern uint8_t Calc_go(void) __asm__(\""));
  DO(check_header_has("prog_export.h", "extern uint8_t Calc_go(void);"));

  // The program has no C files.
  EXPECT_FALSE(has_header("prog.main.c_api"));
}


TEST_F(ExportNamesTest, ProgramUsedByAnotherPackage)
{
  DO(add_files("sub", {{"shim.c",
      "#include \"p_prog_export.h\"\n"
      "uint8_t x(void) { return p_prog_Calc_go(); }\n"},
    {"1.pony", "use \"prog\"\n"}}));

  const char* src =
    "use \"sub\"\n"
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("prog_export.h", "extern uint8_t Calc_go(void);"));
}


TEST_F(ExportNamesTest, ProgramNameWithDirectory)
{
  opt.bin_name = "./util";
  add_module("util", calc);
  DO(add_files("sub", {{"shim.c", "#include \"p_util_export.h\"\n"},
    {"1.pony", "use \"util\"\n"}}));

  const char* src =
    "use \"sub\"\n"
    "primitive \\c_api\\ Mine\n"
    "  fun go(): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("util_export.h", "extern uint8_t Mine_go(void);"));
  DO(check_header_has("util.sub.c_api/p_util_export.h",
    "extern uint8_t p_util_Calc_go(void) "));
}


// Whether the exports of `program` get their headers if it's for `triple`.
static bool exports_for(ast_t* program, pass_opt_t* opt, const char* triple)
{
  std::string name(triple);
  char* saved = opt->triple;
  opt->triple = &name[0];
  bool ok = genexport_header(program, opt);
  opt->triple = saved;
  return ok;
}


TEST_F(ExportNamesTest, SymbolsOnMacOS)
{
  add_module("lib", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"lib\"\nuse \"prog\"\n"}}));

  const char* src =
    "use \"sub\"\n"
    "primitive \\c_api\\ Mine\n"
    "  fun go(): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  // Compiling the C file for macOS would need its SDK.
  DO(test_compile(src, "final"));
  ASSERT_TRUE(exports_for(program, &opt, "arm64-apple-macosx"));

  DO(check_header_has("prog.sub.c_api/p_prog_export.h",
    "extern uint8_t p_prog_Mine_go(void) __asm__(\"_Mine_go\");"));
  DO(check_header_has("prog.sub.c_api/p_lib_export.h",
    "extern uint8_t p_lib_Calc_go(void) __asm__(\"_lib$"));
  DO(check_header_has("prog_export.h", "extern uint8_t Mine_go(void);"));
}


static const char* const native128_triples[] = {"x86_64-unknown-linux-gnu",
  "aarch64-unknown-linux-gnu", "riscv64-unknown-linux-gnu",
  "arm64-apple-macosx"};

static const char* const other_triples[] = {"x86_64-pc-windows-msvc",
  "aarch64-pc-windows-msvc", "i686-unknown-linux-gnu",
  "armv7-unknown-linux-gnueabihf"};


TEST_F(ExportNamesTest, Int128WhereCHasIt)
{
  const char* src =
    "class \\c_api\\ C\n"
    "  fun f(x: U128): I128 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "final"));

  for(const char* triple : native128_triples)
  {
    SCOPED_TRACE(triple);
    ASSERT_TRUE(exports_for(program, &opt, triple));
    DO(check_header_has("prog_export.h", "extern __int128_t C_f(void* "));
    DO(check_header_has("prog_export.h", ", __uint128_t "));
  }
}


TEST_F(ExportNamesTest, Int128WhereCDoesNotHaveIt)
{
  const char* src =
    "type Big is U128\n"
    "trait T\n"
    "  fun inherited(): U128 => 1\n"
    "class Box[A: Any val] is T\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun get(): A => _a\n"
    "class \\c_api\\ C\n"
    "  fun parameter(a: U8, x: U128) => None\n"
    "  fun other(x: U64): U64 => x\n"
    "  fun result(): I128 => 1\n"
    "  fun alias(x: Big) => None\n"
    "  fun union(x: (Big | U128)) => None\n"
    "type \\c_api\\ B is Box[I128]\n"
    "actor \\c_api\\ Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(): U128 => 1\n"
    "primitive \\c_api\\ P\n"
    "  fun g(x: I128) => None";

  const char* in_field = "export a class that has this type in a field, and "
    "that has only the methods that C calls; it can pass a 128-bit integer as "
    "two U64s";

  DO(test_compile(src, "final"));

  for(const char* triple : other_triples)
  {
    SCOPED_TRACE(triple);
    size_t first = errors_get_count(opt.check.errors);
    ASSERT_FALSE(exports_for(program, &opt, triple));
    ASSERT_EQ(first + 4, errors_get_count(opt.check.errors));

    for(size_t i = first; i < first + 4; i++)
      EXPECT_STREQ("this type can't be exported to C for this target: it has "
        "methods with an I128 or a U128, and not every C compiler for the "
        "target has a type that matches", nth_error(i)->msg);

    DO(check_error_at(first, 8, 1));
    DO(check_info_count(first, 5));
    DO(check_info_at(first, "method 'parameter' has one here", 9, 27));
    DO(check_info_at(first, "method 'result' has one here", 11, 17));
    DO(check_info_at(first, "method 'alias' has one here", 12, 16));
    DO(check_info_at(first, "method 'union' has one here", 13, 21));
    DO(check_info_at(first, in_field, 8, 1));

    DO(check_error_at(first + 1, 14, 1));
    DO(check_info_count(first + 1, 3));
    DO(check_info_at(first + 1, "method 'get' has one here", 7, 14));
    DO(check_info_at(first + 1, "method 'inherited' has one here", 3, 20));
    DO(check_info_at(first + 1, in_field, 14, 1));

    DO(check_error_at(first + 2, 15, 1));
    DO(check_info_count(first + 2, 2));
    DO(check_info_at(first + 2, "method 'f' has one here", 17, 12));
    DO(check_info_at(first + 2, "make these methods private, or pass each "
      "number as two U64s", 15, 1));

    DO(check_error_at(first + 3, 18, 1));
    DO(check_info_count(first + 3, 2));
    DO(check_info_at(first + 3, "method 'g' has one here", 19, 12));
    DO(check_info_at(first + 3, "export a primitive that has only the methods "
      "that C calls, and that calls this type's methods; it can pass a 128-bit "
      "integer as two U64s", 18, 1));
  }
}


// None of these pass a 128-bit integer to C or return one to it.
TEST_F(ExportNamesTest, Int128InOtherPlaces)
{
  const char* src =
    "class \\c_api\\ C\n"
    "  fun pointer(x: Pointer[U128] tag) => None\n"
    "  fun union(x: (U128 | None)) => None\n"
    "  fun tuple(): (U128, U8) => (1, 2)\n"
    "  fun partial(): U128 ? => error\n"
    "  fun _private(): U128 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "final"));

  for(const char* triple : other_triples)
  {
    SCOPED_TRACE(triple);
    ASSERT_TRUE(exports_for(program, &opt, triple));
    ASSERT_EQ((std::set<std::string>{"C_pointer", "C_union"}),
      functions_in("prog_export.h"));
  }
}


TEST_F(ExportNamesTest, HeadersOfAnEarlierCompile)
{
  add_module("lib", calc);
  DO(add_files("sub", {{"shim.c", "#include \"p_lib_export.h\"\n"},
    {"1.pony", "use \"lib\"\n"}}));
  std::string old = std::string(opt.output) + "/prog.sub.c_api/";
  DO(write_file(old + "p_old_export.h", ""));
  DO(write_file(old + "p__export.h", ""));
  DO(write_file(old + "export.h", ""));
  DO(write_file(old + "p_export.h", ""));
  DO(write_file(old + "notes.h", ""));

  TEST_COMPILE(main_uses_sub);
  EXPECT_TRUE(has_header("prog.sub.c_api/p_lib_export.h"));
  EXPECT_FALSE(has_header("prog.sub.c_api/p_old_export.h"));
  EXPECT_FALSE(has_header("prog.sub.c_api/p__export.h"));
  EXPECT_FALSE(has_header("prog.sub.c_api/export.h"));
  EXPECT_TRUE(has_header("prog.sub.c_api/p_export.h"));
  EXPECT_TRUE(has_header("prog.sub.c_api/notes.h"));
}


TEST_F(ExportNamesTest, SameHeaderAtEachUse)
{
  // Every primitive has `eq`, so the functions have the same names too.
  add_module("a/util", calc);
  add_module("b/util", calc);
  add_module("c/util", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"a/util\"\n"},
    {"2.pony", "\nuse \"b/util\"\n"},
    {"3.pony", "\n\nuse \"c/util\"\n"},
    {"4.pony", "\n\n\nuse \"b/util\"\n"}}));

  TEST_ERRORS_3(main_uses_sub,
    "two packages have the same C header 'p_util_export.h': a/util and b/util",
    "two packages have the same C header 'p_util_export.h': a/util and c/util",
    "two packages have the same C header 'p_util_export.h': a/util and b/util");
  DO(check_error_on(0, 2, "use \"b/util\""));
  DO(check_error_on(1, 3, "use \"c/util\""));
  DO(check_error_on(2, 4, "use \"b/util\""));

  // Doing what each error says can't make another clash.
  DO(check_info_at(0, "use the package by a different name, as in: "
    "use other = \"b/util\"", 2, 1));
  DO(check_info_at(1, "use the package by a different name, as in: "
    "use other2 = \"c/util\"", 3, 1));
  DO(check_info_at(2, "use the package by a different name, as in: "
    "use other3 = \"b/util\"", 4, 1));
}


TEST_F(ExportNamesTest, OldHeaderThatCannotBeRemoved)
{
  add_module("lib", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"}, {"1.pony", "use \"lib\"\n"}}));
  std::string shims = std::string(opt.output) + "/prog.sub.c_api";
  DO(write_file(shims + "/p_old_export.h/file", ""));

  DO(test_error(main_uses_sub, "ir"));
  ASSERT_EQ((size_t)1, errors_get_count(opt.check.errors));
  EXPECT_NE(nullptr, strstr(nth_error(0)->msg,
    "couldn't remove the old export header ")) << nth_error(0)->msg;
  EXPECT_NE(nullptr, strstr(nth_error(0)->msg, "p_old_export.h: "))
    << nth_error(0)->msg;
}


// The error has the path as source code, with its escapes.
TEST_F(ExportNamesTest, SuggestedUseHasEscapes)
{
  add_module("a/util", calc);
  add_module("b\\util", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"a/util\"\n"},
    {"2.pony", "use \"b\\\\util\"\n"}}));

  DO(test_error(main_uses_sub, "ir"));
  DO(check_info_on("use the package by a different name, as in: "
    "use other = \"b\\\\util\"", 1, "use \"b\\\\util\""));
}


TEST_F(ExportNamesTest, OtherIsTheLastPartOfAPath)
{
  add_module("a/other", calc);
  add_module("b/Other", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"a/other\"\n"},
    {"2.pony", "use \"b/Other\"\n"},
    {"3.pony", "use other2 = \"a/other\"\n"}}));

  TEST_ERRORS_1(main_uses_sub, "two C headers have names that differ only in "
    "case, which some file systems ignore: 'p_other_export.h' for a/other and "
    "'p_Other_export.h' for b/Other");
  DO(check_info_on("use the package by a different name, as in: "
    "use other3 = \"b/Other\"", 1, "use \"b/Other\""));
}


TEST_F(ExportNamesTest, AliasOfTypeInAnotherPackage)
{
  // C code that ponyc doesn't compile can only use the program's own names.
  add_module("lib", "primitive Calc\n  fun go(): U8 => 1\n");

  const char* src =
    "use lib = \"lib\"\n"
    "type \\c_api\\ Mine is lib.Calc\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("prog_export.h", "extern uint8_t Mine_go(void);"));
}


TEST_F(ExportNamesTest, UsedPackageWithoutExports)
{
  add_module("a/util", "primitive Calc\n");
  add_module("b/util", calc);
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"a/util\"\n"},
    {"2.pony", "use \"b/util\"\n"}}));

  TEST_COMPILE(main_uses_sub);
  DO(check_header_has("prog.sub.c_api/p_util_export.h",
    "extern uint8_t p_util_Calc_go(void) "));
}


TEST_F(ExportNamesTest, IndirectlyUsedPackage)
{
  add_module("lib", calc);
  add_module("between", "use \"lib\"\n");
  DO(add_files("sub", {{"shim.c", "int x;\n"},
    {"1.pony", "use \"between\"\n"}}));

  TEST_COMPILE(main_uses_sub);
  EXPECT_FALSE(has_header("prog.sub.c_api"));
}


TEST_F(ExportNamesTest, Builtin)
{
  std::string builtin = std::string(default_builtin()) + calc;
  set_builtin(builtin.c_str());
  DO(add_files("sub1", {{"shim.c", "int x;\n"}, {"1.pony", ""}}));
  DO(add_files("sub2", {{"shim.c",
      "#include \"p_b_export.h\"\n"
      "uint8_t y(void) { return p_b_Calc_go(); }\n"},
    {"1.pony", "use b = \"builtin\"\n"}}));

  const char* src =
    "use \"sub1\"\n"
    "use \"sub2\"\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_FALSE(has_header("prog.sub1.c_api"));
}


TEST_F(ExportNamesTest, HeadersInOneFile)
{
  // The names have to work as pointers too. This only compiles the C file.
  add_module("lib", calc);
  DO(add_files("sub", {{"shim.c",
      "#include \"export.h\"\n"
      "#include \"p_lib_export.h\"\n"
      "#include \"p_again_export.h\"\n"
      "#include \"p_prog_export.h\"\n"
      "#include \"prog_export.h\"\n"
      "#include \"p_lib_export.h\"\n"
      "#include \"export.h\"\n"
      "typedef uint8_t (*fn)(void);\n"
      "uint8_t x(int i)\n"
      "{\n"
      "  fn fns[] = {Own_go, p_lib_Calc_go, p_again_Calc_go,\n"
      "    p_prog_Mine_go, Mine_go};\n"
      "  return fns[i]();\n"
      "}\n"},
    {"1.pony",
      "use \"cincludedir:" +
        std::filesystem::path(output).generic_string() + "\"\n"
      "use \"prog\"\n"
      "use \"lib\"\n"
      "use again = \"lib\"\n"
      "primitive \\c_api\\ Own\n"
      "  fun go(): U8 => 3\n"}}));

  const char* src =
    "use \"sub\"\n"
    "primitive \\c_api\\ Mine\n"
    "  fun go(): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(ExportNamesTest, CHeaderDeclaresFunctionWithNameOfExport)
{
  DO(add_files("sub", {{"shim.c",
      "#include \"clib.h\"\n"
      "#include \"export.h\"\n"
      "uint8_t x(void) { return Calc_go(); }\n"},
    {"clib.h",
      "#include <stdint.h>\n"
      "uint8_t Calc_go(void);\n"},
    {"1.pony", calc}}));

  TEST_ERRORS_1(main_uses_sub, DECLARED_AGAIN("Calc_go", "shim.c"));
  DO(check_error_in(0, "clib.h", 2, 9));
  DO(check_info_count(0, 3));
  errormsg_t* here = find_info(0, "the method is declared here");
  ASSERT_NE((void*)NULL, here);
  EXPECT_EQ("export.h",
    std::filesystem::path(here->file).filename().string());
  DO(check_info_at("in Pony, give the \\c_api\\ type, its type alias or the "
    "method a different name", 2, 9));
  DO(check_info_at("if this is meant to be the method, remove this "
    "declaration", 2, 9));
}


TEST_F(ExportNamesTest, CFilesDeclareFunctionWithNameOfExport)
{
  struct
  {
    const char* name;
    const char* shim;
    const char* file;
    size_t line;
    size_t pos;
  } cases[] =
  {
    {"header_after",
      "#include \"export.h\"\n"
      "#include \"clib.h\"\n",
      "clib.h", 2, 9},
    {"declaration",
      "#include \"export.h\"\n"
      "uint8_t Calc_go(void);\n",
      "shim.c", 2, 9},
    {"block",
      "#include \"export.h\"\n"
      "void x(void) {\n"
      "  extern uint8_t Calc_go(void);\n"
      "}\n",
      "shim.c", 3, 18},
    {"block_before",
      "#include <stdint.h>\n"
      "void x(void) {\n"
      "  extern uint8_t Calc_go(void);\n"
      "}\n"
      "#include \"export.h\"\n",
      "shim.c", 3, 18},
    {"export_in_block",
      "#include <stdbool.h>\n"
      "#include <stddef.h>\n"
      "#include \"clib.h\"\n"
      "uint8_t x(void) {\n"
      "#include \"export.h\"\n"
      "  return Calc_go();\n"
      "}\n",
      "clib.h", 2, 9},
    {"both_in_blocks",
      "#include <stdbool.h>\n"
      "#include <stddef.h>\n"
      "#include <stdint.h>\n"
      "uint8_t x(void) {\n"
      "#include \"export.h\"\n"
      "  return Calc_go();\n"
      "}\n"
      "uint8_t y(void) {\n"
      "#include \"clib.h\"\n"
      "  return Calc_go();\n"
      "}\n",
      "clib.h", 2, 9},
    {"definition",
      "#include \"export.h\"\n"
      "uint8_t Calc_go(void) { return 7; }\n",
      "shim.c", 2, 9},
    {"definition_before",
      "#include <stdint.h>\n"
      "uint8_t Calc_go(void) { return 7; }\n"
      "#include \"export.h\"\n",
      "shim.c", 2, 9},
    {"static_before",
      "#include <stdint.h>\n"
      "static inline uint8_t Calc_go(void) { return 7; }\n"
      "#include \"export.h\"\n",
      "shim.c", 2, 23},
    {"system_header",
      "#include \"system.h\"\n"
      "#include \"export.h\"\n",
      "system.h", 3, 9},
    {"twice",
      "#include \"clib.h\"\n"
      "uint8_t Calc_go(void);\n"
      "#include \"export.h\"\n"
      "uint8_t Calc_go(void);\n",
      "clib.h", 2, 9},
    {"twice_after",
      "#include \"export.h\"\n"
      "#include \"clib.h\"\n"
      "uint8_t Calc_go(void);\n",
      "clib.h", 2, 9},
#ifdef PLATFORM_IS_MACOSX
    // ponyc only turns on blocks in C for macOS.
    {"both_in_c_blocks",
      "#include <stdbool.h>\n"
      "#include <stddef.h>\n"
      "#include <stdint.h>\n"
      "uint8_t (^a)(void) = ^{\n"
      "#include \"export.h\"\n"
      "return Calc_go(); };\n"
      "uint8_t (^b)(void) = ^{\n"
      "extern uint8_t Calc_go(void);\n"
      "return Calc_go(); };\n",
      "shim.c", 8, 16},
#endif
    // The same file as export.h, by a different path.
    {"other_path",
      "#include \"clib.h\"\n"
      "#include \"../../out/prog.other_path.c_api/export.h\"\n",
      "clib.h", 2, 9}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    DO(add_files(c.name, {{"shim.c", c.shim},
      {"clib.h",
        "#include <stdint.h>\n"
        "uint8_t Calc_go(void);\n"},
      {"system.h",
        "#pragma GCC system_header\n"
        "#include <stdint.h>\n"
        "uint8_t Calc_go(void);\n"},
      {"1.pony", calc}}));

    std::string src = std::string("use \"") + c.name + "\"\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    TEST_ERRORS_1(src.c_str(), DECLARED_AGAIN("Calc_go", "shim.c"));
    DO(check_error_in(0, c.file, c.line, c.pos));

    // The next compile starts without errors.
    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
  }
}


TEST_F(ExportNamesTest, OwnHeaderHasNameOfExportHeader)
{
  DO(add_files("sub", {{"shim.c",
      "#include \"export.h\"\n"
      "#include <export.h>\n"},
    {"export.h",
      "#include <stdint.h>\n"
      "uint8_t Calc_go(void);\n"},
    {"1.pony", calc}}));

  TEST_ERRORS_1(main_uses_sub, DECLARED_AGAIN("Calc_go", "shim.c"));
  DO(check_error_in(0, "export.h", 2, 9));
  errormsg_t* here = find_info(0, "the method is declared here");
  ASSERT_NE((void*)NULL, here);
  EXPECT_STRNE(nth_error(0)->file, here->file);
}


TEST_F(ExportNamesTest, CFileHasSymbolOfProgramsExport)
{
  // In C, the method is p_prog_Mine_go, but its symbol is Mine_go.
  DO(add_files("sub", {
    {"1_function.c",
      "#include \"p_prog_export.h\"\n"
      "static uint8_t Mine_go(void) { return 7; }\n"
      "uint8_t x1(void) { return p_prog_Mine_go() + Mine_go(); }\n"},
    {"2_variable.c",
      "#include \"p_prog_export.h\"\n"
      "static uint8_t Mine_go = 7;\n"
      "uint8_t x2(void) { return p_prog_Mine_go() + Mine_go; }\n"},
    {"3_other.c",
      "#include \"p_prog_export.h\"\n"
      "uint8_t Mine_go(void);\n"
      "static uint8_t Mine_stop(void) { return 7; }\n"
      "uint8_t x3(void) {\n"
      "  return p_prog_Mine_go() + Mine_go() + Mine_stop();\n"
      "}\n"
      "uint8_t y3(void) { uint8_t Mine_go = 7; return Mine_go; }\n"},
    {"4_type.c",
      "#include \"p_prog_export.h\"\n"
      "typedef uint8_t Mine_go;\n"},
    {"5_inline.c",
      "#include \"p_prog_export.h\"\n"
      "inline uint8_t Mine_go(void) { return 7; }\n"
      "uint8_t x5(void) { return p_prog_Mine_go(); }\n"},
    {"6_label.c",
      "#include \"p_prog_export.h\"\n"
      "#define SYMBOL2(prefix) #prefix \"Mine_go\"\n"
      "#define SYMBOL(prefix) SYMBOL2(prefix)\n"
      "static uint8_t f(void);\n"
      "static uint8_t f(void) __asm__(SYMBOL(__USER_LABEL_PREFIX__));\n"
      "static uint8_t f(void) { return 7; }\n"
      "uint8_t x6(void) { return p_prog_Mine_go() + f(); }\n"},
    {"7_two_headers.c",
      "#include \"p_prog_export.h\"\n"
      "#include \"p_again_export.h\"\n"
      "static uint8_t Mine_go(void) { return 7; }\n"
      "uint8_t x7(void) {\n"
      "  return p_prog_Mine_go() + p_again_Mine_go() + Mine_go();\n"
      "}\n"},
    {"8_local.c",
      "#include \"p_prog_export.h\"\n"
      "#define SYMBOL2(prefix) #prefix \"Mine_go\"\n"
      "#define SYMBOL(prefix) SYMBOL2(prefix)\n"
      "uint8_t x8(void) {\n"
      "  static uint8_t v __asm__(SYMBOL(__USER_LABEL_PREFIX__)) = 7;\n"
      "  return p_prog_Mine_go() + v;\n"
      "}\n"},
    {"9_other_symbol.c",
      "#include \"p_prog_export.h\"\n"
      "static uint8_t Mine_go(void) __asm__(\"other_symbol\");\n"
      "static uint8_t Mine_go(void) { return 7; }\n"
      "uint8_t x9(void) {\n"
      "  return p_prog_Mine_go() + Mine_go();\n"
      "}\n"
      "uint8_t y9(void) { static uint8_t Mine_go = 7; return Mine_go; }\n"},
    {"a_overloadable.c",
      "#include \"p_prog_export.h\"\n"
      "__attribute__((overloadable)) static uint8_t Mine_go(void) {\n"
      "  return 7;\n"
      "}\n"
      "uint8_t xa(void) { return p_prog_Mine_go() + Mine_go(); }\n"},
    {"b_weak.c",
      "#include \"p_prog_export.h\"\n"
      "__attribute__((weak)) uint8_t Mine_go(void) { return 7; }\n"
      "uint8_t xb(void) { return p_prog_Mine_go(); }\n"},
    {"c_weak_inline.c",
      "#include \"p_prog_export.h\"\n"
      "__attribute__((weak)) inline uint8_t Mine_go(void) { return 7; }\n"
      "uint8_t xc(void) { return p_prog_Mine_go(); }\n"},
    {"d_weakref.c",
      "#include \"p_prog_export.h\"\n"
      "static uint8_t Mine_go(void) __attribute__((weakref(\"other\")));\n"
      "uint8_t xd(void) { return p_prog_Mine_go() + Mine_go(); }\n"},
    {"e_exact_label.c",
      "#include \"p_prog_export.h\"\n"
      "#define SYMBOL2(prefix) \"\\1\" #prefix \"Mine_go\"\n"
      "#define SYMBOL(prefix) SYMBOL2(prefix)\n"
      "static uint8_t f(void) __asm__(SYMBOL(__USER_LABEL_PREFIX__));\n"
      "static uint8_t f(void) { return 7; }\n"
      "uint8_t xe(void) { return p_prog_Mine_go() + f(); }\n"},
    {"1.pony", "use \"prog\"\nuse again = \"prog\"\n"}}));

  const char* src =
    "use \"sub\"\n"
    "primitive \\c_api\\ Mine\n"
    "  fun go(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    SAME_SYMBOL("Mine_go", "1_function.c"),
    SAME_SYMBOL("Mine_go", "2_variable.c"),
    SAME_SYMBOL("Mine_go", "5_inline.c"),
    SAME_SYMBOL("f", "6_label.c"),
    SAME_SYMBOL("Mine_go", "7_two_headers.c"),
    SAME_SYMBOL("v", "8_local.c"),
#ifndef PLATFORM_IS_MACOSX
    // For macOS, clang puts its own \1 before a label, so this one is part of
    // the symbol, and the symbols differ.
    SAME_SYMBOL("f", "e_exact_label.c"),
#endif
    NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_in(0, "1_function.c", 2, 16));
  DO(check_error_in(1, "2_variable.c", 2, 16));
  DO(check_error_in(2, "5_inline.c", 2, 16));
  DO(check_error_in(3, "6_label.c", 4, 16));
  DO(check_error_in(4, "7_two_headers.c", 3, 16));
  DO(check_error_in(5, "8_local.c", 5, 18));
#ifndef PLATFORM_IS_MACOSX
  DO(check_error_in(6, "e_exact_label.c", 4, 16));
#endif
  DO(check_info_count(0, 2));
  EXPECT_TRUE(find_info(0, "the method is declared here") != NULL);
  DO(check_info_at("give this a different name, or in Pony, give the "
    "\\c_api\\ type, its type alias or the method a different name", 2, 16));

  // The label isn't on the declaration that the error is for.
  DO(check_info_at(3, "give this a different label, or in Pony, give the "
    "\\c_api\\ type, its type alias or the method a different name", 4, 16));
}


TEST_F(ExportNamesTest, CFileDeclaresTwoFunctionsOfUsedPackage)
{
  add_module("lib",
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 1\n"
    "  fun stop(): U8 => 1\n");
  DO(add_files("sub", {{"shim.c",
      "#include \"p_lib_export.h\"\n"
      "uint8_t p_lib_Calc_go(void);\n"
      "uint8_t p_lib_Calc_stop(void);\n"},
    {"1.pony", "use \"lib\"\n"}}));

  TEST_ERRORS_2(main_uses_sub, DECLARED_AGAIN("p_lib_Calc_go", "shim.c"),
    DECLARED_AGAIN("p_lib_Calc_stop", "shim.c"));
  DO(check_error_in(0, "shim.c", 2, 9));
  DO(check_error_in(1, "shim.c", 3, 9));
  DO(check_info_count(0, 3));
  DO(check_info_at("use the two functions in different C files, or in Pony, "
    "use the package by a different name, which changes the names of its "
    "header and functions in C", 2, 9));
}


TEST_F(ExportNamesTest, CMacroRenamesFunctionWithNameOfExport)
{
  // The macro renames the function in export.h too.
  DO(add_files("sub", {{"shim.c",
      "#include <stdint.h>\n"
      "#define Calc_go Calc_go_v2\n"
      "uint8_t Calc_go(void);\n"
      "#include \"export.h\"\n"},
    {"1.pony", calc}}));

  TEST_ERRORS_1(main_uses_sub, DECLARED_AGAIN("Calc_go_v2", "shim.c"));
  DO(check_error_in(0, "shim.c", 3, 9));
}


TEST_F(ExportNamesTest, CFileUsesFunctionBeforeDeclarationOfExport)
{
  // Clang's own error doesn't say that the function is a method.
  DO(add_files("sub", {{"shim.c",
      "#include <stdint.h>\n"
      "uint8_t Calc_go(void);\n"
      "uint8_t x(void) { return Calc_go(); }\n"
      "#include \"export.h\"\n"},
    {"1.pony", calc}}));

  TEST_ERRORS_2(main_uses_sub,
    "cannot apply asm label to function after its first use",
    DECLARED_AGAIN("Calc_go", "shim.c"));
}


TEST_F(ExportNamesTest, CFileCallsExportBeforeItsHeader)
{
  // There's no second declaration here, only an #include that comes too late.
  // An implicit declaration returns an int. With another result type, clang
  // reports conflicting types instead.
  DO(add_files("sub", {{"shim.c",
      "#include <stdint.h>\n"
      "int32_t x(void) { return Calc_go(); }\n"
      "#include \"export.h\"\n"},
    {"1.pony",
      "primitive \\c_api\\ Calc\n"
      "  fun go(): I32 => 1\n"}}));

  TEST_ERRORS_2(main_uses_sub,
    "call to undeclared function 'Calc_go'; ISO C99 and later do not support "
    "implicit function declarations",
    "cannot apply asm label to function after its first use");
}


TEST_F(ExportNamesTest, CFileDeclaresExportWithOtherType)
{
  DO(add_files("sub", {{"shim.c",
      "long Calc_go(void);\n"
      "#include \"export.h\"\n"},
    {"1.pony", calc}}));

  TEST_ERRORS_1(main_uses_sub, "conflicting types for 'Calc_go'");
}


TEST_F(ExportNamesTest, UndecidedUnionInSignature)
{
  struct
  {
    const char* type;
    int errors;
  } const cases[] = {
    // Nothing exports the methods with a tuple, because C has no type for it.
    {"primitive \\c_api\\ Exported\n"
      "  fun skipped(x: Undecided, y: (U8, U8)): U8 => 1\n", 1},
    {"primitive \\c_api\\ Exported\n"
      "  fun exported(x: Undecided): U8 => 1\n", 1},
    {"primitive \\c_api\\ Exported\n"
      "  fun twice(y: (U8, U8), x: Undecided): Undecided => x\n", 2},
    // Only with a U8 as T, ponyc can't tell whether the tuples are equivalent.
    {"type \\c_api\\ Exported is Generic[U8]\n"
      "primitive Generic[T: Any val]\n"
      "  fun skipped(x: ((T, Grow1[U8]) | (U8, Grow3[U8])),\n"
      "    y: (U8, U8)): U8 => 1\n", 1}};

  for(auto& c : cases)
  {
    std::string src = std::string(
      "interface Grow1[T]\n"
      "  fun f(): Grow1[Array[T]]\n"
      "interface Grow2[T]\n"
      "  fun f(): Grow2[Array[T]]\n"
      "  fun more()\n"
      "interface Grow3[T]\n"
      "  fun f(): Grow3[Array[T]]\n"
      "type Undecided is ((U8, Grow1[U8]) | (U8, Grow2[U8]))\n")
      + c.type +
      "  fun ok(): U8 => 1\n"

      "actor Main\n"
      "  new create(env: Env) => None";
    const char* err =
      "can't decide whether one of the tuples in the union includes all the";
    const char* errs[] = {err, (c.errors == 2) ? err : NULL, NULL};

    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "ir", errs));
  }
}


TEST_F(ExportNamesTest, UndecidedUnionThatIsAllowed)
{
  // In `wide`, the union is a pointer, because one of its members isn't a
  // tuple. C can't call the other methods with the union, whatever their types
  // are.
  const char* src =
    "interface Grow1[T]\n"
    "  fun f(): Grow1[Array[T]]\n"
    "interface Grow2[T]\n"
    "  fun f(): Grow2[Array[T]]\n"
    "  fun more()\n"
    "type Undecided is ((U8, Grow1[U8]) | (U8, Grow2[U8]))\n"

    "primitive \\c_api\\ Exported\n"
    "  fun ok(): U8 => 1\n"
    "  fun wide(x: (Undecided | None)): U8 => 1\n"
    "  fun ref mutable(x: Undecided): U8 => 1\n"
    "  fun partial(x: Undecided): U8 ? => error\n"
    "  fun generic[A](x: Undecided): U8 => 1\n"
    "  fun _private(x: Undecided): U8 => 1\n"
    "  fun @bare(x: Undecided): U8 => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(ExportNamesTest, DeclarationInPackageUsedTwice)
{
  add_module("lib",
    "\n"
    "primitive \\c_api\\ Bad\n"
    "  fun eq(that: Bad): (U8, U8) => (1, 2)\n"
    "  fun ne(that: Bad): (U8, U8) => (1, 2)\n");
  add_module("sub", "use \"lib\"\n");

  const char* src =
    "use \"lib\"\n"
    "use \"sub\"\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'Bad' has no exportable methods");
  DO(check_error_at(0, 2, 1));
}


TEST_F(ExportNamesTest, EachDeclarationThatCannotBeExported)
{
  const char* bad =
    "  fun eq(that: Bad): (U8, U8) => (1, 2)\n"
    "  fun ne(that: Bad): (U8, U8) => (1, 2)\n";
  std::string lib = "primitive \\c_api\\ Bad\n" + std::string(bad);
  add_module("lib", lib.c_str());

  std::string src =
    "use lib = \"lib\"\n"
    "primitive \\c_api\\ Bad\n" + std::string(bad) +
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src.c_str(), "exported type 'Bad' has no exportable methods",
    "exported type 'Bad' has no exportable methods");
  DO(check_error_at(0, 2, 1));
  DO(check_error_at(1, 1, 1));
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


TEST_F(ExportNamesTest, DeclaresCFunctionWithTheNameThatTheRuntimeCalls)
{
  const char* src =
    "use @Main_runtime_override_defaults_oo[U8]()\n"
    "actor \\c_api\\ Main\n"
    "  new create(env: Env) => None\n"
    "  fun tag runtime_override_defaults_oo(): U8 => 1";

  // Not a second error for the C function.
  TEST_ERRORS_1(src,
    "this method can't be exported to C as "
    "'Main_runtime_override_defaults_oo': the runtime calls Main's "
    "runtime_override_defaults method by that name");
}


TEST_F(ExportNamesTest, ProgramDeclaresCFunctionWithNameOfItsExport)
{
  const char* src =
    "use @Calc_go[U8]()\n"
    "\n"
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => @Calc_go()";

  // A header from an earlier compile stays.
  DO(write_file(output + "/prog_export.h", "old"));

  TEST_ERRORS_1(src, CLASH("go", "Calc_go"));
  DO(check_error_at(0, 3, 1));
  DO(check_info_count(0, 3));
  DO(check_info_at("the other C function is declared here", 1, 5));
  DO(check_info_at("give the type or the method a different name", 3, 1));
  DO(check_info_at("if 'Calc_go' is meant to be the Pony method here, remove "
    "this declaration and call the method from Pony", 1, 5));
  EXPECT_EQ("old", read_header("prog_export.h"));
}


TEST_F(ExportNamesTest, PackageDeclaresCFunctionWithNameOfProgramsExport)
{
  add_module("sub",
    "\n"
    "use @Calc_go[U8]()\n"
    "primitive Sub\n"
    "  fun go(): U8 => @Calc_go()");

  const char* src =
    "use \"sub\"\n"
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => Sub.go()";

  TEST_ERRORS_1(src, CLASH("go", "Calc_go"));
  DO(check_error_at(0, 2, 1));
  DO(check_info_at("the other C function is declared here", 2, 5));
}


// A declaration that nothing calls is an error, and so is one with a false
// condition. On every platform, one of these two conditions is false.
TEST_F(ExportNamesTest, DeclaresCFunctionsForOnePlatform)
{
  const char* src =
    "use @Calc_go[U8]() if windows\n"
    "use @Calc_run[U8]() if not windows\n"
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 1\n"
    "  fun run(): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src, CLASH("go", "Calc_go"), CLASH("run", "Calc_run"));
}


TEST_F(ExportNamesTest, DeclaresCFunctionInTwoFiles)
{
  DO(add_files("sub", {{"1.pony", "use @Calc_go[U8]()\n"},
    {"2.pony", "\nuse @Calc_go[U8]()\n"}}));
  add_module("other", "\n\nuse @Calc_go[U8]()\n");

  const char* src =
    "use \"sub\"\n"
    "use \"other\"\n"
    "primitive \\c_api\\ Calc\n"
    "  fun go(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, CLASH("go", "Calc_go"));
  DO(check_info_count(0, 3));
  DO(check_info_at("the other C function is declared here", 1, 5));
}


TEST_F(ExportNamesTest, DeclaresCFunctionWithNameOfAliasOrInheritedMethod)
{
  // The methods can be in a package that the author of the program can't
  // change, so the errors are at the declarations with \c_api\.
  add_module("lib",
    "trait Runs\n"
    "  fun run(): U8 => 1\n"
    "primitive Hidden\n"
    "  fun go(): U8 => 1\n");

  const char* src =
    "use lib = \"lib\"\n"
    "use @Alias_go[U8]()\n"
    "use @Child_run[U8]()\n"
    "type \\c_api\\ Alias is lib.Hidden\n"
    "primitive \\c_api\\ Child is lib.Runs\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src, CLASH("go", "Alias_go"), CLASH("run", "Child_run"));
  DO(check_error_at(0, 4, 1));
  DO(check_info_at(0, "give the type alias a different name", 4, 1));
  DO(check_error_at(1, 5, 1));
  DO(check_info_at(1, "give the type or the method a different name", 5, 1));
}


TEST_F(ExportNamesTest, DeclaresNameOfPackagesExportAsString)
{
  add_module("lib", calc);

  const char* src =
    "use \"lib\"\n"
    "use @\"lib$Calc$c_api$go\"[U8]()\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, CLASH("go", "lib$Calc$c_api$go"));
}


TEST_F(ExportNamesTest, DeclaresCFunctionsWithOtherNames)
{
  // In C, the method in lib is Calc_go in lib's own header, and p_lib_Calc_go
  // in the header for a package that uses lib. Its symbol is
  // lib$Calc$c_api$go, so a C function can have either name.
  std::string lib = std::string("use @Calc_go[U8]()\n") + calc;
  add_module("lib", lib.c_str());

  const char* src =
    "use \"lib\"\n"
    "use @Calc_go[U8]()\n"
    "use @p_lib_Calc_go[U8]()\n"
    "use @own_go[U8]()\n"
    "use @Own_fail[U8]()\n"
    "use @Own_generic[U8]()\n"
    "use @Own_create[U8]()\n"
    "use @Own_Go[U8]()\n"
    "primitive \\c_api\\ Own\n"
    "  fun go(): U8 => 1\n"
    "  fun fail(): U8 ? => error\n"
    "  fun generic[A: Any val](): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(ExportNamesTest, DeclaresCFunctionWithNameOfMethodThatAlwaysReturns)
{
  const char* src =
    "use @Own_jump[U8](x: Bool)\n"
    "primitive \\c_api\\ Own\n"
    "  fun jump(x: Bool): U8 => if x then return 1 else return 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, CLASH("jump", "Own_jump"));
}


// C can't call a compile_intrinsic method.
TEST_F(ExportNamesTest, DeclaresCFunctionWithNameOfIntrinsicMethod)
{
  const char* src =
    "use @Dno_observe[None]()\n"
    "type \\c_api\\ Dno is DoNotOptimise\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(ExportNamesTest, MethodsThatAreNotExported)
{
#define METHODS \
  "  fun _private(): U8 => 1\n" \
  "  fun generic[T: Any val](): U8 => 1\n" \
  "  fun @bare(): U8 => 1\n" \
  "  fun partial(): U8 ? => error\n" \
  "  fun tuple(): (U8, U8) => (1, 1)\n" \
  "  fun takes_tuple(x: (U8, U8)): U8 => 1\n" \
  "  fun exported(): U8 => 1\n"

  const char* src =
    "class \\c_api\\ C\n"
    "  new create() => None\n"
    METHODS
    "struct \\c_api\\ S\n"
    "  new create() => None\n"
    METHODS
    "primitive \\c_api\\ P\n"
    "  new create() => None\n"
    METHODS
    "actor \\c_api\\ A\n"
    "  new create() => None\n"
    METHODS
    "  be behave() => None\n"

    "actor Main\n"
    "  new create(env: Env) => None";
#undef METHODS

  TEST_COMPILE(src);
  std::string header = read_header("prog_export.h");

  // The compiler adds eq and ne to a primitive.
  const std::map<std::string, std::set<std::string>> types =
  {
    {" C_", {"exported"}}, {" S_", {"exported"}}, {" A_", {"exported"}},
    {" P_", {"exported", "eq", "ne"}}
  };

  for(const auto& type : types)
  {
    const std::string& prefix = type.first;
    std::set<std::string> functions;

    for(size_t i = header.find(prefix); i != std::string::npos;
      i = header.find(prefix, i + 1))
    {
      size_t start = i + prefix.size();
      functions.insert(header.substr(start, header.find('(', i) - start));
    }

    EXPECT_EQ(type.second, functions) << header;
  }
}


// ISO C doesn't guarantee that a `void*` can hold a function pointer.
TEST_F(ExportNamesTest, MethodsWithBareLambda)
{
  const char* src =
    "type Callback is @{(I64): I64}\n"
    "type Pair is (U8, Callback)\n"

    "primitive \\c_api\\ P\n"
    "  fun result(): @{(I64): I64} => @{(x: I64): I64 => x}\n"
    "  fun param(x: @{(I64): I64}): U8 => 1\n"
    "  fun alias(x: Callback): U8 => 1\n"
    "  fun second_param(x: U8, y: Callback): U8 => 1\n"
    "  fun tuple(x: Pair): U8 => 1\n"
    "  fun tuple_or_none(x: (Pair | None)): U8 => 1\n"
    "  fun lambda(x: {(I64): I64} val): U8 => 1\n"
    "  fun pointer(x: Pointer[None] tag): U8 => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ((std::set<std::string>{"P_tuple_or_none", "P_lambda", "P_pointer"}),
    functions_in("prog_export.h"));
}


TEST_F(ExportNamesTest, OnlyMethodsWithBareLambda)
{
  const char* src =
    "class \\c_api\\ C\n"
    "  new create() => None\n"
    "  fun param(x: @{(I64): I64}): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'C' has no exportable methods");
}


TEST_F(ExportNamesTest, IntrinsicMethods)
{
  const char* src =
    "type \\c_api\\ Dno is DoNotOptimise\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ(std::set<std::string>{}, functions_in("prog_export.h"));
  DO(check_header_has("prog_export.h", "extern bool Dno_eq("));
}


TEST_F(ExportNamesTest, OnlyIntrinsicMethods)
{
  const char* src =
    "type \\c_api\\ Ptr is Pointer[U8]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'Ptr' has no exportable methods");
}


// A union that is stored as a tuple isn't exported, like that tuple. For that,
// the capabilities of the members don't count.
TEST_F(ExportNamesTest, UnionsOfTuples)
{
  const char* src =
    "interface val I1\n"
    "  fun f(a: U8): U8\n"
    "interface val I2\n"
    "  fun f(b: U8): U8\n"
    "interface val I3\n"
    "  fun g(b: U8): U8\n"
    "class Foo\n"
    "type AliasOfUnion is ((I2, U8) | (I1, U8))\n"
    "type TwoPairs is ((I1, U8) | (I3, U8))\n"

    "primitive Param[A: Any #any, B: Any #any]\n"
    "  fun f(x: (A | B)): U8 => 1\n"
    "primitive Second[A: Any #any, B: Any #any]\n"
    "  fun f(x: U8, y: (A | B)): U8 => 1\n"
    "primitive Give[A: Any #any, B: Any #any*]\n"
    "  fun f(x: U8): (A | B) => f(x)\n"
    "class Result[A: Any val, B: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun f(): (A | B) => _a\n"
    "  fun other(): U8 => 1\n"

    "type \\c_api\\ OneParam is Param[(I1, U8), (I2, U8)]\n"
    "type \\c_api\\ OneSecond is Second[(I1, U8), (I2, U8)]\n"
    "type \\c_api\\ OneResult is Result[(I1, U8), (I2, U8)]\n"
    "type \\c_api\\ OneNested is Param[(U8, (I1, U8)), (U8, (I2, U8))]\n"
    "type \\c_api\\ OneFirst is Param[(Any val, U8), (I1, U8)]\n"
    "type \\c_api\\ OneLast is Param[(I1, U8), (Any val, U8)]\n"
    "type \\c_api\\ OneAlias is Param[(I1, U8), AliasOfUnion]\n"
    "type \\c_api\\ OneOfThree is Param[(Any val, U8), TwoPairs]\n"
    "type \\c_api\\ OneInArgument is\n"
    "  Param[(Array[(I1, U8)] val, U8), (Array[(I2, U8)] val, U8)]\n"

    "type \\c_api\\ Argument is\n"
    "  Param[(Array[Any val] val, U8), (Array[String] val, U8)]\n"
    "type \\c_api\\ TupleArgument is\n"
    "  Param[(Array[(Any val, U8)] val, U8), (Array[(String, U8)] val, U8)]\n"
    "type \\c_api\\ Methods is Param[(I1, U8), (I3, U8)]\n"
    "type \\c_api\\ Capability is Param[(String val, U8), (String box, U8)]\n"
    "type \\c_api\\ Ephemeral is Give[(Foo iso, U8), (Foo iso^, U8)]\n"
    "type \\c_api\\ GiveSize is Give[(U8, U8), (U8, U8, U8)]\n"
    "type \\c_api\\ Size is Param[(U8, U8), (U8, U8, U8)]\n"
    "type \\c_api\\ TupleOrU8 is Param[(U8, U8), U8]\n"
    "type \\c_api\\ TupleOrAny is Param[(U8, U8), Any val]\n"
    "type \\c_api\\ Three is Param[(I1, U8), ((I2, U8) | None)]\n"
    "type \\c_api\\ Alias is Param[(U8, U8), TwoPairs]\n"
    "type \\c_api\\ Arrays is Param[Array[I1] val, Array[I2] val]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ((std::set<std::string>{"Argument_f", "TupleArgument_f",
    "Methods_f", "GiveSize_f", "Size_f", "TupleOrU8_f", "TupleOrAny_f",
    "Three_f", "Alias_f", "Arrays_f", "OneResult_other"}),
    functions_in("prog_export.h"));
}


// A name in the declaration itself could be a keyword, a type or a macro.
TEST_F(ExportNamesTest, HeaderHasParameterNamesOnlyInComments)
{
  std::string name(300, 'a');
  std::string src =
    "class \\c_api\\ C\n"
    "  fun f(int: U8, x': U16, pony_this: U32, size_t: USize) => None\n"
    "  fun long(" + name + "b: U8, " + name + "c: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src.c_str());
  DO(check_header_has("prog_export.h",
    "extern void C_f(void* /* this */, uint8_t /* int */, uint16_t /* x' */, "
    "uint32_t /* pony_this */, size_t /* size_t */);"));
  DO(check_header_has("prog_export.h",
    ("extern void C_long(void* /* this */, uint8_t /* " + name + "b */, "
    "uint8_t /* " + name + "c */);").c_str()));
}


// The function returns nothing, like one with the result None, whatever the
// capabilities are.
TEST_F(ExportNamesTest, ResultIsUnionOfNoneWithTwoCapabilities)
{
  const char* src =
    "class Result[A: Any #read, B: Any #read]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun f(): (this->A | this->B) => _a\n"
    "type \\c_api\\ Two is Result[None val, None box]\n"
    "type \\c_api\\ One is Result[None val, None val]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("prog_export.h",
    "extern void Two_f(void* /* this */);"));
  DO(check_header_has("prog_export.h",
    "extern void One_f(void* /* this */);"));
}


#define GROWING \
  "interface val Grow1[A]\n" \
  "  fun f(): Grow1[Array[A]]\n" \
  "interface val Grow2[A]\n" \
  "  fun f(): Grow2[Array[A]]\n"

#define GROWING_ARRAYS \
  "(Array[Grow1[U8 val] val] val | Array[Grow2[U8 val] val] val)"

// The subtype check of the two members stops, because the interfaces get bigger
// at each level. The union is a pointer in C, whatever the answer is.
TEST_F(ExportNamesTest, UnionsOfClassesThatCannotBeDecided)
{
  const char* src =
    GROWING
    "type Arrays is (Array[Grow1[U8]] val | Array[Grow2[U8]] val)\n"
    "primitive \\c_api\\ P\n"
    "  fun param(x: Arrays): U8 => 1\n"
    "  fun both(x: Arrays): Arrays => x\n"
    "  fun tuple_too(x: Arrays, y: (U8, U8)): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ((std::set<std::string>{"P_param", "P_both"}),
    functions_in("prog_export.h"));
}


// A union of one tuple type is stored as a tuple. The second union is a pointer
// in C, because its two tuples are different types.
TEST_F(ExportNamesTest, UnionsOfTuplesThatDifferInEphemerality)
{
  const char* src =
    "class Cell[A: Any #any*]\n"
    "primitive Either[A: Any #any, B: Any #any]\n"
    "  fun take(x: (A | B)): U8 => 1\n"
    "  fun other(x: U8): U8 => 1\n"
    "type One is (Cell[String iso] val, U8)\n"
    "type Two is (Cell[String iso^] val, U8)\n"
    "type \\c_api\\ Same is Either[One, One]\n"
    "type \\c_api\\ Differ is Either[One, Two]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ((std::set<std::string>{"Same_other", "Differ_other",
    "Differ_take"}),
    functions_in("prog_export.h"));
}


TEST_F(ExportNamesTest, UnionsThatCannotBeDecidedWhereItDoesNotMatter)
{
  const char* src =
    GROWING
    "type Arrays is (Array[Grow1[U8]] val | Array[Grow2[U8]] val)\n"
    "type G1 is Array[Grow1[U8]] val\n"
    "type G2 is Array[Grow2[U8]] val\n"
    "primitive Param[A: Any val, B: Any val]\n"
    "  fun f(x: (A | B)): U8 => 1\n"

    "primitive \\c_api\\ P\n"
    // C can't call these.
    "  fun partial(x: Arrays): U8 ? => error\n"
    "  fun ref never(x: Arrays): U8 => 1\n"
    "  fun generic[A](x: Arrays): U8 => 1\n"
    "  fun _private(x: Arrays): U8 => 1\n"
    // These can't be one class or tuple type.
    "  fun or_number(x: (Arrays | U8)): U8 => 1\n"
    "  fun number_or(x: (U8 | Arrays)): U8 => 1\n"
    "  fun or_trait(x: (Arrays | Any val)): U8 => 1\n"
    "  fun interfaces(x: (Grow1[U8] | Grow2[U8])): U8 => 1\n"
    "  fun other_capability(x: (G1 | Array[Grow2[U8]] ref)): U8 => 1\n"
    "  fun other_element(x: ((G1, U8) | (G2, U16))): U8 => 1\n"

    // G1 is in both tuples, and I1 and I2 are equivalent.
    "interface val I1\n"
    "  fun g(a: U8): U8\n"
    "interface val I2\n"
    "  fun g(b: U8): U8\n"
    "type \\c_api\\ SameInBoth is Param[(G1, I1), (G1, I2)]\n"

    // (G1, U8) is a subtype of ((G1 | G2), U8), so that tuple covers both. The
    // compiler can't decide the other direction.
    "type \\c_api\\ CoveredBySecond is Param[(G1, U8), ((G1 | G2), U8)]\n"
    "type \\c_api\\ CoveredByFirst is Param[((G1 | G2), U8), (G1, U8)]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ((std::set<std::string>{"P_or_number", "P_number_or",
    "P_or_trait", "P_interfaces", "P_other_capability", "P_other_element"}),
    functions_in("prog_export.h"));
}


// The subtype check stops at a generic type that's nested this deep.
TEST_F(ExportNamesTest, UnionsOfTypesThatNestDeeply)
{
  const char* src =
    "interface val I1\n"
    "  fun f(a: U8): U8\n"
    "interface val I2\n"
    "  fun f(b: U8): U8\n"
    "class Cons[A, B]\n"
    "type Deep[A] is Array[Array[Array[Array[Array[Array[A]]]]]] val\n"
    "type List[A] is\n"
    "  Cons[U8, Cons[U16, Cons[U32, Cons[U64, Cons[A, None]]]]] val\n"
    "type Byte is U8\n"

    "primitive \\c_api\\ P\n"
    "  fun numbers(x: (Deep[U8] | Deep[U16])): U8 => 1\n"
    "  fun lists(x: (List[String] | List[Bool])): U8 => 1\n"
    "  fun depths(x: (Deep[U8] | Array[Deep[U8]] val)): U8 => 1\n"
    "  fun optional(x: (Deep[U8] | Deep[(U8 | None)])): U8 => 1\n"
    "  fun alias(x: (Deep[U8] | Deep[Byte])): U8 => 1\n"
    "  fun tuples(x: ((Deep[U8], U8) | (Deep[U16], U8))): U8 => 1\n"

    "primitive Param[A: Any val, B: Any val]\n"
    "  fun f(x: (A | B)): U8 => 1\n"
    "type \\c_api\\ One is Param[(Deep[I1], U8), (Deep[I2], U8)]\n"
    "type \\c_api\\ OneAlias is Param[(Deep[U8], U8), (Deep[Byte], U8)]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  EXPECT_EQ((std::set<std::string>{"P_numbers", "P_lists", "P_depths",
    "P_optional", "P_alias", "P_tuples"}), functions_in("prog_export.h"));
}


TEST_F(ExportNamesTest, MethodsWithEachReceiverCapability)
{
#define EACH_CAPABILITY \
  "  fun iso as_iso(): U8 => 1\n" \
  "  fun trn as_trn(): U8 => 1\n" \
  "  fun ref as_ref(): U8 => 1\n" \
  "  fun val as_val(): U8 => 1\n" \
  "  fun box as_box(): U8 => 1\n" \
  "  fun tag as_tag(): U8 => 1\n"

  const char* src =
    "trait Each\n"
    EACH_CAPABILITY

    "class \\c_api\\ C\n"
    EACH_CAPABILITY
    "struct \\c_api\\ S\n"
    EACH_CAPABILITY
    "primitive \\c_api\\ P\n"
    EACH_CAPABILITY
    "actor \\c_api\\ A\n"
    EACH_CAPABILITY

    "primitive \\c_api\\ PInherits is Each\n"
    "actor \\c_api\\ AInherits is Each\n"

    "type \\c_api\\ PAlias is P\n"
    "type \\c_api\\ AAlias is A\n"

    "actor Main\n"
    "  new create(env: Env) => None";
#undef EACH_CAPABILITY

  TEST_COMPILE(src);
  std::string header = read_header("prog_export.h");

  const std::vector<std::string> caps =
    {"iso", "trn", "ref", "val", "box", "tag"};
  const std::set<std::string> all(caps.begin(), caps.end());
  const std::set<std::string> primitive = {"val", "box", "tag"};
  const std::set<std::string> actor = {"ref", "box", "tag"};

  const std::map<std::string, std::set<std::string>> types =
  {
    {"C", all}, {"S", all},
    {"P", primitive}, {"PInherits", primitive}, {"PAlias", primitive},
    {"A", actor}, {"AInherits", actor}, {"AAlias", actor}
  };

  for(const auto& type : types)
  {
    std::set<std::string> found;

    for(const auto& cap : caps)
    {
      if(header.find(" " + type.first + "_as_" + cap + "(") !=
        std::string::npos)
        found.insert(cap);
    }

    EXPECT_EQ(type.second, found) << type.first << "\n" << header;
  }
}


// The guards are only true if `this` is val.
TEST_F(ExportNamesTest, SpecializationsOfPrimitiveForValReceiver)
{
  const char* src =
    "class Cell[A: Any #any]\n"

    "primitive P[A: Any #any]\n"
    "  fun box to_number(): Any val => None\n"
    "  fun box to_number(): U64 iftype A <: Cell[this->String ref] ref => 1\n"
    "  fun box to_tuple(): Any val => None\n"
    "  fun box to_tuple(): (U8, U8)\n"
    "    iftype A <: Cell[this->String ref] ref => (1, 1)\n"
    "  fun box not_partial(): U8 ? => error\n"
    "  fun box not_partial(): U8 iftype A <: Cell[this->String ref] ref => 1\n"

    "type \\c_api\\ Exported is P[Cell[String val] ref]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
  DO(check_header_has("prog_export.h",
    "extern uint64_t Exported_to_number(void);"));
  DO(check_header_has("prog_export.h",
    "extern uint8_t Exported_not_partial(void);"));

  std::string header = read_header("prog_export.h");
  EXPECT_EQ(std::string::npos, header.find("Exported_to_tuple")) << header;
}


TEST_F(ExportNamesTest, NoMethodOfActorWithCapabilityOfAReceiver)
{
  const char* src =
    "actor \\c_api\\ Exported\n"
    "  fun iso as_iso(): U8 => 1\n"
    "  fun trn as_trn(): U8 => 1\n"
    "  fun val as_val(): U8 => 1\n"
    // None of these is exported with another capability either.
    "  fun val _private(): U8 => 1\n"
    "  fun val generic[T: Any val](): U8 => 1\n"
    "  fun @bare(): U8 => 1\n"
    "  fun val partial(): U8 ? => error\n"
    "  fun val tuple(): (U8, U8) => (1, 1)\n"
    "  fun val takes_tuple(x: (U8, U8)): U8 => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'Exported' has no exportable methods");
  DO(check_error_at(0, 1, 1));
  DO(check_info_count(0, 3));
  DO(check_info_at(CHANGE_CAPABILITY("as_iso", "an actor", "iso", "ref"), 2,
    3));
  DO(check_info_at(CHANGE_CAPABILITY("as_trn", "an actor", "trn", "ref"), 3,
    3));
  DO(check_info_at(CHANGE_CAPABILITY("as_val", "an actor", "val", "ref"), 4,
    3));
}


TEST_F(ExportNamesTest, NoMethodOfPrimitiveWithCapabilityOfAReceiver)
{
  const char* src =
    "primitive \\c_api\\ Exported\n"
    "  fun iso eq(that: Exported): Bool => true\n"
    "  fun ref ne(that: Exported): Bool => false\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'Exported' has no exportable methods");
  DO(check_error_at(0, 1, 1));
  DO(check_info_count(0, 2));
  DO(check_info_at(CHANGE_CAPABILITY("eq", "a primitive", "iso", "val"), 2, 3));
  DO(check_info_at(CHANGE_CAPABILITY("ne", "a primitive", "ref", "val"), 3, 3));
}


TEST_F(ExportNamesTest, NoInheritedMethodWithCapabilityOfAReceiver)
{
  const char* src =
    "trait Group[A: Any val]\n"
    "  fun val go(): Any val => None\n"
    "  fun val go(): U8 iftype A <: U8 => 1\n"
    "  fun val pair(): Any val => None\n"
    "  fun val pair(): (U8, U8) iftype A <: U8 => (1, 1)\n"
    "actor Thing[A: Any val] is Group[A]\n"
    "type \\c_api\\ Exported is Thing[U8]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'Exported' has no exportable methods");
  DO(check_error_at(0, 7, 1));
  DO(check_info_count(0, 1));
  DO(check_info_at(CHANGE_CAPABILITY("go", "an actor", "val", "ref"), 2, 3));
}


// P.go isn't exported, so a C function can have the name P_go.
TEST_F(ExportNamesTest, DeclaresCFunctionWithNameOfMethodWithoutReceiver)
{
  const char* src =
    "use @P_go[U8]()\n"
    "primitive \\c_api\\ P\n"
    "  fun ref go(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(ExportNamesTest, MethodsNearlyNamedLikeTheOneTheRuntimeCalls)
{
  // C calls the method of Other Other_runtime_override_defaults_oo. The
  // program's Main isn't exported, so C can't call its method. The symbol of the
  // one in lib has the package in it.
  add_module("lib",
    "actor \\c_api\\ Main\n"
    "  new create(env: Env) => None\n"
    "  fun tag runtime_override_defaults_oo(): U8 => 1");

  const char* src =
    "use lib = \"lib\"\n"

    "primitive \\c_api\\ Other\n"
    "  fun runtime_override_defaults_oo(): U8 => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun tag runtime_override_defaults_oo(): U8 => 1";

  TEST_COMPILE(src);
  EXPECT_TRUE(has_header("prog_export.h"));
}


TEST_F(ExportNamesTest, NullablePointerHasNoExportableMethods)
{
  const char* src =
    "struct Point\n"
    "  var x: U8 = 0\n"

    "type \\c_api\\ MaybePoint is NullablePointer[Point]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  set_builtin(nullptr);
  TEST_ERRORS_1(src, "exported type 'MaybePoint' has no exportable methods");
  DO(check_error_at(0, 3, 1));
}


TEST_F(ExportNamesTest, UsedPackageExportDeclaredAgainInProgramCFile)
{
  add_module("lib",
    "primitive \\c_api\\ Calc\n"
    "  fun go(): I32 => 1\n");

  const char* errs[] = {
    DECLARED_AGAIN("p_lib_Calc_go", "shim.c"),
    NULL
  };

  DO(test_program_files_errors({
    {"main.pony",
      "use \"lib\"\n"
      "use @from_c[I32]()\n"
      "primitive \\c_api\\ Own\n"
      "  fun f(): I32 => 1\n"
      "actor Main\n"
      "  new create(env: Env) => @from_c()\n"},
    {"shim.c",
      "#include \"export.h\"\n"
      "#include \"p_lib_export.h\"\n"
      "\n"
      "int32_t Own_f(void);\n"
      "int32_t p_lib_Calc_go(void);\n"
      "\n"
      "int32_t from_c(void) { return Own_f() + p_lib_Calc_go(); }\n"}
  }, errs));

  DO(check_error_in(0, "shim.c", 5, 9));
  DO(check_info_count(0, 3));
  DO(check_info_at(0,
    "use the two functions in different C files, or in Pony, use the package "
    "by a different name, which changes the names of its header and functions "
    "in C", 5, 9));
  DO(check_info_at(0, "if this is meant to be the method, remove this "
    "declaration", 5, 9));
}


TEST_F(ExportNamesTest, PrivateCFunctionsInProgramClashingWithOwnExports)
{
  const char* errs[] = {
    DECLARED_AGAIN("Lib_inline", "inline.c"),
    DECLARED_AGAIN("Lib_internal", "internal.c"),
    SAME_SYMBOL("private_label", "label.c"),
    SAME_SYMBOL("private_same_label", "same_label.c"),
    DECLARED_AGAIN("Lib_static", "static.c"),
    NULL
  };

  DO(test_program_files_errors({
    {"main.pony",
      "use @from_inline[I32]()\n"
      "use @from_internal[I32]()\n"
      "use @from_label[I32]()\n"
      "use @from_same_label[I32]()\n"
      "use @from_static[I32]()\n"
      "primitive \\c_api\\ Lib\n"
      "  fun inline(): I32 => 0\n"
      "  fun internal(): I32 => 0\n"
      "  fun label(): I32 => 0\n"
      "  fun same_label(): I32 => 0\n"
      "  fun static(): I32 => 0\n"
      "  fun definition(): I32 => 0\n"
      "  fun c99(): I32 => 0\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    @from_inline()\n"
      "    @from_internal()\n"
      "    @from_label()\n"
      "    @from_same_label()\n"
      "    @from_static()\n"},
    {"definition.c",
      "#include \"export.h\"\n"
      "int32_t Lib_definition(void) { return 7; }\n"
      "inline int32_t Lib_c99(void) { return 7; }\n"},
    {"inline.c",
      "#include <stdint.h>\n"
      "extern inline __attribute__((gnu_inline))\n"
      "int32_t Lib_inline(void) { return 7; }\n"
      "#include \"export.h\"\n"
      "int32_t from_inline(void) { return Lib_inline(); }\n"},
    {"internal.c",
      "#include <stdint.h>\n"
      "__attribute__((internal_linkage))\n"
      "int32_t Lib_internal(void) { return 7; }\n"
      "#include \"export.h\"\n"
      "int32_t from_internal(void) { return Lib_internal(); }\n"},
    {"label.c",
      "#include \"export.h\"\n"
      "#define STRING2(x) #x\n"
      "#define STRING(x) STRING2(x)\n"
      "static int32_t private_label(void)\n"
      "  __asm__(STRING(__USER_LABEL_PREFIX__) \"Lib_label\");\n"
      "static int32_t private_label(void) { return 7; }\n"
      "int32_t from_label(void) { return Lib_label() + private_label(); }\n"},
    {"same_label.c",
      "#include <stdint.h>\n"
      "#define STRING2(x) #x\n"
      "#define STRING(x) STRING2(x)\n"
      "int32_t Lib_same_label(void)\n"
      "  __asm__(STRING(__USER_LABEL_PREFIX__) \"Lib_same_label\");\n"
      "#include \"export.h\"\n"
      "static int32_t private_same_label(void)\n"
      "  __asm__(STRING(__USER_LABEL_PREFIX__) \"Lib_same_label\");\n"
      "static int32_t private_same_label(void) { return 7; }\n"
      "int32_t from_same_label(void)\n"
      "{\n"
      "  return Lib_same_label() + private_same_label();\n"
      "}\n"},
    {"static.c",
      "#include <stdint.h>\n"
      "static inline\n"
      "int32_t Lib_static(void) { return 7; }\n"
      "#include \"export.h\"\n"
      "int32_t from_static(void) { return Lib_static(); }\n"}
  }, errs));

  const char* rename_own =
    "in Pony, give the \\c_api\\ type, its type alias or the method a "
    "different name";
  const char* remove_decl =
    "if this is meant to be the method, remove this declaration";
  const char* change_label =
    "give this a different label, or in Pony, give the \\c_api\\ type, its "
    "type alias or the method a different name";

  DO(check_error_in(0, "inline.c", 3, 9));
  DO(check_info_count(0, 3));
  DO(check_info_at(0, rename_own, 3, 9));
  DO(check_info_at(0, remove_decl, 3, 9));

  DO(check_error_in(1, "internal.c", 3, 9));
  DO(check_info_count(1, 3));
  DO(check_info_at(1, rename_own, 3, 9));
  DO(check_info_at(1, remove_decl, 3, 9));

  DO(check_error_in(2, "label.c", 4, 16));
  DO(check_info_count(2, 2));
  DO(check_info_at(2, change_label, 4, 16));

  DO(check_error_in(3, "same_label.c", 7, 16));
  DO(check_info_count(3, 2));
  DO(check_info_at(3, change_label, 7, 16));

  DO(check_error_in(4, "static.c", 3, 9));
  DO(check_info_count(4, 3));
  DO(check_info_at(4, rename_own, 3, 9));
  DO(check_info_at(4, remove_decl, 3, 9));
}
