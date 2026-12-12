#include <platform.h>
#include <gtest/gtest.h>

#include <options/options.h>

#include <cstring>
#include <string>
#include <vector>

namespace
{
enum
{
  OPT_OUT,
  OPT_MAYBE,
  OPT_OTHER,
  OPT_FLAG
};

const opt_arg_t args[] =
{
  {"out", '\0', OPT_ARG_REQUIRED, OPT_OUT},
  {"maybe", '\0', OPT_ARG_OPTIONAL, OPT_MAYBE},
  {"other", 'x', OPT_ARG_REQUIRED, OPT_OTHER},
  {"flag", '\0', OPT_ARG_NONE, OPT_FLAG},
  OPT_ARGS_FINISH
};

// A writable argv, as the parser moves its entries.
struct Argv
{
  std::vector<std::vector<char>> storage;
  std::vector<char*> argv;
  int argc;

  Argv(std::initializer_list<const char*> words)
  {
    for(const char* w : words)
      storage.emplace_back(w, w + strlen(w) + 1);

    for(auto& s : storage)
      argv.push_back(s.data());

    argv.push_back(nullptr);
    argc = (int)words.size();
  }
};
}

// A lone "-" after a long option is its value, and the option and its value
// are both removed from argv.
TEST(OptionsTest, DashAfterLongOptionIsItsValue)
{
  Argv a({"prog", "--out", "-", "--other", "x"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_OUT, ponyint_opt_next(&s));
  EXPECT_STREQ("-", s.arg_val);
  ASSERT_EQ(OPT_OTHER, ponyint_opt_next(&s));
  EXPECT_STREQ("x", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  EXPECT_EQ(1, a.argc);
}

TEST(OptionsTest, DashAfterEqualsIsTheValue)
{
  Argv a({"prog", "--out=-"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_OUT, ponyint_opt_next(&s));
  EXPECT_STREQ("-", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  EXPECT_EQ(1, a.argc);
}

// An option after a long option isn't its value.
TEST(OptionsTest, OptionAfterLongOptionIsAMissingArgument)
{
  Argv a({"prog", "--out", "--other", "x"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  EXPECT_EQ(-2, ponyint_opt_next(&s));
}

TEST(OptionsTest, ShortOptionAfterLongOptionIsAMissingArgument)
{
  Argv a({"prog", "--out", "-x", "y"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  EXPECT_EQ(-2, ponyint_opt_next(&s));
}

TEST(OptionsTest, DashAfterOptionalValueOptionIsItsValue)
{
  Argv a({"prog", "--maybe", "-"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_MAYBE, ponyint_opt_next(&s));
  EXPECT_STREQ("-", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  EXPECT_EQ(1, a.argc);
}

// A lone "-" that follows no option stays in argv as a positional argument.
TEST(OptionsTest, LoneDashIsPositional)
{
  Argv a({"prog", "-", "--out", "x"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_OUT, ponyint_opt_next(&s));
  EXPECT_STREQ("x", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  ASSERT_EQ(2, a.argc);
  EXPECT_STREQ("-", a.argv[1]);
}

// A lone "-" after an option that takes no value stays in argv.
TEST(OptionsTest, DashAfterNoValueOptionIsPositional)
{
  Argv a({"prog", "--flag", "-"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_FLAG, ponyint_opt_next(&s));
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  ASSERT_EQ(2, a.argc);
  EXPECT_STREQ("-", a.argv[1]);
}

TEST(OptionsTest, EmptyArgumentAfterLongOptionIsItsValue)
{
  Argv a({"prog", "--out", ""});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_OUT, ponyint_opt_next(&s));
  EXPECT_STREQ("", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  EXPECT_EQ(1, a.argc);
}

TEST(OptionsTest, EmptyArgumentIsRemovedWithItsOption)
{
  Argv a({"prog", "--out", "", "x"});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_OUT, ponyint_opt_next(&s));
  EXPECT_STREQ("", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  ASSERT_EQ(2, a.argc);
  EXPECT_STREQ("x", a.argv[1]);
}

TEST(OptionsTest, EmptyArgumentAfterOptionalValueOptionIsItsValue)
{
  Argv a({"prog", "--maybe", ""});
  opt_state_t s;
  ponyint_opt_init(args, &s, &a.argc, a.argv.data());

  ASSERT_EQ(OPT_MAYBE, ponyint_opt_next(&s));
  EXPECT_STREQ("", s.arg_val);
  EXPECT_EQ(-1, ponyint_opt_next(&s));
  EXPECT_EQ(1, a.argc);
}
