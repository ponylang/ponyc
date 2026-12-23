#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <pass/pass.h>
#include <pkg/package.h>
#include <pkg/use.h>

#include "util.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#define TEST_COMPILE(src) DO(test_compile(src, "scope"))
#define TEST_ERROR(src) DO(test_error(src, "scope"))


static bool handler(ast_t* use, const char* locator, ast_t* name,
  pass_opt_t* options);


class UseTest : public PassTest
{
public:
  ast_t* received_ast;
  const char* received_locator;
  const char* received_name;
  int call_count;
  bool return_value;

  virtual void SetUp()
  {
    PassTest::SetUp();
    received_ast = NULL;
    received_locator = NULL;
    received_name = NULL;
    call_count = 0;
    return_value = true;
    opt.release = true;
    opt.data = this;
    use_test_handler(handler, false, true);
  }
};


static bool handler(ast_t* use, const char* locator, ast_t* name,
  pass_opt_t* options)
{
  UseTest* pass = (UseTest*)options->data;
  pass->received_ast = use;
  pass->received_locator = locator;
  pass->call_count++;

  if(name != NULL && ast_id(name) == TK_ID)
    pass->received_name = ast_name(name);

  return pass->return_value;
}


TEST_F(UseTest, Basic)
{
  const char* src =
    "use \"test:foo\"";

  TEST_COMPILE(src);

  ASSERT_EQ(1, call_count);
  ASSERT_STREQ("foo", received_locator);
  ASSERT_EQ((void*)NULL, received_name);
}


TEST_F(UseTest, Alias)
{
  const char* src =
    "use bar = \"test:foo\"";

  use_test_handler(handler, true, true);
  TEST_COMPILE(src);

  ASSERT_EQ(1, call_count);
  ASSERT_STREQ("foo", received_locator);
  ASSERT_STREQ("bar", received_name);
}


TEST_F(UseTest, LegalAliasOptional)
{
  const char* src =
    "use \"test:foo\"";

  use_test_handler(handler, true, true);
  TEST_COMPILE(src);

  ASSERT_EQ(1, call_count);
  ASSERT_STREQ("foo", received_locator);
  ASSERT_EQ((void*)NULL, received_name);
}


TEST_F(UseTest, IllegalAlias)
{
  const char* src =
    "use bar = \"test:foo\"";

  TEST_ERROR(src);

  ASSERT_EQ(0, call_count);
}


TEST_F(UseTest, SchemeNotFound)
{
  const char* src =
    "use \"notest:foo\"";

  TEST_ERROR(src);

  ASSERT_EQ(0, call_count);
}


TEST_F(UseTest, SchemeCaseSensitive)
{
  const char* src =
    "use \"TeSt:foo\"";

  TEST_ERROR(src);

  ASSERT_EQ(0, call_count);
}


TEST_F(UseTest, FalseReturnPassedThrough)
{
  const char* src =
    "use \"test:foo\"";

  return_value = false;
  TEST_ERROR(src);

  ASSERT_EQ(1, call_count);
}


TEST_F(UseTest, IllegalCondition)
{
  const char* src =
    "use \"test:foo\" if debug";

  use_test_handler(handler, true, false);
  TEST_ERROR(src);

  ASSERT_EQ(0, call_count);
}


TEST_F(UseTest, TrueConditionPasses)
{
  const char* src =
    "use \"test:foo\" if (debug or not debug)";

  TEST_COMPILE(src);

  ASSERT_EQ(1, call_count);
  ASSERT_STREQ("foo", received_locator);
  ASSERT_EQ((void*)NULL, received_name);
}


TEST_F(UseTest, FalseConditionFails)
{
  const char* src =
    "use \"test:foo\" if debug\n"
    "use \"test:foo\" if not debug";

  TEST_COMPILE(src);

  ASSERT_EQ(1, call_count);
}


extern const char* test_argv0;


// These tests compile programs in a new directory, which is the current one
// while they run, with the builtin of the standard library.
class BuiltinPathTest : public PassTest
{
protected:
  std::filesystem::path original;
  std::filesystem::path dir;

  virtual void SetUp()
  {
    original = std::filesystem::current_path();
    dir = original / "builtin_path_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directory(dir);

    // The search paths depend on where the test executable is, so find them
    // before the current directory changes.
    PassTest::SetUp();
    std::filesystem::current_path(dir);
    limit_passes(&opt, "verify");
  }

  virtual void TearDown()
  {
    PassTest::TearDown();
    std::filesystem::current_path(original);

    std::error_code error;
    std::filesystem::remove_all(dir, error);
    EXPECT_FALSE(error) << error.message();
  }

  void write(const char* package, const char* file, const char* text)
  {
    std::filesystem::path path = dir / package;
    std::filesystem::create_directories(path);
    std::ofstream stream(path / file);
    stream << text;
    ASSERT_TRUE(stream.good()) << path;
  }

  void load(const char* path)
  {
    program = program_load(stringtab(opt.strtab, path), &opt);
  }
};

static const char* const hello =
  "actor Main\n"
  "  new create(env: Env) => env.out.print(\"hello\")\n";


TEST_F(BuiltinPathTest, NotTheOneInTheCurrentDirectory)
{
  DO(write("builtin", "helper.pony", "primitive Helper\n"));
  DO(write("app", "main.pony", hello));

  load("app");
  errors_print(opt.check.errors);
  ASSERT_NE((void*)NULL, program);
}


TEST_F(BuiltinPathTest, SafeListHasTheOneOfTheStandardLibrary)
{
  DO(write("builtin", "helper.pony", "primitive Helper\n"));
  DO(write("app", "main.pony", hello));

  // The builtin of the standard library uses C FFI.
  std::filesystem::current_path(original);
  module_add_safe("", &opt);
  std::string argv0 = std::filesystem::absolute(test_argv0).string();
  opt.argv0 = argv0.c_str();
  std::filesystem::current_path(dir);
  ASSERT_TRUE(module_init(&opt));

  load("app");
  errors_print(opt.check.errors);
  ASSERT_NE((void*)NULL, program);
}


TEST_F(BuiltinPathTest, ProgramInADirectoryNamedBuiltin)
{
  DO(write("builtin", "main.pony", hello));

  load("builtin");
  errors_print(opt.check.errors);
  ASSERT_NE((void*)NULL, program);
  ASSERT_NE((void*)NULL,
    ast_get(ast_child(program), stringtab(opt.strtab, "Main"), NULL));
}


TEST_F(BuiltinPathTest, ProgramBuiltinWithoutADirectory)
{
  // The program is the builtin of the standard library.
  load("builtin");
  errors_print(opt.check.errors);
  ASSERT_NE((void*)NULL, program);
  ASSERT_STREQ("$0", module_name(ast_child(program)));
}


TEST_F(BuiltinPathTest, NameThatIsOnlyInTheUsersOne)
{
  // Both errors say how to use the module in the directory.
  DO(write("app", "main.pony",
    "use b = \"builtin\"\n"
    "actor Main\n"
    "  new create(env: Env) => b.Helper\n"));
  DO(write("app2", "main.pony",
    "use b = \"builtin\"\n"
    "actor Main\n"
    "  let x: (b.Helper | None) = None\n"
    "  new create(env: Env) => None\n"));
  DO(write("app/builtin", "helper.pony", "primitive Helper\n"));
  DO(write("app2/builtin", "helper.pony", "primitive Helper\n"));

  const char* apps[][2] = {
    {"app", "can't find type 'Helper' in module 'b'"},
    {"app2", "can't find definition of 'Helper'"}
  };

  for(size_t i = 0; i < 2; i++)
  {
    load(apps[i][0]);
    ASSERT_EQ((void*)NULL, program);
    ASSERT_EQ(i + 1, errors_get_count(opt.check.errors));

    errormsg_t* e = errors_get_first(opt.check.errors);
    if(i == 1)
      e = e->next;

    ASSERT_STREQ(apps[i][1], e->msg);
    ASSERT_NE((void*)NULL, e->frame);
    ASSERT_NE((void*)NULL, strstr(e->frame->msg, "use \"./builtin\""))
      << e->frame->msg;

    std::filesystem::path users =
      std::filesystem::canonical(dir / apps[i][0] / "builtin");
    ASSERT_NE((void*)NULL, strstr(e->frame->msg,
      users.generic_string().c_str()))
      << e->frame->msg;
  }
}


TEST_F(BuiltinPathTest, NameThatIsInNoBuiltin)
{
  DO(write("app", "main.pony",
    "use b = \"builtin\"\n"
    "actor Main\n"
    "  new create(env: Env) => b.Helper\n"));

  load("app");
  ASSERT_EQ((void*)NULL, program);
  ASSERT_EQ(1U, errors_get_count(opt.check.errors));
  ASSERT_EQ((void*)NULL, errors_get_first(opt.check.errors)->frame);
}


TEST_F(BuiltinPathTest, NameThatIsNotInAnotherModule)
{
  DO(write("app", "main.pony",
    "use o = \"./other\"\n"
    "actor Main\n"
    "  new create(env: Env) => o.Helper\n"));
  DO(write("app/other", "other.pony", "primitive Other\n"));
  DO(write("app/builtin", "helper.pony", "primitive Helper\n"));

  load("app");
  ASSERT_EQ((void*)NULL, program);
  ASSERT_EQ(1U, errors_get_count(opt.check.errors));
  ASSERT_EQ((void*)NULL, errors_get_first(opt.check.errors)->frame);
}


#ifdef PLATFORM_IS_POSIX_BASED
TEST_F(BuiltinPathTest, DirectoryIsALinkToTheOneOfTheStandardLibrary)
{
  DO(write("app", "main.pony",
    "use b = \"builtin\"\n"
    "actor Main\n"
    "  new create(env: Env) => b.Helper\n"));
  std::filesystem::create_directory_symlink(PONY_PACKAGES_DIR "/builtin",
    dir / "app/builtin");

  load("app");
  ASSERT_EQ((void*)NULL, program);
  ASSERT_EQ(1U, errors_get_count(opt.check.errors));
  ASSERT_EQ((void*)NULL, errors_get_first(opt.check.errors)->frame);
}
#endif
