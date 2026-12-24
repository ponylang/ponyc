#include <gtest/gtest.h>
#include <platform.h>

#include <pass/pass.h>

#include <string>

// limit_passes accepts every name that pass_name gives and sets the limit to
// that pass, and the help text lists the name.
TEST(PassNameTest, EachPassHasANameThatLimitsToItAndIsInTheHelp)
{
  std::string help(PASS_HELP);
  pass_opt_t opt;
  pass_opt_init(&opt);

  for(int i = PASS_PARSE; i <= PASS_ALL; i++)
  {
    std::string name(pass_name((pass_id)i));
    SCOPED_TRACE(name);
    EXPECT_NE("error", name);
    EXPECT_TRUE(limit_passes(&opt, name.c_str()));
    EXPECT_EQ((pass_id)i, opt.limit);

    // A short name such as "c" could match the start of another one, so check
    // where the name ends.
    std::string item = "    =" + name;
    EXPECT_TRUE((help.find(item + "\n") != std::string::npos) ||
      (help.find(item + " ") != std::string::npos));
  }

  pass_opt_done(&opt);
}

TEST(PassNameTest, LimitPassesTakesFlowAndNotCompleteness)
{
  pass_opt_t opt;
  pass_opt_init(&opt);

  EXPECT_TRUE(limit_passes(&opt, "flow"));
  EXPECT_EQ(PASS_FLOW, opt.limit);
  EXPECT_FALSE(limit_passes(&opt, "completeness"));

  pass_opt_done(&opt);
}
