#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <pass/traits.h>
#include <expr/control.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/subtype.h>

#include "util.h"

#include <string>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))
#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }
#define TEST_ERROR_WITH_NOTE(src, primary, note) \
  { const char* errs[] = {primary, NULL}; \
    const char* frame_strs[] = {note, NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "expr", errs, frames)); }
#define BODY_AND_NO_BODY(name) \
  "method '" name "' is provided both with and without a body, local " \
  "disambiguation required"
// Provided method bodies are attached after the expr pass.
#define TEST_EQUIV(src, expect) \
  DO(test_equiv(src, "flow", expect, "flow"))


class TraitsTest : public PassTest
{};


// Basics

TEST_F(TraitsTest, InheritMethod)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32\n"

    "trait T2 is T1";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32\n"

    "trait T2 is T1\n"
    "  fun f(): U32";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, TransitiveTraits)
{
  const char* src =
    "trait T1\n"
    "  fun f1(): U32\n"

    "trait T2 is T1\n"
    "  fun f2(): Bool\n"

    "trait T3 is T2";

  const char* expect =
    "trait T1\n"
    "  fun f1(): U32\n"

    "trait T2 is T1\n"
    "  fun f2(): Bool\n"
    "  fun f1(): U32\n"

    "trait T3 is T2\n"
    "  fun f2(): Bool\n"
    "  fun f1(): U32";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, CannotProvideClass)
{
  const char* src =
    "class C1\n"
    "class C2 is C1";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, SingleTraitLoop)
{
  const char* src =
    "trait T is T\n"
    "class C is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiTraitLoop)
{
  const char* src =
    "trait T1 is T2\n"
    "trait T2 is T3\n"
    "trait T3 is T1";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, TraitAndClassNamesDontClash)
{
  const char* src =
    "trait T\n"
    "  fun f(y: U32): U32 => y\n"

    "class C is T\n"
    "  var y: Bool = false";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, TraitMethodAndCLassFieldNamesDoClash)
{
  const char* src =
    "trait T\n"
    "  fun f()\n"

    "class C is T\n"
    "  var f: Bool = false";

  TEST_ERROR(src);
}


// Multiple inheritance without a local definition

TEST_F(TraitsTest, MultiInheritNoLocal)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T2\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T3 is (T1 & T2)";

  const char* expect =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T2\n"
    "  fun f(x: A, y: U32 = 1): B\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: A, y: U32 = 1): B";

    TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, MultiInheritNoLocalParamTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: B)\n"

    "trait T3 is (T1 & T2)";

  TEST_ERRORS_1(src, "clashing definitions for method 'f' provided");
}


TEST_F(TraitsTest, MultiInheritNoLocalParamNameFail)
{
  const char* src =
    "trait A\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(y: A)\n"

    "trait T3 is (T1 & T2)";

  TEST_ERRORS_1(src, "clashing definitions for method 'f' provided");
}


TEST_F(TraitsTest, MultiInheritNoLocalParamDefaultValue)
{
  // Two inherited methods agree if both have a default argument, whatever it
  // is, or if both have `__loc`, or neither has one.
  struct { const char* a; const char* b; bool agree; } cases[] = {
    {"x: U8 = 1", "x: U8 = 2", true},
    {"x: U8 = 1", "x: U8 = U8(1)", true},
    {"x: U8 = 1", "x: U8 = P.v()", true},
    {"y: U8, x: U8 = 1", "y: U8, x: U8 = 2", true},
    {"l: SourceLoc = __loc", "l: SourceLoc = __loc", true},
    {"x: U8 = 1", "x: U8", false},
    {"l: SourceLoc = __loc", "l: SourceLoc", false},
    {"l: SourceLoc = __loc", "l: SourceLoc = P.l()", false},
    {"x: U8 = 1", "y: U8 = 1", false},
    {"x: U8 = 1", "x: U16 = 1", false}};

  for(auto& c : cases)
  {
    for(const char* provides : {"T1 & T2", "T2 & T1"})
    {
      std::string src = std::string(
        "primitive P\n"
        "  fun v(): U8 => 1\n"
        "  fun l(l': SourceLoc = __loc): SourceLoc => l'\n"
        "trait T1\n"
        "  fun f(") + c.a + ")\n"
        "trait T2\n"
        "  fun f(" + c.b + ")\n"
        "trait T3 is (" + provides + ")\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      add_source_loc_to_builtin();

      if(c.agree)
      {
        DO(test_compile(src.c_str(), "verify"));
      } else {
        const char* errs[] = {
          "clashing definitions for method 'f' provided", NULL};
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }
}

TEST_F(TraitsTest, DefaultOfEachCombinedTraitIsChecked)
{
  // The default in T0 calls f on an S, which needs the default in T0.
  for(const char* provides : {"T0 & T1", "T1 & T0", "T1 & U0", "U0 & T1"})
  {
    std::string src = std::string(
      "trait val T0\n"
      "  fun f(x: U8 = P.s().f()): U8\n"
      "trait val U0 is T0\n"
      "trait val T1\n"
      "  fun f(x: U8 = 2): U8\n"
      "trait val S is (") + provides + ")\n"
      "primitive C is S\n"
      "  fun f(x: U8 = 3): U8 => x\n"
      "primitive P\n"
      "  fun s(): S => C\n"
      "  fun g(): U8 => s().f()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "verify"));
    ASSERT_NE((void*)NULL, strstr(errors_get_first(opt.check.errors)->msg,
      "uses itself through default arguments"));
  }
}

TEST_F(TraitsTest, MultiInheritNoLocalReturnTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(): A\n"

    "trait T2\n"
    "  fun f(): B\n"

    "trait T3 is (T1 & T2)";

  TEST_ERRORS_1(src, "clashing definitions for method 'f' provided");
}


TEST_F(TraitsTest, MultiInheritNoLocalErrorsFail)
{
  const char* src =
    "trait T1\n"
    "  fun f() ?\n"

    "trait T2\n"
    "  fun f()\n"

    "trait T3 is (T1 & T2)";

  TEST_ERRORS_1(src, "clashing definitions for method 'f' provided");
}


TEST_F(TraitsTest, MultiInheritNoLocalCapFail)
{
  const char* src =
    "trait T1\n"
    "  fun box f()\n"

    "trait T2\n"
    "  fun ref f()\n"

    "trait T3 is (T1 & T2)";

  TEST_ERRORS_1(src, "clashing definitions for method 'f' provided");
}


// Contra- and co-variance

TEST_F(TraitsTest, ParamWrongTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2 is T1\n"
    "  fun f(x: B)";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ReturnWrongTypeFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "trait T1\n"
    "  fun f(): A\n"

    "trait T2 is T1\n"
    "  fun f(): B";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, ParamContravariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2 is T1\n"
    "  fun f(x: AB)";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ParamCovarianceFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: AB)\n"

    "trait T2 is T1\n"
    "  fun f(x: A)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, MultiParamContravariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: AB)\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: AB)";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, MultiParamCovarianceFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: AB)\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: A)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, IndependentParamContravariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(x: A)\n"

    "trait T2\n"
    "  fun f(x: B)\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(x: AB)";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ReturnCovariance)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(): AB\n"

    "trait T2 is T1\n"
    "  fun f(): A";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ReturnContravarianceFail)
{
  const char* src =
    "trait A\n"
    "trait B\n"
    "type AB is (A | B)\n"

    "trait T1\n"
    "  fun f(): A\n"

    "trait T2 is T1\n"
    "  fun f(): AB";

  TEST_ERROR(src);
}


// Default bodies

TEST_F(TraitsTest, ClassGetsTraitBody)
{
  // Need to explicitly state C.create() as otherwise it's added AFTER the
  // functions from T and our ASTs won't match

  const char* src =
    "trait T\n"
    "  fun f(): U32 => 1\n"
    "class C is T\n"
    "  new create() => true";

  const char* expect =
    "trait T\n"
    "  fun f(): U32 => 1\n"
    "class C is T\n"
    "  new create() => true\n"
    "  fun f(): U32 => 1";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, ClassBodyNotOverriddenByTrait)
{
  const char* src =
    "trait T\n"
    "  fun f(): U32 => 1\n"
    "class C is T\n"
    "  fun f(): U32 => 2";

  TEST_COMPILE(src);

  ast_t* f = lookup_member("C", "f");
  ASSERT_ID(TK_FUN, f);

  lexint_t* value = ast_int(ast_child(ast_childidx(f, 7)));

  ASSERT_EQ(0, value->high);
  ASSERT_EQ(2, value->low);
}


TEST_F(TraitsTest, NoBodyFail)
{
  const char* src =
    "trait T\n"
    "  fun f(): U32\n"
    "class C is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, AmbiguousBodyTrait)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2\n"
    "  fun f(): U32 => 2\n"

    "trait T3 is (T1 & T2)";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2\n"
    "  fun f(): U32 => 2\n"

    "trait T3 is (T1 & T2)\n"
    "  fun f(): U32\n";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, AmbiguousBodyClassFail)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"
    "trait T2\n"
    "  fun f(): U32 => 2\n"
    "class C is (T1 & T2)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, AmbiguousBodyPropogates)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"
    "trait T2\n"
    "  fun f(): U32 => 2\n"
    "trait T3\n"
    "  fun f(): U32 => 3\n"

    "trait T12 is (T1 & T2)\n"

    "class C is (T12 & T3)";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, ParentOverridesGrandparentBody)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "  fun f(): U32 => 2\n"

    "class C is T2\n"
    "  new create() => true";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "  fun f(): U32 => 2\n"

    "class C is T2\n"
    "  new create() => true\n"
    "  fun f(): U32 => 2";

  TEST_EQUIV(src, expect);
}


TEST_F(TraitsTest, DiamondInheritance)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "trait T3 is T1\n"

    "class C is (T2 & T3)\n"
    "  new create() => true";

  const char* expect =
    "trait T1\n"
    "  fun f(): U32 => 1\n"

    "trait T2 is T1\n"
    "  fun f(): U32 => 1\n"

    "trait T3 is T1\n"
    "  fun f(): U32 => 1\n"

    "class C is (T2 & T3)\n"
    "  new create() => true\n"
    "  fun f(): U32 => 1";

  TEST_EQUIV(src, expect);
}

TEST_F(TraitsTest, OneBodyThroughSeveralPathsIsNoConflict)
{
  const char* src =
    "interface Base\n"
    "  fun f(): U32 => 1\n"

    "trait Left is Base\n"
    "trait Right is Base\n"
    "trait Both is (Left & Right)\n"

    "class C is (Both & Base)\n"
    "primitive P is (Base & Both)\n"
    "actor A is (Left & Right & Base)\n"
    "  fun g() => object is (Right & Left) end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, BodyAndDeclarationWithoutBodyConflict)
{
  // The type at line 6 has to define f, whatever kind of type it is.
  for(const char* type : {"class C is ", "primitive C is ", "struct C is ",
    "actor C is "})
  {
    for(const char* provides : {"(T1 & T2)", "(T2 & T1)"})
    {
      std::string src = std::string(
        "trait T1\n"
        "  fun f(): U32\n"

        "trait T2\n"
        "  fun f(): U32 =>\n"
        "    1\n") + type + provides + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), BODY_AND_NO_BODY("f"));
      DO(check_error_info(0, 6, 1, "it has a body here", 4, 3));
      DO(check_nth_info(0, 1, "and it has none here", 2, 3));
      DO(check_info_count(0, 2));

      src += "  fun f(): U32 => 2\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(TraitsTest, BodyAndDeclarationWithoutBodyConflictMultipleAbstract)
{
  for(const char* provides : {
    "(Abstract1 & Concrete & Abstract2)",
    "(Abstract1 & Abstract2 & Concrete)"})
  {
    std::string src = std::string(
      "trait Abstract1\n"
      "  fun hello()\n"
      "trait Abstract2\n"
      "  fun hello()\n"
      "trait Concrete\n"
      "  fun hello() => None\n"
      "actor Main is ") + provides + "\n"
      "  new create(env: Env) => hello()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), BODY_AND_NO_BODY("hello"));
    DO(check_error_info(0, 7, 1, "it has a body here", 6, 3));
    DO(check_nth_info(0, 1, "and it has none here", 2, 3));
    DO(check_info_count(0, 2));
  }
}

TEST_F(TraitsTest, BodyAndDeclarationWithoutBodyConflictInObjectLiteral)
{
  for(const char* provides : {"(T1 & T2)", "(T2 & T1)"})
  {
    std::string decls =
      "trait T1\n"
      "  fun f(): U32\n"

      "interface T2\n"
      "  fun f(): U32 => 1\n"

      "primitive P\n"
      "  fun g() =>\n"
      "    object is " + std::string(provides);
    SCOPED_TRACE(decls);
    TearDown();
    SetUp();
    TEST_ERRORS_1((decls + " end\n").c_str(), BODY_AND_NO_BODY("f"));
    DO(check_error_info(0, 7, 5, "it has a body here", 4, 3));
    DO(check_nth_info(0, 1, "and it has none here", 2, 3));

    TearDown();
    SetUp();
    TEST_COMPILE((decls + " fun f(): U32 => 2 end\n").c_str());
  }
}

TEST_F(TraitsTest, GuardThatHoldsWithoutBodyConflictsLikeUnguardedMethod)
{
  // Replaces[U8]'s specialization always holds, so Replaces[U8] doesn't give
  // Written's f. It has to behave like the same trait with that specialization
  // written as the unguarded method.
  for(const char* guard : {"", " iftype A <: U8"})
  {
    for(const char* provides : {"(Written[U16] & Replaces[U8])",
      "(Replaces[U8] & Written[U16])"})
    {
      std::string decls = std::string(
        "trait Written[A: Any val]\n"
        "  fun f(): U32 => 1\n"

        "trait Replaces[A: Any val] is Written[A]\n"
        "  fun f(): U32") + guard + "\n";

      std::string cls = decls + "class C is " + provides + "\n";
      SCOPED_TRACE(cls);
      TearDown();
      SetUp();
      TEST_ERRORS_1(cls.c_str(), BODY_AND_NO_BODY("f"));
      DO(check_error_info(0, 5, 1, "it has a body here", 2, 3));
      DO(check_nth_info(0, 1, "and it has none here", 4, 3));

      std::string literal = decls +
        "primitive P\n"
        "  fun g() =>\n"
        "    object is " + provides + " end\n";
      TearDown();
      SetUp();
      TEST_ERRORS_1(literal.c_str(), BODY_AND_NO_BODY("f"));
      DO(check_error_info(0, 7, 5, "it has a body here", 2, 3));
      DO(check_nth_info(0, 1, "and it has none here", 4, 3));
    }
  }
}

TEST_F(TraitsTest, BodyThatOneSubtraitLeavesOutConflicts)
{
  // SubTrait leaves out the body on purpose, so D can't get it back through
  // Other.
  for(const char* provides : {"(SubTrait & Other)", "(Other & SubTrait)",
    "(SubTrait & Base)", "(Base & SubTrait)"})
  {
    std::string src = std::string(
      "trait Base\n"
      "  fun name(): String => \"base\"\n"

      "trait SubTrait is Base\n"
      "  fun name(): String\n"

      "trait Other is Base\n"

      "class D is ") + provides + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), BODY_AND_NO_BODY("name"));
    DO(check_error_info(0, 6, 1, "it has a body here", 2, 3));
    DO(check_nth_info(0, 1, "and it has none here", 4, 3));
  }
}

TEST_F(TraitsTest, BodyConflictGoesThroughATrait)
{
  // M has no body for f, and passes the conflict on. Base in E's list doesn't
  // give the body back.
  for(const char* m : {"(Base & N)", "(N & Base)"})
  {
    for(const char* e : {"M", "(M & Base)", "(Base & M)", "(M & N)",
      "(N & M)"})
    {
      std::string traits = std::string(
        "trait Base\n"
        "  fun f(): U32 => 1\n"

        "trait N\n"
        "  fun f(): U32\n"

        "trait M is ") + m + "\n";
      std::string src = traits + "class E is " + e + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), BODY_AND_NO_BODY("f"));
      DO(check_error_info(0, 6, 1, "it has a body here", 2, 3));
      DO(check_nth_info(0, 1, "and it has none here", 4, 3));

      TearDown();
      SetUp();
      TEST_COMPILE((src + "  fun f(): U32 => 2\n").c_str());
    }
  }
}

TEST_F(TraitsTest, TraitBetweenResolvesBodyConflict)
{
  const std::string traits =
    "trait Base\n"
    "  fun f(): U32 => 1\n"

    "trait N\n"
    "  fun f(): U32\n";

  for(const char* provides : {"(Base & N)", "(N & Base)"})
  {
    std::string m = traits + "trait M is " + provides + "\n";
    SCOPED_TRACE(provides);

    TearDown();
    SetUp();
    TEST_COMPILE((m +
      "  fun f(): U32 => 2\n"
      "class E is M\n").c_str());

    // With its own declaration without a body, M leaves f to E.
    TearDown();
    SetUp();
    TEST_ERRORS_1((m +
      "  fun f(): U32\n"
      "class E is M\n").c_str(), "no body found for method 'f'");

    TearDown();
    SetUp();
    TEST_COMPILE((m +
      "  fun f(): U32\n"
      "class E is M\n"
      "  fun f(): U32 => 3\n").c_str());
  }
}

TEST_F(TraitsTest, BodyFromTwoPathsAndDeclarationWithoutBodyConflict)
{
  // The one body that comes through both Left and Right isn't two bodies.
  for(const char* provides : {"(Left & Right & N)", "(Left & N & Right)",
    "(N & Left & Right)"})
  {
    std::string src = std::string(
      "trait Base\n"
      "  fun f(): U32 => 1\n"

      "trait Left is Base\n"
      "trait Right is Base\n"
      "trait N\n"
      "  fun f(): U32\n"

      "class C is ") + provides + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), BODY_AND_NO_BODY("f"));
    DO(check_error_info(0, 7, 1, "it has a body here", 2, 3));
    DO(check_nth_info(0, 1, "and it has none here", 6, 3));
  }
}

TEST_F(TraitsTest, TwoBodiesAndDeclarationWithoutBodyConflict)
{
  // The two bodies conflict with each other in every order.
  for(const char* provides : {"(T1 & T2 & N)", "(T1 & N & T2)",
    "(N & T1 & T2)"})
  {
    std::string src = std::string(
      "trait T1\n"
      "  fun f(): U32 => 1\n"

      "trait T2\n"
      "  fun f(): U32 => 2\n"

      "trait N\n"
      "  fun f(): U32\n"

      "class C is ") + provides + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "multiple possible bodies for method f, local disambiguation required");
    DO(check_info_count(0, 0));
  }
}

TEST_F(TraitsTest, SeveralDeclarationsWithoutBodyDontConflict)
{
  for(const char* provides : {"M", "(T1 & T2 & I)", "(I & T2 & T1)",
    "(M & T1)"})
  {
    std::string src = std::string(
      "trait T1\n"
      "  fun f(): U32\n"

      "trait T2\n"
      "  fun f(): U32\n"

      "interface I\n"
      "  fun f(): U32\n"

      "trait M is (T1 & T2 & I)\n"
      "class C is ") + provides + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "no body found for method 'f'");

    TearDown();
    SetUp();
    TEST_COMPILE((src + "  fun f(): U32 => 1\n").c_str());
  }
}


// Method variety

TEST_F(TraitsTest, ClassInheritFunction)
{
  const char* src =
    "trait T\n"
    "  fun f() => None\n"

    "class C is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ClassInheritBehaviourFail)
{
  const char* src =
    "trait T\n"
    "  be f() => None\n"

    "class C is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, PrimitiveInheritFunction)
{
  const char* src =
    "trait T\n"
    "  fun f() => None\n"

    "primitive P is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, PrimitiveInheritBehaviourFail)
{
  const char* src =
    "trait T\n"
    "  be f() => None\n"

    "primitive P is T";

  TEST_ERROR(src);
}


TEST_F(TraitsTest, ActorInheritFunction)
{
  const char* src =
    "trait T\n"
    "  fun f() => None\n"

    "actor A is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, ActorInheritBehaviour)
{
  const char* src =
    "trait T\n"
    "  be f() => None\n"

    "actor A is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, LetInFunction)
{
  const char* src =
    "trait T\n"
    " fun foo() =>\n"
    "   let x: U32 = 0\n"

    "class Baz is T\n"
    "class Bar is T\n";

  // Tests #684: a let local in a trait method that two classes take compiles.
  DO(test_compile(src, "verify"));
}


TEST_F(TraitsTest, TypeargInFunction)
{
  const char* src =
    "trait T[A]\n"
    " fun foo(x: A): A =>\n"
    "   consume x\n"

    "class Baz is T[U32]\n"
    " fun bar(): U32 => foo(U32(0))\n";

  // Tests typearg reification in methods inherited from parameterised traits.
  DO(test_compile(src, "expr"));
}


TEST_F(TraitsTest, TypeargInFunction2)
{
  const char* src =
    "trait T1\n"
    " new val create()\n"

    "trait T2\n"

    "primitive P is (T1 & T2)\n"

    "trait T3[A: T1 val]\n"
    " fun foo(): A =>\n"
    "   A\n"

    "class Baz is T3[P]\n"
    " fun bar(): P => foo()\n";

  // Tests typearg reification in methods inherited from parameterised traits.
  DO(test_compile(src, "expr"));
}


TEST_F(TraitsTest, TypeParamRefBeforeTypeParam)
{
  const char* src =
    "trait T\n"
    "  fun f[X: Y, Y: U32]() => None\n"

    "class C is T";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, UnguardedMethodCoversInterfaceSpecialization)
{
  // Container has no specialization, but its method has the result that the
  // interface's specialization needs.
  const char* src =
    "trait val Marker\n"

    "interface Describable[A: Any val]\n"
    "  fun describe(): None\n"
    "  fun describe(): None iftype A <: Marker\n"

    "class Container[A: Any val]\n"
    "  fun describe(): None => None\n"

    "primitive P[A: Any val]\n"
    "  fun apply(c: Container[A]): Describable[A] => c";

  TEST_COMPILE(src);
}


TEST_F(TraitsTest, UnguardedMethodDoesntCoverInterfaceSpecialization)
{
  const char* src =
    "trait val Marker\n"

    "interface Describable[A: Any val]\n"
    "  fun describe(): (U8 | None)\n"
    "  fun describe(): U8 iftype A <: Marker\n"

    "class Container[A: Any val]\n"
    "  fun describe(): (U8 | None) => None\n"

    "primitive P[A: Any val]\n"
    "  fun apply(c: Container[A]): Describable[A] => c";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}


TEST_F(TraitsTest, GuardOnMutualSubtypeInterfaceMatches)
{
  // I1 and I2 have the same specializations in another order, with the same
  // result type where they overlap. They are subtypes of each other, and
  // every type is a subtype of both or of neither, so the guards hold for
  // the same types.
  const char* src =
    "interface val I1\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "interface val I2\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: I1\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: I2 => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, GuardOnMutualSubtypeInterfaceTypeArgMatches)
{
  // I1 and I2 are subtypes of each other, so Cell[I1] and Cell[I2] are the
  // same type.
  const char* src =
    "interface val I1\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "interface val I2\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "class A\n"
    "class B\n"
    "class val Cell[Q: Any val]\n"
    "  new val create() => None\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: Cell[I1]\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: Cell[I2] => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardOnEquivalentInterfaceShadows)
{
  // I1 and I2 are subtypes of each other, so C's first guard holds for every
  // type its second holds for.
  const char* src =
    "interface val I1\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "interface val I2\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: I1\n"
    "  fun f(): B val iftype M <: U32\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: I2 and M <: Any val => recover val A end\n"
    "  fun f(): A val iftype M <: I1 => recover val A end\n"
    "  fun f(): B val iftype M <: U32 => recover val B end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LambdaTypeGuardMatches)
{
  // The same lambda type written twice is the same type.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: {[Q: Any val](Q, M): Q ?} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: {[R: Any val](R, M): R ?} val => recover "
      "val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherPartialRejected)
{
  // One lambda type is partial.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: {(U8): U8 ?} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: {(U8): U8} val => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherParameterRejected)
{
  // The parameter types differ.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: {(U8): U8} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: {(U16): U8} val => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherNameRejected)
{
  // The method names differ.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: {foo(U8): U8} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: {bar(U8): U8} val => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherReceiverRejected)
{
  // The receiver capabilities differ.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: {ref(U8): U8} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: {box(U8): U8} val => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherConstraintRejected)
{
  // The constraints of Q differ.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val iftype M <: {[Q: Any val](Q): Q} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val iftype M <: {[Q: Any ref](Q): Q} val => recover val "
      "A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, GuardSubjectOnMutualSubtypeInterfacesRejected)
{
  // I1 and I2 are subtypes of each other. The guards `I1 <: N` and `I2 <: N`
  // aren't written the same way, so T1 and T2 have different specializations.
  const char* src =
    "interface val I1\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "interface val I2\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "class A\n"
    "class B\n"
    "trait val T1[M: Any val, N: Any val]\n"
    "  fun f(): A val iftype M <: N\n"
    "  fun f(): (A val | B val)\n"
    "trait val T2[M: Any val, N: Any val]\n"
    "  fun f(): A val iftype M <: N => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n"
    "primitive C[N: Any val] is (T2[I1, N] & T1[I2, N])\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, TupleSpecializationAfterItsElementGuardIsUnreachable)
{
  // (M, N) <: (U8, U16) is M <: U8 and N <: U16, and every type that satisfies
  // it satisfies the earlier N <: U16. If this compiled, an interface with
  // such a specialization would have a subtype that a reordered, equivalent
  // interface doesn't have.
  const char* src =
    "interface val NBM\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "    iftype (M, N) <: (U8, U16)\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, GuardOnProvidedTraitShadows)
{
  // K[NMB] provides Sb[NMB], which provides Su[NMB]. C doesn't need the
  // specialization for K[NMB].
  const char* src =
    "interface val NMB\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "class A\n"
    "class B\n"
    "trait val Su[Q: Any val]\n"
    "trait val Sb[Q: Any val] is Su[Q]\n"
    "primitive K[Q: Any val] is Sb[Q]\n"
    "trait val T[M: Any val, Z: Any val]\n"
    "  fun f(): (A val | B val) iftype M <: Su[NMB]\n"
    "  fun f(): A val iftype M <: K[Z]\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M, NMB]\n"
    "  fun f(): (A val | B val) iftype M <: Su[NMB] => recover val B end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherNestedTypeParamRejected)
{
  // R and Q are both the first type parameter of their lambda type, and they
  // are different type parameters.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val\n"
    "    iftype M <: {[Q: Any val](): {[R: Any val](R): U8} val} val\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val\n"
    "    iftype M <: {[Q: Any val](): {[R: Any val](Q): U8} val} val\n"
    "    => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, GuardWithEphemeralValMatchesVal)
{
  // `^` has no effect on a val.
  const char* src =
    "class A\n"
    "class B\n"
    "trait val T[M: Any val]\n"
    "  fun f(): A val\n"
    "    iftype M <: U8 val^\n"
    "  fun f(): (A val | B val)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): A val\n"
    "    iftype M <: U8 val\n"
    "    => recover val A end\n"
    "  fun f(): (A val | B val) => recover val B end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherDefaultMatches)
{
  // A default type argument isn't part of a lambda type: both guards hold
  // for the same types.
  const char* src =
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: {[Q: Any val = U8](Q)} val\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: {[Q: Any val = U16](Q)} val => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, LambdaTypeGuardWithMoreParametersRejected)
{
  // The numbers of parameters differ.
  const char* src =
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: {(U8)} val\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: {(U8, U8)} val => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LambdaTypeGuardWithMoreTypeParametersRejected)
{
  // The numbers of type parameters differ.
  const char* src =
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: {[Q: Any val](U8)} val\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: {[Q: Any val, R: Any val](U8)} val => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, GuardOnNestedAliasMatches)
{
  // Nested uses of an alias are finite, however deep.
  const char* src =
    "type L[X: Any val] is Array[X] val\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: L[L[L[L[L[L[U8]]]]]]\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: L[L[L[L[L[L[U8]]]]]] => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, GuardOnNestedAliasWithOtherTypeArgRejected)
{
  // The types differ only in the innermost type argument.
  for(int depth : {4, 6, 30})
  {
    SCOPED_TRACE(depth);
    std::string left = "U8";
    std::string right = "U16";

    for(int i = 0; i < depth; i++)
    {
      left = "L[" + left + "]";
      right = "L[" + right + "]";
    }

    std::string src =
      "type L[X: Any val] is Array[X] val\n"
      "trait val T[M: Any val]\n"
      "  fun f(): U8 iftype M <: " + left + "\n"
      "  fun f(): (U8 | String)\n"
      "primitive C[M: Any val] is T[M]\n"
      "  fun f(): U8 iftype M <: " + right + " => 1\n"
      "  fun f(): (U8 | String) => 0\n";

    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "verify",
      "type does not implement its provides list",
      "isn't a subtype of the supertype's method below, and ponyc can't show "
      "that the two are never chosen for the same types"));
  }
}

TEST_F(TraitsTest, GuardOnSameRecursiveLambdaAliasMatches)
{
  // The same alias with the same type arguments is the same type.
  const char* src =
    "class val K[X: Any val]\n"
    "type F[X: Any val] is {[Q: Any val](X): K[F[Q]]} val\n"
    "trait val T[M: Any val, N: Any val]\n"
    "  fun f(): U8 iftype M <: F[N]\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val, N: Any val] is T[M, N]\n"
    "  fun f(): U8 iftype M <: F[N] => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, LambdaTypeGuardWithDefaultOnOneSideMatches)
{
  // Default type arguments count only if both lambda types have one.
  const char* src =
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: {[Q: Any val = U8](Q)} val\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: {[Q: Any val](Q)} val => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, GuardOnEquivalentRecursiveLambdaAliasMatches)
{
  // R and S are recursive, and they unfold to the same types.
  const char* src =
    "class val K[X: Any val]\n"
    "type R[X: Any val] is {(X): K[R[X]]} val\n"
    "type S[X: Any val] is {(X): K[S[X]]} val\n"
    "trait val T[M: Any val, N: Any val]\n"
    "  fun f(): U8 iftype M <: R[N]\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val, N: Any val] is T[M, N]\n"
    "  fun f(): U8 iftype M <: S[N] => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, GuardOnDoublingAliasesMatches)
{
  // Each alias names the one before it twice, so a type has 2^40 parts when
  // written out. The comparison has to compare each pair of aliases once.
  std::string src;

  for(const char* name : {"P", "Q"})
  {
    src += std::string("type ") + name + "0 is U8\n";

    for(int i = 1; i <= 40; i++)
    {
      std::string level = name + std::to_string(i - 1);
      src += std::string("type ") + name + std::to_string(i) + " is Array[(" +
        level + ", " + level + ")] val\n";
    }
  }

  src +=
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: P40\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: Q40 => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(TraitsTest, GuardOnOffsetRecursiveLambdaAliasesMatches)
{
  // G and H name each other, and both are the same type as F.
  const char* src =
    "class val K[X: Any val]\n"
    "type F is {[A: Any val](A): K[F]} val\n"
    "type G is {[B: Any val](B): K[H]} val\n"
    "type H is {[C: Any val](C): K[G]} val\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: F\n"
    "  fun f(): (U8 | String)\n"
    "primitive P[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: G => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, GuardOnDoublingRecursiveAliasesMatches)
{
  // Each alias names the next one twice, and the last one names the first, so
  // a type has 2^40 parts when written out. The comparison has to compare each
  // pair of aliases once.
  std::string src;

  for(const char* name : {"P", "Q"})
  {
    src += std::string("type ") + name + "0 is (U8 | Array[" + name +
      "1] val)\n";

    for(int i = 1; i < 40; i++)
    {
      std::string next = name + std::to_string(i + 1);
      src += std::string("type ") + name + std::to_string(i) + " is Array[(" +
        next + ", " + next + ")] val\n";
    }

    src += std::string("type ") + name + "40 is Array[" + name + "0] val\n";
  }

  src +=
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: P0\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: Q0 => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src.c_str(), "verify"));
}

// A trait T and a primitive Impl that provides it, with guards on the aliases
// A and B, in one order or the other. C and D agree only if both A and B, and
// P and Q, do. P and Q don't, so neither do A and B.
static std::string aliases_that_fail_after_assuming(bool swap)
{
  return std::string(
    "type A is (None | Array[C] val | Array[P] val | Array[Q] val)\n"
    "type B is (None | Array[D] val | Array[P] val | Array[Q] val)\n"
    "type C is Array[(A, P)] val\n"
    "type D is Array[(B, Q)] val\n"
    "type P is Array[(C, U8)] val\n"
    "type Q is Array[(D, U16)] val\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: ") + (swap ? "A" : "B") + "\n"
    "  fun f(): (U8 | String)\n"
    "primitive Impl[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: " + (swap ? "B" : "A") + " => 1\n"
    "  fun f(): (U8 | String) => 0\n";
}

static const char* aliases_that_fail_frames[] = {
  "String val is not a subtype of U8 val",
  "not every element of (U8 val | String val) is a subtype of U8 val",
  "method result (U8 val | String val) is not a subtype of U8 val",
  "this method 'f' isn't a subtype of the supertype's method below, "
    "and ponyc can't show that the two are never chosen for the same types",
  "the supertype's method",
  NULL
};

TEST_F(TraitsTest, GuardOnAliasesThatFailAfterAssumingDontMatch)
{
  std::string src = aliases_that_fail_after_assuming(false);
  const char* errs[] = {"type does not implement its provides list", NULL};
  const char** frames[] = {aliases_that_fail_frames, NULL};
  DO(test_expected_error_frames(src.c_str(), "verify", errs, frames));
}

TEST_F(TraitsTest, GuardOnAliasesThatFailAfterAssumingDontMatchInOtherOrder)
{
  std::string src = aliases_that_fail_after_assuming(true);
  const char* errs[] = {"type does not implement its provides list", NULL};
  const char** frames[] = {aliases_that_fail_frames, NULL};
  DO(test_expected_error_frames(src.c_str(), "verify", errs, frames));
}

// Two generic aliases, L0 and R0. Each level names the next one in two lambda
// types, so the work doubles with each level unless a comparison reuses its
// earlier results. `last` is the type argument at the end of R0.
static std::string guards_on_aliases_in_sibling_lambdas(const char* last)
{
  std::string src =
    "class val K[X: Any val]\n"
    "class val K2[X: Any val, Y: Any val]\n";

  for(const char* name : {"L", "R"})
  {
    for(int i = 0; i < 40; i++)
    {
      std::string next = name + std::to_string(i + 1);
      src += std::string("type ") + name + std::to_string(i) +
        "[X: Any val] is K2[{(X): K[" + next + "[X]]} val, {(X, U8): K[" +
        next + "[X]]} val]\n";
    }
  }

  return src +
    "type L40[X: Any val] is K[X]\n"
    "type R40[X: Any val] is K[" + last + "]\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: {[S: Any val](S): K[L0[S]]} val\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: {[S: Any val](S): K[R0[S]]} val => 1\n"
    "  fun f(): (U8 | String) => 0\n";
}

TEST_F(TraitsTest, GuardOnSameAliasesInSiblingLambdasAccepted)
{
  std::string src = guards_on_aliases_in_sibling_lambdas("X");
  TEST_COMPILE(src.c_str());
}

TEST_F(TraitsTest, GuardOnDifferentAliasesInSiblingLambdasRejected)
{
  std::string src = guards_on_aliases_in_sibling_lambdas("U8");

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    "this method 'f' isn't a subtype of the supertype's method below",
    "the supertype's method", NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src.c_str(), "verify", errs, frames));
}

TEST_F(TraitsTest, LambdaTypeGuardWithUnusedTypeArgumentMatches)
{
  // X isn't in the lambda type's signature, so both guards are {(P)} val.
  const char* src =
    "interface val Takes[X: Any val]\n"
    "  fun c(x: X)\n"
    "primitive P\n"
    "  fun c(x: (U8 | U16)) => None\n"
    "type F[X: Any val, Y: Takes[X] val] is {(Y)} val\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: F[U8, P]\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: F[U16, P] => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, LambdaTypeGuardWithOtherTypeArgumentRejected)
{
  // X is in the lambda type's signature.
  const char* src =
    "interface val Takes[X: Any val]\n"
    "  fun c(x: X)\n"
    "primitive P\n"
    "  fun c(x: (U8 | U16)) => None\n"
    "type F[X: Any val, Y: Takes[X] val] is {(Y, X)} val\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: F[U8, P]\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: F[U16, P] => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    "this method 'f' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(TraitsTest, GuardOnRecursiveLambdaAliasRejected)
{
  // F's parameter takes the type parameter of the lambda type two levels up,
  // and G's takes that of the one above it.
  const char* src =
    "class val K[X: Any val]\n"
    "type F[X: Any val, Y: Any val] is {[S: Any val](X): K[F[Y, S]]} val\n"
    "type P[Z: Any val] is\n"
    "  {[D: Any val](Z): K[{[E: Any val](D):\n"
    "    K[{[H: Any val](H): K[P[E]]} val]} val]} val\n"
    "type G is {[D1: Any val](U8): K[{[D2: Any val](U8): K[P[D1]]} val]} val\n"
    "trait val T[M: Any val]\n"
    "  fun f(): U8 iftype M <: F[U8, U8]\n"
    "  fun f(): (U8 | String)\n"
    "primitive C[M: Any val] is T[M]\n"
    "  fun f(): U8 iftype M <: G => 1\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LocalMethodGroupAcceptsGuardOnEquivalentInterface)
{
  // First and Second have the same methods, so the guards hold for the same
  // types.
  const char* src =
    "trait Group[A: Any val]\n"
    "  fun check(): U64 => 10\n"
    "  fun check(): U64 iftype A <: First => 20\n"

    "primitive Combined[A: Any val] is Group[A]\n"
    "  fun check(): U64 => 30\n"
    "  fun check(): U64 iftype A <: Second => 40\n"

    "interface val First\n"
    "  fun value(): U8\n"

    "interface val Second\n"
    "  fun value(): U8";

  DO(test_compile(src, "verify"));
}


// Member shadowing

TEST_F(TraitsTest, ParamShadowsOwnMethod)
{
  const char* src =
    "actor A\n"
    "  fun foo(foo: U32) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsOwnField)
{
  const char* src =
    "class A\n"
    "  let x: U32 = 0\n"
    "  fun foo(x: U32) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create(apply: {(): USize}) => None";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, LocalShadowsInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    let apply: USize = 10";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ProvidedBodyLocalNamedLikeProviderMethod)
{
  // The default body is written in the interface, where `name` is only a
  // local.
  const char* src =
    "interface ShadowWarrior\n"
    "  fun boo(): String =>\n"
    "    let name: String = \"abc\"\n"
    "    name\n"

    "class X is ShadowWarrior\n"
    "  fun name(): String => \"X\"";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, ProvidedDefaultParamNamedLikeProviderMethod)
{
  const char* src =
    "trait T\n"
    "  fun f(y: U8): U8 => y\n"

    "class C is T\n"
    "  fun y(): U8 => 2";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, ProvidedAbstractParamNamedLikeSubtraitMethod)
{
  // The parameter is written in T, where nothing else is named `y`.
  const char* src =
    "trait T\n"
    "  fun f(y: U8): U8\n"

    "trait S is T\n"
    "  fun y(): U8 => 2";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, ProvidedBodyLocalDiffersByCaseFromProviderMethod)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8 =>\n"
    "    let fOo: U8 = 1\n"
    "    fOo\n"

    "class C is T\n"
    "  fun foo(): U8 => 2";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, OwnMemberOfMixedMethodGroupShadowsMethod)
{
  // The class declares its own `f` next to the specialization it gets from
  // G, so its own body is still checked.
  const char* src =
    "trait G[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U32 val => 7\n"

    "class D[A: Any val] is G[A]\n"
    "  fun f(): U8 =>\n"
    "    let g: U8 = 1\n"
    "    g\n"
    "  fun g(): U8 => 9";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, SubtraitBodyLocalShadowsParentMethod)
{
  // A body written in the subtrait is checked against the methods the
  // subtrait gets from its parent.
  const char* src =
    "trait T\n"
    "  fun f(): String => \"t\"\n"

    "trait S is T\n"
    "  fun g(): String =>\n"
    "    let f = \"x\"\n"
    "    f";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, NoShadowInLambda)
{
  const char* src =
    "interface Foo\n"
    "  fun name(): String => \"Foo\"\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    let f = {(name: String): String => name}";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, InheritedMethodNoConflict)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, CaseInsensitiveClashWithInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    let Apply: USize = 10";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, MatchCaptureShadowsInheritedMethod)
{
  const char* src =
    "interface Foo\n"
    "  fun apply(): USize => 42\n"

    "class Bar is Foo\n"
    "  new create() =>\n"
    "    match USize(10)\n"
    "    | let apply: USize => None\n"
    "    end";

  TEST_ERROR(src);
}

TEST_F(TraitsTest, ParamShadowsInheritedBehaviour)
{
  const char* src =
    "trait Foo\n"
    "  be run() => None\n"

    "actor Bar is Foo\n"
    "  fun foo(run: U32) => None";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'run'", "previous use of 'run'");
}

TEST_F(TraitsTest, ParamShadowsMethodGroup)
{
  const char* src =
    "trait val Marker\n"

    "class Foo[A: Any val]\n"
    "  fun bar(): None => None\n"
    "  fun bar(): None iftype A <: Marker => None\n"
    "  fun baz(bar: U32) => None";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'bar'", "previous use of 'bar'");
}


TEST_F(TraitsTest, MultiInheritGenericMethodTraitTypeParamSameName)
{
  const char* src =
    "trait T1\n"
    "  fun f[T: Any val](x: T): T\n"

    "trait T2\n"
    "  fun f[T: Any val](x: T): T => x\n"

    "trait C[T: Any val] is (T1 & T2)";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, MultiInheritGenericMethodTypeParamNameOnlyNoBody)
{
  // The two declarations differ only in the name of their type parameter, so
  // they are one signature (#6733); with no body from either trait, the class
  // has none.
  const char* src =
    "trait T1\n"
    "  fun f[T: Any val](x: T): T\n"

    "trait T2\n"
    "  fun f[U: Any val](x: U): U\n"

    "class C is (T1 & T2)";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericClassVsMethodTypeParamFail)
{
  // In T1's copy, x has the class's T. In T2's copy, x has the method's own T.
  const char* src =
    "trait T1[X: Any val]\n"
    "  fun f[T: Any val](x: X): X\n"

    "trait T2\n"
    "  fun f[T: Any val](x: T): T => x\n"

    "class C[T: Any val] is (T1[T] & T2)";

  const char* errs[] = {"clashing definitions for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericMethodDifferentTypeParamPositionFail)
{
  // The parameter has the method's first type parameter in T1 and its second
  // in T2.
  const char* src =
    "trait T1\n"
    "  fun f[A: Any val, B: Any val](x: A): A\n"

    "trait T2\n"
    "  fun f[A: Any val, B: Any val](x: B): B\n"

    "class C is (T1 & T2)";

  const char* errs[] = {"clashing definitions for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericObjectLiteralVsMethodTypeParamFail)
{
  // The object literal's R is copied from make's R. It is the object
  // literal's own type parameter, not a method's, so A's copy of g, whose
  // parameter has the object literal's R, clashes with B's copy, whose
  // parameter has g's own Q.
  const char* src =
    "trait A[T: Any val]\n"
    "  fun g[Q: Any val](x: T): None\n"

    "trait B\n"
    "  fun g[Q: Any val](x: Q): None => None\n"

    "primitive Maker\n"
    "  fun make[R: Any val](): A[R] =>\n"
    "    object is (A[R] & B) end";

  const char* errs[] = {"clashing definitions for method 'g'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, MultiInheritGenericMethodTypeParamEphemeralFail)
{
  // Both parameters have the method's first type parameter, but only T1's is
  // ephemeral.
  const char* src =
    "trait T1\n"
    "  fun f[A: Any #any](x: A^)\n"

    "trait T2\n"
    "  fun f[A: Any #any](x: A)\n"

    "class C is (T1 & T2)";

  const char* errs[] = {"clashing definitions for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationGuardOnDifferentTypeParamWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, InheritedMethodPackageQualifiedNameKeepsMeaning)
{
  // Inside f, `R` is the method's type parameter and `l.R` is lib's
  // primitive. Both keep those meanings in C's copy, though C has its own `R`.
  add_module("lib",
    "primitive R\n"
    "  fun v(): U8 => 7");

  const char* src =
    "use l = \"lib\"\n"

    "trait T\n"
    "  fun f[R: Any val](r: R): U8 =>\n"
    "    let g = {(): U8 => let x: l.R = l.R; x.v()}\n"
    "    g()\n"

    "class C[R: Any val] is T";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnDifferentTypeParamWithSameResultInIsect)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val\n"

    "interface J\n"
    "  fun g(): U8\n"

    "trait C\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype A <: U32 val => 1\n"
    "  fun g(): U8 => 2\n"

    "primitive P\n"
    "  fun apply(c: (C & J)) =>\n"
    "    let i: I = c\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherTypeWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): U8\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[A: Any val](a: A): U8 => 0\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U16 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationMatchingGuardOtherSignatureNotSubtype)
{
  // D's specialization has J's guard, but returns a type J's doesn't allow.
  const char* src =
    "interface J\n"
    "  fun g[A: Any val](): (U8 | None)\n"
    "  fun g[A: Any val](): U8 iftype A <: U32 val\n"

    "class D\n"
    "  fun g[A: Any val](): (U8 | None) => None\n"
    "  fun g[A: Any val](): (U8 | None) iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: J = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherTypeTwoTypeParamsWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U16 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationWithFewerTypeParamsIsNotSubtype)
{
  // Guards are matched by type parameter position, so the guard of a
  // specialization with a different number of type parameters isn't compared.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A): U8\n"
    "  fun f[A: Any val, B: Any val](a: A): U8 iftype A <: U32 val\n"

    "class C\n"
    "  fun f[A: Any val](a: A): U8 => 0\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, AndGuardOnOtherTypeParamsWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U32 val\n"

    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U32 val and B <: U32 val => 1\n"

    "class C is T\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, AndGuardClausesInOtherOrderIsSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U8 val and B <: U8 val\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U8 val and A <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, AndGuardClausesWithDifferentTypesInOtherOrderIsSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U8 val and A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnClassTypeParamWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U8 val\n"

    "class C[A: Any val]\n"
    "  fun f[X: Any val, B: Any val](a: X, b: B): U8 => 0\n"
    "  fun f[X: Any val, B: Any val](a: X, b: B): U8 iftype A <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U8]\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationGuardOnTypeArgSimplifiedIsSubtype)
{
  // Both guards test the type's own type parameter, which is U32 for I and
  // String for C. After guard simplification, I[U32]'s `U32 <: U32` evaluates
  // to true and C[String]'s `String <: U32` evaluates to false, so both reduce
  // to `fun f(): U8` and C[String] is a subtype of I[U32].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply(c: C[String]) =>\n"
    "    let i: I[U32] = c\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnTypeArgNarrowerTrueIsNotSubtype)
{
  // Companion to SpecializationGuardOnTypeArgSimplifiedIsSubtype: when
  // I[U32]'s true specialization narrows the return type to U8 while
  // C[String]'s surviving default returns (U8 | String), C[String] is not a
  // subtype of I[U32].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): (U8 | String) => \"x\"\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply(c: C[String]) =>\n"
    "    let i: I[U32] = c\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    "method 'f' has an incompatible signature",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, SpecializationGuardOnNarrowedTypeParamIsSubtype)
{
  // Inside the iftype, A is narrowed, and C[A] is an I[A].
  const char* src =
    "interface Showable\n"
    "  fun show(): U8\n"

    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val](c: C[A]) =>\n"
    "    iftype A <: Showable val then\n"
    "      let i: I[A] = c\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest,
  SpecializationGuardOnOtherNarrowedUnsatisfiableTypeParamIsSubtype)
{
  // U32 does not implement Showable, so `(A & U32)` and `(B & U32)` are both
  // unsatisfiable once A and B are narrowed to Showable. Constructive
  // refutation evaluates both guards to false, so both reduce to `fun f(): U8`
  // and C[B] is a subtype of I[A].
  const char* src =
    "interface Showable\n"
    "  fun show(): U8\n"

    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]) =>\n"
    "    iftype A <: Showable val then\n"
    "      iftype B <: Showable val then\n"
    "        let i: I[A] = c\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest,
  SpecializationGuardOnOtherNarrowedSatisfiableTypeParamWithSameResult)
{
  // Companion to
  // SpecializationGuardOnOtherNarrowedUnsatisfiableTypeParamIsSubtype:
  // Target implements Showable, so `A <: Target val` and `B <: Target val`
  // remain undecided and distinct. Every method has the same result type, so
  // C[B] is still an I[A].
  const char* src =
    "interface val Showable\n"
    "  fun show(): U8\n"

    "primitive Target\n"
    "  fun show(): U8 => 0\n"

    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: Target val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: Target val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]) =>\n"
    "    iftype A <: Showable then\n"
    "      iftype B <: Showable then\n"
    "        let i: I[A] = c\n"
    "      end\n"
    "    end\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationGuardOnTypeParamsNarrowedToSameTypeIsSubtype)
{
  // Inside the iftypes, A and B are both U32, so a C[B] is an I[A].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U32 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]) =>\n"
    "    iftype A <: U32 val then\n"
    "      iftype B <: U32 val then\n"
    "        let i: I[A] = c\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnEnclosingGuardNarrowingsIsSubtype)
{
  // In apply's specialization, A and B are both U32, so a C[B] is an I[A].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U8 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8 => 0\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8\n"
    "    iftype A <: U32 val and B <: U32 val\n"
    "  =>\n"
    "    let i: I[A] = c\n"
    "    i.f()\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, SpecializationGuardOnMixedEnclosingNarrowingsIsSubtype)
{
  // A is narrowed by apply's guard and B by an iftype in its body. Both are
  // U32, so a C[B] is an I[A].
  const char* src =
    "interface I[T: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype T <: U8 val\n"

    "class C[T: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype T <: U8 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8 => 0\n"
    "  fun apply[A: Any val, B: Any val](c: C[B]): U8 iftype A <: U32 val =>\n"
    "    iftype B <: U32 val then\n"
    "      let i: I[A] = c\n"
    "      i.f()\n"
    "    else\n"
    "      0\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, TupleGuardWithRenamedTypeParamsIsSubtype)
{
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val)\n"

    "class C\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8 => 0\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8\n"
    "    iftype (X, Y) <: (U32 val, U32 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, TupleGuardOnTypeParamsInOtherOrderWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val)\n"

    "class C\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 0\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, TupleGuardOnClassTypeParamWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U8 val, U8 val)\n"

    "class C[Z: Any val]\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8 => 0\n"
    "  fun f[X: Any val, Y: Any val](a: X, b: Y): U8\n"
    "    iftype (Z, Y) <: (U8 val, U8 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U8]\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, OrGuardClausesInOtherOrderIsSubtype)
{
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"

    "interface val Sized\n"
    "  fun size(): USize\n"

    "interface I[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: Named or A <: Sized\n"

    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Sized or A <: Named => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I[String] = C[String]\n";

  TEST_COMPILE(src);
}

// An interface I and a class C[Z] whose tuple guard has one more element, on
// Z, and `P.apply`, which uses a C[`z`] as an I.
static std::string tuple_guard_with_class_typeparam(const char* z)
{
  return std::string(
    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): (U8 | None)\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B) <: (U32 val, U32 val)\n"

    "class C[Z: Any val]\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): (U8 | None) => None\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, B, Z) <: (U32 val, U32 val, U32 val) => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[") + z + "]\n";
}

TEST_F(TraitsTest, TupleGuardWithMoreElementsThatHoldCovers)
{
  // With U32 for Z, C's guard is A <: U32 and B <: U32, which is I's guard.
  std::string src = tuple_guard_with_class_typeparam("U32");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, TupleGuardWithMoreElementsThatDontHoldDoesntCover)
{
  // With U8 for Z, C's guard never holds, and C's unguarded method doesn't
  // return what I's specialization returns.
  std::string src = tuple_guard_with_class_typeparam("U8");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "right side must be a subtype of left side",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, SecondSpecializationMatchingGuardOtherSignatureNotSubtype)
{
  // D's second specialization has J's guard, but returns a type J's doesn't
  // allow. The first returns a different type, so the test fails if the first
  // is reported: the expected frames name (U8 val | None val).
  const char* src =
    "interface J\n"
    "  fun g[A: Any val](): (U8 | None)\n"
    "  fun g[A: Any val](): U8 iftype A <: U32 val\n"

    "class D\n"
    "  fun g[A: Any val](): (U8 | None) => None\n"
    "  fun g[A: Any val](): (U8 | String) iftype A <: U16 val => 2\n"
    "  fun g[A: Any val](): (U8 | None) iftype A <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: J = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, AndGuardWithFewerClausesWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val Sized\n"
    "  fun size(): USize\n"

    "interface I\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: Sized and B <: U8 val and A <: Named\n"

    "class C\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype B <: U8 val and A <: Sized => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationWithExtraDefaultedTypeParamIsNotSubtype)
{
  // D's specialization has I's guard but an extra type parameter.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): U8\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U8 val\n"

    "class D\n"
    "  fun f[B: Any val](b: B): U8 => 0\n"
    "  fun f[B: Any val, Z: Any val = None](b: B): U8 iftype B <: U8 val =>\n"
    "    1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: I = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "methods have a different number of type parameters",
    "this method 'f' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, OrGuardOnOtherTypeParamsWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "interface I[X: Any val, Y: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: U32 val or X <: U16 val\n"

    "class C[X: Any val, Y: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Y <: U16 val or Y <: U32 val => 1\n"

    "primitive P\n"
    "  fun apply[A: Any val, B: Any val](c: C[A, B]) =>\n"
    "    let i: I[A, B] = c\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, SpecializationWithExtraTypeParamAndOtherGuardIsNotSubtype)
{
  // D has no specialization with I's guard. Its only specialization tests
  // another type and has an extra type parameter.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): U8\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U16 val\n"

    "class D\n"
    "  fun f[B: Any val](b: B): U8 => 0\n"
    "  fun f[B: Any val, Z: Any val = None](b: B): U8 iftype B <: U32 val =>\n"
    "    1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: I = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationMatchingGuardAfterExtraTypeParamIsReported)
{
  // Both of D's specializations have I's guard. The first has an extra type
  // parameter, so its guard is not compared; the second returns a type I's
  // doesn't allow and is the one reported.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](a: A): (U8 | String)\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U8 val\n"

    "class D\n"
    "  fun f[B: Any val](b: B): (U8 | String) => 0\n"
    "  fun f[B: Any val, Z: Any val = None](b: B): (U8 | String)\n"
    "    iftype B <: U8 val => 1\n"
    "  fun f[B: Any val](b: B): (U8 | String) iftype B <: U8 val => \"x\"\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let j: I = D\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherPositionThanTraitWithSameResult)
{
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val => 1\n"

    "class C is T\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8 => 10\n"
    "  fun f[B: Any val, A: Any val](a: B, b: A): U8\n"
    "    iftype A <: U32 val => 2\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, OverrideWithRepeatedGuardClauseDoesNotReplace)
{
  // C's guard repeats one of T's clauses, so it isn't T's guard and doesn't
  // replace T's specialization. Both stay in the group, and C's guard covers
  // every type T's does, so T's is reported unreachable.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val => 1\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and A <: U32 val => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, OverrideWithFewerGuardClausesDoesNotReplace)
{
  // C's guard has two of T's three clauses, so it doesn't replace T's
  // specialization. Both stay in the group, and C's guard covers every type
  // T's does, so T's is reported unreachable.
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val Sized\n"
    "  fun size(): USize\n"

    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: Sized and B <: U8 val and A <: Named => 1\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: Sized and B <: U8 val => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedSpecializationWithClausesThatCantHoldTogether)
{
  // No type is both a U32 and a Named, so T's specialization is never used,
  // and C doesn't inherit it. Each clause alone can hold.
  const char* src =
    "interface val Named\n"
    "  fun name(): String\n"

    "trait T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val and A <: Named => 1\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype A <: U32 val and B <: U8 val => 2\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, SpecializationWithClausesThatCantHoldTogetherIsNotRequired)
{
  // No type is both a U8 and a String, so T's specialization is never used.
  // C, which has only an unguarded method with another result type, still
  // provides T.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val](): (U8 | String)\n"
    "  fun f[A: Any val](): U8 iftype A <: U8 and A <: String\n"

    "class C is T\n"
    "  fun f[A: Any val](): (U8 | String) => \"x\"\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, SpecializationWithClausesThatCanHoldTogetherIsRequired)
{
  // Control for SpecializationWithClausesThatCantHoldTogetherIsNotRequired:
  // A <: U8 and B <: String can hold, so C has to
  // have a method for it.
  const char* src =
    "trait T\n"
    "  fun f[A: Any val, B: Any val](): (U8 | String)\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype A <: U8 and B <: String\n"

    "class C is T\n"
    "  fun f[A: Any val, B: Any val](): (U8 | String) => \"x\"\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedTupleGuardThatCantHoldAfterSubstitution)
{
  // In C, T's guard is (A, A) <: (U8, String): A <: U8 and A <: String, which
  // no type satisfies. So C doesn't inherit the specialization, which has no
  // body.
  const char* src =
    "trait T[X: Any val, Y: Any val]\n"
    "  fun f(): (U8 | String) => \"x\"\n"
    "  fun f(): U8 iftype (X, Y) <: (U8, String)\n"

    "class C[A: Any val] is T[A, A]\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedTupleGuardThatCanHoldAfterSubstitution)
{
  // Control for InheritedTupleGuardThatCantHoldAfterSubstitution:
  // (A, B) <: (U8, String) can hold, so C inherits
  // the specialization, and has to give it a body.
  const char* src =
    "trait T[X: Any val, Y: Any val]\n"
    "  fun f(): (U8 | String) => \"x\"\n"
    "  fun f(): U8 iftype (X, Y) <: (U8, String)\n"

    "class C[A: Any val, B: Any val] is T[A, B]\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// Whether a class is a subtype of an interface, for a method `f` with two type
// parameters. Each has an unguarded method with the result type (U8 | None),
// and a specialization with the result type U8 and the given guard. The
// class's unguarded method doesn't override the interface's specialization, so
// the class is a subtype only if its own specialization is chosen for every
// type that the interface's is chosen for.
static std::string guarded_pair(const char* iface_guard,
  const char* class_guard, const char* class_typeparams = "",
  const char* class_typeargs = "")
{
  return std::string(
    "interface I\n"
    "  fun f[A: Any val, B: Any val](): (U8 | None)\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype ") + iface_guard + "\n"
    "class C" + class_typeparams + "\n"
    "  fun f[A: Any val, B: Any val](): (U8 | None) => None\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype " + class_guard + " => 1\n"
    "primitive P\n"
    "  fun apply(c: C" + class_typeargs + "): I => c\n";
}

TEST_F(TraitsTest, SpecializationWithSameGuardCoversInterfaceSpecialization)
{
  std::string src = guarded_pair("A <: U32", "A <: U32");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherTypeParamDoesntCover)
{
  std::string src = guarded_pair("A <: U32", "B <: U32");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, SpecializationGuardOnOtherTypeDoesntCover)
{
  std::string src = guarded_pair("A <: U32", "A <: U16");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, SpecializationGuardOnWiderTypeCovers)
{
  // Every U32 is a (U32 | U16).
  std::string src = guarded_pair("A <: U32", "A <: (U32 | U16)");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, SpecializationGuardOnNarrowerTypeDoesntCover)
{
  std::string src = guarded_pair("A <: (U32 | U16)", "A <: U32");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, TupleGuardInSameOrderCovers)
{
  std::string src = guarded_pair("(A, B) <: (U32, U16)",
    "(A, B) <: (U32, U16)");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, TupleGuardIsItsElementClauses)
{
  std::string src = guarded_pair("(A, B) <: (U32, U16)",
    "B <: U16 and A <: U32");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, TupleGuardInOtherOrderDoesntCover)
{
  std::string src = guarded_pair("(A, B) <: (U32, U16)",
    "(B, A) <: (U32, U16)");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, SpecializationGuardOnClassTypeParamDoesntCover)
{
  std::string src = guarded_pair("A <: U32", "Z <: U32", "[Z: Any val]",
    "[U8]");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, SpecializationGuardOnClassTypeParamThatHoldsCovers)
{
  // Control for SpecializationGuardOnClassTypeParamDoesntCover: with U32 for
  // Z, C's guard always holds, so
  // its specialization is its unguarded method.
  std::string src = guarded_pair("A <: U32", "Z <: U32", "[Z: Any val]",
    "[U32]");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, AndGuardWithFewerClausesCovers)
{
  std::string src = guarded_pair("A <: U32 and B <: U16", "A <: U32");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, AndGuardWithMoreClausesDoesntCover)
{
  std::string src = guarded_pair("A <: U32", "A <: U32 and B <: U16");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, OrGuardWithSameBranchesInOtherOrderCovers)
{
  std::string src = guarded_pair("A <: U32 or A <: U16",
    "A <: U16 or A <: U32");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, OrGuardBranchWithoutCoverIsRejected)
{
  std::string src = guarded_pair("A <: U32 or A <: U16", "A <: U32");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, TwoSpecializationsTogetherCoverOrGuard)
{
  // Neither of C's specializations covers the interface's guard alone.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val](): (U8 | None)\n"
    "  fun f[A: Any val](): U8 iftype A <: U32 or A <: U16\n"
    "class C\n"
    "  fun f[A: Any val](): (U8 | None) => None\n"
    "  fun f[A: Any val](): U8 iftype A <: U32 => 1\n"
    "  fun f[A: Any val](): U8 iftype A <: U16 => 2\n"
    "primitive P\n"
    "  fun apply(c: C): I => c\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, InheritedOrGuardCoveredByTwoEarlierGuardsIsDropped)
{
  // With U8 for X, T's third guard is covered by its first two together, so C
  // doesn't inherit the third specialization, which has no body.
  const char* src =
    "trait T[X: Any val]\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 2\n"
    "  fun f[M: Any val](): U8 iftype M <: X or M <: U16\n"
    "  fun f[M: Any val](): U8 => 0\n"
    "class C is T[U8]\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, InheritedOrGuardWithABranchThatNoEarlierGuardCoversIsKept)
{
  // Control for InheritedOrGuardCoveredByTwoEarlierGuardsIsDropped: with U32
  // for X, nothing earlier covers the
  // first branch, so C inherits the specialization and has to give it a body.
  const char* src =
    "trait T[X: Any val]\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 2\n"
    "  fun f[M: Any val](): U8 iftype M <: X or M <: U16\n"
    "  fun f[M: Any val](): U8 => 0\n"
    "class C is T[U32]\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, LoneSpecializationRejectedInEachKindOfType)
{
  // Each type has an `f` with a guard and no unguarded `f`, written or
  // inherited. The last trait and interface have no body for it.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "interface I[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "class C[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "actor Ac[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "primitive P[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "struct S[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "trait TAbstract[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8\n"
    "interface IAbstract[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, LoneSpecializationRejectedForBehaviourAndConstructor)
{
  const char* src =
    "actor A[X: Any val]\n"
    "  be b() iftype X <: U8 => None\n"
    "class C[X: Any val]\n"
    "  new create() iftype X <: U8 => None\n";

  const char* errs[] = {
    "'b' has an iftype specialization but no default method",
    "'create' has an iftype specialization but no default method",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, LoneSpecializationRejectedInObjectLiteral)
{
  const char* src =
    "trait T\n"
    "primitive Maker\n"
    "  fun make[A: Any val](): T =>\n"
    "    object is T\n"
    "      fun f(): U8 iftype A <: U8 => 1\n"
    "    end\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationWithInheritedUnguardedDeclarationAccepted)
{
  // T takes its unguarded `f` from Later, which is declared after T, and J
  // takes its unguarded `g` from the interface I, which is declared after J.
  // An object literal writes only a specialization and takes the unguarded
  // `g` from J.
  const char* src =
    "trait T[A: Any val] is Later\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "trait Later\n"
    "  fun f(): U8 => 0\n"
    "trait J[A: Any val] is I\n"
    "  fun g(): U8 iftype A <: U8 => 1\n"
    "interface I\n"
    "  fun g(): U8 => 0\n"
    "class C is (T[U16] & J[U16])\n"
    "primitive Maker\n"
    "  fun make[A: Any val](): J[A] val =>\n"
    "    object val is J[A]\n"
    "      fun g(): U8 iftype A <: U16 => 2\n"
    "    end\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(TK_METHODGROUP, ast_id(ast_get(lookup_type("T"),
    stringtab(opt.strtab, "f"))));
  ASSERT_EQ(TK_METHODGROUP, ast_id(ast_get(lookup_type("J"),
    stringtab(opt.strtab, "g"))));
}

TEST_F(TraitsTest, LoneSpecializationInMixinReportedAtTheTrait)
{
  // T1 has no unguarded `f`, so ponyc reports T1. C lists T1, so C stops when
  // T1 fails, and ponyc reports nothing for C.
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "trait T2[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "class C[A: Any val] is (T1[A] & T2[A])\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  ASSERT_EQ((size_t)2, e->line);
}

TEST_F(TraitsTest, SpecializationAfterFailedProviderNotReported)
{
  // T0's `f`s clash. That is the only error: ponyc doesn't also report C's
  // specialization.
  const char* src =
    "trait TA\n"
    "  fun f(): U8 => 1\n"
    "trait TB\n"
    "  fun f(): U16 => 2\n"
    "trait T0 is (TA & TB)\n"
    "class C[A: Any val] is T0\n"
    "  fun f(): U16 iftype A <: U8 => 3\n";

  const char* errs[] = {
    "clashing definitions for method 'f' provided, local disambiguation "
    "required",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, PromotedSpecializationReachedWhileItsGuardIsSimplifiedAgain)
{
  // C's specialization replaces its unguarded `f`, because `C <: Any ref`
  // holds. When ponyc attaches the body, it gives that `f` the trait's guard
  // and simplifies it again, and `C <: HasF` then reaches that `f`, on its own
  // and with a guard.
  const char* src =
    "interface HasF\n"
    "  fun f(): U8\n"
    "trait T[X]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: HasF or X <: Any ref => 1\n"
    "class C is T[C]\n"
    "primitive P\n"
    "  fun has_f(c: C): HasF => c\n";

  DO(test_compile(src, "verify"));

  ast_t* f = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
  ASSERT_EQ(TK_FUN, ast_id(f));
  ASSERT_EQ(TK_NONE, ast_id(ast_childidx(f, 5)));
  ASSERT_NE(TK_NONE, ast_id(ast_childidx(f, 7)));
}

TEST_F(TraitsTest, PromotedSpecializationWithFalseGuardForUnusableTypeParam)
{
  // The guard always holds in N, so the specialization replaces N's unguarded
  // `f`. In C and D, `Z` has to be both a U8 and a String. No type is, so the
  // guard is false.
  for(const char* guard : {"Z <: String val and Z <: String val",
    "Z <: String val and Z <: Any val"})
  {
    SCOPED_TRACE(guard);
    TearDown();
    SetUp();

    std::string src = std::string(
      "primitive Size\n"
      "  fun apply(s: String): USize => 0\n"
      "trait val T[B: Any val]\n"
      "  fun f[Z: (B & String val)](z: Z): USize\n"
      "    iftype ") + guard + " => Size(z)\n"
      "  fun f[Z: (B & String val)](z: Z): (USize | String) => z\n"
      "trait val N[B: Any val] is T[B]\n"
      "class val C is N[U8 val]\n"
      "class val D[W: Any val] is N[U8 val]\n"
      "  fun f[Z: (U8 & String val)](z: Z): USize iftype W <: U8 => 3\n"
      "primitive P\n"
      "  fun as_t(c: C): T[U8 val] => c\n"
      "  fun as_n(c: C): N[U8 val] => c\n";

    DO(test_compile(src.c_str(), "verify"));

    ast_t* f = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
    ASSERT_EQ(TK_FUN, ast_id(f));
    ASSERT_EQ(TK_NONE, ast_id(ast_childidx(f, 5)));
    ASSERT_NE(TK_NONE, ast_id(ast_childidx(f, 7)));

    // D has a specialization of its own, so the inherited one is first in a
    // group.
    ast_t* group = ast_get(lookup_type("D"), stringtab(opt.strtab, "f"));
    ASSERT_EQ(TK_METHODGROUP, ast_id(group));
    ASSERT_EQ(TK_NONE, ast_id(ast_childidx(ast_child(group), 5)));
    ASSERT_NE(TK_NONE, ast_id(ast_childidx(ast_child(group), 7)));
  }
}

TEST_F(TraitsTest, TypeParamConstraintIsComparedUnderBothGuards)
{
  // Where both specializations are chosen, A is a U8, so I's constraint A on
  // B is a subtype of C's constraint U8.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: A](): U8 => 0\n"
    "  fun f[A: Any val, B: A](): U8 iftype A <: (U8 | U16) => 1\n"
    "class C\n"
    "  fun f[A: Any val, B: A](): U8 => 0\n"
    "  fun f[A: Any val, B: U8](): U8 iftype A <: U8 => 2\n"
    "primitive P\n"
    "  fun apply(c: C): I => c\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, GuardUsesWhatAnotherClauseSaysAboutATypeArgument)
{
  const char* start =
    "interface val T1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: Array[U16] val\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C\n"
    "  fun f[M: Any val, N: Any val](): String\n"
    "    iftype M <: ";
  const char* rest =
    " and N <: Array[M] val => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: Array[U16] val => 1\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n"
    "primitive P\n"
    "  fun apply(): T1 => C\n";

  // No type satisfies C's first guard and T1's guard: N would be an
  // Array[M] val and an Array[U16] val, and M a U8.
  std::string never = std::string(start) + "U8" + rest;
  DO(test_compile(never.c_str(), "expr"));

  TearDown();
  SetUp();

  // Here an M that is a U16 satisfies both.
  std::string possible = std::string(start) + "U16" + rest;
  TEST_ERRORS_1(possible.c_str(), "function body isn't the result type");
}

TEST_F(TraitsTest, GuardsThatDependOnEachOtherCantBeDecided)
{
  // No type satisfies C's first guard and T1's guard: M would be a U16 and an
  // Array[N] val. ponyc doesn't use a bound that names a type parameter to
  // check another clause, so it can't show that.
  const char* src =
    "interface val T1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: Array[U16] val\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C\n"
    "  fun f[M: Any val, N: Any val](): String\n"
    "    iftype M <: Array[N] val and N <: Array[M] val => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: Array[U16] val => 1\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n"
    "primitive P\n"
    "  fun apply(): T1 => C\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "ponyc can't tell whether this method 'f' and the supertype's method below "
    "are ever chosen for the same types"));
}

TEST_F(TraitsTest, GuardsOfTwoMethodsUseTheTypeArgumentsInConstraints)
{
  // In Pair[B, A], X is a B. The clause for A says nothing about X and Y then,
  // so a type can satisfy the guard, and Swapped's method gives a String.
  for(const char* guard : {"B <: U8 and Y <: String",
    "Y <: String and B <: U8"})
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "interface val Pair[A: Any val, B: Any val]\n"
      "  fun pick[X: A, Y: X](): (U8 | String)\n"
      "  fun pick[X: A, Y: X](): U8 iftype ") + guard + "\n"
      "  fun swap(): Pair[B, A] => Swapped[B, A]\n"
      "class val Swapped[A: Any val, B: Any val]\n"
      "  fun pick[X: A, Y: X](): (U8 | String) => \"s\"\n"
      "  fun swap(): Pair[B, A] => swap()\n";
    SCOPED_TRACE(src);
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(TraitsTest, GuardsOfTwoMethodsComparedInsideOneOfThem)
{
  const char* programs[] = {
    // The X in C[X, R] is the one of the method that the conversion is in. The
    // clause on it says nothing about the X of the methods that are compared.
    // With a String for X and a U8 for R, C's method gives a String.
    "interface val T[P: Any val, R: Any val]\n"
    "  fun f[X: P](): (U8 | String) =>\n"
    "    let t: T[R, R] = C[X, R]\n"
    "    U8(0)\n"
    "  fun f[X: P](): U8 iftype P <: U8 => 1\n"
    "class val C[Q: Any val, P: Any val]\n"
    "  fun f[X: P](): (U8 | String) => \"d\"\n"
    "  fun f[X: P](): String iftype Q <: String => \"s\"\n"
    "  fun f[X: P](): U8 iftype P <: U8 => 2\n",

    // The same goes for the X in T[X] and C[X], where h's X and Y are renamed
    // for the comparison. With a U8 for the X of the method that the
    // conversion is in, C2's method gives a String.
    "interface val T2[W: Any val, Z: Any val]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype Z <: String\n"
    "class val C2[W: Any val, Z: Any val]\n"
    "  fun f(): (U8 | String) => 0\n"
    "  fun f(): String iftype W <: U8 => \"s\"\n"
    "  fun f(): U8 iftype Z <: String => 1\n"
    "interface val T[P: Any val]\n"
    "  fun h[X: Any val, Y: X](): T2[P, Y] =>\n"
    "    let t: T[X] = C[X]\n"
    "    t.h[X, Y]()\n"
    "class val C[P: Any val]\n"
    "  fun h[X: Any val, Y: X](): C2[P, Y] => C2[P, Y]\n"};

  for(const char* src : programs)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(src);
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src, "expr", errs));
  }
}

TEST_F(TraitsTest, GuardsOfNestedMethodComparisons)
{
  // To compare A1 with R, the compiler compares A2 with R and then K with R, in
  // the results of f. In K[P, Y, U16], P is the X of A1's f and Y is the Y of
  // A2's f, so nothing relates them. With a U8 for P and a String for Y, K's s
  // gives an A1, and R's gives a String.
  const char* src =
    "interface val R\n"
    "  fun f[X: Any val, Y: X](): R\n"
    "  fun s(): String\n"
    "primitive A1\n"
    "  fun f[X: Any val, Y: X](): A2[X] => f[X, Y]()\n"
    "  fun s(): String => \"a1\"\n"
    "class val A2[P: Any val]\n"
    "  fun f[X: Any val, Y: X](): K[P, Y, U16] => f[X, Y]()\n"
    "  fun s(): String => \"a2\"\n"
    "class val K[P: Any val, Q: Any val, Z: Any val]\n"
    "  fun f[X: Any val, Y: X](): R => f[X, Y]()\n"
    "  fun s(): Any val => None\n"
    "  fun s(): A1 iftype P <: U8 and Q <: String => A1\n"
    "  fun s(): String iftype Z <: U16 => \"k\"\n"
    "primitive G\n"
    "  fun g(a: A1): R => a\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, SpecializationWithMoreClausesThanOneThatNeverHolds)
{
  // T's second guard says everything that the first one says, and the first one
  // never holds. So C needs no body for either, also with a clause that gives P
  // a bound that names a type parameter.
  for(const char* clause : {"P <: Comparable[P] val", "P <: (Q | U8)"})
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "interface val Comparable[A: Any val]\n"
      "  fun lt(a: A): Bool\n"
      "trait T[P: Any val, S: Any val, Q: Any val]\n"
      "  fun f[X: Array[P] val](): U8 => 0\n"
      "  fun f[X: Array[P] val](): U8\n"
      "    iftype P <: U8 and X <: Array[String] val\n"
      "  fun f[X: Array[P] val](): U8\n"
      "    iftype P <: S and X <: Array[String] val and ") + clause + "\n"
      "class C[P: Any val, Q: Any val] is T[P, U8, Q]\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, GuardOnTypeParamAtOtherPositionDoesntCover)
{
  // The type parameters of the two methods match by position, not by name. C's
  // A is its second type parameter, and I's guard is on its first.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](): (U8 | None)\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype A <: U32\n"
    "class C\n"
    "  fun f[B: Any val, A: Any val](): (U8 | None) => None\n"
    "  fun f[B: Any val, A: Any val](): U8 iftype A <: U32 => 1\n"
    "primitive P\n"
    "  fun apply(c: C): I => c\n";

  DO(test_expected_error_with_frame(src, "expr",
    "function body isn't the result type",
    "isn't a subtype of the supertype's method below, and ponyc can't show "
    "that the two are never chosen for the same types"));
}

TEST_F(TraitsTest, GuardOnRenamedTypeParamAtSamePositionCovers)
{
  // C's X is at the position of I's A.
  const char* src =
    "interface I\n"
    "  fun f[A: Any val, B: Any val](): (U8 | None)\n"
    "  fun f[A: Any val, B: Any val](): U8 iftype A <: U32\n"
    "class C\n"
    "  fun f[X: Any val, Y: Any val](): (U8 | None) => None\n"
    "  fun f[X: Any val, Y: Any val](): U8 iftype X <: U32 => 1\n"
    "primitive P\n"
    "  fun apply(c: C): I => c\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, AndGuardWithClausesInOtherOrderCovers)
{
  std::string src = guarded_pair("A <: U32 and B <: U16",
    "B <: U16 and A <: U32");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, GuardOnUnionInOtherOrderCovers)
{
  std::string src = guarded_pair("A <: (U32 | U16)", "A <: (U16 | U32)");
  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(TraitsTest, GuardOnIntersectionInOtherOrderCovers)
{
  const char* src =
    "interface val I1\n"
    "  fun a(): None\n"
    "interface val I2\n"
    "  fun b(): None\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2)\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I2 & I1) => 1\n"
    "  fun f[M: Any val](): (U8 | String) => \"x\"\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, OverlappingSpecializationWithoutNoallocRejected)
{
  // C's specialization is chosen for a U8, where T's 'noalloc' specialization
  // is chosen.
  const char* src =
    "trait val T\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: U8\n"
    "  fun f[M: Any val](m: M): U8\n"
    "primitive C is T\n"
    "  fun f[M: Any val](m: M): U8 iftype M <: (U8 | U16) => 1\n"
    "  fun f[M: Any val](m: M): U8 => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "a method that implements a 'noalloc' method must also be 'noalloc'",
    "this method 'f' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, OverlappingSpecializationWithNoallocAccepted)
{
  // Control for OverlappingSpecializationWithoutNoallocRejected.
  const char* src =
    "trait val T\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: U8\n"
    "  fun f[M: Any val](m: M): U8\n"
    "primitive C is T\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: (U8 | U16) => 1\n"
    "  fun f[M: Any val](m: M): U8 => 0\n";

  DO(test_compile(src, "expr"));
}

// A class C that provides T[U], where U is a union of `members` primitives and
// T has a specialization with the guard X <: Any val.
static std::string guard_on_union_of(size_t members)
{
  std::string src;
  std::string u;

  for(size_t i = 0; i < members; i++)
  {
    std::string name = "P" + std::to_string(i);
    src += "primitive " + name + "\n";
    u += ((i > 0) ? " | " : "") + name;
  }

  return src +
    "type U is (" + u + ")\n"
    "trait T[X: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Any val => 1\n"
    "class C is T[U]\n";
}

TEST_F(TraitsTest, InheritedGuardOnUnionAtThePartsLimitIsEvaluated)
{
  // The guard is one clause for each member of the union: 256 clauses.
  std::string src = guard_on_union_of(256);
  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(TraitsTest, InheritedGuardOnUnionPastThePartsLimitCantBeDecided)
{
  std::string src = guard_on_union_of(257);
  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

TEST_F(TraitsTest, InheritedGuardOnUnionSubjectIsItsMemberClauses)
{
  // In C, T's second guard is (A | B) <: U8: A <: U8 and B <: U8. T's first
  // guard, A <: U8, covers it, so C doesn't inherit the second specialization,
  // which has no body.
  const char* src =
    "trait T[X: Any val, Y: Any val]\n"
    "  fun f(): U8 iftype Y <: U8 => 1\n"
    "  fun f(): U8 iftype X <: U8\n"
    "  fun f(): U8 => 0\n"
    "class C[A: Any val, B: Any val] is T[(A | B), A]\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedGuardOnUnionSubjectThatNothingCoversIsKept)
{
  // Control for InheritedGuardOnUnionSubjectIsItsMemberClauses: E <: U8
  // doesn't cover A <: U8 and B <: U8.
  const char* src =
    "trait T[X: Any val, Y: Any val]\n"
    "  fun f(): U8 iftype Y <: U8 => 1\n"
    "  fun f(): U8 iftype X <: U8\n"
    "  fun f(): U8 => 0\n"
    "class D[A: Any val, B: Any val, E: Any val] is T[(A | B), E]\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedGuardOnAliasSubjectIsItsMemberClauses)
{
  // As in InheritedGuardOnUnionSubjectIsItsMemberClauses, for an alias that
  // names a union with a viewpoint. Every Array[O->A1 ref] box is an
  // Array[A1 box] box, so only the other member has to be covered. T's first
  // guard is about A, so it covers A, but not B.
  static const struct { const char* args; const char* error; } cases[] =
  {
    {"(Array[O->A1 ref] box | A), A", NULL},
    {"Or[O, A], A", NULL},
    {"(Array[O->A1 ref] box | B), A", "no body found for method 'f'"},
    {"Or[O, B], A", "no body found for method 'f'"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class A1\n"
      "class O1\n"
      "type Or[O: Any #read, X: Any #any] is (Array[O->A1 ref] box | X)\n"
      "trait T[X: Any #any, Y: Any #any]\n"
      "  fun f(): U8 iftype Y <: (U8 | Array[A1 box] box) => 1\n"
      "  fun f(): U8 iftype X <: (U8 | Array[A1 box] box)\n"
      "  fun f(): U8 => 0\n"
      "class K[A: Any #any, B: Any #any, O: O1 #read] is T[") + c.args + "]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(TraitsTest, InheritedMethodObjectLiteralTypeUsesSourceName)
{
  // The object literal mentions the method's type parameter, so its type takes
  // that parameter, named as written. The error is reported once, for the
  // trait's method.
  const char* src =
    "interface Named\n"
    "  fun name(): U8\n"

    "trait T\n"
    "  fun make[R: Any val](r: R): U8 =>\n"
    "    let x: U8 = object is Named\n"
    "      fun name(): U8 => 0\n"
    "      fun same(r': R): R => r'\n"
    "    end\n"
    "    x\n"

    "class C is T\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL
  };
  const char* frame0[] = {
    "object literal[R val] val^ is not a subtype of U8 val^", NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(TraitsTest, MachineWordThisAsValueInProvidedMethod)
{
  // Real's default methods use `this` as a value: as an argument, a result, a
  // chain's value, a tuple element and with `is`. U8 takes them from Real. In
  // the bodies U8 gets, the result, the chain, the argument, the tuple's first
  // element and the left side of `is` have type U8.
  std::string builtin = default_builtin();
  std::string real = "trait val Real[A: Real[A] val]\n";
  size_t at = builtin.find(real);
  ASSERT_NE(std::string::npos, at);
  builtin.insert(at + real.size(),
    "  fun val as_arg(): Bool => _Take(this)\n"
    "  fun val as_ret(): Real[A] val => this\n"
    "  fun val as_chain(): Real[A] val => this.>as_arg()\n"
    "  fun val as_tuple(): (Real[A] val, U8) => (this, 1)\n"
    "  fun val as_is(o: Real[A] val): Bool => this is o\n");
  builtin +=
    "primitive _Take\n"
    "  fun apply(x: Any val): Bool => true\n";
  set_builtin(builtin.c_str());

  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    U8(7).as_arg()\n"
    "    U8(7).as_ret()\n"
    "    U8(7).as_chain()\n"
    "    U8(7).as_tuple()\n"
    "    U8(7).as_is(U8(7))\n";

  DO(test_compile(src, "verify"));

  // U8 is in the builtin package, not the test's module.
  ast_t* u8 = NULL;

  for(ast_t* package = ast_child(program); package != NULL;
    package = ast_sibling(package))
  {
    ast_t* found = lookup_in(package, "U8");

    if(found != NULL)
    {
      u8 = found;
      break;
    }
  }

  ASSERT_NE((void*)NULL, u8);

  auto type_name = [](ast_t* ast) -> const char*
  {
    ast_t* type = (ast != NULL) ? ast_type(ast) : NULL;
    return ((type != NULL) && (ast_id(type) == TK_NOMINAL)) ?
      ast_name(ast_childidx(type, 1)) : "";
  };

  auto body = [&](const char* method) -> ast_t*
  {
    ast_t* m = lookup_in(u8, method);
    return (m != NULL) ? ast_childidx(m, 7) : NULL;
  };

  // The whole body, for a result and a chain's value.
  ASSERT_STREQ("U8", type_name(body("as_ret")));
  ASSERT_STREQ("U8", type_name(body("as_chain")));

  // The argument to _Take.
  ast_t* call = ast_child(body("as_arg"));
  ASSERT_EQ(TK_CALL, ast_id(call));
  ast_t* arg = ast_child(ast_childidx(call, 1));
  ASSERT_STREQ("U8", type_name(arg));

  // The tuple's first element.
  ast_t* tuple = ast_child(body("as_tuple"));
  ASSERT_EQ(TK_TUPLE, ast_id(tuple));
  ASSERT_STREQ("U8", type_name(ast_child(tuple)));

  // The left side of `is`.
  ast_t* is = ast_child(body("as_is"));
  ASSERT_EQ(TK_IS, ast_id(is));
  ASSERT_STREQ("U8", type_name(ast_child(is)));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithLetField)
{
  const char* src =
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C is T\n"
    "  let fOo: U8 = 2";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithVarField)
{
  const char* src =
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C is T\n"
    "  var fOo: U8 = 2";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithEmbedField)
{
  const char* src =
    "class Inner\n"
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C is T\n"
    "  embed fOo: Inner = Inner";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodExactClashWithUseAlias)
{
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use foo = \"other\"\n"
    "class C is foo.T";

  const char* errs[] = {
    "provided method 'foo' clashes with package alias",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithUseAlias)
{
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use fOo = \"other\"\n"
    "class C is fOo.T";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "clashing method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, ObjectLiteralInheritedMethodClashWithUseAlias)
{
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use foo = \"other\"\n"
    "primitive P\n"
    "  fun make(): foo.T =>\n"
    "    object is foo.T end";

  const char* errs[] = {
    "provided method 'foo' clashes with package alias",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodUseAliasWithPrecedingUsesFindsMatchingAlias)
{
  add_module("unrelated", "primitive U");
  add_module("other",
    "trait T\n"
    "  fun foo(): U8 => 1");

  const char* src =
    "use u = \"unrelated\"\n"
    "use \"other\"\n"
    "use bar = \"other\"\n"
    "use fOo = \"other\"\n"
    "class C is bar.T";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  const char* frame0[] = {
    "package alias is defined here",
    "clashing method is defined here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedMethodWithNonClashingUseAliasCompiles)
{
  add_module("helper", "primitive H");
  add_module("t1",
    "use foo = \"helper\"\n"
    "trait T1\n"
    "  fun bar(): U8 => 1");
  add_module("t2",
    "trait T2\n"
    "  fun foo(): U8 => 2");

  const char* src =
    "use a = \"t1\"\n"
    "use b = \"t2\"\n"
    "class C is (a.T1 & b.T2)";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, InheritedMethodCaseClashWithLocalMethodGroup)
{
  const char* src =
    "trait T\n"
    "  fun foo(): U8 => 1\n"

    "class C[A: Any val] is T\n"
    "  fun fOo(): U8 => 2\n"
    "  fun fOo(): U8 iftype A <: U8 => 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupExactClashWithField)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  let foo: U8 = 3";

  const char* errs[] = {
    "provided method 'foo' clashes with field",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithLetField)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  let fOo: U8 = 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithVarField)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  var fOo: U8 = 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithEmbedField)
{
  const char* src =
    "class Inner\n"
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  embed fOo: Inner = Inner";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithMethod)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2\n"

    "class C is T[U8]\n"
    "  fun fOo(): U8 => 3";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupExactClashWithUseAlias)
{
  add_module("other",
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2");

  const char* src =
    "use foo = \"other\"\n"
    "class C is foo.T[U8]";

  const char* errs[] = {
    "provided method 'foo' clashes with package alias",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMethodGroupCaseClashWithUseAlias)
{
  add_module("other",
    "trait T[A: Any val]\n"
    "  fun foo(): U8 => 1\n"
    "  fun foo(): U8 iftype A <: U8 => 2");

  const char* src =
    "use fOo = \"other\"\n"
    "class C is fOo.T[U8]";

  const char* errs[] = {
    "provided method 'foo' differs only in case from 'fOo'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupRejectedOnClass)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C is T[U8]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupRejectedOnPrimitive)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "primitive P is T[U8]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a primitive",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupRejectedOnStruct)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "struct S is T[U8]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a struct",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedBehaviourMethodGroupWithLocalFunRejectedOnClass)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C[A: Any val] is T[A]\n"
    "  fun foo() => None";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMixedFunAndBehaviourMethodGroupRejectedOnClass)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo() => None\n"

    "trait U[A: Any val] is T[A]\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C[A: Any val] is U[A]";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedMixedFunAndBehaviourGroupWithLocalFunRejected)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo() => None\n"

    "trait U[A: Any val] is T[A]\n"
    "  be foo() iftype A <: U8 => None\n"

    "class C[A: Any val] is U[A]\n"
    "  fun foo() => None";

  const char* errs[] = {
    "cannot add a behaviour (foo) to a class",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, ActorInheritingBehaviourMethodGroupCompiles)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  be foo() => None\n"
    "  be foo() iftype A <: U8 => None\n"

    "actor A1 is T[U8]\n"

    "actor A2[A: Any val] is T[A]\n"
    "  be foo() => None";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithMethod)
{
  const char* src =
    "primitive P\n"
    "  fun eQ(that: P): Bool => false";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedNeCaseClashWithMethod)
{
  const char* src =
    "primitive P\n"
    "  fun nE(that: P): Bool => false";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'nE' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqAndNeBothReportClashes)
{
  const char* src =
    "primitive P\n"
    "  fun eQ(that: P): Bool => false\n"
    "  fun nE(that: P): Bool => false";

  const char* errs[] = {
    "can't reuse name 'eq'",
    "can't reuse name 'ne'",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithInheritedMethod)
{
  const char* src =
    "trait T\n"
    "  fun eQ(): Bool => false\n"

    "primitive P is T";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithInheritedMethodGroup)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun eQ(): Bool => false\n"
    "  fun eQ(): Bool iftype A <: U8 => true\n"

    "primitive P[A: Any val] is T[A]";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqExactClashWithUseAlias)
{
  const char* src =
    "use eq = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithUseAlias)
{
  const char* src =
    "use eQ = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedNeExactClashWithUseAlias)
{
  const char* src =
    "use ne = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'ne'");
}

TEST_F(TraitsTest, PrimitiveSynthesizedNeCaseClashWithUseAlias)
{
  const char* src =
    "use nE = \"builtin\"\n"

    "primitive P";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'nE' differs only by case");
}

TEST_F(TraitsTest, PrimitiveSynthesizedEqCaseClashWithConstructor)
{
  const char* src =
    "primitive P\n"
    "  new eQ() => None";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveMethodParamShadowsSynthesizedEq)
{
  const char* src =
    "primitive P\n"
    "  fun a(): U8 => 1\n"
    "  fun foo(eq: U8): U8 => eq";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_EQ(err->frame->line, (size_t)1);
}

TEST_F(TraitsTest, PrimitiveMethodLocalCaseShadowsSynthesizedNe)
{
  const char* src =
    "primitive P\n"
    "  fun foo(): U8 =>\n"
    "    let nE: U8 = 1\n"
    "    nE";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'nE'",
    "previous use of 'ne' differs only by case");
}

TEST_F(TraitsTest, PrimitiveExplicitEqStillChecksShadowingOfSynthesizedNe)
{
  const char* src =
    "primitive P\n"
    "  fun eq(that: P): Bool => true\n"
    "  fun foo(ne: U8): U8 => ne";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'ne'",
    "previous use of 'ne'");
}

TEST_F(TraitsTest, PrimitiveExplicitNeStillChecksShadowingOfSynthesizedEq)
{
  const char* src =
    "primitive P\n"
    "  fun ne(that: P): Bool => false\n"
    "  fun foo(): U8 =>\n"
    "    let eq: U8 = 1\n"
    "    eq";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, PrimitiveLocalMethodGroupParamShadowsSynthesizedEq)
{
  const char* src =
    "primitive P[A: Any val]\n"
    "  fun foo(x: U8): U8 => x\n"
    "  fun foo(eq: U8): U8 iftype A <: U8 => eq";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, PrimitiveInheritedMethodGroupParamNamedEqCompiles)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun foo(x: U8): U8 => x\n"
    "  fun foo(eq: U8): U8 iftype A <: U8 => eq\n"

    "primitive P[A: Any val] is T[A]";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveInheritedTraitMethodParamNamedEqCompiles)
{
  const char* src =
    "trait T\n"
    "  fun foo(eq: U8): U8 => eq\n"

    "primitive P is T";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveMethodNamedThatCompiles)
{
  const char* src =
    "primitive P\n"
    "  fun that(): U8 => 1";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveObjectLiteralCaseClashWithSynthesizedEq)
{
  const char* src =
    "class C\n"
    "  fun foo() =>\n"
    "    object\n"
    "      fun eQ(): Bool => false\n"
    "    end";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eQ' differs only by case");
}

TEST_F(TraitsTest, PrimitiveLambdaLocalShadowsSynthesizedEq)
{
  const char* src =
    "class C\n"
    "  fun foo() =>\n"
    "    let f = {(): U8 =>\n"
    "      let eq: U8 = 1\n"
    "      eq\n"
    "    }\n"
    "    f()";

  TEST_ERROR_WITH_NOTE(src, "can't reuse name 'eq'",
    "previous use of 'eq'");
}

TEST_F(TraitsTest, NonPrimitiveObjectLiteralAndCapturingLambdaAllowEq)
{
  const char* src =
    "class C\n"
    "  fun foo(x: U8): U8 =>\n"
    "    let o = object\n"
    "      let v: U8 = x\n"
    "      fun eQ(): Bool => false\n"
    "    end\n"
    "    let f = {(): U8 =>\n"
    "      let eq: U8 = x\n"
    "      eq\n"
    "    }\n"
    "    f()";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, PrimitiveWithExplicitEqNeAndClassWithCaseDifferingEqCompile)
{
  const char* src =
    "use other = \"builtin\"\n"

    "primitive P\n"
    "  fun eq(that: P): Bool => true\n"
    "  fun ne(that: P): Bool => false\n"

    "class C1\n"
    "  fun eQ(that: C1): Bool => false\n"
    "  fun nE(that: C1): Bool => false\n"

    "class C2\n"
    "  fun foo(eq: U8, ne: U8): U8 => eq + ne";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, EarlierSpecializationWithWiderResultRejected)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)\n"
    "    iftype N <: U16 => \"oops\"\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierPartialSpecializationRejected)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 ?\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype N <: U16 ? =>\n"
    "    error\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](m: M, n: N): U8 ? => error\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "a partial function is not a subtype of a total function",
    "this method 'f' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationWithoutNoallocOnOtherTypesAccepted)
{
  // No type is both a U16 and a U8, so C's first specialization is never
  // chosen where T's 'noalloc' one is.
  const char* src =
    "trait val T\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: U8\n"
    "  fun f[M: Any val](m: M): U8\n"

    "primitive C is T\n"
    "  fun f[M: Any val](m: M): U8 iftype M <: U16 => 1\n"
    "  fun \\noalloc\\ f[M: Any val](m: M): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](m: M): U8 => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierSpecializationOnOtherConcreteTypeAccepted)
{
  // No type satisfies C's extra guard and the supertype's guard with the other
  // result type together, so the two methods are never chosen for one type.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierSpecializationOnTypeParameterAccepted)
{
  // No type satisfies C's extra guard and the supertype's guard with the other
  // result type together, so the two methods are never chosen for one type.
  const char* src =
    "trait val T[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8\n"
    "  fun f(): (U8 | String)\n"

    "primitive C[A: Any val] is T[A]\n"
    "  fun f(): (U8 | String) iftype A <: U16 => \"oops\"\n"
    "  fun f(): U8 iftype A <: U8 => 42\n"
    "  fun f(): (U8 | String) => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierTupleGuardSpecializationRejected)
{
  // No element test of C's tuple guard implies T's `M <: U8` guard, so for
  // [U16, U16] C runs that specialization where T selects its `N <: U16` one.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype (M, N) <: (U16, U16) => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierSpecializationMatchingLaterGuardRejected)
{
  // C swaps T's two guarded specializations. C's `N <: U16` one comes before
  // its `M <: U8` one and runs for [U8, U16], where T selects `M <: U8`.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "String val is not a subtype of U8 val",
    "method result String val is not a subtype of U8 val",
    "this method 'f' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationWithSameGuardRejected)
{
  // C's first specialization has T's guard but not T's signature; the one
  // after it matches T, but never runs.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U8 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierSpecializationThroughInterfaceAccepted)
{
  // No type satisfies C's extra guard and the supertype's guard with the other
  // result type together, so the two methods are never chosen for one type.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierSpecializationThroughIntersectionAccepted)
{
  // No type satisfies C's extra guard and the supertype's guard with the other
  // result type together, so the two methods are never chosen for one type.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"

    "trait val G\n"
    "  fun g(): U8\n"

    "trait val H\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: U16 => \"oops\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply(x: (G & H)): I =>\n"
    "    x\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, InheritedGroupWithEarlierSpecializationAccepted)
{
  // C inherits T's group and D copies it. In both, the `N <: U16`
  // specialization comes first, as in T, so wherever it runs, T selects its own
  // `N <: U16` specialization.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype N <: U16 =>\n"
    "    \"n\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n"

    "primitive C is T\n"

    "primitive D is T\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) iftype N <: U16 =>\n"
    "    \"d\"\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 7\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 1\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierAndGuardImplyingEarlierGuardAccepted)
{
  // Wherever C's first guard holds, T's `M <: U8` guard holds too, so T selects
  // its first specialization, which C's first one satisfies.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U16 => 7\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierTupleGuardImplyingEarlierGuardAccepted)
{
  // The first element test of C's tuple guard implies T's `M <: U8` guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 7\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierCompatibleSpecializationAccepted)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierRefGuardBeforeBoxGuardRejected)
{
  // A `Foo ref` type argument fails a `Foo box` guard, so `A <: Foo ref`
  // doesn't imply `A <: Foo box`. For T[Foo ref, U8], T selects its `B <: U8`
  // specialization, but C runs its first one.
  const char* src =
    "class Foo\n"
    "trait val T[A: Any #read, B: Any val]\n"
    "  fun f(): (U8 | String) iftype A <: Foo box\n"
    "  fun f(): U8 iftype B <: U8\n"
    "  fun f(): (U8 | String)\n"

    "primitive C[A: Any #read, B: Any val] is T[A, B]\n"
    "  fun f(): (U8 | String) iftype A <: Foo ref => \"oops\"\n"
    "  fun f(): (U8 | String) iftype A <: Foo box => 1\n"
    "  fun f(): U8 iftype B <: U8 => 2\n"
    "  fun f(): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  const char* frame0[] = {
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    "this method 'f' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, EarlierSpecializationWithMoreTypeParametersRejected)
{
  // C's second specialization has an extra type parameter, so its signature
  // doesn't satisfy T's and its guard isn't compared with T's guards.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): String iftype M <: U16\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, Z: Any val = None](): (U8 | String)\n"
    "    iftype M <: U32 => \"z\"\n"
    "  fun f[M: Any val](): String iftype M <: U16 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierSpecializationImplyingAndGuardAccepted)
{
  // C's first guard has every clause of T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): U8\n"
    "    iftype M <: U8 and N <: U8\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): String iftype P <: U32\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): U8\n"
    "    iftype N <: U8 and M <: U8 and P <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): U8\n"
    "    iftype M <: U8 and N <: U8 => 2\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): String\n"
    "    iftype P <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val, P: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierSpecializationImplyingOrGuardAccepted)
{
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, OrGuardCoveredByTwoEarlierGuardsIsUnreachable)
{
  // Each branch of C's `or` guard implies another one of C's first two guards,
  // so C's third specialization is never chosen.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): U8 iftype M <: U16\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 3\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 1\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {
    "specialization is unreachable because previous guards together match "
      "all the same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, EarlierSpecializationOnTypeParametersAccepted)
{
  // The guards test T's own type parameters. C's first guard implies T's
  // `B <: U16` guard, and D inherits T's group in T's order.
  const char* src =
    "trait val T[A: Any val, B: Any val]\n"
    "  fun f(): (U8 | String) iftype B <: U16 => \"b\"\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "  fun f(): (U8 | String) => 0\n"
    "primitive C[A: Any val, B: Any val] is T[A, B]\n"
    "  fun f(): (U8 | String) iftype B <: U16 and A <: U8 => \"c\"\n"
    "  fun f(): (U8 | String) iftype B <: U16 => \"d\"\n"
    "  fun f(): U8 iftype A <: U8 => 2\n"
    "  fun f(): (U8 | String) => 3\n"
    "primitive D[A: Any val, B: Any val] is T[A, B]\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardOnOtherSubjectRejected)
{
  // C's `N <: U8` guard doesn't imply T's `M <: U8` guard, though both test
  // against U8. T's second guard tests (U8 | U16) so that C's `N <: U8`
  // specialization isn't the one that matches T's second.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: (U8 | U16)\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U8 => 2\n"
    "  fun f[M: Any val, N: Any val](): String\n"
    "    iftype N <: (U8 | U16) => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierGuardImplyingPartOfAndGuardRejected)
{
  // C's `M <: U8` guard implies only one clause of T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierOrGuardOnOtherTypesAccepted)
{
  // No type satisfies C's extra guard and the supertype's guard with the other
  // result type together, so the two methods are never chosen for one type.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierAndGuardImplyingNoEarlierGuardRejected)
{
  // No clause of C's `and` guard implies T's `M <: U8` guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: U16 and N <: U16 => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierCompatibleSpecializationThroughIntersectionAccepted)
{
  // Only the intersection has all of I's methods. H's first specialization
  // comes before the one with the guard of I's specialization, but returns
  // what I's returns.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val G\n"
    "  fun g(): U8\n"
    "trait val H\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "primitive P\n"
    "  fun apply(x: (G & H)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, SpecializationFromLaterIntersectionMemberAccepted)
{
  // Plain has f but not its specialization, and D has both. Whichever comes
  // first, D provides f.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val Plain\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val D\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val J\n"
    "  fun g(): U8 => 1\n"
    "primitive P\n"
    "  fun a(x: (Plain & D & J)): I =>\n"
    "    x\n"
    "  fun b(x: (D & Plain & J)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, MemberWithEarlierIncompatibleSpecializationAloneRejected)
{
  // Control for CompatibleMemberAfterEarlierSpecializationAccepted: without
  // D, nothing in the intersection has an f that is a subtype of I's.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val H\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: (U8 | U16) =>\n"
    "    \"oops\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val J\n"
    "  fun g(): U8 => 1\n"
    "primitive P\n"
    "  fun a(x: (H & J)): I =>\n"
    "    x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (H val^ & J val^) is a subtype of I val"));
}

TEST_F(TraitsTest, CompatibleMemberAfterEarlierSpecializationAccepted)
{
  // H's first specialization is chosen for a U8, where I's specialization is
  // chosen, and it returns what I's doesn't, so H's f isn't a subtype of I's.
  // D's is, whichever of the two comes first.
  const char* src =
    "interface val I\n"
    "  fun f[M: Any val](): U8 iftype M <: U8\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "  fun g(): U8\n"
    "trait val H\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: (U8 | U16) =>\n"
    "    \"oops\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val D\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "trait val J\n"
    "  fun g(): U8 => 1\n"
    "primitive P\n"
    "  fun a(x: (H & D & J)): I =>\n"
    "    x\n"
    "  fun b(x: (D & H & J)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, TupleSpecializationAfterItsElementGuardIsUnreachableInType)
{
  // As above, in a primitive: X was a subtype of one of two interfaces that
  // are subtypes of each other, and not of the other one.
  const char* src =
    "primitive X\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype N <: U16 => 1\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String)\n"
    "    iftype (M, N) <: (U8, U16) => \"x\"\n"
    "  fun g[M: Any val, N: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun g[M: Any val, N: Any val](): (U8 | String) => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, EarlierGuardOnGenericTypeAccepted)
{
  // T's first guard tests against a type that names N. C's first guard has
  // the same test as one of its clauses.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[N] val\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype M <: Array[N] val and N <: U8 => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[N] val => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardWithReorderedUnionAccepted)
{
  // C's first guard tests against T's union with its members in another
  // order, which is the same type. The `M <: U8` clause keeps C's first guard
  // from matching T's first, so C's second specialization is the match, and
  // from shadowing C's second.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (U8 | U16)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"

    "primitive C is T\n"
    "  fun f[M: Any val](): U8\n"
    "    iftype M <: (U16 | U8) and M <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (U8 | U16) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierAliasGuardAccepted)
{
  // Signed and Unsigned are type aliases. C inherits T's group and D copies
  // it, so the `A <: Signed` specialization comes first in both, as in T.
  const char* src =
    "trait val T\n"
    "  fun f[A: Any val](): I64 iftype A <: Signed => -1\n"
    "  fun f[A: Any val](): U64 iftype A <: Unsigned => 1\n"
    "  fun f[A: Any val](): (I64 | U64) => I64(0)\n"

    "primitive C is T\n"

    "primitive D is T\n"
    "  fun f[A: Any val](): I64 iftype A <: Signed => -2\n"
    "  fun f[A: Any val](): U64 iftype A <: Unsigned => 2\n"
    "  fun f[A: Any val](): (I64 | U64) => I64(3)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardOnTypeArgumentWrittenDifferentlyRejected)
{
  // For I[(Foo val | Foo box), U8], `(Foo val | Foo box) <: Foo box`
  // simplifies to false and `U8 <: U8` simplifies to true, making I's
  // effective method return U8. For C[Foo box, U8], `Foo box <: Foo box`
  // simplifies to true, making C's effective method return (U8 | String),
  // which is rejected directly as an incompatible signature.
  const char* src =
    "class Foo\n"
    "interface val I[A: Any #read, B: Any val]\n"
    "  fun f(): (U8 | String) iftype A <: Foo box\n"
    "  fun f(): U8 iftype B <: U8\n"
    "  fun f(): (U8 | String)\n"

    "primitive C[A: Any #read, B: Any val]\n"
    "  fun f(): (U8 | String) iftype A <: Foo box => \"oops\"\n"
    "  fun f(): U8 iftype B <: U8 => 2\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I[(Foo val | Foo box), U8] = C[Foo box, U8]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    "method 'f' has an incompatible signature",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest,
  EarlierGuardOnTypeArgumentWrittenDifferentlyUndecidedRejected)
{
  // `Any box` admits `Foo box` and not `(Foo val | Foo box)`, so C can select
  // its first specialization where I doesn't.
  const char* src =
    "class Foo\n"
    "interface val I[A: Any #read, B: Any val]\n"
    "  fun f[X: Any val](): (U8 | String)\n"
    "    iftype (X, A) <: (U8, Any box)\n"
    "  fun f[X: Any val](): U8 iftype B <: U8\n"
    "  fun f[X: Any val](): (U8 | String)\n"

    "primitive C[A: Any #read, B: Any val]\n"
    "  fun f[X: Any val](): (U8 | String)\n"
    "    iftype (X, A) <: (U8, Any box) => \"oops\"\n"
    "  fun f[X: Any val](): U8 iftype B <: U8 => 2\n"
    "  fun f[X: Any val](): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply[Y: Any val]() =>\n"
    "    let i: I[(Foo val | Foo box), Y] = C[Foo box, Y]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest,
  EarlierGuardOnTypeArgumentWrittenDifferentlyUndecidedAccepted)
{
  // `(Any val | Any box)` admits both `(Foo val | Foo box)` and `Foo box`, so
  // C and I select the same specialization for every `X`.
  const char* src =
    "class Foo\n"
    "interface val I[A: Any #read, B: Any val]\n"
    "  fun f[X: Any val](): (U8 | String)\n"
    "    iftype (X, A) <: (U8, (Any val | Any box))\n"
    "  fun f[X: Any val](): U8 iftype B <: U8\n"
    "  fun f[X: Any val](): (U8 | String)\n"

    "primitive C[A: Any #read, B: Any val]\n"
    "  fun f[X: Any val](): (U8 | String)\n"
    "    iftype (X, A) <: (U8, (Any val | Any box)) => \"oops\"\n"
    "  fun f[X: Any val](): U8 iftype B <: U8 => 2\n"
    "  fun f[X: Any val](): (U8 | String) => 0\n"

    "primitive P\n"
    "  fun apply[Y: Any val]() =>\n"
    "    let i: I[(Foo val | Foo box), Y] = C[Foo box, Y]\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierGuardOnOtherTypeArgumentRejected)
{
  // `Array[U16] val` and `Array[U8] val` are different types.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[U8] val\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[U8] val => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Array[U16] val => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierGuardOnOtherAliasRejected)
{
  // Signed and Unsigned are different type aliases.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Signed\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Signed => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Unsigned => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierAliasGuardMatchingExpansionAccepted)
{
  // C's own specialization tests against an alias for U8, so it takes the
  // place of T's `M <: U8` one, and its guard implies T's.
  const char* src =
    "type Byte is U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val](): String iftype M <: U16 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: Byte => 1\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierTupleGuardContainingWholeTupleGuardShadows)
{
  // C's first guard has T's whole tuple test as one of its clauses, and its
  // other clause always holds, so C's second specialization is never chosen.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16)\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8\n"
    "    iftype (M, N) <: (U8, U16) and M <: Any val => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, EarlierWholeTupleGuardOnOtherTypesAccepted)
{
  // No type satisfies C's extra guard and the supertype's guard with the other
  // result type together, so the two methods are never chosen for one type.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16)\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U16, U16) => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierTupleGuardImplyingThroughSecondElementAccepted)
{
  // The second element test of C's tuple guard, `N <: U16`, is T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U32, U16) => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype N <: U16 => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardWithReorderedIntersectionAccepted)
{
  // C's first guard tests against T's intersection with its members in another
  // order. The `M <: I3` clause keeps it from shadowing C's second.
  const char* src =
    "interface val I1\n"
    "  fun i1(): U8\n"
    "interface val I2\n"
    "  fun i2(): U8\n"
    "interface val I3\n"
    "  fun i3(): U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8\n"
    "    iftype M <: (I2 & I1) and M <: I3 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, EarlierGuardWithSmallerIntersectionAccepted)
{
  // A U32 has no method `i1`, so no type satisfies `M <: (I1 & I2)` and
  // `M <: U32` together.
  const char* src =
    "interface val I1\n"
    "  fun i1(): U8\n"
    "interface val I2\n"
    "  fun i2(): U8\n"
    "interface val I3\n"
    "  fun i3(): U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3) => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierGuardOnNestedAliasesRejected)
{
  // Q[Q[U16]] is (U16 | None) and P[P[U8]] is (U8 | None), so for f[U16] C runs
  // its first specialization where T selects its `M <: (U16 | U32)` one.
  const char* src =
    "type P[X] is (X | None)\n"
    "type Q[X] is (X | None)\n"
    "trait val T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: P[P[U8]]\n"
    "  fun f[M: Any val](): U8 iftype M <: (U16 | U32)\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: Q[Q[U16]] => \"oops\"\n"
    "  fun f[M: Any val](): (U8 | String) iftype M <: P[P[U8]] => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (U16 | U32) => 42\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierGuardWithRepeatedIntersectionMemberAccepted)
{
  // A U32 has no method `i1`, so no type satisfies `M <: (I1 & I1 & I2)` and
  // `M <: U32` together.
  const char* src =
    "interface val I1\n"
    "  fun i1(): U8\n"
    "interface val I2\n"
    "  fun i2(): U8\n"
    "interface val I3\n"
    "  fun i3(): U8\n"
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3)\n"
    "  fun f[M: Any val](): String iftype M <: U32\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I2 & I3) => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: (I1 & I1 & I2) => 2\n"
    "  fun f[M: Any val](): String iftype M <: U32 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  DO(test_compile(src, "expr"));
}

TEST_F(TraitsTest, EarlierGuardImplyingNoBranchOfOrGuardRejected)
{
  // C's `M <: U32` guard implies neither branch of T's first guard.
  const char* src =
    "trait val T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16\n"
    "  fun f[M: Any val](): String iftype M <: (U32 | U64)\n"
    "  fun f[M: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 or M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U32 => 2\n"
    "  fun f[M: Any val](): String iftype M <: (U32 | U64) => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, EarlierGuardOnOtherAliasArgumentRejected)
{
  // Arr[U16] and Arr[U8] name different types.
  const char* src =
    "type Arr[X] is Array[X] val\n"
    "trait val T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Arr[U8]\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String)\n"
    "primitive C is T\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Arr[U8] => 1\n"
    "  fun f[M: Any val, N: Any val](): U8 iftype M <: Arr[U16] => 2\n"
    "  fun f[M: Any val, N: Any val](): String iftype N <: U16 => \"n\"\n"
    "  fun f[M: Any val, N: Any val](): (U8 | String) => 0\n";

  const char* errs[] = {"type does not implement its provides list", NULL};

  DO(test_expected_errors(src, "expr", errs));
}

// Tests for ponylang/ponyc#7836: inherited iftype method specialization
// simplification after type-argument substitution.

TEST_F(TraitsTest, InheritedIftypeTrueSpecializationOverriddenByLocalUnguarded)
{
  // On T1[U8], `A <: U8` evaluates to true, replacing T1's default so C1's
  // local unguarded `f()` overrides it and leaves a plain TK_FUN (not a
  // TK_METHODGROUP).
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"

    "class C1 is T1[U8]\n"
    "  fun f(): U8 => 2\n";

  TEST_COMPILE(src);

  ast_t* c1 = lookup_type("C1");
  ASSERT_NE(c1, nullptr);
  ast_t* f = ast_get(c1, stringtab(opt.strtab, "f"));
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(ast_id(f), TK_FUN);
  ASSERT_EQ(ast_id(ast_childidx(f, 5)), TK_NONE);
}

TEST_F(TraitsTest, InheritedIftypeAndGuardSimplifiedMatchesLocalSpecialization)
{
  // On T2[U8], `A <: U8 and B <: U8` simplifies to `B <: U8`. C2's local
  // `B <: U8` replaces it at its exact position behind `B <: U16`.
  const char* src =
    "trait T2[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: U16 => 10\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 and B <: U8 => 1\n"

    "class C2 is T2[U8]\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 2\n";

  DO(test_compile(src, "verify"));

  ast_t* c2 = lookup_type("C2");
  ASSERT_NE(c2, nullptr);
  ast_t* group = ast_get(c2, stringtab(opt.strtab, "f"));
  ASSERT_NE(group, nullptr);
  ASSERT_EQ(ast_id(group), TK_METHODGROUP);
  // default + B <: U16 + replaced B <: U8 (no duplicate 3rd specialization).
  ASSERT_EQ(ast_childcount(group), 3u);

  ast_t* spec1 = ast_sibling(ast_child(group));
  ASSERT_NE(spec1, nullptr);
  ast_t* g1 = ast_childidx(spec1, 5);
  ASSERT_EQ(ast_id(g1), TK_IFTYPEGUARD);
  ASSERT_EQ(ast_name(ast_childidx(ast_childidx(g1, 1), 1)),
    stringtab(opt.strtab, "U16"));

  ast_t* spec2 = ast_sibling(spec1);
  ASSERT_NE(spec2, nullptr);
  ast_t* g2 = ast_childidx(spec2, 5);
  ASSERT_EQ(ast_id(g2), TK_IFTYPEGUARD);
  ASSERT_EQ(ast_name(ast_childidx(ast_childidx(g2, 1), 1)),
    stringtab(opt.strtab, "U8"));
}

TEST_F(TraitsTest, InheritedIftypeOrGuardSimplifiedShadowedByLocal)
{
  // On T[String] with `B: (U8 | U16 | U32)`, `B <: String` is constructively
  // refuted to false, simplifying `B <: A val or B <: U8` to `B <: U8`. Local
  // `B <: (U8 | U16)` stays undecided and precedes/shadows the simplified
  // inherited `B <: U8`.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f[B: (U8 | U16 | U32)](): U8 => 0\n"
    "  fun f[B: (U8 | U16 | U32)](): U8 iftype B <: A val or B <: U8 => 1\n"

    "class C is T[String]\n"
    "  fun f[B: (U8 | U16 | U32)](): U8 iftype B <: (U8 | U16) => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeWithinInheritedShadowingDropsUnreachableSpec)
{
  // On T[(U8 | U16)], `B <: A val` (`B <: (U8 | U16)`) shadows `B <: U8`, so
  // `B <: U8` is dropped before C inherits it. C's local `B <: U8` therefore
  // precedes `B <: (U8 | U16)` and is reachable.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: A val => 1\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 2\n"

    "class C is T[(U8 | U16)]\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 3\n";

  DO(test_compile(src, "verify"));

  ast_t* c = lookup_type("C");
  ASSERT_NE(c, nullptr);
  ast_t* group = ast_get(c, stringtab(opt.strtab, "f"));
  ASSERT_NE(group, nullptr);
  ASSERT_EQ(ast_id(group), TK_METHODGROUP);
  // default + local `B <: U8` + inherited `B <: (U8 | U16)`.
  ASSERT_EQ(ast_childcount(group), 3u);

  ast_t* spec1 = ast_sibling(ast_child(group));
  ASSERT_NE(spec1, nullptr);
  ast_t* g1 = ast_childidx(spec1, 5);
  ASSERT_EQ(ast_id(g1), TK_IFTYPEGUARD);
  ASSERT_EQ(ast_id(ast_childidx(g1, 1)), TK_NOMINAL);
  ASSERT_EQ(ast_name(ast_childidx(ast_childidx(g1, 1), 1)),
    stringtab(opt.strtab, "U8"));

  ast_t* spec2 = ast_sibling(spec1);
  ASSERT_NE(spec2, nullptr);
  ast_t* g2 = ast_childidx(spec2, 5);
  ASSERT_EQ(ast_id(g2), TK_IFTYPEGUARD);
  ASSERT_EQ(ast_id(ast_childidx(g2, 1)), TK_UNIONTYPE);
}

TEST_F(TraitsTest, InheritedIftypeDiamondAndMultiLevelInheritance)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"

    "trait S1 is T[U8]\n"
    "trait S2 is T[U8]\n"
    "class Diamond is (S1 & S2)\n"

    "trait Trans1 is T[U8]\n"
    "trait Trans2 is Trans1\n"
    "class TransDiamond is (Trans2 & T[U8])\n"

    "trait SubLocal is T[U8]\n"
    "  fun f(): U8 => 2\n"
    "class CSubLocal is SubLocal\n"

    "trait SubParam[X: Any val] is T[X]\n"
    "class CSubParam is SubParam[U8]\n"
    "  fun f(): U8 => 3\n"

    "trait TOpt[A: Any val]\n"
    "  fun g[B: Any val](): U8\n"
    "  fun g[B: Any val](): U8 iftype A <: U8 and B <: U8 => 1\n"

    "trait DropPath is TOpt[U16]\n"
    "trait KeepPath is TOpt[U8]\n"
    "class SiblingKeep is (DropPath & KeepPath)\n"
    "  fun g[B: Any val](): U8 => 0\n"
    "  fun g[B: Any val](): U8 iftype B <: U8 => 2\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("Diamond"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("TransDiamond"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CSubLocal"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CSubParam"),
    stringtab(opt.strtab, "f"))), TK_FUN);

  ast_t* sib = ast_get(lookup_type("SiblingKeep"),
    stringtab(opt.strtab, "g"));
  ASSERT_EQ(ast_id(sib), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(sib), 2u);
}

TEST_F(TraitsTest, InheritedIftypeSubtraitAbstractDiscardsPromotedBody)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"

    "trait SubAbs is T[U8]\n"
    "  fun f(): U8\n"

    "class MissingBody is SubAbs\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeConcreteBodiesAccepted)
{
  // Abstract default satisfied by concrete true spec; abstract false spec
  // dropped.
  const char* src =
    "trait TAbsDef[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "class C1 is TAbsDef[U8]\n"

    "trait TAbsFalse[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8\n"
    "class C2 is TAbsFalse[U16]\n";

  DO(test_compile(src, "verify"));

  // The abstract true spec replaces the dead wider default, so the signatures
  // agree, and only TImpl's body conflicts with it.
  for(const char* provides :
    {"(TWiderDead[U8] & TImpl)", "(TImpl & TWiderDead[U8])"})
  {
    TearDown();
    SetUp();
    std::string dead_src = std::string(
      "trait TWiderDead[A: Any val]\n"
      "  fun f(): (U8 | String) => \"dead\"\n"
      "  fun f(): U8 iftype A <: U8\n"
      "trait TImpl\n"
      "  fun f(): U8 => 2\n"
      "class C3 is ") + provides + "\n";
    const char* errs[] = {BODY_AND_NO_BODY("f"), NULL};
    DO(test_expected_errors(dead_src.c_str(), "verify", errs));
  }
}

TEST_F(TraitsTest, InheritedIftypeAbstractTrueSpecRequiresBody)
{
  const char* src =
    "trait TAbsTrue[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8\n"
    "class CBad is TAbsTrue[U8]\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeMultiTraitAmbiguityWithOtherTraitRejected)
{
  // T1's default is abstract so the ambiguity comes solely from T1[U8]'s
  // promoted true specialization colliding with T2's body.
  const char* bad_src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "trait T2\n"
    "  fun f(): U8 => 2\n"
    "class CAmbig is (T1[U8] & T2)\n";

  const char* errs[] = {
    "multiple possible bodies for method f, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(bad_src, "traits", errs));

  // Counterfactual: on T1[U16], the false specialization drops, so T2's body
  // conflicts with T1's abstract default instead.
  const char* false_src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "trait T2\n"
    "  fun f(): U8 => 2\n"
    "class CAbstract is (T1[U16] & T2)\n";

  TearDown();
  SetUp();
  const char* false_errs[] = {BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(false_src, "verify", false_errs));
}

TEST_F(TraitsTest, InheritedIftypeMultiTraitSameTraitDifferentInstAmbiguousA)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "class CAmbigA is (T1[U8] & T1[U16])\n";

  const char* errs[] = {
    "multiple possible bodies for method f, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeMultiTraitSameTraitDifferentInstAmbiguousB)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "class CAmbigB is (T1[U16] & T1[U8])\n";

  const char* errs[] = {
    "multiple possible bodies for method f, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeInterfaceGuardPostTraitsAndDeclOrder)
{
  // C is declared before D, which inherits `x()` from ProvidesX; CSelf
  // provides ProvidesX for its own guard. Using an abstract default on T
  // ensures C and CSelf only compile if the `A <: HasX` specialization
  // simplifies to true and supplies the body.
  const char* forward_src =
    "interface HasX\n"
    "  fun x(): U8\n"

    "trait T[A]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: HasX => 1\n"

    "class C is T[D]\n"

    "trait ProvidesX\n"
    "  fun x(): U8 => 7\n"

    "class D is ProvidesX\n"

    "class CSelf is (T[CSelf] & ProvidesX)\n";

  DO(test_compile(forward_src, "verify"));

  ast_t* c = lookup_type("C");
  ASSERT_NE(c, nullptr);
  ASSERT_EQ(ast_id(ast_get(c, stringtab(opt.strtab, "f"))), TK_FUN);

  ast_t* cself = lookup_type("CSelf");
  ASSERT_NE(cself, nullptr);
  ASSERT_EQ(ast_id(ast_get(cself, stringtab(opt.strtab, "f"))), TK_FUN);

  // Non-cyclic mutually referencing A is TA[B] and B is TB[A] compiles in
  // both declaration orders when IB.h and IA.m are satisfied. Abstract
  // defaults ensure both guards promote to true.
  const char* mutual1_src =
    "interface IA\n"
    "  fun m(): U8\n"
    "interface IB\n"
    "  fun h(): U8\n"

    "trait TA[X]\n"
    "  fun m(): U8\n"
    "  fun m(): U8 iftype X <: IB => 1\n"

    "trait TB[Y]\n"
    "  fun h(): U8 => 0\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype Y <: IA => 1\n"

    "class A is TA[B]\n"
    "class B is TB[A]\n";

  DO(test_compile(mutual1_src, "verify"));

  ast_t* a1 = lookup_type("A");
  ast_t* b1 = lookup_type("B");
  ASSERT_NE(a1, nullptr);
  ASSERT_NE(b1, nullptr);
  ASSERT_EQ(ast_id(ast_get(a1, stringtab(opt.strtab, "m"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(b1, stringtab(opt.strtab, "k"))), TK_FUN);

  const char* mutual2_src =
    "interface IA\n"
    "  fun m(): U8\n"
    "interface IB\n"
    "  fun h(): U8\n"

    "trait TA[X]\n"
    "  fun m(): U8\n"
    "  fun m(): U8 iftype X <: IB => 1\n"

    "trait TB[Y]\n"
    "  fun h(): U8 => 0\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype Y <: IA => 1\n"

    "class B is TB[A]\n"
    "class A is TA[B]\n";

  DO(test_compile(mutual2_src, "verify"));

  ast_t* a2 = lookup_type("A");
  ast_t* b2 = lookup_type("B");
  ASSERT_NE(a2, nullptr);
  ASSERT_NE(b2, nullptr);
  ASSERT_EQ(ast_id(ast_get(a2, stringtab(opt.strtab, "m"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(b2, stringtab(opt.strtab, "k"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeTransitiveSelfCycleRejectedOrderA)
{
  const char* src =
    "interface HasF\n"
    "  fun f(): U8\n"

    "trait Base[X]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: HasF => 1\n"

    "trait Sub is Base[A]\n"
    "class A is Sub\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeTransitiveSelfCycleRejectedOrderB)
{
  const char* src =
    "interface HasF\n"
    "  fun f(): U8\n"

    "class A is Sub\n"
    "trait Sub is Base[A]\n"

    "trait Base[X]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: HasF => 1\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest,
  InheritedIftypeEarlierSpecAgainstPromotedDefaultDirectRejected)
{
  // C[U8]'s `A <: U8` promotes to effective default returning U8, but its
  // earlier `B <: U8` returns (U8 | String), which would run instead of I's
  // U8 method for f[U8]().
  const char* src =
    "interface val I\n"
    "  fun f[B: Any val](): U8\n"

    "primitive C[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) => \"d\"\n"
    "  fun f[B: Any val](): (U8 | String) iftype B <: U8 => \"oops\"\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U8]\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));

  // Counterfactual: when the earlier `B <: U8` returns U8, C[U8] <: I holds.
  const char* ok_src =
    "interface val I\n"
    "  fun f[B: Any val](): U8\n"

    "primitive C[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) => \"d\"\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 2\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C[U8]\n";

  TEST_COMPILE(ok_src);
}

TEST_F(TraitsTest,
  InheritedIftypeEarlierSpecAgainstPromotedDefaultIsectRejected)
{
  const char* src =
    "interface val I\n"
    "  fun f[B: Any val](): U8\n"

    "trait val Other\n"
    "  fun other(): U8 => 0\n"

    "trait val C[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) => \"d\"\n"
    "  fun f[B: Any val](): (U8 | String) iftype B <: U8 => \"oops\"\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "primitive P\n"
    "  fun apply(x: (C[U8] & Other)) =>\n"
    "    let i: I = x\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));

  // Positive intersection counterfactual: with compatible earlier spec,
  // `(C[U8] & Other) <: I` compiles.
  const char* ok_src =
    "interface val I\n"
    "  fun f[B: Any val](): U8\n"
    "  fun other(): U8\n"

    "trait val Other\n"
    "  fun other(): U8 => 0\n"

    "trait val C[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) => \"d\"\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 2\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "primitive P\n"
    "  fun apply(x: (C[U8] & Other)) =>\n"
    "    let i: I = x\n";

  TEST_COMPILE(ok_src);
}

TEST_F(TraitsTest, InheritedIftypeNonMonotoneFlipRejected)
{
  // Non-monotone check boundary soundness test (see "Finite recursive
  // subtyping terminates without an arbitrary depth limit, and indeterminate
  // checks are compile errors" in design/PONY_LANGUAGE_DESIGN.md): evaluating
  // Flip.f's guard under FlipI's `A: Flip` re-enters `Flip <: FlipI` across
  // a non-monotone check boundary and must be rejected.
  const char* flip_src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "primitive P\n"
    "  fun apply(x: Flip) =>\n"
    "    let i: FlipI = x\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "cannot decide iftype specialization guard for method 'f'",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(flip_src, "expr", errs, frames));

  // Counterfactual: when FlipI's method parameter constraint does not re-enter
  // `Flip <: FlipI`, Flip <: FlipI holds.
  const char* ok_src =
    "class Other\n"
    "interface FlipI\n"
    "  fun f[A: Other](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): U8 => 0\n"

    "primitive P\n"
    "  fun apply(x: Flip) =>\n"
    "    let i: FlipI = x\n";

  TEST_COMPILE(ok_src);
}

TEST_F(TraitsTest, InheritedIftypeReflexiveSelfGuardInterfaceAccepted)
{
  const char* refl_src =
    "class Foo\n"
    "interface SelfI\n"
    "  fun f[A: SelfI](): U8\n"
    "  fun f[A: SelfI](): U8 iftype A <: SelfI\n"

    "interface GenSelfI[X]\n"
    "  fun f[A: GenSelfI[X]](): U8\n"
    "  fun f[A: GenSelfI[X]](): U8 iftype A <: GenSelfI[X]\n"

    "primitive P\n"
    "  fun apply[X](x: SelfI, g: GenSelfI[X],\n"
    "    g_eq: GenSelfI[(Foo val | Foo box)]) =>\n"
    "    let i: SelfI = x\n"
    "    let gi: GenSelfI[X] = g\n"
    "    let geq: GenSelfI[Foo box] = g_eq\n";

  TEST_COMPILE(refl_src);
}

TEST_F(TraitsTest, InheritedIftypeSubtypeReevalUnderSupertypeConstraint)
{
  // C has wider method typeparam constraint `[B: Any val]` with
  // `iftype B <: U8 => 1`; I has `[B: U8](): U8`. Re-evaluating C's guard
  // under I's constraint simplifies `B <: U8` to true, satisfying I.
  const char* src =
    "interface val I\n"
    "  fun f[B: U8](): U8\n"

    "primitive C\n"
    "  fun f[B: Any val](): (U8 | String) => \"s\"\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 1\n"

    // Chained method type parameters `[B: X val, D: B val]` on IChain[U8]:
    // KChain has no specialization, proving IChain[U8] simplified `D <: U8`.
    "interface val IChain[X: Any val]\n"
    "  fun f[B: X val, D: B val](): U8\n"
    "  fun f[B: X val, D: B val](): U8 iftype D <: U8\n"

    "primitive KChain[X: Any val]\n"
    "  fun f[B: X val, D: B val](): U8 => 0\n"

    // Open A: Any val with `fun f[B: X val](): U8 iftype B <: X val` on
    // IOpen[A].
    "interface val IOpen[X: Any val]\n"
    "  fun f[B: X val](): U8\n"
    "  fun f[B: X val](): U8 iftype B <: X val\n"

    "primitive KOpen[X: Any val]\n"
    "  fun f[B: X val](): U8 => 0\n"

    "primitive P\n"
    "  fun apply[A: Any val]() =>\n"
    "    let i: I = C\n"
    "    let ic: IChain[U8] = KChain[U8]\n"
    "    let io: IOpen[A] = KOpen[A]\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, InheritedIftypeOpenEphemeralAndExactEphMatching)
{
  // `#send^` and `#any^` require ephemerality only for capabilities that
  // include iso or trn, while exact-ephemerality matching distinguishes
  // `iso^` from `iso`.
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_VAL, TK_NONE, TK_CAP_SEND,
    TK_EPHEMERAL));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_TAG, TK_NONE, TK_CAP_SEND,
    TK_EPHEMERAL));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_ISO, TK_NONE, TK_CAP_SEND,
    TK_EPHEMERAL));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_ISO, TK_EPHEMERAL, TK_CAP_SEND,
    TK_EPHEMERAL));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_REF, TK_NONE, TK_CAP_ANY,
    TK_EPHEMERAL));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_TRN, TK_NONE, TK_CAP_ANY,
    TK_EPHEMERAL));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_ISO, TK_EPHEMERAL,
    TK_ISO, TK_NONE));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_ISO, TK_NONE,
    TK_ISO, TK_EPHEMERAL));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_ISO, TK_EPHEMERAL,
    TK_ISO, TK_EPHEMERAL));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_TRN, TK_EPHEMERAL,
    TK_TRN, TK_NONE));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_TRN, TK_EPHEMERAL,
    TK_TRN, TK_EPHEMERAL));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_VAL, TK_NONE,
    TK_VAL, TK_NONE));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_VAL, TK_NONE,
    TK_CAP_SEND, TK_EPHEMERAL));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_ISO, TK_NONE,
    TK_CAP_SEND, TK_EPHEMERAL));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_ISO, TK_EPHEMERAL,
    TK_CAP_SEND, TK_EPHEMERAL));
  ASSERT_FALSE(is_cap_sub_cap_constraint(TK_CAP_ANY, TK_EPHEMERAL,
    TK_CAP_ANY, TK_NONE));
  ASSERT_TRUE(is_cap_sub_cap_constraint(TK_CAP_ANY, TK_EPHEMERAL,
    TK_CAP_ANY, TK_EPHEMERAL));

  // Open `A <: Any iso^` and `ViewFooEph[X] <: Foo iso^` remain undecided,
  // while `Array[X] ref <: Any val` is constructively refuted to false.
  const char* undecided_eph_src =
    "class Foo\n"
    "type ViewFooEph[X: Any #read] is X->Foo iso^\n"

    "trait T1[A: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Any iso^ => 1\n"

    "class C1[X: Any #any*] is T1[X]\n"

    "trait T2[A: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Foo iso^ => 1\n"

    "class C2[X: Con #read] is T2[ViewFooEph[X]]\n"

    "trait T3[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"

    "class C3[X: Any #any] is T3[Array[X] ref]\n";

  TEST_COMPILE(undecided_eph_src);

  ast_t* c1 = lookup_type("C1");
  ASSERT_NE(c1, nullptr);
  ASSERT_EQ(ast_id(ast_get(c1, stringtab(opt.strtab, "f"))),
    TK_METHODGROUP);

  ast_t* c2 = lookup_type("C2");
  ASSERT_NE(c2, nullptr);
  ASSERT_EQ(ast_id(ast_get(c2, stringtab(opt.strtab, "f"))),
    TK_METHODGROUP);

  ast_t* c3 = lookup_type("C3");
  ASSERT_NE(c3, nullptr);
  ASSERT_EQ(ast_id(ast_get(c3, stringtab(opt.strtab, "f"))), TK_FUN);

  // Abstract default on TRecAbs ensures CRecU8 compiles only when `U8 <: Rec`
  // promotes to true.
  const char* rec_alias_src =
    "type Rec is (U8 | Array[Rec] val)\n"

    "trait TRec[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Rec => 1\n"

    "trait TRecAbs[A: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: Rec => 1\n"

    "class CRec[X: Any val] is TRec[X]\n"
    "class CRecU8 is TRecAbs[U8]\n";

  DO(test_compile(rec_alias_src, "verify"));

  ast_t* crec = lookup_type("CRec");
  ASSERT_NE(crec, nullptr);
  ASSERT_EQ(ast_id(ast_get(crec, stringtab(opt.strtab, "f"))),
    TK_METHODGROUP);

  ast_t* crecu8 = lookup_type("CRecU8");
  ASSERT_NE(crecu8, nullptr);
  ASSERT_EQ(ast_id(ast_get(crecu8, stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeMultipleAndNarrowingsAndTypeReference)
{
  // Multiple AND clauses narrowing the same type parameter + A.create()
  // TK_REFERENCE in both a fully promoted specialization (C) and a partially
  // simplified open-type-parameter specialization (COpen).
  const char* src =
    "interface val HasCreate\n"
    "  new val create()\n"

    "interface val HasV\n"
    "  fun val v(): U8\n"

    "primitive PVal\n"
    "  new create() => None\n"
    "  fun val v(): U8 => 42\n"

    "trait T[A: HasCreate]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: PVal and A <: HasV =>\n"
    "    A.create().v()\n"

    "class C is T[PVal]\n"

    "trait TOpen[A: HasCreate, B: HasCreate]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: PVal and B <: HasV =>\n"
    "    let _ = B.create().v()\n"
    "    A.create().v()\n"

    "class COpen[X: HasCreate] is TOpen[PVal, X]\n";

  DO(test_compile(src, "verify"));

  ast_t* c = lookup_type("C");
  ASSERT_NE(c, nullptr);
  ASSERT_EQ(ast_id(ast_get(c, stringtab(opt.strtab, "f"))), TK_FUN);

  ast_t* copen = lookup_type("COpen");
  ASSERT_NE(copen, nullptr);
  ast_t* copen_f = ast_get(copen, stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(copen_f), TK_METHODGROUP);
  ast_t* copen_spec = ast_sibling(ast_child(copen_f));
  ASSERT_NE(copen_spec, nullptr);
  ASSERT_EQ(ast_id(ast_childidx(copen_spec, 5)), TK_IFTYPEGUARD);
}

TEST_F(TraitsTest, InheritedIftypeNoallocInterfaceAndObjectLiteral)
{
  const char* good_src =
    "trait val TNoAlloc[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun \\noalloc\\ f(): U8 iftype A <: U8 => 1\n"

    "interface val INoAlloc is TNoAlloc[U16]\n"
    "primitive PNoAlloc is INoAlloc\n"

    "interface val ValMaker\n"
    "  fun make(): U8\n"

    "trait TLambda[A: Any val]\n"
    "  fun make(): ValMaker =>\n"
    "    object val is ValMaker\n"
    "      fun make(): U8 => 0\n"
    "    end\n"
    "  fun make(): ValMaker iftype A <: U8 =>\n"
    "    object val is ValMaker\n"
    "      fun make(): U8 => 1\n"
    "    end\n"

    "class CLambda is TLambda[U8]\n";

  DO(test_compile(good_src, "verify"));

  const char* bad_src =
    "trait val TNoAlloc[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun \\noalloc\\ f(): U8 iftype A <: U8 => 1\n"

    "interface val IBadNoAlloc is TNoAlloc[U8]\n";

  const char* errs[] = {
    "interface IBadNoAlloc inherits the 'noalloc' method f, "
    "but interfaces can't have 'noalloc' methods",
    NULL
  };
  DO(test_expected_errors(bad_src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeRefuteTupleAndEmptyInterfaceSoundness)
{
  // Tuples subtype empty interfaces such as Any when every element does.
  // `(X, U8) <: Any val` must stay undecided (TK_METHODGROUP), whereas
  // `(X, Foo ref) <: Any val` and `(X, U8) <: NonEmpty val` refute to false
  // (TK_FUN).
  const char* src =
    "class Foo\n"
    "interface val Empty\n"
    "interface val NonEmpty\n"
    "  fun g(): U8\n"

    "trait TAny[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"

    "trait TEmpty[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Empty => 1\n"

    "trait TNonEmpty[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: NonEmpty => 1\n"

    "class CKeepAny[X: Any #any] is TAny[(X, U8)]\n"
    "class CKeepEmpty[X: Any #any] is TEmpty[(X, U8)]\n"
    "class CDropCap[X: Any #any] is TAny[(X, Foo ref)]\n"
    "class CDropNonEmpty[X: Any #any] is TNonEmpty[(X, U8)]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepAny"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepEmpty"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropCap"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropNonEmpty"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeRefuteBareTupleSoundness)
{
  // Tuple decomposition runs before bare-vs-non-bare checks.
  const char* src =
    "trait TTuplePair[P: Any #any, Q: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype (P, Q) <: (U8, U16) => 1\n"

    "trait TBareTupleRight[P: Any #any, Q: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype (P, Q) <: (@{(): U8}, U8) => 1\n"

    "class CKeepTuplePair[X: Any #any] is TTuplePair[X, U16]\n"
    "class CDropTupleElem[X: Any #any] is TTuplePair[X, U8]\n"
    "class CDropTupleBare[X: Any #any] is TBareTupleRight[X, U8]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepTuplePair"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropTupleElem"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropTupleBare"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeRefuteConcreteCapSetAndInvariantTypeArgs)
{
  const char* src =
    "interface IFoo\n"
    "  fun g(): U8\n"

    "class Foo\n"
    "  fun g(): U8 => 0\n"

    "trait TConcAbs[A: Foo #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: IFoo val => 1\n"

    "trait TInvEq[P: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype P <: Array[Foo box] ref => 1\n"

    "trait TInvBad[P: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype P <: Array[Foo val] ref => 1\n"

    "trait TUnsatIsect[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: (U8 & String) => 1\n"

    "class CKeepConcAbs[X: Foo #any] is TConcAbs[X]\n"
    "class CKeepInvEq[X: Any #any] is TInvEq[Array[(Foo val | X)] ref]\n"
    "class CDropInvBad[X: Any #any] is TInvBad[Array[(Foo ref | X)] ref]\n"
    "class CDropUnsatIsect[X: Any val] is TUnsatIsect[X]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepConcAbs"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepInvEq"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropInvBad"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropUnsatIsect"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeCompoundSimplifiesBeforeWithinTraitShadowing)
{
  // On T[String] with `B: (U8 | U16)`, spec 2's `(B <: A val) or (B <: U8)`
  // simplifies to `B <: U8` before within-trait shadowing checks it against
  // spec 1 (`B <: U8`), so spec 2 is dropped instead of surviving as a
  // duplicate.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f[B: (U8 | U16)](): U8 => 0\n"
    "  fun f[B: (U8 | U16)](): U8 iftype B <: U8 => 1\n"
    "  fun f[B: (U8 | U16)](): U8 iftype B <: A val or B <: U8 => 2\n"

    "class C is T[String]\n"
    "  fun f[B: (U8 | U16)](): U8 iftype B <: U8 => 3\n";

  DO(test_compile(src, "verify"));

  ast_t* c = lookup_type("C");
  ASSERT_NE(c, nullptr);
  ast_t* f = ast_get(c, stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(f), TK_METHODGROUP);
  // Only the default and one `B <: U8` specialization survive.
  ASSERT_EQ(ast_childcount(f), 2u);
}

TEST_F(TraitsTest, InheritedIftypeCompoundFourValuedAndMultiClause)
{
  // Abstract defaults on TAbsorbTrue and TAbsorbTrueRev prove the guards
  // promote to true.
  const char* src =
    "interface HasF\n"
    "  fun f(): U8\n"

    "trait TMulti[A: Any val]\n"
    "  fun f[B: Any val, C: Any val](): U8 => 0\n"
    "  fun f[B: Any val, C: Any val](): U8\n"
    "    iftype A <: U8 and B <: U8 and C <: U16 => 1\n"

    "class CAnd2 is TMulti[U8]\n"

    "trait TOr3[A: Any val]\n"
    "  fun g[B: (U8 | U16 | U32)](b: B): (U8 | U16 | U32 | A val) => b\n"
    "  fun g[B: (U8 | U16 | U32)](b: B): (U8 | U16 | A val)\n"
    "    iftype B <: U8 or B <: A val or B <: U16 => b\n"

    "class COr2 is TOr3[String]\n"

    "trait TAbsorb[X, A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: String and X <: HasF\n"

    "class CAbsorbFalse is TAbsorb[CAbsorbFalse, U8]\n"

    "trait TAbsorbRev[X, A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: HasF and A <: String\n"

    "class CAbsorbFalseRev is TAbsorbRev[CAbsorbFalseRev, U8]\n"

    "trait TAbsorbTrue[X]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Any ref or X <: HasF => 1\n"

    "class CAbsorbTrue is TAbsorbTrue[CAbsorbTrue]\n"

    "trait TAbsorbTrueRev[X]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: HasF or X <: Any ref => 1\n"

    "class CAbsorbTrueRev is TAbsorbTrueRev[CAbsorbTrueRev]\n";

  DO(test_compile(src, "verify"));

  ast_t* cand = ast_get(lookup_type("CAnd2"), stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(cand), TK_METHODGROUP);
  ast_t* cand_g = ast_childidx(ast_sibling(ast_child(cand)), 5);
  ASSERT_EQ(ast_id(cand_g), TK_IFTYPEGUARD_AND);
  ASSERT_EQ(ast_childcount(cand_g), 2u);

  ast_t* cor = ast_get(lookup_type("COr2"), stringtab(opt.strtab, "g"));
  ASSERT_EQ(ast_id(cor), TK_METHODGROUP);
  ast_t* cor_g = ast_childidx(ast_sibling(ast_child(cor)), 5);
  ASSERT_EQ(ast_id(cor_g), TK_IFTYPEGUARD_OR);
  ASSERT_EQ(ast_childcount(cor_g), 2u);
  ast_t* cor_store = ast_childidx(ast_child(cor_g), 2);
  ASSERT_NE(cor_store, nullptr);
  ast_t* cor_narrowed = ast_child(cor_store);
  ASSERT_NE(cor_narrowed, nullptr);
  ast_t* cor_c = ast_childidx(cor_narrowed, 1);
  ASSERT_EQ(ast_id(cor_c), TK_ISECTTYPE);
  ast_t* cor_union = ast_childidx(cor_c, 1);
  ASSERT_EQ(ast_id(cor_union), TK_UNIONTYPE);
  ASSERT_EQ(ast_childcount(cor_union), 2u);

  ASSERT_EQ(ast_id(ast_get(lookup_type("CAbsorbFalse"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CAbsorbFalseRev"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CAbsorbTrue"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CAbsorbTrueRev"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeSpecializationOverLoneProviderReportedOnce)
{
  // T has no unguarded `f`, so ponyc reports T. Sub lists T, so Sub stops
  // before its own check, and ponyc doesn't report Sub's specialization.
  const char* local_src =
    "trait T[A: Any val]\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 1\n"

    "trait Sub[A: Any val] is T[A]\n"
    "  fun f[B: Any val](): U8 iftype B <: U16 => 2\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method",
    NULL
  };
  DO(test_expected_errors(local_src, "traits", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  ASSERT_EQ((size_t)2, e->line);
}

TEST_F(TraitsTest, InheritedIftypeTwoLoneProvidersReportedAtEach)
{
  const char* two_trait_src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 1\n"

    "trait T2[A: Any val]\n"
    "  fun f[B: Any val](): U8 iftype B <: U16 => 2\n"

    "trait Sub[A: Any val] is (T1[A] & T2[A])\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method",
    "'f' has an iftype specialization but no default method",
    NULL
  };
  DO(test_expected_errors(two_trait_src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeMultiTraitMatchingSimplifiedSpecs)
{
  // T1[U8]'s `A <: U8 and B <: U8` simplifies to `B <: U8` and merges with
  // T2's abstract `B <: U8` specialization.
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 and B <: U8 => 1\n"

    "trait T2\n"
    "  fun f[B: Any val](): U8\n"
    "  fun f[B: Any val](): U8 iftype B <: U8\n"

    "trait C is (T1[U8] & T2)\n";

  DO(test_compile(src, "verify"));

  ast_t* f = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(f), 2u);
}

TEST_F(TraitsTest, InheritedIftypeStructuralMismatchBeatsIndeterminateGuard)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](x: U8): U8\n"
    "  fun f[A: Flip](x: U8): U8 iftype A <: FlipI\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 => 0\n"

    "primitive P\n"
    "  fun apply(x: Flip) =>\n"
    "    let i: FlipI = x\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "methods have a different number of parameters",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedIftypeSameTraitDifferentInstDistinctSpecs)
{
  // The guards are `B <: U8` and `B <: U16`. C's unguarded method doesn't
  // replace them.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f[B: Any val](): U8\n"
    "  fun f[B: Any val](): U8 iftype B <: A val => 1\n"

    "trait Mid[A: Any val] is T[A]\n"

    "class C is (T[U8] & T[U16])\n"
    "  fun f[B: Any val](): U8 => 0\n"

    "class CMid is (Mid[U8] & Mid[U16])\n"
    "  fun f[B: Any val](): U8 => 0\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeRefuteAliasedTypeparamIsoTrn)
{
  // `(iso^)! = iso` and `(trn^)! = trn`, so A! can be an iso or a trn only when
  // A's constraint permits iso^ or trn^.
  const char* src =
    "trait TIso[A: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A! <: Any iso => 1\n"

    "trait TTrn[A: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A! <: Any trn => 1\n"

    "class CKeepIso[X: Any #any*] is TIso[X]\n"
    "class CKeepTrn[X: Any #any*] is TTrn[X]\n"
    "class CDropAnyIso[X: Any #any] is TIso[X]\n"
    "class CDropAnyTrn[X: Any #any] is TTrn[X]\n"
    "class CDropIso[X: Any val] is TIso[X]\n"
    "class CDropTrn[X: Any val] is TTrn[X]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepIso"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepTrn"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropAnyIso"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropAnyTrn"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropIso"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropTrn"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeRefuteTypeparamCapSeriesAndArrowEphVal)
{
  // Outer `^`/`!` apply after capability adaptation; `box->Y^` keeps
  // ephemeral-val adaptation, and `box->(X, Foo ref)` distributes over tuples.
  const char* src =
    "class Foo\n"
    "type Id[T: Any #any] is T\n"

    "trait TFooIsoEph[A: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Foo iso^ => 1\n"

    "trait TFooIso[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Foo iso => 1\n"

    "trait TInnerAliased[A: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A! <: Foo iso^ => 1\n"

    "trait TVal[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"

    "class CKeepCapSeriesEph[Y: Any #any] is TFooIsoEph[Id[Y] iso^]\n"
    "class CDropCapSeriesConvIsoEph[Y: Any #any] is TFooIsoEph[Id[Y] iso]\n"
    "class CDropCapSeriesAliasedIso[Y: Any #any] is TFooIso[Id[Y] iso!]\n"
    "class CDropCapSeriesAliasedEph[Y: Any #any] is TFooIsoEph[Id[Y] iso!]\n"
    "class CKeepArrowEphVal[Y: Any #any] is TVal[box->Y^]\n"
    "class CDropArrowDistTuple[X: Any #any] is TVal[box->(X, Foo ref)]\n"
    "class CReifyEphArg[Y: Any #any] is TInnerAliased[Y^]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepCapSeriesEph"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropCapSeriesConvIsoEph"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropCapSeriesAliasedIso"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropCapSeriesAliasedEph"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepArrowEphVal"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropArrowDistTuple"),
    stringtab(opt.strtab, "f"))), TK_FUN);

  // An aliased Y^ is never a Foo iso^.
  ASSERT_EQ(ast_id(ast_get(lookup_type("CReifyEphArg"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeRefuteBareLambdaAndPointerAlias)
{
  // Bare lambda parameter refutation consumes parameter types like subtyping
  // (reached via Array's invariant bare-lambda type argument). A bare type is
  // no pointer, whatever the type argument of the pointer is.
  const char* src =
    "class Foo\n"
    "type OpenPtr[Y: Any #any] is Pointer[Y] tag\n"

    "trait TBareArr[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Array[@{(Foo iso): None}] ref => 1\n"

    "trait TPtrAlias[Y: Any #any]\n"
    "  fun f[B: @{(Y): None}](): U8 => 0\n"
    "  fun f[B: @{(Y): None}](): U8 iftype B <: OpenPtr[Y] => 1\n"

    "class CKeepBare[X: Any iso] is TBareArr[Array[@{(X): None}] ref]\n"
    "class CDropBareArity[X: Any #any] is"
    "  TBareArr[Array[@{(X, U8): None}] ref]\n"
    "class CDropBareRet[X: Any #any] is TBareArr[Array[@{(X): U8}] ref]\n"
    "class CDropOpenPtr[Y: Any #any] is TPtrAlias[Y]\n"
    "class CDropClosedPtr is TPtrAlias[U8]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepBare"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropBareArity"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropBareRet"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropOpenPtr"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropClosedPtr"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeLocalCapMismatchBeatsIndetMember)
{
  // When receiver capability fails (`Flip box` vs `FlipI ref`), subtyping
  // returns false on the capability mismatch without descending into Flip's
  // indeterminate member check, so `Flip box <: FlipI ref` simplifies to false
  // instead of an indeterminate-guard error.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[A: Any #any]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype A <: FlipI ref\n"

    "class C is T[Flip box]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("C"),
    stringtab(opt.strtab, "g"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeAmbiguousTraitMethodNotCheckedForShadowing)
{
  // A subtrait inheriting an ambiguous method from two parent traits does not
  // declare that method locally, so parameters of the ambiguous method must
  // not be checked for shadowing against the subtrait's own members.
  const char* src =
    "trait T1\n"
    "  fun f(x: U8): U8 => x\n"

    "trait T2\n"
    "  fun f(x: U8): U8 => x + 1\n"

    "trait Sub is (T1 & T2)\n"
    "  fun x(): U8 => 0\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedIftypeTwoEntityMutualCycleRejectedOrderA)
{
  const char* src =
    "interface HasF\n"
    "  fun f(): U8\n"

    "trait TA[X]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: HasF => 1\n"

    "trait TB[Y]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Y <: HasF => 1\n"

    "class A is TA[B]\n"
    "class B is TB[A]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeTwoEntityMutualCycleRejectedOrderB)
{
  const char* src =
    "interface HasF\n"
    "  fun f(): U8\n"

    "trait TA[X]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: HasF => 1\n"

    "trait TB[Y]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Y <: HasF => 1\n"

    "class B is TB[A]\n"
    "class A is TA[B]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeObjectLiteralWithGroup)
{
  // An object literal overrides the unguarded method of an inherited group,
  // or inherits an abstract unguarded method and a specialization that
  // provides it for its type argument.
  const char* src =
    "trait val TObj[A: Any val]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype A <: U8 => 1\n"

    "trait val TObjAbs[A: Any val]\n"
    "  fun g(): U8\n"
    "  fun g(): U8 iftype A <: U8 => 1\n"

    "primitive Maker\n"
    "  fun make(): TObj[U8] =>\n"
    "    object val is TObj[U8]\n"
    "      fun g(): U8 => 2\n"
    "    end\n"
    "  fun make_abs(): TObjAbs[U8] =>\n"
    "    object val is TObjAbs[U8]\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedIftypeIsectIndetResolvedByOtherMember)
{
  // In `(Flip & Other) <: FlipI`, Flip's member check is indeterminate, but
  // Other satisfies FlipI so the intersection subtype succeeds. Without Other,
  // `(Flip & Unrelated) <: FlipI` is rejected.
  const char* ok_src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "trait Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait Other\n"
    "  fun f[A: Flip](): U8 => 0\n"

    "primitive P\n"
    "  fun apply(x: (Flip & Other)) =>\n"
    "    let i: FlipI = x\n";

  DO(test_compile(ok_src, "verify"));

  const char* bad_src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "trait Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait Unrelated\n"
    "  fun g(): U8 => 0\n"

    "primitive P\n"
    "  fun apply(x: (Flip & Unrelated)) =>\n"
    "    let i: FlipI = x\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "(Flip ref & Unrelated ref) is not a subtype of FlipI ref^: cannot decide "
      "iftype specialization guard for method 'f', or whether the subtype's "
      "method and the supertype's are ever chosen for the same types",
    "no element of (Flip ref & Unrelated ref) is a subtype of FlipI ref",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(bad_src, "expr", errs, frames));
}

TEST_F(TraitsTest, InheritedIftypeVerifyIndeterminateShadowingRejected)
{
  // When comparing a local specialization guard against an inherited
  // specialization guard in verify hits a non-monotone check boundary
  // (`Flip <: FlipI`), verify rejects the specialization with an
  // indeterminate shadowing error.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T\n"
    "  fun g[B: Any ref](): U8 => 0\n"
    "  fun g[B: Any ref](): U8 iftype B <: Flip => 2\n"

    "class Checker is T\n"
    "  fun g[B: Any ref](): U8 iftype B <: FlipI => 1\n";

  const char* errs[] = {
    "cannot decide whether a previous guard shadows this specialization",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeTupleAgainstInterfaceWithMembers)
{
  // PM provides HasM's method, so an element of the tuple can be a HasM. A
  // tuple is a subtype of an interface only when the interface is empty and
  // each element is a subtype of it. HasM and Later have a method, so a tuple
  // is never one of them, and the specialization is dropped. LaterEmpty has
  // none, so (X, PM) can be one, and the specialization stays. Later and
  // LaterEmpty are declared after their users.
  const char* src =
    "interface val HasM\n"
    "  fun m(): U8\n"
    "primitive PM\n"
    "  fun m(): U8 => 0\n"

    "trait TTuple[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: HasM => 1\n"
    "class COpen[X: Any #any] is TTuple[(X, PM)]\n"

    "trait TAfter[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Later => 1\n"
    "class CAfter[X: Any #any] is TAfter[(X, PM)]\n"

    "trait TAfterEmpty[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: LaterEmpty => 1\n"
    "class CAfterEmpty[X: Any #any] is TAfterEmpty[(X, PM)]\n"

    "interface val Later is HasM\n"
    "interface val LaterEmpty is EmptyBase\n"
    "interface val EmptyBase\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("COpen"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CAfter"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CAfterEmpty"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
}

TEST_F(TraitsTest, InheritedIftypeCallWithThisViewpointTypeArgument)
{
  // The specialization's guard is evaluated with the receiver's type argument,
  // `this->U8 val` or `this->String ref`.
  const char* ok_src =
    "interface val IThis[A: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): U8 iftype A <: U8 val\n"

    "class Holder\n"
    "  fun box ok(x: IThis[this->U8 val]): U8 => x.f()\n";

  DO(test_compile(ok_src, "verify"));

  const char* bad_src =
    "interface val IThis[A: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): U8 iftype A <: U8 val\n"

    "class Holder\n"
    "  fun box bad(x: IThis[this->String ref]): U8 => x.f()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(TraitsTest, InheritedIftypeTrueSpecAfterIncompatibleUndecidedSpec)
{
  const char* src =
    "trait val Base[X: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) => \"default\"\n"
    "  fun f[B: Any val](): String iftype B <: U8 => \"u8\"\n"
    "  fun f[B: Any val](): U8 iftype X <: U8 => 1\n"
    "  fun f[B: Any val](): U8 iftype B <: I8 => 2\n"

    "trait val BaseAbs[X: Any val]\n"
    "  fun f[B: Any val](): (U8 | String)\n"
    "  fun f[B: Any val](): String iftype B <: U8 => \"u8\"\n"
    "  fun f[B: Any val](): U8 iftype X <: U8 => 1\n"

    "trait val BasePartial[X: Any val]\n"
    "  fun f[B: Any val](): U8 ? => error\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 ? => error\n"
    "  fun f[B: Any val](): U8 iftype X <: U8 => 1\n"

    "trait val BaseNoAlloc[X: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 1\n"
    "  fun \\noalloc\\ f[B: Any val](): U8 iftype X <: U8 => 2\n"

    "class Sub is Base[U8]\n"
    "class SubAbs is BaseAbs[U8]\n"
    "class SubPartial is BasePartial[U8]\n"
    "class SubNoAlloc is BaseNoAlloc[U8]\n";

  DO(test_compile(src, "verify"));

  ast_t* sub_f = ast_get(lookup_type("Sub"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(sub_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(sub_f), 3u);

  ast_t* sub_abs_f = ast_get(lookup_type("SubAbs"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(sub_abs_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(sub_abs_f), 3u);

  ast_t* sub_part_f = ast_get(lookup_type("SubPartial"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(sub_part_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(sub_part_f), 3u);

  ast_t* sub_na_f = ast_get(lookup_type("SubNoAlloc"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(sub_na_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(sub_na_f), 3u);

  // A local default that widens the return type past the retained true
  // specialization's U8 contract is rejected by provides subtyping.
  const char* bad_src =
    "trait val Base[X: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) => \"default\"\n"
    "  fun f[B: Any val](): String iftype B <: U8 => \"u8\"\n"
    "  fun f[B: Any val](): U8 iftype X <: U8 => 1\n"

    "class SubLocalDefault is Base[U8]\n"
    "  fun f[B: Any val](): (U8 | String) => U8(9)\n";

  const char* errs[] = {
    "type does not implement its provides list",
    NULL
  };
  DO(test_expected_errors(bad_src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeLocalSpecDisambiguatesClashingTraits)
{
  const char* src =
    "trait T0\n"
    "  fun f[B: Any val](): (U8 | String | Bool) => true\n"

    "trait T1[X: Any val] is T0\n"
    "  fun f[B: Any val](): (U8 | String) iftype B <: X val => \"one\"\n"

    "trait T2[X: Any val] is T0\n"
    "  fun f[B: Any val](): (U8 | Bool) iftype B <: X val => false\n"

    "class C is (T1[U8] & T2[U8])\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 1\n";

  DO(test_compile(src, "verify"));

  ast_t* cf = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(cf), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(cf), 2u);
}

TEST_F(TraitsTest, InheritedIftypeRefuteOpenInvariantTypeargs)
{
  const char* src =
    "class Foo\n"

    "trait TDirect[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Array[U8] ref => 1\n"

    "trait TBound[A: String val]\n"
    "  fun f[B: Array[A] ref](): U8 => 0\n"
    "  fun f[B: Array[A] ref](): U8 iftype B <: Array[U8] ref => 1\n"

    "trait TKeepSub[X: Any #any]\n"
    "  fun f[B: Array[(Foo val | X)] ref](): U8 => 0\n"
    "  fun f[B: Array[(Foo val | X)] ref](): U8\n"
    "    iftype B <: Array[Foo box] ref => 1\n"

    "class CDropDirect[A: String val] is TDirect[Array[A] ref]\n"
    "class CDropBound[A: String val] is TBound[A]\n"
    "class CKeepCapSub[X: Any #any] is TKeepSub[X]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropDirect"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropBound"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepCapSub"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
}

TEST_F(TraitsTest, InheritedIftypeTupleNotANonEmptyInterface)
{
  // NonEmpty has a method, so (U8, U8) isn't a NonEmpty, and the
  // specialization of f that NonEmpty inherits is dropped.
  const char* src =
    "trait TSelf[P: Any #any, A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype P <: A val => 1\n"

    "interface val NonEmpty is TSelf[(U8, U8), NonEmpty]\n"
    "  fun real_method(): U8\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("NonEmpty"),
    stringtab(opt.strtab, "f"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeOrGuardDropNarrowsStoreConstraint)
{
  const char* src =
    "trait TOrNarrow[A: Any val]\n"
    "  fun f[B: (U8 | String)](x: B): (U8 | String) => x\n"
    "  fun f[B: (U8 | String)](x: B): U8\n"
    "    iftype B <: A val or B <: U8 =>\n"
    "      iftype B <: U8 then x else 0 end\n"

    "class COrNarrow is TOrNarrow[Bool]\n";

  DO(test_compile(src, "verify"));

  ast_t* cf = ast_get(lookup_type("COrNarrow"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(cf), TK_METHODGROUP);
  ast_t* spec = ast_sibling(ast_child(cf));
  ASSERT_NE(spec, (ast_t*)NULL);
  ast_t* guard = ast_childidx(spec, 5);
  ASSERT_EQ(ast_id(guard), TK_IFTYPEGUARD);
  ast_t* store = ast_childidx(guard, 2);
  ASSERT_EQ(ast_id(store), TK_TYPEPARAMS);
  ast_t* narrowed_tp = ast_child(store);
  ASSERT_NE(narrowed_tp, (ast_t*)NULL);
  ast_t* constraint = ast_childidx(narrowed_tp, 1);
  // Constraint must be `(U8 | String) & U8`, not `(U8 | String) & (Bool | U8)`.
  ASSERT_EQ(ast_id(constraint), TK_ISECTTYPE);
  ast_t* rhs = ast_sibling(ast_child(constraint));
  ASSERT_EQ(ast_id(rhs), TK_NOMINAL);
  ASSERT_STREQ(ast_name(ast_childidx(rhs, 1)), "U8");
}

TEST_F(TraitsTest, InheritedIftypeUnionDefiniteSatBeatsIndetArm)
{
  // One arm is satisfiable while arm `Flip` is indeterminate, so the guard
  // stays undecided instead of reporting an indeterminate error. The order of
  // the arms doesn't matter.
  const char* arms[] = {
    "(X | Flip)", "(Flip | X)", "(Named | Flip)", "(Flip | Named)"};

  for(const char* arm : arms)
  {
    std::string b = "  fun g[B: " + std::string(arm) + "](): U8";
    std::string src =
      "interface FlipI\n"
      "  fun f[A: Flip](): U8\n"

      "interface Named\n"
      "  fun name(): U8\n"

      "class Flip\n"
      "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
      "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

      "trait TUnion[X: Any ref]\n" +
      b + " => 0\n" +
      b + " iftype B <: FlipI => 1\n"

      "class CUnion[X: Any ref] is TUnion[X]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));

    ASSERT_EQ(ast_id(ast_get(lookup_type("CUnion"),
      stringtab(opt.strtab, "g"))), TK_METHODGROUP);
  }
}

TEST_F(TraitsTest, InheritedIftypeArrowRightArrowClosed)
{
  // `val->(box->Boxed ref)` is `Boxed val`, so it is closed and
  // `val->(box->Boxed ref) <: Boxed val` promotes to true, allowing an object
  // literal to satisfy an abstract default. The result type names the same type
  // with `this->`.
  const char* src =
    "class Boxed\n"

    "trait val TArrowThis[A: Any #any]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: Boxed val => 1\n"

    "class Holder\n"
    "  fun make(): TArrowThis[val->(this->Boxed ref)] =>\n"
    "    object val is TArrowThis[val->(box->Boxed ref)]\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedIftypeRefuteIntersectionLHS)
{
  const char* src =
    "primitive P\n"
    "  fun a(x: U8) => None\n"
    "trait val SomeTrait\n"
    "interface val I1[X: Any val]\n"
    "  fun a(x: X)\n"
    "interface val I2\n"
    "  fun b()\n"
    "interface val Empty1[X: Any val]\n"
    "interface val Empty2\n"

    "trait TIsectConc[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"

    "trait TIsectTrait[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: SomeTrait => 1\n"

    "trait TIsectTuple[A: Any #any]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype A <: Array[(U8, B)] ref => 1\n"

    "class CDropIsectConc[B: Any val] is TIsectConc[(I1[B] val & I2 val)]\n"
    "class CDropIsectTrait[B: Any val] is TIsectTrait[(I1[B] val & I2 val)]\n"
    "class CDropIsectTuple[B: Any val] is"
    "  TIsectTuple[Array[(Empty1[B] & Empty2)] ref]\n"
    "class CKeepIsectOpen[B: Any val, X: Any val, Y: (I1[B] val & X)] is"
    "  TIsectConc[Y]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropIsectConc"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropIsectTrait"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropIsectTuple"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CKeepIsectOpen"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
}

TEST_F(TraitsTest, InheritedIftypeMethodTypeparamNarrowingRewrite)
{
  // Dropping a true clause in an AND guard that narrows the same method
  // type parameter as a surviving clause rewrites refs to the surviving
  // narrowing; promoting a true guard that narrows a method type parameter
  // rewrites refs back to the root method type parameter.
  const char* src =
    "trait TAndNarrow[A: Any val]\n"
    "  fun f[B: Any val](x: B): U8 => 0\n"
    "  fun f[B: Any val](x: B): U8 iftype B <: A val and B <: U8 => x\n"

    "trait TPromoteNarrow[A: Any val]\n"
    "  fun f[B: Any val](x: B): B\n"
    "  fun f[B: Any val](x: B): B iftype B <: A val => x\n"

    "class CAndNarrow is TAndNarrow[Any val]\n"
    "class CPromoteNarrow is TPromoteNarrow[Any val]\n";

  DO(test_compile(src, "verify"));

  ast_t* cand = ast_get(lookup_type("CAndNarrow"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(cand), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_childidx(ast_sibling(ast_child(cand)), 5)),
    TK_IFTYPEGUARD);

  ast_t* cprom = ast_get(lookup_type("CPromoteNarrow"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(cprom), TK_FUN);
  ASSERT_EQ(ast_id(ast_childidx(cprom, 5)), TK_NONE);
}

TEST_F(TraitsTest, InheritedIftypeCompoundMatchAndShadowing)
{
  const char* src =
    "trait TReorderAnd[A: Any val]\n"
    "  fun f[B: Any val, C: Any val](): U8 => 0\n"
    "  fun f[B: Any val, C: Any val](): U8\n"
    "    iftype A <: U8 and B <: U8 and C <: U16 => 1\n"

    "class CReorderAnd is TReorderAnd[U8]\n"
    "  fun f[B: Any val, C: Any val](): U8 iftype C <: U16 and B <: U8 => 2\n"

    "trait TReorderOr[A: Any val]\n"
    "  fun f[B: (U8 | U16 | String)](): U8 => 0\n"
    "  fun f[B: (U8 | U16 | String)](): U8\n"
    "    iftype B <: A val or B <: U8 or B <: U16 => 1\n"

    "class CReorderOr is TReorderOr[Bool]\n"
    "  fun f[B: (U8 | U16 | String)](): U8 iftype B <: U16 or B <: U8 => 2\n"

    "trait TCompoundShadow[A: Any val]\n"
    "  fun f[B: Any val, C: Any val](): U8 => 0\n"
    "  fun f[B: Any val, C: Any val](): U8 iftype B <: A val => 1\n"
    "  fun f[B: Any val, C: Any val](): U8 iftype B <: U8 and C <: U16 => 2\n"

    "class CCompoundShadow is TCompoundShadow[(U8 | U16)]\n"

    "trait TShadowLaterOr[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: A val => 1\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 or B <: U16 => 2\n"

    "class CShadowLaterOr is TShadowLaterOr[(U8 | U16)]\n"

    "trait TShadowEarlierOr[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: A val or B <: U32 => 1\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 2\n"

    "class CShadowEarlierOr is TShadowEarlierOr[(U8 | U16)]\n"

    "trait TShadowEarlierAnd[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: A val and B <: (U8 | U32) => 1\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 2\n"

    "class CShadowEarlierAnd is TShadowEarlierAnd[(U8 | U16)]\n"

    "trait TMixedMatch[A: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: A val and B <: (U8 | U16) => 1\n"

    "class CMixedMatchSame is TMixedMatch[(U8 | U16)]\n"
    "  fun f[B: Any val](): U8 iftype B <: (U8 | U16) or B <: (U8 | U16) => 2\n"

    "class CMixedMatchDiff is TMixedMatch[(U16 | U32)]\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 or B <: U32 => 2\n";

  DO(test_compile(src, "verify"));

  ast_t* rand_f = ast_get(lookup_type("CReorderAnd"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(rand_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(rand_f), 2u);

  ast_t* ror_f = ast_get(lookup_type("CReorderOr"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(ror_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(ror_f), 2u);

  ast_t* csh_f = ast_get(lookup_type("CCompoundShadow"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(csh_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(csh_f), 2u);

  ast_t* slo_f = ast_get(lookup_type("CShadowLaterOr"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(slo_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(slo_f), 2u);

  ast_t* seo_f = ast_get(lookup_type("CShadowEarlierOr"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(seo_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(seo_f), 2u);

  ast_t* sea_f = ast_get(lookup_type("CShadowEarlierAnd"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(sea_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(sea_f), 2u);

  ast_t* mms_f = ast_get(lookup_type("CMixedMatchSame"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(mms_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(mms_f), 2u);

  ast_t* mmd_f = ast_get(lookup_type("CMixedMatchDiff"),
    stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(mmd_f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(mmd_f), 3u);
}

TEST_F(TraitsTest, InheritedIftypeSupertypeIndetRejected)
{
  // Whether Flip is a FlipI can't be decided, so neither can whether Empty is
  // an IIndet[Flip].
  const char* bad_indet_src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "interface IIndet[A: Any ref]\n"
    "  fun only_flip(): (U8 | String)\n"
    "  fun only_flip(): U8 iftype A <: FlipI\n"

    "class Empty\n"
    "  fun only_flip(): (U8 | String) => \"e\"\n"

    "primitive Checker\n"
    "  fun check(e: Empty): IIndet[Flip] => e\n";

  const char* errs_indet[] = {
    "function body isn't the result type",
    NULL
  };
  const char* frame0[] = {
    "function return type: IIndet[Flip ref] ref",
    "function body type: Empty ref",
    "cannot decide iftype specialization guard for method 'only_flip'",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(bad_indet_src, "expr", errs_indet, frames));
}

TEST_F(TraitsTest, InheritedIftypeArrowConstraintReifyNoAssert)
{
  const char* src =
    "interface I[X: Any #any]\n"
    "  fun f[A: X, B: A]()\n"
    "  fun g[A: X](): U8\n"
    "  fun g[A: X](): U8 iftype A <: String ref\n"

    "class C[X: Any #any]\n"
    "  fun f[A: X, B: A]() => None\n"
    "  fun g[A: X](): U8 => 0\n"
    "  fun g[A: X](): U8 iftype A <: String ref => 1\n"

    "class Caller\n"
    "  fun box check(c: C[this->String ref]) =>\n"
    "    let i: I[this->String ref] = c\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedIftypeTupleDefiniteFailBeatsIndetElement)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait TTuple[A: Any ref, B: Any val]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype (A, B) <: (FlipI, String)\n"

    "class CTuple is TTuple[Flip, U8]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CTuple"),
    stringtab(opt.strtab, "g"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeIsectAndUnionGuardPropagation)
{
  // `(Flip & Other) <: FlipI` promotes to true;
  // `((Flip & Unrelated) | (Bad & Unrelated))` refutes to false via union
  // NO > INDET.
  const char* ok_src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "trait Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait Other\n"
    "  fun f[A: Flip](): U8 => 0\n"

    "trait Bad\n"
    "trait Unrelated\n"
    "  fun h(): U8 => 0\n"

    "trait TCheck[X: Any #any]\n"
    "  fun g(): U8\n"
    "  fun g(): U8 iftype X <: FlipI => 1\n"

    "trait TDrop[X: Any #any]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: FlipI\n"

    "trait TDropIsectSuper[X: Any #any]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: (FlipI & String ref)\n"

    "class COk is TCheck[(Flip & Other)]\n"
    "class CDrop is TDrop[((Flip & Unrelated) | (Bad & Unrelated))]\n"
    "class CDropUnion is TDrop[(Flip | Bad)]\n"
    "class CDropIsectSuper is TDropIsectSuper[Flip]\n";

  DO(test_compile(ok_src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("COk"),
    stringtab(opt.strtab, "g"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDrop"),
    stringtab(opt.strtab, "g"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropUnion"),
    stringtab(opt.strtab, "g"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CDropIsectSuper"),
    stringtab(opt.strtab, "g"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypeIsectIndetInGuardRejected)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "trait Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait Unrelated\n"
    "  fun h(): U8 => 0\n"

    "trait TIndet[X: Any #any]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: FlipI => 1\n"

    "class CIndet is TIndet[(Flip & Unrelated)]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeSuperIndetInGuardRejected)
{
  // Whether Flip is a FlipI can't be decided, so neither can whether Empty is
  // an IIndet[Flip], which g's guard tests.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "interface IIndet[A: Any ref]\n"
    "  fun only_flip(): (U8 | String)\n"
    "  fun only_flip(): U8 iftype A <: FlipI\n"

    "class Empty\n"
    "  fun only_flip(): (U8 | String) => \"e\"\n"

    "trait TIndet[X: Any ref]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: IIndet[Flip] => 1\n"

    "class CIndet is TIndet[Empty]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeWithinTraitIndetShadowingRejected)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[X: Any ref]\n"
    "  fun g[B: Any ref](): U8 => 0\n"
    "  fun g[B: Any ref](): U8 iftype B <: FlipI => 1\n"
    "  fun g[B: Any ref](): U8 iftype B <: X ref => 2\n"

    "class C is T[Flip]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeCrossTraitInterfaceGuardsDontMatch)
{
  // FlipI and (FlipI | Flip ref) are different types. The comparison doesn't
  // check whether Flip is a subtype of FlipI, which can't be decided.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T1\n"
    "  fun g[B: Any ref](): U8 => 0\n"
    "  fun g[B: Any ref](): U8 iftype B <: FlipI => 1\n"

    "trait T2[X: Any ref]\n"
    "  fun g[B: Any ref](): U8\n"
    "  fun g[B: Any ref](): U8 iftype B <: (FlipI | X ref) => 2\n"

    "class C is (T1 & T2[Flip])\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeLocalSpecIndetMatchRejected)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[X: Any ref]\n"
    "  fun g[B: Any ref](): U8 => 0\n"
    "  fun g[B: Any ref](): U8 iftype B <: (FlipI | X ref) => 1\n"

    "class C is T[Flip]\n"
    "  fun g[B: Any ref](): U8 iftype B <: FlipI => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeCompoundUndecAndIndetRejected)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[X: Any ref]\n"
    "  fun g[B: Any val](): U8 => 0\n"
    "  fun g[B: Any val](): U8 iftype B <: U8 and X <: FlipI => 1\n"

    "class C is T[Flip]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeCompoundUndecOrIndetRejected)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[X: Any ref]\n"
    "  fun g[B: Any ref](): U8 => 0\n"
    "  fun g[B: Any ref](): U8 iftype X <: FlipI or X <: B ref => 1\n"

    "class C is T[Flip]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeReflexiveSelfGuardIsoEphMismatchRejected)
{
  const char* src =
    "class Foo\n"
    "interface GenSelfI[X: #any*]\n"
    "  fun produce(): X\n"
    "  fun f[A: GenSelfI[X]](): U8\n"
    "  fun f[A: GenSelfI[X]](): U8 iftype A <: GenSelfI[X]\n"

    "primitive P\n"
    "  fun apply(g: GenSelfI[Foo iso]) =>\n"
    "    let geq: GenSelfI[Foo iso^] = g\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedIftypeArrowConstraintAliasedAndUnionCapFilter)
{
  // (this->String iso)! must not be rewritten to this->String tag (when this
  // is val, (val->String iso)! is String val); and a union constraint with
  // TK_ARROW must filter out arrows incompatible with the typeparam cap.
  const char* src =
    "interface IAlias[X: Any #any]\n"
    "  fun box f[A: X](): U8\n"
    "  fun box f[A: X](): U8 iftype A! <: String val\n"
    "  fun box g[A: X](): U8\n"
    "  fun box g[A: X](): U8 iftype A! <: String tag\n"

    "class CAlias[X: Any #any]\n"
    "  fun box f[A: X](): U8 => 0\n"
    "  fun box f[A: X](): U8 iftype A! <: String val => 1\n"
    "  fun box g[A: X](): U8 => 0\n"
    "  fun box g[A: X](): U8 iftype A! <: String tag => 1\n"

    "class Caller\n"
    "  fun box check(c: CAlias[this->String iso]) =>\n"
    "    let i: IAlias[this->String iso] = c\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedIftypeRefuteUnconstrainedLAndRightTypeparam)
{
  // Unconstrained L with unsatisfiable R (`M <: (String ref & Any val)`),
  // concrete L vs right-side typeparam with disjoint concrete bound (`U8 <: Y`
  // with `Y: String val`), and non-refutation of non-transitive interface
  // bound on right-side typeparam (`X <: Y` with `Y: I2` where `X <: I1` and
  // `I1 <: I2` but not `X <: I2`).
  const char* src =
    "trait TUnconstrainedL[M, A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype M <: (A val & U8 val)\n"

    "trait TUnconstrainedKeep[M, A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype M <: A val => 1\n"

    "trait TRightTpConc[X: Any val]\n"
    "  fun f[Y: String val](): U8 => 0\n"
    "  fun f[Y: String val](): U8 iftype X <: Y val\n"

    "trait TRightTpIsect[X: Any val]\n"
    "  fun f[Y: U8 val, Z: String val](): U8 => 0\n"
    "  fun f[Y: U8 val, Z: String val](): U8 iftype X <: (Y val & Z val)\n"

    "interface val I1\n"
    "  fun m[A: Any val](): U8 iftype A <: U8\n"
    "  fun m[A: Any val](): (U8 | String)\n"

    "interface val I2\n"
    "  fun m[A: Any val](): (U8 | String)\n"

    "primitive PNotI2\n"
    "  fun m[A: Any val](): (U8 | String) iftype A <: U16 => \"oops\"\n"
    "  fun m[A: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun m[A: Any val](): (U8 | String) => 0\n"

    "trait TRightTpIface[X: Any val]\n"
    "  fun f[Y: I2](): U8 => 0\n"
    "  fun f[Y: I2](): U8 iftype X <: Y val => 1\n"

    "class CUnconstrainedL[M] is TUnconstrainedL[M, String]\n"
    "class CUnconstrainedKeep[M] is TUnconstrainedKeep[M, U8]\n"
    "class CRightTpConc is TRightTpConc[U8]\n"
    "class CRightTpIsect is TRightTpIsect[U8]\n"
    "class CRightTpIface is TRightTpIface[PNotI2]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CUnconstrainedL"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CUnconstrainedKeep"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CRightTpConc"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CRightTpIsect"),
    stringtab(opt.strtab, "f"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CRightTpIface"),
    stringtab(opt.strtab, "f"))), TK_METHODGROUP);
}

TEST_F(TraitsTest, InheritedIftypeEqTypeargsDefiniteFailBeatsIndet)
{
  // Invariant type arguments: `Box[Flip] <: Box[FlipI]` is definitely false
  // in both orders (`FlipI <: Flip` definitely fails), and
  // `Pair[Flip, U8] <: Pair[FlipI, String]` is definitely false regardless of
  // element order.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "class Box[T: Any #any]\n"
    "class Pair[A: Any #any, B: Any #any]\n"

    "trait TBox[X: Any #any]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: Box[FlipI] ref\n"

    "trait TPair[X: Any #any]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: Pair[FlipI, String] ref\n"

    "class CBox is TBox[Box[Flip] ref]\n"
    "class CPair is TPair[Pair[Flip, U8] ref]\n";

  DO(test_compile(src, "verify"));

  ASSERT_EQ(ast_id(ast_get(lookup_type("CBox"),
    stringtab(opt.strtab, "g"))), TK_FUN);
  ASSERT_EQ(ast_id(ast_get(lookup_type("CPair"),
    stringtab(opt.strtab, "g"))), TK_FUN);
}

TEST_F(TraitsTest, InheritedIftypePurelyLocalGroupAndObjectLiteralError)
{
  // A method group that CPureLocal writes replaces the group it inherits from
  // TBase[U8].
  const char* ok_src =
    "trait TBase[A: Any val]\n"
    "  fun g[B: Any val](): U8 => 0\n"
    "  fun g[B: Any val](): U8 iftype A <: U8 => 1\n"

    "class CPureLocal is TBase[U8]\n"
    "  fun g[B: Any val](): U8 => 2\n"
    "  fun g[B: Any val](): U8 iftype B <: U16 => 3\n";

  DO(test_compile(ok_src, "verify"));

  ast_t* cp_g = ast_get(lookup_type("CPureLocal"), stringtab(opt.strtab, "g"));
  ASSERT_EQ(ast_id(cp_g), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(cp_g), 2u);

  // An object literal failing guard simplification during PASS_EXPR reports
  // the error cleanly.
  const char* bad_obj_src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"

    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait TIndet[X: Any ref]\n"
    "  fun g(): U8 => 0\n"
    "  fun g(): U8 iftype X <: FlipI => 1\n"

    "primitive Maker\n"
    "  fun make(): TIndet[Flip] =>\n"
    "    object is TIndet[Flip] end\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'g'",
    NULL
  };
  DO(test_expected_errors(bad_obj_src, "expr", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultMergeAmbiguousOrder1)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T2[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ?\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 2\n"

    "class C is (T1[U8] & T2[U8])\n";

  const char* errs[] = {
    BODY_AND_NO_BODY("f"),
    "multiple possible bodies for method f, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultMergeAmbiguousOrder2)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T2[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ?\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 2\n"

    "class C is (T2[U8] & T1[U8])\n";

  const char* errs[] = {
    BODY_AND_NO_BODY("f"),
    "multiple possible bodies for method f, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultMergeClashOrder1)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T3\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ?\n"

    "class C is (T1[U8] & T3)\n";

  const char* errs[] = {
    "clashing definitions for method 'f' provided, local disambiguation "
      "required",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultMergeClashOrder2)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T3\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ?\n"

    "class C is (T3 & T1[U8])\n";

  const char* errs[] = {
    "clashing definitions for method 'f' provided, local disambiguation "
      "required",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultTwoSetsOfTypeargsRejected)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: Any val => 1\n"
    "  fun g[B: Any val](): (U8 | String) ? => error\n"
    "  fun g[B: Any val](): String iftype B <: String ? => error\n"
    "  fun g[B: Any val](): U8 iftype A <: Any val => 2\n"

    "class C is (T[U8] & T[U16])\n";

  const char* errs[] = {
    "C can't take T's method 'f' under two sets of type arguments",
    NULL
  };
  const char* frame0[] = {
    "T[U8 val] comes from here",
    "T[U16 val] comes from here",
    "the method is here",
    "C takes 3 more of T's methods this way",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(TraitsTest, InheritedIftypeSpecCompatIndetReportedAsError)
{
  // Flip <: FlipI is cyclic, so checking compatibility between the earlier
  // undecided specialization and the IFTYPE_TRUE specialization is
  // indeterminate.
  const char* src =
    "interface FlipI\n"
    "  fun m[A: Flip](): U8\n"

    "class Flip\n"
    "  fun m[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun m[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[A: Any val]\n"
    "  fun f[B: Any val](): (Flip | FlipI) => Flip\n"
    "  fun f[B: Any val](): Flip iftype B <: U16 => Flip\n"
    "  fun f[B: Any val](): FlipI iftype A <: U8 =>\n"
    "    object ref is FlipI\n"
    "      fun m[D: Flip](): U8 => 0\n"
    "    end\n"

    "class C is T[U8]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeSpecCompatNoPrecedesIndet)
{
  // A definite incompatibility on a later undecided specialization overrides an
  // earlier indeterminate check, keeping an overridden-default methodgroup.
  const char* src =
    "interface FlipI\n"
    "  fun m[A: Flip](): U8\n"

    "class Flip\n"
    "  fun m[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun m[A: Any ref](): (U8 | String) => \"no\"\n"

    "trait T[A: Any val]\n"
    "  fun f[B: Any val](): (Flip | FlipI | U8) => U8(0)\n"
    "  fun f[B: Any val](): Flip iftype B <: U16 => Flip\n"
    "  fun f[B: Any val](): U8 iftype B <: U32 => 1\n"
    "  fun f[B: Any val](): FlipI iftype A <: U8 =>\n"
    "    object ref is FlipI\n"
    "      fun m[D: Flip](): U8 => 0\n"
    "    end\n"

    "class C is T[U8]\n";

  DO(test_compile(src, "verify"));
  ast_t* c = lookup_in(module, "C");
  ASSERT_NE(c, nullptr);
  ast_t* f = lookup_in(c, "f");
  ASSERT_NE(f, nullptr);
  ASSERT_EQ(ast_id(f), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(f), (size_t)4);
}

TEST_F(TraitsTest, InheritedIftypeIncomparableCapIntersectionTypeargRejected)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "trait Runner[A: Any #any]\n"
    "  fun f(): (U64 | String) => \"default\"\n"
    "  fun f(): U64 iftype A <: T2 val => 42\n"

    "class Sub[X: Any #any] is Runner[X]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: Runner[(T1 ref & T2 val)] = Sub[(T1 ref & T2 val)]\n"
    "    s.f()\n";

  const char* errs[] = {
    "T1 ref and T2 val can't be members of the same intersection type: every "
      "member must have the same capability and ephemerality",
    "unsatisfiable or mixed-capability intersection",
    "T1 ref and T2 val can't be members of the same intersection type: every "
      "member must have the same capability and ephemerality",
    "unsatisfiable or mixed-capability intersection",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, IftypeWithUnsatisfiableMemberInUnionConstraint)
{
  // No type is both a class here and a Has, whatever D is. The guards decide for
  // A if it can still be another member of its constraint.
  static const struct
  {
    const char* constraint;
    bool satisfiable;
  } cases[] =
  {
    {"((C1 val & Has[D] val) | C2 ref)", true},
    {"((C1 val & Has[U8] val) | C2 ref)", true},
    {"(C2 ref | (C1 val & Has[D] val))", true},
    {"((C1 val & Has[D] val) | C2 ref | (C3 val & Has[D] val))", true},
    {"Or[D]", true},
    {"(C1 val & Has[D] val)", false},
    {"((C1 val & Has[D] val) | (C3 val & Has[D] val))", false},
    {"((C1 val & Has[U8] val) | (C3 val & Has[U8] val))", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.constraint);
    std::string defs = std::string(
      "interface Has[X]\n"
      "  fun item(): X\n"
      "class C1\n"
      "class C2\n"
      "class C3\n"
      "type Or[D: Any val] is ((C1 val & Has[D] val) | C2 ref)\n"
      "class Box[T]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype T <: U8 val => 1\n"
      "trait Tr[T: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype T <: C2 ref => 1\n"
      "class K[D: Any val, A: ") + c.constraint + "]";

    TearDown();
    SetUp();
    std::string arg = defs + "\n  fun f(x: Box[A]) => None\n";

    if(c.satisfiable)
    {
      TEST_COMPILE(arg.c_str());
    } else {
      TEST_ERRORS_1(arg.c_str(),
        "unsatisfiable or mixed-capability intersection");
    }

    TearDown();
    SetUp();
    std::string inherit = defs + " is Tr[A]\n";

    if(c.satisfiable)
    {
      TEST_COMPILE(inherit.c_str());
    } else {
      TEST_ERRORS_1(inherit.c_str(),
        "cannot decide iftype specialization guard for inherited method 'f'");
    }
  }
}

TEST_F(TraitsTest, InheritedIftypeMultiConcreteIntersectionConstraintRejected)
{
  const char* src =
    "trait Runner[A: U8 val]\n"
    "  fun f(): (U64 | String) => \"default\"\n"
    "  fun f(): U64 iftype A <: String val => 42\n"

    "class Sub[X: U8 val] is Runner[X]\n"

    "primitive P\n"
    "  fun apply[X: (U8 val & String val)]() =>\n"
    "    let s: Runner[X] = Sub[X]\n"
    "    s.f()\n";

  const char* errs[] = {
    "unsatisfiable or mixed-capability intersection",
    "unsatisfiable or mixed-capability intersection",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedIftypeInhabitedIntersectionTypeargAccepted)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "trait Runner[A: T1 ref]\n"
    "  fun f(): (U64 | String) => \"default\"\n"
    "  fun f(): U64 iftype A <: T2 box => 42\n"

    "class Sub[X: T1 ref] is Runner[X]\n"

    "trait RefRunner[A: T1 ref]\n"
    "  fun h(): (U64 | String) => \"default\"\n"
    "  fun h(): U64 iftype A <: T2 ref => 42\n"

    "class RefSub[X: T1 ref] is RefRunner[X]\n"

    "trait AnyRunner[A: Any #any]\n"
    "  fun g(): U64 => 1\n"
    "  fun g(): U64 iftype A <: Any val => 2\n"

    "class AnySub[X: Any #any] is AnyRunner[X]\n"

    "primitive Mixed\n"
    "  fun apply[X: (T1 ref & T2 #read)](): (U64 | String) =>\n"
    "    let s: Runner[X] = Sub[X]\n"
    "    s.f()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s1: Runner[(T1 ref & T2 ref)] = Sub[(T1 ref & T2 ref)]\n"
    "    let n1: (U64 | String) = s1.f()\n"
    "    let s2: RefRunner[(T1 ref & T2 ref)] = RefSub[(T1 ref & T2 ref)]\n"
    "    let n2: U64 = s2.h()\n"
    "    let s3: AnyRunner[(T1 ref & T2 ref)] = AnySub[(T1 ref & T2 ref)]\n"
    "    let n3: U64 = s3.g()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TraitsTest, InheritedIftypeGuardEvalSingleUnsatisfiableIsect)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"

    "trait T[A: Any #any]\n"
    "  fun f(): U64 => 0\n"
    "  fun f(): U64 iftype A <: T2 val => 42\n"

    "class C is T[(T1 ref & T2 val)]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeGuardEvalUnsatisfiableConstraint)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U64 => 0\n"
    "  fun f(): U64 iftype A <: String => 42\n"

    "class C[X: (U8 & String)] is T[X]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));

  // A type can satisfy this constraint.
  const char* ok_src =
    "trait T[A: Any val]\n"
    "  fun f(): U64 => 0\n"
    "  fun f(): U64 iftype A <: String => 42\n"

    "class C[X: (Any val & String)] is T[X]\n";

  DO(test_compile(ok_src, "verify"));
}

TEST_F(TraitsTest, InheritedIftypeMethodTypeargIntersectionConstraintRejected)
{
  const char* src =
    "class C\n"
    "  fun f[A: Any #any](): U64 => 0\n"
    "  fun f[A: Any #any](): U64 iftype A <: String val => 42\n"

    "primitive P\n"
    "  fun apply[X: (U8 val & String val)]() =>\n"
    "    C.f[X]()\n";

  const char* errs[] = {
    "unsatisfiable or mixed-capability intersection",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest, InheritedIftypeAliasIntersectionConstraintRejected)
{
  const char* alias_src =
    "type Bad is (U8 val & String val)\n"

    "trait Runner[A: Any val]\n"
    "  fun f(): (U64 | String) => \"default\"\n"
    "  fun f(): U64 iftype A <: String val => 42\n"

    "type MyRunner[A: Any val] is Runner[A]\n"

    "primitive P\n"
    "  fun check[X: Bad](x: MyRunner[X]) => None\n";

  const char* errs[] = {
    "unsatisfiable or mixed-capability intersection",
    NULL
  };
  DO(test_expected_errors(alias_src, "expr", errs));
}

TEST_F(TraitsTest, InheritedIftypeNestedTupleIntersectionConstraintRejected)
{
  const char* src =
    "trait Runner[A: Any #any]\n"
    "  fun f(): U64 => 0\n"
    "  fun f(): U64 iftype A <: Any val => 42\n"

    "class Sub[X: Any #any] is Runner[X]\n"

    "primitive P\n"
    "  fun apply[X: (U8 val & String val)]() =>\n"
    "    let s: Sub[(U8, X)] = Sub[(U8, X)]\n";

  const char* errs[] = {
    "unsatisfiable or mixed-capability intersection",
    "unsatisfiable or mixed-capability intersection",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(TraitsTest,
  InheritedIftypeOverriddenDefaultAbstractTrueSpecBesideConcreteTraitOrder1)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8\n"

    "trait T2[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ?\n"
    "  fun f[B: Any val](): String iftype B <: String ?\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 2\n"

    "class C is (T1[U8] & T2[U8])\n";

  const char* errs[] = {
    BODY_AND_NO_BODY("f"),
    BODY_AND_NO_BODY("f"),
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest,
  InheritedIftypeOverriddenDefaultAbstractTrueSpecBesideConcreteTraitOrder2)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8\n"

    "trait T2[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ?\n"
    "  fun f[B: Any val](): String iftype B <: String ?\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 2\n"

    "class C is (T2[U8] & T1[U8])\n";

  const char* errs[] = {
    BODY_AND_NO_BODY("f"),
    BODY_AND_NO_BODY("f"),
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultMethodgroupConflictOrder1)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T2\n"
    "  fun f[B: Any val](): U8 => 2\n"
    "  fun f[B: Any val](): U8 iftype B <: U32 => 3\n"

    "class C is (T1[U8] & T2)\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultMethodgroupConflictOrder2)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T2\n"
    "  fun f[B: Any val](): U8 => 2\n"
    "  fun f[B: Any val](): U8 iftype B <: U32 => 3\n"

    "class C is (T2 & T1[U8])\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest,
  InheritedIftypeOverriddenDefaultAbstractMethodgroupConflictOrder1)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T2\n"
    "  fun f[B: Any val](): U8\n"
    "  fun f[B: Any val](): U8 iftype B <: U32 => 3\n"

    "class C is (T1[U8] & T2)\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest,
  InheritedIftypeOverriddenDefaultAbstractMethodgroupConflictOrder2)
{
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f[B: Any val](): (U8 | String) ? => error\n"
    "  fun f[B: Any val](): String iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: U8 => 1\n"

    "trait T2\n"
    "  fun f[B: Any val](): U8\n"
    "  fun f[B: Any val](): U8 iftype B <: U32 => 3\n"

    "class C is (T2 & T1[U8])\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedIftypeOverriddenDefaultSkipsForeignDefaultArg)
{
  const char* pkg_src =
    "primitive _Helper\n"
    "  fun priv(): U8 => 7\n"

    "trait T[A: Any val]\n"
    "  fun f[B: Any val](x: U8 = _Helper.priv()): (U8 | String) ? => error\n"
    "  fun f[B: Any val](x: U8 = _Helper.priv()): String\n"
    "    iftype B <: String ? => error\n"
    "  fun f[B: Any val](x: U8 = _Helper.priv()): U8\n"
    "    iftype A <: U8 => x\n";

  const char* main_src =
    "use \"pkg_a\"\n"

    "class C is T[U8]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U8 = C.f[U16]()\n";

  add_module("pkg_a", pkg_src);
  DO(test_compile(main_src, "reach"));
}

TEST_F(TraitsTest, SpecializationResultThroughThisIsCheckedForRef)
{
  for(const char* entity : {"class", "primitive"})
  {
    std::string src = std::string(
      "class X\n") +
      entity + " P[A: Any val]\n"
      "  fun box get(): this->X ref ? => error\n"
      "  fun box get(): this->X box iftype A <: U8 ? => error\n";

    const char* errs[] = {
      "specialization return type is not a subtype of the default return type",
      NULL};
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// Two traits that declare f with these annotations. A has no body.
static std::string annotated_traits(const char* a, const char* b)
{
  return std::string("trait A\n  fun ") + a + " f(): U8\n"
    "trait B\n  fun " + b + " f(): U8 => 1\n";
}

// Check that `src` has one error, the clash, and that its second note has the
// text `note`.
#define TEST_ANNOTATION_CLASH(src, pass, note) \
  { \
    const char* errs[] = {"clashing definitions for method 'f' provided, " \
      "local disambiguation required", NULL}; \
    const char* frame[] = {"provided here", note, NULL}; \
    const char** frames[] = {frame, NULL}; \
    errors_free(opt.check.errors); \
    opt.check.errors = errors_alloc(); \
    DO(test_expected_error_frames(src, pass, errs, frames)); \
  }

TEST_F(TraitsTest, InheritedAnnotationsThatDifferClash)
{
  const char* pairs[][3] = {
    {"\\noalloc\\", "", "noalloc"},
    {"\\nomutate\\", "", "nomutate"},
    {"\\mutate_only(aor)\\", "", "mutate_only"},
    {"\\mutate_only(aor)\\", "\\mutate_only(ror)\\", "mutate_only"},
    {"\\mutate_only(aor, ror)\\", "\\mutate_only(ror)\\", "mutate_only"},
    {"\\mutate_except(aor)\\", "\\mutate_except(ror)\\", "mutate_except"},
    {"\\inline\\", "", "inline"},
    {"\\inline\\", "\\inline(5)\\", "inline"},
    {"\\inline(5)\\", "\\inline(6)\\", "inline"},
    {"\\noinline\\", "", "noinline"},
    {"\\mine\\", "", "mine"},
    {"\\mine\\", "\\mine, yours\\", "yours"}
  };

  for(auto& pair : pairs)
  {
    SCOPED_TRACE(std::string(pair[0]) + " " + pair[1]);
    std::string traits = annotated_traits(pair[0], pair[1]);
    std::string note = std::string("and here, where the '") + pair[2] +
      "' annotation is different";

    for(const char* provides : {"(A & B)", "(B & A)"})
    {
      std::string src = traits + "primitive P is " + provides + "\n";
      TEST_ANNOTATION_CLASH(src.c_str(), "traits", note.c_str());
    }
  }
}

TEST_F(TraitsTest, InheritedAnnotationsOfDifferentKindsClash)
{
  // Which of the two the note names depends on the order.
  for(const char* provides : {"(A & B)", "(B & A)"})
  {
    std::string src =
      annotated_traits("\\mutate_only(aor)\\", "\\mutate_except(aor)\\") +
      "primitive P is " + provides + "\n";
    TEST_ANNOTATION_CLASH(src.c_str(), "traits",
      "and here, where the 'mutate_");
  }
}

TEST_F(TraitsTest, InheritedAnnotationsThatAgreeCompile)
{
  const char* pairs[][2] = {
    {"\\noalloc, inline\\", "\\inline, noalloc\\"},
    {"\\noalloc\\", "\\noalloc, noalloc\\"},
    {"\\mutate_only(aor, ror)\\", "\\mutate_only(ror, aor)\\"},
    {"\\mutate_except(aor)\\", "\\mutate_except(aor, aor)\\"},
    {"\\inline(5)\\", "\\inline(5)\\"},
    {"\\mine\\", "\\mine\\"},
    {"\\nodoc\\", ""},
    {"\\nodoc, noinline\\", "\\noinline\\"}
  };

  for(auto& pair : pairs)
  {
    SCOPED_TRACE(std::string(pair[0]) + " " + pair[1]);

    for(const char* provides : {"(A & B)", "(B & A)"})
    {
      std::string src = annotated_traits(pair[0], pair[1]) +
        "trait P is " + provides + "\n";
      DO(test_compile(src.c_str(), "traits"));
    }
  }
}

TEST_F(TraitsTest, LocalMethodResolvesInheritedAnnotationClash)
{
  std::string src = annotated_traits("\\noalloc\\", "\\noinline\\") +
    "primitive P is (A & B)\n"
    "  fun \\noalloc\\ f(): U8 => 2\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(TraitsTest, InheritedAnnotationClashOfBehavior)
{
  const char* src =
    "trait tag A\n"
    "  be \\noalloc\\ f()\n"
    "trait tag B\n"
    "  be f() => None\n"
    "actor Act is (A & B)\n";

  TEST_ANNOTATION_CLASH(src, "traits",
    "and here, where the 'noalloc' annotation is different");
}

TEST_F(TraitsTest, InheritedAnnotationClashOfThirdTrait)
{
  for(const char* provides : {"(A & B & D)", "(D & A & B)", "(A & D & B)"})
  {
    SCOPED_TRACE(provides);
    std::string src = annotated_traits("\\noalloc\\", "\\noalloc\\") +
      "trait D\n"
      "  fun f(): U8\n"
      "trait T is " + provides + "\n";
    TEST_ANNOTATION_CLASH(src.c_str(), "traits",
      "and here, where the 'noalloc' annotation is different");
  }
}

TEST_F(TraitsTest, InheritedAnnotationClashOfTwoBodies)
{
  // Without the clash, T would have an ambiguous body, which isn't an error.
  const char* src =
    "trait A\n"
    "  fun \\noalloc\\ f(): U8 => 1\n"
    "trait B\n"
    "  fun f(): U8 => 2\n"
    "trait T is (A & B)\n";

  TEST_ANNOTATION_CLASH(src, "traits",
    "and here, where the 'noalloc' annotation is different");
}

TEST_F(TraitsTest, InheritedAnnotationClashInSubtrait)
{
  for(const char* provides : {"(A & B)", "(B & A)"})
  {
    std::string src =
      "trait A\n"
      "  fun \\noalloc\\ f(): U8\n"
      "trait B\n"
      "  fun f(): U8\n"
      "trait T is " + std::string(provides) + "\n";
    TEST_ANNOTATION_CLASH(src.c_str(), "traits",
      "and here, where the 'noalloc' annotation is different");
  }
}

TEST_F(TraitsTest, InheritedNoallocBesideInterfaceClashes)
{
  // The annotation can't be written on an interface's method.
  for(const char* provides : {"(A & I)", "(I & A)"})
  {
    std::string src =
      "trait A\n"
      "  fun \\noalloc\\ f(): U8 => 1\n"
      "interface I\n"
      "  fun f(): U8\n"
      "primitive P is " + std::string(provides) + "\n";
    TEST_ANNOTATION_CLASH(src.c_str(), "traits",
      "and here, where the 'noalloc' annotation is different");
  }
}

TEST_F(TraitsTest, SameAnnotatedMethodThroughTwoTraitsCompiles)
{
  const char* src =
    "trait Root\n"
    "  fun \\noalloc, nodoc\\ f(): U8 => 1\n"
    "trait A is Root\n"
    "trait B is Root\n"
    "primitive P is (A & B)\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, InheritedAnnotationClashInObjectLiteral)
{
  std::string src = annotated_traits("\\noalloc\\", "") +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object is (B & A) end\n";

  TEST_ANNOTATION_CLASH(src.c_str(), "expr",
      "and here, where the 'noalloc' annotation is different");
}

// Each trait has a method group for f, and the annotations are on the
// unguarded f and on the guarded f of A.
static std::string annotated_groups(const char* unguarded, const char* guarded,
  const char* provides, const char* kind = "primitive")
{
  return std::string("trait A[X: Any val]\n  fun ") + unguarded +
    " f(): U8\n  fun " + guarded + " f(): U8 iftype X <: U8\n"
    "trait B[X: Any val]\n"
    "  fun f(): U8 => 1\n"
    "  fun f(): U8 iftype X <: U8 => 2\n"
    + kind + " P[X: Any val] is " + provides + "\n";
}

TEST_F(TraitsTest, InheritedAnnotationClashInMethodGroup)
{
  for(const char* provides : {"(A[X] & B[X])", "(B[X] & A[X])"})
  {
    SCOPED_TRACE(provides);
    std::string unguarded = annotated_groups("\\noinline\\", "", provides);
    std::string guarded = annotated_groups("", "\\noinline\\", provides);
    std::string nodoc = annotated_groups("\\nodoc\\", "\\nodoc\\", provides,
      "trait");

    TEST_ANNOTATION_CLASH(unguarded.c_str(), "expr",
      "and here, where the 'noinline' annotation is different");
    TEST_ANNOTATION_CLASH(guarded.c_str(), "expr",
      "and here, where the 'noinline' annotation is different");
    TEST_COMPILE(nodoc.c_str());
  }
}

TEST_F(TraitsTest, AnnotationOfReplacedMethodDoesNotClash)
{
  // With X as U8, the guarded f replaces the unguarded one in both traits.
  for(const char* provides : {"(A[U8] & B[U8])", "(B[U8] & A[U8])"})
  {
    std::string src = annotated_groups("\\noinline\\", "", "B[X]") +
      "trait Q is " + provides + "\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(TraitsTest, AnnotationOfMethodKeptForItsSignatureClashes)
{
  // The f that X guards always applies, but returns less than the unguarded
  // one. So the unguarded one stays, for its signature.
  for(const char* provides : {"(A[U8, Y] & B[U8, Y])", "(B[U8, Y] & A[U8, Y])"})
  {
    std::string src =
      "trait A[X: Any val, Y: Any val]\n"
      "  fun \\noinline\\ f(): (U8 | U16) => U8(0)\n"
      "  fun f(): U8 iftype Y <: U8 => 1\n"
      "  fun f(): U16 iftype X <: U8 => 2\n"
      "trait B[X: Any val, Y: Any val]\n"
      "  fun f(): (U8 | U16)\n"
      "  fun f(): U8 iftype Y <: U8\n"
      "  fun f(): U16 iftype X <: U8\n"
      "primitive P[Y: Any val] is " + std::string(provides) + "\n";
    TEST_ANNOTATION_CLASH(src.c_str(), "expr",
      "and here, where the 'noinline' annotation is different");
  }
}

TEST_F(TraitsTest, LocalGuardedMethodResolvesAnnotationClashOfItsGuard)
{
  std::string src =
    annotated_groups("", "\\noinline\\", "(A[X] & B[X])", "trait") +
    "  fun f(): U8 iftype X <: U8 => 3\n";
  std::string other_clash =
    annotated_groups("\\noinline\\", "", "(A[X] & B[X])") +
    "  fun f(): U8 iftype X <: U8 => 3\n";

  TEST_COMPILE(src.c_str());
  TEST_ANNOTATION_CLASH(other_clash.c_str(), "expr",
    "and here, where the 'noinline' annotation is different");
}

TEST_F(TraitsTest, NodocStaysOnTheMethodItIsWrittenOn)
{
  const char* src =
    "trait T[X: Any val]\n"
    "  fun \\nodoc, noinline\\ f(): U8 => 1\n"
    "  fun \\nodoc\\ g(): U8 => 1\n"
    "  fun \\nodoc\\ h(): U8 => 1\n"
    "  fun \\nodoc\\ h(): U8 iftype X <: U8 => 2\n"
    "trait Sub[X: Any val] is T[X]\n"
    "primitive P[X: Any val] is Sub[X]\n";

  DO(test_compile(src, "traits"));

  auto has = [this](const char* type, const char* method, const char* name)
  {
    ast_t* def = ast_get(lookup_type(type), stringtab(opt.strtab, method));

    if(ast_id(def) == TK_METHODGROUP)
    {
      ast_t* unguarded = ast_child(def);
      EXPECT_EQ(ast_has_annotation(unguarded, name, opt.strtab),
        ast_has_annotation(ast_sibling(unguarded), name, opt.strtab));
      def = unguarded;
    }

    return ast_has_annotation(def, name, opt.strtab);
  };

  for(const char* method : {"f", "g", "h"})
  {
    EXPECT_TRUE(has("T", method, "nodoc")) << method;
    EXPECT_FALSE(has("Sub", method, "nodoc")) << method;
    EXPECT_FALSE(has("P", method, "nodoc")) << method;
  }

  EXPECT_TRUE(has("P", "f", "noinline"));
}


typedef enum
{
  // Z, Y, X and W are type parameters of the primitive.
  SETS_ON_TYPE,
  // They're type parameters of the method, and those of the primitive are their
  // constraints.
  SETS_ON_TYPE_FOR_METHOD,
  // They're type parameters of the method.
  SETS_ON_METHOD
} sets_place_t;

static std::string two_guards(const char* set, const char* first,
  const char* second, sets_place_t place)
{
  std::string own = std::string("Z: C ") + set + ", Y: Z, X: Z, W: C " + set;
  std::string params = (place == SETS_ON_TYPE) ? "[" + own + ", A: Any #any]" :
    (place == SETS_ON_METHOD) ? "[A: Any #any]" :
    std::string("[Q: C ") + set + ", V: C " + set + ", A: Any #any]";
  std::string f = std::string("  fun f") +
    ((place == SETS_ON_TYPE) ? "" : (place == SETS_ON_METHOD) ?
      "[" + own + "]" : "[Z: Q, Y: Q, X: Q, W: V]") + "(): U8";
  return "class C\ninterface Get[X: Any #any]\n  fun box get(): X\n"
    "primitive P" + params + "\n" +
    f + " => 3\n" +
    f + " iftype A <: " + first + " => 1\n" +
    f + " iftype A <: " + second + " => 2\n";
}

// Z's type argument can have any capability of its set, so A <: Z covers a
// later guard only if it does for each one.
TEST_F(TraitsTest, GuardOnTypeParamWithCapabilitySetDoesNotCoverAnotherType)
{
  const char* cases[][3] = {
    {"#read", "Z", "C val"},
    {"#send", "Z", "C val"},
    {"#share", "Z", "C val"},
    {"#alias", "Z", "C val"},
    {"#any", "Z", "C val"},
    {"#send", "Z", "Z!"},
    {"#any", "Z", "Z!"},
    {"#send", "Z!", "Z"},
    {"#any", "Z!", "Z"},
    {"#any", "Y", "Z!"},
    {"#read", "Z", "W"},
    {"#send", "Z", "W"},
    {"#share", "Z", "W"},
    {"#alias", "Z", "W"},
    {"#any", "Z", "W"},
    {"#read", "Get[Z] val", "Get[W] val"},
    // The first guard doesn't match when W isn't Z.
    {"#read", "W and W <: Z", "Z"},
    // W can be C iso and Z C tag.
    {"#any", "Z", "W and W! <: Z"},
    {NULL, NULL, NULL}};

  for(size_t i = 0; cases[i][0] != NULL; i++)
  {
    for(sets_place_t place : {SETS_ON_TYPE, SETS_ON_TYPE_FOR_METHOD,
      SETS_ON_METHOD})
    {
      std::string src =
        two_guards(cases[i][0], cases[i][1], cases[i][2], place);
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

// C is a class, so X's and Y's type arguments are Z's.
TEST_F(TraitsTest, GuardOnTypeParamWithCapabilitySetCoversTheSameTypeArgument)
{
  const char* sets[] = {"#read", "#send", "#share", "#alias", "#any", NULL};
  const char* guards[][2] = {
    {"Z", "Y"},
    {"Y", "Z"},
    {"X", "Y"},
    {"Get[Z] val", "Get[Y] val"},
    {"Get[Y] val", "Get[Z] val"},
    {"(Z | None)", "(None | Y)"},
    {"X", "Y or A <: Z"},
    // A further clause doesn't stop the coverage.
    {"X", "Y and Y <: C val"},
    {NULL, NULL}};
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  for(size_t i = 0; sets[i] != NULL; i++)
  {
    for(size_t j = 0; guards[j][0] != NULL; j++)
    {
      for(sets_place_t place : {SETS_ON_TYPE, SETS_ON_TYPE_FOR_METHOD,
      SETS_ON_METHOD})
      {
        std::string src =
          two_guards(sets[i], guards[j][0], guards[j][1], place);
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }
}

// a_in_b: the guard A <: b covers the guard A <: a. b_in_a: the reverse. A
// later guard that the first one covers is an error.
TEST_F(TraitsTest, GuardCoverageBetweenTypeParamsWithCapabilitySets)
{
  struct
  {
    const char* typeparams;
    const char* a;
    const char* b;
    bool a_in_b;
    bool b_in_a;
  } cases[] = {
    {"Z: C #read", "Z", "Z", true, true},
    {"Z: C #any", "Z", "Z", true, true},
    {"Z: C #any", "(Z | None)", "(None | Z)", true, true},
    {"Z: C #read", "Get[box->Z] val", "Get[box->Z] val", true, true},
    {"Z1: C val, Z2: C val", "Z1", "Z2", true, true},
    {"Z1: C box, Z2: Z1", "Z2", "Z1", true, true},
    // Only iso and trn differ with !.
    {"Z: C #read", "Z", "Z!", true, true},
    {"Z: C #share", "Z", "Z!", true, true},
    {"Z: C #alias", "Z", "Z!", true, true},
    {"Z: C #send", "Z", "Z!", false, false},
    {"Z: C #any", "Z", "Z!", false, false},
    // C is a class, so a type parameter bounded by Z has Z's type argument.
    {"Z: C #read, Y: Z", "Y", "Z", true, true},
    {"Z: C #any, Y: Z", "Y", "Z", true, true},
    {"Z: C #any, Y: Z", "Y!", "Z!", true, true},
    {"Z: C #read, Y: Z", "Y", "Z!", true, true},
    {"Z: C #any, Y: Z", "Y", "Z!", false, false},
    {"Z: C #any, Y: Z, X: Y", "X", "Z", true, true},
    {"Z: C #any, Y: Z, X: Z", "X", "Y", true, true},
    {"Z: C #any, Y: Z, X: Z, W: X", "W", "Y", true, true},
    {"Z: C #read, Y: Id[Z]", "Y", "Z", true, true},
    {"Z: C #any, Y: Id[Z], X: Id[Id[Z]]", "X", "Y", true, true},
    {"Z: C #read, Y: (Z & T #read)", "Y", "Z", true, true},
    {"Z: C #read, Y: (T #read & Id[Z]), X: Y", "X", "Z", true, true},
    {"Z: C #read, Y: With[Z]", "Y", "Z", true, true},
    {"Z: C #read, Y: Z!", "Y", "Z", true, true},
    {"Z: C #share, Y: Z!, X: Z!", "Y", "X", true, true},
    {"Z: (C #read & T #read), Y: Z", "Y", "Z", true, true},
    {"Z: CC #read, Y: Z", "Y", "Z", true, true},
    // Make has a constructor, so a type argument has to be a concrete type.
    {"Z: Make #read, Y: Z", "Y", "Z", true, true},
    {"Z: Make #read, Y: Z!", "Y", "Z", true, true},
    {"Z: Make #read, Y: Id[Z]", "Y", "Z", true, true},
    {"Z: Make #read, Y: (Z & T #read)", "Y", "Z", true, true},
    {"Z: Make #read, W: Make #read, X: (Z & W)", "Z", "W", true, true},
    {"Z: C #read, Y: Z", "Get[Y] val", "Get[Z] val", true, true},
    {"Z: C #read, W: C #read", "Get[Z] val", "Get[W] val", false, false},
    {"Z: C #any, Y: Z", "(Y | None)", "(None | Z)", true, true},
    // The same in a viewpoint.
    {"Z: C #read, Y: Z, W: C #read", "Get[W->Get[Y] ref] val",
      "Get[W->Get[Z] ref] val", true, true},
    {"Z: C #read, Y: Z, W: C val", "Get[Get[Y] val] val",
      "Get[W->Get[Z] ref] val", true, true},
    {"Z: C #read, Y: Z", "Get[box->Y] val", "Get[box->Z] val", true, true},
    {"Z: C #read, Y: Z, W: C #read", "Get[W->Y] val", "Get[W->Z] val", true,
      true},
    {"Z: C #read, Y: Z", "Get[Y->D ref] val", "Get[Z->D ref] val", true, true},
    {"Z: C #read, V: C #read, W: C #read", "Get[W->Get[V] ref] val",
      "Get[W->Get[Z] ref] val", false, false},
    // The same in the constraint of W.
    {"Z: C #read, Y: Z, W: Box[Get[Y] val] ref", "W", "Box[Get[Z] val] ref",
      true, true},
    {"Z: C #read, Y: Z, W: Box[Get[Y] val] ref, V: W", "V",
      "Box[Get[Z] val] ref", true, true},
    // V's constraint names X, whose constraint names Y.
    {"Z: C #read, Y: (Z & T val), X: (Y | None), V: Box[X] ref",
      "Two[V, Get[Y] val] ref", "Two[Box[X] ref, Get[Z] val] ref", true, true},
    {"V: Box[X] ref, X: (Y | None), Y: (Z & T val), Z: C #read",
      "Two[V, Get[Y] val] ref", "Two[Box[X] ref, Get[Z] val] ref", true, true},
    // Y can only be a C val here, so X's type argument is C val, None or
    // (C val | None).
    {"Z: C #read, Y: (Z & T val), X: (Y | None), V: Two[X, Y] ref", "V",
      "Two[X, Z] ref", true, true},
    {"V: Two[X, Y] ref, X: (Y | None), Y: (Z & T val), Z: C #read", "V",
      "Two[X, Z] ref", true, true},
    {"Z: C #read, Y: (Z & T val), W: (Y | None), X: (W | None), "
      "V: Two[X, Y] ref", "V", "Two[X, Z] ref", true, true},
    {"V: Two[X, Y] ref, X: (W | None), W: (Y | None), Y: (Z & T val), "
      "Z: C #read", "V", "Two[X, Z] ref", true, true},
    {"Z: C #read, X: C #read, W: Box[Get[X] val] ref", "W",
      "Box[Get[Z] val] ref", false, false},
    // The same in the type arguments of a class, and of interfaces with
    // different names.
    {"Z: C #read, Y: Z", "Box[Y] val", "Box[Z] val", true, true},
    {"Z: C #read, W: C #read", "Box[W] val", "Box[Z] val", false, false},
    {"Z: C #read, Y: Z", "Get[Y] val", "Get2[Z] val", true, true},
    // X's type argument has to be Z's and W's.
    {"Z: C #read, W: C #read, X: (Z & W)", "Z", "W", true, true},
    {"Z: C #any, W: C #any, X: (Z & W), Y: W", "Z", "Y", true, true},
    // T is a trait, so X's type argument can be a subtype of W's.
    {"Z: T #read, W: T #read, X: (Z & W)", "Z", "W", false, false},
    // X's type argument is Z's, and it has to be in constraint W.
    {"Z: C #read, W: T #read, X: (Z & W)", "Z", "W", true, false},
    {"Z: C #read, W: C #read, X: Both[Z, W]", "Z", "W", true, true},
    // Each X requires two of the type parameters to have the same type
    // argument.
    {"X4: (M3 & M4), X3: (M2 & M3), X5: (M4 & M5), X2: (M1 & M2), "
      "X6: (M5 & M6), X1: (Z & M1), X7: (M6 & W), Z: C #read, W: C #read, "
      "M1: C #read, M2: C #read, M3: C #read, M4: C #read, M5: C #read, "
      "M6: C #read", "Z", "W", true, true},
    // Z can only be a C val here.
    {"Z: C #read, Y: (Z & T val)", "Y", "Z", true, true},
    {"Z: C #read, Y: (Z & T val)", "Z", "C val", true, true},
    {"Z: C #read, Y: C val, X: (Z & Y)", "Z", "C val", true, true},
    {"Z: C #read, Y: C val, X: (Y & Z)", "Z", "C val", true, true},
    {"Z: (C #read & T val)", "Z", "C val", true, true},
    {"Z: (C #read & (T val | None))", "Z", "C val", true, true},
    // A type argument for C iso! is a C tag.
    {"Z: C iso!, Y: (Z & C #any)", "Y", "C tag", true, true},
    {"Z: C trn!, Y: (Z & C #any)", "Y", "C box", true, true},
    // Y's type argument can differ from Z's: Alias[Z] is Z!, and a union allows
    // another type.
    {"Z: C #any, Y: Alias[Z]", "Y", "Z", false, false},
    {"Z: C #read, Y: (Z | T #read)", "Y", "Z", false, false},
    {"Z: (C val | D val), Y: Z", "Y", "Z", true, false},
    // Y's type argument has the capability of Z's alias.
    {"Z: C #any, Y: Z!", "Y", "Z", false, false},
    {"Z: C #any, Y: Z!, X: Y", "X", "Y", true, true},
    {"Z: C #any, Y: Z!, X: Z", "Y", "X", false, false},
    // T is a trait, so a type parameter bounded by Z can have another type.
    {"Z: T #read, Y: Z", "Y", "Z", true, false},
    {"Z: T #read, Y: Z, X: Z", "X", "Y", false, false},
    // No constraint relates Z and W.
    {"Z: C #read, W: C #read", "Z", "W", false, false},
    {"Z: C #send, W: C #share", "Z", "W", false, false},
    {"Z: C #share, W: C #any", "Z", "W", false, false}};

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  for(auto& c : cases)
  {
    for(bool reverse : {false, true})
    {
      std::string src = std::string(
        "trait T\nclass C is T\nclass D\ntrait Make\n  new ref create()\n"
        "interface Get[X: Any #any]\n  fun box get(): X\n"
        "interface Get2[X: Any #any]\n  fun box get(): X\n"
        "class Box[X: Any #any]\n"
        "class Two[X: Any #any, Y: Any #any]\n"
        "type CC is C\n"
        "type Id[X: Any #any] is X\n"
        "type Alias[X: Any #any] is X!\n"
        "type With[X: C #read] is (X & T box)\n"
        "type Both[X: C #read, Y: C #read] is (X & Y)\n"
        "primitive P[") + c.typeparams + ", A: Any #any]\n"
        "  fun f(): U8 => 3\n"
        "  fun f(): U8 iftype A <: " + (reverse ? c.a : c.b) + " => 1\n"
        "  fun f(): U8 iftype A <: " + (reverse ? c.b : c.a) + " => 2\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(reverse ? c.b_in_a : c.a_in_b)
      {
        DO(test_expected_errors(src.c_str(), "verify", errs));
      } else {
        DO(test_compile(src.c_str(), "verify"));
      }
    }
  }
}

// Z's type argument is the primitive's Q.
TEST_F(TraitsTest, GuardOnMethodTypeParamCoversThePrimitivesTypeParam)
{
  const char* guards[][2] = {{"Z", "Q"}, {"Q", "Z"}, {NULL, NULL}};
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  for(size_t i = 0; guards[i][0] != NULL; i++)
  {
    std::string src = two_guards("#any", guards[i][0], guards[i][1],
      SETS_ON_TYPE_FOR_METHOD);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// T is a trait, so only the clause W <: Z makes W's type argument Z's, and with
// it X's.
TEST_F(TraitsTest, GuardClauseGivesTraitBoundedTypeParamOneTypeArgument)
{
  const char* guards[][2] = {
    {"Z", "W and W <: Z"},
    {"Get[Z] val", "Get[W] val and W <: Z"},
    {"Get[Z] val", "Get[X] val and W <: Z"},
    {"X", "Z and W <: Z"},
    {NULL, NULL}};
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  for(size_t i = 0; guards[i][0] != NULL; i++)
  {
    std::string src = std::string(
      "trait T\n"
      "class C is T\n"
      "interface Get[X: Any #any]\n"
      "  fun box get(): X\n"
      "primitive P[Z: C #read, W: T #read, X: W, A: Any #any]\n"
      "  fun f(): U8 => 3\n"
      "  fun f(): U8 iftype A <: ") + guards[i][0] + " => 1\n"
      "  fun f(): U8 iftype A <: " + guards[i][1] + " => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// Make has a constructor, so a type argument for Z has to be concrete. W <: Z
// gives W and Z the same type argument, and the constraints then give it to X
// and V.
TEST_F(TraitsTest, GuardClauseGivesOneTypeArgumentThroughOtherConstraints)
{
  const char* guards[][2] = {
    {"A <: X", "A <: Z and W <: Z"},
    {"A <: Box[X] val", "A <: Box[V] val and W <: Z"},
    {"A <: Box[V] val", "A <: Box[Z] val and W <: Z"},
    {NULL, NULL}};
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  for(size_t i = 0; guards[i][0] != NULL; i++)
  {
    std::string src = std::string(
      "trait T\n"
      "trait Make\n"
      "  new ref create()\n"
      "class Box[X: Any #any]\n"
      "primitive P[Z: Make #read, W: T #read, X: W, V: X, A: Any #any]\n"
      "  fun f(): U8 => 3\n"
      "  fun f(): U8 iftype ") + guards[i][0] + " => 1\n"
      "  fun f(): U8 iftype " + guards[i][1] + " => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// The first guard covers one alternative, and the second covers both. So the
// error names one guard, not several together.
TEST_F(TraitsTest, OneGuardThatCoversEachAlternativeIsReported)
{
  const char* src =
    "class C\n"
    "primitive P[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Y => 1\n"
    "  fun f(): U8 iftype A <: (Y | None) => 2\n"
    "  fun f(): U8 iftype A <: Z or A <: None => 3\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, GuardWithOneCapabilityOfAConstraintsSetIsABound)
{
  // Where the guard holds, a Hold[Y] is a Hold[C box]. A C #read is a subtype
  // of a C box, but that doesn't give Y its capability.
  const char* src =
    "class C\n"
    "class Hold[X: Any #any]\n"
    "trait T[A: C #read]\n"
    "  fun f(a: Hold[A]): (Hold[C box] | None) iftype A <: C box => a\n"
    "  fun f(a: Hold[A]): (Hold[C box] | None) => None\n"
    "class K[Y: C #read] is T[Y]\n"
    "  fun f(a: Hold[Y]): (Hold[Y] | None) iftype Y <: C box => a\n"
    "  fun f(a: Hold[Y]): (Hold[C box] | None) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


// Type parameters that must have the same type argument get one constraint,
// made from their declared ones. In each program, a declared constraint leads
// back to one of those type parameters, through a union or through Z!. A
// subtype check that followed it would never end.
TEST_F(TraitsTest, GuardsOnTypeParamsWhoseConstraintsNameEachOtherAreCompared)
{
  const char* programs[][3] = {
    // The type parameters, and the two guards.
    {"Z: C #read, V: (Z | None)", "V <: C val", "V <: Z"},
    {"V: (Z | None), Z: C #read", "V <: C val", "V <: Z"},
    {"Z: C #read, V: (Z | None)", "A <: C val", "A <: Z and V <: Z"},
    {"V: (Z | None), Z: C #read", "A <: C val", "A <: Z and V <: Z"},
    {"Z: C #read, V: (Z | None), X: (V & Z)", "A <: C val", "A <: X"},
    {"X: (Z & V), V: (Z | None), Z: C #read", "A <: C val", "A <: X"},
    {"Z: C #read, V: (Z | None), X: (Z & V)", "A <: Z", "A <: String"},
    {"Z: C #any, Y: Z!", "A <: C val", "A <: Y and Y <: Z"},
    {"Z: C #any, Y: (Z! & T #any)", "A <: C val", "A <: Y and Y <: Z"},
    {NULL, NULL, NULL}};

  for(size_t i = 0; programs[i][0] != NULL; i++)
  {
    std::string src = std::string(
      "trait T\n"
      "class C is T\n"
      "primitive P[") + programs[i][0] + ", A: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype " + programs[i][1] + " => 1\n"
      "  fun f(): U8 iftype " + programs[i][2] + " => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// K's type arguments for T give the clause A <: Z, and Z's constraint leads to
// A. A subtype check that followed it would never end.
TEST_F(TraitsTest, InheritedGuardOnATypeParamThatItsBoundNamesIsCompared)
{
  const char* src =
    "class C\n"
    "trait T[A: Any #any, P: Any #any, Q: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "  fun f(): U8 iftype A <: Q => 2\n"
    "class K[A: Any #any, W: (A | None), Z: (C #read & W)] is T[A, C val, Z]\n";

  DO(test_compile(src, "verify"));
}

// With one name for X, Y and Z, the clauses of the second guard are
// V <: (Z | None) and Z <: V, and each leads back to the other.
TEST_F(TraitsTest, GuardClausesThatBoundEachOtherAreCompared)
{
  const char* src =
    "class C\n"
    "primitive P[Z: C #read, X: Z, Y: Z, V: Any #any]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype V <: C val => 1\n"
    "  fun f(): U8 iftype V <: (X | None) and Y <: V => 2\n";

  DO(test_compile(src, "verify"));
}

// Z's constraint makes Y and Z one type parameter, which V's constraint names.
// The clause Y <: V bounds it by V, so each leads back to the other.
TEST_F(TraitsTest, GuardClauseThatLeadsBackThroughAConstraintIsCompared)
{
  const char* src =
    "class C\n"
    "primitive P[Y: C #read, Z: Y, V: (Z | None), A: Any #any]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: C val => 1\n"
    "  fun f(): U8 iftype A <: V and Y <: V and Y <: Z => 2\n";

  DO(test_compile(src, "verify"));
}

// In K, X's constraint names Y and makes X and Y one type parameter. T's guard
// for R has the clause Y <: X, so X can be the name for both.
TEST_F(TraitsTest, GuardClauseThatReversesAConstraintIsCompared)
{
  const char* src =
    "trait V\n"
    "class C is V\n"
    "trait T[A, P, Q, R]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "  fun f(): U8 iftype A <: Q and R <: Q => 2\n"
    "primitive K[Y: C #read, X: (Y & V #read), A: Any #any]\n"
    "  is T[A, C val, X, Y]\n";

  DO(test_compile(src, "verify"));
}

// C is a class, so C val <: Z holds only when Z's type argument is C val. K
// needs a body for T's last f only if T's guard for R doesn't cover it.
TEST_F(TraitsTest, GuardClauseLimitsTheTypeArgumentsToCompare)
{
  // K's type parameters, then T's type arguments for P, Q, R and S.
  const char* covered[][2] = {
    {"Z: C #read", "C val, Z, Z, C val"},
    {"Z: C #read", "CV, Z, Z, CV"},
    {"Z: C #read, Y: Z", "C val, Z, Y, C val"},
    {"Y: C #read, Z: G[Y] #read", "G[Y] val, Z, Z, G[Y] val"},
    {"Y: C #read, X: Y, Z: G[Y] #read", "G[X] val, Z, Z, G[Y] val"},
    {"Z: C #read", "C val, Z, G[C val] val, G[Z] val"},
    {"Z: C #read, Y: C val", "Y, Z, Z, C val"},
    {"Z: C #read, Y: (C #read & V val)", "Y, Z, Z, C val"},
    {"Z: C #read", "C val, Z!, Z, C val"},
    {"Z: C #read", "C val, (Z | None), Z, C val"},
    {"Z: C #read, Y: C #read", "Y!, Z, Z, Y"},
    {"Z: C #read, Y: C #read", "G[Y] val, G[Z] val, Z, Y"},
    {"Z: C #read, Y: C #read", "G[(Y | None)] val, G[(Z | None)] val, Z, Y"},
    {"Z: C #read, Y: C #read", "G[Get[Y] val] val, G[Get[Z] val] val, Z, Y"},
    {"Z: C #read, Y: C #read", "Tr[Y] val, Tr[Z] val, Z, Y"},
    // Y1 and Y2 have the same type argument. It is a C tag when Z's is a C iso.
    {"Z: C #any, Y1: Z!, Y2: Z!", "Z, Z, Y2, Y1"},
    {"Z: (C #any & W), W: V #send, Y1: Z!, Y2: Z!", "Z, Z, Y2, Y1"},
    // Y's type argument is Z's, and is also in constraint W.
    {"Z: C #read, W: V #read, Y: (Z & W)", "C val, Z, Z, C val"},
    {"Z: C #read, W: V #read, Y: (W & Z)", "C val, Z, Z, C val"},
    {"Z: Act #any, W: V #any, Y: (Z & W)", "Act tag, Z, Z, Act tag"},
    {"Z: Prim #read, W: V #read, Y: (Z & W)", "Prim val, Z, Z, Prim val"},
    {"Z: (V #read & C #read), W: V #read, Y: (Z & W)", "C val, Z, Z, C val"},
    // W allows only val, so Z can only be a C val.
    {"Z: C #read, W: V val, Y: (Z & W)", "C ref, C ref, Z, C val"},
    // Y has Z's type argument, so the comparison adds W to Z's constraint. Z
    // then has the capability set #send when its type argument is a C tag.
    {"Z: C #any, W: V #send, Y: (Z & W)", "C tag, Z, Z, C tag"},
    // The constraint's capability comes from the alias.
    {"Z: CB", "C box, Z, Z, C box"},
    // The guards name Z but not Y, which Z's constraint names.
    {"Y: C #read, Z: G[Y] #read", "G[C val] val, Z, Z, G[C val] val"},
    // Z can't be a C iso, although one part of its constraint allows it.
    {"Z: (C #any & (V val | V ref))", "C val, Z, Z, C val"},
    // Z can only be a C val.
    {"Z: (C #read & (V val | None)), Y: C #read", "C val, Y, Z, Y"},
    // The second guard never holds, because Y's type argument has to be Z's.
    {"Z: C #read, Y: Z", "(Y, Z), (C ref, C val), C ref, Z"},
    // The constraints of B1 to B7 name Z, but say nothing about the guards.
    // Their capabilities would give more combinations than the compiler
    // compares.
    {"Z: C #read, B1: ((Z | None) & C #any), B2: ((Z | None) & C #any), "
      "B3: ((Z | None) & C #any), B4: ((Z | None) & C #any), "
      "B5: ((Z | None) & C #any), B6: ((Z | None) & C #any), "
      "B7: ((Z | None) & C #any)", "C val, Z, Z, C val"},
    // The second guard never holds, because a C iso^ doesn't fit Z.
    {"Z: C #any", "C iso^, Z, C iso^, Z"},
    {NULL, NULL}};
  const char* not_covered[][2] = {
    // Nothing relates Z and W.
    {"Z: C #read, W: C #read", "C val, Z, W, C val"},
    // The second guard never holds, because Z can't have the capabilities of
    // both M and N. The compiler doesn't find that, and it doesn't find that
    // the first guard covers the second one either. So K needs a body.
    {"Z: C #read, M: C ref, N: C val", "(M, N), (Z, Z), C ref, Z"},
    {"Z: C #read, M: C box, N: C val", "(M, N), (Z, Z), C box, Z"},
    {"Z: C #read, M: C val, N: C box", "(M, N), (Z, Z), C val, Z"},
    {"Z: C #any, M: C tag, N: C val", "(M, N), (Z, Z), C tag, Z"},
    // Id[Z] val is a C val, whatever Z's type argument is.
    {"Z: C #read, W: C #read", "W, Id[Z] val, Z, W"},
    // Z can be a (V ref | V val).
    {"Z: V #read", "V val, Z, V val, Z"},
    // Z can be a C val or a (C val | V box).
    {"Z: (C val | V box)", "C val, Z, G[Z] val, G[C val] val"},
    {NULL, NULL}};
  const char* errs[] = {"no body found for method 'f'", NULL};

  std::string start =
    "trait V\n"
    "class C is V\n"
    "class G[X: Any #any]\n"
    "trait Tr[X: Any #any]\n"
    "interface Get[X: Any #any]\n"
    "  fun box get(): X\n"
    "actor Act is V\n"
    "primitive Prim is V\n"
    "type CV is C val\n"
    "type Id[X: Any #any] is X\n"
    "type CB is C box\n"
    "trait T[A: Any #any, P: Any #any*, Q: Any #any, R: Any #any*, "
      "S: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: R => 1\n"
    "  fun f(): U8 iftype A <: S and P <: Q\n"
    "class K[";

  for(size_t i = 0; covered[i][0] != NULL; i++)
  {
    std::string src = start + covered[i][0] + ", A: Any #any] is T[A, " +
      covered[i][1] + "]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }

  for(size_t i = 0; not_covered[i][0] != NULL; i++)
  {
    std::string src = start + not_covered[i][0] + ", A: Any #any] is T[A, " +
      not_covered[i][1] + "]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// In the clause Z <: Y, the constraints of Y and W name each other. A search
// for Z's bound that followed them would never end.
TEST_F(TraitsTest, GuardClauseWithAConstraintLoopOnItsRightIsCompared)
{
  const char* src =
    "trait val T\n"
    "primitive P[Z: W, Y: W, W: Y, A: Any #any]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: T => 1\n"
    "  fun f(): U8 iftype A <: Z and Z <: Y => 2\n";

  DO(test_compile(src, "verify"));
}

// T's guard has the clause C val <: Z and K's has Z <: C val, so Z's type
// argument is C val in both, and the guards match. The compiler finds that by
// comparing them for each combination of the capabilities of Z and the Ws,
// 3,888 in all. With 4 clauses in each guard that is 62,208 pairs of clauses,
// and with 5 it is 97,200, which is more than the compiler compares. In the
// last case the guards differ, and it finds that before it reaches the limit.
TEST_F(TraitsTest, OwnGuardWithTooManyCapabilityCombinationsIsAnError)
{
  const char* undecided =
    "cannot decide iftype specialization guard for inherited method 'f'";
  const char* no_body = "no body found for method 'f'";

  const struct { int clauses; const char* own; const char* error; } cases[] = {
    {4, "C val, W1, W2, W3, W4", NULL},
    {5, "C val, W1, W2, W3, W4", undecided},
    {5, "C val, V, W2, W3, W4", no_body}};

  for(auto& c : cases)
  {
    std::string declared, args, clause;

    for(int i = 3; i <= c.clauses; i++)
    {
      std::string n = "D" + std::to_string(i);
      declared += ", " + n + ": Any val";
      args += ", " + n;
      clause += " and " + n + " <: U8";
    }

    std::string src =
      "class C\n"
      "class Box[X1, X2, X3, X4, X5]\n"
      "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any" +
        declared + "]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: P and Q <: R" + clause + "\n"
      "class K[Z: C #read, W1: C #any, W2: C #any, W3: C #any, W4: C #any, "
        "V: C #any, A: Any #any" + declared + "]\n"
      "  is T[A, Box[Z, W1, W2, W3, W4] ref, C val, Z" + args + "]\n"
      "  fun f(): U8 iftype A <: Box[" + c.own + "] ref and Z <: C val" +
        clause + " => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error != NULL)
    {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    } else {
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

// No type argument satisfies Z's constraint in K, so the second guard never
// holds. A guard that never holds isn't reported as unreachable.
TEST_F(TraitsTest, GuardOnATypeParamWithNoPossibleCapabilityIsNotCovered)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "class Box[X: Any #any]\n"
    "trait Q[X: Any #any]\n"
    "  fun f[Z: (T box & X), A: Any #any](): U8 => 0\n"
    "  fun f[Z: (T box & X), A: Any #any](): U8\n"
    "    iftype A <: Box[C box] ref => 1\n"
    "  fun f[Z: (T box & X), A: Any #any](): U8\n"
    "    iftype A <: Box[Z] ref => 2\n"
    "primitive P is Q[C ref]\n";

  DO(test_compile(src, "verify"));
}

// The guards have 15,552 pairs of clauses, over all the combinations of
// capabilities, which is under the limit. The clauses from the constraints of
// W1 to W4 bring the count over it.
TEST_F(TraitsTest, ConstraintClausesCountTowardTheGuardComparisonLimit)
{
  const char* src =
    "trait V\n"
    "class C is V\n"
    "class Box[X1, X2, X3, X4, X5]\n"
    "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P and Q <: R => 1\n"
    "class K[Z: C #read, W1: (C #any & V #any), W2: (C #any & V #any), "
      "W3: (C #any & V #any), W4: (C #any & V #any), A: Any #any] "
      "is T[A, Box[Z, W1, W2, W3, W4] ref, C val, Z]\n"
    "  fun f(): U8 iftype A <: Box[C val, W1, W2, W3, W4] ref and "
      "Z <: C val => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The check whether I2[Z] val is a subtype of I1[Z] val stops without a result.
// The guards differ anyway, because U16 isn't a subtype of U8. Y has Z's type
// argument, so the compiler adds W to Z's constraint, and compares the guards
// with W there and without it. K's f doesn't replace T's, which needs a body.
TEST_F(TraitsTest, GuardsThatDifferInOneClauseAreDecidedWhenAnotherIsnt)
{
  const char* guards[][2] = {
    {"A <: P and B <: Q", "A <: I2[Z] val and B <: U16"},
    {"B <: Q and A <: P", "B <: U16 and A <: I2[Z] val"},
    {NULL, NULL}};
  const char* errs[] = {"no body found for method 'f'", NULL};

  for(size_t i = 0; guards[i][0] != NULL; i++)
  {
    std::string src =
      "trait V\n"
      "class C is V\n"
      "interface I1[X: Any #any]\n"
      "  fun box get(): X\n"
      "  fun box next(): I1[Array[X] ref] val\n"
      "interface I2[X: Any #any]\n"
      "  fun box get(): X\n"
      "  fun box next(): I2[Array[X] ref] val\n"
      "trait T[A: Any #any, B: Any #any, P: Any #any, Q: Any #any]\n"
      "  fun f(): U8 => 3\n"
      "  fun f(): U8 iftype " + std::string(guards[i][0]) + "\n"
      "class K[Z: C #read, W: V #read, Y: (Z & W), A: Any #any, "
        "B: Any #any] is T[A, B, I1[Z] val, U8]\n"
      "  fun f(): U8 iftype " + guards[i][1] + " => 2\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// C val <: Z holds when Z's type argument is a C val. The compiler finds that
// only without W in Z's constraint, and then the check whether I2[Z] val is a
// subtype of I1[C val] val stops without a result.
TEST_F(TraitsTest, GuardThatStopsWithOnlyTheClassInAConstraintIsAnError)
{
  // Only with W in Z's constraint does the compiler find that Z <: W holds.
  const char* clauses[] = {"", " and Z <: W", NULL};
  std::string start =
    "trait V\n"
    "class C is V\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P and Q <: R => 1\n"
    "class K[Z: (C #read & W), W: V #read, A: Any #any] "
      "is T[A, I1[C val] val, C val, Z]\n"
    "  fun f(): U8 iftype A <: I2[Z] val and Z <: C val";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  for(size_t i = 0; clauses[i] != NULL; i++)
  {
    std::string src = start + clauses[i] + " => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// With W in Z's constraint, the check whether I2[Z] val is a subtype of I1[(Z &
// W)] val stops without a result. Without W, the results of get already differ.
// That no doesn't settle the result, because the comparison with W could still
// find a yes.
TEST_F(TraitsTest, GuardThatStopsOnlyWithTheWholeConstraintIsAnError)
{
  const char* src =
    "trait V\n"
    "class C is V\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P and Q <: R => 1\n"
    "class K[Z: (C #read & W), W: V #read, A: Any #any] "
      "is T[A, I1[(Z & W)] val, C val, Z]\n"
    "  fun f(): U8 iftype A <: I2[Z] val and Z <: C val => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The guards match when Z's type argument is a D val and differ when it is a D
// ref. It isn't known whether a D ref satisfies Z's constraint, because the
// check whether it is an I1[U8] ref stops.
TEST_F(TraitsTest, GuardThatDiffersForAnUndecidedCapabilityIsAnError)
{
  const char* src =
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "class D\n"
    "  fun box get(): U8 => 0\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "trait T[A: Any #any, P: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "class K[Z: (D #read & (D val | I1[U8] ref)), A: Any #any] is T[A, Z]\n"
    "  fun f(): U8 iftype A <: D val => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// B <: None never holds, because None has no name method. So K needs no body
// for that f.
TEST_F(TraitsTest, GuardAgainstABoundThroughAnotherTypeParamNeverHolds)
{
  const char* src =
    "interface Named\n"
    "  fun name(): U8\n"
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: None\n"
    "class K[A: Named val, B: A] is T[B]\n";

  DO(test_compile(src, "verify"));
}

// B <: C val never holds, because C isn't an I for a reason that no guard
// changes: it has no method extra, or its m returns the wrong type. In the
// first two interfaces, m's guard also makes the check of C and I fail. The
// order of I's methods doesn't matter.
TEST_F(TraitsTest, GuardAgainstAnUnrelatedInterfaceWithGuardsNeverHolds)
{
  const char* m =
    "  fun box m[M: Any val, N: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, N: Any val](): U8 iftype M <: N\n";
  const char* wrong =
    "  fun box m[M: Any val, N: Any val](): None\n"
    "  fun box m[M: Any val, N: Any val](): None iftype M <: N\n";
  const char* extra = "  fun box extra(): None\n";
  std::string interfaces[] = {
    std::string(m) + extra, std::string(extra) + m, wrong};

  for(const std::string& methods : interfaces)
  {
    std::string src = "interface I\n" + methods +
      "class C\n"
      "  fun box m[M: Any val, N: Any val](): (U8 | String) => 0\n"
      "trait T[A: Any val]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: C val\n"
      "class K[A: I val, B: A] is T[B]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// A's type argument can only be a class in its constraint or a union of them,
// and none of the classes is an I. So the f for A <: I val can't run, and K
// needs no body for it.
TEST_F(TraitsTest, GuardThatEachClassInAConstraintFailsNeverHolds)
{
  const char* constraints[] = {
    "C val", "G[U8] val", "(C val | G[C val] val)", "G[Num] val", "Both",
    "G[(U8, Num)] val", "G[(U8 | None)] val"};

  for(const char* constraint : constraints)
  {
    std::string src =
      "interface I\n"
      "  fun box m[X: Any val](): (String | None)\n"
      "  fun box m[X: Any val](): String iftype X <: String\n"
      "class C\n"
      "  fun box m[X: Any val](): (String | None) => None\n"
      "class G[E: Any val]\n"
      "  fun box m[X: Any val](): (String | None) => None\n"
      "type Num is U8\n"
      "type Both is (C val | G[Num] val)\n"
      "trait T[A: Any val]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: I val\n"
      "class K[A: " + std::string(constraint) + "] is T[A]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// A can be a Leaf val, which is a HasSize val. None of these matter: Node's own
// size can't be compared yet, a NoSize val is never a HasSize val, and the order
// of the union.
TEST_F(TraitsTest, GuardThatOneClassInAConstraintPassesIsDecided)
{
  const char* constraints[] = {
    "(Node[Leaf val] ref | Leaf val)", "(Leaf val | Node[Leaf val] ref)",
    "(NoSize val | Leaf val)", "(Leaf val | NoSize val)"};

  for(const char* constraint : constraints)
  {
    std::string src =
      "interface HasSize\n"
      "  fun size(): USize\n"
      "class Leaf\n"
      "  fun size(): USize => 1\n"
      "class NoSize\n"
      "trait Sized[A: Any #any]\n"
      "  fun size(): USize => 0\n"
      "  fun size(): USize iftype A <: HasSize val => 1\n"
      "class Node[A: " + std::string(constraint) + "] is Sized[A]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));

    ast_t* f = ast_get(lookup_type("Node"), stringtab(opt.strtab, "size"));
    ASSERT_ID(TK_METHODGROUP, f);
    ASSERT_EQ(ast_childcount(f), 2u);
  }
}

// The guard of each m names the interface and the class one level below. C0
// isn't a J0. From there on, each C is a J if the C one level below isn't a J,
// because then no type satisfies the guards of m. So K's guard can hold for an
// odd number of levels, and never holds for an even one. Twice as many levels
// take less than four times the work.
TEST_F(TraitsTest, GuardsOnAChainOfInterfacesTakeLittleWork)
{
  const int counts[] = {3, 4, 8};
  size_t work[3];

  for(int i = 0; i < 3; i++)
  {
    int levels = counts[i];
    std::string src =
      "interface J0\n"
      "  fun box m[M: Any val](): (U8 | String)\n"
      "  fun box m[M: Any val](): U8 iftype M <: U8 val\n"
      "class C0\n"
      "  fun box m[M: Any val](): (U8 | String) => 0\n";

    for(int n = 1; n <= levels; n++)
    {
      std::string to = std::to_string(n);
      std::string from = std::to_string(n - 1);
      std::string m = "  fun box m[M: J" + from + " val](): ";
      std::string guard = " iftype M <: C" + from + " val";
      src += "interface J" + to + "\n" +
        m + "(U8 | String)\n" +
        m + "U8" + guard + "\n" +
        "class C" + to + "\n" +
        m + "(U8 | String) => 0\n" +
        m + "(U8 | String)" + guard + " => 0\n";
    }

    std::string last = std::to_string(levels);
    src +=
      "trait T[A: Any val]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: C" + last + " val => 1\n"
      "class K[A: J" + last + " val] is T[A]\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    subtype_count_work(true);
    size_t before = subtype_work_count();
    test_compile(src.c_str(), "verify");
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());

    ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));

    if((levels % 2) == 1)
    {
      ASSERT_ID(TK_METHODGROUP, f);
      ASSERT_EQ(ast_childcount(f), 2u);
    } else {
      ASSERT_ID(TK_FUN, f);
    }
  }

  ASSERT_LT(work[2], work[1] * 4);
}

// The guards match whether Z's type argument is a D val or a D ref. So it
// doesn't matter that it isn't known whether a D ref satisfies Z's constraint.
TEST_F(TraitsTest, GuardThatMatchesForAnUndecidedCapabilityReplaces)
{
  const char* src =
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "class C\n"
    "class D\n"
    "  fun box get(): U8 => 0\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "trait T[A: Any #any, B: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P and P <: Q and B <: R\n"
    "class K[W: C #read, Z: (D #read & (D val | I1[U8] ref)), A: Any #any,\n"
    "  B: Any #any] is T[A, B, C val, W, Z]\n"
    "  fun f(): U8 iftype A <: W and A <: C val and B <: Z => 2\n";

  DO(test_compile(src, "verify"));
}

// The guards differ when Z's type argument is a C ref. With B <: D val as a
// bound on B, the check whether E can be a B and an I1[U8] val stops. That
// doesn't make the result undecided.
TEST_F(TraitsTest, GuardWithABoundThatStopsACheckIsDecided)
{
  const char* src =
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "class C\n"
    "class D\n"
    "  fun box get(): U8 => 0\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "trait T[A: Any #any, B: Any #any, E: Any #any, P: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8\n"
    "    iftype A <: P and B <: D val and E <: B and E <: I1[U8] val => 1\n"
    "class K[Z: C #read, A: Any #any, B: Any #any, E: Any #any]\n"
    "  is T[A, B, E, Z]\n"
    "  fun f(): U8\n"
    "    iftype A <: C val and B <: D val and E <: B and E <: I1[U8] val\n"
    "  => 2\n";

  DO(test_compile(src, "verify"));
}

// Whether a D[C val, C val] is a HasX[C ref] isn't known when the compiler
// compares K's guards, because that depends on K's f. If a D is never a HasX,
// the guards match, because V's constraint then gives Z and Y the same type
// argument. The guard that D inherits also depends on K's f, so it is an error
// too.
TEST_F(TraitsTest, GuardThatDependsOnTheMethodInProgressIsAnError)
{
  const char* src =
    "class C\n"
    "interface HasF\n"
    "  fun box f(): U8\n"
    "interface HasX[X: Any #any]\n"
    "  fun box f(): U16\n"
    "trait S[A: Any #any, P: Any #any]\n"
    "  fun box f(): U8 => 0\n"
    "  fun box f(): U8 iftype A <: P => 1\n"
    "class D[X: C #read, Y: C #read]\n"
    "  is S[K[C val, C val, D[C val, C val] val, None, None, None] val,\n"
    "    HasF val]\n"
    "trait T[A: Any #any, B: Any #any, E: Any #any, P: Any #any, Q: Any #any]\n"
    "  fun box f(): U8 => 0\n"
    "  fun box f(): U8 iftype B <: None => 1\n"
    "  fun box f(): U8 iftype A <: P and E <: Q => 2\n"
    "class K[Z: C #read, Y: C #read,\n"
    "  V: (D[C val, C val] val & (D[Z, Y] val | HasX[Z] val)),\n"
    "  A: Any #any, B: Any #any, E: Any #any] is T[A, B, E, Z, V]\n"
    "  fun box f(): U8 iftype A <: Y and E <: V => 4\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The guards differ, because a D is never a C. Whether a D is a HasF isn't
// known when the compiler compares them, because that depends on K's f.
TEST_F(TraitsTest, GuardsThatDifferAreDecidedWhileAConstraintIsnt)
{
  const char* src =
    "interface HasF\n"
    "  fun box f(): U8\n"
    "class C\n"
    "trait T[A: Any #any, P: Any #any]\n"
    "  fun box f(): U8 => 0\n"
    "  fun box f(): U8 iftype A <: P => 1\n"
    "class K[Z: (D #read & HasF #read), A: Any #any] is T[A, Z]\n"
    "  fun box f(): U8 iftype A <: C val => 4\n"
    "class D is T[K[D val, C val] val, HasF val]\n";

  DO(test_compile(src, "verify"));
}

// The check whether a D val can be an I1[U8] val stops without a result, so it
// isn't known whether the last guard can hold.
TEST_F(TraitsTest, GuardThatMayNeverHoldIsAnErrorBehindAnotherGuard)
{
  const char* src =
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "class D\n"
    "  fun box get(): U8 => 0\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "primitive P[A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: None => 1\n"
    "  fun f(): U8 iftype A <: D val and A <: I1[U8] val => 2\n";

  const char* errs[] = {
    "cannot decide whether a previous guard shadows this specialization",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// Over all the combinations of capabilities, the guards have 34,992 pairs of
// clauses, and the clauses from Z's constraint have another 23,328. The total,
// 58,320, is under the limit. The first comparison of the guards doesn't
// find that Z <: X holds. The second one does, because X is in Z's constraint
// there, but it brings the count over the limit.
TEST_F(TraitsTest, SecondComparisonCountsTowardTheGuardComparisonLimit)
{
  const char* src =
    "trait V\n"
    "class C is V\n"
    "class Box[X1, X2, X3, X4, X5, X6]\n"
    "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P and Q <: R => 1\n"
    "class K[Z: (C #read & X), X: V #read, W1: C #any, W2: C #any, "
      "W3: C #any, W4: C #read, W5: C #read, A: Any #any] "
      "is T[A, Box[Z, W1, W2, W3, W4, W5] ref, C val, Z]\n"
    "  fun f(): U8 iftype A <: Box[C val, W1, W2, W3, W4, W5] ref and "
      "Z <: C val and Z <: X => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The guards differ, because Z's type argument can't be a U8, and so a U8 is
// never in constraint Z.
TEST_F(TraitsTest, GuardWithAConstraintThatNamesItselfCanBeCompared)
{
  const char* params[] = {
    "Z: G[Z] ref",
    "Z: G[Get[Z] val] #read",
    "Z: G[Y] ref, Y: G[Z] #read",
    NULL};
  const char* errs[] = {"no body found for method 'f'", NULL};

  for(size_t i = 0; params[i] != NULL; i++)
  {
    std::string src =
      "class G[X: Any #any]\n"
      "interface Get[X: Any #any]\n"
      "  fun box get(): X\n"
      "trait T[A: Any #any, P: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: P\n"
      "class K[" + std::string(params[i]) + ", A: Any #any] is T[A, Z]\n"
      "  fun f(): U8 iftype A <: U8 => 2\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// A Step is a Guarded, because no type is both a TagG and a GivesG. ponyc
// doesn't find that, and it finds no type arguments that show the opposite. So
// it can't tell whether a Step is a Guarded.
#define UNSHOWN_TYPES \
  "class TagG\n" \
  "  fun box g(): String tag => \"\"\n" \
  "interface HasG\n" \
  "  fun box g(): Any val\n" \
  "interface GivesG[X: Any val]\n" \
  "  fun box g(): X\n" \
  "interface Guarded\n" \
  "  fun box m[M: Any val, G: Any val](): (U8 | String)\n" \
  "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n" \
  "class Step\n" \
  "  fun box m[M: Any val, G: Any val](): (U8 | String) => 0\n" \
  "  fun box m[M: Any val, G: Any val](): (U8 | String)\n" \
  "    iftype M <: TagG val => \"\"\n" \
  "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val => 1\n"

// A check that compares an I1 with an I2 never ends, so it stops.
#define STOPPING_TYPES \
  "interface I1[X: Any #any]\n" \
  "  fun box get(): X\n" \
  "  fun box next(): I1[Array[X] ref] val\n" \
  "interface I2[X: Any #any]\n" \
  "  fun box get(): X\n" \
  "  fun box next(): I2[Array[X] ref] val\n"

// The type arguments decide each of these guards, so the specialization stays,
// and there is no error.
TEST_F(TraitsTest, InheritedGuardWithoutAProofIsUndecided)
{
  const char* traits[][2] = {
    {"iftype A <: Step val", "A: Guarded val"},
    {"iftype A <: Step val and A <: Guarded val", "A: Any #any"},
    {"iftype A <: (Step val & Guarded val)", "A: Any #any"}};

  for(auto& t : traits)
  {
    std::string src = std::string(UNSHOWN_TYPES) +
      "trait T[A]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 " + t[0] + " => 1\n"
      "class K[" + t[1] + "] is T[A]\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));

    ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
    ASSERT_ID(TK_METHODGROUP, f);
    ASSERT_EQ(ast_childcount(f), 2u);
  }
}

// The check of NoProof only lacks a proof, but the one of GivesUp stops.
TEST_F(TraitsTest, InheritedGuardWithoutAProofThatAlsoStopsIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES STOPPING_TYPES) +
    "interface R\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
    "  fun box next(): I1[Array[U8] ref] val\n"
    "class NoProof\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) => 0\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: TagG val => \"\"\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val => 1\n"
    "  fun box next(): I1[Array[U8] ref] val => next()\n"
    "class GivesUp\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) => 0\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val => 1\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "trait T[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: R val => 1\n"
    "class K[A: (NoProof val | GivesUp val)] is T[A]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// ponyc finds no proof that the first guard shadows the second one, or that it
// doesn't, so both specializations stay.
TEST_F(TraitsTest, ShadowingWithoutAProofIsNoError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "primitive P[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "  fun f(): U8 iftype A <: Step val => 2\n"
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "  fun f(): U8 iftype A <: Step val => 2\n"
    "class K[A: Any val] is T[A]\n";

  DO(test_compile(src.c_str(), "verify"));

  for(const char* name : {"P", "K"})
  {
    ast_t* f = ast_get(lookup_type(name), stringtab(opt.strtab, "f"));
    ASSERT_ID(TK_METHODGROUP, f);
    ASSERT_EQ(ast_childcount(f), 3u);
  }
}

// The comparison of the last guard with the first one only lacks a proof, but
// the one with the second guard stops.
TEST_F(TraitsTest, ShadowingWithoutAProofThatAlsoStopsIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES STOPPING_TYPES) +
    "class Both\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) => 0\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: TagG val => \"\"\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val => 1\n"
    "  fun box get(): U8 => 0\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "primitive Q[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "  fun f(): U8 iftype A <: I1[U8] val => 2\n"
    "  fun f(): U8 iftype A <: Both val => 3\n";

  const char* errs[] = {
    "cannot decide whether a previous guard shadows this specialization",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// If Y is a Step val, the two guards differ. B's constraint allows that only if
// a Step can be a Guarded. ponyc treats it as possible, because it can't rule
// it out. So K's method goes in front of the inherited ones and replaces none.
TEST_F(TraitsTest, OwnGuardThatDiffersOnlyIfAConstraintHoldsIsNoError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "trait T[A, D, P]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype D <: None => 1\n"
    "  fun f(): U8 iftype A <: P => 2\n"
    "class K[Y: Step #share, Z: (Guarded val | Step tag),\n"
    "  B: ((Y | None) & Z), A: Any #any, D: Any #any]\n"
    "  is T[A, D, Step tag]\n"
    "  fun f(): U8 iftype A <: Y => 4\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
  ASSERT_ID(TK_METHODGROUP, f);
  ASSERT_EQ(ast_childcount(f), 4u);
}

// The two guards hold for the same types if a Step is a Guarded. K's method
// then takes the place of the inherited one, behind the one for D. If not, it
// goes in front of both. Which one runs for a None as D depends on that.
TEST_F(TraitsTest, OwnGuardThatMatchesOnlyWithAProofIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "trait T[A, D, P]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype D <: None => 1\n"
    "  fun f(): U8 iftype A <: P => 2\n"
    "class K[A: Any #any, D: Any #any]\n"
    "  is T[A, D, (Step val | Guarded val)]\n"
    "  fun f(): U8 iftype A <: Guarded val => 4\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// S is a Super if M's guard always holds for a Step, and that lacks a proof. A
// no would silently select the wrong method.
TEST_F(TraitsTest, GuardWithoutAProofInAComparisonGivesNoAnswer)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface Super\n"
    "  fun box f[M: Step val](): U8\n"
    "class S\n"
    "  fun box f[M: Any val](): (U8 | String) => \"\"\n"
    "  fun box f[M: Any val](): U8 iftype M <: Guarded val => 1\n"
    "class Pick[A: Any val]\n"
    "  fun box apply(): String => \"not a Super\"\n"
    "  fun box apply(): String iftype A <: Super val => \"Super\"\n"
    "actor Main\n"
    "  new create(env: Env) => Pick[S val].apply()\n";

  const char* errs[] = {
    "cannot decide whether S val is a subtype of Super val in this iftype "
      "condition",
    NULL};

  DO(test_expected_errors(src.c_str(), "reach", errs));
}

// The two groups of methods agree whatever the guards turn out to be.
TEST_F(TraitsTest, ConversionWithTheSameUnprovenGuardsOnBothSidesCompiles)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface Target\n"
    "  fun box a[M: Guarded val](): (U8 | String)\n"
    "  fun box a[M: Guarded val](): U8 iftype M <: Step val\n"
    "class Impl\n"
    "  fun box a[M: Guarded val](): (U8 | String) => 0\n"
    "  fun box a[M: Guarded val](): U8 iftype M <: Step val => 1\n"
    "primitive Use\n"
    "  fun apply(i: Impl val): Target val => i\n";

  DO(test_compile(src.c_str(), "verify"));
}

// The check of the guard on A in T is the first to need the methods of D. The
// answer for the guard that D inherits from S must not depend on that check: it
// stays an error, and D doesn't silently lose the specialization.
TEST_F(TraitsTest, GuardOfAClassFirstUsedInAComparisonIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface HasF\n"
    "  fun box f(): U8\n"
    "interface Want\n"
    "  fun box g(): (HasF val | None)\n"
    "class Xx[E: Any val]\n"
    "  fun box g(): (D val | None) => None\n"
    "  fun box g(): None iftype E <: Guarded val => None\n"
    "  fun box g(): (D val | None) iftype E <: Step val => None\n"
    "trait T[A]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: Xx[Step val] val => 1\n"
    "class K[A: Want val] is T[A]\n"
    "trait S[B: Any val]\n"
    "  fun box f(): U8 => 0\n"
    "  fun box f(): U8 iftype B <: Guarded val => 1\n"
    "class D is S[Step val]\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    "cannot decide iftype specialization guard for inherited method 'k'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// K's guard matches the second one of T. If the first one shadows that, K's
// method goes in front of both, and if not, it takes the second one's place. C
// satisfies both guards, so which one runs depends on that.
TEST_F(TraitsTest, OwnGuardThatMatchesAMaybeShadowedOneIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface IStep\n"
    "  fun box extra(): U8\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "class C\n"
    "  fun box extra(): U8 => 0\n"
    "  fun box m[M: Any val, G: Any val](): U8 => 5\n"
    "trait T[A: Any val, P]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "  fun f(): U8 iftype A <: P => 2\n"
    "class K[A: Any val] is T[A, IStep val]\n"
    "  fun f(): U8 iftype A <: IStep val => 4\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// The check of m lacks a proof, and the one of next stops. The two are in one
// class, so the missing proof hides the stop. The specialization stays, and its
// guard is evaluated again when A's type argument is known.
TEST_F(TraitsTest, InheritedGuardWithoutAProofInAClassThatStopsIsUndecided)
{
  std::string src = std::string(UNSHOWN_TYPES STOPPING_TYPES) +
    "interface R\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
    "  fun box next(): I1[Array[U8] ref] val\n"
    "class B\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) => 0\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: TagG val => \"\"\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val => 1\n"
    "  fun box next(): I2[Array[U8] ref] val => next()\n"
    "trait T[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: R val => 1\n"
    "class K[A: B val] is T[A]\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
  ASSERT_ID(TK_METHODGROUP, f);
  ASSERT_EQ(ast_childcount(f), 2u);
}

// The check for shadowing in P ignores the missing proof, but Pick's guard
// needs it.
TEST_F(TraitsTest, GuardOnKnownTypesWithoutAProofAfterShadowingIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "primitive P[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "  fun f(): U8 iftype A <: Step val => 2\n"
    "class Pick[A: Any val]\n"
    "  fun box apply(): String => \"not a Guarded\"\n"
    "  fun box apply(): String iftype A <: Guarded val => \"Guarded\"\n"
    "actor Main\n"
    "  new create(env: Env) => Pick[Step val].apply()\n";

  const char* errs[] = {
    "cannot decide whether Step val is a subtype of Guarded val in this "
      "iftype condition",
    NULL};

  DO(test_expected_errors(src.c_str(), "reach", errs));
}

// The message says that ponyc can't tell, not that the methods never match.
TEST_F(TraitsTest, ConversionWithoutAProofSaysThatPonycCannotTell)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "primitive Use\n"
    "  fun apply(s: Step val): Guarded val => s\n";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type",
    "Step val^ is not a subtype of Guarded val: ponyc can't tell whether this "
    "method 'm' and the supertype's method below are ever chosen for the same "
    "types"));
}

// For a Super[U8], the last f stands in for the unguarded one. S doesn't match
// it, but the one before it is always chosen if a Step is a Guarded.
TEST_F(TraitsTest, SupertypeGuardWithoutAProofInAComparisonGivesNoAnswer)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface Super[X: Any val]\n"
    "  fun box f[M: Step val](): (U8 | String)\n"
    "  fun box f[M: Step val](): String iftype M <: Guarded val\n"
    "  fun box f[M: Step val](): U8 iftype X <: U8\n"
    "class S\n"
    "  fun box f[M: Step val](): String => \"\"\n"
    "class Pick[A: Any val]\n"
    "  fun box apply(): String => \"not a Super\"\n"
    "  fun box apply(): String iftype A <: Super[U8] val => \"Super\"\n"
    "actor Main\n"
    "  new create(env: Env) => Pick[S val].apply()\n";

  const char* errs[] = {
    "cannot decide whether S val is a subtype of Super[U8 val] val in this "
      "iftype condition",
    NULL};

  DO(test_expected_errors(src.c_str(), "reach", errs));
}

// For a Super[U8], the supertype's method is the second f or the last one, and
// ponyc can't tell which: the second is always chosen if a Step is a Guarded.
// The subtype's method returns a String, which doesn't match the last one.
TEST_F(TraitsTest, SupertypeGuardWithoutAProofSaysThatPonycCannotTell)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface Super[X: Any val]\n"
    "  fun box f[M: Step val](): (U8 | String)\n"
    "  fun box f[M: Step val](): String iftype M <: Guarded val\n"
    "  fun box f[M: Step val](): U8 iftype X <: U8\n"
    "class S\n"
    "  fun box f[M: Step val](): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Super[U8] box = S\n";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "right side must be a subtype of left side",
    "this method 'f' doesn't match the supertype's, and ponyc can't tell "
    "whether the two are ever chosen for the same types"));
}

TEST_F(TraitsTest, SubtypeErrorNamesTheRuleThatFails)
{
  struct
  {
    const char* type;
    const char* why;
  } cases[] =
  {
    {"class S\n"
      "  fun ref f() => None\n",
      "ref method is not a subtype of box method"},
    {"class \\nosupertype\\ S\n"
      "  fun f() => None\n",
      "S iso^ is not a subtype of I ref^: it is marked 'nosupertype'"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(c.type) +
      "interface I\n"
      "  fun box f()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: I = S\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "right side must be a subtype of left side", c.why));
  }
}

// ponyc can't tell whether the first guard covers the first alternative of the
// second one, but it doesn't cover the other. So the first guard doesn't shadow
// the second one.
TEST_F(TraitsTest, OwnGuardThatMatchesOneThatIsPartlyUnshadowedReplacesIt)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "  fun f(): U8 iftype A <: Step val or A <: U8 => 2\n"
    "class K[A: Any val] is T[A]\n"
    "  fun f(): U8 iftype A <: Step val or A <: U8 => 4\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
  ASSERT_ID(TK_METHODGROUP, f);
  ASSERT_EQ(ast_childcount(f), 3u);
}

// An own method with no guard overrides an inherited one whose guard always
// holds. An IStep is a Guarded, but ponyc finds no proof.
TEST_F(TraitsTest, OwnUnguardedMethodAndAGuardThatMayAlwaysHoldIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface IStep\n"
    "  fun box extra(): U8\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "class C\n"
    "  fun box extra(): U8 => 0\n"
    "  fun box m[M: Any val, G: Any val](): U8 => 5\n"
    "trait T[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "class K[A: IStep val] is T[A]\n"
    "  fun f(): U8 => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// Not every Guarded has the method extra, so the inherited specialization stays
// in front of the own method.
TEST_F(TraitsTest, OwnUnguardedMethodAndAGuardThatCanFailIsNoError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface IStep\n"
    "  fun box extra(): U8\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "class C\n"
    "  fun box extra(): U8 => 0\n"
    "  fun box m[M: Any val, G: Any val](): U8 => 5\n"
    "trait T[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: IStep val => 1\n"
    "class K[A: Guarded val] is T[A]\n"
    "  fun f(): U8 => 2\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
  ASSERT_ID(TK_METHODGROUP, f);
  ASSERT_EQ(ast_childcount(f), 2u);
}

// An IStep is a Guarded, but ponyc finds no proof. If the last inherited guard
// always holds, its method stands in for the unguarded one, and K's method goes
// in front of the one for D. If not, K's method takes the last one's place.
TEST_F(TraitsTest, OwnGuardThatEqualsOneThatMayAlwaysHoldIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "\n"
    "interface IStep\n"
    "  fun box extra(): U8\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "class C\n"
    "  fun box extra(): U8 => 0\n"
    "  fun box m[M: Any val, G: Any val](): U8 => 5\n"
    "trait T[A, D]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype D <: None => 1\n"
    "  fun f(): U8 iftype A <: Guarded val => 2\n"
    "class K[A: IStep val, D: Any #any] is T[A, D]\n"
    "  fun f(): U8 iftype A <: Guarded val => 4\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// With an own method, ponyc has to know about every inherited guard. This one
// would be safe to accept.
TEST_F(TraitsTest, OwnGuardNextToOneWithoutAProofIsAnError)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "\n"
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Step val and A <: Guarded val => 1\n"
    "class K[A: Any val] is T[A]\n"
    "  fun f(): U8 iftype A <: U8 => 2\n";

  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// A Mid is a Guarded, so T2 has T1's guarded method as its unguarded one. ponyc
// finds no proof that a Step is a Guarded, but K gets the method from T2.
TEST_F(TraitsTest, GuardProvenByTheTraitBetweenNeedsNoProofInTheClass)
{
  std::string src = std::string(UNSHOWN_TYPES) +
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "\n"
    "interface Mid\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "trait T1[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Guarded val => 1\n"
    "trait T2[B: Mid val] is T1[B]\n"
    "class K[E: Step val] is T2[E]\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
  ASSERT_ID(TK_FUN, f);
  ASSERT_ID(TK_NONE, ast_childidx(f, 5));
}

// With S's own constraint on M, ponyc finds no proof that a Wide isn't a
// Guarded. With Super's, it finds one for a Narrow: a WithG is no GivesG[Foo].
// Only that one counts, so S is definitely not a Super.
TEST_F(TraitsTest, GuardThatHasAProofOnlyForTheSupertypesConstraintsIsDecided)
{
  std::string src =
    "class val Foo\n"
    "class WithG\n"
    "  fun box g(): Foo val => Foo\n"
    "  fun box s(x: Foo val) => None\n"
    "interface HasG\n"
    "  fun box g(): Any val\n"
    "interface GivesG[X: Any val]\n"
    "  fun box g(): X\n"
    "  fun box s(x: X)\n"
    "interface Guarded\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
    "interface Wide\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: WithG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "interface Narrow\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "    iftype M <: WithG val and M <: GivesG[Foo val] val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "interface Super\n"
    "  fun box f[M: Narrow val](): U8\n"
    "class S\n"
    "  fun box f[M: Wide val](): (U8 | String) => \"\"\n"
    "  fun box f[M: Wide val](): U8 iftype M <: Guarded val => 1\n"
    "class Pick[A: Any val]\n"
    "  fun box apply(): String => \"not a Super\"\n"
    "  fun box apply(): String iftype A <: Super val => \"Super\"\n"
    "actor Main\n"
    "  new create(env: Env) => Pick[S val].apply()\n";

  DO(test_compile(src.c_str(), "reach"));
}

// The alternative with a Guarded never holds, because a Step isn't a HasG. So
// its missing proof doesn't count, and S is definitely not a Super.
TEST_F(TraitsTest, AlternativeThatNeverHoldsNeedsNoProof)
{
  const char* guards[] = {
    "M <: (Guarded val & HasG val) or M <: N",
    "M <: N or M <: (Guarded val & HasG val)"};

  for(const char* guard : guards)
  {
    std::string src = std::string(UNSHOWN_TYPES) +
      "interface Super\n"
      "  fun box f[M: Step val, N: Any val](): U8\n"
      "class S\n"
      "  fun box f[M: Any val, N: Any val](): (U8 | String) => \"\"\n"
      "  fun box f[M: Any val, N: Any val](): U8\n"
      "    iftype " + guard + " => 1\n"
      "class Pick[A: Any val]\n"
      "  fun box apply(): String => \"not a Super\"\n"
      "  fun box apply(): String iftype A <: Super val => \"Super\"\n"
      "actor Main\n"
      "  new create(env: Env) => Pick[S val].apply()\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "reach"));
  }
}

// A U8 shows that Never isn't a Shower: it's an Adds[U8] and a Muls[U8]. The
// two methods name no type that shows it.
TEST_F(TraitsTest, GuardOnATypeParameterInItsOwnConstraintIsDecided)
{
  const char* src =
    "interface val Adds[A]\n"
    "  fun add(a: A): A\n"
    "interface val Muls[A]\n"
    "  fun mul(a: A): A\n"
    "interface val Shower\n"
    "  fun show[A: Adds[A] val](a: A): (String | None)\n"
    "  fun show[A: Adds[A] val](a: A): String iftype A <: Muls[A] val\n"
    "primitive Never\n"
    "  fun show[A: Adds[A] val](a: A): (String | None) => None\n"
    "class Pick[A: Any val]\n"
    "  fun box apply(): String => \"not a Shower\"\n"
    "  fun box apply(): String iftype A <: Shower => \"a Shower\"\n"
    "actor Main\n"
    "  new create(env: Env) => Pick[Never].apply()\n";

  DO(test_compile(src, "reach"));
}

// Each type parameter names the one before it twice, so X12's exact type has
// X0's 4,096 times, and X3's has it 8 times.
TEST_F(TraitsTest, GuardWithATypeArgumentThatIsTooLargeToCompareIsAnError)
{
  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'",
    NULL};

  for(int count = 3; count <= 12; count += 9)
  {
    std::string classes;
    std::string params = "X0: C #read";

    for(int i = 1; i <= count; i++)
    {
      std::string n = std::to_string(i);
      std::string before = "X" + std::to_string(i - 1);
      classes += "class G" + n + "[X: Any #any, Y: Any #any]\n";
      params += ", X" + n + ": G" + n + "[" + before + ", " + before + "] ref";
    }

    std::string src =
      "class C\n" + classes +
      "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: P and Q <: R\n"
      "class K[" + params + ", A: Any #any] is T[A, X" +
        std::to_string(count) + ", C val, X0]\n"
      "  fun f(): U8 iftype A <: X" + std::to_string(count) +
        " and X0 <: C val => 2\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(count == 3)
      DO(test_compile(src.c_str(), "verify"));
    else
      DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// The guards match, and with one name for Y and Z they are the same. The
// compiler finds that without comparing them for each combination of
// capabilities, which would be too many.
TEST_F(TraitsTest, GuardsThatDifferOnlyInNamesAreCovered)
{
  const char* src =
    "class C\n"
    "class Box[X1, X2, X3, X4, X5, X6, X7, X8]\n"
    "primitive P[Z: C #read, Y: Z, W1: C #any, W2: C #any, W3: C #any, "
      "W4: C #any, W5: C #any, W6: C #any, W7: C #any, A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Box[Z, W1, W2, W3, W4, W5, W6, W7] ref => 1\n"
    "  fun f(): U8 iftype A <: Box[Y, W1, W2, W3, W4, W5, W6, W7] ref => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The method's X: (V & V2) relates V and V2, and the primitive's U1 and U2 then
// relate those to Z and W.
TEST_F(TraitsTest, GuardUsesConstraintsOfMethodAndTypeTogether)
{
  const char* src =
    "class C\n"
    "primitive P[Z: C #read, V: C #read, V2: C #read, W: C #read, "
      "U1: (Z & V), U2: (V2 & W)]\n"
    "  fun f[X: (V & V2), M: Any ref](): U8 => 3\n"
    "  fun f[X: (V & V2), M: Any ref](): U8 iftype M <: Z => 1\n"
    "  fun f[X: (V & V2), M: Any ref](): U8 iftype M <: W => 2\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The guards differ, because W can be a C val. X1 to X7 have 279,936
// combinations of capabilities. If the compiler went through those before it
// tried another capability for W, it would stop first.
TEST_F(TraitsTest, GuardComparisonStartsWithTheTypeParamsThatTheGuardsName)
{
  const char* src =
    "class C\n"
    "class Two[X, Y]\n"
    "class Box[X1, X2, X3, X4, X5, X6, X7]\n"
    "trait T[A: Any #any, P: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "class K[X1: C #any, X2: C #any, X3: C #any, X4: C #any, X5: C #any, "
      "X6: C #any, X7: C #any, V: Box[X1, X2, X3, X4, X5, X6, X7] ref, "
      "W: C #read, A: Any #any] is T[A, Two[V, W] ref]\n"
    "  fun f(): U8 iftype A <: Two[V, C ref] ref => 2\n";

  DO(test_compile(src, "verify"));
}

// Only type arguments of G name Z in the constraints of B1 to B7, so they say
// nothing about the guards. Comparing the guards for each combination of their
// capabilities too would be more than the compiler does.
TEST_F(TraitsTest, OtherTypeParamsDontCountInAGuardComparison)
{
  const char* own[] = {"C ref", "C val", "Y", NULL};

  for(size_t i = 0; own[i] != NULL; i++)
  {
    std::string src = std::string(
      "trait V\n"
      "class C is V\n"
      "class G[X: Any #any]\n"
      "trait T[A: Any #any, P: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: P => 1\n"
      "class K[Z: (C #read & (V val | None)), Y: Z, B1: G[Z] #any, "
        "B2: G[Z] #any, B3: G[Z] #any, B4: G[Z] #any, B5: G[Z] #any, "
        "B6: G[Z] #any, B7: G[Z] #any, A: Any #any] is T[A, Z]\n"
      "  fun f(): U8 iftype A <: ") + own[i] + " => 2\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// Each guard has more parts than the compiler splits a guard into. When Z is a
// C val, so is Y. The compiler doesn't compare the parts past the limit, so it
// can't decide whether the first guard covers the second.
TEST_F(TraitsTest, GuardWithTooManyPartsIsNotFoundToCover)
{
  std::string declared, subs, sups;

  for(int i = 0; i < 260; i++)
  {
    std::string name = "A" + std::to_string(i);
    declared += ", " + name + ": Any val";
    subs += ((i > 0) ? ", " : "") + name;
    sups += (i > 0) ? ", U8" : "U8";
  }

  std::string clause = " and (" + subs + ") <: (" + sups + ")";
  std::string src =
    "class C\n"
    "primitive P[Z: C #read, Y: Z" + declared + "]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Y <: C val" + clause + " => 1\n"
    "  fun f(): U8 iftype Z <: C val" + clause + " => 2\n";

  const char* errs[] = {"cannot decide whether a previous guard shadows this "
    "specialization", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// The guards match. X's exact type nests G five levels deep, and B's clauses
// add one more.
TEST_F(TraitsTest, GuardWithADeeplyNestedExactTypeCanBeCompared)
{
  const char* src =
    "class C\n"
    "class G[X: Any #any]\n"
    "trait T[A: Any #any, B: Any #any, Q: Any #any, R: Any #any, S: Any #any]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: R and R <: Q and B <: S\n"
    "class K[Z: C #read, A: C #read, B: Any #any,\n"
    "  X: G[G[G[G[C val] ref] ref] ref] ref]\n"
    "  is T[A, B, Z, C val, (G[X] ref | None)]\n"
    "  fun f(): U8\n"
    "    iftype A <: Z and A <: C val and B <: (None | G[X] ref) => 4\n";

  DO(test_compile(src, "verify"));
}

// W's constraint is large as it is written. It doesn't count toward the limit
// on the size of the exact types, because it names no type parameter that the
// comparison replaces.
TEST_F(TraitsTest, GuardWithALargeWrittenConstraintCanBeCompared)
{
  std::string elements = "C val";

  for(int i = 1; i < 200; i++)
    elements += ", C val";

  std::string src =
    "class C\n"
    "class G[X: Any #any]\n"
    "class Two[X: Any #any, Y: Any #any]\n"
    "trait T[A: Any #any, P: Any #any, Q: Any #any, R: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P and Q <: R\n"
    "class K[Z: C #read, Y: G[Z] ref, W: G[(" + elements + ")] ref, "
      "A: Any #any] is T[A, Two[Y, W] ref, C val, Z]\n"
    "  fun f(): U8 iftype A <: Two[Y, W] ref and Z <: C val => 2\n";

  DO(test_compile(src.c_str(), "verify"));
}

// B <: G[Z] val holds only when Y and Z have the same type argument, so A <: Z
// covers A <: Y. The first guard has more parts than the compiler splits a
// guard into, so the compiler cannot decide whether it covers the second guard
// and reports a compile error.
TEST_F(TraitsTest, GuardWithTooManyPartsCannotBeDecidedIsAnError)
{
  std::string declared, subs, sups;

  for(int i = 0; i < 260; i++)
  {
    std::string name = "D" + std::to_string(i);
    declared += ", " + name + ": U8";
    subs += ((i > 0) ? ", " : "") + name;
    sups += (i > 0) ? ", U8" : "U8";
  }

  std::string src =
    "class C\n"
    "class G[X: Any #any]\n"
    "primitive P[Z: C #read, Y: C #read, B: G[Y] val, A: Any #any" +
      declared + "]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Z and (" + subs + ") <: (" + sups + ") => 1\n"
    "  fun f(): U8 iftype A <: Y and B <: G[Z] val => 2\n";

  const char* errs[] = {"cannot decide whether a previous guard shadows this "
    "specialization", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

// With one name for Y and Z, the comparison of I1 with I2 stops because each
// next has a larger type argument, so the compiler reports an indeterminate
// comparison as a compile error.
TEST_F(TraitsTest, GuardComparisonThatStopsOnlyWithOneTypeArgumentIsAnError)
{
  const char* src =
    "class C\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "primitive P[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: I1[Y] val => 1\n"
    "  fun f(): U8 iftype A <: I2[Z] val => 2\n";

  const char* errs[] = {"cannot decide whether a previous guard shadows this "
    "specialization", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// In N[Z, Y], the clause P <: Q is Z <: Y. Y's constraint names Z, and that
// doesn't make Z bound itself. So the clause is a bound on Z beside Z's
// declared one, and K's result Z fits the guarded f's result.
TEST_F(TraitsTest, GuardClauseWithABoundedTypeParamOnItsRightIsABound)
{
  for(const char* constraint : {"Z", "(Z & I val)", "(Z | None)"})
  {
    for(const char* result : {"Q", "T"})
    {
      std::string src = std::string("interface I\n"
        "trait val T\n"
        "interface N[P: T, Q: Any val]\n"
        "  fun f(x: P): Any val\n"
        "  fun f(x: P): ") + result + " iftype P <: Q\n"
        "class K[Z: T]\n"
        "  fun f(x: Z): Z => x\n"
        "primitive X\n"
        "  fun g[Z: T, Y: " + constraint +
        "](k: K[Z] box): N[Z, Y] box => k\n";
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

// As in GuardComparisonThatStopsOnlyWithOneTypeArgumentIsAnError, the
// comparison of T's two guards stops, so the compiler reports an indeterminate
// inherited-guard error.
TEST_F(TraitsTest, InheritedMethodWhoseGuardComparisonStopsIsAnError)
{
  const char* src =
    "class C\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[A, P, Q]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "  fun f(): U8 iftype A <: Q => 2\n"
    "trait U[A, P, Q]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q => 6\n"
    "class K[Z: C #read, Y: Z, A: Any #any]\n"
    "  is (T[A, I1[Y] val, I2[Z] val] & U[A, I1[Y] val, I2[Z] val])\n";
  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'", NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// The comparison of K's guard with the inherited one stops only when it uses
// that Y's type argument is Z's. If the guards match, K's f takes the place
// of the inherited one, so K can't be compiled without an answer.
TEST_F(TraitsTest, OwnGuardThatCannotBeComparedWithAnInheritedOneIsAnError)
{
  const char* src =
    "class C\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[A, P]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "class K[Z: C #read, Y: Z, A: Any #any] is T[A, I1[Y] val]\n"
    "  fun f(): U8 iftype A <: I2[Z] val => 2\n";
  const char* errs[] = {
    "cannot decide iftype specialization guard for inherited method 'f'", NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// K's guard can't be compared with T's guard for Q. K's f doesn't take the
// place of a method that T's guard for P covers, so that isn't an error.
TEST_F(TraitsTest, OwnGuardIsNotComparedWithACoveredInheritedOne)
{
  const char* src =
    "class C\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[A, P, Q]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: (P | None) => 1\n"
    "  fun f(): U8 iftype A <: Q => 2\n"
    "class K[Z: C #read, Y: Z, A: Any #any] is T[A, I1[Y] val, I1[Z] val]\n"
    "  fun f(): U8 iftype A <: I2[Z] val => 4\n";

  DO(test_compile(src, "verify"));
}

// The guard for P covers the inherited method for Q, which has no body or two.
// C iso^ as Y's type argument when Z's is C iso would select it. U takes
// everything but the method for Q from T, because the types that K lists must
// have the same guards, and only the method for Q can conflict.
TEST_F(TraitsTest, TypeArgumentThatSelectsInheritedMethodWithoutBodyIsRejected)
{
  const char* provides[][2] = {
    {"", "T[A, Y, Z]"},
    {" => 1", "(T[A, Y, Z] & U[A, Y, Z])"},
    {"", "(T[A, Y, Z] & U[A, Y, Z])"},
    {"", "(U[A, Y, Z] & T[A, Y, Z])"},
    {NULL, NULL}};

  for(size_t i = 0; provides[i][0] != NULL; i++)
  {
    std::string prefix = std::string(
      "class C\n"
      "trait T[A: Any #any, P: Any #any, Q: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: P => 2\n"
      "  fun f(): U8 iftype A <: Q") + provides[i][0] + "\n"
      "trait U[A: Any #any, P: Any #any, Q: Any #any] is T[A, P, Q]\n"
      "  fun f(): U8 iftype A <: Q => 5\n"
      "class K[Z: C #any, Y: Z, A: Any #any] is " + provides[i][1] + "\n"
      "actor Main\n"
      "  new create(env: Env) => ";
    SCOPED_TRACE(prefix);
    TearDown();
    SetUp();
    TEST_ERRORS_1((prefix + "K[C iso, C iso^, C iso].f()\n").c_str(),
      "type argument is outside its constraint");
    TearDown();
    SetUp();
    DO(test_compile((prefix + "K[C iso, C iso, C iso].f()\n").c_str(), "ir"));
  }
}

// The type arguments of K never select the last specialization of eq, so it is
// dropped from both traits regardless of which one gives it a body, and a
// match on K matches the type alone in either order.
TEST_F(TraitsTest, MatchOnPrimitiveWithOneBodyForEqThatNeverRuns)
{
  const char* bodies[][2] = {
    {" => this is that", ""},
    {"", " => this is that"}};

  for(auto& body : bodies)
  {
    for(const char* provides :
      {"(T1[A, Y, Z] & T2[A, Y, Z])", "(T2[A, Y, Z] & T1[A, Y, Z])"})
    {
      std::string src = std::string(
        "class C\n"
        "trait val T1[A: Any #any, P: Any #any, Q: Any #any]\n"
        "  fun eq(that: Any tag): Bool => this is that\n"
        "  fun eq(that: Any tag): Bool iftype A <: P => this is that\n"
        "  fun eq(that: Any tag): Bool iftype A <: Q") + body[0] + "\n"
        "trait val T2[A: Any #any, P: Any #any, Q: Any #any] is T1[A, P, Q]\n"
        "  fun eq(that: Any tag): Bool iftype A <: Q" + body[1] + "\n"
        "primitive K[Z: C #read, Y: Z, A: Any #any] is " + provides + "\n"
        "primitive PP\n"
        "  fun f[Z: C #read, Y: Z, A: Any #any](x: (K[Z, Y, A] | None)): U8 =>"
        "\n"
        "    match \\exhaustive\\ x\n"
        "    | K[Z, Y, A] => 1\n"
        "    | None => 2\n"
        "    end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

// The guard P <: Q and A <: P covers the next one in U, where P is Y and Q is
// Z, because P <: Q gives both the same type argument. In K it's false, because
// a C iso^ isn't in constraint C iso. So K has no specialization from U.
TEST_F(TraitsTest, CoveredInheritedMethodIsComparedAgainInEachType)
{
  const char* provides[] = {
    "(V[A, C iso^] & U[C iso, C iso^, A])",
    "(U[C iso, C iso^, A] & V[A, C iso^])",
    NULL};
  const char* errs[] = {
    "provided types have different iftype specializations of method 'f', local "
      "unguarded method and specialization required",
    NULL};

  for(size_t i = 0; provides[i] != NULL; i++)
  {
    std::string src = std::string(
      "class C\n"
      "trait V[A: Any #any, P: Any #any*]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype A <: P\n"
      "  fun f(): U8 iftype A <: C iso => 7\n"
      "trait T[A: Any #any, P: Any #any*, Q: C #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype P <: Q and A <: P => 2\n"
      "  fun f(): U8 iftype P <: Q and A <: Q => 1\n"
      "trait U[Z: C #any, Y: Any #any*, A: Any #any] is T[A, Y, Z]\n"
      "class K[A: Any #any] is ") + provides[i] + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// The guard narrows A from C tag to Y, so A's constraints lead to Z through
// the narrowing and not through A's declaration. Y can be C tag when Z is
// C iso.
TEST_F(TraitsTest, GuardThatNarrowsToTypeParamWithAliasedConstraint)
{
  const char* src =
    "class C\n"
    "primitive P[Z: C #any, Y: Z!, A: C tag]\n"
    "  fun f(): U8 => 3\n"
    "  fun f(): U8 iftype A <: Z => 1\n"
    "  fun f(): U8 iftype A <: Y => 2\n";

  DO(test_compile(src, "verify"));
}

// K's guard matches the same types as both inherited ones. Per-trait
// simplification and provides checking drop the covered specialization for Q,
// and K's local specialization replaces the one for P.
TEST_F(TraitsTest, OwnGuardDropsOtherCoveredInheritedMethod)
{
  const char* src =
    "class C\n"
    "trait T[A, P, Q]\n"
    "  fun box f(): C box => C\n"
    "  fun box f(): C box iftype A <: P => C\n"
    "  fun box f(): C ref iftype A <: Q => C\n"
    "class K[Z: C #read, W: Z, X: Z, Y: Z, A: C #read] is T[A, X, Y]\n"
    "  fun box f(): C ref iftype A <: W => C\n";

  DO(test_compile(src, "verify"));

  ast_t* k = lookup_type("K");
  ASSERT_NE((void*)NULL, k);
  ast_t* group = ast_get(k, stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(group));
  ASSERT_EQ(2u, ast_childcount(group));
}

// The guards name only f's own type parameters, and V and W are the same type
// because Y's type argument has to be Z's.
TEST_F(TraitsTest, CoveredInheritedMethodThroughMethodTypeParamConstraints)
{
  const char* src =
    "class C\n"
    "class G[X: Any #any]\n"
    "interface Get[X: Any #any]\n"
    "  fun box get(): X\n"
    "trait T[P: Any #any, Q: Any #any]\n"
    "  fun f[A: Any ref, V: G[Get[P] val] ref, W: G[Get[Q] val] ref](): U8 =>\n"
    "    0\n"
    "  fun f[A: Any ref, V: G[Get[P] val] ref, W: G[Get[Q] val] ref](): U8\n"
    "    iftype A <: V => 1\n"
    "  fun f[A: Any ref, V: G[Get[P] val] ref, W: G[Get[Q] val] ref](): U8\n"
    "    iftype A <: W\n"
    "class K[Z: C #read, Y: Z] is T[Y, Z]\n";

  DO(test_compile(src, "verify"));
}

// The first clause makes A's constraint (J val & B). The second makes B's
// (I val & A), and that A leads to B as it was declared. Both are bounds, so
// B fits A.
TEST_F(TraitsTest, GuardClausesInOppositeDirectionsAreBothBounds)
{
  const char* src =
    "interface val I\n"
    "  fun i(): None\n"
    "interface val J\n"
    "  fun j(): None\n"
    "interface N[A: J val, B: I val]\n"
    "  fun f(b: B): Any val\n"
    "  fun f(b: B): A iftype B <: A\n"
    "class K[A: J val, B: I val]\n"
    "  fun f(b: B): B => b\n"
    "  fun f(b: B): B iftype A <: B => b\n"
    "primitive X\n"
    "  fun g[A: J val, B: I val](k: K[A, B] box): N[A, B] box => k\n";

  DO(test_compile(src, "verify"));
}

// T's guard for Q is Y <: box->Z, which becomes Z <: box->Z when it is compared
// with the guard for P, or it is Z <: box->Z already. That must not make Z
// bound itself.
TEST_F(TraitsTest, GuardClauseWithAViewpointOfItsOwnTypeParamIsCompared)
{
  const char* args[] = {"Y, box->W, box->Z", "Z, box->W, box->Z", NULL};

  for(size_t i = 0; args[i] != NULL; i++)
  {
    std::string src = std::string(
      "trait T1\n"
      "  new ref create()\n"
      "trait T2\n"
      "trait T[A, P, Q]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A <: P => 1\n"
      "  fun f(): U8 iftype A <: Q => 2\n"
      "class K[Z: T1 #read, Y: Z, W: T2 #read] is T[") + args[i] + "]\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

// The guard P <: Q always holds, and Q <: P covers it because Y's type
// argument has to be Z's. P <: Q stays as a covered trailing fallback instead
// of replacing child 0, so only reachable Q <: P has a body conflict.
TEST_F(TraitsTest, CoveredInheritedMethodThatAlwaysRunsDoesNotPromote)
{
  const char* provides[] = {"(V[Y, Z] & T[Y, Z])", "(T[Y, Z] & V[Y, Z])", NULL};
  const char* errs[] = {
    BODY_AND_NO_BODY("f"),
    NULL};

  for(size_t i = 0; provides[i] != NULL; i++)
  {
    std::string src = std::string(
      "class C\n"
      "trait V[P, Q]\n"
      "  fun f(): U8 => 7\n"
      "  fun f(): U8 iftype Q <: P\n"
      "trait T[P, Q]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype Q <: P => 1\n"
      "  fun f(): U8 iftype P <: Q => 2\n"
      "class K[Z: C #read, Y: Z] is ") + provides[i] + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// The f for P <: Q can't take the unguarded one's place, because the String
// result of the f before it doesn't fit U8.
TEST_F(TraitsTest, CoveredInheritedMethodThatAlwaysRunsStaysBesideAnother)
{
  const char* src =
    "class C\n"
    "trait T[P, Q]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): String iftype Q <: P => \"\"\n"
    "  fun f(): U8 iftype P <: Q => 2\n"
    "class K[Z: C #read, Y: Z] is T[Y, Z]\n";

  DO(test_compile(src, "verify"));
}

// K also takes the unguarded f and the f for P from two sets of type arguments,
// and that is an error. The f for Q can't run, so it doesn't count.
TEST_F(TraitsTest, CoveredInheritedMethodIsNotCountedForTwoSetsOfTypeargs)
{
  const char* src =
    "class C\n"
    "trait T[A, P, Q, R]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "  fun f(): U8 iftype A <: Q => 2\n"
    "class K[Z: C #read, Y: Z, A: Any #any] is\n"
    "  (T[A, Y, Z, U8] & T[A, Y, Z, U16])\n";

  const char* errs[] = {
    "K can't take T's method 'f' under two sets of type arguments", NULL};
  const char* frame0[] = {
    "T[A #any, Y #read, Z #read, U8 val] comes from here",
    "T[A #any, Y #read, Z #read, U16 val] comes from here",
    "the method is here",
    "K takes 1 more of T's methods this way",
    NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

// The guard A <: Get[Y] val always holds, because Y's type argument has to be
// Z's. So the unguarded f doesn't need a body.
TEST_F(TraitsTest, GuardThatHoldsByASharedTypeArgumentIsAlwaysTrue)
{
  for(bool shared : {true, false})
  {
    std::string src = std::string("class C\n"
      "interface Get[X: Any #any]\n"
      "  fun box get(): X\n"
      "trait T[A, P]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype A <: P => 1\n"
      "class K[Z: C #read, Y: ") + (shared ? "Z" : "(Z | None)") +
      ", A: Get[Z] val] is T[A, Get[Y] val]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(shared)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {"no body found for method 'f'", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

// In K, the specializations of both traits always hold, so K has two defaults.
// A local specialization doesn't decide which one to use.
TEST_F(TraitsTest, SpecializationsThatAlwaysHoldClash)
{
  for(const char* provides : {"(T1[Y, Z] & T2[Z, Y])", "(T2[Z, Y] & T1[Y, Z])"})
  {
    std::string src = std::string("class C\n"
      "trait T1[P: Any #any, Q: Any #any]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype Q <: P => 1\n"
      "  fun f(): U8 iftype P <: Q => 2\n"
      "trait T2[Z: C #read, Y: Z]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype Z <: Y => 1\n"
      "class K[Z: C #read, Y: Z] is ") + provides + "\n"
      "  fun f(): U8 iftype Z <: Y => 3\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"multiple possible bodies for method f, local "
      "disambiguation required", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// The inherited specialization always holds, so the class's own f replaces it.
// It doesn't matter which of Y and Z the guard names.
TEST_F(TraitsTest, OwnMethodReplacesASpecializationThatAlwaysHolds)
{
  for(const char* args : {"[A, Get[Y] val]", "[A, Get[Z] val]"})
  {
    for(const char* other : {"Y", "Z"})
    {
      std::string src = std::string("class C\n"
        "interface Get[X: Any #any]\n"
        "  fun box get(): X\n"
        "trait T[A, P]\n"
        "  fun f(): U8 => 0\n"
        "  fun f(): U8 iftype A <: P => 1\n"
        "class K[Z: C #read, Y: Z, A: Get[") + other + "] val] is T" + args +
        "\n"
        "  fun f(): U8 => 5\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));

      ast_t* f = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
      ASSERT_NE((void*)NULL, f);
      ASSERT_EQ(TK_FUN, ast_id(f));
    }
  }
}

// Evaluating the guard looks at the constraint of S. That must not evaluate the
// guard again.
TEST_F(TraitsTest, GuardWithATypeParameterBetweenTwoOthersIsEvaluatedOnce)
{
  const char* src =
    "trait TC\n"
    "  new create()\n"
    "trait T[A: Any #any*, P: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "class C is TC\n"
    "  new create() => None\n"
    "class K[Y: TC #send*, U: TC #send*, S: (TC #send* & (Y | U))] is\n"
    "  T[Y, C val]\n";

  DO(test_compile(src, "verify"));
}

// The guards for P and Q match the same types, because every type parameter
// bounded by Z has Z's type argument. Both trait simplification and subtyping
// drop the unreachable specialization for Q, so K passes provides checking.
TEST_F(TraitsTest, InheritedGuardThatCannotRunIsDropped)
{
  const char* classes[] = {
    "class K[Z: C #read, Y: Z, A: C #read] is T[A, Y, Z]\n",
    "class K[Z: C #read, X: Z, Y: Z, A: C #read] is T[A, X, Y]\n",
    NULL};

  for(size_t i = 0; classes[i] != NULL; i++)
  {
    std::string src = std::string(
      "class C\n"
      "trait T[A, P, Q]\n"
      "  fun box f(): C box => C\n"
      "  fun box f(): C val iftype A <: P => recover val C end\n"
      "  fun box f(): C ref iftype A <: Q => C\n") + classes[i];
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));

    ast_t* group = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }
}

// With Y's type argument Z's, the clause for Y is Z <: (Z & C box). It must not
// make Z bound itself.
TEST_F(TraitsTest, GuardClauseWithAnIntersectionOfItsOwnTypeParamIsCompared)
{
  const char* src =
    "class C\n"
    "primitive P[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Z => 1\n"
    "  fun f(): U8 iftype Y <: (Z & C box) and A <: Y => 2\n";
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  DO(test_expected_errors(src, "verify", errs));
}

// Y's type argument has to be Z's, so each guard here covers the other.
TEST_F(TraitsTest, GuardCoverageThroughOtherClausesAndTypes)
{
  const char* guards[][2] = {
    // The guards differ in their left sides.
    {"Y <: C val", "Z <: C val"},
    {"Y <: C val and A <: Z", "A <: Y and Z <: C val"},
    // The guards name two interfaces whose methods differ only in Y and Z.
    {"A <: Pair[Get[Y] val, G1[Y] val] val",
      "A <: Pair[Get[Z] val, G2[Z] val] val"},
    // The clauses make A's type argument Z's, and also W's.
    {"A <: Z and W <: Z", "A <: W and W <: Y"},
    // One clause names a type parameter on both sides once Y is Z.
    {"A <: Y and Y <: Z", "A <: Z"},
    {"A <: Z", "Y <: (Z | None) and A <: Y"},
    // Each holds only when W and Z have the same type argument.
    {"W <: Z", "Z <: W"},
    // The comparison as written stops, and it doesn't once Y is Z.
    {"A <: Grow[Y] val", "A <: Grow[Z] val"},
    {NULL, NULL}};
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};

  for(size_t i = 0; guards[i][0] != NULL; i++)
  {
    for(size_t first : {0, 1})
    {
      std::string src = std::string(
        "class C\n"
        "interface Get[X: Any #any]\n"
        "  fun box get(): X\n"
        "interface G1[X: C #read]\n"
        "  fun box g(): Get[X] val\n"
        "interface G2[X: C #read]\n"
        "  fun box g(): Get[X] val\n"
        "interface Pair[A: Any val, B: Any val]\n"
        "  fun box a(): A\n"
        "  fun box b(): B\n"
        "interface Grow[X: Any #any]\n"
        "  fun box next(): Grow[Array[X] ref] val\n"
        "primitive P[Z: C #read, Y: Z, W: C #read, A: Any #any]\n"
        "  fun f(): U8 => 0\n"
        "  fun f(): U8 iftype ") + guards[i][first] + " => 1\n"
        "  fun f(): U8 iftype " + guards[i][1 - first] + " => 2\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

// A class, primitive or struct can't take a behavior from T.
#define BEHAVIOR_GROUP \
  "trait T[A: Any val]\n" \
  "  be ping() => None\n" \
  "  be ping() iftype A <: U8 => None\n"

TEST_F(TraitsTest, NonActorOverridesBehaviorGroupWhoseGuardIsFalse)
{
  const char* src =
    BEHAVIOR_GROUP
    "class C is T[U16]\n"
    "  fun tag ping() => None\n"
    "primitive P is T[U16]\n"
    "  fun tag ping() => None\n"
    "struct S is T[U16]\n"
    "  fun tag ping() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object is T[U16] fun tag ping() => None end\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, NonActorTakesOverrideOfBehaviorGroupFromSubtrait)
{
  const char* src =
    BEHAVIOR_GROUP
    "trait Q is T[U16]\n"
    "  fun tag ping() => None\n"
    "class C is Q\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, NonActorWithFunctionGroupBesideBehaviorGroup)
{
  // F comes first, so the guarded ping of T joins F's group. Both guards are
  // false for C. They are undecided for D, and they differ, which is an error
  // before D's behaviors are checked.
  const char* function_group =
    "trait F[A: Any val]\n"
    "  fun tag ping() => None\n"
    "  fun tag ping() iftype A <: U32 => None\n";
  std::string dead = std::string(BEHAVIOR_GROUP) + function_group +
    "class C is (F[U16] & T[U16])\n"
    "  fun tag ping() => None\n";
  std::string undecided = std::string(BEHAVIOR_GROUP) + function_group +
    "class D[B: Any val] is (F[B] & T[B])\n"
    "  fun tag ping() => None\n";

  std::string no_override = std::string(BEHAVIOR_GROUP) + function_group +
    "class E is (F[U16] & T[U16])\n";

  TEST_COMPILE(dead.c_str());
  TEST_ERRORS_1(undecided.c_str(),
    "provided types have different iftype specializations of method 'ping', "
    "local unguarded method and specialization required");

  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();
  TEST_ERRORS_1(no_override.c_str(), "clashing definitions for method 'ping'");
}

TEST_F(TraitsTest, NonActorTakesGuardedFunctionBesideOverriddenBehavior)
{
  // U adds a guarded fun to T's unguarded be. C overrides the be. The fun stays
  // for C, where its guard is undecided, and is dropped for D.
  const char* src =
    "trait T\n"
    "  be ping() => None\n"
    "trait U[A: Any val] is T\n"
    "  fun tag ping() iftype A <: U8 => None\n"
    "class C[A: Any val] is U[A]\n"
    "  fun tag ping() => None\n"
    "class D is U[U16]\n"
    "  fun tag ping() => None\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, NonActorOverridesGuardedBehaviorBesideFunction)
{
  // C takes T's fun and overrides only the guarded be. D doesn't override it.
  const char* overridden =
    "trait T\n"
    "  fun tag ping() => None\n"
    "trait U[A: Any val] is T\n"
    "  be ping() iftype A <: U8 => None\n"
    "class C[B: Any val] is U[B]\n"
    "  fun tag ping() iftype B <: U8 => None\n";
  std::string taken = std::string(overridden) +
    "class D[B: Any val] is U[B]\n";

  TEST_COMPILE(overridden);
  TEST_ERRORS_1(taken.c_str(), "cannot add a behaviour (ping) to a class");
}

TEST_F(TraitsTest, NonActorOverridesBehaviorWhoseGuardIsTrue)
{
  // With A as U8, the guarded ping replaces the unguarded one, and C's own
  // ping overrides it.
  const char* src =
    BEHAVIOR_GROUP
    "class C is T[U8]\n"
    "  fun tag ping() => None\n";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, NonActorNotOverridingUndecidedBehaviorRejected)
{
  const char* src =
    BEHAVIOR_GROUP
    "class C[B: Any val] is T[B]\n"
    "  fun tag ping() => None\n";

  const char* errs[] = {"cannot add a behaviour (ping) to a class", NULL};
  const char* frame[] = {
    "this iftype specialization can apply, and C doesn't override it", NULL};
  const char** frames[] = {frame, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, NonActorWithoutOverrideOfBehaviorGroupRejected)
{
  const char* src =
    BEHAVIOR_GROUP
    "class C is T[U16]\n";

  TEST_ERRORS_1(src, "cannot add a behaviour (ping) to a class");
}

TEST_F(TraitsTest, NonActorOverridingOnlyGuardedBehaviorRejected)
{
  const char* src =
    BEHAVIOR_GROUP
    "class C[B: Any val] is T[B]\n"
    "  fun tag ping() iftype B <: U8 => None\n";

  TEST_ERRORS_1(src, "cannot add a behaviour (ping) to a class");
}



// The types that a type lists must have the same iftype specializations of a
// method. Each program lists two types in both orders, because the order can't
// change what a program means.
class ProvidedSpecializationsTest : public TraitsTest
{
protected:
  std::string source(const std::string& decls, const char* x, const char* y,
    const std::string& body)
  {
    return decls +
      "class F[A: Any val] is (" + x + " & " + y + ")\n" + body +
      "class G[A: Any val] is (" + y + " & " + x + ")\n" + body;
  }

  void accepted(const std::string& decls, const char* x, const char* y,
    const std::string& body = "")
  {
    std::string src = source(decls, x, y, body);
    DO(test_compile(src.c_str(), "verify"));
  }

  static constexpr const char* kDiffErr =
    "provided types have different iftype specializations of method 'k', "
    "local unguarded method and specialization required";
  static constexpr const char* kIndetErr =
    "cannot decide iftype specialization guard for inherited method 'k'";
  static constexpr const char* kTpIndetErr =
    "cannot decide type parameter constraint for inherited method 'k'";
  static constexpr const char* kFlip =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n";

  void rejected(const std::string& decls, const char* x, const char* y,
    const std::string& body = "")
  {
    std::string src = source(decls, x, y, body);
    const char* errs[] = {kDiffErr, kDiffErr, NULL};
    DO(test_expected_errors(src.c_str(), "traits", errs));
  }

  static void make_indeterminate_union_pair(std::string& union_a,
    std::string& union_b)
  {
    const char* prims[] = {
      "U8", "U16", "U32", "U64", "U128", "I8", "I16", "I32", "I64", "I128"};
    union_a.clear();
    union_b.clear();

    for(int i = 0; i < 4; i++)
    {
      for(int j = 0; j < 10; j++)
      {
        for(int k = 0; k < 10; k++)
        {
          std::string box = std::string("Box[") + prims[i] + ", " + prims[j] +
            ", " + prims[k] + "] val";
          union_a = union_a.empty() ? box : (union_a + " | " + box);
          union_b = union_b.empty() ? box : (box + " | " + union_b);
        }
      }
    }
  }
};

static const std::string base_and_left =
  "trait B\n"
  "  fun k(): U8 => 4\n"
  "trait L[A: Any val] is B\n"
  "  fun k(): U8 iftype A <: U8 => 1\n";

TEST_F(ProvidedSpecializationsTest, OnlyOneHasASpecialization)
{
  DO(rejected(base_and_left, "L[A]", "B"));
}

static const std::string overlapping = base_and_left +
  "trait R[A: Any val] is B\n"
  "  fun k(): U8 iftype A <: (U8 | U16) => 2\n";

TEST_F(ProvidedSpecializationsTest, OverlappingGuards)
{
  DO(rejected(overlapping, "L[A]", "R[A]"));
}

// One local method, guarded or not, leaves the traits' other specializations
// in the order of the provides list.
TEST_F(ProvidedSpecializationsTest, LocalUnguardedMethodAloneIsNotEnough)
{
  DO(rejected(overlapping, "L[A]", "R[A]", "  fun k(): U8 => 5\n"));
}

TEST_F(ProvidedSpecializationsTest, LocalSpecializationAloneIsNotEnough)
{
  DO(rejected(overlapping, "L[A]", "R[A]",
    "  fun k(): U8 iftype A <: U8 => 6\n"));
}

TEST_F(ProvidedSpecializationsTest, LocalMethodGroupResolvesTheConflict)
{
  DO(accepted(overlapping, "L[A]", "R[A]",
    "  fun k(): U8 => 5\n"
    "  fun k(): U8 iftype A <: U8 => 6\n"));
}

TEST_F(ProvidedSpecializationsTest, OneHasMoreSpecializations)
{
  DO(rejected(
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: U8\n"
    "  fun k(): U8 iftype A <: U16 => 2\n",
    "L[A]", "R[A]"));
}

TEST_F(ProvidedSpecializationsTest, SecondGuardDiffers)
{
  DO(rejected(
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: U8 => 1\n"
    "  fun k(): U8 iftype A <: U16 => 2\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: U8\n"
    "  fun k(): U8 iftype A <: U32 => 3\n",
    "L[A]", "R[A]"));
}

TEST_F(ProvidedSpecializationsTest, SameGuardsInOtherOrder)
{
  DO(rejected(
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: U8 => 1\n"
    "  fun k(): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: U16\n"
    "  fun k(): U8 iftype A <: U8\n",
    "L[A]", "R[A]"));
}

TEST_F(ProvidedSpecializationsTest, SignatureBetweenConflictingTypes)
{
  DO(rejected(overlapping +
    "trait S\n"
    "  fun k(): U8\n",
    "L[A] & S", "R[A]"));
}

TEST_F(ProvidedSpecializationsTest, TypeParameterCountsDiffer)
{
  DO(rejected(
    "trait L[A: Any val]\n"
    "  fun k[M: Any val](): U8\n"
    "  fun k[M: Any val](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val]\n"
    "  fun k[M: Any val, N: Any val](): U8 => 0\n"
    "  fun k[M: Any val, N: Any val](): U8 iftype A <: U8\n",
    "L[A]", "R[A]"));
}

TEST_F(ProvidedSpecializationsTest, SameSpecializationsByTwoPaths)
{
  std::string decls = base_and_left +
    "trait M[A: Any val] is L[A]\n"
    "trait N[A: Any val] is L[A]\n";
  DO(accepted(decls, "M[A]", "N[A]"));
}

TEST_F(ProvidedSpecializationsTest, DefaultArgumentsDifferWithinAGroup)
{
  const char* decls =
    "trait T\n"
    "  fun k[M: Any val](x: U8 = 1): U8\n"
    "  fun k[M: Any val](x: U8 = 2): U8 iftype M <: U8\n"
    "trait L is T\n"
    "trait R is T\n"
    "trait S is (L & R)\n"
    "trait S2 is (R & L)\n";
  DO(test_compile(decls, "verify"));
}

TEST_F(ProvidedSpecializationsTest, TypeArgumentRemovesTheSpecialization)
{
  DO(accepted(base_and_left, "L[String]", "B"));
}

TEST_F(ProvidedSpecializationsTest, GuardThatHoldsIsTheUnguardedMethod)
{
  // L[U8]'s specialization replaces its unguarded method, so the two bodies
  // conflict.
  std::string src = source(base_and_left, "L[U8]", "B", "");
  const char* error =
    "multiple possible bodies for method k, local disambiguation required";
  const char* errs[] = {error, error, NULL};
  DO(test_expected_errors(src.c_str(), "traits", errs));
}

TEST_F(ProvidedSpecializationsTest, SignatureOnlyTypeIsAConflict)
{
  // S has no body, and L has specializations with bodies or without.
  std::string only_signature =
    "trait S\n"
    "  fun k(): U8\n";
  const char* without_bodies =
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: U8\n";

  for(const std::string& decls :
    {base_and_left + only_signature, without_bodies + only_signature})
  {
    SCOPED_TRACE(decls);
    TearDown();
    SetUp();
    DO(rejected(decls, "L[A]", "S", "  fun k(): U8 => 5\n"));
    TearDown();
    SetUp();
    DO(accepted(decls, "L[A]", "S",
      "  fun k(): U8 => 5\n"
      "  fun k(): U8 iftype A <: U8 => 6\n"));

    // A trait can't take both either.
    std::string src = decls + "trait T[A: Any val] is (L[A] & S)\n";
    const char* errs[] = {
      "provided types have different iftype specializations of method 'k'",
      NULL};
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "traits", errs));
  }
}

TEST_F(ProvidedSpecializationsTest, AmbiguousBodyIsNotSignatureOnly)
{
  const char* decls =
    "trait X\n"
    "  fun k(): U8 => 1\n"
    "trait Y\n"
    "  fun k(): U8 => 2\n"
    "trait T is (X & Y)\n"
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: U8 => 3\n";
  DO(rejected(decls, "T", "L[A]", "  fun k(): U8 => 5\n"));
}

TEST_F(ProvidedSpecializationsTest, ConflictInATraitIsReportedOnce)
{
  std::string decls = base_and_left +
    "trait T[A: Any val] is (L[A] & B)\n"
    "class C is T[U8]\n"
    "class D[A: Any val] is T[A]\n";
  const char* errs[] = {
    "provided types have different iftype specializations of method 'k'",
    NULL
  };
  DO(test_expected_errors(decls.c_str(), "traits", errs));
}

static const std::string and_guards =
  "trait L[A: Any val]\n"
  "  fun k[M: Any val](): U8\n"
  "  fun k[M: Any val](): U8 iftype A <: U8 and M <: U16 => 1\n"
  "trait R[A: Any val, C: Any val]\n"
  "  fun k[N: Any val](): U8 => 0\n"
  "  fun k[N: Any val](): U8 iftype N <: U16 and A <: U8 and\n"
  "    C <: (U8 | U32)\n";

TEST_F(ProvidedSpecializationsTest, AndGuardsMatchInAnyClauseOrder)
{
  // R's last clause holds for U32, so its guard is the same as L's.
  std::string src = and_guards +
    "trait F[A: Any val] is (L[A] & R[A, U32])\n"
    "trait G[A: Any val] is (R[A, U32] & L[A])\n";
  DO(test_compile(src.c_str(), "verify"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }
}

TEST_F(ProvidedSpecializationsTest, AndGuardWithAnotherUndecidedClause)
{
  DO(rejected(and_guards, "L[A]", "R[A, A]"));
}

static const std::string matching = base_and_left +
  "trait R[A: Any val] is B\n"
  "  fun k(): U8 iftype A <: U8 => 2\n";

TEST_F(ProvidedSpecializationsTest, LocalUnguardedMethodKeepsMatchingOnes)
{
  DO(accepted(base_and_left +
    "trait R[A: Any val] is L[A]\n"
    "  fun k(): U8 => 3\n",
    "L[A]", "R[A]", "  fun k(): U8 => 9\n"));

  ast_t* group = ast_get(lookup_type("F"), stringtab(opt.strtab, "k"));
  ASSERT_EQ(ast_id(group), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(group), 2u);
}

TEST_F(ProvidedSpecializationsTest, LocalSpecializationReplacesMatchingOnes)
{
  DO(accepted(matching, "L[A]", "R[A]", "  fun k(): U8 iftype A <: U8 => 6\n"));
}

// The local guard holds for the same types as the traits' guard, but has
// another clause.
TEST_F(ProvidedSpecializationsTest, LocalGuardWrittenDifferentlyReplacesAll)
{
  DO(accepted(matching, "L[A]", "R[A]",
    "  fun k(): U8 iftype A <: U8 and A <: (U8 | U16) => 6\n"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }
}

// An alias with a `!` or a `^` is the same type as what it names with that `!`
// or `^`, whatever the capability of a type parameter in it is.
TEST_F(ProvidedSpecializationsTest, GuardWithAModifierOnAnAlias)
{
  const struct
  {
    const char* cap;
    const char* x;
    const char* y;
    bool same;
  } rows[] =
  {
    {"#any", "N <: Id[M]!", "N <: M!", true},
    {"#any", "N <: Id[M]^", "N <: M^", true},
    {"#any", "N <: Id[Id[M]]!", "N <: M!", true},
    {"#any", "N <: Aliased[M]", "N <: M!", true},
    {"#any", "N <: (Id[M]! | D box)", "N <: (M! | D box)", true},
    {"#any", "N <: And[M]!", "N <: (M! & J tag)", true},
    {"#any", "N <: Arg[M]", "N <: G[M!] ref", true},
    {"#any", "N <: IdArg[M]", "N <: G[M!] ref", true},
    {"#any", "N <: Rec[M]!", "N <: (M! | G[Rec[M]] ref)", true},
    {"#any", "N <: Id[M]! and M <: C tag", "M <: C tag and N <: M!", true},
    {"iso", "N <: Id[M]!", "N <: M!", true},
    {"iso", "N <: Id[M]!", "N <: M", false},
    {"trn", "N <: Id[M]!", "N <: M", false},
    {"#send", "N <: Id[M]!", "N <: M", false},
    {"#any", "N <: Id[M]!", "N <: M^", false},
    {"#any", "N <: Id[M]^", "N <: M!", false},
    {"#any", "N <: Id[M]!", "N <: M", false},

    // The order of the modifiers makes a difference if `M` can be ephemeral.
    {"#any", "N <: StarAl[M]^", "N <: M!", true},
    {"#any*", "N <: StarAl[M]^", "N <: M!", false},
    {"#any*", "N <: StarAl[M]^", "N <: StarId[M!]^", true},

    // A `!` or a `^` makes no difference for these.
    {"ref", "N <: Id[M]!", "N <: M!", true},
    {"ref", "N <: Id[M]^", "N <: M^", true},
    {"ref", "N <: Aliased[M]", "N <: M!", true},
    {"ref", "N <: M!", "N <: M", true},
    {"val", "N <: Id[M]!", "N <: M!", true},
    {"#read", "N <: Id[M]!", "N <: M!", true},
    {"box", "N <: M!", "N <: M", true},
    {"tag", "N <: M!", "N <: M^", true},
    {"#share", "N <: Id[M!]^", "N <: M", true},
    {"#alias", "N <: M!", "N <: M", true},
    {"#read", "N <: (Id[M] | D box)", "N <: (M! | D box!)", true}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(std::string(row.cap) + ": " + row.x + " and " + row.y);
    TearDown();
    SetUp();
    std::string method = std::string("  fun k[M: C ") + row.cap +
      ", N: Any #any](): U8";
    std::string src = std::string("interface J\n"
      "class C\n"
      "class D\n"
      "class G[X: Any #any]\n"
      "type Id[X: Any #any] is X\n"
      "type Aliased[X: Any #any] is Id[X]!\n"
      "type StarId[X: Any #any*] is X\n"
      "type StarAl[X: Any #any*] is X!\n"
      "type And[X: Any #any] is (X & J tag)\n"
      "type Arg[X: Any #any] is G[X!] ref\n"
      "type IdArg[X: Any #any] is G[Id[X]!] ref\n"
      "type Rec[X: Any #any] is (X | G[Rec[X]] ref)\n"
      "trait L\n") + method + "\n" + method + " iftype " + row.x + "\n"
      "trait R\n" + method + "\n" + method + " iftype " + row.y + "\n"
      "trait F is (L & R)\n"
      "trait S is (R & L)\n";

    if(row.same)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* error =
        "provided types have different iftype specializations of method 'k', "
        "local unguarded method and specialization required";
      const char* errs[] = {error, error, NULL};
      DO(test_expected_errors(src.c_str(), "traits", errs));
    }
  }
}

// The two references to a type parameter can have different capabilities
// recorded, and one can belong to a class or to a lambda type.
TEST_F(ProvidedSpecializationsTest, GuardWithAModifierOnATypeParameter)
{
  const struct
  {
    const char* l;
    const char* l_guard;
    const char* r;
    const char* r_guard;
    const char* provides;
    bool same;
  } rows[] =
  {
    // `M` is a `ref` in both, but the reference in `L` still has `#any`.
    {"L[X: C #any]|X", "N <: M!", "R|C ref", "N <: M!", "L[C ref] & R", true},
    {"L[X: C #any]|X", "N <: M^", "R|C ref", "N <: M^", "L[C ref] & R", true},
    {"L[X: C #any]|X", "N <: M!", "R|C ref", "N <: M!", "R & L[C ref]", true},
    {"L[X: C #any]|X", "N <: M!", "R|C val", "N <: M!", "L[C val] & R", true},
    {"L[X: C #any]|X", "N <: M!", "R|C iso", "N <: M!", "L[C iso] & R", true},
    {"L[X: C #any]|X", "N <: M!", "R|C iso", "N <: M", "L[C iso] & R", false},
    {"L[X: C #any]|X", "N <: G[M!] ref", "R|C ref", "N <: G[M!] ref",
      "L[C ref] & R", true},
    {"L[X: C #any]|X", "N <: M!", "R[X: C #read]|X", "N <: M!",
      "L[C ref] & R[C ref]", true},
    {"L[X: C #any]|X", "N <: Id[M]!", "R|C ref", "N <: M!", "L[C ref] & R",
      true},

    // A type parameter of the type.
    {"L[K: C ref]|C ref", "N <: Id[K]!", "R[K: C ref]|C ref", "N <: K",
      "L[K] & R[K]", true},
    {"L[K: C iso]|C ref", "N <: Id[K]!", "R[K: C iso]|C ref", "N <: K",
      "L[K] & R[K]", false},

    // A type parameter of a lambda type.
    {"L|C ref", "N <: {[Q: C ref](Q!)} box", "R|C ref",
      "N <: {[Q: C ref](Q)} box", "L & R", true},
    {"L|C ref", "N <: {[Q: C iso](Q!)} box", "R|C ref",
      "N <: {[Q: C iso](Q)} box", "L & R", false}
  };

  auto trait = [](const char* header, const char* guard)
  {
    std::string h(header);
    size_t bar = h.find('|');
    std::string method = "  fun k[M: " + h.substr(bar + 1) +
      ", N: Any #any](): U8";
    return "trait " + h.substr(0, bar) + "\n" + method + "\n" + method +
      " iftype " + guard + "\n";
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(std::string(row.l) + ": " + row.l_guard + " and " + row.r +
      ": " + row.r_guard + " in " + row.provides);
    TearDown();
    SetUp();
    std::string l(row.l);
    size_t k = l.find("[K: ");
    std::string params = (k != std::string::npos) ?
      l.substr(k, l.find('|') - k) : "";
    std::string src = "class C\n"
      "class G[X: Any #any]\n"
      "type Id[X: Any #any] is X\n" +
      trait(row.l, row.l_guard) + trait(row.r, row.r_guard) +
      "trait F" + params + " is (" + row.provides + ")\n";

    if(row.same)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      TEST_ERRORS_1(src.c_str(),
        "provided types have different iftype specializations of method 'k', "
        "local unguarded method and specialization required");
    }
  }
}

TEST_F(ProvidedSpecializationsTest, LocalSpecializationReplacesTheSecondOfTwo)
{
  DO(accepted(
    "trait L[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: U8 => 1\n"
    "  fun k(): U8 iftype A <: U16 => 2\n"
    "  fun k(): U8 iftype A <: U32 => 3\n"
    "trait R[A: Any val] is L[A]\n"
    "  fun k(): U8 iftype A <: U16 => 4\n",
    "L[A]", "R[A]",
    "  fun k(): U8 iftype A <: U16 and A <: (U8 | U16) => 6\n"));

  ast_t* group = ast_get(lookup_type("G"), stringtab(opt.strtab, "k"));
  ASSERT_EQ(ast_childcount(group), 4u);
}

TEST_F(ProvidedSpecializationsTest, ConflictInObjectLiteral)
{
  std::string src = base_and_left +
    "primitive P[A: Any val]\n"
    "  fun f(): U8 =>\n"
    "    object is (L[A] & B) end.k()\n";
  const char* errs[] = {
    "provided types have different iftype specializations of method 'k'",
    NULL
  };
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

TEST_F(ProvidedSpecializationsTest, ObjectLiteralMethodGroupResolves)
{
  std::string src = base_and_left +
    "primitive P[A: Any val]\n"
    "  fun f(): U8 =>\n"
    "    object is (L[A] & B)\n"
    "      fun k(): U8 => 5\n"
    "      fun k(): U8 iftype A <: U16 => 6\n"
    "    end.k()\n";
  DO(test_compile(src.c_str(), "verify"));
}


// With Y for P and Z for Q, L's first guard covers its second, because C is a
// class and Y's type argument has to be Z's. So the second specialization can't
// run. M has L's specializations without that one. N has another last guard.
static std::string covered_specialization(const char* args_of_l,
  const char* other, const std::string& kind = "class")
{
  std::string x = std::string("L[") + args_of_l + "]";
  std::string params = "[A: Any #any, Z: C #read, Y: Z, W: C #read]";
  return std::string("class C\n"
    "trait L[A: Any #any, P: C #read, Q: C #read]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "  fun k(): U8 iftype A <: Q => 2\n"
    "  fun k(): U8 iftype A <: U8 => 3\n"
    "trait M[A: Any #any, P: C #read]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: U8\n"
    "trait N[A: Any #any, P: C #read]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: U16\n") + kind +
    " F" + params + " is (" + x + " & " + other + ")\n" + kind +
    " G" + params + " is (" + other + " & " + x + ")\n";
}

TEST_F(ProvidedSpecializationsTest, SpecializationThatCannotRunIsIgnored)
{
  std::string src = covered_specialization("A, Y, Z", "M[A, Y]", "trait");
  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(ProvidedSpecializationsTest, LaterGuardDiffersAfterOneThatCannotRun)
{
  std::string src = covered_specialization("A, Y, Z", "N[A, Y]");
  const char* error =
    "provided types have different iftype specializations of method 'k', "
    "local unguarded method and specialization required";
  const char* errs[] = {error, error, NULL};
  DO(test_expected_errors(src.c_str(), "traits", errs));
}

// W's type argument can differ from Y's, so L's second specialization can run.
TEST_F(ProvidedSpecializationsTest, SpecializationThatCanRunIsNotIgnored)
{
  std::string src = covered_specialization("A, Y, W", "M[A, Y]");
  const char* error =
    "provided types have different iftype specializations of method 'k', "
    "local unguarded method and specialization required";
  const char* errs[] = {error, error, NULL};
  DO(test_expected_errors(src.c_str(), "traits", errs));
}

TEST_F(ProvidedSpecializationsTest, AlwaysTrueVsUndecidedGuard)
{
  const char* decls =
    "trait L[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: Any val => 1\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: U8 => 2\n";
  DO(rejected(decls, "L[A]", "R[A]"));
}

TEST_F(ProvidedSpecializationsTest, NonMatchingGuardsWithNoAllocAnnotation)
{
  const char* src =
    "trait A[X: Any val]\n"
    "  fun k(): U8\n"
    "  fun \\noalloc\\ k(): U8 iftype X <: U8\n"
    "trait B[X: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype X <: (U8 | U16)\n"
    "trait F[X: Any val] is (A[X] & B[X])\n"
    "trait G[X: Any val] is (B[X] & A[X])\n";
  const char* errs[] = {kDiffErr, kDiffErr, NULL};
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(ProvidedSpecializationsTest, SameGenericTraitWithDifferentInstantiations)
{
  const char* src =
    "trait Gen[A: Any val]\n"
    "  fun k[T: Any val](): String => \"default\"\n"
    "  fun k[T: Any val](): String iftype A <: U8 => \"A\"\n"
    "  fun k[T: Any val](): String iftype T <: U16 => \"T\"\n"
    "trait F[X: Any val] is (Gen[U16] & Gen[X])\n"
    "trait G[X: Any val] is (Gen[X] & Gen[U16])\n";
  const char* errs[] = {kDiffErr, kDiffErr, NULL};
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(ProvidedSpecializationsTest, MethodTypeParamConstraintsDiffer)
{
  const char* decls =
    "trait L[A: Any val]\n"
    "  fun k[M: (A | U16)](): U8 => 0\n"
    "  fun k[M: (A | U16)](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val]\n"
    "  fun k[M: (A | U16)](): U8 => 0\n"
    "  fun k[M: (U8 | U16)](): U8 iftype A <: U8 => 2\n";

  DO(rejected(decls, "L[A]", "R[A]"));
  TearDown();
  SetUp();
  DO(rejected(decls, "L[A]", "R[A]",
    "  fun k[M: (A | U16)](): U8 => 3\n"));
  TearDown();
  SetUp();
  DO(rejected(decls, "L[A]", "R[A]",
    "  fun k[M: (A | U16)](): U8 iftype A <: U8 => 3\n"));
  TearDown();
  SetUp();
  DO(accepted(decls, "L[A]", "R[A]",
    "  fun k[M: (A | U16)](): U8 => 3\n"
    "  fun k[M: (A | U16)](): U8 iftype A <: U8 => 4\n"));
}

TEST_F(ProvidedSpecializationsTest, MethodTypeParamConstraintsAgreeStructurally)
{
  const char* union_decls =
    "trait Base\n"
    "  fun k[M: (U8 | U16)](): U8 => 0\n"
    "trait L[A: Any val] is Base\n"
    "  fun k[M: (U8 | U16)](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val] is Base\n"
    "  fun k[M: (U16 | U8)](): U8 iftype A <: U8 => 2\n";
  DO(accepted(union_decls, "L[A]", "R[A]",
    "  fun k[M: (U8 | U16)](): U8 iftype A <: U8 => 3\n"));

  const char* alias_decls =
    "type MyU8 is U8\n"
    "trait Base\n"
    "  fun k[M: U8](): U8 => 0\n"
    "trait L[A: Any val] is Base\n"
    "  fun k[M: U8](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val] is Base\n"
    "  fun k[M: MyU8](): U8 iftype A <: U8 => 2\n";
  TearDown();
  SetUp();
  DO(accepted(alias_decls, "L[A]", "R[A]",
    "  fun k[M: U8](): U8 iftype A <: U8 => 3\n"));
}

TEST_F(ProvidedSpecializationsTest, MethodTypeParamViewpointConstraintReduces)
{
  const char* forward =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any val, B: C #read]\n"
    "  fun k[N: B, M: Box[N->C ref] ref](): U8\n"
    "  fun k[N: B, M: Box[N->C ref] ref](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[N: C val, M: Box[C val] ref](): U8\n"
    "  fun k[N: C val, M: Box[C val] ref](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A, C val] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A, C val])\n";
  DO(test_compile(forward, "verify"));

  const char* reverse =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any val, B: C #read]\n"
    "  fun k[M: Box[N->C ref] ref, N: B](): U8\n"
    "  fun k[M: Box[N->C ref] ref, N: B](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[M: Box[C val] ref, N: C val](): U8\n"
    "  fun k[M: Box[C val] ref, N: C val](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A, C val] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A, C val])\n";
  TearDown();
  SetUp();
  DO(test_compile(reverse, "verify"));

  const char* chained =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any val, B: C #read]\n"
    "  fun k[P: Box[M->C ref] ref, M: N, N: B](): U8 => 0\n"
    "  fun k[P: Box[M->C ref] ref, M: N, N: B](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val]\n"
    "  fun k[P: Box[C val] ref, M: N, N: C val](): U8 => 0\n"
    "  fun k[P: Box[C val] ref, M: N, N: C val](): U8 iftype A <: U8 => 2\n"
    "trait F[A: Any val] is (L[A, C val] & R[A])\n"
    "  fun k[P: Box[C val] ref, M: N, N: C val](): U8 => 3\n"
    "trait G[A: Any val] is (R[A] & L[A, C val])\n"
    "  fun k[P: Box[C val] ref, M: N, N: C val](): U8 => 3\n";
  TearDown();
  SetUp();
  DO(test_compile(chained, "verify"));

  const char* alias_arrow =
    "class C\n"
    "class Box[X: Any #any*]\n"
    "type Id[T: Any #any*] is T\n"
    "trait L[A: Any #any, B: C #read]\n"
    "  fun k[N: B](): U8\n"
    "  fun k[N: B](): U8 iftype A <: Box[Id[N]->C ref] ref\n"
    "trait R[A: Any #any]\n"
    "  fun k[N: C val](): U8\n"
    "  fun k[N: C val](): U8 iftype A <: Box[C val] ref\n"
    "trait F[A: Any #any] is (L[A, C val] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A, C val])\n";
  TearDown();
  SetUp();
  DO(test_compile(alias_arrow, "verify"));

  const char* distributed_method_tp_arrow =
    "class C\n"
    "class D\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any #any, B1: C #read, B2: C #read]\n"
    "  fun k[N: B1, M: B2, P: Box[N->(M->C ref | D ref)] ref](): U8\n"
    "  fun k[N: B1, M: B2, P: Box[N->(M->C ref | D ref)] ref](): U8\n"
    "    iftype A <: U8\n"
    "trait R[A: Any #any]\n"
    "  fun k[N: C ref, M: C val, P: Box[(C val | D ref)] ref](): U8\n"
    "  fun k[N: C ref, M: C val, P: Box[(C val | D ref)] ref](): U8\n"
    "    iftype A <: U8\n"
    "trait F[A: Any #any] is (L[A, C ref, C val] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A, C ref, C val])\n";
  TearDown();
  SetUp();
  DO(test_compile(distributed_method_tp_arrow, "verify"));

  const char* right_nested_partial_arrow =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any #any, B: C #read]\n"
    "  fun k[N: C #read, M: B](): U8\n"
    "  fun k[N: C #read, M: B](): U8 iftype A <: Box[N->M->C ref] ref\n"
    "trait R[A: Any #any]\n"
    "  fun k[N: C #read, M: C ref](): U8\n"
    "  fun k[N: C #read, M: C ref](): U8 iftype A <: Box[N->C ref] ref\n"
    "trait F[A: Any #any] is (L[A, C ref] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A, C ref])\n";
  TearDown();
  SetUp();
  DO(test_compile(right_nested_partial_arrow, "verify"));

  const char* reduced_arrow_mismatch =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any #any, B: C #read]\n"
    "  fun k[M: B, P: Box[M->C ref] ref](): U8\n"
    "  fun k[M: B, P: Box[M->C ref] ref](): U8 iftype A <: U8\n"
    "trait R[A: Any #any]\n"
    "  fun k[M: C box, P: Box[C val] ref](): U8\n"
    "  fun k[M: C box, P: Box[C val] ref](): U8 iftype A <: U8\n"
    "trait F[A: Any #any] is (L[A, C box] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A, C box])\n";
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(reduced_arrow_mismatch, "traits", diff_errs));
}

TEST_F(ProvidedSpecializationsTest, MethodTypeParamConstructabilityDiffers)
{
  const char* decls =
    "trait L[X: Any val, A: Any val]\n"
    "  fun k[M: X](): U8 => 0\n"
    "  fun k[M: X](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val]\n"
    "  fun k[M: U8](): U8 => 0\n"
    "  fun k[M: U8](): U8 iftype A <: U8 => 2\n";

  DO(rejected(decls, "L[U8, A]", "R[A]"));
  TearDown();
  SetUp();
  DO(rejected(decls, "L[U8, A]", "R[A]",
    "  fun k[M: U8](): U8 => 3\n"));
  TearDown();
  SetUp();
  DO(rejected(decls, "L[U8, A]", "R[A]",
    "  fun k[M: U8](): U8 iftype A <: U8 => 3\n"));
  TearDown();
  SetUp();
  DO(accepted(decls, "L[U8, A]", "R[A]",
    "  fun k[M: U8](): U8 => 3\n"
    "  fun k[M: U8](): U8 iftype A <: U8 => 4\n"));
}

TEST_F(ProvidedSpecializationsTest, DefiniteMismatchBeatsIndeterminateGuard)
{
  std::string union_a;
  std::string union_b;
  make_indeterminate_union_pair(union_a, union_b);

  std::string box_decl = "class Box[X: Any val, Y: Any val, Z: Any val]\n";

  std::string matching_slot1 = box_decl +
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_a + ")\n"
    "  fun k(): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_b + ")\n"
    "  fun k(): U8 iftype A <: U16\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  const char* indet_errs[] = {kIndetErr, kIndetErr, NULL};
  DO(test_expected_errors(matching_slot1.c_str(), "traits", indet_errs));

  TearDown();
  SetUp();
  std::string decls = box_decl +
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_a + ")\n"
    "  fun k(): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_b + ")\n"
    "  fun k(): U8 iftype A <: U32\n";

  DO(rejected(decls, "L[A]", "R[A]"));

  TearDown();
  SetUp();
  std::string tp_matching = box_decl +
    "trait L[A: Any val]\n"
    "  fun k[M: (" + union_a + ")](): U8\n"
    "  fun k[M: (" + union_a + ")](): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k[M: (" + union_b + ")](): U8\n"
    "  fun k[M: (" + union_b + ")](): U8 iftype A <: U16\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  const char* tp_indet_errs[] = {kTpIndetErr, kTpIndetErr, NULL};
  DO(test_expected_errors(tp_matching.c_str(), "traits", tp_indet_errs));

  TearDown();
  SetUp();
  std::string tp_diff_guard = box_decl +
    "trait L[A: Any val]\n"
    "  fun k[M: (" + union_a + ")](): U8\n"
    "  fun k[M: (" + union_a + ")](): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k[M: (" + union_b + ")](): U8\n"
    "  fun k[M: (" + union_b + ")](): U8 iftype A <: U32\n";
  DO(rejected(tp_diff_guard, "L[A]", "R[A]"));

  TearDown();
  SetUp();
  std::string tp_indet_then_second_tp_diff = box_decl +
    "trait L[A: Any val]\n"
    "  fun k[M1: (" + union_a + "), M2: U8](): U8\n"
    "  fun k[M1: (" + union_a + "), M2: U8](): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k[M1: (" + union_b + "), M2: String](): U8\n"
    "  fun k[M1: (" + union_b + "), M2: String](): U8 iftype A <: U16\n";
  DO(rejected(tp_indet_then_second_tp_diff, "L[A]", "R[A]"));

  TearDown();
  SetUp();
  std::string indet_then_unequal_count = box_decl +
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_a + ")\n"
    "  fun k(): U8 iftype A <: U16\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_b + ")\n";
  DO(rejected(indet_then_unequal_count, "L[A]", "R[A]"));

  // A large undecided-capset constraint on M must not starve a later sibling
  // mismatch in the same generic type argument list.
  TearDown();
  SetUp();
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};
  std::string tuple_sibling_after_indet_tp = std::string(kFlip) + box_decl +
    "class Pair[P: Any #any, Q: Any val]\n"
    "trait L[A: Any #any]\n"
    "  fun k[M: ((Flip iso & FlipI iso) | " + union_a + ")](): U8\n"
    "  fun k[M: ((Flip iso & FlipI iso) | " + union_a + ")](): U8\n"
    "    iftype A <: Pair[M!, U8] ref\n"
    "trait R[A: Any #any]\n"
    "  fun k[M: ((Flip iso & FlipI iso) | " + union_b + ")](): U8\n"
    "  fun k[M: ((Flip iso & FlipI iso) | " + union_b + ")](): U8\n"
    "    iftype A <: Pair[M!, U16] ref\n"
    "trait F[A: Any #any] is (L[A] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A])\n";
  DO(test_expected_errors(tuple_sibling_after_indet_tp.c_str(), "traits",
    diff_errs));

  // An explicit capability conversion on an undecided-capset indeterminate
  // method type parameter must stay indeterminate rather than mismatching.
  TearDown();
  SetUp();
  std::string cap_conv_indet_tp = std::string(kFlip) + box_decl +
    "trait L[A: Any #any]\n"
    "  fun k[M: ((Flip ref & FlipI ref) | " + union_a + "), N: M val](): U8\n"
    "  fun k[M: ((Flip ref & FlipI ref) | " + union_a + "), N: M val](): U8\n"
    "    iftype A <: U16\n"
    "trait R[A: Any #any]\n"
    "  fun k[M: ((Flip ref & FlipI ref) | " + union_b + "), N: M](): U8\n"
    "  fun k[M: ((Flip ref & FlipI ref) | " + union_b + "), N: M](): U8\n"
    "    iftype A <: U16\n"
    "trait F[A: Any #any] is (L[A] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A])\n";
  DO(test_expected_errors(cap_conv_indet_tp.c_str(), "traits",
    tp_indet_errs));

  TearDown();
  SetUp();
  std::string three_trait = box_decl +
    "trait L[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_a + ")\n"
    "trait M[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: (" + union_b + ")\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: U32\n"
    "trait F[A: Any val] is (L[A] & M[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & M[A] & L[A])\n";
  DO(test_expected_errors(three_trait.c_str(), "traits", diff_errs));
}

TEST_F(ProvidedSpecializationsTest, LocalGuardReplacesAlignedSlotAcrossTraits)
{
  // With C a class and Y: Z, Y and Z share one type argument, so A <: Y
  // matches inherited A <: Z and resolves the L/R body conflict on slot 0.
  const char* src =
    "class C\n"
    "trait Base\n"
    "  fun k(): U8 => 0\n"
    "trait L[A: Any #any, P: C #read] is Base\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "trait R[A: Any #any, P: C #read] is Base\n"
    "  fun k(): U8 iftype A <: P => 2\n"
    "class F[Z: C #read, Y: Z, A: Any #any] is (L[A, Z] & R[A, Z])\n"
    "  fun k(): U8 iftype A <: Y => 6\n"
    "class G[Z: C #read, Y: Z, A: Any #any] is (R[A, Z] & L[A, Z])\n"
    "  fun k(): U8 iftype A <: Y => 6\n";

  DO(test_compile(src, "verify"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }
}

TEST_F(ProvidedSpecializationsTest,
  MethodTypeParamConstraintCapCanonicalizationAndAliasingAgree)
{
  struct CapCase
  {
    const char* l_tp;
    const char* l_c;
    const char* r_tp;
    const char* r_c;
    const char* fg_tp;
    bool accept;
  };

  const CapCase cases[] = {
    {"Any #read", "X val", "Any val", "X", "Any val", true},
    {"Any #any", "X tag", "Any iso", "X!", "Any iso", true},
    {"Any #any", "Box[X iso^] ref", "Any iso", "Box[X^] ref", "Any iso", true},
    {"Any #any", "X box", "Any trn", "X!", "Any trn", true},
    {"Any #any", "Box[X trn^] ref", "Any trn", "Box[X^] ref", "Any trn", true},
    {"Any #read", "X val", "Any #read", "X", "Any #read", false},
    {"Any #any*", "Box[Aliased[X!]] ref", "Any #any*", "Box[X] ref",
      "Any #any*", false},
  };

  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};

  for(const CapCase& c : cases)
  {
    TearDown();
    SetUp();
    std::string src =
      std::string("class Box[T: Any #any*]\n"
      "type Aliased[T: Any #any*] is T!\n"
      "trait L[X: ") + c.l_tp + ", A: Any val]\n"
      "  fun k[M: " + c.l_c + "](): U8\n"
      "  fun k[M: " + c.l_c + "](): U8 iftype A <: U8\n"
      "trait R[X: " + c.r_tp + ", A: Any val]\n"
      "  fun k[M: " + c.r_c + "](): U8\n"
      "  fun k[M: " + c.r_c + "](): U8 iftype A <: U8\n"
      "trait F[X: " + c.fg_tp + ", A: Any val] is (L[X, A] & R[X, A])\n"
      "trait G[X: " + c.fg_tp + ", A: Any val] is (R[X, A] & L[X, A])\n";
    SCOPED_TRACE(src);

    if(c.accept)
      DO(test_compile(src.c_str(), "verify"));
    else
      DO(test_expected_errors(src.c_str(), "traits", diff_errs));
  }

  struct StarCapCase
  {
    const char* l_c;
    const char* r_c;
    const char* u_arg;
  };

  const StarCapCase star_cases[] = {
    {"Box[X iso^] ref", "Box[X] ref", "C iso^"},
    {"Box[X iso] ref", "Box[X!] ref", "C iso^"},
    {"Box[X trn^] ref", "Box[X] ref", "C trn^"},
    {"Box[X trn] ref", "Box[X!] ref", "C trn^"},
  };

  for(const StarCapCase& sc : star_cases)
  {
    TearDown();
    SetUp();
    std::string src =
      std::string("class C\n"
      "class Box[T: Any #any*]\n"
      "trait L[U: Any #any*, A: Any val]\n"
      "  fun k[X: U, M: ") + sc.l_c + "](): U8\n"
      "  fun k[X: U, M: " + sc.l_c + "](): U8 iftype A <: U8\n"
      "trait R[U: Any #any*, A: Any val]\n"
      "  fun k[X: U, M: " + sc.r_c + "](): U8\n"
      "  fun k[X: U, M: " + sc.r_c + "](): U8 iftype A <: U8\n"
      "trait F[A: Any val] is (L[" + sc.u_arg + ", A] & R[" + sc.u_arg +
      ", A])\n"
      "trait G[A: Any val] is (R[" + sc.u_arg + ", A] & L[" + sc.u_arg +
      ", A])\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }

  const StarCapCase star_guard_cases[] = {
    {"Box[X tag] ref", "Box[Aliased[X!]] ref", "C iso^"},
    {"Box[X box] ref", "Box[Aliased[X!]] ref", "C trn^"},
  };

  for(const StarCapCase& sc : star_guard_cases)
  {
    TearDown();
    SetUp();
    std::string src =
      std::string("class C\n"
      "class Box[T: Any #any*]\n"
      "type Aliased[T: Any #any*] is T!\n"
      "trait L[U: Any #any*, A: Any #any]\n"
      "  fun k[X: U](): U8\n"
      "  fun k[X: U](): U8 iftype A <: ") + sc.l_c + "\n"
      "trait R[U: Any #any*, A: Any #any]\n"
      "  fun k[X: U](): U8\n"
      "  fun k[X: U](): U8 iftype A <: " + sc.r_c + "\n"
      "trait F[A: Any #any] is (L[" + sc.u_arg + ", A] & R[" + sc.u_arg +
      ", A])\n"
      "trait G[A: Any #any] is (R[" + sc.u_arg + ", A] & L[" + sc.u_arg +
      ", A])\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }

  TearDown();
  SetUp();
  const char* aliased_val =
    "class C\n"
    "trait L[A: Any val, B: C #any]\n"
    "  fun k[N: B, M: N!](): U8\n"
    "  fun k[N: B, M: N!](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[N: C val, M: N](): U8\n"
    "  fun k[N: C val, M: N](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A, C val] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A, C val])\n";
  DO(test_compile(aliased_val, "verify"));

  TearDown();
  SetUp();
  const char* aliased_iso =
    "class C\n"
    "trait L[A: Any val, B: C #any]\n"
    "  fun k[N: B, M: N!](): U8\n"
    "  fun k[N: B, M: N!](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[N: C iso, M: N](): U8\n"
    "  fun k[N: C iso, M: N](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A, C iso] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A, C iso])\n";
  DO(test_expected_errors(aliased_iso, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* union_no_eph =
    "class C\n"
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: X!](): U8\n"
    "  fun k[M: X!](): U8 iftype A <: U8\n"
    "trait R[X: (C val | C tag), A: Any val]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: U8\n"
    "trait F[X: (C val | C tag), A: Any val] is (L[X, A] & R[X, A])\n"
    "trait G[X: (C val | C tag), A: Any val] is (R[X, A] & L[X, A])\n";
  DO(test_compile(union_no_eph, "verify"));

  TearDown();
  SetUp();
  const char* union_has_iso =
    "class C\n"
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: X!](): U8\n"
    "  fun k[M: X!](): U8 iftype A <: U8\n"
    "trait R[X: (C iso | C tag), A: Any val]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: U8\n"
    "trait F[X: (C iso | C tag), A: Any val] is (L[X, A] & R[X, A])\n"
    "trait G[X: (C iso | C tag), A: Any val] is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(union_has_iso, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* alias_explicit_val =
    "type ValOf[Y] is Y val\n"
    "trait Base[A: Any val]\n"
    "  fun k[M: A](): U8 => 0\n"
    "trait L[A: Any val] is Base[A]\n"
    "  fun k[M: ValOf[A]](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val] is Base[A]\n"
    "  fun k[M: A](): U8 iftype A <: U8 => 2\n"
    "class F[A: Any val] is (L[A] & R[A])\n"
    "  fun k[M: A](): U8 iftype A <: U8 => 3\n"
    "class G[A: Any val] is (R[A] & L[A])\n"
    "  fun k[M: A](): U8 iftype A <: U8 => 3\n";
  DO(test_compile(alias_explicit_val, "verify"));

  TearDown();
  SetUp();
  const char* consume_val =
    "class C\n"
    "class Box[T: Any #any*]\n"
    "trait L[A: Any val, B: C #any]\n"
    "  fun k[N: B, M: Box[N^] ref](): U8\n"
    "  fun k[N: B, M: Box[N^] ref](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[N: C val, M: Box[N] ref](): U8\n"
    "  fun k[N: C val, M: Box[N] ref](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A, C val] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A, C val])\n";
  DO(test_compile(consume_val, "verify"));

  for(const char* concrete_cap : {"Any iso", "Any trn"})
  {
    TearDown();
    SetUp();
    std::string star_to_concrete =
      std::string("class Box[T: Any #any*]\n"
      "trait L[U: Any #any*, A: Any #any]\n"
      "  fun k[X: U, M: Box[X!] ref](): U8\n"
      "  fun k[X: U, M: Box[X!] ref](): U8 iftype A <: Box[X!] ref\n"
      "trait R[A: Any #any]\n"
      "  fun k[X: ") + concrete_cap + ", M: Box[X!] ref](): U8\n"
      "  fun k[X: " + concrete_cap + ", M: Box[X!] ref](): U8"
      " iftype A <: Box[X!] ref\n"
      "trait F[A: Any #any] is (L[" + concrete_cap + ", A] & R[A])\n"
      "trait G[A: Any #any] is (R[A] & L[" + concrete_cap + ", A])\n";
    SCOPED_TRACE(star_to_concrete);
    DO(test_compile(star_to_concrete.c_str(), "verify"));
  }

  for(const char* eph_cap : {"C iso^", "C trn^"})
  {
    TearDown();
    SetUp();
    std::string cap_name = (eph_cap[2] == 'i') ? "iso" : "trn";
    std::string post_rebind_view =
      std::string("class C\n"
      "class Box[T: Any #any*]\n"
      "type AsCap[T: Any #any*] is T ") + cap_name + "\n"
      "trait L[V: C #read, E: Any #any*, A: Any #any]\n"
      "  fun k[U: V, M: E](): U8 => 0\n"
      "  fun k[U: V, M: E](): U8 iftype A <: Box[AsCap[U->M]] ref => 1\n"
      "trait R[E: Any #any*, A: Any #any]\n"
      "  fun k[U: C ref, M: E](): U8 => 0\n"
      "  fun k[U: C ref, M: E](): U8 iftype A <: Box[M!] ref => 2\n"
      "trait F[A: Any #any] is (L[C ref, " + eph_cap + ", A] & R[" + eph_cap +
      ", A])\n"
      "trait G[A: Any #any] is (R[" + eph_cap + ", A] & L[C ref, " + eph_cap +
      ", A])\n";
    SCOPED_TRACE(post_rebind_view);
    DO(test_compile(post_rebind_view.c_str(), "verify"));

    const char* other_cap = (eph_cap[2] == 'i') ? "tag" : "box";
    const std::pair<std::string, std::string> eph_mismatches[] = {
      {"X!", "X"},
      {std::string("X ") + other_cap, "X!"},
    };

    for(const auto& pair : eph_mismatches)
    {
      TearDown();
      SetUp();
      std::string eph_diff =
        std::string("class C\n"
        "class Box[T: Any #any*]\n"
        "trait L[E: Any #any*, A: Any #any]\n"
        "  fun k[X: (E & C #any*)](): U8\n"
        "  fun k[X: (E & C #any*)](): U8 iftype A <: Box[") + pair.first +
        "] ref\n"
        "trait R[E: Any #any*, A: Any #any]\n"
        "  fun k[X: (E & C #any*)](): U8\n"
        "  fun k[X: (E & C #any*)](): U8 iftype A <: Box[" + pair.second +
        "] ref\n"
        "trait F[A: Any #any] is (L[" + eph_cap + ", A] & R[" + eph_cap +
        ", A])\n"
        "trait G[A: Any #any] is (R[" + eph_cap + ", A] & L[" + eph_cap +
        ", A])\n";
      SCOPED_TRACE(eph_diff);
      DO(test_expected_errors(eph_diff.c_str(), "traits", diff_errs));
    }
  }

  {
    const char* view_match =
      "class Box[T: Any #any]\n"
      "trait L[A: Any #any]\n"
      "  fun k[M: Any #any](): U8\n"
      "  fun k[M: Any #any](): U8 iftype A <: Box[box->M] ref\n"
      "trait R[A: Any #any]\n"
      "  fun k[M: Any #any](): U8\n"
      "  fun k[M: Any #any](): U8 iftype A <: Box[box->M] ref\n"
      "trait F[A: Any #any] is (L[A] & R[A])\n"
      "trait G[A: Any #any] is (R[A] & L[A])\n";
    TearDown();
    SetUp();
    DO(test_compile(view_match, "verify"));

    for(const char* other_view : {"M", "trn->M"})
    {
      TearDown();
      SetUp();
      std::string view_diff =
        std::string("class Box[T: Any #any]\n"
        "trait L[A: Any #any]\n"
        "  fun k[M: Any #any](): U8\n"
        "  fun k[M: Any #any](): U8 iftype A <: Box[box->M] ref\n"
        "trait R[A: Any #any]\n"
        "  fun k[M: Any #any](): U8\n"
        "  fun k[M: Any #any](): U8 iftype A <: Box[") + other_view +
        "] ref\n"
        "trait F[A: Any #any] is (L[A] & R[A])\n"
        "trait G[A: Any #any] is (R[A] & L[A])\n";
      SCOPED_TRACE(view_diff);
      DO(test_expected_errors(view_diff.c_str(), "traits", diff_errs));
    }
  }
}

TEST_F(ProvidedSpecializationsTest,
  MethodTypeParamRenamedInterdependentConstraints)
{
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};

  const char* renamed_match =
    "trait L[A: Any val]\n"
    "  fun k[P: Any val, Q: P](): U8\n"
    "  fun k[P: Any val, Q: P](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[X: Any val, Y: X](): U8\n"
    "  fun k[X: Any val, Y: X](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_compile(renamed_match, "verify"));

  TearDown();
  SetUp();
  const char* renamed_mismatch =
    "trait L[A: Any val]\n"
    "  fun k[P: Any val, Q: Any val, S: P](): U8\n"
    "  fun k[P: Any val, Q: Any val, S: P](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[X: Any val, Y: Any val, Z: Y](): U8\n"
    "  fun k[X: Any val, Y: Any val, Z: Y](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_expected_errors(renamed_mismatch, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* unconstrained_match =
    "trait L[A: Any val]\n"
    "  fun k[M](): U8\n"
    "  fun k[M](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[N](): U8\n"
    "  fun k[N](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_compile(unconstrained_match, "verify"));

  TearDown();
  SetUp();
  const char* unconstrained_vs_constrained =
    "trait L[A: Any val]\n"
    "  fun k[M](): U8\n"
    "  fun k[M](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[M: Any val](): U8\n"
    "  fun k[M: Any val](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_expected_errors(unconstrained_vs_constrained, "traits", diff_errs));
}

TEST_F(ProvidedSpecializationsTest, MethodTypeParamAndGuardRecursiveAlias)
{
  const char* rec_alias =
    "class Box[T: Any #any]\n"
    "type Rec is (U8 | Box[Rec] val)\n"
    "trait L[A: Any val]\n"
    "  fun k[M: Rec](): U8\n"
    "  fun k[M: Rec](): U8 iftype A <: Rec\n"
    "trait R[A: Any val]\n"
    "  fun k[M: Rec](): U8\n"
    "  fun k[M: Rec](): U8 iftype A <: Rec\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_compile(rec_alias, "verify"));

  TearDown();
  SetUp();
  const char* distinct_rec_agree =
    "class Box[T: Any #any]\n"
    "type Rec1 is (U8 | Box[Rec1] val)\n"
    "type Rec2 is (Box[Rec2] val | U8)\n"
    "trait L[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: Rec1\n"
    "  fun k(): U8 iftype A <: {[P: Rec1](P): U8} val\n"
    "trait R[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: Rec2\n"
    "  fun k(): U8 iftype A <: {[P: Rec2](P): U8} val\n"
    "trait F[A: Any #any] is (L[A] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A])\n";
  DO(test_compile(distinct_rec_agree, "verify"));

  TearDown();
  SetUp();
  const char* distinct_rec_mismatch =
    "class Box[T: Any #any]\n"
    "type Rec1 is (U8 | Box[Rec1] val)\n"
    "type Rec3 is (String | Box[Rec3] val)\n"
    "trait L[A: Any val]\n"
    "  fun k[M: Any val](): U8\n"
    "  fun k[M: Rec1](): U8 iftype A <: U8\n"
    "trait R[A: Any val]\n"
    "  fun k[M: Any val](): U8\n"
    "  fun k[M: Rec3](): U8 iftype A <: U8\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};
  DO(test_expected_errors(distinct_rec_mismatch, "traits", diff_errs));
}

TEST_F(ProvidedSpecializationsTest, GuardViewpointReducesForAlignedSpecs)
{
  const char* src =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: Any #any, B: C #read]\n"
    "  fun k[N: B](): U8\n"
    "  fun k[N: B](): U8 iftype A <: Box[N->C ref] ref\n"
    "trait R[A: Any #any]\n"
    "  fun k[N: C val](): U8\n"
    "  fun k[N: C val](): U8 iftype A <: Box[C val] ref\n"
    "trait F[A: Any #any] is (L[A, C val] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A, C val])\n";
  DO(test_compile(src, "verify"));

  TearDown();
  SetUp();
  const char* guard_cap_alias =
    "type ValOf[Y] is Y val\n"
    "trait L[X: Any #read, A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: ValOf[X]\n"
    "trait R[X: Any val, A: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X\n"
    "trait F[X: Any val, A: Any val] is (L[X, A] & R[X, A])\n"
    "trait G[X: Any val, A: Any val] is (R[X, A] & L[X, A])\n";
  DO(test_compile(guard_cap_alias, "verify"));

  TearDown();
  SetUp();
  const char* stripped_narrowing_viewpoint =
    "class C\n"
    "class Box[X: Any #any]\n"
    "trait L[A: C #read, D: C #read, B: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: D and B <: Box[A->C ref] ref\n"
    "trait R[A: C #read, B: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: C val and B <: Box[C val] ref\n"
    "trait F[A: C #read, B: Any #any] is (L[A, C val, B] & R[A, B])\n"
    "trait G[A: C #read, B: Any #any] is (R[A, B] & L[A, C val, B])\n";
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};
  DO(test_expected_errors(stripped_narrowing_viewpoint, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* cap_alias_conversion_agree =
    "type Id[T: Any #any] is T\n"
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: Id[X!] box\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X box\n"
    "trait F[X: Any #any, A: Any #any] is (L[X, A] & R[X, A])\n"
    "trait G[X: Any #any, A: Any #any] is (R[X, A] & L[X, A])\n";
  DO(test_compile(cap_alias_conversion_agree, "verify"));
}

TEST_F(ProvidedSpecializationsTest,
  UndecidedCapsetCanonicalizationAndDefiniteMismatch)
{
  const std::string flip = kFlip;
  const char* indet_errs[] = {kIndetErr, kIndetErr, NULL};
  const char* tp_indet_errs[] = {kTpIndetErr, kTpIndetErr, NULL};
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};

  std::string tp_cap_indet = flip +
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: X val](): U8\n"
    "  fun k[M: X val](): U8 iftype A <: U8\n"
    "trait R[X: Any #any, A: Any val]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: U8\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any val]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any val]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(tp_cap_indet.c_str(), "traits", tp_indet_errs));

  TearDown();
  SetUp();
  std::string tp_cap_definite = flip +
    "class Two[P: Any #any, Q: Any #any]\n"
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: Two[X val, U8] ref](): U8\n"
    "  fun k[M: Two[X val, U8] ref](): U8 iftype A <: U8\n"
    "trait R[X: Any #any, A: Any val]\n"
    "  fun k[M: Two[X, String] ref](): U8\n"
    "  fun k[M: Two[X, String] ref](): U8 iftype A <: U8\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any val]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any val]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(tp_cap_definite.c_str(), "traits", diff_errs));

  TearDown();
  SetUp();
  std::string tp_distinct_caps = flip +
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: X ref](): U8\n"
    "  fun k[M: X ref](): U8 iftype A <: U8\n"
    "trait R[X: Any #any, A: Any val]\n"
    "  fun k[M: X box](): U8\n"
    "  fun k[M: X box](): U8 iftype A <: U8\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any val]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any val]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(tp_distinct_caps.c_str(), "traits", diff_errs));

  TearDown();
  SetUp();
  std::string tp_eph_indet = flip +
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: X!](): U8\n"
    "  fun k[M: X!](): U8 iftype A <: U8\n"
    "trait R[X: Any #any, A: Any val]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: U8\n"
    "trait F[X: ((Flip iso & FlipI iso) | U8 val), A: Any val]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip iso & FlipI iso) | U8 val), A: Any val]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(tp_eph_indet.c_str(), "traits", tp_indet_errs));

  TearDown();
  SetUp();
  std::string guard_cap_indet = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X val\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(guard_cap_indet.c_str(), "traits", indet_errs));

  TearDown();
  SetUp();
  std::string guard_cap_definite = flip +
    "trait L[X: Any #any, A: Any #any, B: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X val and B <: U8\n"
    "trait R[X: Any #any, A: Any #any, B: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X and B <: String\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any, B: Any val]\n"
    "  is (L[X, A, B] & R[X, A, B])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any, B: Any val]\n"
    "  is (R[X, A, B] & L[X, A, B])\n";
  DO(test_expected_errors(guard_cap_definite.c_str(), "traits", diff_errs));

  TearDown();
  SetUp();
  std::string guard_distinct_caps = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X ref\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X box\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(guard_distinct_caps.c_str(), "traits", diff_errs));

  for(int order = 0; order < 2; order++)
  {
    TearDown();
    SetUp();
    std::string l_union = (order == 0) ? "(X ref | X val)" : "(X val | X ref)";
    std::string r_union = (order == 0) ? "(X ref | X box)" : "(X box | X ref)";
    std::string union_mismatch = flip +
      "trait L[X: Any #any, A: Any #any]\n"
      "  fun k(): U8\n"
      "  fun k(): U8 iftype A <: " + l_union + "\n"
      "trait R[X: Any #any, A: Any #any]\n"
      "  fun k(): U8\n"
      "  fun k(): U8 iftype A <: " + r_union + "\n"
      "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
      "  is (L[X, A] & R[X, A])\n"
      "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
      "  is (R[X, A] & L[X, A])\n";
    SCOPED_TRACE(union_mismatch);
    DO(test_expected_errors(union_mismatch.c_str(), "traits", diff_errs));
  }

  TearDown();
  SetUp();
  std::string compound_clause_mismatch = flip +
    "trait L[X: Any #any, A: Any #any, B: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X ref and B <: X\n"
    "trait R[X: Any #any, A: Any #any, B: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X box and B <: X\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any, B: Any #any]\n"
    "  is (L[X, A, B] & R[X, A, B])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any, B: Any #any]\n"
    "  is (R[X, A, B] & L[X, A, B])\n";
  DO(test_expected_errors(compound_clause_mismatch.c_str(), "traits",
    diff_errs));

  TearDown();
  SetUp();
  std::string impossible_tag_vs_bare = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X tag\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(impossible_tag_vs_bare.c_str(), "traits",
    diff_errs));

  TearDown();
  SetUp();
  std::string reordered_union_and_clauses = flip +
    "type Inner[X: Any #any] is (X val | U8)\n"
    "trait L[X: Any #any, A: Any #any, B: Any val]\n"
    "  fun k[M: (Inner[X] | String)](): U8\n"
    "  fun k[M: (Inner[X] | String)](): U8 iftype B <: U8 and A <: X val\n"
    "trait R[X: Any #any, A: Any #any, B: Any val]\n"
    "  fun k[M: (X | U8 | String)](): U8\n"
    "  fun k[M: (X | U8 | String)](): U8 iftype A <: X and B <: U8\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any, B: Any val]\n"
    "  is (L[X, A, B] & R[X, A, B])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val), A: Any #any, B: Any val]\n"
    "  is (R[X, A, B] & L[X, A, B])\n";
  DO(test_expected_errors(reordered_union_and_clauses.c_str(), "traits",
    tp_indet_errs));

  TearDown();
  SetUp();
  std::string two_bit_certain_plus_undecided = flip +
    "trait L[X: Any #any, A: Any val]\n"
    "  fun k[M: X!](): U8\n"
    "  fun k[M: X!](): U8 iftype A <: U8\n"
    "trait R[X: Any #any, A: Any val]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: U8\n"
    "trait F[X: ((Flip iso & FlipI iso) | U8 val | String box), A: Any val]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip iso & FlipI iso) | U8 val | String box), A: Any val]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(two_bit_certain_plus_undecided.c_str(), "traits",
    tp_indet_errs));

  TearDown();
  SetUp();
  std::string asym_method_tp_undecided = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k[M: X val](): U8\n"
    "  fun k[M: X val](): U8 iftype A <: M\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: M!\n"
    "trait F[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(asym_method_tp_undecided.c_str(), "traits",
    tp_indet_errs));

  TearDown();
  SetUp();
  std::string asym_method_tp_same_constraint = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: M\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k[M: X](): U8\n"
    "  fun k[M: X](): U8 iftype A <: M!\n"
    "trait F[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(asym_method_tp_same_constraint.c_str(), "traits",
    indet_errs));

  TearDown();
  SetUp();
  std::string undecided_always_agrees = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X!\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X\n"
    "trait F[X: ((Flip ref & FlipI ref) | U8 val | String box), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip ref & FlipI ref) | U8 val | String box), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_compile(undecided_always_agrees.c_str(), "verify"));

  TearDown();
  SetUp();
  std::string sat_undecided_val = flip +
    "class Box[T: Any #any]\n"
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X val\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: X\n"
    "trait F[K: (Flip ref & FlipI ref), X: Box[K] val, A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[K: (Flip ref & FlipI ref), X: Box[K] val, A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_expected_errors(sat_undecided_val.c_str(), "traits", indet_errs));

  TearDown();
  SetUp();
  std::string sat_undecided_multibit_no_singleton = flip +
    "class Box[T: Any #any]\n"
    "trait L[M: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: M val\n"
    "trait R[M: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: M\n"
    "trait F[K: (Flip ref & FlipI ref), M: Box[K] #read, A: Any #any]\n"
    "  is (L[M, A] & R[M, A])\n"
    "trait G[K: (Flip ref & FlipI ref), M: Box[K] #read, A: Any #any]\n"
    "  is (R[M, A] & L[M, A])\n";
  DO(test_expected_errors(sat_undecided_multibit_no_singleton.c_str(),
    "traits", diff_errs));

  TearDown();
  SetUp();
  const char* unsat_capset_none =
    "class Box[T: Any #any]\n"
    "trait L[A: Any #any, B: Any #any]\n"
    "  fun k[X: B](): U8\n"
    "  fun k[X: B](): U8 iftype A <: Box[X val] ref\n"
    "trait R[A: Any #any, B: Any #any]\n"
    "  fun k[X: B](): U8\n"
    "  fun k[X: B](): U8 iftype A <: Box[X] ref\n"
    "trait F[A: Any #any] is (L[A, (U8 & String)] & R[A, (U8 & String)])\n"
    "trait G[A: Any #any] is (R[A, (U8 & String)] & L[A, (U8 & String)])\n";
  DO(test_expected_errors(unsat_capset_none, "traits", diff_errs));

  TearDown();
  SetUp();
  std::string undecided_eph_capset = flip +
    "class Box[T: Any #any*]\n"
    "trait L[E: Any #any*, A: Any #any]\n"
    "  fun k[X: (E & Any #any*)](): U8\n"
    "  fun k[X: (E & Any #any*)](): U8 iftype A <: Box[X!] ref\n"
    "trait R[E: Any #any*, A: Any #any]\n"
    "  fun k[X: (E & Any #any*)](): U8\n"
    "  fun k[X: (E & Any #any*)](): U8 iftype A <: Box[X] ref\n"
    "trait F[A: Any #any]\n"
    "  is (L[((Flip iso^ & FlipI iso^) | U8 val | String box), A] &\n"
    "    R[((Flip iso^ & FlipI iso^) | U8 val | String box), A])\n"
    "trait G[A: Any #any]\n"
    "  is (R[((Flip iso^ & FlipI iso^) | U8 val | String box), A] &\n"
    "    L[((Flip iso^ & FlipI iso^) | U8 val | String box), A])\n";
  DO(test_expected_errors(undecided_eph_capset.c_str(), "traits", indet_errs));
}

TEST_F(ProvidedSpecializationsTest, TemporaryMethodTypeParamChainedCapset)
{
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};

  // M2: M1 with M1: A instantiated to U8 makes M2 val agree with M2.
  const char* chained_val_match =
    "class Box[T: Any #any]\n"
    "trait L[A: Any #any, X: Any #any]\n"
    "  fun k[M1: A, M2: M1](): U8 => 0\n"
    "  fun k[M1: A, M2: M1](): U8 iftype X <: Box[M2 val] ref => 1\n"
    "trait R[B: Any val, X: Any #any]\n"
    "  fun k[M1: B, M2: M1](): U8 => 0\n"
    "  fun k[M1: B, M2: M1](): U8 iftype X <: Box[M2] ref => 1\n"
    "trait F[X: Any #any] is (L[U8, X] & R[U8, X])\n"
    "trait G[X: Any #any] is (R[U8, X] & L[U8, X])\n";
  DO(test_compile(chained_val_match, "verify"));

  // M becomes unsatisfiable (String & U8), so N ref does not agree with N.
  TearDown();
  SetUp();
  const char* chained_unsat_mismatch =
    "class Box[T: Any #any]\n"
    "trait L[A: Any #any, B: Any #any, X: Any val]\n"
    "  fun k[M: (A & U8), N: (Box[M] #any & B), P: N ref](): U8 => 0\n"
    "  fun k[M: (A & U8), N: (Box[M] #any & B), P: N ref](): U8\n"
    "    iftype X <: U8 => 1\n"
    "trait R[A: Any #any, B: Any #any, X: Any val]\n"
    "  fun k[M: (A & U8), N: (Box[M] #any & B), P: N](): U8 => 0\n"
    "  fun k[M: (A & U8), N: (Box[M] #any & B), P: N](): U8\n"
    "    iftype X <: U8 => 2\n"
    "trait F[X: Any val] is (L[String, Any ref, X] & R[String, Any ref, X])\n"
    "trait G[X: Any val] is (R[String, Any ref, X] & L[String, Any ref, X])\n";
  DO(test_expected_errors(chained_unsat_mismatch, "traits", diff_errs));
}

TEST_F(ProvidedSpecializationsTest,
  AlignedMethodTypeParamDiamondUndecidedCapset)
{
  const std::string flip = kFlip;

  std::string diamond = flip +
    "trait Base[X: Any #any, A: Any #any]\n"
    "  fun k[M: X](): U8 => 0\n"
    "  fun k[M: X](): U8 iftype A <: M! => 1\n"
    "trait L[X: Any #any, A: Any #any] is Base[X, A]\n"
    "trait R[X: Any #any, A: Any #any] is Base[X, A]\n"
    "trait F[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_compile(diamond.c_str(), "verify"));

  TearDown();
  SetUp();
  std::string lambda_diamond = flip +
    "trait L[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[M: X](M!): U8} val\n"
    "trait R[X: Any #any, A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[N: X](N!): U8} val\n"
    "trait F[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (L[X, A] & R[X, A])\n"
    "trait G[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (R[X, A] & L[X, A])\n";
  DO(test_compile(lambda_diamond.c_str(), "verify"));

  TearDown();
  SetUp();
  std::string semantic_coupled = flip +
    "type Id[T: Any #any] is T\n"
    "trait L1[A: Any #any, P: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[M: (P & FlipI ref)](M!): U8} val\n"
    "trait R1[A: Any #any, P: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[M: (FlipI ref & P)](M!): U8} val\n"
    "trait F1[A: Any #any] is (L1[A, Flip ref] & R1[A, Flip ref])\n"
    "trait G1[A: Any #any] is (R1[A, Flip ref] & L1[A, Flip ref])\n"
    "trait L1u[A: Any #any, P: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8\n"
    "    iftype A <: {[M: ((P & FlipI ref) | U8 val)](M val): U8} val\n"
    "trait R1u[A: Any #any, P: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8\n"
    "    iftype A <: {[M: (U8 val | (FlipI ref & P))](M val): U8} val\n"
    "trait F1u[A: Any #any] is (L1u[A, Flip ref] & R1u[A, Flip ref])\n"
    "trait G1u[A: Any #any] is (R1u[A, Flip ref] & L1u[A, Flip ref])\n"
    "trait L2[X: Any #any, A: Any #any]\n"
    "  fun k[M1: Id[X], M2: M1](): U8\n"
    "  fun k[M1: Id[X], M2: M1](): U8 iftype A <: M2!\n"
    "trait R2[X: Any #any, A: Any #any]\n"
    "  fun k[N1: X, N2: N1](): U8\n"
    "  fun k[N1: X, N2: N1](): U8 iftype A <: N2!\n"
    "trait F2[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (L2[X, A] & R2[X, A])\n"
    "trait G2[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (R2[X, A] & L2[X, A])\n"
    "trait L3[A: Any #any]\n"
    "  fun k[M1: M2, M2: M1](): U8\n"
    "  fun k[M1: M2, M2: M1](): U8 iftype A <: M1!\n"
    "trait R3[A: Any #any]\n"
    "  fun k[N1: N2, N2: N1](): U8\n"
    "  fun k[N1: N2, N2: N1](): U8 iftype A <: N1!\n"
    "trait F3[A: Any #any] is (L3[A] & R3[A])\n"
    "trait G3[A: Any #any] is (R3[A] & L3[A])\n"
    "interface WrapC[T: Any #any]\n"
    "trait L4[X: Any #any, A: Any #any]\n"
    "  fun k[M1: (WrapC[M2] #any & X), M2: M1](): U8\n"
    "  fun k[M1: (WrapC[M2] #any & X), M2: M1](): U8 iftype A <: M1!\n"
    "trait R4[X: Any #any, A: Any #any]\n"
    "  fun k[N1: (WrapC[N2] #any & X), N2: N1](): U8\n"
    "  fun k[N1: (WrapC[N2] #any & X), N2: N1](): U8 iftype A <: N1!\n"
    "trait F4[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (L4[X, A] & R4[X, A])\n"
    "trait G4[X: ((Flip iso & FlipI iso) | U8 val), A: Any #any]\n"
    "  is (R4[X, A] & L4[X, A])\n";
  DO(test_compile(semantic_coupled.c_str(), "verify"));

  // Covered specializations (A <: Z shadowed by A <: Y) are dropped during
  // per-trait simplification, so differing method type parameters on them do
  // not conflict across traits in either `is` order.
  TearDown();
  SetUp();
  std::string covered_uncoupled = flip +
    "class C\n"
    "class Box[T: Any #any]\n"
    "trait L[Z: C #read, P: C #read, X: Any #any, A: Any #any, B: Any #any]\n"
    "  fun k[M1: X, M2: M1](): U8\n"
    "  fun k[M1: X, M2: M1](): U8 iftype A <: P\n"
    "  fun k[M1: X, M2: M1](): U8 iftype A <: Z and B <: Box[M2!] ref\n"
    "trait R[Z: C #read, P: C #read, X: Any #any, A: Any #any, B: Any #any]\n"
    "  fun k[N1: X, N2: N1](): U8\n"
    "  fun k[N1: X, N2: N1](): U8 iftype A <: P\n"
    "  fun k[N1: X val, N2: N1](): U8 iftype A <: Z and B <: Box[N2!] ref\n"
    "trait F[Z: C #read, Y: Z, X: ((Flip iso & FlipI iso) | U8 val),\n"
    "  A: Any #any, B: Any #any] is (L[Z, Y, X, A, B] & R[Z, Y, X, A, B])\n"
    "trait G[Z: C #read, Y: Z, X: ((Flip iso & FlipI iso) | U8 val),\n"
    "  A: Any #any, B: Any #any] is (R[Z, Y, X, A, B] & L[Z, Y, X, A, B])\n";
  // Stopped at "traits" because R's covered specialization declares N1: X val
  // (differing from R's default N1: X), which PASS_EXPR rejects on R itself.
  DO(test_compile(covered_uncoupled.c_str(), "traits"));

  for(const char* name : {"F", "G"})
  {
    ast_t* t = lookup_type(name);
    ASSERT_NE((void*)NULL, t);
    ast_t* group = ast_get(t, stringtab(opt.strtab, "k"));
    ASSERT_NE((void*)NULL, group);
    ASSERT_EQ(TK_METHODGROUP, ast_id(group));
    ASSERT_EQ(2u, ast_childcount(group));
  }

  TearDown();
  SetUp();
  std::string covered_wrapped_uncoupled = flip +
    "class C\n"
    "class Box[T: Any #any]\n"
    "type Wrap[T: Any #any] is T\n"
    "trait L[Z: C #read, P: C #read, X: Any #any, A: Any #any, B: Any #any]\n"
    "  fun k[M1: X, M2: Wrap[M1]](): U8\n"
    "  fun k[M1: X, M2: Wrap[M1]](): U8 iftype A <: P\n"
    "  fun k[M1: X, M2: Wrap[M1]](): U8\n"
    "    iftype A <: Z and B <: Box[Wrap[M2!]] ref\n"
    "trait R[Z: C #read, P: C #read, X: Any #any, A: Any #any, B: Any #any]\n"
    "  fun k[N1: X, N2: Wrap[N1]](): U8\n"
    "  fun k[N1: X, N2: Wrap[N1]](): U8 iftype A <: P\n"
    "  fun k[N1: X val, N2: Wrap[N1]](): U8\n"
    "    iftype A <: Z and B <: Box[Wrap[N2!]] ref\n"
    "trait F[Z: C #read, Y: Z, X: ((Flip iso & FlipI iso) | U8 val),\n"
    "  A: Any #any, B: Any #any] is (L[Z, Y, X, A, B] & R[Z, Y, X, A, B])\n"
    "trait G[Z: C #read, Y: Z, X: ((Flip iso & FlipI iso) | U8 val),\n"
    "  A: Any #any, B: Any #any] is (R[Z, Y, X, A, B] & L[Z, Y, X, A, B])\n";
  DO(test_compile(covered_wrapped_uncoupled.c_str(), "traits"));

  for(const char* name : {"F", "G"})
  {
    ast_t* t = lookup_type(name);
    ASSERT_NE((void*)NULL, t);
    ast_t* group = ast_get(t, stringtab(opt.strtab, "k"));
    ASSERT_NE((void*)NULL, group);
    ASSERT_EQ(TK_METHODGROUP, ast_id(group));
    ASSERT_EQ(2u, ast_childcount(group));
  }

  // Coupled constraints with asymmetric capset-bound work limits must produce
  // the same outcome in both `is` orders.
  TearDown();
  SetUp();
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};
  std::string sym_coupled_bounds =
    "class C\n"
    "type R0 is (C ref | C val | C box)\n"
    "type R1 is (R0 | R0)\n"
    "type R2 is (R1 | R1)\n"
    "type R3 is (R2 | R2)\n"
    "type R4 is (R3 | R3)\n"
    "type R5 is (R4 | R4)\n"
    "type R6 is (R5 | R5)\n"
    "type R7 is (R6 | R6)\n"
    "type R8 is (R7 | R7)\n"
    "type R9 is (R8 | R8)\n"
    "type R10 is (R9 | R9)\n"
    "type R11 is (R10 | R10)\n"
    "type R12 is (R11 | R11)\n"
    "type R13 is (R12 | R12)\n"
    "type R14 is (R13 | R13)\n"
    "type R15 is (R14 | R14)\n"
    "trait L[Z: C #read, A: Any #any, B: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: Z and B <: {[M: R0](M): U8} val\n"
    "trait R[Z: C #read, A: Any #any, B: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: Z and B <: {[M: R15](M val): U8} val\n"
    "trait F[Z: C #read, A: Any #any, B: Any #any]\n"
    "  is (L[Z, A, B] & R[Z, A, B])\n"
    "trait G[Z: C #read, A: Any #any, B: Any #any]\n"
    "  is (R[Z, A, B] & L[Z, A, B])\n";
  DO(test_expected_errors(sym_coupled_bounds.c_str(), "traits", diff_errs));
}

TEST_F(ProvidedSpecializationsTest, LambdaBinderCapAgreementAndMismatch)
{
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};

  const char* lambda_binder_agree =
    "trait L[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[Q: Any val](Q!): U8} val\n"
    "trait R[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[P: Any val](P): U8} val\n"
    "trait F[A: Any #any] is (L[A] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A])\n";
  DO(test_compile(lambda_binder_agree, "verify"));

  TearDown();
  SetUp();
  const char* lambda_binder_mismatch =
    "trait L[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[Q: Any iso](Q!): U8} val\n"
    "trait R[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[P: Any iso](P): U8} val\n"
    "trait F[A: Any #any] is (L[A] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A])\n";
  DO(test_expected_errors(lambda_binder_mismatch, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* lambda_default_mismatch =
    "trait L[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: {[P: Any val = U8](P): None} val => 1\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: {[P: Any val](P): None} val => 2\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_expected_errors(lambda_default_mismatch, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* lambda_constructable_mismatch =
    "trait L[X: Any val, A: Any val]\n"
    "  fun k[M: {[P: X](P): None} val](): U8 => 0\n"
    "  fun k[M: {[P: X](P): None} val](): U8 iftype A <: U8 => 1\n"
    "trait R[A: Any val]\n"
    "  fun k[M: {[P: U8](P): None} val](): U8 => 0\n"
    "  fun k[M: {[P: U8](P): None} val](): U8 iftype A <: U8 => 2\n"
    "trait F[A: Any val] is (L[U8, A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[U8, A])\n";
  DO(test_expected_errors(lambda_constructable_mismatch, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* lambda_infer_mismatch =
    "type Id[T: Any val] is T\n"
    "trait L[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: {[P: Any val](Id[P]): None} val => 1\n"
    "trait R[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: {[P: Any val](P): None} val => 2\n"
    "trait F[A: Any val] is (L[A] & R[A])\n"
    "trait G[A: Any val] is (R[A] & L[A])\n";
  DO(test_expected_errors(lambda_infer_mismatch, "traits", diff_errs));

  TearDown();
  SetUp();
  const char* lambda_binder_viewpoint =
    "class C\n"
    "class Box[T: Any #any]\n"
    "trait L[A: Any #any, B: C #read]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[N: B](Box[N->C ref] ref): U8} val\n"
    "trait R[A: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: {[N: C val](Box[C val] ref): U8} val\n"
    "trait F[A: Any #any] is (L[A, C val] & R[A])\n"
    "trait G[A: Any #any] is (R[A] & L[A, C val])\n";
  DO(test_compile(lambda_binder_viewpoint, "verify"));
}

TEST_F(ProvidedSpecializationsTest, WorkLimitVsDefiniteGuardMismatch)
{
  const char* indet_errs[] = {kIndetErr, kIndetErr, NULL};
  const char* diff_errs[] = {kDiffErr, kDiffErr, NULL};

  std::string union_a;
  std::string union_b;
  make_indeterminate_union_pair(union_a, union_b);
  std::string work_limit_vs_definite =
    "class Box[P: Any val, Q: Any val, S: Any val]\n"
    "trait L[X: Any val, Y: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype X <: (" + union_a + ") and Y <: U8\n"
    "trait R[X: Any val, Y: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype X <: (" + union_b + ") and Y <: String\n"
    "trait F[X: Any val, Y: Any val] is (L[X, Y] & R[X, Y])\n"
    "trait G[X: Any val, Y: Any val] is (R[X, Y] & L[X, Y])\n";
  DO(test_expected_errors(work_limit_vs_definite.c_str(), "traits", diff_errs));

  TearDown();
  SetUp();
  std::string work_limit_indet_control =
    "class Box[P: Any val, Q: Any val, S: Any val]\n"
    "trait L[X: Any val, Y: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype X <: (" + union_a + ") and Y <: U8\n"
    "trait R[X: Any val, Y: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype X <: (" + union_b + ") and Y <: U8\n"
    "trait F[X: Any val, Y: Any val] is (L[X, Y] & R[X, Y])\n"
    "trait G[X: Any val, Y: Any val] is (R[X, Y] & L[X, Y])\n";
  DO(test_expected_errors(work_limit_indet_control.c_str(), "traits",
    indet_errs));
}

TEST_F(ProvidedSpecializationsTest, LocalIndeterminateGuardIsAnError)
{
  const char* errs[] = {kIndetErr, NULL};

  std::string with_inherited_spec = std::string(kFlip) +
    "trait T[A: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: U8 => 1\n"
    "class K[A: Any val, B: Flip ref] is T[A]\n"
    "  fun k(): U8 iftype B <: FlipI ref => 2\n";
  DO(test_expected_errors(with_inherited_spec.c_str(), "traits", errs));

  TearDown();
  SetUp();
  std::string unguarded_only = std::string(kFlip) +
    "trait T\n"
    "  fun k(): U8 => 0\n"
    "class K[B: Flip ref] is T\n"
    "  fun k(): U8 iftype B <: FlipI ref => 2\n";
  DO(test_expected_errors(unguarded_only.c_str(), "traits", errs));
}

TEST_F(ProvidedSpecializationsTest,
  LocalTrueGuardDoesNotReplaceInheritedUndecidedSlot)
{
  // Local A <: Z evaluates to true (since A: Z), so it must not replace
  // inherited undecided A <: Y; it precedes inherited specializations and
  // shadows A <: Y in both provides orders.
  const char* src =
    "class C\n"
    "trait L[P: C #read, A: Any #any]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "trait R[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "  fun k(): U8 iftype A <: Q => 2\n"
    "trait F[Z: C #read, V: C #read, Y: V, W: V, A: Z] is\n"
    "  (L[Y, A] & R[Y, W, A])\n"
    "  fun k(): U8 iftype A <: Z => 3\n"
    "trait G[Z: C #read, V: C #read, Y: V, W: V, A: Z] is\n"
    "  (R[Y, W, A] & L[Y, A])\n"
    "  fun k(): U8 iftype A <: Z => 3\n";
  const char* err =
    "specialization is unreachable because a previous guard matches all the "
    "same types";
  const char* errs[] = {err, err, NULL};
  DO(test_expected_errors(src, "verify", errs));

  TearDown();
  SetUp();
  const char* single_trait =
    "class C\n"
    "trait T[P: C #read, A: Any #any]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "class K[Z: C #read, Y: C #read, A: Z] is T[Y, A]\n"
    "  fun k(): U8 iftype A <: Z => 2\n";
  const char* single_errs[] = {err, NULL};
  DO(test_expected_errors(single_trait, "verify", single_errs));
}

TEST_F(ProvidedSpecializationsTest,
  LocalSpecializationSkipsTrailingInheritedTrueSpec)
{
  // Local A <: Y is undecided, while inherited A <: Z is a trailing unpromoted
  // always-true specialization. Matching skips the trailing true
  // specialization, so local A <: Y is prepended before T's B <: String
  // specialization and shadows it.
  const char* src =
    "class C\n"
    "trait T[Z: C #read, A: Any #any]\n"
    "  fun f[B: Any val](): U8 ? => error\n"
    "  fun f[B: Any val](): U8 iftype B <: String ? => error\n"
    "  fun f[B: Any val](): U8 iftype A <: Z => 1\n"
    "class K[Z: C #read, Y: Z, A: Z] is T[Z, A]\n"
    "  fun f[B: Any val](): U8 iftype A <: Y => 2\n";
  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
    "same types", NULL};
  DO(test_expected_errors(src, "verify", errs));

  // A local specialization covering an inherited unpromoted trailing
  // always-true fallback is valid because the fallback stands in for the
  // unguarded default.
  TearDown();
  SetUp();
  const char* cover_trailing_true =
    "trait T[B: Any val, C: B, D: Any val]\n"
    "  fun f(): Any val => U8(0)\n"
    "  fun f(): Any val iftype B <: U8 and C <: U16 => U8(1)\n"
    "  fun f(): U8 iftype D <: Any val => U8(2)\n"
    "class K[B: Any val, C: B] is T[B, C, String]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype B <: Any val => U8(3)\n";
  DO(test_compile(cover_trailing_true, "verify"));

  // In two-step inheritance where the trailing always-true fallback is later
  // dropped as shadowed, the compiler must still check the remaining trailing
  // undecided specialization for local shadowing.
  TearDown();
  SetUp();
  const char* two_step_shadowed =
    "trait T[A: Any val, B: Any val]\n"
    "  fun f(): Any val => U8(0)\n"
    "  fun f(): Any val iftype A <: (U8 | U16) => U8(1)\n"
    "  fun f(): Any val iftype A <: U32 => U8(2)\n"
    "  fun f(): U8 iftype B <: U16 => U8(3)\n"
    "trait Mid[A: Any val] is T[A, U16]\n"
    "class Sub[A: (U8 | U16 | U32)] is Mid[A]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: (U16 | U32) => U8(4)\n";
  DO(test_expected_errors(two_step_shadowed, "verify", errs));
}

TEST_F(ProvidedSpecializationsTest,
  LocalFalseGuardDoesNotReplaceInheritedUndecidedSlot)
{
  // Inherited B <: U8 and C <: U16 (with C: B) remains undecided with
  // AST_FLAG_NEVER_HOLDS; local A <: String evaluates to false (for A: U8), so
  // it does not replace that inherited slot and is prepended instead.
  const char* local_false =
    "trait T[B: Any val, C: B]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype B <: U8 and C <: U16 => 1\n"
    "class K[A: U8, B: Any val, C: B] is T[B, C]\n"
    "  fun f(): U8 iftype A <: String => 2\n";
  DO(test_compile(local_false, "verify"));
  ast_t* group = ast_get(lookup_type("K"), stringtab(opt.strtab, "f"));
  ASSERT_EQ(ast_id(group), TK_METHODGROUP);
  ASSERT_EQ(ast_childcount(group), 3u);
}

TEST_F(ProvidedSpecializationsTest,
  InterleavedCoveredSpecIsOrderIndependent)
{
  // L has a covered specialization (A <: Z, covered by A <: Y under shared
  // type arguments) interleaved before B <: U8. Both trait simplification and
  // subtyping drop A <: Z, so both `is` orders compile cleanly.
  const char* src =
    "class C\n"
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): Any val => U8(0)\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "  fun k(): (String | U16) iftype A <: Z => \"covered\"\n"
    "  fun k(): U16 iftype B <: U8 => 3\n"
    "trait R[P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): Any val => U8(0)\n"
    "  fun k(): U8 iftype A <: P => 10\n"
    "  fun k(): U16 iftype B <: U8 => 30\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (L[Z, Y, A, B] & R[Y, A, B])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (R[Y, A, B] & L[Z, Y, A, B])\n";
  DO(test_compile(src, "verify"));

  TearDown();
  SetUp();
  const char* valid_src =
    "class C\n"
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): Any val => U8(0)\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "  fun k(): U16 iftype A <: Z => 2\n"
    "  fun k(): (String | U16) iftype B <: U8 => \"s\"\n"
    "trait R[P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): Any val => U8(0)\n"
    "  fun k(): U8 iftype A <: P => 10\n"
    "  fun k(): (String | U16) iftype B <: U8 => \"r\"\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (L[Z, Y, A, B] & R[Y, A, B])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (R[Y, A, B] & L[Z, Y, A, B])\n";
  DO(test_compile(valid_src, "verify"));
}

TEST_F(ProvidedSpecializationsTest,
  CoveredSpecsWithLargeUnionGuardsAreDropped)
{
  // Unreachable covered specializations are dropped per-trait, so their
  // guards are never compared across traits.
  std::string union_a;
  std::string union_b;
  make_indeterminate_union_pair(union_a, union_b);

  std::string src =
    "class C\n"
    "class Box[X: Any val, Y: Any val, Z: Any val]\n"
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "  fun k(): U8 iftype A <: Z and B <: (" + union_a + ") => 2\n"
    "trait R[Z: C #read, P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype A <: P => 1\n"
    "  fun k(): U8 iftype A <: Z and B <: (" + union_b + ") => 3\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (L[Z, Y, A, B] & R[Z, Y, A, B])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (R[Z, Y, A, B] & L[Z, Y, A, B])\n";
  DO(test_compile(src.c_str(), "verify"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }
}

TEST_F(ProvidedSpecializationsTest, CoveredSpecsAreDroppedAcrossTraits)
{
  // Covered undecided specializations are dropped during per-trait
  // simplification, leaving only the unguarded default and reachable
  // specializations in identical form regardless of `is` order.
  const char* norm_merge =
    "class C\n"
    "class Box[T: Any #any]\n"
    "type ValOf[Y] is Y val\n"
    "trait L[Z: C #read, P: C #read, A: Any #any, B: C #read, D: Any #any,\n"
    "  X: Any #read]\n"
    "  fun k[N: B](): U8\n"
    "  fun k[N: B](): U8 iftype A <: P\n"
    "  fun k[N: B](): U8 iftype A <: Z and D <: Box[N->C ref] ref\n"
    "  fun k[N: B](): U8 iftype A <: Z and A <: ValOf[X]\n"
    "trait R[Z: C #read, P: C #read, A: Any #any, D: Any #any, X: Any val]\n"
    "  fun k[N: C val](): U8\n"
    "  fun k[N: C val](): U8 iftype A <: P\n"
    "  fun k[N: C val](): U8 iftype A <: Z and D <: Box[C val] ref\n"
    "  fun k[N: C val](): U8 iftype A <: Z and A <: X\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, D: Any #any, X: Any val]\n"
    "  is (L[Z, Y, A, C val, D, X] & R[Z, Y, A, D, X])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, D: Any #any, X: Any val]\n"
    "  is (R[Z, Y, A, D, X] & L[Z, Y, A, C val, D, X])\n";
  DO(test_compile(norm_merge, "verify"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }

  TearDown();
  SetUp();
  const char* multi_covered =
    "class C\n"
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any val, D: Any val]\n"
    "  fun k(): U8 ? => error\n"
    "  fun k(): U8 iftype A <: P ? => error\n"
    "  fun k(): U8 iftype A <: Z and B <: U8 => 2\n"
    "  fun k(): U8 iftype A <: Z and B <: U16 => 3\n"
    "  fun k(): U8 iftype D <: Any val => 1\n"
    "trait R[Z: C #read, P: C #read, A: Any #any, B: Any val, D: Any val]\n"
    "  fun k(): U8 ? => error\n"
    "  fun k(): U8 iftype A <: P ? => error\n"
    "  fun k(): U8 iftype A <: Z and B <: U32 => 4\n"
    "  fun k(): U8 iftype D <: Any val => 1\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (L[Z, Y, A, B, U8] & R[Z, Y, A, B, U8])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (R[Z, Y, A, B, U8] & L[Z, Y, A, B, U8])\n";
  DO(test_compile(multi_covered, "verify"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 3u);

    ast_t* s0 = ast_childidx(group, 0);
    ast_t* s1 = ast_childidx(group, 1);
    ast_t* s2 = ast_childidx(group, 2);
    ASSERT_EQ(ast_id(ast_childidx(s0, 5)), TK_NONE);
    ASSERT_FALSE(ast_checkflag(s1, AST_FLAG_COVERED_SHARED));
    ASSERT_EQ(guard_eval(ast_childidx(s1, 5), s1, &opt), IFTYPE_UNDECIDED);
    ASSERT_FALSE(ast_checkflag(s2, AST_FLAG_COVERED_SHARED));
    ASSERT_EQ(guard_eval(ast_childidx(s2, 5), s2, &opt), IFTYPE_TRUE);
  }

  const std::string flip = std::string("class C\n") + kFlip;
  TearDown();
  SetUp();
  std::string cov_indet = flip +
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any #any, X: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: Z and B <: X val\n"
    "trait R[Z: C #read, P: C #read, A: Any #any, B: Any #any, X: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: Z and B <: X\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any #any,\n"
    "  X: ((Flip ref & FlipI ref) | U8 val)]\n"
    "  is (L[Z, Y, A, B, X] & R[Z, Y, A, B, X])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any #any,\n"
    "  X: ((Flip ref & FlipI ref) | U8 val)]\n"
    "  is (R[Z, Y, A, B, X] & L[Z, Y, A, B, X])\n";
  DO(test_compile(cov_indet.c_str(), "verify"));

  TearDown();
  SetUp();
  std::string cov_distinct = flip +
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any #any, X: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: Z and B <: X ref\n"
    "trait R[Z: C #read, P: C #read, A: Any #any, B: Any #any, X: Any #any]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: Z and B <: X box\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any #any,\n"
    "  X: ((Flip ref & FlipI ref) | U8 val)]\n"
    "  is (L[Z, Y, A, B, X] & R[Z, Y, A, B, X])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any #any,\n"
    "  X: ((Flip ref & FlipI ref) | U8 val)]\n"
    "  is (R[Z, Y, A, B, X] & L[Z, Y, A, B, X])\n";
  DO(test_compile(cov_distinct.c_str(), "verify"));

  TearDown();
  SetUp();
  const char* many_covered =
    "class C\n"
    "trait L[Z: C #read, P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: Z and B <: U8\n"
    "  fun k(): U8 iftype A <: Z and B <: U16\n"
    "  fun k(): U8 iftype A <: Z and B <: U32\n"
    "  fun k(): U8 iftype A <: Z and B <: U64\n"
    "  fun k(): U8 iftype A <: Z and B <: U128\n"
    "  fun k(): U8 iftype A <: Z and B <: I8\n"
    "  fun k(): U8 iftype A <: Z and B <: I16\n"
    "  fun k(): U8 iftype A <: Z and B <: I32\n"
    "  fun k(): U8 iftype A <: Z and B <: I64\n"
    "trait R[Z: C #read, P: C #read, A: Any #any, B: Any val]\n"
    "  fun k(): U8\n"
    "  fun k(): U8 iftype A <: P\n"
    "  fun k(): U8 iftype A <: Z and B <: U8\n"
    "  fun k(): U8 iftype A <: Z and B <: String\n"
    "trait F[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (L[Z, Y, A, B] & R[Z, Y, A, B])\n"
    "trait G[Z: C #read, Y: Z, A: Any #any, B: Any val]\n"
    "  is (R[Z, Y, A, B] & L[Z, Y, A, B])\n";
  DO(test_compile(many_covered, "verify"));

  for(const char* type : {"F", "G"})
  {
    ast_t* group = ast_get(lookup_type(type), stringtab(opt.strtab, "k"));
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);
    ASSERT_EQ(ast_childcount(group), 2u);
  }
}

// Regression tests for ponylang/ponyc#9430: subtyping with specializations
// covered under shared type arguments from two traits is independent of `is`
// order in both Scenario A (different relative positions) and Scenario B
// (distinct overlapping covered specializations).
TEST_F(ProvidedSpecializationsTest,
  CoveredSharedSpecsFromTwoTraitsSubtypingOrderIndependent)
{
  const char* scenario_a =
    "class C\n"
    "interface Empty\n"
    "trait L[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): String iftype A <: Q\n"
    "  fun f(): U8 iftype A <: Empty box\n"
    "trait R[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Empty box\n"
    "  fun f(): String iftype A <: Q\n"
    "interface I[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: Y\n"
    "  fun f(): U8 iftype A <: Empty box\n"
    "trait T1[Z: C #read, Y: Z, A: Any #any] is (L[Y, Z, A] & R[Y, Z, A])\n"
    "trait T2[Z: C #read, Y: Z, A: Any #any] is (R[Y, Z, A] & L[Y, Z, A])\n"
    "primitive Use\n"
    "  fun test1[Z: C #read, Y: Z, A: Any #any](k: T1[Z, Y, A]):\n"
    "    I[Z, Y, A] => k\n"
    "  fun test2[Z: C #read, Y: Z, A: Any #any](k: T2[Z, Y, A]):\n"
    "    I[Z, Y, A] => k\n";
  DO(test_compile(scenario_a, "verify"));

  TearDown();
  SetUp();
  const char* scenario_a_union =
    "class C\n"
    "interface Empty\n"
    "trait L[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): (U8 | String) iftype A <: Q\n"
    "  fun f(): U8 iftype A <: Empty box\n"
    "trait R[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Empty box\n"
    "  fun f(): (U8 | String) iftype A <: Q\n"
    "interface I[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: Y\n"
    "  fun f(): U8 iftype A <: Empty box\n"
    "trait T1[Z: C #read, Y: Z, A: Any #any] is (L[Y, Z, A] & R[Y, Z, A])\n"
    "trait T2[Z: C #read, Y: Z, A: Any #any] is (R[Y, Z, A] & L[Y, Z, A])\n"
    "primitive Use\n"
    "  fun test1[Z: C #read, Y: Z, A: Any #any](k: T1[Z, Y, A]):\n"
    "    I[Z, Y, A] => k\n"
    "  fun test2[Z: C #read, Y: Z, A: Any #any](k: T2[Z, Y, A]):\n"
    "    I[Z, Y, A] => k\n";
  DO(test_compile(scenario_a_union, "verify"));

  TearDown();
  SetUp();
  const char* scenario_b_valid =
    "class C\n"
    "trait L[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q\n"
    "trait R[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): String iftype A <: (Q & Any #any)\n"
    "interface I[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q\n"
    "trait T1[Z: C #read, Y: Z, A: Any #any] is (L[Y, Z, A] & R[Y, Z, A])\n"
    "trait T2[Z: C #read, Y: Z, A: Any #any] is (R[Y, Z, A] & L[Y, Z, A])\n"
    "primitive Use\n"
    "  fun test1[Z: C #read, Y: Z, A: Any #any](k: T1[Z, Y, A]):\n"
    "    I[Y, Z, A] => k\n"
    "  fun test2[Z: C #read, Y: Z, A: Any #any](k: T2[Z, Y, A]):\n"
    "    I[Y, Z, A] => k\n";
  DO(test_compile(scenario_b_valid, "verify"));

  TearDown();
  SetUp();
  const char* scenario_b_union =
    "class C\n"
    "trait L[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q\n"
    "trait R[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): (U8 | String) iftype A <: (Q & Any #any)\n"
    "interface I[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q\n"
    "trait T1[Z: C #read, Y: Z, A: Any #any] is (L[Y, Z, A] & R[Y, Z, A])\n"
    "trait T2[Z: C #read, Y: Z, A: Any #any] is (R[Y, Z, A] & L[Y, Z, A])\n"
    "primitive Use\n"
    "  fun test1[Z: C #read, Y: Z, A: Any #any](k: T1[Z, Y, A]):\n"
    "    I[Y, Z, A] => k\n"
    "  fun test2[Z: C #read, Y: Z, A: Any #any](k: T2[Z, Y, A]):\n"
    "    I[Y, Z, A] => k\n";
  DO(test_compile(scenario_b_union, "verify"));

  // Exact Scenario B from #9430: both test1 and test2 pass PASS_EXPR
  // symmetrically; PASS_VERIFY reports only I's local declaration-level
  // shadowing (not T1 or T2).
  TearDown();
  SetUp();
  const char* scenario_b_exact =
    "class C\n"
    "trait L[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q\n"
    "trait R[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): String iftype A <: (Q & Any #any)\n"
    "interface I[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: Y\n"
    "  fun f(): U8 iftype A <: Z\n"
    "trait T1[Z: C #read, Y: Z, A: Any #any] is (L[Y, Z, A] & R[Y, Z, A])\n"
    "trait T2[Z: C #read, Y: Z, A: Any #any] is (R[Y, Z, A] & L[Y, Z, A])\n"
    "primitive Use\n"
    "  fun test1[Z: C #read, Y: Z, A: Any #any](k: T1[Z, Y, A]):\n"
    "    I[Z, Y, A] => k\n"
    "  fun test2[Z: C #read, Y: Z, A: Any #any](k: T2[Z, Y, A]):\n"
    "    I[Z, Y, A] => k\n";
  DO(test_compile(scenario_b_exact, "expr"));
  const char* shadow_errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(scenario_b_exact, "verify", shadow_errs));
}

TEST_F(ProvidedSpecializationsTest,
  CoveredTrueFallbackIdentitySubAndBodylessCutoff)
{
  // Covered IFTYPE_TRUE fallback P <: Q => 2 does not replace K's unguarded
  // default, so K's effective default stays (U8 | String) for both `this`
  // inside K and an external K[Z, Y, A]. K fits I because the type arguments of
  // Z and Y are the same.
  const char* identity =
    "class C\n"
    "interface Empty\n"
    "trait T[P, Q, A]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): String iftype A <: U16 => \"\"\n"
    "  fun box f(): U8 iftype Q <: P => 1\n"
    "  fun box f(): U8 iftype P <: Q => 2\n"
    "interface I[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): String iftype A <: U16\n"
    "  fun box f(): U8 iftype A <: Empty box\n"
    "class K[Z: C #read, Y: Z, A: Any #any] is T[Y, Z, A]\n"
    "  fun box as_i(): I[Z, Y, A] box => this\n";
  DO(test_compile(identity, "expr"));

  TearDown();
  SetUp();
  const char* reified =
    "class C\n"
    "interface Empty\n"
    "trait T[P, Q, A]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): String iftype A <: U16 => \"\"\n"
    "  fun box f(): U8 iftype Q <: P => 1\n"
    "  fun box f(): U8 iftype P <: Q => 2\n"
    "interface I[Z: C #read, Y: Z, A: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): String iftype A <: U16\n"
    "  fun box f(): U8 iftype A <: Empty box\n"
    "class K[Z: C #read, Y: Z, A: Any #any] is T[Y, Z, A]\n"
    "primitive Use\n"
    "  fun up[Z: C #read, Y: Z, A: Any #any](k: K[Z, Y, A] box)\n"
    "    : I[Z, Y, A] box\n"
    "  =>\n"
    "    k\n";
  DO(test_compile(reified, "expr"));

  // A dropped bodyless covered IFTYPE_TRUE specialization (P <: Q) still cuts
  // off later specializations, so B <: I2[Q] val is never evaluated.
  TearDown();
  SetUp();
  const char* bodyless_cutoff =
    "class C\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[P: Any #any, Q: Any #any, B: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Q <: P => 1\n"
    "  fun f(): U8 iftype P <: Q\n"
    "  fun f(): U8 iftype B <: I2[Q] val => 2\n"
    "class K[Z: C #read, Y: Z] is T[Y, Z, I1[Z] val]\n";
  DO(test_compile(bodyless_cutoff, "verify"));
}

TEST_F(ProvidedSpecializationsTest,
  CoveredTrueFallbackMultiLevelSubtraitAndVerify)
{
  // Re-inheriting an ambiguous covered IFTYPE_TRUE fallback keeps the trailing
  // fallback (not an orphaned AST_FLAG_OVERRIDDEN_DEFAULT) and reaches cleanly.
  // Z and W have the same type argument because of X. The guard that names only
  // Z and W is undecided, and it covers the last one, which names X.
  const char* ambiguous_reinherit_reach =
    "class C\n"
    "trait Base1[P: Any #any, Q: Any #any, Z: C #read, W: C #read]\n"
    "  fun box f[A: Any #any, X: (Z & W)](): (U8 | String)\n"
    "  fun box f[A: Any #any, X: (Z & W)](): String\n"
    "    iftype A <: U16 => \"\"\n"
    "  fun box f[A: Any #any, X: (Z & W)](): U8\n"
    "    iftype Z <: W and P <: U32 => 1\n"
    "  fun box f[A: Any #any, X: (Z & W)](): U8\n"
    "    iftype X <: Z and Q <: U32 => 2\n"
    "trait Base2[P: Any #any, Q: Any #any, Z: C #read, W: C #read]\n"
    "  fun box f[A: Any #any, X: (Z & W)](): (U8 | String)\n"
    "  fun box f[A: Any #any, X: (Z & W)](): String\n"
    "    iftype A <: U16 => \"\"\n"
    "  fun box f[A: Any #any, X: (Z & W)](): U8\n"
    "    iftype Z <: W and P <: U32 => 1\n"
    "  fun box f[A: Any #any, X: (Z & W)](): U8\n"
    "    iftype X <: Z and Q <: U32 => 3\n"
    "trait T1[Z: C #read, W: C #read] is Base1[U32, U32, Z, W]\n"
    "trait T2[Z: C #read, W: C #read] is Base2[U32, U32, Z, W]\n"
    "trait Mid[Z: C #read, W: C #read] is (T1[Z, W] & T2[Z, W])\n"
    "trait Sub[Z: C #read, W: C #read] is Mid[Z, W]\n"
    "trait AnyF\n"
    "  fun box f[A: Any #any, X: Any #any](): (U8 | String) => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(None)\n"
    "  fun run(x: Any box) =>\n"
    "    match x\n"
    "    | let m: (AnyF box & Sub[C ref, C ref] box) =>\n"
    "      m.f[U8, C ref]()\n"
    "    end\n";
  DO(test_compile(ambiguous_reinherit_reach, "verify"));

  // Mid merges two bodied covered IFTYPE_TRUE fallbacks into an ambiguous
  // trailing fallback. Sub drops that bodyless covered fallback and clears
  // AST_FLAG_OVERRIDDEN_DEFAULT on child 0, so both compile through verify
  // and reach without an orphaned overridden default.
  ast_t* mid = lookup_type("Mid");
  ASSERT_NE((void*)NULL, mid);
  ast_t* mid_group = ast_get(mid, stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, mid_group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(mid_group));
  ASSERT_EQ(4u, ast_childcount(mid_group));
  ASSERT_TRUE(ast_checkflag(ast_child(mid_group), AST_FLAG_OVERRIDDEN_DEFAULT));
  ast_t* mid_last = ast_childlast(mid_group);
  ASSERT_TRUE(ast_checkflag(mid_last, AST_FLAG_COVERED_SHARED));
  ASSERT_TRUE(ast_checkflag(mid_last, AST_FLAG_AMBIGUOUS));

  ast_t* sub = lookup_type("Sub");
  ASSERT_NE((void*)NULL, sub);
  ast_t* sub_group = ast_get(sub, stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, sub_group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(sub_group));
  ASSERT_EQ(3u, ast_childcount(sub_group));
  ASSERT_FALSE(ast_checkflag(ast_child(sub_group),
    AST_FLAG_OVERRIDDEN_DEFAULT));

  TearDown();
  SetUp();
  DO(test_compile(ambiguous_reinherit_reach, "reach"));

  // A genuinely bodyless IFTYPE_TRUE fallback from an intermediate trait drops
  // when narrowed into a covered specialization, clearing
  // AST_FLAG_OVERRIDDEN_DEFAULT so the concrete class must implement f.
  TearDown();
  SetUp();
  const char* bodyless_subtrait_unimpl =
    "class C\n"
    "trait Base[Z: Any #any, W: Any #any, A: Any #any]\n"
    "  fun box f[X: (Z & W)](): (U8 | String)\n"
    "  fun box f[X: (Z & W)](): String iftype A <: U16 => \"\"\n"
    "  fun box f[X: (Z & W)](): U8 iftype Z <: W => 1\n"
    "  fun box f[X: (Z & W)](): U8 iftype X <: Z\n"
    "trait Mid[Z: Any #any, W: Any #any, A: Any #any] is Base[Z, W, A]\n"
    "class K[Z: C #read, W: C #read, A: Any #any] is Mid[Z, W, A]\n";
  const char* unimpl_errs[] = {
    "no body found for method 'f'", NULL};
  DO(test_expected_errors(bodyless_subtrait_unimpl, "verify", unimpl_errs));

  // In K, Z <: Y always holds, so that specialization is the default.
  TearDown();
  SetUp();
  const char* default_from_subtrait =
    "class C\n"
    "trait Base[P: Any #any, Q: Any #any, A: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): String iftype A <: U16 => \"\"\n"
    "  fun box f(): U8 iftype Q <: P => 1\n"
    "  fun box f(): U8 iftype P <: Q\n"
    "trait Mid[Z: Any #any, Y: Z, A: Any #any] is Base[Y, Z, A]\n"
    "class K[Z: C #read, Y: Z, A: Any #any] is Mid[Z, Y, A]\n";
  DO(test_compile(default_from_subtrait, "verify"));

  // An empty subtrait SubT[Z, Y] is T[Y, Z] keeps the unguarded signature
  // (U8 | String) when P <: Q => 2 is covered, matching T[Y, Z] for provides
  // checking and interface subtyping. A value fits I because the type arguments
  // of Z and Y are the same.
  TearDown();
  SetUp();
  const char* empty_subtrait_provides =
    "class C\n"
    "trait T[P: Any #any, Q: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): U8 iftype Q <: P => 1\n"
    "  fun box f(): U8 iftype P <: Q => 2\n"
    "trait SubT[Z: C #read, Y: Z] is T[Y, Z]\n"
    "class K1[Z: C #read, Y: Z] is T[Y, Z]\n"
    "  fun box f(): (U8 | String) => 0\n"
    "  fun box f(): U8 iftype Z <: Y => 1\n"
    "class K2[Z: C #read, Y: Z] is SubT[Z, Y]\n"
    "  fun box f(): (U8 | String) => 0\n"
    "  fun box f(): U8 iftype Z <: Y => 1\n";
  DO(test_compile(empty_subtrait_provides, "verify"));

  TearDown();
  SetUp();
  const char* empty_subtrait_iface =
    "class C\n"
    "trait T[P: Any #any, Q: Any #any]\n"
    "  fun box f(): (U8 | String)\n"
    "  fun box f(): U8 iftype Q <: P => 1\n"
    "  fun box f(): U8 iftype P <: Q => 2\n"
    "trait SubT[Z: C #read, Y: Z] is T[Y, Z]\n"
    "interface I\n"
    "  fun box f(): U8\n"
    "primitive Use\n"
    "  fun up_t[Z: C #read, Y: Z](x: T[Y, Z] box): I box => x\n"
    "  fun up_sub[Z: C #read, Y: Z](x: SubT[Z, Y] box): I box => x\n";
  DO(test_compile(empty_subtrait_iface, "expr"));

  // A local specialization combined with an inherited trailing
  // AST_FLAG_COVERED_SHARED fallback compiles cleanly through verify.
  TearDown();
  SetUp();
  const char* local_spec_with_covered_true =
    "class C\n"
    "trait T[Z: Any #any, W: Any #any, A: Any #any]\n"
    "  fun box f[M: (Z & W)](): (U8 | String)\n"
    "  fun box f[M: (Z & W)](): String iftype A <: U16 => \"\"\n"
    "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 1\n"
    "  fun box f[M: (Z & W)](): U8 iftype M <: Z => 2\n"
    "class KLocal[Z: C #read, W: C #read, A: Any #any] is T[Z, W, A]\n"
    "  fun box f[M: (Z & W)](): U8 iftype A <: U32 => 9\n";
  DO(test_compile(local_spec_with_covered_true, "verify"));

  ast_t* kl = lookup_type("KLocal");
  ASSERT_NE((void*)NULL, kl);
  ast_t* group = ast_get(kl, stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(group));
  ASSERT_EQ(5u, ast_childcount(group));
  ASSERT_TRUE(ast_checkflag(ast_child(group), AST_FLAG_OVERRIDDEN_DEFAULT));
  ASSERT_TRUE(ast_checkflag(ast_childlast(group), AST_FLAG_COVERED_SHARED));

  // When an intermediate trait Mid sets AST_FLAG_OVERRIDDEN_DEFAULT for an
  // uncovered bodyless IFTYPE_TRUE fallback over Base's bodied default,
  // narrowing Mid in Diamond / K2 restores Base's default body symmetrically.
  TearDown();
  SetUp();
  const char* diamond_bodied_base =
    "class C\n"
    "trait Base[Z: Any #any, W: Any #any, A: Any #any]\n"
    "  fun box f[M: (Z & W)](): (U8 | String) => 0\n"
    "  fun box f[M: (Z & W)](): String iftype A <: U16 => \"\"\n"
    "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 1\n"
    "  fun box f[M: (Z & W)](): U8 iftype M <: Z\n"
    "trait Mid[Z: Any #any, W: Any #any, A: Any #any] is Base[Z, W, A]\n"
    "trait Diamond1[Z: C #read, W: C #read, A: Any #any]\n"
    "  is (Mid[Z, W, A] & Base[Z, W, A])\n"
    "trait Diamond2[Z: C #read, W: C #read, A: Any #any]\n"
    "  is (Base[Z, W, A] & Mid[Z, W, A])\n"
    "class K1[Z: C #read, W: C #read, A: Any #any] is Base[Z, W, A]\n"
    "class K2[Z: C #read, W: C #read, A: Any #any] is Mid[Z, W, A]\n"
    "class K3[Z: C #read, W: C #read, A: Any #any] is Diamond1[Z, W, A]\n"
    "class K4[Z: C #read, W: C #read, A: Any #any] is Diamond2[Z, W, A]\n";
  DO(test_compile(diamond_bodied_base, "verify"));

  // Combining a trait whose covered IFTYPE_TRUE fallback is narrower (U8) than
  // child 0 ((U8 | String)) with a trait whose normal default is (U8 | String)
  // merges against child 0 cleanly in both `is` orders.
  TearDown();
  SetUp();
  const char* covered_merge_ok =
    "class C\n"
    "trait T1[Z: Any #any, W: Any #any]\n"
    "  fun box f[M: (Z & W)](): (U8 | String)\n"
    "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 1\n"
    "  fun box f[M: (Z & W)](): U8 iftype M <: Z => 2\n"
    "trait T2[Z: Any #any, W: Any #any]\n"
    "  fun box f[M: (Z & W)](): (U8 | String) => 0\n"
    "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 1\n"
    "class KLR[Z: C #read, W: C #read] is (T1[Z, W] & T2[Z, W])\n"
    "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 3\n"
    "class KRL[Z: C #read, W: C #read] is (T2[Z, W] & T1[Z, W])\n"
    "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 3\n";
  DO(test_compile(covered_merge_ok, "verify"));

  // Combining a trait whose covered fallback is U8 (child 0 (U8 | String))
  // with a trait whose normal default is U8 clashes in PASS_TRAITS in both
  // `is` orders rather than silently merging into the covered fallback.
  for(const char* provides : {"(T1[Z, W] & T2[Z, W])", "(T2[Z, W] & T1[Z, W])"})
  {
    TearDown();
    SetUp();
    std::string covered_merge_clash = std::string(
      "class C\n"
      "trait T1[Z: Any #any, W: Any #any]\n"
      "  fun box f[M: (Z & W)](): (U8 | String)\n"
      "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 1\n"
      "  fun box f[M: (Z & W)](): U8 iftype M <: Z => 2\n"
      "trait T2[Z: Any #any, W: Any #any]\n"
      "  fun box f[M: (Z & W)](): U8 => 0\n"
      "  fun box f[M: (Z & W)](): U8 iftype Z <: W => 1\n"
      "class K[Z: C #read, W: C #read] is ") + provides + "\n";
    SCOPED_TRACE(covered_merge_clash);
    const char* clash_errs[] = {
      "clashing definitions for method 'f' provided, local disambiguation "
      "required",
      NULL};
    DO(test_expected_errors(covered_merge_clash.c_str(), "traits",
      clash_errs));
  }

  // Combining a covered IFTYPE_TRUE fallback with an uncovered bodyless
  // IFTYPE_TRUE fallback produces the same result in both `is` orders.
  for(const char* provides :
    {"(T1[Z, W, D] & T2[Z, W, D])", "(T2[Z, W, D] & T1[Z, W, D])"})
  {
    TearDown();
    SetUp();
    std::string covered_vs_uncovered = std::string(
      "class C\n"
      "trait T1[P: Any #any, Q: Any #any, D: Any #any]\n"
      "  fun f[M: (P & Q)](): (U8 | String)\n"
      "  fun f[M: (P & Q)](): U8 iftype P <: Q => 1\n"
      "  fun f[M: (P & Q)](): String iftype M <: P => \"t1\"\n"
      "trait T2[P: Any #any, Q: Any #any, D: Any #any]\n"
      "  fun f[M: (P & Q)](): (U8 | String)\n"
      "  fun f[M: (P & Q)](): U8 iftype P <: Q => 1\n"
      "  fun f[M: (P & Q)](): String iftype D <: Any #any\n"
      "class K[Z: C #read, W: C #read, D: Any #any] is ") + provides + "\n"
      "  fun f[M: (Z & W)](): U8 iftype Z <: W => 2\n";
    SCOPED_TRACE(covered_vs_uncovered);
    DO(test_expected_errors(covered_vs_uncovered.c_str(), "verify",
      unimpl_errs));
  }
}

TEST_F(TraitsTest, LocalSpecializationShadowsInheritedUnderSharedTypeargs)
{
  const char* src =
    "class C\n"
    "trait T[Z: C #read, A: Any #any, B: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Z and B <: U8 => 2\n"
    "class K[Z: C #read, Y: Z, A: Any #any, B: Any val] is T[Z, A, B]\n"
    "  fun f(): U8 iftype A <: Y => 1\n";

  const char* errs[] = {
    "specialization is unreachable because a previous guard matches all the "
      "same types",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, LocalSpecializationIndeterminateOverInheritedIsAnError)
{
  const char* src =
    "class C\n"
    "interface I1[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I1[Array[X] ref] val\n"
    "interface I2[X: Any #any]\n"
    "  fun box get(): X\n"
    "  fun box next(): I2[Array[X] ref] val\n"
    "trait T[Z: C #read, A: Any #any, B: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: I2[Z] val and B <: U8 => 2\n"
    "class K[Z: C #read, Y: Z, A: Any #any, B: Any val] is T[Z, A, B]\n"
    "  fun f(): U8 iftype A <: I1[Y] val => 1\n";

  const char* errs[] = {
    "cannot decide whether a previous guard shadows this specialization",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, SpecializationWithLiteralAddedToInheritedMethod)
{
  // The unguarded method comes from the trait. A literal in the specialization
  // can use its own parameters and type parameters.
  for(const char* body : {
    "{(w: U8): U8 => w + 1 }(x)",
    "object val\n"
      "      fun m[W: Any val](w: W): Any val =>\n"
      "        object val\n"
      "          let c: W = w\n"
      "        end\n"
      "    end"})
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "trait T1\n"
      "  fun f[A: Any val](x: U8): Any val => None\n"
      "trait T2 is T1\n"
      "  fun f[A: Any val](x: U8): Any val iftype A <: U8 =>\n"
      "    ") + body + "\n"
      "class C is T2\n";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(TraitsTest, OverrideOfSpecializedMethodWithLiteral)
{
  // The override goes back into the class when the inherited specializations are
  // known. What is in its literals must still get every pass.
  for(const char* method : {
    "fun box f(y: U8 = 0): U8 => {(): U8 => try error else 0 end}()",
    "fun box f(y: U8 = 0): U8 =>\n"
    "    object fun g(): U8 => let z: U8 = 0; z end.g()",
    "fun box f(y: U8 = 0): U8 => {(): U8 => while true do None end; 0}()",
    "fun box f(y: U8 =\n"
    "    object let z: U8 = {(): U8 => 0}() fun g(): U8 => z end.g()): U8 => y"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T[A: Any val]\n"
      "  fun box f(y: U8 = 0): U8 => 0\n"
      "  fun box f(y: U8 = 0): U8 iftype A <: U8 => 1\n"
      "class K is T[String]\n"
      "  ") + method;
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, InheritedSpecializationHasItsBodyWhenItsGuardDiffers)
{
  // Each specialization in C has a guard that isn't the same as in T after both
  // are simplified.
  const char* programs[][4] = {
    // A clause follows from the others and a constraint.
    {"[P: Any val]", "[P]", "[X: P]", "P <: U8 and X <: U8"},
    {"[P: Any val]", "[P]", "[X: Any val, Y: X]",
      "X <: P and P <: U8 and Y <: U8"},

    // The guard makes a member of the union in the constraint redundant.
    {"[P: Any val]", "[P]", "[Y: (P | I)]", "P <: D and Y <: I"},

    // The guard changes the capability of a constraint.
    {"[P: Any #any]", "[P]", "[X: P, Y: X]", "P <: U8 and Y <: X"},
    {"[P: E #read]", "[P]", "[X: P, Y: X]", "P <: E ref and Y <: X"},

    // The clauses can't both hold, but the compiler doesn't find that. In C,
    // the left side of the clause for P is an Array[P]. That isn't a bound on
    // P.
    {"[P: Any val]", "[Array[P] val]", "[X: P]",
      "P <: Array[U8] val and X <: Array[String] val"},

    // The clauses can all hold, if X and Y are an E iso. The bound on X! isn't
    // a bound on X, so it isn't one on Y either.
    {"", "", "[X: Any iso, Y: X]", "X! <: E tag and Y <: E iso"},

    // The clauses can't all hold, but the compiler doesn't find that. The type
    // parameter X, which has a bound that names P, is inside a union.
    {"[P: Any val]", "[P]", "[X: Array[P] val, Z: (X | None)]",
      "P <: U8 and Z <: Array[String] val"}
  };

  for(size_t i = 0; i < (sizeof(programs) / sizeof(programs[0])); i++)
  {
    std::string tps = programs[i][0];
    std::string method = std::string("  fun f") + programs[i][2] + "(): U8";
    std::string src =
      "trait val I\n"
      "class val D is I\n"
      "class E\n"

      "trait T" + tps + "\n" +
      method + " => 0\n" +
      method + " iftype " + programs[i][3] + " => 1\n"

      "class C" + tps + " is T" + programs[i][1] + "\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));

    ast_t* f = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
    ASSERT_NE((void*)NULL, f);
    ASSERT_EQ(TK_METHODGROUP, ast_id(f));
    ASSERT_EQ((size_t)2, ast_childcount(f));
    ast_t* spec = ast_childidx(f, 1);
    ASSERT_NE(TK_NONE, ast_id(ast_childidx(spec, 5)));
    ASSERT_EQ(TK_SEQ, ast_id(ast_childidx(spec, 7)));
  }
}

TEST_F(TraitsTest, SpecializationThatNeverHoldsNeedsNoBody)
{
  // The clauses of each guard can't all hold, so C needs no body for that
  // specialization. Comparing the clauses that have the same left side doesn't
  // show it.
  const char* programs[][4] = {
    // X is a P.
    {"[P: Any val]", "[P]", "[X: P]", "P <: U8 and X <: String"},
    {"[P: Any val]", "[P]", "[X: P]", "X <: String and P <: U8"},
    {"[P: Any val]", "[P]", "[X: P]", "P <: U8 and X! <: String"},
    {"[P: Any val]", "[P]", "[X: P]", "(P, X) <: (U8, String)"},
    {"[P: Any val]", "[P]", "[X: Array[P] val]",
      "P <: U8 and X <: Array[String] val"},

    // X's constraint also says something else about X.
    {"[P: Any val]", "[P]", "[X: (P & String val)]", "P <: U8 and X <: P"},
    {"[P: Any val]", "[P]", "[X: (P & String val)]",
      "P <: U8 and X <: String"},

    // X is an M and an N, and no clause names it.
    {"", "", "[M: Any val, N: Any val, X: (M & N)]", "M <: U8 and N <: String"},
    {"[M: Any val, N: Any val, X: (M & N)]", "[M, N, X]", "",
      "M <: U8 and N <: String"},

    // One of the bounds of P names P.
    {"[P: Any val]", "[P]", "[X: Array[P] val]",
      "P <: (U8 & Comparable[P] val) and X <: Array[String] val"},

    // Y is a P through X, which no clause names.
    {"[P: Any val]", "[P]", "[X: P, Y: X]", "P <: U8 and Y <: String"},
    {"[P: Any val]", "[P]", "[X: P, Y: X]", "Y <: String and P <: U8"},
    {"[P: Any val]", "[P]", "[X: P, Y: X, Z: Y]", "Z <: String and P <: U8"},

    // A clause names another type parameter on its right side.
    {"[P: Any val, Q: Any val]", "[P, Q]", "[X: P]",
      "X <: Q and Q <: String and P <: U8"},

    {"[P: Any val]", "[P]", "[X: P, Y: X]", "Y <: U8 and P <: Array[Y] val"},

    // The order of the clauses doesn't matter.
    {"[P: Any val, Q: Any val, S: Any val]", "[P, Q, S]", "[X: P]",
      "X <: String and P <: Q and Q <: S and S <: U8"},
    {"[P: Any val, Q: Any val, S: Any val]", "[P, Q, S]", "[X: P]",
      "S <: U8 and Q <: S and P <: Q and X <: String"},

    // The type arguments show it.
    {"[P: Any val, Q: Any val]", "[P, String]", "[X: P]", "P <: U8 and X <: Q"},

    // X has to be a P and a String.
    {"[P: Any val]", "[P]", "[X: (P & String val)]", "P <: U8"},
    {"", "", "[M: Any val, X: (M & String val)]", "M <: U8 or M <: U16"},
    {"", "", "[M: Any val, X: M, Y: (X & String val)]", "M <: U8"},

    // In C, the left side of the clause for Q is an Array[P].
    {"[P: Any val, Q: Any val]", "[P, Array[P] val]", "[X: P]",
      "P <: U8 and Q <: Array[String] val"},

    // The capabilities have to be the same, and a U8 is never a box.
    {"[P: Any #read, Q: Any #read]", "[P, P]", "[X: P]",
      "P <: U8 and Q <: Any box"},
    {"[P: E #read]", "[P]", "[X: P]", "P <: E box and X <: E val"}
  };

  for(size_t i = 0; i < (sizeof(programs) / sizeof(programs[0])); i++)
  {
    TearDown();
    SetUp();

    std::string tps = programs[i][0];
    std::string method = std::string("  fun f") + programs[i][2] + "(): U8";
    std::string src =
      "interface val Comparable[A: Any val]\n"
      "  fun lt(a: A): Bool\n"
      "class E\n"

      "trait T" + tps + "\n" +
      method + " => 0\n" +
      method + " iftype " + programs[i][3] + "\n"

      "class C" + tps + " is T" + programs[i][1] + "\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, SpecializationThatCanHoldNeedsABody)
{
  const char* programs[][4] = {
    {"[P: Any val]", "[P]", "[X: P]", "P <: I val and X <: D"},
    {"[P: Any val]", "[P]", "[X: P]", "X <: D and P <: I val"},
    {"[P: Any val]", "[P]", "[X: P, Y: X]",
      "Y <: D and P <: I val"},
    {"[P: Any val]", "[P]", "[X: P]", "P <: (U8 | D) and X <: D"},
    {"[P: Any val]", "[P]", "[X: Array[P] val]",
      "P <: I val and X <: Array[D] val"},
    {"[P: Any val]", "[P]", "[X: (P & D val)]", "P <: I val"},
    {"[P: Any val, Q: Any val]", "[P, Array[P] val]", "[X: P]",
      "P <: U8 and Q <: Array[U8] val"},

    // One alternative can hold.
    {"", "", "[M: Any val, X: (M & D val)]",
      "M <: U8 or M <: I val"},
    {"", "", "[M: Any val, X: (M & D val)]",
      "M <: I val or M <: U8"},

    // X and Y can be an E iso. The bound on X! isn't a bound on X, so it isn't
    // one on Y either.
    {"", "", "[X: Any iso, Y: X]", "X! <: E tag and Y <: E iso"},
    {"", "", "[X: Any #any]", "X! <: E box and X <: E trn"}
  };

  for(size_t i = 0; i < (sizeof(programs) / sizeof(programs[0])); i++)
  {
    TearDown();
    SetUp();

    std::string tps = programs[i][0];
    std::string method = std::string("  fun f") + programs[i][2] + "(): U8";
    std::string src =
      "trait val I\n"
      "class val D is I\n"
      "class E\n"

      "trait T" + tps + "\n" +
      method + " => 0\n" +
      method + " iftype " + programs[i][3] + "\n"

      "class C" + tps + " is T" + programs[i][1] + "\n";
    SCOPED_TRACE(src);
    const char* errs[] = {"no body found for method 'f'", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(TraitsTest, SpecializationThatNeverHoldsFromSeveralTraits)
{
  const std::string traits =
    "trait T[P: Any val]\n"
    "  fun f[X: P](): U8 => 0\n"
    "  fun f[X: P](): U8 iftype P <: U8 and X <: String => 1\n"
    "trait U[P: Any val] is T[P]\n"
    "  fun f[X: P](): U8 iftype P <: U8 and X <: String => 2\n";

  // X has to be a String. In N, the guard has no clause that names X, because
  // X <: P always holds.
  const std::string direct =
    "trait T[P: Any val, A: Any val]\n"
    "  fun f[X: (P & String val)](): U8 => 0\n"
    "  fun f[X: (P & String val)](): U8 iftype P <: U8 and X <: P => 1\n"
    "trait N[P: Any val] is T[P, U8]\n"
    "trait S[P: Any val] is T[P, U8]\n"
    "  fun f[X: (P & String val)](): U8 iftype P <: U8\n"
    "trait M[P: Any val] is (T[P, U8] & T[P, U16])\n"
    "  fun f[X: (P & String val)](): U8 => 2\n";

  const std::string programs[] = {
    // Two bodies are no conflict.
    traits + "class C[P: Any val] is (T[P] & U[P])\n",
    traits + "class C[P: Any val] is (U[P] & T[P])\n",
    traits + "trait M[P: Any val] is (T[P] & U[P])\n"
      "class C[P: Any val] is M[P]\n",
    traits + "class C[P: Any val] is (T[P] & U[P])\n"
      "  fun f[X: P](): U8 => 3\n",

    // The same specialization, on two paths.
    direct + "class C[P: Any val] is (T[P, U8] & N[P])\n",
    direct + "class C[P: Any val] is (N[P] & T[P, U8])\n",
    direct + "class C[P: Any val] is (T[P, U8] & S[P])\n",
    direct + "class C[P: Any val] is M[P]\n"};

  for(const std::string& src : programs)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, MatchOnPrimitiveWithTwoBodiesForEqThatNeverRuns)
{
  // Each eq compares identity, so the case for Q takes every Q, and the match
  // needs no else.
  const char* providers[] = {
    "primitive Q[A: Any val, B: A] is (T1[A, B] & T2[A, B])\n",

    "trait val M[A: Any val, B: Any val] is (T1[A, B] & T2[A, B])\n"
    "primitive Q[A: Any val, B: A] is M[A, B]\n"
  };

  for(const char* q : providers)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait val T1[A: Any val, B: Any val]\n"
      "  fun eq(that: Any tag): Bool => this is that\n"
      "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: String =>\n"
      "    this is that\n"
      "trait val T2[A: Any val, B: Any val] is T1[A, B]\n"
      "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: String =>\n"
      "    this is that\n") + q +
      "primitive P\n"
      "  fun f[A: Any val, B: A](x: (Q[A, B] | None)): U8 =>\n"
      "    match x\n"
      "    | Q[A, B] => 1\n"
      "    | None => 2\n"
      "    end\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

// A match on the primitive Q or None in `P.f`, without an else. `types`
// declares Q, and `params` are the type parameters of Q and of `P.f`.
static std::string match_on_primitive(const char* types, const char* params)
{
  std::string args = (strstr(params, "C:") != NULL) ? "Q[A, B, C]" :
    ((strstr(params, "B:") != NULL) ? "Q[A, B]" : "Q[A]");
  return std::string("class Foo\n"
    "class Box[X: Foo #any*]\n"
    "  fun ref get(): (X | None) => None\n"
    "interface GetIso\n"
    "  fun ref get(): (Foo iso^ | None)\n"
    "class val N\n"
    "  fun get(): (Foo iso | None) => None\n"
    "interface val GetFoo\n"
    "  fun get(): (Foo iso^ | None)\n"
    "interface val InheritsGetFoo is GetFoo\n"
    "type BoxIso is Box[Foo iso] ref\n") + types +
    "primitive P\n"
    "  fun f[" + params + "](x: (" + args + " | None)): U8 =>\n"
    "    match x\n"
    "    | " + args + " => 1\n"
    "    | None => 2\n"
    "    end\n";
}

TEST_F(TraitsTest, MatchOnPrimitiveIgnoresEqThatNeverRuns)
{
  // No type arguments of Q satisfy the guard, so every Q equals itself.
  const char* programs[][2] = {
    {"trait val T[A: Any val, B: Any val]\n"
     "  fun eq(that: Any tag): Bool => this is that\n"
     "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: String => false\n"
     "primitive Q[A: Any val, B: A] is T[A, B]\n",
     "A: Any val, B: A"},

    {"primitive Q[A: Any val, B: A]\n"
     "  fun eq(that: Any tag): Bool => this is that\n"
     "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: String => false\n",
     "A: Any val, B: A"},

    {"trait val T1[A: Any val, B: Any val]\n"
     "  fun eq(that: Any tag): Bool => this is that\n"
     "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: String =>\n"
     "    this is that\n"
     "trait val T2[A: Any val, B: Any val] is T1[A, B]\n"
     "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: String => false\n"
     "primitive Q[A: Any val, B: A] is (T2[A, B] & T1[A, B])\n",
     "A: Any val, B: A"},

    {"primitive Q[A: (Foo ref | Foo val)]\n"
     "  fun eq(that: Any tag): Bool => this is that\n"
     "  fun eq(that: Any tag): Bool iftype A <: Foo box => false\n",
     "A: (Foo ref | Foo val)"}
  };

  for(const auto& program : programs)
  {
    TearDown();
    SetUp();
    std::string src = match_on_primitive(program[0], program[1]);
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, MatchOnObjectLiteralIgnoresEqThatNeverRuns)
{
  // An object literal without fields is a primitive.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val, B: A](): U8 =>\n"
    "    let o = object\n"
    "      fun eq(that: Any tag): Bool => this is that\n"
    "      fun eq(that: Any tag): Bool iftype A <: U8 and B <: String =>\n"
    "        false\n"
    "    end\n"
    "    match o\n"
    "    | o => 1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, MatchOnObjectLiteralIgnoresEqThatAnotherCapabilitySelects)
{
  const char* src =
    "class Foo\n"
    "class val N\n"
    "  fun get(): (Foo iso | None) => None\n"
    "interface val GetFoo\n"
    "  fun get(): (Foo iso^ | None)\n"
    "primitive P\n"
    "  fun f[A: Any val, B: A](): U8 =>\n"
    "    let o = object\n"
    "      fun eq(that: Any tag): Bool => this is that\n"
    "      fun eq(that: Any tag): Bool iftype A <: GetFoo and B <: N =>\n"
    "        false\n"
    "    end\n"
    "    match o\n"
    "    | o => 1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(TraitsTest, MatchOnPrimitiveCountsEqThatATypeArgumentCanSelect)
{
  std::string src = match_on_primitive(
    "primitive Q[A: Any val, B: A]\n"
    "  fun eq(that: Any tag): Bool => this is that\n"
    "  fun eq(that: Any tag): Bool iftype A <: U8 and B <: U8 => false\n",
    "A: Any val, B: A");
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(TraitsTest, MatchOnPrimitiveIgnoresEqThatOnlyAnotherCapabilitySelects)
{
  // Only a type argument outside the constraints has the capability that the
  // guard needs, such as an iso^ for iso. An N isn't a GetFoo, because its get
  // gives a Foo iso, and not a Foo iso^.
  const char* programs[][2] = {
    {"A: Foo iso", "A <: Foo iso^"},
    {"A: Foo trn", "A <: Foo trn^"},
    {"A: Foo box", "A <: Foo trn"},
    {"A: Foo tag", "A <: Foo iso"},
    {"A: Foo val, B: Foo tag", "A <: Foo val and B <: Foo iso"},
    {"A: Box[Foo iso] ref", "A <: Box[Foo iso^] ref"},
    {"A: Any ref, B: A",
      "A <: Box[Foo iso] ref and B <: Box[Foo iso^] ref"},
    {"A: Box[Foo iso] ref", "A <: GetIso ref"},
    {"A: BoxIso", "A <: GetIso ref"},
    {"A: (Foo val | Box[Foo iso] ref)", "A <: GetIso ref"},
    {"A: Any val, B: A", "A <: GetFoo and B <: N"},
    {"A: Any val, B: A", "A <: InheritsGetFoo and B <: N"},
    {"A: GetFoo", "A <: N"},
    {"A: Any val, B: A, C: GetFoo", "A <: C and B <: N"}
  };

  for(const auto& program : programs)
  {
    TearDown();
    SetUp();
    std::string q = std::string("primitive Q[") + program[0] + "]\n"
      "  fun eq(that: Any tag): Bool => this is that\n"
      "  fun eq(that: Any tag): Bool iftype " + program[1] + " => false\n";
    std::string src = match_on_primitive(q.c_str(), program[0]);
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, MethodTypeParamBoundedByTraitsWithOtherConstraintsMatch)
{
  // The capability of A differs in the traits' templates. The methods' own
  // constraints are both U8.
  const char* providers[] = {"(T1[U8] & T2[U8])", "(T2[U8] & T1[U8])"};

  for(const char* p : providers)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait val T1[B: Any val]\n"
      "  fun f[A: B](x: A, y: (Array[A] | None) = None): (A | None) =>\n"
      "    let z: A = x\n"
      "    z\n"
      "trait val T2[B: Any #any]\n"
      "  fun f[A: B](x: A, y: (Array[A] | None) = None): (A | None)\n"
      "trait val C is ") + p + "\n"
      "primitive P\n"
      "  fun g(c: C): (U8 | None) => c.f[U8](1)\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, SignaturesWithTypeParamBoundedByTraitsMatch)
{
  // The traits' constraints for B, the type argument for B, and the signature.
  const struct { const char* a; const char* b; const char* arg;
    const char* sig; } cases[] =
  {
    {"Any val", "Any #any", "U8", "f[A: B](x: box->A)"},
    {"Any val", "Any #any", "U8", "f[A: B](x: box->(Id[A] val))"},
    {"Any val", "Any #any", "U8", "f[A: B, D: Array[A] ref]()"},
    {"Any val", "Any #any", "U8", "f[A: B, D: Any #any = A]()"},
    {"Any val", "Any #share", "U8", "f[A: B](x: (A, Array[A]))"},
    {"Any iso", "Any #send", "Foo iso", "f[A: B](x: A)"},
    {"Any ref", "Any #any", "Foo ref", "f[A: B](x: A)"}
  };

  for(const auto& c : cases)
  {
    for(const char* order : {"T1 T2", "T2 T1"})
    {
      TearDown();
      SetUp();
      std::string o = order;
      std::string args = std::string("[") + c.arg + "]";
      std::string src = std::string(
        "class Foo\n"
        "type Id[X: Any #any] is X\n"
        "trait T1[B: ") + c.a + "]\n"
        "  fun " + c.sig + ": U8 => 1\n"
        "trait T2[B: " + c.b + "]\n"
        "  fun " + c.sig + ": U8\n"
        "trait C is (" + o.substr(0, 2) + args + " & " + o.substr(3) + args +
        ")\n";
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(TraitsTest, ConstructorOfTypeParamBoundedByTraitsTypeParam)
{
  // D's constraint names A, whose capability differs in the traits' templates.
  for(const char* p : {"(T1[P] & T2[P])", "(T2[P] & T1[P])"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait val Cr\n"
      "  new val create()\n"
      "primitive P is Cr\n"
      "trait val T1[B: Cr val]\n"
      "  fun f[A: B, D: A](x: (A | None) = None): Cr\n"
      "trait val T2[B: Cr #share]\n"
      "  fun f[A: B, D: A](x: (A | None) = None): Cr\n"
      "trait val M is ") + p + "\n"
      "  fun g(): Cr => f[P, P]()\n"
      "primitive C is M\n"
      "  fun f[A: P, D: A](x: (A | None) = None): Cr => D.create()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C.f[P, P]()\n"
      "    C.g()\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "ir"));
  }
}

TEST_F(TraitsTest, TypeParamWithOtherCapabilityThroughAliasClash)
{
  // Id[A] val and Id[A] box differ only in the change of capability that is
  // recorded for A.
  const char* src =
    "type Id[X: Any #any] is X\n"
    "trait T1\n"
    "  fun f[A: Any #any](x: (box->(Id[A] val) | None) = None): U8 => 1\n"
    "trait T2\n"
    "  fun f[A: Any #any](x: (box->(Id[A] box) | None) = None): U8\n"
    "trait C is (T1 & T2)\n";

  TEST_ERRORS_1(src, "clashing definitions for method 'f' provided");
}

TEST_F(TraitsTest, MethodTypeParamWithOtherEphemeralityClash)
{
  // With #send* or #any*, the `!` and the `^` of A are recorded changes.
  const struct { const char* a; const char* b; } types[] =
  {
    {"A!", "A"},
    {"A", "A!"},
    {"A^", "A"}
  };

  for(const char* cap : {"#send", "#send*", "#any", "#any*"})
  {
    for(const auto& t : types)
    {
      for(const char* sig : {"(): (%A | None)", "(x: %A): None"})
      {
        TearDown();
        SetUp();
        auto fun = [&](const char* type) {
          std::string s = sig;
          return std::string("  fun f[A: Any ") + cap + "]" +
            s.replace(s.find("%A"), 2, type);
        };
        std::string src = "trait T1\n" + fun(t.a) + " => None\n"
          "trait T2\n" + fun(t.b) + "\n"
          "trait C is (T1 & T2)";
        SCOPED_TRACE(src);
        TEST_ERRORS_1(src.c_str(),
          "clashing definitions for method 'f' provided");
      }
    }
  }
}

TEST_F(TraitsTest, TypeParamWithSameCapabilityThroughAliasMatch)
{
  // The two types of x are one type, but a change of capability is recorded in
  // only one of them, or another one in each.
  const char* programs[] = {
    "type Id[X: Any #any] is X\n"
    "trait T[A: Any #read]\n"
    "  fun f(x: (box->A | None) = None): U8 => 1\n"
    "trait M[A: Any val] is T[Id[A] val]\n"
    "class C[Z: Any val] is (T[Z] & M[Z])\n",

    "type Id[X: Any #any] is X\n"
    "trait T1[A: Any val]\n"
    "  fun f(x: (box->(Id[A] val) | None) = None): U8 => 1\n"
    "trait T2[A: Any val]\n"
    "  fun f(x: (box->A | None) = None): U8\n"
    "trait C[Z: Any val] is (T1[Z] & T2[Z])\n",

    "type Id[X: Any #any] is X\n"
    "type H[X: Any #any] is X!\n"
    "trait T1[A: Any #any]\n"
    "  fun f(x: (box->(Id[A] val) | None) = None): U8 => 1\n"
    "trait T2[A: Any #any]\n"
    "  fun f(x: (box->(H[A] val) | None) = None): U8\n"
    "trait C[Z: Any #any] is (T1[Z] & T2[Z])\n",

    "type Id[X: Any #any] is X\n"
    "trait T1[A: Any val]\n"
    "  fun f(x: box->A): box->A => x\n"
    "trait T2[A: Any val]\n"
    "  fun f(x: box->(Id[A] val)): box->(Id[A] val)\n"
    "trait C[A: Any val] is (T1[A] & T2[A])\n"
  };

  for(const char* src : programs)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(src);
    DO(test_compile(src, "verify"));
  }
}

TEST_F(TraitsTest, SpecializationThatNeverHoldsDoesntChangeSubtyping)
{
  // No type satisfies the guard in C, because X would have to be a U8 and a
  // String. The comparison of C[M] with T doesn't find that, so C needs that
  // specialization to be a T.
  const char* programs[] = {
    "interface val T[P: Any val, Q: Any val]\n"
    "  fun f[X: P](): (U8 | String) => 0\n"
    "  fun f[X: P](): U8 iftype P <: U8 and X <: Q => 1\n"
    "class val C[P: Any val] is T[P, String]\n"
    "primitive G\n"
    "  fun g[M: Any val](): T[M, String] => C[M]\n",

    "interface val T[A: Any val, B: Any val]\n"
    "  fun f[X: B](): (U8 | String) => 0\n"
    "  fun f[X: B](): U8 iftype A <: U8 and X <: String => 1\n"
    "class val C[P: Any val] is T[P, P]\n"
    "primitive G\n"
    "  fun g[M: Any val](): T[M, M] => C[M]\n",

    // C's own specialization takes the place of T's last one. In front of the
    // other one, C wouldn't be a T, because the comparison of the two types
    // doesn't find that the guard never holds.
    "interface val T[A: Any val]\n"
    "  fun f[X: A, Y: A](): (U8 | String) => 0\n"
    "  fun f[X: A, Y: A](): String iftype Y <: U8 and X <: U8 => \"s\"\n"
    "  fun f[X: A, Y: A](): U8 iftype X <: U8 and A <: String => 1\n"
    "class val C[P: Any val] is T[P]\n"
    "  fun f[X: P, Y: P](): U8 iftype X <: U8 and P <: String => 3\n"};

  for(const char* src : programs)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(src);
    DO(test_compile(src, "verify"));
  }
}

TEST_F(TraitsTest, GuardWithClausesOnRelatedTypeParamsBoundedTime)
{
  // The bounds of X have a union for each clause, and in C, each of those names
  // the same type parameter. The compiler must not try every combination of
  // their members, because the number of combinations doubles with each clause.
  std::string params = "A0: Any val";
  std::string args = "P";
  std::string clauses;
  std::string types;

  for(int i = 1; i < 30; i++)
  {
    std::string n = std::to_string(i);
    types += "primitive D" + n + "\n";
    params += ", A" + n + ": Any val";
    args += ", P";
    clauses += "X <: (A" + n + " | D" + n + ") and ";
  }

  std::string src = types +
    "trait T[" + params + ", A30: Any val]\n"
    "  fun f[X: (A0 | None)](): U8 => 0\n"
    "  fun f[X: (A0 | None)](): U8 iftype " + clauses + "A30 <: (X | U8) => 1\n"
    "class C[P: Any val] is T[" + args + ", P]\n";
  DO(test_compile(src.c_str(), "verify"));

  // Type arguments lead back to the type parameter that they bound.
  const char* src2 =
    "trait T[P: Any val]\n"
    "  fun f[X: P](): U8 => 0\n"
    "  fun f[X: P](): U8 iftype P <: Array[X] val and P <: Array[P] val => 1\n"
    "class C[P: Any val] is T[P]\n";
  TearDown();
  SetUp();
  DO(test_compile(src2, "verify"));

  // No clause says anything about Z, so its constraint isn't checked. Comparing
  // the two halves would take four times as long for each level.
  std::string p = "P";
  std::string a = "Q";

  for(int i = 0; i < 20; i++)
  {
    p = "Array[" + p + "] val";
    a = "Array[" + a + "] val";
  }

  std::string method = "  fun f[Q: Any val, Z: (" + p + " & " + a + ")](): U8";
  src = "trait T[P: Any val]\n" + method + " => 0\n" + method +
    " iftype P <: Array[Z] val => 1\n"
    "class C[P: Any val] is T[P]\n";
  TearDown();
  SetUp();
  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(TraitsTest, SpecializationWithAConstraintThatNoTypeSatisfies)
{
  // No type satisfies X's constraint, whatever the guard says. So that isn't a
  // reason to say that the guard never holds.
  const char* src =
    "trait T[P: Any val]\n"
    "  fun f[X: (P & U8 & String val), Z: P](): U8 => 0\n"
    "  fun f[X: (P & U8 & String val), Z: P](): U8\n"
    "    iftype P <: U8 and Z <: String\n"
    "class C[P: Any val] is T[P]\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, TwoSetsOfTypeArgumentsForSpecializationThatNeverHolds)
{
  // C and N take T under two sets of type arguments. That isn't an error for a
  // specialization whose guard can't hold. The order of the declarations must
  // not matter.
  const char* t_start =
    "trait val I\n"
    "class val D is I\n"
    "trait T[P: Any val, A: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype ";
  const char* in_c =
    "class C[P: Any val] is (T[P, U8] & T[P, U16])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n";
  const char* in_n =
    "trait N[P: Any val] is (T[P, U8] & T[P, U16])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n"
    "class C[P: Any val] is N[P]\n";
  const char* c_error =
    "C can't take T's method 'f' under two sets of type arguments";
  const char* n_error =
    "C can't take T's method 'f', because N provides it under two sets of type "
    "arguments";

  const struct
  {
    const char* guard;
    bool can_hold;
  } guards[] = {
    {"P <: U8 and X <: String", false},
    {"X <: String and P <: U8", false},
    {"P <: U8 and Y <: String", false},
    {"P <: I and X <: D", true},
    {"X <: D and P <: I", true},
    {"P <: (U8 | String) and X <: String", true},
    {"P <: I and Y <: D", true}
  };

  for(size_t i = 0; i < (sizeof(guards) / sizeof(guards[0])); i++)
  {
    std::string t = std::string(t_start) + guards[i].guard + " => 1\n";

    const struct
    {
      std::string src;
      const char* error;
    } programs[] = {
      {t + in_c, c_error},
      {in_c + t, c_error},
      {t + in_n, n_error},
      {in_n + t, n_error}
    };

    for(size_t j = 0; j < (sizeof(programs) / sizeof(programs[0])); j++)
    {
      TearDown();
      SetUp();
      SCOPED_TRACE(programs[j].src);

      if(guards[i].can_hold)
      {
        const char* errs[] = {programs[j].error, NULL};
        DO(test_expected_errors(programs[j].src.c_str(), "verify", errs));
      } else {
        DO(test_compile(programs[j].src.c_str(), "verify"));
      }
    }
  }
}

TEST_F(TraitsTest, InheritedSpecializationForATupleReplacesTheDefault)
{
  // In C, each type argument for A is a subtype of a tuple of val elements, so
  // the guard always holds.
  const char* src =
    "trait val I\n"
    "class val D is I\n"
    "trait T[P: Any val, Q: Any val]\n"
    "  fun f[X: P, Y: Q, A: (X & Y)](): U8 => 0\n"
    "  fun f[X: P, Y: Q, A: (X & Y)](): U8 iftype A <: Any val => 1\n"
    "class C is T[(D, U8), (I, U8)]\n"
    "primitive Caller\n"
    "  fun apply(c: C): U8 => c.f[(D, U8), (I, U8), (D, U8)]()\n";

  DO(test_compile(src, "verify"));

  ast_t* f = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, f);
  ASSERT_EQ(TK_FUN, ast_id(f));
  ASSERT_EQ(TK_NONE, ast_id(ast_childidx(f, 5)));

  ast_t* result = ast_child(ast_childidx(f, 7));
  ASSERT_EQ(TK_INT, ast_id(result));
  ASSERT_EQ((uint64_t)1, ast_int(result)->low);
}

TEST_F(TraitsTest, InheritedSpecializationWithoutABodyWhenConstraintsRuleItOut)
{
  // In C, the clauses can't both hold, so the specialization needs no body. With
  // A, the constraints alone can't all hold: nothing is both a U8 and an
  // Array[U16] val. That says nothing about the clauses, so it's an error.
  const char* start =
    "trait T[P: Any val, Q: Any val, S: Any val]\n";
  const char* end =
    "class C[S: Any val] is T[U8, Array[U16] val, S]\n";

  std::string rejected = std::string(start) +
    "  fun f[X: P, Y: Q, A: (X & Y)](): U8 => 0\n"
    "  fun f[X: P, Y: Q, A: (X & Y)](): U8\n"
    "    iftype S <: U8 and Q <: Array[S] val\n" + end;
  TEST_ERRORS_1(rejected.c_str(), "no body found for method 'f'");

  TearDown();
  SetUp();

  std::string accepted = std::string(start) +
    "  fun f[X: P, Y: Q](): U8 => 0\n"
    "  fun f[X: P, Y: Q](): U8\n"
    "    iftype S <: U8 and Q <: Array[S] val\n" + end;
  TEST_COMPILE(accepted.c_str());
}

TEST_F(TraitsTest, InheritedGuardThatDiffersWithTwoSetsOfTypeArguments)
{
  // The specialization's guard isn't the same in T as in the types that inherit
  // it, after it is simplified. The type must still get the error about the two
  // sets of type arguments, and no second error about a missing body.
  const char* t =
    "trait T[P: Any val, A: Any val]\n"
    "  fun f[X: P](): U8 => 0\n"
    "  fun f[X: P](): U8 iftype P <: U8 and X <: U8 => 1\n";
  const char* n =
    "trait N[P: Any val, A: Any val, B: Any val] is (T[P, A] & T[P, B])\n"
    "  fun f[X: P](): U8 => 2\n";
  const char* direct =
    "class C[P: Any val, A: Any val, B: Any val] is (T[P, A] & T[P, B])\n";
  const char* own_default =
    "class C[P: Any val, A: Any val, B: Any val] is (T[P, A] & T[P, B])\n"
    "  fun f[X: P](): U8 => 2\n";
  const char* same_sets = "class C[P: Any val] is N[P, U8, U8]\n";
  const char* same_sets_concrete = "class C is N[U8, U8, U8]\n";

  // The guard changes the capability of a constraint.
  const char* cap_t =
    "trait T[P: Any #any, A: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype P <: U8 and Y <: X => 1\n";
  const char* cap_n =
    "trait N[P: Any #any, A: Any val, B: Any val] is (T[P, A] & T[P, B])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n";
  const char* cap_same_sets = "class C[P: Any #any] is N[P, U8, U8]\n";

  // The guard always holds in T[String, String, U8] and T[String, String, U16],
  // which C gets through the traits in between. It's undecided in those traits.
  // With N, the two sets of type arguments meet where the guard is undecided.
  // With M1 and M2, they meet in C, where only C's own body is left.
  const char* twice_t =
    "trait T[P: Any #any, Q: Any #any, A: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype X <: P and Q <: X => 1\n";
  const char* twice_n =
    "trait N[P: Any #any] is (T[P, P, U8] & T[P, P, U16])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n"
    "class C is N[String]\n";
  const char* twice_m =
    "trait M1[P: Any #any] is T[P, P, U8]\n"
    "trait M2[P: Any #any] is T[P, P, U16]\n"
    "class C is (M1[String] & M2[String])\n"
    "  fun f[X: String, Y: X](): U8 => 2\n";

  const char* in_c =
    "C can't take T's method 'f' under two sets of type arguments";
  const char* in_n =
    "C can't take T's method 'f', because N provides it under two sets of type "
    "arguments";

  // The order of the declarations must not matter.
  const struct
  {
    std::string src;
    const char* error;
  } programs[] = {
    {std::string(t) + direct, in_c},
    {std::string(direct) + t, in_c},
    {std::string(t) + own_default, in_c},
    {std::string(own_default) + t, in_c},
    {std::string(t) + n + same_sets, in_n},
    {std::string(same_sets) + n + t, in_n},
    {std::string(t) + n + same_sets_concrete, in_n},
    {std::string(same_sets_concrete) + n + t, in_n},
    {std::string(cap_t) + cap_n + cap_same_sets, in_n},
    {std::string(cap_same_sets) + cap_n + cap_t, in_n},
    {std::string(twice_t) + twice_n, in_n},
    {std::string(twice_n) + twice_t, in_n}
  };

  for(size_t i = 0; i < (sizeof(programs) / sizeof(programs[0])); i++)
  {
    SCOPED_TRACE(programs[i].src);
    TearDown();
    SetUp();
    const char* errs[] = {programs[i].error, NULL};
    DO(test_expected_errors(programs[i].src.c_str(), "verify", errs));
  }

  const std::string decided[] = {
    std::string(twice_t) + twice_m,
    std::string(twice_m) + twice_t
  };

  for(const std::string& src : decided)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }

  // N has the specialization with a body twice, once with a guard for U8 and
  // once with a guard for String. For each guard, another set of type arguments
  // gives a declaration without a body. That conflict is reported, and not that
  // the one for U8 is under two sets of type arguments.
  const char* several_t =
    "trait T[P: Any #any, A: Any val, Z: Any val, W: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype Z <: String and P <: U8 and Y <: X\n"
    "  fun f[X: P, Y: X](): U8 iftype P <: A and Y <: X => 1\n"
    "  fun f[X: P, Y: X](): U8 iftype Z <: U8 and P <: String and Y <: X\n";
  const char* several_n =
    "trait N[P: Any #any, V: Any val, W: Any val] is\n"
    "  (T[P, U8, U8, V] & T[P, U8, U8, W] & T[P, String, String, V])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n";
  const char* several_same_sets = "class C[P: Any #any] is N[P, U8, U8]\n";

  // The same, with a clause that follows from the others, and both
  // specializations with a body are under two sets of type arguments.
  const char* implied_t =
    "trait T[P: Any val, A: Any val, Z: Any val, W: Any val]\n"
    "  fun f[X: P](): U8 => 0\n"
    "  fun f[X: P](): U8 iftype Z <: String and P <: U8 and X <: U8\n"
    "  fun f[X: P](): U8 iftype P <: A and X <: A => 1\n"
    "  fun f[X: P](): U8 iftype Z <: U8 and P <: String and X <: String\n";
  const char* implied_n =
    "trait N[P: Any val, V: Any val, W: Any val] is\n"
    "  (T[P, U8, U8, V] & T[P, U8, U8, W] & T[P, String, String, V] &\n"
    "  T[P, String, String, W])\n"
    "  fun f[X: P](): U8 => 2\n";
  const char* implied_same_sets = "class C[P: Any val] is N[P, U8, U8]\n";

  const std::string conflicts[] = {
    std::string(several_t) + several_n + several_same_sets,
    std::string(several_same_sets) + several_n + several_t,
    std::string(implied_t) + implied_n + implied_same_sets,
    std::string(implied_same_sets) + implied_n + implied_t
  };

  for(const std::string& src : conflicts)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {BODY_AND_NO_BODY("f"), BODY_AND_NO_BODY("f"), NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(TraitsTest, InheritedGuardShowsTheSetOfTypeArgumentsItComesFrom)
{
  // T's second specialization is the one with a body. The type that provides T
  // twice has that specialization twice: with the guard B <: U8 from one set of
  // type arguments, and B <: String from the other. In the third program, those
  // guards also have a clause for P that the clause for B follows from. In the
  // fourth one, P <: U8 and P <: String take the place of the clauses for B,
  // and Y <: X changes the capability of a constraint.
  //
  // In the last two, N's guards aren't the same as C's after they are
  // simplified.
  //
  // For each guard, one set of type arguments gives a body and the other a
  // declaration without one. The error for a guard names the specialization
  // without a body that has that guard under the other set.
  const struct
  {
    const char* src;
    size_t trait;    // The line of T.
    size_t type;     // The line of C.
    size_t guarded;  // The number of lines in a specialization.
  } programs[] = {
    {"trait T[A: Any val, Z: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype Z <: String and B <: U8\n"
    "  fun f[B: Any val](): U8 iftype B <: A => 1\n"
    "  fun f[B: Any val](): U8 iftype Z <: U8 and B <: String\n"

    "class C is (T[U8, U8] & T[String, String])\n"
    "  fun f[B: Any val](): U8 => 2\n", 1, 6, 1},

    {"trait T[A: Any val, Z: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype Z <: String and B <: U8\n"
    "  fun f[B: Any val](): U8 iftype B <: A => 1\n"
    "  fun f[B: Any val](): U8 iftype Z <: U8 and B <: String\n"

    "trait N is (T[U8, U8] & T[String, String])\n"
    "  fun f[B: Any val](): U8 => 2\n"

    "class C is N\n", 1, 8, 1},

    {"trait T[P: Any val, A: Any val, Z: Any val]\n"
    "  fun f[B: P](): U8 => 0\n"
    "  fun f[B: P](): U8 iftype Z <: String and P <: U8 and B <: U8\n"
    "  fun f[B: P](): U8 iftype P <: A and B <: A => 1\n"
    "  fun f[B: P](): U8 iftype Z <: U8 and P <: String and B <: String\n"

    "trait N[P: Any val] is (T[P, U8, U8] & T[P, String, String])\n"
    "  fun f[B: P](): U8 => 2\n"

    "class C[P: Any val] is N[P]\n", 1, 8, 1},

    {"trait T[P: Any #any, A: Any val, Z: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype Z <: String and P <: U8 and Y <: X\n"
    "  fun f[X: P, Y: X](): U8 iftype P <: A and Y <: X => 1\n"
    "  fun f[X: P, Y: X](): U8 iftype Z <: U8 and P <: String and Y <: X\n"

    "trait N[P: Any #any] is (T[P, U8, U8] & T[P, String, String])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n"

    "class C[P: Any #any] is N[P]\n", 1, 8, 1},

    {"trait T[P: Any #any, Q: Any #any, A: Any val, Z: Any val]\n"
    "  fun f[X: P, Y: X, B: Any val](): U8 => 0\n"
    "  fun f[X: P, Y: X, B: Any val](): U8\n"
    "    iftype Z <: String and X <: P and Q <: X and B <: U8\n"
    "  fun f[X: P, Y: X, B: Any val](): U8\n"
    "    iftype X <: P and Q <: X and B <: A => 1\n"
    "  fun f[X: P, Y: X, B: Any val](): U8\n"
    "    iftype Z <: U8 and X <: P and Q <: X and B <: String\n"

    "trait N[P: Any #any] is (T[P, P, U8, U8] & T[P, P, String, String])\n"
    "  fun f[X: P, Y: X, B: Any val](): U8 => 2\n"

    "class C is N[String]\n", 1, 11, 2},

    {"class C is N[String]\n"

    "trait N[P: Any #any] is (T[P, P, U8, U8] & T[P, P, String, String])\n"
    "  fun f[X: P, Y: X, B: Any val](): U8 => 2\n"

    "trait T[P: Any #any, Q: Any #any, A: Any val, Z: Any val]\n"
    "  fun f[X: P, Y: X, B: Any val](): U8 => 0\n"
    "  fun f[X: P, Y: X, B: Any val](): U8\n"
    "    iftype Z <: String and X <: P and Q <: X and B <: U8\n"
    "  fun f[X: P, Y: X, B: Any val](): U8\n"
    "    iftype X <: P and Q <: X and B <: A => 1\n"
    "  fun f[X: P, Y: X, B: Any val](): U8\n"
    "    iftype Z <: U8 and X <: P and Q <: X and B <: String\n", 4, 1, 2}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.src);
    TearDown();
    SetUp();
    const char* errs[] = {BODY_AND_NO_BODY("f"), BODY_AND_NO_BODY("f"), NULL};
    DO(test_expected_errors(program.src, "verify", errs));

    size_t first = program.trait + 2;
    size_t with_body = first + program.guarded;
    size_t last = with_body + program.guarded;

    for(size_t i = 0; i < 2; i++)
    {
      DO(check_error_info(i, program.type, 1, "it has a body here", with_body,
        3));
      DO(check_nth_info(i, 1, "and it has none here", (i == 0) ? first : last,
        3));
    }
  }
}

TEST_F(TraitsTest, MatchOnPrimitiveWithInheritedEqWithoutABody)
{
  // The specialization for B always holds in P, so the unguarded eq can't run.
  // It has no body, so the pattern doesn't cover the type.
  const char* src =
    "trait val T[A: Any val, B: Any val]\n"
    "  fun eq(that: Any box): Bool\n"
    "  fun eq(that: Any box): Bool iftype A <: U8 => false\n"
    "  fun \\noalloc\\ eq(that: Any box): Bool iftype B <: U8 => false\n"

    "primitive P[A: Any val] is T[A, U8]\n"

    "primitive M\n"
    "  fun apply(x: P[U16]): U8 =>\n"
    "    match x\n"
    "    | P[U16] => 1\n"
    "    else\n"
    "      2\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedGuardInTraitThatPassesATypeParameterTwice)
{
  // The guard isn't the same in N as in T after it is simplified. In the first
  // program, N gives T one type parameter twice, and in the second one it gives
  // U8 twice. N takes the signature that was checked in T, so the default
  // argument has a type.
  const char* programs[] = {
    "primitive D\n"
    "  fun apply(): U8 => 1\n"

    "trait T[P: Any val, Q: Any val]\n"
    "  fun f[X: P, Z: (X | Q)](n: U8 = D()): U8 => 0\n"
    "  fun f[X: P, Z: (X | Q)](n: U8 = D()): U8\n"
    "    iftype P <: U8 and Q <: U8 and Z <: U8 => 1\n"

    "trait N[P: Any val] is T[P, P]\n"

    "class C is N[U8]\n",

    "primitive D\n"
    "  fun apply(): U8 => 1\n"

    "trait T[P: Any #any, Q: P, R: Any #any]\n"
    "  fun f[X: P](n: U8 = D()): U8 => 0\n"
    "  fun f[X: P](n: U8 = D()): U8 iftype Q <: X and R <: U8 => 1\n"

    "trait N[P: Any #any] is T[U8, U8, P]\n"

    "class C is N[U8]\n"
  };

  for(const char* src : programs)
  {
    SCOPED_TRACE(src);
    DO(test_compile(src, "verify"));

    ast_t* f = ast_get(lookup_type("N"), stringtab(opt.strtab, "f"));
    ASSERT_NE((void*)NULL, f);
    ASSERT_EQ(TK_METHODGROUP, ast_id(f));
    ASSERT_EQ((size_t)2, ast_childcount(f));

    for(ast_t* m = ast_child(f); m != NULL; m = ast_sibling(m))
    {
      ast_t* param = ast_child(ast_childidx(m, 3));
      ASSERT_NE((void*)NULL, ast_type(ast_childidx(param, 2)));
    }
  }
}

TEST_F(TraitsTest, InheritedGuardInTraitThatCantBeDecided)
{
  // M can't decide whether X is a subtype of W2[U8]. That's an error in a
  // trait, as in a class. A clause that relates the type parameters of the
  // method doesn't change that. On its own, that clause is no problem.
  const char* types =
    "interface val W2[A: Any val]\n"
    "  fun w(): W2[Bx[A]]\n"

    "class val Bx[A: Any val]\n"

    "trait T[P: Any val, Q: Any val, R: Any #any, S: R]\n"
    "  fun f[X: P, Y: R](): U32 => 0\n"
    "  fun f[X: P, Y: R](): U32 iftype ";
  const char* m =
    " => 1\n"

    "trait M[A: Any val] is T[W2[A], W2[A], U8, U8]\n";
  const char* k =
    " => 1\n"

    "class K[A: Any val] is T[W2[A], W2[A], U8, U8]\n";
  const char* undecided[] = {
    "X <: W2[U8] and P <: Q",
    "X <: W2[U8] and P <: Q and S <: Y"
  };

  for(const char* type : {m, k})
  {
    for(const char* guard : undecided)
    {
      std::string src = std::string(types) + guard + type;
      SCOPED_TRACE(src);
      const char* errs[] = {
        "cannot decide iftype specialization guard for inherited method 'f'",
        NULL};
      TearDown();
      SetUp();
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }

    std::string src = std::string(types) + "S <: Y" + type;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }

  // With A for P, the type argument for A decides whether the guard holds. So M
  // and K can keep it.
  const char* a_for_p[] = {
    "trait M[A: Any val] is T[A, W2[A], U8, U8]\n",
    "class K[A: Any val] is T[A, W2[A], U8, U8]\n"
  };

  for(const char* type : a_for_p)
  {
    for(const char* guard : undecided)
    {
      std::string src = std::string(types) + guard + " => 1\n" + type;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(TraitsTest, InheritedMethodWithTwoBodiesAndAnAbstractFirstTrait)
{
  // One and Two both have a body for the second guard, and the first guard
  // covers it in K, so those bodies don't conflict. NoBody is first in the list
  // and is abstract for every guard. So K needs its own f, but only for the
  // unguarded method and the first guard.
  const char* src =
    "class E\n"

    "trait NoBody[A: Any #any, P: Any #any, Q: Any #any]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q\n"

    "trait One[A: Any #any, P: Any #any, Q: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: P => 2\n"
    "  fun f(): U8 iftype A <: Q => 1\n"

    "trait Two[A: Any #any, P: Any #any, Q: Any #any]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): U8 iftype A <: Q => 5\n"

    "class K[Z: E #read, Y: Z, A: Any #any] is\n"
    "  (NoBody[A, Y, Z] & One[A, Y, Z] & Two[A, Y, Z])\n";

  const char* errs[] = {BODY_AND_NO_BODY("f"), BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedGuardsOfRelatedTypeParametersFromTwoTraits)
{
  // In the first program, the guards relate A to two type parameters of K that
  // are related to each other. In the second one, K gives one type parameter
  // twice. In each, T has a body for the first guard and U is abstract. Both
  // traits have a body for the second guard. The first guard covers it, so
  // those bodies don't conflict. Both programs must get the same errors, for
  // the unguarded f and the first guard.
  const char* two_traits =
    "class E\n"

    "trait T[A: Any #any, P: Any #any, Q: Any #any, B: Any val]\n"
    "  fun f[X: B](): U8 => 0\n"
    "  fun f[X: B](): U8 iftype A <: P => 2\n"
    "  fun f[X: B](): U8 iftype A <: Q and B <: U8 and X <: U8 => 1\n"

    "trait U[A: Any #any, P: Any #any, Q: Any #any, B: Any val]\n"
    "  fun f[X: B](): U8\n"
    "  fun f[X: B](): U8 iftype A <: P\n"
    "  fun f[X: B](): U8 iftype A <: Q and B <: U8 and X <: U8 => 5\n";
  const char* related =
    "class K[Z: E #read, Y: Z, A: Any #any, B: Any val] is\n"
    "  (T[A, Y, Z, B] & U[A, Y, Z, B])\n";
  const char* same =
    "class K[Z: E #read, A: Any #any, B: Any val] is\n"
    "  (T[A, Z, Z, B] & U[A, Z, Z, B])\n";

  for(const char* k : {related, same})
  {
    std::string src = std::string(two_traits) + k;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {BODY_AND_NO_BODY("f"), BODY_AND_NO_BODY("f"), NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(TraitsTest, InheritedGuardThatIsCoveredThroughATraitBetween)
{
  // The first specialization covers the second one in K, so the two bodies of
  // the second one don't conflict. For the unguarded f and the first
  // specialization, P2 has the body and P3 is abstract, so those do.
  const char* src =
    "class C\n"

    "trait P2[P, Q, A]\n"
    "  fun f(x: U32 = 5): U8 => 0\n"
    "  fun f(x: U32 = 5): U8 iftype A <: P => 1\n"
    "  fun f(x: U32 = 5): U8 iftype A <: Q => 2\n"

    "trait P3[P, Q, A]\n"
    "  fun f(x: U32 = 5): U8\n"
    "  fun f(x: U32 = 5): U8 iftype A <: P\n"
    "  fun f(x: U32 = 5): U8 iftype A <: Q => 12\n"

    "trait PP[P, Q, A] is (P2[P, Q, A] & P3[P, Q, A])\n"

    "class K[Z: C #read, Y: Z, A] is PP[Y, Z, A]\n";

  const char* errs[] = {BODY_AND_NO_BODY("f"), BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, DefaultArgumentOfMethodWithTwoBodiesThroughATraitBetween)
{
  // P2 and P3 both have a body for each guard, so PP and D have no body for
  // either guard. A call through D still finds the default argument.
  const char* src =
    "class C\n"

    "trait P2[P, Q]\n"
    "  fun f(x: Any val = U32(5)): U8 => 0\n"
    "  fun f(x: Any val = U32(5)): U8 iftype Q <: P => 1\n"
    "  fun f(x: Any val = U32(5)): U8 iftype P <: Q => 2\n"

    "trait P3[P, Q]\n"
    "  fun f(x: Any val = U32(5)): U8\n"
    "  fun f(x: Any val = U32(5)): U8 iftype Q <: P => 11\n"
    "  fun f(x: Any val = U32(5)): U8 iftype P <: Q => 12\n"

    "trait PP[P, Q] is (P2[P, Q] & P3[P, Q])\n"

    "trait D[Z: C #read, Y: Z] is PP[Y, Z]\n"

    "primitive U\n"
    "  fun g[Z: C #read, Y: Z](d: D[Z, Y]): U8 => d.f()\n"
    "  fun h[Z: C #read, Y: Z](d: D[Z, Y]): U8 => d.f(None)\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedGuardWithAUnionThatHoldsAWiderTypeParameter)
{
  // A guard and a constraint need the exact capability. So where the last guard
  // holds, B, A and Z are all val, and the first guard holds too. It covers the
  // last one, and K needs no body for that. Without B's constraint or either
  // part of the last guard, K would need one.
  const char* src =
    "class C\n"

    "trait T[Z: Any #read, A: Any #read, B: A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype Z <: C val => 1\n"
    "  fun f(): U8 iftype A <: (Z | None) and B <: C val\n"

    "class K[Z: C #read, A: Any #read, B: A] is T[Z, A, B]\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, UnguardedMethodThatCantRunUnderTwoSetsOfTypeArguments)
{
  // In N, the last guard always holds, so the unguarded f can't run. In C, the
  // guard before it always holds too, and the unguarded f still can't run. So
  // it isn't an error that C takes U's unguarded f under two sets of type
  // arguments.
  const char* src =
    "trait T[P: Any #share, Q: Any #share]\n"
    "  fun f[X: P](): (U8 | None) => None\n"
    "  fun f[X: P](): (U8 | None) iftype Q <: X => 1\n"
    "  fun f[X: P](): U8 iftype X <: Any val => 2\n"

    "trait N[P: Any val] is T[P, P]\n"

    "trait U[P: Any #share, Q: Any #share, A: Any val] is T[P, Q]\n"
    "  fun f[X: P](): (U8 | None) => 3\n"

    "class C is (N[U8] & U[U8, U8, U8] & U[U8, U8, U16])\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, TwoSetsOfTypeArgumentsErrorNamesTheTypeThatProvidesThem)
{
  // C gets T's f from G[U16], which takes it from T[U8], and from T[U16].
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 1\n"

    "trait G[A: Any val] is T[U8]\n"
    "  fun f(): U8 iftype A <: U8\n"

    "class C is (G[U16] & T[U16])\n";

  const char* errs[] = {
    "C can't take T's method 'f' under two sets of type arguments, T[U8 val] "
    "and T[U16 val]",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));

  // H[U8] has its own f, so C doesn't take T's f through it. That f has no
  // body, which conflicts with T's.
  const char* own_src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 1\n"

    "trait G[A: Any val] is T[U8]\n"
    "  fun f(): U8 iftype A <: U8\n"

    "trait H[A: Any val] is (G[U8] & T[A])\n"
    "  fun f(): U8 iftype A <: U8\n"

    "class C is (H[U8] & G[U16] & T[U16])\n";

  TearDown();
  SetUp();
  const char* own_errs[] = {BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(own_src, "verify", own_errs));
  DO(check_error_info(0, 7, 1, "it has a body here", 2, 3));
  DO(check_nth_info(0, 1, "and it has none here", 6, 3));
}

TEST_F(TraitsTest, TwoSetsOfTypeArgumentsThroughOneTraitBetween)
{
  // C takes N's f twice, and so T's f under two sets of type arguments.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U32 => iftype A <: U8 then 1 else 2 end\n"

    "trait N[A: Any val] is T[A]\n"

    "class C is (N[U8] & N[U16])\n";

  const char* errs[] = {
    "C can't take T's method 'f' under two sets of type arguments, T[U8 val] "
    "and T[U16 val]",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(TraitsTest, InheritedMethodThroughManyPairsOfTraits)
{
  // Each T gets f from the T before it through two traits, so the number of
  // paths from C to T0 doubles with each T. The compile time must not.
  std::string src =
    "trait T0[A: Any val]\n"
    "  fun f(): U32 => 1\n";

  const int levels = 30;

  for(int i = 1; i <= levels; i++)
  {
    std::string n = std::to_string(i);
    std::string before = "T" + std::to_string(i - 1) + "[A]\n";
    src += "trait A" + n + "[A: Any val] is " + before;
    src += "trait B" + n + "[A: Any val] is " + before;
    src += "trait T" + n + "[A: Any val] is (A" + n + "[A] & B" + n + "[A])\n";
  }

  src += "class C is T" + std::to_string(levels) + "[U8]\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(TraitsTest, MatchOnPrimitiveWithInheritedEqThatIsIdentity)
{
  // The specialization for B always holds in P, but can't take the place of the
  // unguarded eq, because the one for A isn't noalloc. The eq that runs is
  // `this is that` in each match, so the pattern covers the type. For P[U8] in
  // the second trait, that is the specialization for A, not the one for B.
  const char* identity =
    "trait val T[A: Any val, B: Any val]\n"
    "  fun eq(that: Any box): Bool => this is that\n"
    "  fun eq(that: Any box): Bool iftype A <: U8 => false\n"
    "  fun \\noalloc\\ eq(that: Any box): Bool iftype B <: U8 => this is that\n"

    "primitive P[A: Any val] is T[A, U8]\n";
  const char* first_identity =
    "trait val T[A: Any val, B: Any val]\n"
    "  fun eq(that: Any box): Bool => this is that\n"
    "  fun eq(that: Any box): Bool iftype A <: U8 => this is that\n"
    "  fun \\noalloc\\ eq(that: Any box): Bool iftype B <: U8 => false\n"

    "primitive P[A: Any val] is T[A, U8]\n";

  const struct
  {
    const char* traits;
    const char* src;
    const char* error;
  } programs[] = {
    {identity,
     "primitive M\n"
     "  fun apply(x: P[U16]): U8 =>\n"
     "    match x\n"
     "    | P[U16] => 1\n"
     "    end\n",
     NULL},

    {identity,
     "primitive M\n"
     "  fun apply(x: P[U16]) =>\n"
     "    match \\exhaustive\\ x\n"
     "    | P[U16] => None\n"
     "    end\n",
     NULL},

    {identity,
     "primitive M\n"
     "  fun apply(x: P[U16]): U8 =>\n"
     "    match x\n"
     "    | P[U16] => 1\n"
     "    else\n"
     "      2\n"
     "    end\n",
     "match is exhaustive, the else clause is unreachable"},

    {first_identity,
     "primitive M\n"
     "  fun apply(x: P[U8]): U8 =>\n"
     "    match x\n"
     "    | P[U8] => 1\n"
     "    end\n",
     NULL}
  };

  for(const auto& program : programs)
  {
    std::string src = std::string(program.traits) + program.src;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(program.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {program.error, NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(TraitsTest, InheritedGuardThatDiffersThroughATraitBetween)
{
  // T's guard always holds in T[String, String], so a type that provides that
  // directly doesn't get the unguarded f. Through N, C gets both.
  const char* src =
    "trait T[P: Any #any, Q: Any #any]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype X <: P and Q <: X => 1\n"

    "trait N[P: Any #any] is T[P, P]\n"

    "class C is N[String]\n";

  DO(test_compile(src, "verify"));

  // C has T under two sets of type arguments. Only one of them can give the
  // specialization with a body, and the other gives one without a body.
  const char* two_sets =
    "trait T[P: Any #any, Q: Any #any, Z: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype Z <: String and X <: P and Q <: X\n"
    "  fun f[X: P, Y: X](): U8 iftype Z <: U8 and X <: P and Q <: X => 1\n"

    "trait N[P: Any #any] is (T[P, P, U8] & T[P, P, String])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n"

    "class C is N[String]\n";

  const char* errs[] = {BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(two_sets, "verify", errs));
}

TEST_F(TraitsTest, InheritedMethodThatOneOfTwoTraitsBetweenDoesNotGive)
{
  // C gets T's specialization with a body under one set of type arguments. The
  // other trait that C provides also has a specialization from T, but gives C a
  // declaration without a body instead of this one.

  // N1's guard is false for U8.
  const char* false_guard =
    "trait T[P: Any val, W: Any val]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype P <: String => 1\n"

    "trait N1[P: Any val] is (T[P, U8] & T[P, U16])\n"

    "trait N2[P: Any val] is T[P, U8]\n"

    "class C is (N1[U8] & N2[String])\n";

  const char* false_guard_errs[] = {BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(false_guard, "verify", false_guard_errs));
  DO(check_error_info(0, 6, 1, "it has a body here", 3, 3));
  DO(check_nth_info(0, 1, "and it has none here", 2, 3));

  // N1 declares its own specialization with the guard B <: U8. For the guard
  // B <: String, T gives both.
  const char* own_specialization =
    "trait T[A: Any val, Z: Any val, W: Any val]\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype Z <: String and B <: U8\n"
    "  fun f[B: Any val](): U8 iftype B <: A => 1\n"
    "  fun f[B: Any val](): U8 iftype Z <: U8 and B <: String\n"

    "trait N0 is (T[U8, U8, U8] & T[String, String, U8])\n"
    "  fun f[B: Any val](): U8 => 2\n"

    "trait N1 is N0\n"
    "  fun f[B: Any val](): U8 iftype B <: U8\n"

    "trait N2 is (T[U8, U8, U16] & T[String, String, U8])\n"
    "  fun f[B: Any val](): U8 => 2\n"

    "class C is (N1 & N2)\n"
    "  fun f[B: Any val](): U8 => 3\n";

  TearDown();
  SetUp();
  const char* own_errs[] = {BODY_AND_NO_BODY("f"), BODY_AND_NO_BODY("f"), NULL};
  DO(test_expected_errors(own_specialization, "verify", own_errs));
  DO(check_error_info(0, 12, 1, "it has a body here", 4, 3));
  DO(check_nth_info(0, 1, "and it has none here", 9, 3));
  DO(check_error_info(1, 12, 1, "it has a body here", 4, 3));
  DO(check_nth_info(1, 1, "and it has none here", 5, 3));
}

TEST_F(TraitsTest, InheritedSpecializationBesideOneFromTwoSetsOfTypeArguments)
{
  // N has T's specialization under two sets of type arguments, and Base's under
  // one. C has its own instead of T's, so it can take Base's.
  const char* src =
    "trait Base\n"
    "  fun f[B: Any val](): U8 => 0\n"
    "  fun f[B: Any val](): U8 iftype B <: String => 1\n"

    "trait T[W: Any val] is Base\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 4\n"

    "trait N is (T[U8] & T[U16])\n"
    "  fun f[B: Any val](): U8 => 2\n"

    "class C is N\n"
    "  fun f[B: Any val](): U8 iftype B <: U8 => 3\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, InheritedGuardsThatDifferCountedInTwoSetsOfTypeArguments)
{
  // The guards of f and g aren't the same in C as in N after they are
  // simplified. The error for f still counts g.
  const char* src =
    "trait T[P: Any #any, A: Any val]\n"
    "  fun f[X: P, Y: X](): U8 => 0\n"
    "  fun f[X: P, Y: X](): U8 iftype P <: U8 and Y <: X => 1\n"
    "  fun g[X: P, Y: X](): U8 => 0\n"
    "  fun g[X: P, Y: X](): U8 iftype P <: U8 and Y <: X => 1\n"

    "trait N[P: Any #any, A: Any val, B: Any val] is (T[P, A] & T[P, B])\n"
    "  fun f[X: P, Y: X](): U8 => 2\n"
    "  fun g[X: P, Y: X](): U8 => 2\n"

    "class C[P: Any #any] is N[P, U8, U8]\n";

  const char* errs[] = {
    "C can't take T's method 'f', because N provides it under two sets of type "
    "arguments", NULL};
  const char* frame0[] = {
    "T[P #any, A val] comes from here",
    "T[P #any, B val] comes from here",
    "the method is here",
    "C takes 1 more of T's methods this way",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(TraitsTest, IntersectionMembersEachProvideASpecialization)
{
  // A has only the U32 specialization and B only the U64 one. A value of the
  // intersection has both, whichever member comes first.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32 => 1\n"
    "  fun f[X: Any val](x: X): (U8 | None) => None\n"
    "  fun o(): None => None\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64 => 2\n"
    "  fun f[X: Any val](x: X): (U8 | None) => None\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I =>\n"
    "    x\n"
    "  fun b(x: (B & A)): I =>\n"
    "    x\n"
    "  fun c[T: (A & B)](x: T): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, IntersectionMemberProvidesOnlyTheUnguardedMethod)
{
  // A returns what I's method without a guard returns, and B doesn't. B has
  // the specialization, and A doesn't.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None | String)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I =>\n"
    "    x\n"
    "  fun b(x: (B & A)): I =>\n"
    "    x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, IntersectionThatIsNoSubtypeOfAnInterfaceGivesTheReasons)
{
  const char* types =
    "trait G\n"
    "  fun f(): U16 => 0\n"
    "  fun g[X: Any val](x: X): U8 iftype X <: U32 => 0\n"
    "  fun g[X: Any val](x: X): (U8 | None) => None\n"
    "trait H\n"
    "  fun h(): U8 => 0\n";

  struct
  {
    const char* super;
    const char* cap;
    const char* reasons[3];
  } cases[] = {
    // A method that no member has.
    {"interface I\n"
     "  fun h(): U8\n"
     "  fun i(): U8\n",
     "ref",
     {"(G ref & H ref) is not a subtype of I ref^: no element has a method "
      "'i'"}},

    // Each method that fails has its own reason.
    {"interface I\n"
     "  fun f(): U8\n"
     "  fun h(): U8\n"
     "  fun i(): U8\n",
     "ref",
     {"(G ref & H ref) is not a subtype of I ref^: no element has a "
      "compatible method 'f'",
      "(G ref & H ref) is not a subtype of I ref^: no element has a method "
      "'i'"}},

    {"interface I\n"
     "  fun g[X: Any val](x: X): U8 iftype X <: U64\n"
     "  fun g[X: Any val](x: X): (U8 | None)\n"
     "  fun h(): U8\n",
     "ref",
     {"(G ref & H ref) is not a subtype of I ref^: no element is compatible "
      "with an iftype specialization of the supertype's method 'g'"}},

    {"interface I\n"
     "  fun h(): U8\n",
     "box",
     {"(G box & H box) is not a subtype of I ref^: box is not a subcap of "
      "ref^"}},

    {"interface I\n"
     "  fun h(): U8\n",
     "iso",
     {"(G iso & H iso) is not a subtype of I ref^: iso is not a subcap of "
      "ref^"}}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.super);
    TearDown();
    SetUp();

    std::string cap(c.cap);
    std::string src = std::string(types) + c.super +
      "primitive P\n"
      "  fun apply(x: (G " + cap + " & H " + cap + ")) =>\n"
      "    let i: I = x\n";
    std::string last =
      "no element of (G " + cap + " & H " + cap + ") is a subtype of I ref^";

    const char* errs[] = {"right side must be a subtype of left side", NULL};
    const char* frame[5] = {NULL, NULL, NULL, NULL, NULL};
    size_t count = 0;

    while(c.reasons[count] != NULL)
    {
      frame[count] = c.reasons[count];
      count++;
    }

    frame[count] = last.c_str();

    // A consumed `x` fits.
    if(cap == "iso")
      frame[count + 1] = EPHEMERAL_CAP_HINT;

    const char** frames[] = {frame, NULL};
    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }
}

TEST_F(TraitsTest, IntersectionOutsideAnInterfaceConstraintGivesTheCapability)
{
  const char* src =
    "interface I\n"
    "  fun h(): U8\n"
    "trait G\n"
    "trait H\n"
    "  fun h(): U8 => 0\n"
    "class K[A: I ref]\n"
    "primitive P\n"
    "  fun a(k: K[(G box & H box)]) => None\n";

  DO(test_expected_error_with_frame(src, "expr",
    "type argument is outside its constraint",
    "(G box & H box) can be box, and ref doesn't allow that"));
}

TEST_F(TraitsTest, IntersectionWithMixedCapabilitiesGivesNoCapabilityReason)
{
  // S and R are #read here, which is a subcap of box. The check fails because
  // the values of S and R have different capabilities.
  const char* src =
    "interface I\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"
    "trait A\n"
    "  fun f(): U8 => 0\n"
    "trait B\n"
    "  fun f(): U8 => 0\n"
    "trait C\n"
    "  fun g(): U8 => 0\n"
    "trait D\n"
    "  fun g(): U8 => 0\n"
    "primitive P\n"
    "  fun a[S: (A ref | B val), R: (C ref | D val), T: (S & R)](x: T) =>\n"
    "    let i: I box = x\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame[] = {
    "no element of (S #read & R #read) is a subtype of I box^", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(TraitsTest, IntersectionWithoutAProviderForASpecializationRejected)
{
  // No member has a specialization that returns a U8 for a U64.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): None iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I =>\n"
    "    x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (A val^ & B val^) is a subtype of I val"));
}

TEST_F(TraitsTest, IntersectionWithoutAProviderForTheUnguardedMethodRejected)
{
  // The members have both specializations, but neither one's method without a
  // guard returns a U8.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): U8\n"
    "  fun o(): None\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I =>\n"
    "    x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (A val^ & B val^) is a subtype of I val"));
}

TEST_F(TraitsTest, IntersectionMemberWithAnUndecidedSpecialization)
{
  // ponyc can't decide whether Fl's guard holds, because it names I. Q1 and Q2
  // provide the specializations.
  const char* src =
    "interface val I\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U32\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U64\n"
    "  fun f[X: Fl, Y: Any val](y: Y): (U8 | None)\n"
    "trait val Fl\n"
    "  fun f[X: Any val, Y: Any val](y: Y): (U8 | None) iftype X <: I\n"
    "  fun f[X: Any val, Y: Any val](y: Y): (U8 | None)\n"
    "trait val Q1\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U32\n"
    "  fun f[X: Fl, Y: Any val](y: Y): (U8 | None)\n"
    "trait val Q2\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U64\n"
    "  fun f[X: Fl, Y: Any val](y: Y): (U8 | None)\n"
    "primitive P\n"
    "  fun m0(x: (Fl & Q1 & Q2)): I => x\n"
    "  fun m1(x: (Q2 & Q1 & Fl)): I => x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, UndecidedSpecializationIsNoProvider)
{
  // ponyc can't decide whether Fl's guard holds, because it names I. So nothing
  // shows that the intersection has a specialization that returns a U8 for a
  // U64.
  const char* src =
    "interface val I\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U32\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U64\n"
    "  fun f[X: Fl, Y: Any val](y: Y): (U8 | None)\n"
    "trait val Fl\n"
    "  fun f[X: Any val, Y: Any val](y: Y): (U8 | None) iftype X <: I\n"
    "  fun f[X: Any val, Y: Any val](y: Y): (U8 | None)\n"
    "trait val Q1\n"
    "  fun f[X: Fl, Y: Any val](y: Y): U8 iftype Y <: U32\n"
    "  fun f[X: Fl, Y: Any val](y: Y): (U8 | None)\n"
    "primitive P\n"
    "  fun m0(x: (Fl & Q1)): I => x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (Fl val^ & Q1 val^) is a subtype of I val"));
}

TEST_F(TraitsTest, IntersectionMemberWithACheckThatNeverEnds)
{
  // The comparison of Ge[U8] with He[U8] never ends. Cc provides the U32
  // specialization, and Bb the other methods.
  const char* src =
    "interface val Ge[Z: Any val]\n"
    "  fun n(): Ge[Ge[Z]]\n"
    "interface val He[Z: Any val]\n"
    "  fun n(): He[He[Z]]\n"
    "interface val I\n"
    "  fun f[X: Any val](x: X): He[U8] iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (He[U8] | U8 | None)\n"
    "trait val Ee\n"
    "  fun f[X: Any val](x: X): Ge[U8] iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (Ge[U8] | String)\n"
    "trait val Bb\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (He[U8] | U8 | None)\n"
    "trait val Cc\n"
    "  fun f[X: Any val](x: X): He[U8] iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (He[U8] | U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (Ee & Bb & Cc)): I => x\n"
    "  fun b(x: (Cc & Bb & Ee)): I => x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, CheckThatNeverEndsIsNoProvider)
{
  // The comparison of Ge[U8] with He[U8] never ends, so nothing provides the
  // U32 specialization.
  const char* src =
    "interface val Ge[Z: Any val]\n"
    "  fun n(): Ge[Ge[Z]]\n"
    "interface val He[Z: Any val]\n"
    "  fun n(): He[He[Z]]\n"
    "interface val I\n"
    "  fun f[X: Any val](x: X): He[U8] iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (He[U8] | U8 | None)\n"
    "trait val Ee\n"
    "  fun f[X: Any val](x: X): Ge[U8] iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (Ge[U8] | String)\n"
    "trait val Bb\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (He[U8] | U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (Ee & Bb)): I => x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (Ee val^ & Bb val^) is a subtype of I val"));
}

TEST_F(TraitsTest, TypeParameterInIntersectionProvidesASpecialization)
{
  // S provides the U32 specialization, and Bb the U64 one.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Aa\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Bb\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun m0[S: Aa, T: (S & Bb)](x: T): I => x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, TypeParameterInIntersectionProvidesOnlyOneSpecialization)
{
  // S provides the U32 specialization, and nothing provides the U64 one.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Aa\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Nn\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun m0[S: Aa, T: (S & Nn)](x: T): I => x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (S val & Nn val) is a subtype of I val"));
}

TEST_F(TraitsTest, FirstSpecializationWithoutAProviderRejected)
{
  // No member has a specialization that returns a U8 for a U32.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Bo\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val An\n"
    "  fun f[X: Any val](x: X): None iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun m0(x: (An & Bo)): I => x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (An val^ & Bo val^) is a subtype of I val"));
}

TEST_F(TraitsTest, IntersectionProviderNeedsOnlyTheTypesThatReachAMethod)
{
  // Bb doesn't return a (U8 | None) for a U32, but I's second specialization
  // never runs for a U32.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None) iftype X <: (U32 | U64)\n"
    "  fun f[X: Any val](x: X): (U8 | None | String)\n"
    "  fun o(): None\n"
    "trait val Aa\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None | String)\n"
    "  fun o(): None\n"
    "trait val Bb\n"
    "  fun f[X: Any val](x: X): (U8 | None | String) iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None) iftype X <: (U32 | U64)\n"
    "  fun f[X: Any val](x: X): (U8 | None | String)\n"
    "primitive P\n"
    "  fun a(x: (Aa & Bb)): I => x\n"
    "  fun b(x: (Bb & Aa)): I => x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, IntersectionMembersCantShareASpecialization)
{
  // X can be (U32 | U64), and no member returns a U8 for that.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: (U32 | U64)\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Aa\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait val Bb\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun m0(x: (Aa & Bb)): I => x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (Aa val^ & Bb val^) is a subtype of I val"));
}

TEST_F(TraitsTest, IntersectionMembersProvideTheAlternativesOfAGuard)
{
  // A guard with `or` means the same as a specialization for each of its
  // alternatives.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32 or X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I => x\n"
    "  fun b(x: (B & A)): I => x\n";

  DO(test_compile(src, "verify"));
}

TEST_F(TraitsTest, AlternativeOfAGuardIsOnlyForTypesThatFailTheEarlierOnes)
{
  // B returns (U8 | None) for a type that is both a Named and a Hashable. The
  // guard that names Named first leaves those types to A.
  const char* members =
    "interface val Named\n"
    "  fun name(): String\n"
    "interface val Hashable\n"
    "  fun hash(): USize\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: Named\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): (U8 | None) iftype X <: Named\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: Hashable\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I => x\n"
    "interface val I\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n";

  const char* named_first[] =
  {
    "  fun f[X: Any val](x: X): U8 iftype X <: Named or X <: Hashable\n",
    "  fun f[X: Any val](x: X): U8 iftype X <: Named\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: Hashable\n"
  };

  for(const char* methods : named_first)
  {
    TearDown();
    SetUp();
    std::string src = std::string(members) + methods;
    DO(test_compile(src.c_str(), "verify"));
  }

  const char* hashable_first[] =
  {
    "  fun f[X: Any val](x: X): U8 iftype X <: Hashable or X <: Named\n",
    "  fun f[X: Any val](x: X): U8 iftype X <: Hashable\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: Named\n"
  };

  for(const char* methods : hashable_first)
  {
    TearDown();
    SetUp();
    std::string src = std::string(members) + methods;
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(TraitsTest, AlternativeOfAGuardWithoutAProviderRejected)
{
  // No member has a specialization that returns a U8 for a String.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32 or X <: U64 or\n"
    "    X <: String\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): I => x\n";

  DO(test_expected_error_with_frame(src, "verify",
    "function body isn't the result type",
    "no element of (A val^ & B val^) is a subtype of I val"));
}

TEST_F(TraitsTest, UndecidedMemberWithTheWrongShapeIsNoProvider)
{
  // ponyc can't decide whether K1's guard holds. But K1's method has two
  // parameters, and I's has one. So K1 doesn't provide it, whatever the guard
  // does, and the iftype has an answer.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "interface I\n"
    "  fun g[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun g[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "trait K1[Q: Any ref]\n"
    "  fun g[X: Any val](x: X, y: X): U8 iftype Q <: FlipI\n"
    "  fun g[X: Any val](x: X, y: X): (U8 | None)\n"
    "trait K2\n"
    "  fun g[X: Any val](x: X): (U8 | None)\n"
    "  fun o(): None\n"
    "primitive R\n"
    "  fun m[T: Any ref](): String =>\n"
    "    iftype T <: I then \"yes\" else \"no\" end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    R.m[(K1[Flip] & K2)]()\n";

  DO(test_compile(src, "reach"));
}

TEST_F(TraitsTest, MatchFromIntersectionToItsInterfaceIsExhaustive)
{
  // The members provide I between them, so the first case takes every value.
  const char* src =
    "interface val I\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val A\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "trait val B\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: U64\n"
    "  fun f[X: Any val](x: X): (U8 | None)\n"
    "primitive P\n"
    "  fun a(x: (A & B)): U8 =>\n"
    "    match x\n"
    "    | let i: I => 1\n"
    "    else\n"
    "      2\n"
    "    end\n";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}

TEST_F(TraitsTest, NestedIntersectionsProvideInterfacesInBoundedTime)
{
  // Aa<n> and Bb<n> provide Ii<n> between them. The specializations of each one
  // return the types with the next number, and the last ones have a guard that
  // ponyc can't decide. If the check of one interface checks the next one more
  // than once, the time grows exponentially with their number.
  const int count = 9;
  std::string src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "primitive P\n"
    "  fun a(x: (Aa0 & Bb0 & Ii0)): Ii0 => x\n";

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string both = "(Aa" + next + " & Bb" + next + ")";
    src +=
      "interface Ii" + n + "\n"
      "  fun g[X: Any val](x: X): Ii" + next + " iftype X <: U32\n"
      "  fun g[X: Any val](x: X): (Ii" + next + " | None)\n"
      "  fun o" + n + "(): None\n"
      "trait Aa" + n + "\n"
      "  fun g[X: Any val](x: X): " + both + " iftype X <: U32\n"
      "  fun g[X: Any val](x: X): (" + both + " | None)\n"
      "trait Bb" + n + "\n"
      "  fun o" + n + "(): None\n";
  }

  std::string last = std::to_string(count);
  src +=
    "interface Ii" + last + "\n"
    "  fun g[X: Any val](x: X): U8 iftype X <: U32\n"
    "  fun g[X: Any val](x: X): (U8 | None)\n"
    "  fun o" + last + "(): None\n"
    "trait K[Q: Any ref]\n"
    "  fun g[X: Any val](x: X): U8 iftype Q <: FlipI\n"
    "  fun g[X: Any val](x: X): (U8 | None)\n"
    "type Aa" + last + " is K[Flip]\n"
    "trait Bb" + last + "\n"
    "  fun o" + last + "(): None\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(TraitsTest, IntersectionProvidesARecursiveInterfaceInBoundedTime)
{
  // Each member provides one specialization of I, and the results are the
  // intersection and I again. A check of the parts in the wrong order compares
  // the same types again for each part.
  const char* recursive =
    "primitive G0\n"
    "primitive G1\n"
    "primitive G2\n"
    "primitive G3\n"

    "interface val I[T: Any val]\n"
    "  fun f[X: Any val](x: X): I[X] iftype X <: G0\n"
    "  fun f[X: Any val](x: X): I[X] iftype X <: G1\n"
    "  fun f[X: Any val](x: X): I[X] iftype X <: G2\n"
    "  fun f[X: Any val](x: X): I[X] iftype X <: G3\n"
    "  fun f[X: Any val](x: X): (I[X] | None)\n"

    "type All[T: Any val] is (M0[T] & M1[T] & M2[T] & M3[T])\n"

    "trait val M0[T: Any val]\n"
    "  fun f[X: Any val](x: X): All[X] iftype X <: G0\n"
    "  fun f[X: Any val](x: X): (All[X] | None)\n"

    "trait val M1[T: Any val]\n"
    "  fun f[X: Any val](x: X): All[X] iftype X <: G1\n"
    "  fun f[X: Any val](x: X): (All[X] | None)\n"

    "trait val M2[T: Any val]\n"
    "  fun f[X: Any val](x: X): All[X] iftype X <: G2\n"
    "  fun f[X: Any val](x: X): (All[X] | None)\n"

    "trait val M3[T: Any val]\n"
    "  fun f[X: Any val](x: X): All[X] iftype X <: G3\n"
    "  fun f[X: Any val](x: X): (All[X] | None)\n"

    "primitive P\n"
    "  fun a[T: Any val](x: All[T]): I[T] => x\n";

  TEST_COMPILE(recursive);

  TearDown();
  SetUp();

  // The last specialization of I returns U8, which no member does. J makes the
  // type of the result a union, so the results are checked against each side.
  const char* in_union =
    "primitive G0\n"
    "primitive G1\n"
    "primitive G2\n"
    "primitive G3\n"
    "primitive G4\n"

    "interface val J\n"
    "  fun g(): U8\n"

    "interface val I[T: Any val]\n"
    "  fun f[X: Any val](x: X): (I[X] | J) iftype X <: G0\n"
    "  fun f[X: Any val](x: X): (I[X] | J) iftype X <: G1\n"
    "  fun f[X: Any val](x: X): (I[X] | J) iftype X <: G2\n"
    "  fun f[X: Any val](x: X): (I[X] | J) iftype X <: G3\n"
    "  fun f[X: Any val](x: X): U8 iftype X <: G4\n"
    "  fun f[X: Any val](x: X): (I[X] | J | None | U8)\n"

    "trait val M0[T: Any val]\n"
    "  fun f[X: Any val](x: X): (M0[X] & M1[X]) iftype X <: G0\n"
    "  fun f[X: Any val](x: X): (M0[X] & M1[X]) iftype X <: G2\n"
    "  fun f[X: Any val](x: X): ((M0[X] & M1[X]) | None)\n"

    "trait val M1[T: Any val]\n"
    "  fun f[X: Any val](x: X): (M0[X] & M1[X]) iftype X <: G1\n"
    "  fun f[X: Any val](x: X): (M0[X] & M1[X]) iftype X <: G3\n"
    "  fun f[X: Any val](x: X): ((M0[X] & M1[X]) | None)\n"
    "  fun g(): U8\n"

    "primitive P\n"
    "  fun a[T: Any val](x: (M0[T] & M1[T])): (I[T] | J) => x\n";

  TEST_COMPILE(in_union);
}

TEST_F(TraitsTest, UnionsInResultsWithoutAnAnswerCompileInBoundedTime)
{
  // The results of C<n> and Ix<n> lead to the next ones, and the last guard has
  // no answer. A check without an answer isn't in the cache, so checking an
  // element of a union twice would double the time at each step.
  const int count = 24;
  std::string src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "primitive P\n"
    "  fun a(x: C0): (Ix0 | C0) => x\n";

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    src +=
      "interface val Ix" + n + "\n"
      "  fun f(): (Ix" + next + " | None)\n"
      "primitive C" + n + "\n"
      "  fun f(): (C" + next + " | None) => None\n";
  }

  std::string last = std::to_string(count);
  src +=
    "interface val Ix" + last + "\n"
    "  fun g[A: Flip](): U8\n"
    "primitive C" + last + "\n"
    "  fun g[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun g[A: Any ref](): (U8 | String) => \"no\"\n";

  DO(test_compile(src.c_str(), "verify"));
}

TEST_F(TraitsTest, InheritedEphemeralResultThatIsTheSameType)
{
  // A^ is A for a type parameter that can't be an iso or a trn, and so is A!.
  const char* params[] = {"Any box", "Any tag", "Any #read", "Foo iso!",
    "Foo trn!"};

  for(const char* param : params)
  {
    std::string decls[] = {
      std::string("trait T1[A: ") + param + "]\n"
        "  fun f(x: A): (A^, A^)\n"
        "trait T2[A: " + param + "]\n"
        "  fun f(x: A): (A, A) => (x, x)\n"
        "trait C[A: " + param + "] is ",
      std::string("trait T1\n"
        "  fun f[A: ") + param + "](): A! ? => error\n"
        "trait T2\n"
        "  fun f[B: " + param + "](): B ?\n"
        "trait C is "
    };

    for(int i = 0; i < 4; i++)
    {
      TearDown();
      SetUp();
      std::string args = (i < 2) ? "[A]" : "";
      std::string one = "T1" + args;
      std::string two = "T2" + args;
      std::string src = "class Foo\n" + decls[i / 2] + "(" +
        (((i % 2) == 0) ? one : two) + " & " +
        (((i % 2) == 0) ? two : one) + ")\n";
      SCOPED_TRACE(src);
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(TraitsTest, InheritedGuardOnAliasOfStarTypeParam)
{
  // The guard in the trait is on a type parameter that can be an iso^. In the
  // type that inherits it, it can't.
  struct { const char* trait; const char* type; } cases[] = {
    {"trait T1[A: Any #send*]\n"
     "  fun f(): U8 => 0\n"
     "  fun f(): U8 iftype A! <: Foo tag => 1\n",
     "class C[A: Any #send] is T1[A]\n"},
    {"trait T1[A: Any #any*]\n"
     "  fun f(): U8 => 0\n"
     "  fun f(): U8 iftype A! <: Foo tag => 1\n",
     "class C[A: Any #any] is T1[A]\n"},
    {"trait T1[B: Any #send*]\n"
     "  fun f[A: B](): U8 => 0\n"
     "  fun f[A: B](): U8 iftype A! <: Foo tag => 1\n",
     "class C[B: Any #send] is T1[B]\n"},
    {"trait T1[A: Any #any*]\n"
     "  fun f(): U8 => 0\n"
     "  fun f(): U8 iftype A^ <: Foo tag => 1\n",
     "class C[A: Any #any] is T1[A]\n"},
    {"trait T1[A: Any #send*]\n"
     "  fun f(): U8 => 0\n"
     "  fun f(): U8 iftype A! <: Foo tag => 1\n",
     "class C[A: Any iso] is T1[A]\n"}};

  for(auto& c : cases)
  {
    std::string src = std::string("trait Foo\n") + c.trait + c.type;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, InheritedAliasCapabilityMismatchClash)
{
  // Issue #8738: a type alias can override a type parameter's capability while
  // keeping the same underlying type parameter. Inherited signatures that
  // apply different capability or ephemerality changes to the same type
  // parameter must clash in both orders after `is`.
  struct Case
  {
    const char* decls;
    const char* class_head;
    const char* t1;
    const char* t2;
  };

  const Case cases[] = {
    // Return, parameter, and method type parameter alias capability clashes
    // (#8738).
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: box->A): box->(Id[A] val)\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: box->A): box->A => consume x\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: box->(Id[A] ref)) => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: box->(Id[A] val))\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1\n"
      "  fun f[A: Any #any](x: box->A): box->(Id[A] val)\n"
      "trait T2\n"
      "  fun f[B: Any #any](x: box->B): box->B => consume x\n",
      "class C", "T1", "T2"
    },
    // Concrete TK_NOMINAL clashes after reification.
    {
      "type Id[A: Any #any] is A\n"
      "class Foo\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: box->A): box->(Id[A] val)\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: box->A): box->A => consume x\n",
      "class C", "T1[Foo ref]", "T2[Foo ref]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Foo\n"
      "trait T1[A: Any #any]\n"
      "  fun f(): Id[A] iso^ ? => error\n"
      "trait T2[A: Any #any]\n"
      "  fun f(): Id[A] iso ?\n",
      "class C", "T1[Foo iso]", "T2[Foo iso]"
    },
    // Intersection constraints (#8226).
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[A: (Foo iso & Bar #send)]\n"
      "  fun f(x: box->A) => None\n"
      "trait T2[A: (Foo iso & Bar #send)]\n"
      "  fun f(x: box->(Id[A] tag))\n",
      "class C[A: (Foo iso & Bar #send)]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[A: (Foo trn & Bar #any)]\n"
      "  fun f(x: box->A) => None\n"
      "trait T2[A: (Foo trn & Bar #any)]\n"
      "  fun f(x: box->(Id[A] box))\n",
      "class C[A: (Foo trn & Bar #any)]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[A: (Foo #share & Bar tag)]\n"
      "  fun f(x: box->A) => None\n"
      "trait T2[A: (Foo #share & Bar tag)]\n"
      "  fun f(x: box->(Id[A] val))\n",
      "class C[A: (Foo #share & Bar tag)]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[A: (Foo #read & Bar box)]\n"
      "  fun f(x: box->A) => None\n"
      "trait T2[A: (Foo #read & Bar box)]\n"
      "  fun f(x: box->(Id[A] ref))\n",
      "class C[A: (Foo #read & Bar box)]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[B: Any #any]\n"
      "  fun f[A: (B & Bar val)](x: box->(Id[A] ref)) => None\n"
      "trait T2[B: Any #any]\n"
      "  fun f[A: (B & Bar val)](x: box->(Id[A] val))\n",
      "class C", "T1[Foo ref]", "T2[Foo ref]"
    },
    // Type parameter with an intersection inside a union constraint (with and
    // without an alias-applied capability conversion).
    {
      "type Id[Z: Any #any] is Z\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait Baz\n"
      "trait T1[Y: Any #any]\n"
      "  fun f[A: (Y | Baz ref)](x: ref->A): ref->(Id[A] ref)\n"
      "trait T2[Y: Any #any]\n"
      "  fun f[A: (Y | Baz ref)](x: ref->A): ref->A => consume x\n",
      "class C[X: (Foo ref & Bar #read)]", "T1[Id[X] val]", "T2[Id[X] val]"
    },
    {
      "type Id[Z: Any #any] is Z\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait Baz\n"
      "trait T1[X: (Foo ref & Bar #read)]\n"
      "  fun f[A: (X | Baz val)](x: ref->A): ref->(Id[A] val)\n"
      "trait T2[X: (Foo ref & Bar #read)]\n"
      "  fun f[A: (X | Baz val)](x: ref->A): ref->A => consume x\n",
      "class C[X: (Foo ref & Bar #read)]", "T1[X]", "T2[X]"
    },
    // Constraints with iso/trn, aliased chains, and reified ephemeral chains.
    {
      "trait T1\n"
      "  fun f[A: Any #any](): A! ? => error\n"
      "trait T2\n"
      "  fun f[B: Any #any](): B ?\n",
      "class C", "T1", "T2"
    },
    {
      "trait T1[A: Any trn]\n"
      "  fun f(x: A): (A^, A^)\n"
      "trait T2[A: Any trn]\n"
      "  fun f(x: A): (A, A) => (x, x)\n",
      "class C[A: Any trn]", "T1[A]", "T2[A]"
    },
    {
      "trait T1[A: Any iso]\n"
      "  fun f(x: A): (A^, A^)\n"
      "trait T2[A: Any iso]\n"
      "  fun f(x: A): (A, A) => (x, x)\n",
      "class C[A: Any iso]", "T1[A]", "T2[A]"
    },
    {
      "class Foo\n"
      "trait T1[A: Foo iso]\n"
      "  fun f(x: A): (A^, A^)\n"
      "trait T2[A: Foo iso]\n"
      "  fun f(x: A): (A, A) => (x, x)\n",
      "class C[A: Foo iso]", "T1[A]", "T2[A]"
    },
    {
      "class Foo\n"
      "trait T1\n"
      "  fun f[A: Foo iso](): A! ? => error\n"
      "trait T2\n"
      "  fun f[B: Foo iso](): B ?\n",
      "class C", "T1", "T2"
    },
    {
      "class Foo\n"
      "trait T1[A: Foo trn]\n"
      "  fun f(x: A): (A^, A^)\n"
      "trait T2[A: Foo trn]\n"
      "  fun f(x: A): (A, A) => (x, x)\n",
      "class C[A: Foo trn]", "T1[A]", "T2[A]"
    },
    {
      "class Foo\n"
      "trait T1\n"
      "  fun f[A: Foo trn](): A! ? => error\n"
      "trait T2\n"
      "  fun f[B: Foo trn](): B ?\n",
      "class C", "T1", "T2"
    },
    {
      "trait T1[X: Any #send*]\n"
      "  fun f[A: X](): A ? => error\n"
      "trait T2[X: Any #send*]\n"
      "  fun f[A: X](): A^ ?\n",
      "class C[X: Any #send*]", "T1[X]", "T2[X]"
    },
    // Method type parameter guard narrowing must be unwrapped.
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait T1\n"
      "  fun f[A: Any #any](x: ref->A) => None\n"
      "  fun f[A: Any #any](x: ref->A) iftype A^ <: Foo val => None\n"
      "trait T2\n"
      "  fun f[B: Any #any](x: ref->B)\n"
      "  fun f[B: Any #any](x: ref->(Id[B] val)) iftype B^ <: Foo val\n",
      "class C", "T1", "T2"
    },
    // Alias-applied conversion with differing final ephemerality.
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(): Id[A] iso^ ? => error\n"
      "trait T2[A: Any #any]\n"
      "  fun f(): Id[A] iso ?\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: Id[A] iso!) => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: Id[A] iso)\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(): Id[A] trn^ ? => error\n"
      "trait T2[A: Any #any]\n"
      "  fun f(): Id[A] trn ?\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    // Differing ephemerality inside an iso viewpoint.
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: iso->(Id[A] iso)) => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: iso->(Id[A] iso^))\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    // Post-view aliasing.
    {
      "type RefView[X: Any #any*] is ref->X\n"
      "type Aliased[X: Any #any*] is X!\n"
      "trait T1[A: Any #any*]\n"
      "  fun f(x: Aliased[RefView[A]]) => None\n"
      "trait T2[A: Any #any*]\n"
      "  fun f(x: RefView[A])\n",
      "class C[A: Any #any*]", "T1[A]", "T2[A]"
    },
    // Leading alias/consume modifiers combined with conversion.
    {
      "type Id[A: Any #any*] is A\n"
      "type Consumed[A: Any #any*] is A^\n"
      "type Stripped[A: Any #any*] is Consumed[A]!\n"
      "trait T1[B: Any #any*]\n"
      "  fun f[M: B](x: ref->(Id[M] iso!)): ref->(Stripped[M])\n"
      "trait T2[B: Any #any*]\n"
      "  fun f[M: B](x: ref->(Stripped[M])): ref->(Stripped[M]) => consume x\n",
      "class C[B: Any iso]", "T1[B]", "T2[B]"
    },
    {
      "type Id[A: Any #any*] is A\n"
      "type Aliased[A: Any #any*] is A!\n"
      "type DoubleAliased[A: Any #any*] is Aliased[Aliased[A]]\n"
      "trait T1[B: Any #any*]\n"
      "  fun f[M: B](x: ref->(DoubleAliased[M])): ref->(Id[M] iso!)\n"
      "trait T2[B: Any #any*]\n"
      "  fun f[M: B](x: ref->(DoubleAliased[M])):\n"
      "    ref->(DoubleAliased[M]) => x\n",
      "class C[B: Any #send*]", "T1[B]", "T2[B]"
    },
    {
      "type Id[A: Any #any*] is A\n"
      "type Consumed[A: Any #any*] is A^\n"
      "type Stripped[A: Any #any*] is Consumed[A]!\n"
      "trait T1[B: Any #any*]\n"
      "  fun f[M: B](): ref->(Id[M] iso) ?\n"
      "trait T2[B: Any #any*]\n"
      "  fun f[M: B](): ref->(Stripped[M]) ? => error\n",
      "class C[B: Any #send*]", "T1[B]", "T2[B]"
    },
    {
      "type Id[A: Any #any*] is A\n"
      "trait T1[X: Any #any*]\n"
      "  fun f[M: X](x: ref->M): ref->(Id[M] iso^)\n"
      "trait T2[X: Any #any*]\n"
      "  fun f[M: X](x: ref->M): ref->(M^) => consume x\n",
      "class C[B: Any #any*]", "T1[Id[B] iso!]", "T2[Id[B] iso!]"
    },
    // Enclosing type parameter guard narrowings must be unwrapped.
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: ref->A) => None\n"
      "  fun f(x: ref->A) iftype A <: Foo val => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: ref->A)\n"
      "  fun f(x: ref->(Id[A] val)) iftype A <: Foo val\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: ref->A) => None\n"
      "  fun f(x: ref->A) iftype A^ <: Foo val => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: ref->A)\n"
      "  fun f(x: ref->(Id[A] val)) iftype A^ <: Foo val\n",
      "class C[A: Any #any]", "T1[A]", "T2[A]"
    },
  };

  // Redundant explicit capabilities on single-capability declared constraints
  // and resolved concrete modifiers (`iso!` == `tag`, `trn!` == `box`)
  // canonicalize to the same signature and merge cleanly in both orders.
  const Case matching_cases[] = {
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[X: Any iso, A: X!]\n"
      "  fun f(x: ref->(Id[A] tag))\n"
      "trait T2[X: Any iso, A: X!]\n"
      "  fun f(x: ref->A)\n",
      "trait C[X: Any iso, A: X!]", "T1[X, A]", "T2[X, A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[X: Any trn, A: X!]\n"
      "  fun f(x: ref->(Id[A] box))\n"
      "trait T2[X: Any trn, A: X!]\n"
      "  fun f(x: ref->A)\n",
      "trait C[X: Any trn, A: X!]", "T1[X, A]", "T2[X, A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any box]\n"
      "  fun f(x: box->(Id[A] box))\n"
      "trait T2[A: Any box]\n"
      "  fun f(x: box->A)\n",
      "trait C[A: Any box]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any tag]\n"
      "  fun f(x: box->(Id[A] tag))\n"
      "trait T2[A: Any tag]\n"
      "  fun f(x: box->A)\n",
      "trait C[A: Any tag]", "T1[A]", "T2[A]"
    },
    {
      "type Id[X: Any #any*] is X\n"
      "trait T1[Y: Any #any*]\n"
      "  fun f[A: Y](x: ref->(Id[A] tag))\n"
      "trait T2[Y: Any #any*]\n"
      "  fun f[A: Y](x: ref->A!)\n",
      "trait C[X: Any tag]", "T1[X^]", "T2[X^]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: ref->(Id[A] iso!))\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: ref->(Id[A] tag))\n",
      "trait C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: ref->(Id[A] trn!))\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: ref->(Id[A] box))\n",
      "trait C[A: Any #any]", "T1[A]", "T2[A]"
    },
  };

  for(size_t i = 0; i < sizeof(matching_cases) / sizeof(matching_cases[0]); i++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      if((i > 0) || (rev > 0))
      {
        TearDown();
        SetUp();
      }
      std::string src = std::string(matching_cases[i].decls) +
        matching_cases[i].class_head + " is (" +
        (rev ? matching_cases[i].t2 : matching_cases[i].t1) + " & " +
        (rev ? matching_cases[i].t1 : matching_cases[i].t2) + ")\n";
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "verify"));
    }
  }

  TearDown();
  SetUp();

  const char* errs[] = {
    "clashing definitions for method 'f' provided, local disambiguation "
    "required", NULL};

  for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      if((i > 0) || (rev > 0))
      {
        TearDown();
        SetUp();
      }
      std::string src = std::string(cases[i].decls) + cases[i].class_head +
        " is (" + (rev ? cases[i].t2 : cases[i].t1) + " & " +
        (rev ? cases[i].t1 : cases[i].t2) + ")\n";
      SCOPED_TRACE(src);
      DO(test_expected_errors(src.c_str(), "traits", errs));
    }
  }

  // Object literals inside guarded methods copy synthesized guard narrowings
  // onto their type parameters; those narrowings must be unwrapped so guards
  // cannot drop permitted capabilities.
  struct ObjGuardCase
  {
    const char* tparam;
    const char* guard;
  };

  const ObjGuardCase obj_cases[] = {
    {"A: (Foo trn | Foo val)", "A! <: (Foo box | Foo val)"},
    {"A", "A! <: (Foo tag | Foo val) and A <: (Foo iso | Foo val)"},
    {"A", "A^ <: Foo val"},
    {"A: Any #any", "A <: Foo val"},
  };

  for(size_t i = 0; i < sizeof(obj_cases) / sizeof(obj_cases[0]); i++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      TearDown();
      SetUp();
      std::string provides = rev ? "(T2[A] & T1[A])" : "(T1[A] & T2[A])";
      std::string src = std::string(
        "type Id[X] is X\n"
        "class Foo\n"
        "  var n: U8 = 0\n"
        "trait T1[A]\n"
        "  fun f(x: box->A): box->(Id[A] val)\n"
        "trait T2[A]\n"
        "  fun f(x: box->A): box->A => x\n"
        "primitive Maker\n"
        "  fun make[") + obj_cases[i].tparam + "]() => None\n"
        "  fun make[" + obj_cases[i].tparam + "]() iftype " +
        obj_cases[i].guard + " =>\n"
        "    let _ = object is " + provides + " end\n";
      SCOPED_TRACE(src);
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(TraitsTest, InheritedStarTypeParamEphemeralityClash)
{
  // Under #send* and #any*, A!, A^, A, and (A!)! have distinct ephemerality
  // transformations and must clash in both orders after `is`.
  const char* pairs[][2] = {
    {"A!", "A"},
    {"A^", "A"},
    {"A!", "A^"},
    {"Aliased[A]!", "A!"},
  };

  const char* errs[] = {
    "clashing definitions for method 'f' provided, local disambiguation "
    "required", NULL};

  bool first = true;

  for(const char* cap : {"#send*", "#any*"})
  {
    for(size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
    {
      for(int rev = 0; rev < 2; rev++)
      {
        if(!first)
        {
          TearDown();
          SetUp();
        }
        first = false;
        std::string src = std::string(
          "type Aliased[A: Any #any*] is A!\n"
          "trait T1[A: Any ") + cap + "]\n"
          "  fun f(): " + pairs[i][0] + " ? => error\n"
          "trait T2[A: Any " + cap + "]\n"
          "  fun f(): " + pairs[i][1] + " ?\n"
          "class C[A: Any " + cap + "] is (" +
          (rev ? "T2[A] & T1[A]" : "T1[A] & T2[A]") + ")\n";
        SCOPED_TRACE(src);
        DO(test_expected_errors(src.c_str(), "traits", errs));
      }
    }
  }
}

TEST_F(TraitsTest, InheritedGuardCapabilityAndEphemeralityMismatch)
{
  // Guards that differ only in ephemerality or alias-applied capability must
  // stay distinct when matching inherited specializations.
  struct GuardPair
  {
    const char* decls;
    const char* tparams;
    const char* targs;
    const char* g1;
    const char* g2;
    bool non_shadowing;
  };

  const GuardPair pairs[] = {
    {
      "trait Foo\n",
      "[A: Any #any]", "[A]",
      "A <: Foo val", "A^ <: Foo val", true
    },
    {
      "trait Foo\n",
      "[A: Any #any]", "[A]",
      "A! <: Foo val", "A <: Foo val", false
    },
    // Clause 2 is checked under clause 1's narrowing (A <: Any val): A! and A
    // still differ because iftype A <: Any val admits iso^ under subtyping.
    {
      "trait Foo\n",
      "[A: Any #any]", "[A]",
      "A <: Any val and A! <: Foo val", "A <: Any val and A <: Foo val", false
    },
    {
      "trait Foo\n",
      "[A: Any #send*]", "[A]",
      "A! <: Foo iso", "A <: Foo iso", false
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any]\n",
      "[A: Any #any, B: Any #any]", "[A, B]",
      "B <: Box[Id[A] val] ref", "B <: Box[A] ref", true
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any]\n",
      "[A: Any #any, B: Any #any]", "[A, B]",
      "B <: Box[Id[A] ref] ref", "B <: Box[Id[A] val] ref", true
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any*]\n",
      "[A: Any #any, B: Any #any]", "[A, B]",
      "B <: Box[Id[A] iso^] ref", "B <: Box[Id[A] iso] ref", true
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any*]\n",
      "[A: Any #any, B: Any #any]", "[A, B]",
      "B <: Box[iso->(Id[A] iso)] ref",
      "B <: Box[iso->(Id[A] iso^)] ref", true
    },
  };

  const char* spec_errs[] = {
    "provided types have different iftype specializations of method 'f', "
    "local unguarded method and specialization required", NULL};

  bool first = true;

  for(size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      if(!first)
      {
        TearDown();
        SetUp();
      }
      first = false;
      std::string t1 = std::string("T1") + pairs[i].targs;
      std::string t2 = std::string("T2") + pairs[i].targs;
      std::string provides = rev ? (t2 + " & " + t1) : (t1 + " & " + t2);

      std::string err_src = std::string(pairs[i].decls) +
        "trait T1" + pairs[i].tparams + "\n"
        "  fun f(): (U8 | U32) => U8(0)\n"
        "  fun f(): U8 iftype " + pairs[i].g1 + " => 1\n"
        "trait T2" + pairs[i].tparams + "\n"
        "  fun f(): (U8 | U32)\n"
        "  fun f(): U32 iftype " + pairs[i].g2 + "\n"
        "class C" + pairs[i].tparams + " is (" + provides + ")\n";
      SCOPED_TRACE(err_src);
      DO(test_expected_errors(err_src.c_str(), "traits", spec_errs));

      if(pairs[i].non_shadowing)
      {
        TearDown();
        SetUp();
        std::string ok_src = std::string(pairs[i].decls) +
          "trait T1" + pairs[i].tparams + "\n"
          "  fun f(): (U8 | U32) => U8(0)\n"
          "  fun f(): U8 iftype " + pairs[i].g1 + " => 1\n"
          "  fun f(): U32 iftype " + pairs[i].g2 + " => 2\n"
          "trait T2" + pairs[i].tparams + "\n"
          "  fun f(): (U8 | U32)\n"
          "  fun f(): U8 iftype " + pairs[i].g1 + "\n"
          "  fun f(): U32 iftype " + pairs[i].g2 + "\n"
          "trait C" + pairs[i].tparams + " is (" + provides + ")\n";
        SCOPED_TRACE(ok_src);
        DO(test_compile(ok_src.c_str(), "verify"));
      }
    }
  }

  struct MethodGuardPair
  {
    const char* decls;
    const char* mparams;
    const char* g1;
    const char* g2;
    bool non_shadowing;
  };

  const MethodGuardPair mpairs[] = {
    {
      "trait Foo\n",
      "[A: Any #any]",
      "A <: Foo val", "A^ <: Foo val", true
    },
    {
      "trait Foo\n",
      "[A: Any #any]",
      "A! <: Foo val", "A <: Foo val", false
    },
    {
      "trait Foo\n",
      "[A: Any #any]",
      "A <: Any val and A! <: Foo val", "A <: Any val and A <: Foo val", false
    },
    {
      "trait Foo\n",
      "[A: Any #send*]",
      "A! <: Foo iso", "A <: Foo iso", false
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any]\n",
      "[A: Any #any, B: Any #any]",
      "B <: Box[Id[A] val] ref", "B <: Box[A] ref", true
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any]\n",
      "[A: Any #any, B: Any #any]",
      "B <: Box[Id[A] ref] ref", "B <: Box[Id[A] val] ref", true
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any*]\n",
      "[A: Any #any, B: Any #any]",
      "B <: Box[Id[A] iso^] ref", "B <: Box[Id[A] iso] ref", true
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any*]\n",
      "[A: Any #any, B: Any #any]",
      "B <: Box[iso->(Id[A] iso)] ref",
      "B <: Box[iso->(Id[A] iso^)] ref", true
    },
  };

  for(size_t i = 0; i < sizeof(mpairs) / sizeof(mpairs[0]); i++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      TearDown();
      SetUp();
      std::string provides = rev ? "T2 & T1" : "T1 & T2";
      std::string err_src = std::string(mpairs[i].decls) +
        "trait T1\n"
        "  fun f" + mpairs[i].mparams + "(): (U8 | U32) => U8(0)\n"
        "  fun f" + mpairs[i].mparams + "(): U8 iftype " + mpairs[i].g1 +
        " => 1\n"
        "trait T2\n"
        "  fun f" + mpairs[i].mparams + "(): (U8 | U32)\n"
        "  fun f" + mpairs[i].mparams + "(): U32 iftype " + mpairs[i].g2 +
        "\n"
        "class C is (" + provides + ")\n";
      SCOPED_TRACE(err_src);
      DO(test_expected_errors(err_src.c_str(), "traits", spec_errs));

      if(mpairs[i].non_shadowing)
      {
        TearDown();
        SetUp();
        std::string ok_src = std::string(mpairs[i].decls) +
          "trait T1\n"
          "  fun f" + mpairs[i].mparams + "(): (U8 | U32) => U8(0)\n"
          "  fun f" + mpairs[i].mparams + "(): U8 iftype " + mpairs[i].g1 +
          " => 1\n"
          "  fun f" + mpairs[i].mparams + "(): U32 iftype " + mpairs[i].g2 +
          " => 2\n"
          "trait T2\n"
          "  fun f" + mpairs[i].mparams + "(): (U8 | U32)\n"
          "  fun f" + mpairs[i].mparams + "(): U8 iftype " + mpairs[i].g1 +
          "\n"
          "  fun f" + mpairs[i].mparams + "(): U32 iftype " + mpairs[i].g2 +
          "\n"
          "trait C is (" + provides + ")\n";
        SCOPED_TRACE(ok_src);
        DO(test_compile(ok_src.c_str(), "verify"));
      }
    }
  }
}

TEST_F(TraitsTest, InheritedGuardWithUnionOfMethodTypeParams)
{
  // The compiler orders the members of a union or an intersection inside
  // another type by key. The key of a method's type parameter normally has the
  // method's type in it. An inherited guard is also checked on copies that
  // aren't in a type: of the method, or of only its type parameters.
  const char* params = "Q: Any val, P: Any val, A: Any #any";
  auto method = [&](const char* guard, const char* rest)
  {
    std::string src = "  fun f[" + std::string(params) + "](): U8";

    if(guard != nullptr)
      src += " iftype A <: Array[" + std::string(guard) + "]";

    return src + rest + "\n";
  };

  std::string one = "trait T1\n" + method(nullptr, "") + method("(Q | P)", "");
  std::string two = one + method("(Q | P | None)", "");
  std::string other_order =
    "trait T2\n" + method(nullptr, "") + method("(P | Q)", "");
  std::string other_names =
    "trait T2\n"
    "  fun f[Y: Any val, X: Any val, A: Any #any](): U8\n"
    "  fun f[Y: Any val, X: Any val, A: Any #any](): U8\n"
    "    iftype A <: Array[(X | Y)]\n";
  std::string other_guard =
    "trait T2\n" + method(nullptr, "") + method("(Q | None)", "");
  std::string either_guard = "trait T1\n" + method(nullptr, "") +
    method("(Q | P)", " or A <: Array[(P | None)]");
  std::string with_trait_param = "trait T1[Z: Any val]\n" +
    method(nullptr, "") + method("(Q | Z | P)", "");
  // The guard names one type parameter of its method, and gets compared with
  // the guard of another generic method.
  std::string other_method =
    "interface J[T: Any #share]\n"
    "  fun g[X: Any val, Y: Any val, Z: Any #any](): U8\n"
    "  fun g[X: Any val, Y: Any val, Z: Any #any](): U8\n"
    "    iftype Z <: Array[(X | Y | T)]\n"
    "trait T1\n"
    "  fun g[A: T2 #any, Q: Any val, P: Any val](): U8\n"
    "  fun g[A: T2 #any, Q: Any val, P: Any val](): U8 iftype A <: J[P]\n"
    "  fun g[A: T2 #any, Q: Any val, P: Any val](): U8\n"
    "    iftype A <: J[(P | None)]\n";

  // In these two, g compiles only if f has the result type U8 for the call.
  // That needs the inherited specialization, or the local one in its place.
  std::string call =
    "class D\n"
    "  fun g(): U8 => C.f[U8, String, Array[(U8 | String)] ref]()\n";
  std::string wide = "  fun f[" + std::string(params) + "](): (U8 | U32)";
  std::string inherited = "trait T1\n" + wide + " => U8(0)\n" +
    method("(Q | P)", " => 1") + "class C is T1\n" + call;
  std::string replaced = "trait T1\n" + wide + " => U8(0)\n" +
    wide + " iftype A <: Array[(Q | P)] => U8(1)\n" +
    "class C is T1\n" + method("(P | Q)", " => 2") + call;

  const std::string valid[] =
  {
    one + "trait T2 is T1\n",
    two + "trait T2 is T1\n",
    one + "trait T2 is T1\ntrait T3 is T2\ntrait T4 is (T3 & T1)\n",
    one + other_order + "trait T3 is (T1 & T2)\n",
    one + other_names + "trait T3 is (T1 & T2)\n",
    either_guard + "trait T2 is T1\n",
    with_trait_param + "trait T2[W: Any val] is T1[W]\n",
    other_method + "trait T2 is T1\n",
    inherited,
    replaced
  };

  for(const std::string& src : valid)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }

  std::string differ = one + other_guard + "trait T3 is (T1 & T2)\n";
  const char* differ_errs[] = {"provided types have different iftype "
    "specializations of method 'f'", NULL};

  {
    SCOPED_TRACE(differ);
    TearDown();
    SetUp();
    DO(test_expected_errors(differ.c_str(), "traits", differ_errs));
  }

  std::string isect = "trait T1\n" + method(nullptr, "") +
    method("(Q & P)", "") + "trait T2 is T1\n";
  const char* isect_errs[] = {"Q val is a type parameter, so it can't be a "
    "member of an intersection type", NULL};

  {
    SCOPED_TRACE(isect);
    TearDown();
    SetUp();
    DO(test_expected_errors(isect.c_str(), "expr", isect_errs));
  }
}

TEST_F(TraitsTest, InheritedCapChangesMatch)
{
  // Equivalent capability and ephemerality transformations on the same type
  // parameter — whether identical or equal across every capability permitted
  // by the constraint — match in both orders after `is`.
  struct Case
  {
    const char* decls;
    const char* class_head;
    const char* t1;
    const char* t2;
  };

  const Case cases[] = {
    {
      "trait T1[A: Any #send*]\n"
      "  fun f(): A! ? => error\n"
      "trait T2[A: Any #send*]\n"
      "  fun f(): A! ?\n",
      "trait C[A: Any #send*]", "T1[A]", "T2[A]"
    },
    // Recorded leading `!` (#send* / #any*) matches unrecorded `!` (#send /
    // #any) when reified to the same constraint.
    {
      "trait T1[B: Any #send*]\n"
      "  fun f[A: B](x: A!) => None\n"
      "trait T2[B: Any #send]\n"
      "  fun f[A: B](x: A!)\n",
      "trait C[B: Any #send]", "T1[B]", "T2[B]"
    },
    {
      "trait T1[B: Any #any*]\n"
      "  fun f[A: B](x: A!) => None\n"
      "trait T2[B: Any #any]\n"
      "  fun f[A: B](x: A!)\n",
      "trait C[B: Any #any]", "T1[B]", "T2[B]"
    },
    // A capability on an alias replaces the modifier in its type argument.
    {
      "type Id[X: Any #any*] is X\n"
      "trait T1[B: Any #any*]\n"
      "  fun f[A: B](x: ref->(Id[A!] iso)) => None\n"
      "trait T2[B: Any #any*]\n"
      "  fun f[A: B](x: ref->(Id[A^] iso))\n",
      "trait C[B: Any #any*]", "T1[B]", "T2[B]"
    },
    // Recorded leading `!` followed by a view (#send* vs #send).
    {
      "type Boxed[X: Any #any*] is box->X\n"
      "trait T1[B: Any #send*]\n"
      "  fun f[A: B](x: ref->(Boxed[A!])) => None\n"
      "trait T2[B: Any #send]\n"
      "  fun f[A: B](x: ref->(Boxed[A!]))\n",
      "trait C[B: Any #send]", "T1[B]", "T2[B]"
    },
    // Identical view operation across different template starting capabilities
    // (#any vs val), where cached result capabilities differ.
    {
      "type Boxed[X: Any #any] is box->X\n"
      "trait T1[B: Any #any]\n"
      "  fun f[A: B](x: ref->(Boxed[A])) => None\n"
      "trait T2[B: Any val]\n"
      "  fun f[A: B](x: ref->(Boxed[A]))\n",
      "trait C[B: Any val]", "T1[B]", "T2[B]"
    },
    // Matching guards across differing template constraints (#send* vs #send
    // and #any vs val).
    {
      "class Box[X: Any #any]\n"
      "trait T1[A: Any #send*, B: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype B <: Box[A!] ref => 1\n"
      "trait T2[A: Any #send, B: Any #any]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype B <: Box[A!] ref\n",
      "trait C[A: Any #send, B: Any #any]", "T1[A, B]", "T2[A, B]"
    },
    {
      "trait Foo\n"
      "trait T1[A: Any #send*]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype A^ <: Foo iso^ => 1\n"
      "trait T2[A: Any #send]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype A^ <: Foo iso^\n",
      "trait C[A: Any #send]", "T1[A]", "T2[A]"
    },
    {
      "type Boxed[X: Any #any*] is box->X\n"
      "class Box[X: Any #any]\n"
      "trait T1[A: Any #send*, B: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype B <: Box[Boxed[A!]] ref => 1\n"
      "trait T2[A: Any #send, B: Any #any]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype B <: Box[Boxed[A!]] ref\n",
      "trait C[A: Any #send, B: Any #any]", "T1[A, B]", "T2[A, B]"
    },
    {
      "type Boxed[X: Any #any] is box->X\n"
      "class Box[X: Any #any]\n"
      "trait T1[A: Any #any, B: Any #any]\n"
      "  fun f(): U8 => 0\n"
      "  fun f(): U8 iftype B <: Box[Boxed[A]] ref => 1\n"
      "trait T2[A: Any val, B: Any #any]\n"
      "  fun f(): U8\n"
      "  fun f(): U8 iftype B <: Box[Boxed[A]] ref\n",
      "trait C[A: Any val, B: Any #any]", "T1[A, B]", "T2[A, B]"
    },
    // Reified guarded method type parameter unwraps to the reified bound.
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait T1[B: Any #any]\n"
      "  fun f[A: B](x: box->A) => None\n"
      "  fun f[A: B](x: box->(Id[A] val)) iftype A <: Foo val => None\n"
      "trait T2[B: Any #any]\n"
      "  fun f[A: B](x: box->A)\n"
      "  fun f[A: B](x: box->A) iftype A <: Foo val\n",
      "trait C[B: Any val]", "T1[B]", "T2[B]"
    },
    // Identical alias-applied capabilities across traits.
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: box->(Id[A] val)) => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: box->(Id[A] val))\n",
      "trait C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[B: Any #any]\n"
      "  fun f[A: (B & Bar val)](x: box->(Id[A] val)) => None\n"
      "trait T2[B: Any #any]\n"
      "  fun f[A: (B & Bar val)](x: box->(Id[A] val))\n",
      "trait C", "T1[Foo ref]", "T2[Foo ref]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any #any]\n"
      "  fun f(): Id[A] iso^ ? => error\n"
      "trait T2[A: Any #any]\n"
      "  fun f(): Id[A] iso^ ?\n",
      "trait C[A: Any #any]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "type BoxIdIso[A: Any #any] is box->(Id[A] iso)\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: ref->(BoxIdIso[A])) => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: ref->(BoxIdIso[A]))\n",
      "trait C[A: Any #any]", "T1[A]", "T2[A]"
    },
    // Permitted-capability equivalence on val, ref, and iso (Id[A] iso! == A!
    // for both iso and iso^), plus concrete instantiation and subtrait order
    // independence.
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any val]\n"
      "  fun f(x: box->A): box->(Id[A] val) => x\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: box->A): box->A\n",
      "trait C[A: Any val]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "class Box[X: Any #any]\n"
      "trait T1[A: Any val]\n"
      "  fun f(x: Box[box->(Id[A] val)] ref) => None\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: Box[box->A] ref)\n",
      "trait C[A: Any val]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any val]\n"
      "  fun f(x: box->A): box->(Id[A] val) => x\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: box->A): box->A\n",
      "trait Concrete", "T1[String val]", "T2[String val]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any val]\n"
      "  fun f(x: box->A): box->(Id[A] val) => x\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: box->A): box->A\n"
      "trait Sub[A: Any val] is (T1[A] & T2[A])\n",
      "trait D", "Sub[String val]", "T2[String val]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any ref]\n"
      "  fun f(x: box->A): box->(Id[A] ref) => x\n"
      "trait T2[A: Any ref]\n"
      "  fun f(x: box->A): box->A\n",
      "trait C[A: Any ref]", "T1[A]", "T2[A]"
    },
    {
      "type Id[A: Any #any] is A\n"
      "trait T1[A: Any iso]\n"
      "  fun f(x: ref->(Id[A] iso!)) => None\n"
      "trait T2[A: Any iso]\n"
      "  fun f(x: ref->(A!))\n",
      "trait C[A: Any iso]", "T1[A]", "T2[A]"
    },
    // Nominals whose capability ignores ephemerality.
    {
      "trait T1[A: Any val]\n"
      "  fun f(x: A^): A^ => x\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: A): A\n",
      "trait Concrete", "T1[String val]", "T2[String val]"
    },
    {
      "trait T1[A: Any val]\n"
      "  fun f(x: A^): A^ => x\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: A): A\n"
      "trait Sub1[A: Any val] is (T1[A] & T2[A])\n",
      "trait D1", "Sub1[String val]", "T2[String val]"
    },
    {
      "trait T1[A: Any val]\n"
      "  fun f(x: A^): A^ => x\n"
      "trait T2[A: Any val]\n"
      "  fun f(x: A): A\n"
      "trait Sub2[A: Any val] is (T2[A] & T1[A])\n",
      "trait D2", "Sub2[String val]", "T2[String val]"
    },
    {
      "class Foo\n"
      "trait T1[A: Any ref]\n"
      "  fun f(x: A^): A^ => x\n"
      "trait T2[A: Any ref]\n"
      "  fun f(x: A): A\n",
      "trait Concrete", "T1[Foo ref]", "T2[Foo ref]"
    },
    {
      "type Id[A: Any #any*] is A\n"
      "class Foo\n"
      "trait T1[A: Any #any*]\n"
      "  fun f(x: ref->(Id[A] val)) => None\n"
      "trait T2\n"
      "  fun f(x: Foo val)\n",
      "trait Concrete", "T1[Foo iso^]", "T2"
    },
    // Ephemerality and aliasing have no effect on val or ref method type
    // parameters.
    {
      "trait T1\n"
      "  fun f[A: Any val](x: A^): A^ => x\n"
      "trait T2\n"
      "  fun f[B: Any val](x: B): B\n",
      "trait C", "T1", "T2"
    },
    {
      "trait T1\n"
      "  fun f[A: Any val](x: A!): A! => x\n"
      "trait T2\n"
      "  fun f[B: Any val](x: B): B\n",
      "trait C", "T1", "T2"
    },
    {
      "trait T1\n"
      "  fun f[A: Any ref](x: A^): A^ => x\n"
      "trait T2\n"
      "  fun f[B: Any ref](x: B): B\n",
      "trait C", "T1", "T2"
    },
    {
      "trait T1\n"
      "  fun f[A: Any ref](x: A!): A! => x\n"
      "trait T2\n"
      "  fun f[B: Any ref](x: B): B\n",
      "trait C", "T1", "T2"
    },
    // Identically written Id[A!] val on unsatisfiable intersection across
    // #any* vs #any template constraints.
    {
      "type Id[A: Any #any*] is A\n"
      "trait Foo\n"
      "trait Bar\n"
      "trait T1[B: Any #any*]\n"
      "  fun f[A: (B & Bar #send)](x: Id[A!] val) => None\n"
      "trait T2[B: Any #any]\n"
      "  fun f[A: (B & Bar #send)](x: Id[A!] val)\n",
      "trait C", "T1[Foo ref]", "T2[Foo ref]"
    },
  };

  for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      if((i > 0) || (rev > 0))
      {
        TearDown();
        SetUp();
      }
      std::string src = std::string(cases[i].decls) + cases[i].class_head +
        " is (" + (rev ? cases[i].t2 : cases[i].t1) + " & " +
        (rev ? cases[i].t1 : cases[i].t2) + ")\n";
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "verify"));
    }
  }

  const char* perms[][3] = {
    {"T1[B]", "T2[B]", "T3[B]"},
    {"T1[B]", "T3[B]", "T2[B]"},
    {"T2[B]", "T1[B]", "T3[B]"},
    {"T2[B]", "T3[B]", "T1[B]"},
    {"T3[B]", "T1[B]", "T2[B]"},
    {"T3[B]", "T2[B]", "T1[B]"},
  };

  for(size_t i = 0; i < sizeof(perms) / sizeof(perms[0]); i++)
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "type Id[A: Any #any] is A\n"
      "type Boxed[A: Any #any] is box->A\n"
      "trait T1[B: Any #any]\n"
      "  fun f[A: B](x: ref->(Boxed[A]), y: box->(Id[A] val)) => None\n"
      "trait T2[B: Any #read]\n"
      "  fun f[A: B](x: ref->(Boxed[A]), y: box->(Id[A] val))\n"
      "trait T3[B: Any val]\n"
      "  fun f[A: B](x: ref->(Boxed[A]), y: box->(Id[A] val))\n"
      "trait C[B: Any val] is (") + perms[i][0] + " & " + perms[i][1] +
      " & " + perms[i][2] + ")\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }

  // Object literal inside a reified generic trait method preserves the
  // inheriting entity's reified type parameter bound for both guarded and
  // unguarded inherited traits. The signatures agree, so the only errors are
  // that T1 has the bodies and T2 doesn't. The guard never holds for a val, so
  // its method gets no error.
  for(int guarded = 0; guarded < 2; guarded++)
  {
    for(int rev = 0; rev < 2; rev++)
    {
      TearDown();
      SetUp();
      std::string provides = rev ? "(T2[A] & T1[A])" : "(T1[A] & T2[A])";
      std::string src = std::string(
        "type Id[X: Any #any] is X\n"
        "trait Foo\n"
        "trait T1[A: Any #any]\n"
        "  fun f(x: box->A): Any box ? => error\n") +
        (guarded ?
          "  fun f(x: box->A): box->(Id[A] val) iftype A <: Foo box ? =>\n"
          "    error\n" :
          "  fun g(x: box->(Id[A] val)) => None\n") +
        "trait T2[A: Any #any]\n"
        "  fun f(x: box->A): Any box ?\n" +
        (guarded ?
          "  fun f(x: box->A): box->A iftype A <: Foo box ?\n" :
          "  fun g(x: box->A)\n") +
        "trait Maker[B: Any val]\n"
        "  fun make[A: B]() =>\n"
        "    let _ = object is " + provides + " end\n"
        "class Host[B: Any val] is Maker[B]\n";
      SCOPED_TRACE(src);
      const char* errs[] = {BODY_AND_NO_BODY("f"),
        guarded ? NULL : BODY_AND_NO_BODY("g"), NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }

  // Object literal inside a guarded method recovers the original un-narrowed
  // Any val constraint via ast_type(def) instead of falling back to #any*.
  for(int rev = 0; rev < 2; rev++)
  {
    TearDown();
    SetUp();
    std::string provides = rev ? "(T2[A] & T1[A])" : "(T1[A] & T2[A])";
    std::string src = std::string(
      "type Id[X: Any #any] is X\n"
      "trait Foo\n"
      "trait T1[A: Any #any]\n"
      "  fun f(x: box->(Id[A] val)) => None\n"
      "trait T2[A: Any #any]\n"
      "  fun f(x: box->A)\n"
      "class Host\n"
      "  fun make[A: Any val]() => None\n"
      "  fun make[A: Any val]() iftype A <: Foo val =>\n"
      "    let _ = object is ") + provides + " end\n";
    SCOPED_TRACE(src);
    const char* errs[] = {BODY_AND_NO_BODY("f"), NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(TraitsTest, InheritedViewpointThatOneTraitReduces)
{
  // In T1, D can only be a val, so its viewpoints are gone before U8 takes the
  // place of B. In T2 they are still there.
  const char* typeparams = "[D: B, E: Con #read]";
  struct { const char* a; const char* b; bool same; } cases[] = {
    {"(x: D->Foo): U8", nullptr, true},
    {"(x: Holder[D->Foo]): U8", nullptr, true},
    {"(x: (D->Foo | None)): U8", nullptr, true},
    {"(x: D->Holder[D->Foo]): U8", nullptr, true},
    {"(x: E->Holder[D->Foo]): U8", nullptr, true},
    {"(x: this->(Holder[D->Foo] | None)): U8", nullptr, true},
    {"(x: D->E->Foo): U8", nullptr, true},
    {"(x: U8): D->Foo", nullptr, true},
    {"[D: B, X: Holder[D->Foo] val](x: X): U8", nullptr, true},
    // These differ in something else.
    {"(x: E->Foo): U8", "(x: Foo val): U8", false},
    {"(x: D->Foo): U8", "(x: Foo box): U8", false},
    {"(x: D->Foo): U8", "(x: E->Foo): U8", false},
    {"(x: D->Foo): U8", "(x: D->Foo): U8 ?", false},
    {"(x: D->Foo): U8", "(x: D->Foo): U16", false}};

  for(auto& c : cases)
  {
    for(bool swap : {false, true})
    {
      auto method = [&](const char* text) {
        return std::string("  fun f") + ((text[0] == '(') ? typeparams : "") +
          text + "\n";
      };
      std::string src =
        "class Foo\n"
        "class Holder[A]\n"
        "trait T1[B: Con val]\n" + method(c.a) +
        "trait T2[B: Con #read]\n" + method(c.same ? c.a : c.b) +
        "trait C is " + (swap ? "(T2[U8] & T1[U8])" : "(T1[U8] & T2[U8])") +
        "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.same)
      {
        DO(test_compile(src.c_str(), "verify"));
      } else {
        const char* errs[] = {
          "clashing definitions for method 'f' provided, local disambiguation "
            "required", NULL};
        DO(test_expected_errors(src.c_str(), "verify", errs));
      }
    }
  }
}

TEST_F(TraitsTest, InheritedViewpointOfTypeParamWithoutCapability)
{
  // No type argument for A fits in C, so nothing can call f there. That isn't
  // an error, with or without a specialization.
  struct { const char* sig; const char* spec_sig; } cases[] = {
    {"(x: A): U8", nullptr},
    {"(x: box->A): U8", nullptr},
    {"(x: A->A): U8", nullptr},
    {"(x: Holder[box->A]): U8", nullptr},
    {"(x: this->A): U8", nullptr},
    {"(x: A->Foo): U8", nullptr},
    {"(x: U8): box->A", nullptr},
    {"(x: U8): A->A", nullptr},
    {"(x: U8): (this->A | U8)", nullptr},
    {"(x: U8): (A->A | None)", "(x: U8): A->A"},
    {"(x: (box->A | None)): U8", "(x: (None | box->A)): U8"}};

  for(auto& c : cases)
  {
    for(const char* guard : {"", "A <: Any val", "A <: Foo box"})
    {
      std::string start = "  fun f[A: (B & Any val)]";
      std::string src = std::string(
        "class Foo\n"
        "class Holder[A]\n"
        "trait T[B: Con #any]\n") + start + c.sig + "\n";

      if(guard[0] != '\0')
        src += start + ((c.spec_sig != nullptr) ? c.spec_sig : c.sig) +
          " iftype " + guard + "\n";

      src += "trait C is T[Foo ref]\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(TraitsTest, ExplicitCapSingleDeclInheritanceAndSymmetricMerges)
{
  // Generic provided methods inherited from a single declaration preserve
  // subtype compatibility (`Mid[Y] <: T[Y]`), while concrete implementations
  // and inherited defaults compile through verification.
  const char* single_decl_src =
    "class A\n"
    "class B\n"
    "class D\n"
    "class E\n"
    "class Holder[Z: Any #any*]\n"

    "interface T[X: Any #any]\n"
    "  fun f[U: (X & A #any)](x: Holder[U iso^]): Holder[U iso^]\n"
    "trait Mid[Y: (A iso | B val)] is T[Y]\n"
    "  fun ref up(): T[Y] => this\n"
    "class Impl is Mid[B val]\n"
    "  fun f[U: (B val & A #any)](x: Holder[U iso^]): Holder[U iso^] => x\n"

    // Default body + default parameter inherited from a generic trait.
    "trait WithDef[X: Any #any]\n"
    "  fun g[U: X](x: Holder[U iso^] = Holder[U iso^]): Holder[U iso^] => x\n"
    "trait MidDef[Y: (D iso | E val)] is WithDef[Y]\n"
    "  fun ref up(): WithDef[Y] => this\n"
    "class ImplDef is WithDef[D iso]\n"
    "class ImplMidDef is MidDef[D iso]\n"

    // Substituted-out ancestor trait narrowings in guarded provided methods.
    "trait GuardT[X: Any #any]\n"
    "  fun h[U: Any #any](u: U): U8 => 0\n"
    "  fun h[U: Any #any](u: U): U8 iftype X <: String val and U <: U8 => 1\n"
    "class GuardC1 is GuardT[String val]\n"
    "class GuardC2[Y: Any #any] is GuardT[Array[Y]]\n"

    // Object literal inheriting a trait method with an always-true guard.
    "trait ObjGuardT[X: Any #any]\n"
    "  fun m[U: X](x: U val = recover val \"\" end): U8\n"
    "    iftype X <: String val => 1\n"
    "  fun m[U: X](x: U val): U8 => 0\n"
    "primitive MakeObj\n"
    "  fun make(): ObjGuardT[String val] val =>\n"
    "    object is ObjGuardT[String val] end\n";

  DO(test_compile(single_decl_src, "verify"));

  // Provides-order independence for merges: M[Z: String val] is (Q[Z] & P[Z])
  // vs (P[Z] & Q[Z]), and (W[Z] & W[Z val]) accepted on Z: String val.
  const char* order_ok =
    "trait P[X: Any #any]\n"
    "  fun f(x: X val)\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X)\n"
    "trait M1[Z: String val] is (Q[Z] & P[Z])\n"
    "trait M2[Z: String val] is (P[Z] & Q[Z])\n"
    "trait W[X: Any #any]\n"
    "  fun g(x: X)\n"
    "trait MW1[Z: String val] is (W[Z] & W[Z val])\n"
    "trait MW2[Z: String val] is (W[Z val] & W[Z])\n";

  TearDown();
  SetUp();
  DO(test_compile(order_ok, "verify"));

  // Incompatible instantiations (W[Z val] & W[Z ref]) clash in both orders.
  for(int rev = 0; rev < 2; rev++)
  {
    std::string src =
      "trait W[X: Any #any]\n"
      "  fun g(x: X)\n" +
      std::string(rev
        ? "trait Bad[Z: Any #any] is (W[Z ref] & W[Z val])\n"
        : "trait Bad[Z: Any #any] is (W[Z val] & W[Z ref])\n");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {
      "clashing definitions for method 'g' provided, local disambiguation "
      "required", NULL};
    DO(test_expected_errors(src.c_str(), "traits", errs));
  }

  // Symmetric clashing merges when A[Z] and B[Z] differ on an unsatisfiable
  // intersection constraint (D iso & E iso) must clash in BOTH orders.
  for(int rev = 0; rev < 2; rev++)
  {
    std::string src =
      "class D\n"
      "class E\n"
      "trait A[X: Any #any]\n"
      "  fun f(x: X val)\n"
      "trait B[X: Any #any]\n"
      "  fun f(x: X)\n" +
      std::string(rev
        ? "trait M[Z: (D iso & E iso)] is (B[Z] & A[Z])\n"
        : "trait M[Z: (D iso & E iso)] is (A[Z] & B[Z])\n");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {
      "clashing definitions for method 'f' provided, local disambiguation "
      "required", NULL};
    DO(test_expected_errors(src.c_str(), "traits", errs));
  }
}

TEST_F(TraitsTest, OverrideOfViewpointOfTypeParamWithoutCapability)
{
  // The type argument Bar ref decides that nothing can call f. So each type is
  // valid for the parameter of an override.
  struct { const char* view; const char* type; bool ok; } cases[] = {
    {"box->A", "Any tag", true},
    {"box->A", "box->A", true},
    {"box->A", "Foo", true},
    {"A->Foo", "Foo box", true},
    {"A->Foo", "Bar box", true}};

  for(auto& c : cases)
  {
    std::string src = std::string(
      "class Foo\n"
      "class Bar\n"
      "trait T[B: Con #any]\n"
      "  fun f[A: (B & Any val)](x: ") + c.view + ")\n"
      "class C is T[Bar ref]\n"
      "  fun f[A: Any val](x: " + c.type + ") => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {"type does not implement its provides list", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(TraitsTest, SubtypeWithViewpointOfTypeParamWithoutCapability)
{
  // The same for a type that doesn't inherit the method.
  for(const char* view : {"A->A", "box->A", "this->A"})
  {
    std::string src = std::string(
      "class Foo\n"
      "interface I[B: Con #any]\n"
      "  fun f[A: (B & Any val)](x: U8): (") + view + " | None)\n"
      "interface T[B: Con #any]\n"
      "  fun f[A: (B & Any val)](x: U8): " + view + "\n"
      "primitive P\n"
      "  fun g(t: T[Foo ref]): I[Foo ref] => t\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(TraitsTest, ExplicitCapDeferredClashAndGuardedProvided)
{
  // Concrete body diagnostics when inherited methods merge through
  // canonicalized capabilities.
  const char* multi_body_cases[] = {
    "trait P[X: Any #any]\n"
    "  fun f(x: X val): U8 => 1\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X): U8 => 2\n"
    "class C[Z: String val] is (P[Z] & Q[Z])\n",

    "trait P[X: Any #any]\n"
    "  fun f(x: X val): U8 => 1\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X): U8 => 2\n"
    "class C[Z: String val] is (Q[Z] & P[Z])\n",
  };

  for(const char* src : multi_body_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src,
      "multiple possible bodies for method f, local disambiguation required");
  }

  const char* body_and_no_body_cases[] = {
    "trait P[X: Any #any]\n"
    "  fun f(x: X val): U8 => 1\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X): U8\n"
    "class C[Z: String val] is (P[Z] & Q[Z])\n",

    "trait P[X: Any #any]\n"
    "  fun f(x: X val): U8 => 1\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X): U8\n"
    "class C[Z: String val] is (Q[Z] & P[Z])\n",
  };

  for(const char* src : body_and_no_body_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src,
      "method 'f' is provided both with and without a body, local "
      "disambiguation required");
  }

  const char* no_body_cases[] = {
    "trait P[X: Any #any]\n"
    "  fun f(x: X val): U8\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X): U8\n"
    "class C[Z: String val] is (P[Z] & Q[Z])\n",

    "trait P[X: Any #any]\n"
    "  fun f(x: X val): U8\n"
    "trait Q[X: String val]\n"
    "  fun f(x: X): U8\n"
    "class C[Z: String val] is (Q[Z] & P[Z])\n",
  };

  for(const char* src : no_body_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "no body found for method 'f'");
  }

  // A bodyless specialization alongside a merged method reports a missing
  // body.
  const char* sibling_no_body =
    "trait Base[X: Any #any]\n"
    "  fun f(x: X val): U8 => 1\n"
    "trait Left[X: Any #any] is Base[X]\n"
    "trait Right[X: Any val] is Base[X]\n"
    "trait Mid[X: Any val] is (Left[X] & Right[X])\n"
    "  fun f(x: X val): U8 iftype X <: String val\n"
    "class C[Z: Any val] is Mid[Z]\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(sibling_no_body, "no body found for method 'f'");

  const char* valid_merges =
    "trait Base[X: Any #any]\n"
    "  fun f(x: X val, y: U8 = 7): U8 => y\n"
    "trait Left[X: Any #any] is Base[X]\n"
    "trait Right[X: String val] is Base[X]\n"
    "trait Merged[Z: String val] is (Left[Z] & Right[Z])\n"
    "class ConcreteMerged[Z: String val] is Merged[Z]\n"
    "  fun run(z: Z): U8 => f(z)\n"

    // Unreachable specialization under a merged signature needs no body.
    "trait CantRunBase[X: Any #any]\n"
    "  fun g(x: X val): U8 => 1\n"
    "trait CantRunP[X: Any #any] is CantRunBase[X]\n"
    "  fun g(x: X val): U8 iftype X <: U8\n"
    "trait CantRunQ[X: String val] is CantRunBase[X]\n"
    "class CantRunC[Z: String val] is (CantRunP[Z] & CantRunQ[Z])\n"

    // Guarded provided method whose parent trait canonicalizes, keeping
    // narrowed method type parameter refs and default arguments intact.
    "trait GuardParent[A: String val]\n"
    "  fun h[U: Any #any](u: U, a: A val = recover val \"\" end): U8 => 0\n"
    "  fun h[U: Any #any](u: U, a: A val = recover val \"\" end): U8\n"
    "    iftype U <: String val =>\n"
    "    let s: String val = u\n"
    "    let t: String val = a\n"
    "    1\n"
    "trait GuardMid[B: String val] is GuardParent[B]\n"
    "class GuardChild[C: String val] is GuardMid[C]\n"
    "  fun call_it(): U8 => h[String val](\"hi\")\n";

  TearDown();
  SetUp();
  DO(test_compile(valid_merges, "verify"));

  // Recursive interfaces whose method type parameter constraints carry a
  // canonicalizable explicit capability (`V: U val` with `U: Any val`) must
  // terminate cleanly during subtype checking.
  const char* cyclic_copies_src =
    "interface RecI[T: Any val]\n"
    "  fun f[U: T, V: U val](x: RecI[V]): V\n"
    "interface RecSub[T: Any val]\n"
    "  fun f[U: T, V: U val](x: RecSub[V]): V\n"
    "primitive CheckRec\n"
    "  fun up[T: Any val](s: RecSub[T]): RecI[T] => s\n";

  TearDown();
  SetUp();
  DO(test_compile(cyclic_copies_src, "verify"));

  // Inherited signatures `box->Id[A] val` and `box->A val` agree without
  // clashing, and a provided generic method whose method type parameter
  // constraint narrows to `String val` canonicalizes `U val` to `U`.
  const char* alias_and_mtp_ok =
    "type Id[X] is X\n"
    "trait DA[A: Any #any]\n"
    "  fun f(x: box->Id[A] val) => None\n"
    "trait DB[A: Any #any]\n"
    "  fun f(x: box->A val) => None\n"
    "trait DJoin[A: String val] is (DA[A] & DB[A])\n"
    "class DImpl[A: String val] is DJoin[A]\n"
    "  fun f(x: box->A val) => None\n"
    "trait MtpParent[A: Any #any]\n"
    "  fun f[U: A](u: U val) => None\n"
    "class MtpChild is MtpParent[String val]\n";

  TearDown();
  SetUp();
  DO(test_compile(alias_and_mtp_ok, "verify"));
  ast_t* mtp_f = lookup_member("MtpChild", "f");
  ASSERT_NE((void*)NULL, mtp_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(mtp_f, 3), 0), 1)));

  // A trait method that fails the bare-type capability check reports one error
  // on the trait and does not cascade a duplicate error onto subtypes.
  const char* provided_bare_bad =
    "trait Parent[T: #any]\n"
    "  fun box bad(x: T ref) => None\n"
    "class Sub[U: #any] is Parent[U]\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(provided_bare_bad,
    "allows bare types; only 'val' is allowed here");

  // A signature clash in an intermediate trait reports the clash rather than
  // a spurious missing-body error on a concrete subtype.
  const char* mid_clash_bad =
    "class Box\n"
    "trait T1[A: Any #any]\n"
    "  fun f(x: A iso) => None\n"
    "trait T2[A: Any #any]\n"
    "  fun f(x: A val) => None\n"
    "trait T3[A: Any iso] is (T1[A] & T2[A])\n"
    "class Concrete is T3[Box iso]\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(mid_clash_bad,
    "clashing definitions for method 'f' provided, local disambiguation "
    "required");

  // `String iso!` and `String tag` agree in inherited signatures regardless of
  // `provides` order, and canonicalizing a second inherited declaration still
  // checks multi-source signature agreement.
  const char* alias_tag_agree =
    "trait TTagSig\n"
    "  fun f(x: String tag)\n"
    "trait TAliasSig[A: Any #any]\n"
    "  fun f(x: A!)\n"
    "trait TOrder1 is (TTagSig & TAliasSig[String iso])\n"
    "trait TOrder2 is (TAliasSig[String iso] & TTagSig)\n"
    "trait TNonDecide[A: String iso]\n"
    "  fun f(x: A tag)\n"
    "trait TNonDecideOk is (TTagSig & TNonDecide[String iso])\n";

  TearDown();
  SetUp();
  DO(test_compile(alias_tag_agree, "verify"));

  const char* non_decide_clash =
    "trait TValBody\n"
    "  fun f(x: String val) => None\n"
    "trait TTagDecl[A: String iso]\n"
    "  fun f(x: A tag)\n"
    "class CNonDecideBad is (TValBody & TTagDecl[String iso])\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(non_decide_clash,
    "clashing definitions for method 'f' provided, local disambiguation "
    "required");

  // Declaring a child before its intermediate and base traits still
  // canonicalizes inherited signatures for generic children and methods
  // whose specialization guard always holds.
  const char* rev_order_src =
    "class RevChild[T: String iso] is RevMid[T]\n"
    "trait RevMid[T: String iso] is RevBase[T]\n"
    "trait RevBase[A: String iso]\n"
    "  fun f(x: A tag) => None\n"
    "class RevGuardChild[Q: String iso] is RevGuardMid[Q, String val]\n"
    "trait RevGuardMid[P: String iso, A: Any #any] is RevGuardBase[P, A]\n"
    "trait RevGuardBase[P: String iso, A: Any #any]\n"
    "  fun g(p: P tag, x: A val): U8 => 0\n"
    "  fun g(p: P tag, x: A val): U8 iftype A <: String val => 1\n";

  TearDown();
  SetUp();
  DO(test_compile(rev_order_src, "verify"));
  ast_t* rb_f = lookup_member("RevBase", "f");
  ASSERT_NE((void*)NULL, rb_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(rb_f, 3), 0), 1)));
  ast_t* rc_f = lookup_member("RevChild", "f");
  ASSERT_NE((void*)NULL, rc_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(rc_f, 3), 0), 1)));
  ast_t* rgc_g = lookup_member("RevGuardChild", "g");
  ASSERT_NE((void*)NULL, rgc_g);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(rgc_g, 3), 0), 1)));

  // Multi-hop generic inheritance with an explicit capability in an
  // intermediate `provides` list preserves subtype compatibility, and guard
  // matching on `A!` vs `A tag` and `String val^` vs `String val` agrees
  // across provided traits.
  const char* multihop_and_guard_sym =
    "trait Hop1[X: Any #any]\n"
    "  fun f(x: (X val | String val) = \"ok\"): (X val | String val) => x\n"
    "trait Hop2[Y: Any #any] is Hop1[Y val]\n"
    "class Hop3[Z: String val] is Hop2[Z]\n"
    "trait G1[A: String iso]\n"
    "  fun h[B: Any #any]()\n"
    "  fun h[B: Any #any]() iftype B <: A!\n"
    "trait G2[A: String iso]\n"
    "  fun h[B: Any #any]()\n"
    "  fun h[B: Any #any]() iftype B <: A tag\n"
    "trait GConcrete is (G1[String iso] & G2[String iso])\n"
    "trait GValHat1\n"
    "  fun h[B: Any #any]()\n"
    "  fun h[B: Any #any]() iftype B <: String val^\n"
    "trait GValHat2\n"
    "  fun h[B: Any #any]()\n"
    "  fun h[B: Any #any]() iftype B <: String val\n"
    "trait GValHat is (GValHat1 & GValHat2)\n";

  TearDown();
  SetUp();
  DO(test_compile(multihop_and_guard_sym, "verify"));

  // Reverse declaration order: concrete subtype declared before intermediate
  // trait before clashing base traits reports the clash once without a
  // cascading body error.
  const char* rev_mid_clash_bad =
    "class RevConcrete is RevMidClash[RevBox iso]\n"
    "trait RevMidClash[A: Any iso] is (RevT1[A] & RevT2[A])\n"
    "trait RevT1[A: Any #any]\n"
    "  fun f(x: A iso) => None\n"
    "trait RevT2[A: Any #any]\n"
    "  fun f(x: A val) => None\n"
    "class RevBox\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(rev_mid_clash_bad,
    "clashing definitions for method 'f' provided, local disambiguation "
    "required");

  // Inheriting a guarded method via a capability-modified type argument
  // (`Base[T ref, T]`) must not rebind `Base`'s narrowing of `A` onto plain
  // `T`, which would otherwise let `Sub[C val]` return `C val` typed as
  // `C ref`.
  const char* modified_arg_narrow_bad =
    "class C\n"
    "  var n: U32 = 0\n"
    "trait Base[A: Any #any, B: Any #any]\n"
    "  fun ref _b(): B\n"
    "  fun ref get(): Any tag => None\n"
    "  fun ref get(): B iftype A <: C ref => _b()\n"
    "class Sub[T: Any #read] is Base[T ref, T]\n"
    "  let _v: T\n"
    "  new create(v: T) => _v = v\n"
    "  fun ref _b(): T => _v\n"
    "  fun ref get(): C ref => C\n";

  TearDown();
  SetUp();
  const char* modified_arg_narrow_errs[] = {
    "specialization return type is not a subtype of the default return type",
    NULL
  };
  DO(test_expected_errors(modified_arg_narrow_bad, "verify",
    modified_arg_narrow_errs));

  // The capability of `T!` and `T^` depends only on the one of T, so a guard on
  // them does narrow T. With a type argument that has a capability of its own,
  // as in `T ref!`, a guard says nothing about the capability of T.
  const struct
  {
    const char* guard;
    const char* arg;
    const char* result;
    bool ok;
  } modified_arg_rows[] =
  {
    {"C ref", "T!", "C ref", true},
    {"C ref", "T^", "C ref", true},
    {"C box", "T!", "C box", true},
    {"C box", "T!", "C ref", false},
    {"C ref", "T ref!", "C ref", false},
    {"C ref", "T ref^", "C ref", false},
    {"C box", "T trn!", "C box", false},
    {"C tag", "T iso!", "C ref", false},
    {"C iso^", "T iso^", "C ref", false}
  };

  for(const auto& row : modified_arg_rows)
  {
    std::string src = std::string("class C\n"
      "trait Base[A: Any #any*, B: Any #any]\n"
      "  fun ref _b(): B\n"
      "  fun ref get(): Any tag => None\n"
      "  fun ref get(): B iftype A <: ") + row.guard + " => _b()\n"
      "class Sub[T: Any #read] is Base[" + row.arg + ", T]\n"
      "  let _v: T\n"
      "  new create(v: T) => _v = v\n"
      "  fun ref _b(): T => _v\n"
      "  fun ref get(): " + row.result + " => C\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.ok)
      DO(test_compile(src.c_str(), "verify"));
    else
      DO(test_expected_errors(src.c_str(), "verify",
        modified_arg_narrow_errs));
  }

  // Single-declaration generic provided methods whose method type parameter
  // constraint narrows to a single capability still match an equivalent
  // interface signature on a generic receiver (`Sub[C] <: SubI[C]`).
  // Also, updating a guarded provided method on a sub-trait must not reject
  // valid narrowed body code (`let y: A ref = x` under `iftype A <: Foo ref`).
  const char* receiver_and_guarded_body_ok =
    "class Foo\n"
    "  var n: U32 = 0\n"
    "class Bar\n"
    "type FooAny is (Foo val | Foo ref)\n"
    "trait Base[A: Any #any, Ignored: Any #any]\n"
    "  fun f[X: (A & (Foo val | Bar ref))](x: X val) => None\n"
    "interface BaseI[A: Any #any, Ignored: Any #any]\n"
    "  fun f[X: (A & (Foo val | Bar ref))](x: X)\n"
    "trait Sub[B: Any #any] is Base[FooAny, B]\n"
    "interface SubI[B: Any #any] is BaseI[FooAny, B]\n"
    "class CheckSub[C: Any #any]\n"
    "  fun check(s: Sub[C]): SubI[C] => s\n"
    "trait GuardedBodyBase[A]\n"
    "  fun g[X: Any val](x: A, k: X val) => None\n"
    "  fun g[X: Any val](x: A, k: X val) iftype A <: Foo ref =>\n"
    "    let y: A ref = x\n"
    "trait GuardedBodySub[B] is GuardedBodyBase[B]\n";

  TearDown();
  SetUp();
  DO(test_compile(receiver_and_guarded_body_ok, "verify"));

  // Merging a runnable specialization with an unreachable (never-holds)
  // specialization whose type parameter capabilities clash still reports the
  // signature clash in either provides order.
  const char* cant_run_decls =
    "trait TRun[P: Any val]\n"
    "  fun k[X: (P & String val), M: Any #read](m: M): U8 => 0\n"
    "  fun k[X: (P & String val), M: Any #read](m: M): U8 iftype P <: U8 => 1\n"
    "trait TCantRun[P: Any val]\n"
    "  fun k[X: (P & String val), M: Any #read](m: M): U8 => 0\n"
    "  fun k[X: (P & String val), M: Any #read](m: M val): U8 "
    "iftype P <: U8 and X <: P => 2\n";

  for(const char* both : {
    "trait TBoth[P: Any val] is (TRun[P] & TCantRun[P])\n",
    "trait TBoth[P: Any val] is (TCantRun[P] & TRun[P])\n"})
  {
    std::string src = std::string(cant_run_decls) + both;
    SCOPED_TRACE(both);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "clashing definitions for method 'k' provided, local disambiguation "
      "required");
  }

  // Unsatisfiable constraints with a singleton syntactic capability set
  // (`X: (String iso & U8 iso)`) do not canonicalize `X iso` to `X`, so
  // merging `X iso` with `X` reports a clash in either provides order.
  const char* unsat_singleton_decls =
    "trait TUnsat1[A: Any #any]\n"
    "  fun f(x: A iso) => None\n"
    "trait TUnsat2[B: Any #any]\n"
    "  fun f(x: B)\n";

  for(const char* sub : {
    "class CUnsat[X: (String iso & U8 iso)] is (TUnsat1[X] & TUnsat2[X])\n",
    "class CUnsat[X: (String iso & U8 iso)] is (TUnsat2[X] & TUnsat1[X])\n"})
  {
    std::string src = std::string(unsat_singleton_decls) + sub;
    SCOPED_TRACE(sub);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "clashing definitions for method 'f' provided, local disambiguation "
      "required");
  }

  // Guarded trait merges preserve guard narrowings for modifier collapsing
  // (`T!` == `T` under `iftype T <: Foo val`) while keeping explicit
  // capabilities (`T iso` != `T` under `iftype T <: Foo iso`) distinct because
  // explicit-capability canonicalization uses declared constraints only.
  const char* guarded_merge_ok =
    "class Foo\n"
    "trait TG1[T: Any #any, B: Foo iso, C: B iso]\n"
    "  fun f(x: T!) iftype T <: Foo val => None\n"
    "  fun f(x: T!) => None\n"
    "trait TG2[T: Any #any, B: Foo iso, C: B iso]\n"
    "  fun f(x: T) iftype T <: Foo val\n"
    "  fun f(x: T!)\n"
    "trait SubOk[T: Any #any, B: Foo iso, C: B iso] is\n"
    "  (TG1[T, B, C] & TG2[T, B, C])\n";

  TearDown();
  SetUp();
  DO(test_compile(guarded_merge_ok, "verify"));

  const char* guarded_explicit_clash =
    "class Foo\n"
    "trait TE1[T: Any #any, B: Foo iso, C: B iso]\n"
    "  fun f(x: T iso) iftype T <: Foo iso => None\n"
    "  fun f(x: T) => None\n"
    "trait TE2[T: Any #any, B: Foo iso, C: B iso]\n"
    "  fun f(x: T) iftype T <: Foo iso\n"
    "  fun f(x: T)\n"
    "trait SubClash[T: Any #any, B: Foo iso, C: B iso] is\n"
    "  (TE1[T, B, C] & TE2[T, B, C])\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(guarded_explicit_clash,
    "clashing definitions for method 'f' provided, local disambiguation "
    "required");

  // Same-alias iftype guards whose syntactic capability forms differ but
  // resolve to the same guard type (`Fn tag` vs `Fn val`, and `Id[T val]` vs
  // `Id[T] val`) match without clashing, while distinct guards (`Id[T val]`
  // vs `Id[T box]`) clash because the provided traits have different `iftype`
  // guard specializations.
  const char* alias_guard_match_ok =
    "type Fn is @{(U8): U8}\n"
    "type Id[X] is X\n"
    "trait GFn1[A]\n"
    "  fun f(): U8 iftype A <: Fn tag => 1\n"
    "  fun f(): U8 => 0\n"
    "trait GFn2[A]\n"
    "  fun f(): U8 iftype A <: Fn val\n"
    "  fun f(): U8\n"
    "trait GFnSub[A] is (GFn1[A] & GFn2[A])\n"
    "trait GId1[A: Any #any, T: Any #any]\n"
    "  fun g(): U8 iftype A <: Id[T val] => 1\n"
    "  fun g(): U8 => 0\n"
    "trait GId2[A: Any #any, T: Any #any]\n"
    "  fun g(): U8 iftype A <: Id[T] val\n"
    "  fun g(): U8\n"
    "trait GIdSub[A: Any #any, T: Any #any] is (GId1[A, T] & GId2[A, T])\n";

  TearDown();
  SetUp();
  DO(test_compile(alias_guard_match_ok, "verify"));

  // Counterfactual for `COMPARE_GUARDS` (`same_alias_guard` fallback during
  // `pass_traits`, before `simplify_inherited_methodgroups` runs): run only
  // `pass_traits` after `"flatten"` and verify each merged methodgroup has 2
  // children (1 default + 1 matched spec) rather than 3 (duplicate specs).
  TearDown();
  SetUp();
  DO(test_compile(alias_guard_match_ok, "flatten"));
  opt.traits_phase = TRAITS_PHASE_VISIT;
  program_push_suppress_cap_canon(program);
  ASSERT_EQ(AST_OK, ast_visit(&program, pass_traits, NULL, &opt, PASS_TRAITS));
  program_pop_suppress_cap_canon(program);
  opt.traits_phase = TRAITS_PHASE_NONE;
  EXPECT_EQ(2u,
    ast_childcount(ast_get(lookup_type("GFnSub"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(2u,
    ast_childcount(ast_get(lookup_type("GIdSub"), stringtab(opt.strtab, "g"))));

  const char* alias_guard_clash_bad =
    "type Id[X] is X\n"
    "trait GIdC1[A: Any #any, T: Any #any]\n"
    "  fun g(): U8 iftype A <: Id[T val] => 1\n"
    "  fun g(): U8 => 0\n"
    "trait GIdC2[A: Any #any, T: Any #any]\n"
    "  fun g(): U8 iftype A <: Id[T box] => 2\n"
    "  fun g(): U8 => 0\n"
    "trait GIdCSub[A: Any #any, T: Any #any] is (GIdC1[A, T] & GIdC2[A, T])\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(alias_guard_clash_bad,
    "provided types have different iftype specializations of method 'g', "
    "local unguarded method and specialization required");
}

TEST_F(TraitsTest, DeferredBodyCheckSurvivesDroppedGuardedClash)
{
  // Dropping a dead iftype specialization that held the entity's only deferred
  // clash must not suppress the deferred missing-body check on other methods.
  const char* src =
    "class Boxed\n"
    "class Other\n"
    "trait T0\n"
    "  fun g(x: None) => None\n"
    "trait T1[A: Any iso] is T0\n"
    "  fun f()\n"
    "  fun g(x: A tag) iftype A <: Other iso => None\n"
    "trait T2[A: Any iso] is T0\n"
    "  fun g(x: A!) iftype A <: Other iso => None\n"
    "class C[B: Boxed iso] is (T1[B] & T2[B])\n";

  TEST_ERRORS_1(src, "no body found for method 'f'");
}


TEST_F(TraitsTest, BodilessRedeclarationHidesParentBodyRejected)
{
  const char* src =
    "trait T1\n"
    "  fun f(): String => \"T1 body\"\n"
    "trait T2 is T1\n"
    "  fun f(): String\n"
    "class C is T2\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  const char* errs[] = {"no body found for method 'f'", NULL};
  DO(test_expected_errors(src, "traits", errs));
  DO(check_error_line(0, 5));
}

TEST_F(TraitsTest, ClassProvidesTwoTraitsWithBodiesRejected)
{
  const char* src =
    "trait T0\n"
    "  fun m0(): String =>\n"
    "    let s = \"a\"\n"
    "    s\n"
    "trait T1\n"
    "  fun m0(): String =>\n"
    "    let s = \"b\"\n"
    "    s\n"
    "class C0 is (T0 & T1)\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "multiple possible bodies for method m0, local disambiguation required",
    NULL
  };
  DO(test_expected_errors(src, "traits", errs));
  DO(check_error_line(0, 9));
}

TEST_F(TraitsTest, ParentTraitsClashOnGetBothOrders)
{
  struct Case
  {
    const char* name;
    const char* decl;
    size_t first_get;
    size_t second_get;
  } const cases[] = {
    {"s1_then_s2", "trait S3 is (S1 & S2)\n", 8, 5},
    {"s2_then_s1", "trait S3 is (S2 & S1)\n", 5, 8}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();

    std::string src =
      "primitive Name\n"
      "  fun apply[X](x: X): String =>\n"
      "    iftype X <: U64 then \"u64\" else \"other\" end\n"
      "trait T0\n"
      "  fun get(): (U64 | None)\n"
      "  fun label(): String => Name(get())\n"
      "trait S1 is T0\n"
      "  fun get(): U64\n"
      "trait S2 is T0\n"
      "trait M\n"
      "  fun mk(): T0 val => object val is S3 fun get(): U64 => 1 end\n"
      "class val C is M\n"
      "  new val create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C.mk().label()\n" +
      std::string(c.decl);

    const char* errs[] = {
      "clashing definitions for method 'get' provided, "
      "local disambiguation required",
      NULL
    };
    DO(test_expected_errors(src.c_str(), "traits", errs));
    DO(check_error_at(0, 16, 19));
    DO(check_info_count(0, 4));
    DO(check_nth_info(0, 0, "provided here", 16, 19));
    DO(check_nth_info(0, 1, "with this definition", c.second_get, 3));
    DO(check_nth_info(0, 2, "and here", 16, 14));
    DO(check_nth_info(0, 3, "with this definition", c.first_get, 3));
  }
}

TEST_F(TraitsTest, StructResultForAnyRefMethodRejected)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "struct S\n"
    "  new create() => None\n"
    "trait T\n"
    "  fun get(): Any ref\n"
    "  fun f(): String =>\n"
    "    match get()\n"
    "    | let b: B ref => \"b\"\n"
    "    else \"o\" end\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun get(): S => S\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 11));
  DO(check_info_count(0, 3));
  DO(check_frame_exact(0,
    "S ref is not a subtype of Any ref: "
    "a struct can't be a subtype of an interface"));
  DO(check_frame_exact(0, "method result S ref is not a subtype of Any ref"));
  DO(check_frame_exact(0,
    "C ref is not a subtype of T ref: "
    "method 'get' has an incompatible signature"));
}

TEST_F(TraitsTest, StructAsTraitTypeArgumentRejected)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "struct S\n"
    "  new create() => None\n"
    "trait T[A: Any ref]\n"
    "  fun get(): A\n"
    "  fun f(): String =>\n"
    "    match get()\n"
    "    | let b: B ref => \"b\"\n"
    "    else \"o\" end\n"
    "class C is T[S]\n"
    "  new create() => None\n"
    "  fun get(): S => S\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  const char* errs[] = {"a struct cannot be used as a type argument", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 11));
}

TEST_F(TraitsTest, InheritedSignatureWithDeferredNonSimpleViewpoint)
{
  const char* ok_cases[] = {
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "  new val create() => None\n"
    "trait T1[T: (A val & TB val)]\n"
    "  fun f(): T->Foo ref => Foo\n"
    "trait T2\n"
    "  fun f(): Foo val\n"
    "trait Both[T: (A val & TB val)] is (T1[T] & T2)\n"
    "class C[T: (A val & TB val)] is T1[T]\n"
    "primitive Use\n"
    "  fun call[T: (A val & TB val)](b: Both[T], c: C[T]): Foo val =>\n"
    "    let x: Foo val = c.f()\n"
    "    b.f()\n",
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "trait T1[X, T: Box[X] ref]\n"
    "  fun f(): T->Foo ref => Foo\n"
    "trait T2\n"
    "  fun f(): Foo ref\n"
    "trait Both[X, T: Box[X] ref] is (T2 & T1[X, T])\n"
    "primitive Use\n"
    "  fun call[X, T: Box[X] ref](b: Both[X, T]): Foo ref => b.f()\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "class Wrap[X]\n"
    "trait T1[T: (A val & TB val)]\n"
    "  fun f(): Wrap[T->Foo ref]\n"
    "trait T2\n"
    "  fun f(): Wrap[Foo val]\n"
    "trait Both[T: (A val & TB val)] is (T1[T] & T2)\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "trait T1\n"
    "  fun f[T: (A val & TB val)](): T->Foo ref\n"
    "trait T2\n"
    "  fun f[T: (A val & TB val)](): Foo val\n"
    "trait Both is (T1 & T2)\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "class Box[X]\n"
    "trait T1[T: (A val & TB val)]\n"
    "  fun f(x: T->Foo ref)\n"
    "  fun g[Y: Box[T->Foo ref] val]()\n"
    "trait T2\n"
    "  fun f(x: Foo val)\n"
    "  fun g[Y: Box[Foo val] val]()\n"
    "trait Both[T: (A val & TB val)] is (T1[T] & T2)\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "trait T1[T: (A val & TB val), X: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[T->Foo ref] val => 1\n"
    "trait T2[X: Any #any*]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Box[Foo val] val\n"
    "trait Both[T: (A val & TB val), X: Any #any*] is (T1[T, X] & T2[X])\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "trait T1[T: (A val & TB val), X: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[T->Foo ref] val => 1\n"
    "class C[T: (A val & TB val), X: Any #any*] is T1[T, X]\n"
    "  fun f(): U8 iftype X <: Box[Foo val] val => 2\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "type Id[Z] is Z\n"
    "trait T1[T: (A val & TB val), X: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[Id[T->Foo ref]] val => 1\n"
    "trait T2[X: Any #any*]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Box[Foo val] val\n"
    "trait Both[T: (A val & TB val), X: Any #any*] is (T1[T, X] & T2[X])\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "type ViewFoo[L: A #read] is L->Foo ref\n"
    "trait T1[T: (A val & TB val), X: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[ViewFoo[T]] val => 1\n"
    "trait T2[X: Any #any*]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Box[Foo val] val\n"
    "trait BothView[X: Any #any*] is (T1[A val, X] & T2[X])\n",
    "trait TB\n"
    "class A is TB\n"
    "class Box\n"
    "class Foo\n"
    "  new iso create() => None\n"
    "trait Base[L: Box #read]\n"
    "  fun f(): L->Foo ref => Foo\n"
    "class Sub[T: (A val & TB val)] is Base[T->Box ref]\n"
    "primitive Use\n"
    "  fun call[T: (A val & TB val)](s: Sub[T]): Foo val => s.f()\n",
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "trait T1[B: A #read]\n"
    "  fun f[V: B](): V->Foo ref\n"
    "trait T2[B: (A ref & TB ref)]\n"
    "  fun f[V: B](): Foo ref\n"
    "trait Both[T: (A ref & TB ref)] is (T1[T] & T2[T])\n",
  };

  for(const char* src : ok_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src);
  }

  const char* clash_cases[] = {
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T1[U: (Key val & Boxed val)]\n"
    "  fun f(): U->Foo ref\n"
    "trait T2\n"
    "  fun f(): Foo val\n"
    "trait Both[U: (Key val & Boxed val)] is (T1[U] & T2)\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Wrap[X]\n"
    "trait T1[U: (Key val & Boxed val)]\n"
    "  fun f(): Wrap[U->Foo ref]\n"
    "trait T2\n"
    "  fun f(): Wrap[Foo val]\n"
    "trait Both[U: (Key val & Boxed val)] is (T1[U] & T2)\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T1\n"
    "  fun f[U: (Key val & Boxed val)](): U->Foo ref\n"
    "trait T2\n"
    "  fun f[U: (Key val & Boxed val)](): Foo val\n"
    "trait Both is (T1 & T2)\n",
    "class W[X]\n"
    "interface GrowTwo[X]\n"
    "  fun f(): GrowTwo[W[X]]\n"
    "interface GrowThree[X]\n"
    "  fun f(): GrowThree[W[X]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "trait T1[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val)]\n"
    "  fun f(): B->Foo ref\n"
    "trait T2\n"
    "  fun f(): Foo val\n"
    "trait Both[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val)]\n"
    "  is (T1[A, B] & T2)\n",
  };

  const char* clash_errs[] = {
    "clashing definitions for method 'f' provided, "
    "local disambiguation required",
    NULL
  };

  for(const char* src : clash_cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src, "traits", clash_errs));
  }

  const char* guard_clash =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "trait T1[U: (Key val & Boxed val), X: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[U->Foo ref] val => 1\n"
    "trait T2[X: Any #any*]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Box[Foo val] val\n"
    "trait Both[U: (Key val & Boxed val), X: Any #any*]\n"
    "  is (T1[U, X] & T2[X])\n";

  const char* guard_errs[] = {
    "provided types have different iftype specializations of method 'f'",
    NULL
  };
  TearDown();
  SetUp();
  DO(test_expected_errors(guard_clash, "traits", guard_errs));

  const char* alias_guard_clash =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "type Id[Z] is Z\n"
    "trait T1[U: (Key val & Boxed val), X: Any #any*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype X <: Box[Id[U->Foo ref]] val => 1\n"
    "trait T2[X: Any #any*]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype X <: Box[Foo val] val\n"
    "trait Both[U: (Key val & Boxed val), X: Any #any*]\n"
    "  is (T1[U, X] & T2[X])\n";

  TearDown();
  SetUp();
  DO(test_expected_errors(alias_guard_clash, "traits", guard_errs));

  const char* constructable_clash =
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "interface val Make\n"
    "  new val create()\n"
    "trait T1[T: (A val & TB val), X: Any val]\n"
    "  fun f[M: X](m: M): T->Foo ref\n"
    "trait T2\n"
    "  fun f[M: Make val](m: M): Foo val\n"
    "trait Both[T: (A val & TB val)] is (T1[T, Make val] & T2)\n";

  TearDown();
  SetUp();
  DO(test_expected_error_with_frame(constructable_clash, "traits",
    "clashing definitions for method 'f' provided, "
    "local disambiguation required",
    "a method type parameter has a constructable constraint in one "
    "definition and not the other"));

  const char* cant_run_ok =
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "  new val create() => None\n"
    "trait T1[P: Any val]\n"
    "  fun f[X: P](): Any val => Foo\n"
    "  fun f[X: P](): Foo val iftype P <: U8 and X <: String => Foo\n"
    "trait T2[T: (A val & TB val), P: Any val]\n"
    "  fun f[X: P](): Any val => Foo\n"
    "  fun f[X: P](): T->Foo ref iftype P <: U8 and X <: String => Foo\n"
    "trait Both[T: (A val & TB val), P: Any val] is (T1[P] & T2[T, P])\n";

  TearDown();
  SetUp();
  TEST_COMPILE(cant_run_ok);

  const char* cant_run_clash =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "  new val create() => None\n"
    "trait T1[P: Any val]\n"
    "  fun f[X: P](): Any val => Foo\n"
    "  fun f[X: P](): Foo val iftype P <: U8 and X <: String => Foo\n"
    "trait T2[U: (Key val & Boxed val), P: Any val]\n"
    "  fun f[X: P](): Any val => Foo\n"
    "  fun f[X: P](): U->Foo ref iftype P <: U8 and X <: String => Foo\n"
    "trait Both[U: (Key val & Boxed val), P: Any val] is (T1[P] & T2[U, P])\n";

  TearDown();
  SetUp();
  DO(test_expected_errors(cant_run_clash, "traits", clash_errs));

  const char* asym_cant_run_ok_decls =
    "trait TB\n"
    "class A is TB\n"
    "class C\n"
    "class Foo\n"
    "  new val create() => None\n"
    "trait TRun[P: Any #any, Q: Any #any, D: Any #any]\n"
    "  fun f[M: (P & Q)](): (U8 | Foo val)\n"
    "  fun f[M: (P & Q)](): U8 iftype P <: Q => 1\n"
    "  fun f[M: (P & Q)](): Foo val iftype D <: Any #any => Foo\n"
    "trait TCantRun[T: (A val & TB val), P: Any #any, Q: Any #any,\n"
    "  D: Any #any]\n"
    "  fun f[M: (P & Q)](): (U8 | Foo val)\n"
    "  fun f[M: (P & Q)](): U8 iftype P <: Q => 1\n"
    "  fun f[M: (P & Q)](): T->Foo ref iftype M <: P => Foo\n";

  for(const char* both : {
    "trait Both[T: (A val & TB val), Z: C #read, W: C #read, D: Any #any]\n"
    "  is (TRun[Z, W, D] & TCantRun[T, Z, W, D])\n",
    "trait Both[T: (A val & TB val), Z: C #read, W: C #read, D: Any #any]\n"
    "  is (TCantRun[T, Z, W, D] & TRun[Z, W, D])\n"})
  {
    std::string src = std::string(asym_cant_run_ok_decls) + both;
    SCOPED_TRACE(both);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  const char* asym_cant_run_clash_decls =
    "class Key\n"
    "class Boxed\n"
    "class C\n"
    "class Foo\n"
    "  new val create() => None\n"
    "trait TRun[P: Any #any, Q: Any #any, D: Any #any]\n"
    "  fun f[M: (P & Q)](): (U8 | Foo val)\n"
    "  fun f[M: (P & Q)](): U8 iftype P <: Q => 1\n"
    "  fun f[M: (P & Q)](): Foo val iftype D <: Any #any => Foo\n"
    "trait TCantRun[U: (Key val & Boxed val), P: Any #any, Q: Any #any,\n"
    "  D: Any #any]\n"
    "  fun f[M: (P & Q)](): (U8 | Foo val)\n"
    "  fun f[M: (P & Q)](): U8 iftype P <: Q => 1\n"
    "  fun f[M: (P & Q)](): U->Foo ref iftype M <: P => Foo\n";

  for(const char* both : {
    "trait Both[U: (Key val & Boxed val), Z: C #read, W: C #read,\n"
    "  D: Any #any] is (TRun[Z, W, D] & TCantRun[U, Z, W, D])\n",
    "trait Both[U: (Key val & Boxed val), Z: C #read, W: C #read,\n"
    "  D: Any #any] is (TCantRun[U, Z, W, D] & TRun[Z, W, D])\n"})
  {
    std::string src = std::string(asym_cant_run_clash_decls) + both;
    SCOPED_TRACE(both);
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "traits", clash_errs));
  }

  const char* prim_this_guard_clash =
    "class Foo\n"
    "class Box[X]\n"
    "trait T1\n"
    "  fun f[X: Any #any](): U8 => 0\n"
    "  fun f[X: Any #any](): U8 iftype X <: Box[this->Foo ref] val => 1\n"
    "trait T2\n"
    "  fun f[X: Any #any](): U8 => 0\n"
    "  fun f[X: Any #any](): U8 iftype X <: Box[this->Foo box] val => 2\n"
    "primitive P is (T1 & T2)\n"
    "  fun f[X: Any #any](): U8 => 0\n";

  TearDown();
  SetUp();
  DO(test_expected_errors(prim_this_guard_clash, "traits", guard_errs));

  const char* prim_this_sig_clash =
    "class Foo\n"
    "trait T1\n"
    "  fun f(x: this->(box->Foo ref)) => None\n"
    "trait T2\n"
    "  fun f(x: this->Foo ref) => None\n"
    "primitive P is (T1 & T2)\n";

  TearDown();
  SetUp();
  DO(test_expected_errors(prim_this_sig_clash, "traits", clash_errs));
}

// T3 inherits two specializations. It's an error if their guards are different,
// or if ponyc can't tell whether they are. The guards name aliases that put a
// generic lambda type inside a copy of itself.
TEST_F(TraitsTest, InheritedIftypeGuardsWithGenericLambdaInsideItself)
{
  const char* different = "provided types have different iftype "
    "specializations of method 'f', local unguarded method and specialization "
    "required";
  const char* undecided =
    "cannot decide iftype specialization guard for inherited method 'f'";

  const struct { const char* aliases; const char* a; const char* b;
    const char* error; } rows[] =
  {
    // In the first of these, Z isn't used. In the second, the two unions for Z
    // have the same members in another order. In the third, Z is used and is
    // different.
    {"type R[X, Z] is (None | {[Y](Y): Array[R[Y, Z]]})\n",
      "R[U8, U16]", "R[U8, String]", NULL},
    {"type R[X, Z] is (None | {[Y](Y, Z): Array[R[Y, Z]]})\n",
      "R[U8, (U8 | U16)]", "R[U8, (U16 | U8)]", NULL},
    {"type R[X, Z] is (None | {[Y](Y, Z): Array[R[Y, Z]]})\n",
      "R[U8, U16]", "R[U8, String]", different},

    // ponyc can't compare the two type arguments that have an S in them, but
    // doesn't need to: the first three aliases don't use them, and the last one
    // has another difference.
    {"type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type R[X] is Array[U8]\n",
      "R[S[U8, U16]]", "R[S[U8, String]]", NULL},
    {"type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type R[X] is (None | Array[R[X]])\n",
      "R[S[U8, U16]]", "R[S[U8, String]]", NULL},
    {"type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type R[X, Z] is (None | {[Y](Y): Array[R[Y, Z]]})\n",
      "R[U8, S[U8, U16]]", "R[U8, S[U8, String]]", NULL},
    {"type S[X: Any val, Z] is (None | {[Y: X](Y): Array[S[Y, Z]]})\n"
      "type R[X, W] is (None | Array[(W, R[X, W])])\n",
      "R[S[U8, U16], U8]", "R[S[U8, String], U16]", different},

    // One of the two is opened by hand.
    {"type R[X, Z] is (None | {[Y](Y): Array[R[Y, Z]]})\n", "R[U8, U16]",
      "(None | {[Y](Y): Array[(None | {[W](W): Array[R[W, U16]]})]})", NULL},

    // From the second lambda type on, X is the Y of the one around it.
    {"type R[X] is (None | {[Y](X, Y): Array[R[Y]]})\n"
      "type S[X] is (None | {[Y](X, Y): Array[S[Y]]})\n",
      "R[U8]", "S[U8]", NULL},

    // S has its two parameters in the other order.
    {"type R[X] is (None | {[Y](X, Y): Array[R[Y]]})\n"
      "type S[X] is (None | {[Y](Y, X): Array[S[Y]]})\n",
      "{[Q](Q): R[Q]}", "{[Q](Q): S[Q]}", different},

    // R passes the Y and the W of its lambda type on in the other order. In the
    // second of these, S doesn't.
    {"type R[A, B] is (None | {[Y, W](Y, W, A): Array[R[W, Y]]})\n"
      "type S[A, B] is (None | {[Y, W](Y, W, A): Array[S[W, Y]]})\n",
      "R[U8, U8]", "S[U8, U16]", NULL},
    {"type R[A, B] is (None | {[Y, W](Y, W, A): Array[R[W, Y]]})\n"
      "type S[A, B] is (None | {[Y, W](Y, W, A): Array[S[Y, W]]})\n",
      "R[U8, U8]", "S[U8, U8]", different},

    // The first difference is two lambda types further in: a Y and a W. Until
    // then, both aliases have the Q in the same place.
    {"type R[A, B] is (None | {[Y, W](A): Array[R[B, Y]]})\n"
      "type S[A, B] is (None | {[Y, W](A): Array[S[B, W]]})\n",
      "{[Q](Q): R[Q, Q]}", "{[Q](Q): S[Q, Q]}", different},

    // F, a type parameter of the trait, only stands for itself. After two
    // openings, the first R has a Y where S has the F. The second R and S have
    // the same type parameters at each opening.
    {"type R[A, B, Z] is "
      "(None | {[Y: Mk val](A): Array[R[B, Y, Z]]})\n"
      "type S[A, B, C, Z] is "
      "(None | {[Y: Mk val](C): Array[S[B, Y, C, Z]]})\n",
      "{[Q](Q): R[F, F, Q]}", "{[Q](Q): S[F, F, F, Q]}", different},
    {"type R[A, B, Z] is "
      "(None | {[Y: Mk val](A): Array[R[B, Y, Z]]})\n"
      "type S[A, B, C, Z] is "
      "(None | {[Y: Mk val](A): Array[S[B, Y, C, Z]]})\n",
      "{[Q](Q): R[F, F, Q]}", "{[Q](Q): S[F, F, F, Q]}", NULL},

    // F and G are both type parameters of the trait. R and S swap them at each
    // opening. In the second lambda type, R has a G where S has an F.
    {"type R[A, B, Z] is (None | {[Y](A, Y): Array[R[B, A, Z]]})\n"
      "type S[A, B, C, Z] is (None | {[Y](C, Y): Array[S[B, A, C, Z]]})\n",
      "{[Q](Q): R[F, G, Q]}", "{[Q](Q): S[F, G, F, Q]}", different},

    // Each E names the one before it twice, so the work doubles at each E if
    // what was found for the first one isn't used for the second.
    {"type E0[X, Z] is Array[R[X, Z]]\n"
      "type E1[X, Z] is (E0[X, Z], E0[X, Z])\n"
      "type E2[X, Z] is (E1[X, Z], E1[X, Z])\n"
      "type E3[X, Z] is (E2[X, Z], E2[X, Z])\n"
      "type E4[X, Z] is (E3[X, Z], E3[X, Z])\n"
      "type E5[X, Z] is (E4[X, Z], E4[X, Z])\n"
      "type E6[X, Z] is (E5[X, Z], E5[X, Z])\n"
      "type E7[X, Z] is (E6[X, Z], E6[X, Z])\n"
      "type E8[X, Z] is (E7[X, Z], E7[X, Z])\n"
      "type E9[X, Z] is (E8[X, Z], E8[X, Z])\n"
      "type E10[X, Z] is (E9[X, Z], E9[X, Z])\n"
      "type E11[X, Z] is (E10[X, Z], E10[X, Z])\n"
      "type E12[X, Z] is (E11[X, Z], E11[X, Z])\n"
      "type R[X, Z] is (None | {[Y](Y): E12[Y, Z]})\n",
      "R[U8, U16]", "R[U8, String]", NULL},

    // An alias that isn't recursive. Ph drops its type argument, so the inner
    // lambda type can name Y and still be the same type as one that doesn't.
    {"type Ph[Z] is U8\n"
      "type L[X] is {[Y](Y, U8): X}\n",
      "L[L[U8]]", "{[Y](Y, U8): {[Z](Z, Ph[Y]): U8}}", NULL},
    {"type Ph[Z] is U8\n"
      "type L[X] is {[Y](Y, U8): X}\n",
      "L[L[U8]]", "{[Y](Y, U8): {[Z](Y, Ph[Y]): U8}}", different},

    // K[Y] and J[V] are the same type if the V is that of the outer M, but not
    // if it's that of the inner one.
    {"type K[X] is (X | None)\n"
      "type J[X] is (None | X)\n"
      "type M[X] is {[V](U8): (J[V], X)}\n",
      "{[Y](U8): (K[Y], {[Q](U8): (K[Y], U8)})}", "M[M[U8]]", different},
    {"type K[X] is (X | None)\n"
      "type J[X] is (None | X)\n"
      "type M[X] is {[V](U8): (J[V], X)}\n",
      "{[Y](U8): (K[Y], {[Q](U8): (K[Q], U8)})}", "M[M[U8]]", NULL},

    // RA and RB differ only in their last element. QA and QB differ only
    // because they lead to RA and RB. So QA and QB must not count as the same
    // type in these unions, whichever member comes first.
    {"type RA[X] is (None | (X, Array[QA[X]], U8))\n"
      "type QA[X] is (None | (X, Array[RA[X]]))\n"
      "type RB[X] is (None | (X, Array[QB[X]], U16))\n"
      "type QB[X] is (None | (X, Array[RB[X]]))\n",
      "{[Y](Y): (Array[RA[Y]] | Array[RB[Y]] | Array[QA[Y]])}",
      "{[Y](Y): (Array[RB[Y]] | Array[RA[Y]] | Array[QB[Y]])}", different},
    {"type RA[X] is (None | (X, Array[QA[X]], U8))\n"
      "type QA[X] is (None | (X, Array[RA[X]]))\n"
      "type RB[X] is (None | (X, Array[QB[X]], U16))\n"
      "type QB[X] is (None | (X, Array[RB[X]]))\n",
      "{[Y](Y): (Array[QA[Y]] | Array[RB[Y]] | Array[RA[Y]])}",
      "{[Y](Y): (Array[QB[Y]] | Array[RA[Y]] | Array[RB[Y]])}", different},

    // Two aliases lead to each other.
    {"type R[X, Z] is (None | {[Y](Y): Array[S[Y, Z]]})\n"
      "type S[X, Z] is (U8 | {[Y](Y, X): Array[R[Y, Z]]})\n",
      "R[U8, U16]", "R[U8, String]", NULL},

    // The constraints have to match too: R[W, Z] names only W, but the
    // constraint of W names Y.
    {"type R[X, Z] is "
      "(None | {[Y: Any val, W: Array[Y] val](Y, W): Array[R[W, Z]]})\n",
      "R[U8, U16]", "R[U8, String]", NULL},

    // A type parameter with the constraint (X | X) is never constructable. One
    // with the constraint X is if the type argument for X is: K is, and N
    // isn't.
    {"type R[X: Mk val] is (None | {[W: X, K: Mk val](W): Array[R[K]]})\n"
      "type S[X: Mk val] is "
      "(None | {[W: (X | X), K: Mk val](W): Array[S[K]]})\n",
      "{[N: (Mk val | Mk val)](N): R[N]}",
      "{[N: (Mk val | Mk val)](N): S[N]}", different},

    // The Q of the first lambda type and the Y of a later one have different
    // constraints, and so different capabilities. For a val, Q! is the same as
    // Q, but for an iso, Y! isn't Y.
    {"type R[A, B] is (None | {[Y: Any iso](A!): Array[R[B, Y]]})\n"
      "type S[A, B] is (None | {[Y: Any iso](A): Array[S[B, Y]]})\n",
      "{[Q: Any val](Q): R[Q, Q]}", "{[Q: Any val](Q): S[Q, Q]}", different},

    // Two openings in, only the `!` or the viewpoint tells the Y of R from the
    // Y of S.
    {"type R[A, B] is (None | {[Y: Any iso](A): Array[R[B, Y!]]})\n"
      "type S[A, B] is (None | {[Y: Any iso](A): Array[S[B, Y]]})\n",
      "{[Q: Any iso, P: Any iso](Q): R[Q, P]}",
      "{[Q: Any iso, P: Any iso](Q): S[Q, P]}", different},
    {"type R[A, B] is (None | {[Y: Any ref](A): Array[R[B, box->Y]]})\n"
      "type S[A, B] is (None | {[Y: Any ref](A): Array[S[B, Y]]})\n",
      "{[Q: Any ref, P: Any ref](Q): R[Q, P]}",
      "{[Q: Any ref, P: Any ref](Q): S[Q, P]}", different},

    // Y is constructable, because the type argument for X is C. So is the W of
    // L2[Y]. The W of L3[Y] never is, because its constraint is a union.
    {"primitive C\n"
      "type L2[V: Any val] is {[W: V](W): U8}\n"
      "type L[X: Any val] is {[Y: X](L2[Y]): U8}\n",
      "L[C]", "{[Y: C](L2[Y]): U8}", NULL},
    {"primitive C\n"
      "type L2[V: Any val] is {[W: V](W): U8}\n"
      "type L3[V: Any val] is {[W: (V | V)](W): U8}\n"
      "type L[X: Any val] is {[Y: X](L2[Y]): U8}\n",
      "L[C]", "{[Y: C](L3[Y]): U8}", different},

    // A Twice[C] is a C, but a type parameter with the constraint Twice[C]
    // isn't constructable, because that's a union.
    {"primitive C\n"
      "type Twice[X] is (X | X)\n"
      "type R[X: Any val] is (None | {[W: X](W): Array[R[X]]})\n",
      "R[Twice[C]]", "R[C]", different},

    // Each Y has the one before it as its constraint, so no two are the same,
    // and the comparison doesn't end by itself.
    {"type R[X: Any val, Z] is (None | {[Y: X](Y): Array[R[Y, Z]]})\n",
      "R[U8, U16]", "R[U8, String]", undecided},

    // The type argument for X gets larger each time.
    {"type R[X, Z] is (None | {[Y](Y, X): Array[R[(X, Y), Z]]})\n",
      "R[U8, U16]", "R[U8, String]", undecided}
  };

  for(const auto& row : rows)
  {
    for(bool swap : {false, true})
    {
      std::string src = std::string("trait val Mk\n"
        "  new val create()\n") + row.aliases +
        "trait T1[F: Mk val, G: Mk val]\n"
        "  fun f[A: Any #any](): U8\n"
        "  fun f[A: Any #any](): U8 iftype A <: " + (swap ? row.b : row.a) +
        "\n"
        "trait T2[F: Mk val, G: Mk val]\n"
        "  fun f[A: Any #any](): U8\n"
        "  fun f[A: Any #any](): U8 iftype A <: " + (swap ? row.a : row.b) +
        "\n"
        "trait T3[F: Mk val, G: Mk val] is (T1[F, G] & T2[F, G])\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(row.error == NULL)
      {
        DO(test_compile(src.c_str(), "traits"));
      } else {
        const char* errs[] = {row.error, NULL};
        DO(test_expected_errors(src.c_str(), "traits", errs));
      }
    }
  }
}

TEST_F(TraitsTest, InheritedIftypeGuardsWithManyNestedGenericLambdas)
{
  // Each L and each M has the one before it more than once, inside new lambda
  // types. The work multiplies at each level if what was found for the first
  // one isn't used for the others. That's also so for M, where the two types
  // differ, because only M uses its Z.
  std::string aliases = "type L0[X, Z] is (X | None)\n"
    "type M0[X, Z] is (X, Z)\n";

  for(int i = 1; i <= 20; i++)
  {
    std::string n = std::to_string(i);
    std::string before = std::to_string(i - 1);
    aliases += "type L" + n + "[X, Z] is {[Y](Y): (L" + before + "[X, Z], L" +
      before + "[Y, Z])}\n";
    aliases += "type M" + n + "[X, Z] is {[Y](Y): (Array[(M" + before +
      "[Y, Z], U8)] | Array[(M" + before + "[Y, Z], U16)])}\n";
  }

  for(bool same : {true, false})
  {
    std::string name = same ? "L20" : "M20";
    std::string src = aliases +
      "trait T1\n"
      "  fun f[A: Any #any](): U8\n"
      "  fun f[A: Any #any](): U8 iftype A <: " + name + "[U8, U16]\n"
      "trait T2\n"
      "  fun f[A: Any #any](): U8\n"
      "  fun f[A: Any #any](): U8 iftype A <: " + name + "[U8, String]\n"
      "trait T3 is (T1 & T2)\n";
    SCOPED_TRACE(name);
    TearDown();
    SetUp();

    if(same)
    {
      DO(test_compile(src.c_str(), "traits"));
    } else {
      const char* errs[] = {"provided types have different iftype "
        "specializations of method 'f'", NULL};
      DO(test_expected_errors(src.c_str(), "traits", errs));
    }
  }
}

TEST_F(TraitsTest, InheritedIftypeGuardsWithManyTypeParametersInAUnion)
{
  // The unions have the same members in the opposite order. The type parameters
  // in them only differ at the end of a chain of constraints, so ponyc finds
  // many pairs that differ and are hard to tell apart. Looking for a pair in
  // those must not use up the work for comparing the types. It also must not
  // stop ponyc from using what it found for types outside of the lambda type:
  // each A and each B has the one before it twice.
  const char* types[] = {"U8", "U16", "U32", "U64"};
  std::string params;
  std::string forward;
  std::string backward;
  std::string aliases = "type A0[X] is (X | None)\n"
    "type B0[X] is (None | X)\n";

  for(int i = 1; i <= 24; i++)
  {
    std::string n = std::to_string(i);
    std::string before = std::to_string(i - 1);

    for(const char* t : {"A", "B"})
      aliases += "type " + (t + n) + "[X] is (" + (t + before) + "[X], " +
        (t + before) + "[X])\n";
  }

  for(int i = 0; i < 16; i++)
  {
    std::string name = "Y" + std::to_string(i) + "N";
    params += name + "0: K[" + types[i / 4] + ", " + types[i % 4] + "], ";

    for(int j = 1; j <= 8; j++)
      params += name + std::to_string(j) + ": K[" + name +
        std::to_string(j - 1) + ", U8], ";

    forward += "P[" + name + "8] | ";
    backward = " | P[" + name + "8]" + backward;
  }

  std::string src = aliases +
    "class val K[A, B]\n"
    "class Two[X: Any #any, Y: Any #any]\n"
    "type P[X] is Array[X]\n"
    "trait T1\n"
    "  fun f[A: Any #any](): U8\n"
    "  fun f[A: Any #any](): U8 iftype A <:\n"
    "    Two[{[" + params + "Q](Q, (" + forward + "None)): U8}, A24[U8]]\n"
    "trait T2\n"
    "  fun f[A: Any #any](): U8\n"
    "  fun f[A: Any #any](): U8 iftype A <:\n"
    "    Two[{[" + params + "Q](Q, (None" + backward + ")): U8}, B24[U8]]\n"
    "trait T3 is (T1 & T2)\n";
  DO(test_compile(src.c_str(), "traits"));
}

TEST_F(TraitsTest, InheritedIftypeGuardsWithAliasThatRotatesTypeParameters)
{
  // R and S get back to the first type arguments after 32 openings. The type
  // parameters only differ at the end of a chain of constraints, and following
  // those for every pair of openings is too much work. ponyc doesn't need to:
  // all openings are inside the same generic lambda type. The T of the second
  // body also names the type parameter of a new one at each opening.
  const char* types[] = {"U8", "U16", "U32", "U64", "I8", "I16"};
  std::string params;
  std::string args;
  std::string declared = "X0";
  std::string rotated;

  for(int i = 0; i < 32; i++)
  {
    std::string n = std::to_string(i);
    std::string name = "Y" + n + "N";
    params += name + "0: K[" + types[i / 6] + ", " + types[i % 6] + "], ";

    for(int j = 1; j <= 8; j++)
      params += name + std::to_string(j) + ": K[" + name +
        std::to_string(j - 1) + ", U8], ";

    args += ((i > 0) ? ", " : "") + name + "8";

    if(i > 0)
    {
      declared += ", X" + n;
      rotated += "X" + n + ", ";
    }
  }

  struct { const char* start; const char* end; } bodies[] =
  {
    {"{(X0): Array[", "]}"},
    {"{[Y](X0): T[Y, ", "]}"}
  };

  for(const auto& body : bodies)
  {
    std::string src =
      "class val K[A, B]\n"
      "type T[A, B] is (A, Array[B])\n";

    for(std::string alias : {"R", "S"})
      src += "type " + alias + "[" + declared + "] is (None | " + body.start +
        alias + "[" + rotated + "X0]" + body.end + ")\n";

    src +=
      "trait T1\n"
      "  fun f[A: Any #any](): U8\n"
      "  fun f[A: Any #any](): U8 iftype A <:\n"
      "    {[" + params + "Q](Q): R[" + args + "]}\n"
      "trait T2\n"
      "  fun f[A: Any #any](): U8\n"
      "  fun f[A: Any #any](): U8 iftype A <:\n"
      "    {[" + params + "Q](Q): S[" + args + "]}\n"
      "trait T3 is (T1 & T2)\n";
    SCOPED_TRACE(body.start);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "traits"));
  }
}

TEST_F(TraitsTest, InheritedIftypeConstraintsWithGenericLambdaInsideItself)
{
  // The constraints of the two methods are different, because the alias uses Z.
  const char* src =
    "type R[X, Z] is (None | {[Y](Y, Z): Array[R[Y, Z]]})\n"
    "trait T1\n"
    "  fun f[A: R[U8, U16]](): U8\n"
    "  fun f[A: R[U8, U16]](): U8 iftype A <: None\n"
    "trait T2\n"
    "  fun f[A: R[U8, String]](): U8\n"
    "  fun f[A: R[U8, String]](): U8 iftype A <: None\n"
    "trait T3 is (T1 & T2)";

  const char* errs[] = {"provided types have different iftype specializations "
    "of method 'f', local unguarded method and specialization required", NULL};
  DO(test_expected_errors(src, "traits", errs));
}

TEST_F(TraitsTest, InheritedIftypeGuardsWithViewpointThatChangesNothing)
{
  // `As[iso->Q]` puts a `!` on the whole viewpoint. `(iso->Q)!` is a syntax
  // error.
  struct { const char* params; const char* a; const char* b; bool same; }
    rows[] =
  {
    {"Q: Any val", "Q", "val->Q", true},
    {"Q: Any val", "Q", "box->Q", true},
    {"Q: Any val", "val->Q", "box->Q", true},
    {"Q: Any tag", "Q", "box->Q", true},
    {"Q: Any #share", "Q", "val->Q", true},
    {"Q: Any box", "Q", "box->Q", true},
    {"Q: Any iso", "Q", "iso->Q", true},
    {"Q: Any trn", "Q", "trn->Q", true},
    {"Q: Any val, T: Boxed #read", "Q", "T->Q", true},
    {"Q: Any #send, T: Boxed iso", "Q", "T->Q", true},
    {"Q: (Boxed val | String val)", "Q", "box->Q", true},

    {"Q: Any val, T: Boxed #read", "Q", "T->(val->Q)", true},
    {"Q: Any ref", "val->Q", "box->(val->Q)", true},
    {"Q: Any val", "Q", "val->Same[Q]", true},
    {"Q: Any val, T: Boxed #read", "Q", "Same[T]->Q", true},
    {"Q: Any val", "(Q | None)", "(val->Q | None)", true},
    {"Q: Any val", "(Q, U8)", "(val->Q, U8)", true},
    {"Q: Any val", "{(Q): Q}", "{(val->Q): box->Q}", true},
    {"Q: Any val", "{[Z: Array[Q]](Z)}", "{[Z: Array[val->Q]](Z)}", true},

    // A viewpoint that names a type parameter of a lambda type counts, because
    // it can change which calls are valid. One that only names Q doesn't. A
    // call can infer Z from `Array[Z]`, but not from `Array[val->Z]`.
    {"Q: Any val", "{[Z: Any val](Z)}", "{[Z: Any val](val->Z)}", false},
    {"Q: Any val", "{[Z: Any val](Array[Z])}",
      "{[Z: Any val](Array[val->Z])}", false},
    {"Q: Any val", "{[Z: Any val]((Z, Z))}",
      "{[Z: Any val]((Z, val->Z))}", false},
    {"Q: Any val", "{[Z: Any val](): Z}", "{[Z: Any val](): val->Z}", false},
    {"Q: Any val", "{[Z: Any val]({(Z)})}", "{[Z: Any val]({(val->Z)})}",
      false},
    // A call can give `[]` a type from `Array[Q]`, but not from `Array[Z->Q]`.
    {"Q: Any val", "{[Z: Boxed #read](Z, (Array[Q] | None))}",
      "{[Z: Boxed #read](Z, (Array[Z->Q] | None))}", false},
    {"Q: Any val", "{[Z: Any val](Z, Q)}", "{[Z: Any val](Z, val->Q)}", true},

    // The `!` still counts: `Q!` is a tag for an iso, and a box for a trn.
    {"Q: Any iso", "Q!", "As[iso->Q]", true},
    {"Q: Any trn", "Q!", "As[trn->Q]", true},
    {"Q: Any iso", "Q", "As[iso->Q]", false},
    {"Q: Any trn", "Q", "As[trn->Q]", false},

    // So does the `^`.
    {"Q: Any iso", "{(): Q^}", "{(): Eph[iso->Q]}", true},
    {"Q: Any iso", "{(): Q}", "{(): Eph[iso->Q]}", false},

    // The viewpoint changes at least one capability.
    {"Q: Any ref", "Q", "box->Q", false},
    {"Q: Any iso", "Q", "val->Q", false},
    {"Q: Any trn", "Q", "box->Q", false},
    {"Q: Any #read", "Q", "val->Q", false},
    {"Q: Any #send", "Q", "val->Q", false},
    {"Q: Any #any", "Q", "box->Q", false},
    {"Q: Any ref, T: Boxed #read", "Q", "T->Q", false},
    {"Q: NonEmpty trn, T: Boxed iso", "{(): Q^}", "{(): T^->Q^}", false},

    // A `trn^` left side makes the elements of a `trn` tuple `val`. A type
    // argument for `Q: NonEmpty trn` can't be a tuple.
    {"Q: Any trn, T: Boxed trn", "{(): Q^}", "{(): T^->Q^}", false},
    {"B: Any trn, Q: B, T: Boxed trn", "{(): Q^}", "{(): T^->Q^}", false},
    {"Q: NonEmpty trn, T: Boxed trn", "{(): Q^}", "{(): T^->Q^}", true},
    {"Q: NonEmpty trn, T: Boxed trn", "{(): (Q^, U8)}", "{(): T^->(Q^, U8)}",
      true},
    {"Q: Any iso, T: Boxed iso", "{(): Q^}", "{(): T^->Q^}", true}
  };

  for(const auto& row : rows)
  {
    std::string params = row.params;
    std::string names;

    for(const char* name : {"B", "Q", "T"})
    {
      if(params.find(std::string(name) + ": ") != std::string::npos)
        names += (names.empty() ? "" : ", ") + std::string(name);
    }

    for(bool in_method : {false, true})
    {
      std::string of_trait = in_method ? "" : ("[" + params + "]");
      std::string of_method = in_method ? (params + ", ") : "";
      std::string args = in_method ? "" : ("[" + names + "]");

      for(bool swap : {false, true})
      {
        std::string first = swap ? row.b : row.a;
        std::string second = swap ? row.a : row.b;
        std::string src =
          "class Boxed\n"
          "interface NonEmpty\n"
          "  fun g()\n"
          "type As[X: Any #any] is X!\n"
          "type Eph[X: Any #any] is X^\n"
          "type Same[X: Any #any] is X\n"
          "trait T1" + of_trait + "\n"
          "  fun f[" + of_method + "A: Any #any](): U8\n"
          "  fun f[" + of_method + "A: Any #any](): U8\n"
          "    iftype A <: Array[" + first + "]\n"
          "trait T2" + of_trait + "\n"
          "  fun f[" + of_method + "A: Any #any](): U8\n"
          "  fun f[" + of_method + "A: Any #any](): U8\n"
          "    iftype A <: Array[" + second + "]\n"
          "trait T3" + of_trait + " is (T1" + args + " & T2" + args + ")\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(row.same)
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          const char* errs[] = {"provided types have different iftype "
            "specializations of method 'f'", NULL};
          DO(test_expected_errors(src.c_str(), "traits", errs));
        }
      }
    }
  }
}

// Types for the tests of inherited signatures. W and H are equivalent, and so
// are the tuples W1 and H1.
static const char* const signature_decls =
  "interface val W\n"
  "  fun w(): U8\n"
  "interface val H\n"
  "  fun w(): U8\n"
  "interface val V\n"
  "  fun w(): U8\n"
  "  fun v(): U8\n"
  "interface val Grow1[X]\n"
  "  fun f(x: Grow1[Array[X] val] val)\n"
  "interface val Grow2[X]\n"
  "  fun f(x: Grow2[Array[X] val] val)\n"
  "struct S1\n"
  "struct S2\n"
  "class Cell[A]\n"
  "type W1 is (W, U8)\n"
  "type H1 is (H, U8)\n"
  "type Id[X] is X\n"
  "type Joined[X] is ((W, X) | (H, X))\n"
  "type Tree is (None | Array[Tree])\n"
  "type CellA is Cell[(W1 | H1)]\n"
  "type CellB is Cell[((W | H), U8)]\n"
  "type R1 is (W, (None | Array[R1]))\n"
  "type R2 is (H, (None | Array[R2]))\n"
  "type Body is ((W, U8) | (H, U8) | Array[Body])\n"
  "type RecDrop[X, Y] is (Y | Array[RecDrop[X, Y]])\n";

static const char* const signature_clash =
  "clashing definitions for method 'f' provided, local disambiguation required";

static std::string two_signatures(const std::string& a, const std::string& b,
  const char* user)
{
  return std::string(signature_decls) + "trait T1\n  " + a + "\ntrait T2\n  " +
    b + "\n" + user + "\n";
}

// Two inherited methods have the same signature if their types are the same,
// however each of them is written.
TEST_F(TraitsTest, InheritedSignaturesAgreeAsTypes)
{
  static const struct { const char* a; const char* b; } types[] =
  {
    {"(U8 | None)", "(None | U8)"},
    {"(W & V)", "(V & W)"},
    {"(U8 | U8 | None)", "(None | U8)"},
    {"Id[U8]", "U8"},
    {"{(U8): U8}", "{(U8): U8}"},
    {"{((U8 | None)): U8}", "{((None | U8)): U8}"},
    {"{[A: Any val](A): U8}", "{[B: Any val](B): U8}"},
    {"Cell[(U8 | None)]", "Cell[(None | U8)]"},
    {"(W1 | H1)", "((W | H), U8)"},
    {"(W1 | H1)", "(H1 | W1)"},
    {"((W1 | H1), U8)", "(((H | W), U8), U8)"},
    {"((W, U8) | (H, U8) | (V, U8))", "((V, U8) | ((W | H), U8))"},
    {"Cell[((W1 | H1) | None)]", "Cell[(None | ((W | H), U8))]"},
    {"CellA", "CellB"},
    {"{((W1 | H1)): U8}", "{(((W | H), U8)): U8}"},
    {"(R1 | R2)", "(R2 | R1)"}
  };

  for(const auto& t : types)
  {
    for(const char* position : {"fun f(x: T)", "fun f(): T",
      "fun f[M: Cell[T] val](x: M)", "fun f[M: Any val = Cell[T] val](x: M)",
      "be f(x: Cell[T] val)"})
    {
      std::string method = position;
      size_t at = method.find("T)");

      if(at == std::string::npos)
        at = method.find("T]");

      if(at == std::string::npos)
        at = method.rfind("T");

      std::string a = method;
      std::string b = method;
      a.replace(at, 1, t.a);
      b.replace(at, 1, t.b);

      for(bool swap : {false, true})
      {
        std::string src = two_signatures(swap ? b : a, swap ? a : b,
          "trait T3 is (T1 & T2)");
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(TraitsTest, InheritedSignaturesThatClash)
{
  static const struct { const char* a; const char* b; } methods[] =
  {
    {"fun f(x: U8)", "fun f(x: U16)"},
    {"fun f(x: (U8 | U8))", "fun f(x: U8)"},
    {"fun f(x: (W | V))", "fun f(x: W)"},
    {"fun f(x: W)", "fun f(x: H)"},
    {"fun f(x: (W1 | H1))", "fun f(x: ((W | H), U8, U8))"},
    // A recursive alias isn't the same type as what it names.
    {"fun f(x: Tree)", "fun f(x: (Array[Tree] | None))"},
    {"fun f(): Cell[Tree]", "fun f(): Cell[(Array[Tree] | None)]"},
    {"fun f(x: (R1 | R2))",
      "fun f(x: ((W | H), (None | Array[R1] | Array[R2])))"},
    {"fun f[A: Any val, B: Any val](x: A, y: (U8 | None)): B",
      "fun f[A: Any val, B: Any val](x: B, y: (None | U8)): A"},
    {"fun f(x: ((W, U8) | (V, U8)))", "fun f(x: ((W | V), U8))"},
    {"fun f(x: ((S1, W) | (S2, H)))",
      "fun f(x: ((S1, (W | H)) | (S2, (W | H))))"},
    {"fun f(x: (W1 | H1), y: U8)", "fun f(x: ((W | H), U8), y: U16)"},
    {"fun f(x: (U8 | None))", "fun f(y: (None | U8))"},
    {"fun f(x: (U8 | None) = None)", "fun f(x: (None | U8))"},
    {"fun f(x: (U8 | None)) ?", "fun f(x: (None | U8))"},
    {"fun ref f(x: (U8 | None))", "fun f(x: (None | U8))"},
    {"fun f[A: Any val = U8](x: (A | None))",
      "fun f[A: Any val](x: (None | A))"},
    // A call can only infer `A` from the second one.
    {"fun f[A: Any val](x: Id[A])", "fun f[A: Any val](x: A)"},
    {"fun f[A: Any val](x: (Id[A], U8))", "fun f[A: Any val](x: (A, U8))"},
    {"fun f[A: Any val](x: Joined[A])", "fun f[A: Any val](x: ((W | H), A))"},
    {"fun f(x: {[A: Any val](Id[A]): U8})", "fun f(x: {[A: Any val](A): U8})"},
    // A recursive alias stays as it's written, also if it drops A.
    {"fun f[A: Any val](x: Array[RecDrop[A, U8]])",
      "fun f[A: Any val](x: Array[RecDrop[U8, U8]])"}
  };

  for(const auto& m : methods)
  {
    for(bool swap : {false, true})
    {
      std::string src = two_signatures(swap ? m.b : m.a, swap ? m.a : m.b,
        "trait T3 is (T1 & T2)");
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), signature_clash);
    }
  }
}

// A call can infer the same type arguments with both methods.
TEST_F(TraitsTest, InheritedSignaturesThatInferTheSame)
{
  static const struct { const char* a; const char* b; const char* call; }
    types[] =
  {
    {"((W, A) | (H, A))", "((W | H), A)", "t.f((P, U8(1)))"},
    {"((W, Id[A]) | (H, Id[A]))", "((W | H), A)", "t.f((P, U8(1)))"},
    {"((Joined[A] | (H, A)), U8)", "(((W | H), A), U8)",
      "t.f(((P, U8(1)), U8(2)))"},
    {"Array[Drop[A]]", "Array[U8]", "t.f[U8]([1])"},
    {"{[B: Any val](((W, B) | (H, B)), A)}", "{[B: Any val](((W | H), B), A)}",
      "None"},
    {"{[B: Any val](Array[Drop[B]])}", "{[B: Any val](Array[U8])}", "None"}
  };

  for(const auto& t : types)
  {
    for(const char* user : {"trait T3 is (T1 & T2)", "trait T3 is (T2 & T1)"})
    {
      std::string src = two_signatures(
        std::string("fun f[A: Any val](x: ") + t.a + ")",
        std::string("fun f[A: Any val](x: ") + t.b + ")", user) +
        "type Drop[X] is U8\n"
        "primitive P is W\n"
        "  fun w(): U8 => 0\n"
        "primitive Q\n"
        "  fun q(t: T3) => " + t.call + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// The type parameters of two methods match by position, whatever their names.
TEST_F(TraitsTest, InheritedSignaturesWithOtherNamesForTypeParameters)
{
  TEST_COMPILE(two_signatures(
    "fun f[A: Any val, B: Any val](x: A, y: (U8 | None)): B",
    "fun f[B: Any val, A: Any val](x: B, y: (None | U8)): A",
    "trait T3 is (T1 & T2)").c_str());
}

// A call gets one of the two signatures. Which one that is depends on the order
// of the traits, and it makes no difference for the call.
TEST_F(TraitsTest, InheritedSignaturesInACall)
{
  for(const char* type : {"(U8 | None)", "(W1 | H1)", "Cell[(W1 | H1)] val"})
  {
    const char* other = (type[1] == 'U') ? "(None | U8)" :
      (type[0] == 'C') ? "Cell[((W | H), U8)] val" : "((W | H), U8)";

    for(const char* user : {"trait val T3 is (T1 & T2)",
      "trait val T3 is (T2 & T1)"})
    {
      std::string src = two_signatures(std::string("fun f(): ") + type,
        std::string("fun f(): ") + other, user) +
        "primitive Q\n"
        "  fun same[X](x: X, y: X) => None\n"
        "  fun q(t: T3, a: " + type + ", b: " + other + ") =>\n"
        "    same(t.f(), a)\n"
        "    same(t.f(), b)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// Two different classes are an error in the traits pass already. So an error
// about something else doesn't hide it.
TEST_F(TraitsTest, InheritedSignaturesThatClashNextToAnotherError)
{
  const char* errs[] = {signature_clash, "no body found for method 'f'", NULL};
  DO(test_expected_errors(two_signatures("fun f(x: U8)", "fun f(x: U16)",
    "trait T3 is (T1 & T2)\nclass NoBody is T1").c_str(), "expr", errs));
}

// The note says what differs, also if the types are written differently.
TEST_F(TraitsTest, InheritedSignaturesThatDifferInConstructability)
{
  const std::string make =
    "interface val Make\n"
    "  new val create()\n"
    "trait G1[C: Any val]\n"
    "  fun f[A: C](x: A, y: (U8 | None))\n"
    "trait G2\n"
    "  fun f[A: Make val](x: A, y: (None | U8))\n";

  for(const char* user : {"trait T3 is (G1[Make val] & G2)\n",
    "trait T3 is (G2 & G1[Make val])\n"})
  {
    SCOPED_TRACE(user);
    TearDown();
    SetUp();
    TEST_ERRORS_1((make + user).c_str(), signature_clash);
    DO(check_info_count(0, 5));
    DO(check_nth_info(0, 4, "a method type parameter has a constructable "
      "constraint in one definition and not the other", 7, user[13] == 'G' &&
      user[14] == '1' ? 29 : 19));
  }

  TearDown();
  SetUp();
  TEST_COMPILE((two_signatures("fun f[A: Make val](x: A, y: (U8 | None))",
    "fun f[A: Id[Make] val](x: A, y: (None | U8))", "trait T3 is (T1 & T2)") +
    "interface val Make\n"
    "  new val create()\n").c_str());
}

// A type argument can make the types the same, or different.
TEST_F(TraitsTest, InheritedSignaturesWithTypeArguments)
{
  const std::string traits = std::string(signature_decls) +
    "trait T1[A: Any val]\n"
    "  fun f(x: ((W, A) | (H, U8)))\n"
    "trait T2[A: Any val]\n"
    "  fun f(x: ((W | H), A))\n"
    "trait One[A]\n"
    "  fun f(x: A)\n";

  TEST_COMPILE((traits + "trait T3 is (T1[U8] & T2[U8])\n").c_str());
  TearDown();
  SetUp();
  TEST_ERRORS_1((traits + "trait T3 is (T1[U16] & T2[U16])\n").c_str(),
    signature_clash);
  TearDown();
  SetUp();
  TEST_ERRORS_1((traits +
    "trait T3[X: Any val] is (T1[X] & T2[X])\n").c_str(), signature_clash);
  TearDown();
  SetUp();
  TEST_COMPILE((traits +
    "trait T3 is (One[(W1 | H1)] & One[((W | H), U8)])\n").c_str());
}

TEST_F(TraitsTest, InheritedSignaturesThatCantBeDecided)
{
  for(const char* user : {"trait T3 is (T1 & T2)", "trait T3 is (T2 & T1)"})
  {
    SCOPED_TRACE(user);
    TearDown();
    SetUp();
    TEST_ERRORS_1(two_signatures(
      "fun f(x: ((Grow1[U8], U8) | (Grow2[U8], U8)))",
      "fun f(x: ((Grow1[U8] | Grow2[U8]), U8))", user).c_str(),
      "ponyc can't tell whether the provided definitions of method 'f' have "
      "the same signature, local disambiguation required");
    DO(check_info_count(0, 4));
  }
}

// Two specializations need the same condition and the same signature, by the
// same rules.
TEST_F(TraitsTest, InheritedSpecializationsWrittenDifferently)
{
  static const char* const differ = "provided types have different iftype "
    "specializations of method 'f'";
  static const char* const joins = "((Grow1[U8], U8) | (Grow2[U8], U8))";
  static const char* const joined = "((Grow1[U8] | Grow2[U8]), U8)";

  static const struct
  {
    const char* param_a;
    const char* param_b;
    const char* condition_a;
    const char* condition_b;
    const char* error;
  } cases[] =
  {
    {"U8", "U8", "Cell[((W1 | H1), U8)] val", "Cell[(((W | H), U8), U8)] val",
      NULL},
    {"U8", "U8", "Cell[((W1 | H1), U8)] val", "Cell[(((V | H), U8), U8)] val",
      differ},
    {"U8", "U8", joins, joined, "cannot decide iftype specialization guard for "
      "inherited method 'f'"},
    {"(W1 | H1)", "((W | H), U8)", "U8", "U8", NULL},
    {"(U8 | None)", "(None | U8)", "U8", "U8", NULL},
    {"(U8 | None)", "(None | U16)", "U8", "U8", signature_clash},
    // The tuples in the body of a recursive alias are joined, also if the alias
    // is in a larger union.
    {"U8", "U8", "Cell[(Body | None)] val",
      "Cell[((W, U8) | Array[Body] | None | (H, U8))] val", NULL},
    {"U8", "U8", "Cell[(Body | None)] val",
      "Cell[(((W | H), U8) | Array[Body] | None)] val", NULL},
    {"U8", "U8", "Cell[(Body | None)] val",
      "Cell[(((W | V), U8) | Array[Body] | None)] val", differ},
    {"U8", "U8", "Cell[(Id[Body] | None)] val", "Cell[(None | Body)] val",
      NULL},
    // A join doesn't open two recursive aliases.
    {"U8", "U8", "Cell[(R1 | R2)] val",
      "Cell[((W, (None | Array[R1])) | (H, (None | Array[R2])))] val", differ},
    {joins, joined, "U8", "U8", "ponyc can't tell whether the provided "
      "definitions of method 'f' have the same signature"}
  };

  for(const auto& c : cases)
  {
    bool in_cell = (c.condition_a == joins);
    std::string condition_a = in_cell ?
      (std::string("Cell[") + joins + "] val") : c.condition_a;
    std::string condition_b = in_cell ?
      (std::string("Cell[") + joined + "] val") : c.condition_b;

    for(const char* user : {"(T1[A] & T2[A])", "(T2[A] & T1[A])"})
    {
      std::string a = std::string("  fun f(x: A, y: ") + c.param_a + "): U8";
      std::string b = std::string("  fun f(x: A, y: ") + c.param_b + "): U8";
      std::string src = std::string(signature_decls) +
        "trait T1[A: Any val]\n" + a + "\n" + a + " iftype A <: " +
        condition_a + "\n"
        "trait T2[A: Any val]\n" + b + "\n" + b + " iftype A <: " +
        condition_b + "\n"
        "trait T3[A: Any val] is " + user + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        DO(test_error(src.c_str(), "expr"));
        errormsg_t* e = errors_get_first(opt.check.errors);
        ASSERT_NE((void*)NULL, e);
        ASSERT_NE((void*)NULL, strstr(e->msg, c.error)) << e->msg;
      }
    }
  }
}

// Each alias has two tuples of the two aliases below it, and the pairs at each
// level are equivalent. The comparison needs the joins of each level, and each
// one only once.
TEST_F(TraitsTest, InheritedSpecializationsWithNestedTuplesInBoundedTime)
{
  std::string src = signature_decls;

  for(const char* names : {"AB", "CD"})
  {
    std::string a(1, names[0]);
    std::string b(1, names[1]);
    src += "type " + a + "0 is (W, U8)\ntype " + b + "0 is (H, U8)\n";

    for(int i = 1; i <= 8; i++)
    {
      std::string below = std::to_string(i - 1);
      std::string a_below = a + below;
      std::string b_below = b + below;
      src += "type " + a + std::to_string(i) + " is ((" + a_below + ", " +
        b_below + ") | (" + b_below + ", " + a_below + ") | None)\n"
        "type " + b + std::to_string(i) + " is (None | (" + b_below + ", " +
        b_below + ") | (" + a_below + ", " + a_below + "))\n";
    }
  }

  src +=
    "trait T1[A: Any val]\n"
    "  fun f(x: A): U8\n"
    "  fun f(x: A): U8 iftype A <: Cell[(A8, U8)] val\n"
    "trait T2[A: Any val]\n"
    "  fun f(x: A): U8\n"
    "  fun f(x: A): U8 iftype A <:\n"
    "    Cell[((None | ((C7 | D7), (D7 | C7))), U8)] val\n"
    "trait T3[A: Any val] is (T1[A] & T2[A])\n";
  TEST_COMPILE(src.c_str());
}

// As above, but each level is a recursive alias. Its body is only joined once.
TEST_F(TraitsTest, InheritedSpecializationsWithRecursiveAliasesInBoundedTime)
{
  std::string src = signature_decls;

  for(const char* name : {"L", "M"})
  {
    std::string below = "U8";

    for(int i = 0; i <= 16; i++)
    {
      std::string alias = name + std::to_string(i);
      src += "type " + alias + " is (((" + below + " | U8), W, Array[" +
        alias + "]) | ((" + below + " | U8), H, Array[" + alias +
        "]) | None)\n";
      below = alias;
    }
  }

  src +=
    "trait T1[A: Any val]\n"
    "  fun f(x: A): U8\n"
    "  fun f(x: A): U8 iftype A <: Cell[(L16 | U8)] val\n"
    "trait T2[A: Any val]\n"
    "  fun f(x: A): U8\n"
    "  fun f(x: A): U8 iftype A <: Cell[(U8 | M16)] val\n"
    "trait T3[A: Any val] is (T1[A] & T2[A])\n";
  TEST_COMPILE(src.c_str());
}
