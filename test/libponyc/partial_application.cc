#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include <pkg/package.h>

#include "util.h"

// A partial application makes a class in the caller's file. The caller wrote
// none of the names in that class, so they don't clash with the file's aliases
// or with each other.

class PartialApplicationNamesTest : public PassTest
{
protected:
  // Check `uses`, then a trait with a method that has `body`. A trait has no
  // `create`, so the file can have an alias with that name.
  void check(const char* uses, const char* body, const char* error,
    const char* error2 = NULL)
  {
    TearDown();
    SetUp();
    module_add_magic_src("alias", "primitive Unused", &opt);
    module_add_magic_src("target",
      "primitive Target\n"
      "  fun pair(first: U64, second: U64 = 7): U64 => first\n"
      "  fun named(apply: U64, other: U64): U64 => apply\n"
      "  fun @bare(first: U64, second: U64): U64 => first\n"
      "class Made\n"
      "  new create(first: U64) => None\n"
      "class Other\n"
      "  new make() => None\n"
      "  fun named(create: U64, other: U64): U64 => create\n"
      "actor Act\n"
      "  be send(first: U64, second: U64) => None\n",
      &opt);

    std::string src = std::string("use \"target\"\n") + uses +
      "\ntrait T\n  fun f(act: Act) =>\n    " + body + "\n";
    SCOPED_TRACE(src);

    if(error == NULL)
    {
      test_compile(src.c_str(), "verify");
    } else {
      const char* errors[] = {error, error2, NULL};
      test_expected_errors(src.c_str(), "verify", errors);
    }
  }
};

TEST_F(PartialApplicationNamesTest, AliasWithTheNameOfAParameter)
{
  for(const char* alias : {"first", "fIRST"})
  {
    std::string use = std::string("use ") + alias + " = \"alias\"";

    // Not bound, bound, and bound by name out of order.
    for(const char* body : {
      "Target~pair()(1, 2)",
      "Target~pair()(where first = 1, second = 2)",
      "Target~pair(1)(2)",
      "Target~pair(where second = 2, first = 1)()",
      "Target~pair()(1)",
      "Target~bare()(1, 2)",
      "Made~create()(1)",
      "Made~create(1)()",
      "act~send()(1, 2)",
      "act~send(1)(2)"})
    {
      DO(check(use.c_str(), body, NULL));
    }
  }
}

TEST_F(PartialApplicationNamesTest, AliasWithTheNameOfAMethod)
{
  // The class has no `create`, `eq` or `ne`. A written lambda has a `create`,
  // and one that is a primitive has all three.
  for(const char* alias : {"apply", "aPPLY", "create", "cREATE", "eq", "ne"})
  {
    std::string use = std::string("use ") + alias + " = \"alias\"";
    DO(check(use.c_str(), "Target~pair()(1, 2)", NULL));
    DO(check(use.c_str(), "Target~pair(1)(2)", NULL));
    DO(check(use.c_str(), "act~send(1)(2)", NULL));
    DO(check(use.c_str(), "Target~bare()(1, 2)", NULL));
  }
}

TEST_F(PartialApplicationNamesTest, ParameterWithTheNameOfAMethod)
{
  DO(check("", "Target~named()(1, 2)", NULL));
  DO(check("", "Target~named(1)(2)", NULL));
  DO(check("", "Target~named(where other = 2)(where apply = 1)", NULL));
  DO(check("", "Other.make()~named()(1, 2)", NULL));
  DO(check("", "Other.make()~named(1)(2)", NULL));
  DO(check("", "Other.make()~named(where other = 2)(where create = 1)", NULL));
}

TEST_F(PartialApplicationNamesTest, NamedArgumentsUseTheTargetsNames)
{
  DO(check("use second = \"alias\"",
    "(Target~pair(1))~apply()(where second = 2)", NULL));
  DO(check("use second = \"alias\"", "Target~pair(1)(where first = 2)",
    "not a parameter name"));
}

TEST_F(PartialApplicationNamesTest, BoundArgumentIsNotAFieldOfTheResult)
{
  DO(check("", "(Target~pair(1)).first", "couldn't find 'first'"));
  DO(check("", "(Target~pair(1)).first = 5", "couldn't find 'first'",
    "left side must be something that can be assigned to"));
}

TEST_F(PartialApplicationNamesTest, WrittenLambdaStillClashes)
{
  DO(check("use apply = \"alias\"", "{(x: U64): U64 => x}(1)",
    "can't reuse name 'apply'"));
  DO(check("use first = \"alias\"", "{(first: U64): U64 => first}(1)",
    "can't reuse name 'first'"));

  // Also in an argument of a partial application.
  DO(check("use first = \"alias\"",
    "Target~pair({(first: U64): U64 => first}(1))",
    "can't reuse name 'first'"));
}
