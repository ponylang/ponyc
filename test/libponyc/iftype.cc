#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <type/subtype.h>
#include <type/typeparam.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>


#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

// Also checks that the compile does less than `max_work` of the work that
// subtype_work_count counts.
#define TEST_COMPILE_WORK(src, max_work) \
  { size_t before = subtype_work_count(); \
    subtype_count_work(true); \
    test_compile(src, "ir"); \
    subtype_count_work(false); \
    ASSERT_FALSE(HasFatalFailure()); \
    ASSERT_LT(subtype_work_count() - before, (size_t)max_work); }

#define TEST_COMPILE_IN_DEFAULTS(decls, method) \
  DO(compile_in_defaults(decls, method))

// Checks one rejected program. The errors of an earlier program in the same
// test would add to its own, so this starts from a new fixture.
#define TEST_ERROR_FRAME(src, err, frame) \
  { TearDown(); \
    SetUp(); \
    DO(test_expected_error_with_frame(src, "ir", err, frame)); }


// A program whose trait or interface `T1`, as `kind` says, has the default
// method `method`, which class U1 inherits. `decls` come first.
static std::string in_default(const char* kind, const char* decls,
  const char* method)
{
  return std::string(decls) + kind + " T1\n" + method +
    "class U1 is T1\nactor Main\n  new create(env: Env) => None\n";
}

class IftypeTest : public PassTest
{
protected:
  // Compiles `method` as the default method of a trait and of an interface.
  void compile_in_defaults(const char* decls, const char* method)
  {
    DO(test_compile(in_default("trait", decls, method).c_str(), "ir"));
    DO(test_compile(in_default("interface", decls, method).c_str(), "ir"));
  }

  void check_merged_trait_copy(const char* nested_param);
};


TEST_F(IftypeTest, ThenClause_TypeConstraint)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "  fun tag c() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A: T](x: A) =>\n"
    "    iftype A <: C then\n"
    "      x.c()\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ElseClause_NoTypeConstraint)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "  fun tag c() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A: T](x: A) =>\n"
    "    iftype A <: C then\n"
    "      None\n"
    "    else\n"
    "      x.c()\n"
    "    end";

  TEST_ERROR(src, "couldn't find 'c' in 'T'");
}


TEST_F(IftypeTest, ThenClause_CapConstraint)
{
  const char* src =
    "class C\n"
    "  fun c() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A: C #any](x: A) =>\n"
    "    iftype A <: C box then\n"
    "      x.c()\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ElseClause_NoCapConstraint)
{
  const char* src =
    "class C\n"
    "  fun c() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A: C #any](x: A) =>\n"
    "    iftype A <: C box then\n"
    "      None\n"
    "    else\n"
    "      x.c()\n"
    "    end";

  TEST_ERROR(src, "receiver type is not a subtype of target type");
}


TEST_F(IftypeTest, Cond_InvalidType)
{
  const char* src =
    "trait T\n"
    "class C is T\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C]()\n"

    "  fun foo[A: T]() =>\n"
    "    iftype C <: A then\n"
    "      None\n"
    "    end";

  TEST_ERROR(src, "the subtype in an iftype condition must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, AliasSubject)
{
  // Each condition and guard narrows A to a String and B to a U8.
  const char* decls =
    "type Late[X] is Id[Id[X]]\n"
    "type Id[X] is X\n"
    "type Second[X, Y] is Y\n"
    "type Defaulted[X, Y = X] is Y\n"
    "type Pair[X, Y] is (X, Y)\n"
    "type Swapped[X, Y] is (Id[Y], X)\n";

  for(const char* subject : {"(Id[A], B)", "(A, Id[B])", "(Late[A], Id[B])",
    "(Second[Array[U8], A], B)", "(Defaulted[A], B)", "Pair[A, B]",
    "Swapped[B, A]", "Pair[Id[A], B]"})
  {
    SCOPED_TRACE(subject);
    TearDown();
    SetUp();

    std::string cond = std::string(subject) + " <: (String val, U8)";
    std::string src = std::string(decls) +
      "primitive S\n"
      "  fun apply(s: String, n: U8): U8 => n\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](a: A, b: B): U8 =>\n"
      "    iftype " + cond + " then S(a, b) else 0 end\n"
      "  fun g[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
      "  fun g[A: Any val, B: Any val](a: A, b: B): U8\n"
      "    iftype " + cond + " => S(a, b)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[String, U8](\"a\", 1)\n"
      "    P.g[String, U8](\"a\", 1)\n";

    TEST_COMPILE(src.c_str());
  }
}


// A default type argument puts a second `!` or `^` on an alias that has one.
TEST_F(IftypeTest, ModifiedRenamingInDefaultTypeArgument)
{
  const char* decls =
    "class C\n"
    "type Id[X: Any #any*] is X\n"
    "type Pair[X: Any #any*, Y: Any #any*] is (X, Y)\n"
    "type Aliased[X: Any #any*, Y: Any #any* = X!] is Y\n"
    "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
    "type Twice[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = Y!] is Z\n"
    "type Mixed[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = Y^] is Z\n"
    "type Both[X: Any #any*, Y: Any #any* = X!] is (Y, Y)\n"
    "type InBody[X: Any #any*] is Consumed[Id[X]^]\n";

  // Each condition, and a statement that needs what the condition says.
  const char* conditions[][2] =
  {
    {"A <: Aliased[Id[B]!]", "let x: B! = a"},
    {"A <: Twice[Id[B]]", "let x: B! = a"},
    {"A <: InBody[B]", "let x: B = consume a"},
    {"(A, B) <: Both[Id[C tag]!]", "let x: (C tag, C tag) = (a, b)"},
    {"(A, B) <: Aliased[Id[(C tag, C tag)]!]",
      "let x: (C tag, C tag) = (a, b)"},
    {"(A, B) <: Mixed[Id[Pair[C tag, C tag]]]",
      "let x: (C tag, C tag) = (a, b)"},
    {"Consumed[Id[A]^] <: C tag", "let x: C tag = consume a"},
    {"Aliased[Id[A]!] <: C tag", "let x: C tag = a"},
    {"Aliased[Id[A]^] <: C tag", "let x: C tag = consume a"},
    {"Aliased[Id[A]^]! <: C tag", "let x: C tag = a"},
    {"Consumed[Id[A]!] <: C tag", "let x: C tag = a"},
    {"Twice[Id[A]] <: C tag", "let x: C tag = a"},
    {"Mixed[Id[A]!] <: C tag", "let x: C tag = consume a"},
    {"Twice[Aliased[Id[A]!]] <: C tag", "let x: C tag = a"},
    {"InBody[A] <: C tag", "let x: C tag = consume a"},
    {"(Consumed[Id[A]^], B) <: (C tag, C tag)",
      "let x: (C tag, C tag) = (consume a, b)"},
    {"Consumed[Id[Pair[A, B]]^] <: (C tag, C tag)",
      "let x: (C tag, C tag) = (consume a, consume b)"}
  };

  for(const auto& c : conditions)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();

    std::string cond = c[0];
    std::string use = c[1];
    std::string src = std::string(decls) +
      "primitive P\n"
      "  fun f[A: Any #any, B: Any #any](a: A, b: B) =>\n"
      "    iftype " + cond + " then " + use + " end\n"
      "  fun g[A: Any #any, B: Any #any](a: A, b: B) => None\n"
      "  fun g[A: Any #any, B: Any #any](a: A, b: B)\n"
      "    iftype " + cond + " => " + use + "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[C tag, C tag](C, C)\n"
      "    P.g[C tag, C tag](C, C)\n";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, ErrorShowsAModifiedRenamingAsItsType)
{
  const char* src =
    "trait T\n"
    "  fun m(): U8\n"
    "class C\n"
    "type Id[X: Any #any] is X\n"
    "type Both[X: Any #any, Y: Any #any = X!] is (Y, Y)\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](a: A, b: B) =>\n"
    "    iftype (A, B) <: Both[Id[T]!] then\n"
    "      match a | let c: C tag => None end\n"
    "    end\n";

  TEST_ERROR(src, "this pattern can never match");
  std::string text;

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
    text += std::string(e->msg) + "\n";

  ASSERT_NE(std::string::npos, text.find("(Any ref & T ref)")) << text;
  ASSERT_EQ(std::string::npos, text.find("->")) << text;
}

TEST_F(IftypeTest, WrittenViewpointWithDefaultStepIsNotASubject)
{
  for(const char* subject : {"Consumed[ref->Id[A]]", "Consumed[ref->A]"})
  {
    SCOPED_TRACE(subject);
    TearDown();
    SetUp();
    std::string src =
      std::string("class C\n"
      "type Id[X: Any #any*] is X\n"
      "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
      "primitive P\n"
      "  fun f[A: C #any]() =>\n"
      "    iftype ") + subject + " <: C tag then None end\n";
    TEST_ERROR(src.c_str(), "the subtype in an iftype condition must be a type "
      "parameter or a tuple of type parameters");
  }
}

TEST_F(IftypeTest, AliasSubjectOfOneTypeParameter)
{
  const char* decls =
    "type Id[X] is X\n"
    "type Aliased[X] is X!\n"
    "type Ephemeral[X] is X^\n"
    "type TwiceEphemeral[X] is Ephemeral[X]^\n";

  for(const char* subject : {"Id[A]", "Aliased[A]", "Id[A]!", "Id[A!]",
    "Ephemeral[A]", "Id[A]^", "TwiceEphemeral[A]", "Id[A!]^", "Id[A!]!",
    "Id[A^]!"})
  {
    SCOPED_TRACE(subject);
    TearDown();
    SetUp();

    std::string cond = std::string(subject) + " <: C";
    std::string src = std::string(decls) +
      "class val C\n"
      "  fun c(): U8 => 1\n"
      "primitive P\n"
      "  fun f[A: Any val](a: A): U8 =>\n"
      "    iftype " + cond + " then a.c() else 0 end\n"
      "  fun g[A: Any val](a: A): U8 => 0\n"
      "  fun g[A: Any val](a: A): U8 iftype " + cond + " => a.c()\n"
      "  fun h[A: Any val](a: A): U8 => 0\n"
      "  fun h[A: Any val](a: A): U8\n"
      "    iftype " + cond + " or " + cond + " => a.c()\n"
      "  fun i[A: Any val](a: A): U8 => 0\n"
      "  fun i[A: Any val](a: A): U8\n"
      "    iftype " + cond + " and A <: Any val => a.c()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[C](C) + P.g[C](C) + P.h[C](C) + P.i[C](C)\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, AliasSubjectFromAnotherPackage)
{
  for(const char* use : {"use \"pkg\"\n", "use p = \"pkg\"\n"})
  {
    SCOPED_TRACE(use);
    TearDown();
    SetUp();
    add_module("pkg", "type Id[X] is _Id[X]\ntype _Id[X] is X");

    std::string src = std::string(use) +
      "class val C\n"
      "  fun c(): U8 => 1\n"
      "primitive P\n"
      "  fun f[A: Any val](a: A): U8 =>\n"
      "    iftype " + (strchr(use, '=') ? "p." : "") + "Id[A] <: C\n"
      "    then a.c() else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[C](C)\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, AliasSubjectKeepsAnEnclosingNarrowing)
{
  // The inner branches and the guarded method need both narrowings, and the
  // bodies of the lambda and the object literal need the one around them.
  const char* src =
    "type Id[X] is X\n"
    "trait val T\n"
    "  fun t(): U8 => 1\n"
    "trait val R\n"
    "  fun r(): U8 => 2\n"
    "class val C is (T & R)\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A): U8 =>\n"
    "    iftype Id[A] <: T then\n"
    "      iftype A <: R then a.t() + a.r() else a.t() end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun g[A: Any val](a: A): U8 =>\n"
    "    iftype A <: T then\n"
    "      iftype Id[A] <: R then a.t() + a.r() else a.t() end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun h[A: Any val](a: A): U8 => 0\n"
    "  fun h[A: Any val](a: A): U8 iftype Id[A] <: T and A <: R =>\n"
    "    a.t() + a.r()\n"
    "  fun i[A: Any val](a: A): U8 =>\n"
    "    iftype Id[A] <: T then\n"
    "      {(): U8 => a.t()}() + object val fun o(): U8 => a.t() end.o()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C](C) + P.g[C](C) + P.h[C](C) + P.i[C](C)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, SelfReferentialConstraintWithSubjectNarrowed)
{
  // The narrowed A is an E of the narrowed A, so a.get() has the methods of T.
  // The guard narrows a type parameter of the class.
  const char* decls =
    "type Id[X] is X\n"
    "interface val E[X: E[X] val]\n"
    "  fun get(): X\n"
    "interface val T\n"
    "  fun t(): I32\n"
    "class val C is (E[C] & T)\n"
    "  fun get(): C => C\n"
    "  fun t(): I32 => 7\n";

  for(std::string subject : {"A", "Id[A]"})
  {
    for(std::string rest : {"", " and A <: Any val", " or A <: T"})
    {
      std::string guard = subject + " <: T" + rest;
      SCOPED_TRACE(guard);
      TearDown();
      SetUp();

      std::string src = std::string(decls) +
        "class val P[A: E[A] val]\n"
        "  fun f(a: A): I32 => 0\n"
        "  fun f(a: A): I32 iftype " + guard + " => a.get().t()\n"
        "  fun g(a: A): I32 =>\n"
        "    iftype " + subject + " <: T then a.get().t() else 0 end\n"
        "actor Main\n"
        "  new create(env: Env) => P[C].f(C); P[C].g(C)\n";

      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(IftypeTest, AliasSubjectWithDeepAliases)
{
  // Following every use of an alias takes 2^40 steps.
  std::string src =
    "class val C\n"
    "  fun c(): USize => 1\n"
    "type A0[X] is X\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string prev = "A" + std::to_string(i - 1);
    src += "type A" + std::to_string(i) + "[X] is " + prev + "[" + prev +
      "[X]]\n";
  }

  src +=
    "primitive P\n"
    "  fun f[A: Any val](a: A): USize =>\n"
    "    iftype A40[A] <: C then a.c() else 0 end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[C](C)\n";

  TEST_COMPILE(src.c_str());
}


TEST_F(IftypeTest, AliasSubjectLeavesOtherElementsAlone)
{
  // An element without an alias gives the same result as in a subject without
  // one.
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](): Bool =>\n"
    "    iftype (Id[A], B) <: (U8, U8) then true else false end\n"
    "  fun g[A: Any val, B: Any val](): Bool =>\n"
    "    iftype (A, B) <: (U8, U8) then true else false end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[U8, U8]() and P.g[U8, U8]()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, AliasSubjectChecksTypeArguments)
{
  // A type argument is checked with the constraint that the type parameter has
  // outside the condition, also if the alias doesn't use it.
  const char* decls =
    "type OfU8[X: U8] is X\n"
    "type First[X, Y: U8] is X\n"
    "class Box[X: U8]\n"
    "type Any1[X, Y] is X\n";

  for(const char* subject : {"OfU8[A]", "First[A, String]", "First[A, A]",
    "Any1[A, Box[A]]"})
  {
    for(const char* form : {"cond", "guard", "and"})
    {
      SCOPED_TRACE(subject);
      SCOPED_TRACE(form);
      TearDown();
      SetUp();

      std::string cond = std::string(subject) + " <: U8";

      if(form[0] == 'a')
        cond = "A <: U8 and " + cond;

      std::string src = std::string(decls) + "primitive P\n" +
        ((form[0] == 'c') ?
          "  fun f[A: Any val]() => iftype " + cond + " then None end\n" :
          "  fun f[A: Any val]() => None\n"
          "  fun f[A: Any val]() iftype " + cond + " => None\n");

      TEST_ERROR(src.c_str(), "type argument is outside its constraint");
    }
  }
}


TEST_F(IftypeTest, AliasSubjectIsNotATypeParameter)
{
  const char* decls =
    "type S is String\n"
    "type Id[X] is X\n"
    "type Pair[X, Y] is (X, Y)\n"
    "type Val[X: Any val] is X val\n"
    "type Loop[X] is Loop[X]\n"
    "type M[X] is N[X]\n"
    "type N[X] is M[X]\n"
    "type Rec[X] is (X | Array[Rec[X]])\n";

  // Each %s is "condition" or "guard".
  const char* not_param = "the subtype in an iftype %s must be a type "
    "parameter or a tuple of type parameters";
  const char* capability = "the subtype in an iftype %s can't have a "
    "capability";
  const char* repeated = "the subtype in an iftype %s names the type parameter "
    "'A' more than once";

  const char* cases[][3] = {
    {"S", "String val", not_param},
    {"Id[String]", "String val", not_param},
    {"Loop[A]", "String val", not_param},
    {"M[A]", "String val", not_param},
    {"Rec[A]", "String val", not_param},
    {"Pair[Pair[A, B], B]", "(Any val, U8)", not_param},
    {"(Pair[A, B], B)", "(Any val, U8)", not_param},
    {"Pair[A, A]", "(U8, U8)", repeated},
    {"(A, Id[A])", "(U8, U8)", repeated},
    {"Id[A] val", "String val", capability},
    {"Val[A]", "String val", capability},
    {"Id[A val]", "String val", capability},
    {"Nope[A]", "String val", "can't find definition of 'Nope'"}};

  for(auto& c : cases)
  {
    for(std::string form : {"condition", "guard"})
    {
      SCOPED_TRACE(c[0]);
      SCOPED_TRACE(form);
      TearDown();
      SetUp();

      std::string error = c[2];
      size_t what = error.find("%s");

      if(what != std::string::npos)
        error.replace(what, 2, form);

      std::string iftype = std::string("iftype ") + c[0] + " <: " + c[1];
      std::string src = std::string(decls) + "primitive P\n" +
        ((form == "condition") ?
          "  fun f[A: Any val, B: Any val]() =>\n"
          "    " + iftype + " then None end\n" :
          "  fun f[A: Any val, B: Any val]() => None\n"
          "  fun f[A: Any val, B: Any val]() " + iftype + " => None\n");

      TEST_ERROR(src.c_str(), error.c_str());
    }
  }
}


// The compiler applies each `!` and `^` to each capability that A can have.
TEST_F(IftypeTest, SubjectWithMoreThanOneModifier)
{
  // A trait that takes each type argument that meets the condition, and one
  // that doesn't.
  struct
  {
    const char* constraint;
    const char* subject;
    const char* right;
    const char* takes;
    const char* rejects;
  } const rows[] =
  {
    // `(A!)^` of an iso^ is an iso^ again, so it isn't a C tag.
    {"C #any*", "Id[A!]^", "C tag", "IsoOrTag[A]", "OnlyTag[A]"},
    {"C #any*", "Id[A!]^", "C iso^", "Send[A]", "IsoOrTag[A]"},
    {"C #any*", "Id[A!]^", "C box", "TrnOrBox[A]", "OnlyBox[A]"},

    {"C #any*", "Id[A!]!", "C tag", "Send[A]", "IsoOrTag[A]"},
    {"C #any*", "Id[A^]!", "C tag", "OnlyTag[A]", "OnlyBox[A]"},
    {"C #any*", "Id[A^]!", "C iso", "Send[A]", "OnlyIso[A]"},

    // With a `!` or a `^` in the alias.
    {"C #any*", "AliasTwice[A]", "C tag", "Send[A]", "IsoOrTag[A]"},
    {"C #any*", "AliasThenConsume[A]", "C tag", "IsoOrTag[A]", "OnlyTag[A]"},
    {"C #any*", "ConsumeThenAlias[A]", "C tag", "OnlyTag[A]", "OnlyBox[A]"},
    {"C #any*", "ConsumeThenAlias[A!]", "C box", "TrnOrBox[A]", "OnlyBox[A]"},

    // With a `!` or a `^` in a default type argument.
    {"C #any*", "AliasedDefault[A!]", "C tag", "Send[A]", "IsoOrTag[A]"},
    {"C #any*", "AliasedDefault[A^]", "C tag", "OnlyTag[A]", "OnlyBox[A]"},
    {"C #any*", "ConsumedDefault[A!]", "C tag", "IsoOrTag[A]", "OnlyTag[A]"},
    {"C #any", "AliasedDefault[A^]", "C tag", "OnlyTag[A]", "OnlyBox[A]"},

    // The argument for the default is an alias with a `!` or a `^` of its own.
    {"C #any*", "AliasedDefault[Id[A]!]", "C tag", "Send[A]", "IsoOrTag[A]"},
    {"C #any*", "ConsumedDefault[Id[A]!]", "C tag", "IsoOrTag[A]",
      "OnlyTag[A]"},
    {"C #any*", "AliasedDefault[Id[A]^]", "C tag", "OnlyTag[A]", "OnlyBox[A]"},

    {"C #any", "Id[A!]^", "C tag", "IsoOrTag[A]", "OnlyTag[A]"},
    {"C #any", "ConsumeThenAlias[A]", "C tag", "OnlyTag[A]", "OnlyBox[A]"},

    // With a capability set on the right side.
    {"C #any*", "Id[A!]!", "C #send", "Send[A]", "IsoOrTag[A]"},
    {"C #any*", "Id[A!]^", "C #read", "TrnOrRead[A]", "Read[A]"}
  };

  for(const auto& row : rows)
  {
    for(const char* use : {row.takes, row.rejects})
    {
      std::string head = std::string("  fun f[A: ") + row.constraint + "]() ";
      std::string cond = std::string("iftype ") + row.subject + " <: " +
        row.right;
      std::string body = std::string("let x: (") + use + " | None) = None";
      std::string then = " then " + body + " end";

      // A lambda and an object literal report only one error, so each form is a
      // separate program.
      const std::string forms[] =
      {
        head + "=> " + cond + then + "\n",

        head + "=> None\n" + head + cond + " => " + body + "\n",

        std::string("  fun f[A: ") + row.constraint + ", B: C #any]() =>\n"
        "    iftype (" + row.subject + ", B) <: (" + row.right + ", C val)" +
        then + "\n",

        head + "=> {() => " + cond + then + " }\n",

        head + "=> object fun g() => " + cond + then + " end\n",

        std::string("  fun f() => None\n"
        "trait T[A: ") + row.constraint + "]\n"
        "  fun f() => None\n"
        "  fun f() " + cond + " => " + body + "\n"
        "class K[A: " + row.constraint + "] is T[A]\n"
      };

      for(const std::string& form : forms)
      {
        std::string src = "class C\n"
          "type Id[X: Any #any*] is X\n"
          "type AliasTwice[X: Any #any*] is Id[X!]!\n"
          "type AliasThenConsume[X: Any #any*] is Id[X!]^\n"
          "type ConsumeThenAlias[X: Any #any*] is Id[X^]!\n"
          "type AliasedDefault[X: Any #any*, Y: Any #any* = X!] is Y\n"
          "type ConsumedDefault[X: Any #any*, Y: Any #any* = X^] is Y\n"
          "trait IsoOrTag[X: (C iso | C tag)]\n"
          "trait TrnOrBox[X: (C trn | C box)]\n"
          "trait OnlyIso[X: C iso]\n"
          "trait OnlyTag[X: C tag]\n"
          "trait OnlyBox[X: C box]\n"
          "trait Send[X: C #send*]\n"
          "trait Read[X: C #read]\n"
          "trait TrnOrRead[X: (C trn | C #read)]\n"
          "primitive P\n" + form +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(use == row.takes)
          TEST_COMPILE(src.c_str());
        else
          TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }
    }
  }
}

// The right side is a tuple from an alias, so the subject goes through the
// alias expansion one more time.
TEST_F(IftypeTest, TupleSubjectWithMoreThanOneModifierAndAnAliasOnTheRight)
{
  // `(A!)!` is a tag for an iso^. `A!` is an iso for one.
  const char* const rows[][3] =
  {
    {"(Id[A!]!, B)", "Send[A]", "IsoOrTag[A]"},
    {"Pair[A!, B]!", "Send[A]", "IsoOrTag[A]"},
    {"(A!, B)", "IsoOrTag[A]", "OnlyTag[A]"},
    {"AliasedDefault[Id[Pair[A, B]]!]", "Send[A]", "IsoOrTag[A]"}
  };

  for(const auto& row : rows)
  {
    for(const char* use : {row[1], row[2]})
    {
      std::string head = "  fun f[A: C #any*, B: C #any]() ";
      std::string cond = std::string("iftype ") + row[0] + " <: Right";
      std::string body = std::string("let x: (") + use + " | None) = None";

      const std::string forms[] =
      {
        head + "=> " + cond + " then " + body + " end\n",
        head + "=> None\n" + head + cond + " => " + body + "\n",
        head + "=> {() => " + cond + " then " + body + " end }\n"
      };

      for(const std::string& form : forms)
      {
        std::string src = "class C\n"
          "type Id[X: Any #any*] is X\n"
          "type Pair[X: Any #any*, Y: Any #any*] is (X, Y)\n"
          "type AliasedDefault[X: Any #any*, Y: Any #any* = X!] is Y\n"
          "type Right is (C tag, C tag)\n"
          "trait IsoOrTag[X: (C iso | C tag)]\n"
          "trait OnlyTag[X: C tag]\n"
          "trait Send[X: C #send*]\n"
          "primitive P\n" + form +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(use == row[1])
          TEST_COMPILE(src.c_str());
        else
          TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }
    }
  }
}

// A guard is unreachable after one whose modifiers do the same.
TEST_F(IftypeTest, GuardsThatDifferInTheirModifiers)
{
  struct
  {
    const char* constraint;
    const char* first;
    const char* second;
    bool same;
  } const rows[] =
  {
    {"C #any*", "A^", "Id[A^]^", true},
    {"C #any*", "A!", "Id[Id[A!]^]!", true},
    {"C #any*", "Id[A!]!", "Id[A!]!", true},
    {"C #any*", "AliasThenConsume[A]", "Id[A!]^", true},
    {"C #any*", "A^", "Id[A!]^", false},
    {"C #any*", "Id[A^]!", "Id[A!]^", false},
    {"C #any*", "Id[A!]^", "Id[A!]!", false},

    // Without an iso^ and a trn^, `(A!)^` is `A!`.
    {"C #any", "A!", "Id[A!]^", true},
    {"C #any", "A^", "Id[A^]^", true},
    {"C #any", "A^", "Id[A!]^", false}
  };

  for(const auto& row : rows)
  {
    std::string head = std::string("  fun f[A: ") + row.constraint + "]() ";
    std::string src = "class C\n"
      "type Id[X: Any #any*] is X\n"
      "type AliasThenConsume[X: Any #any*] is Id[X!]^\n"
      "primitive P\n" +
      head + "=> None\n" +
      head + "iftype " + row.first + " <: C tag => None\n" +
      head + "iftype " + row.second + " <: C tag => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.same)
    {
      TEST_ERROR(src.c_str(), "specialization is unreachable because a "
        "previous guard matches all the same types");
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}

// A primitive that is both traits has one method for the two guards.
TEST_F(IftypeTest, SameGuardOfTwoTraitsWithAndWithoutAnAlias)
{
  const char* guards[][2] =
  {
    {"A!", "Id[A!]"},
    {"A!", "Id[A]!"},
    {"A!", "Aliased[A]"},
    {"A!", "Id[Id[A!]^]!"},
    {"A^", "Id[A^]"},
    {"A^", "Id[A]^"},
    {"A^", "Id[A^]^"},
    {"Id[A!]^", "AliasThenConsume[A]"},
    {"Id[A!]!", "Aliased[A]!"}
  };

  for(const char* set : {"#any", "#send", "#any*", "#send*"})
  {
    for(const auto& g : guards)
    {
      std::string head = std::string("  fun f[A: C ") + set + "](): None";
      std::string src = std::string("class C\n"
        "type Id[X: Any #any*] is X\n"
        "type Aliased[X: Any #any*] is X!\n"
        "type AliasThenConsume[X: Any #any*] is Id[X!]^\n"
        "trait val T\n") + head + "\n" +
        head + " iftype " + g[0] + " <: C tag\n"
        "trait val U\n" + head + "\n" +
        head + " iftype " + g[1] + " <: C tag\n"
        "trait val V is (T & U)\n"
        "primitive P is V\n" + head + " => None\n" +
        head + " iftype " + g[0] + " <: C tag => None\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// Code that never runs is allowed to break a constraint. A `!` or a `^` doesn't
// change a box, so no A is a val.
TEST_F(IftypeTest, ConditionThatNeverHoldsForASubjectWithModifiers)
{
  for(const char* subject : {"A", "A!", "Id[A!]!", "Id[A!]^", "Id[A^]!"})
  {
    std::string cond = std::string("iftype ") + subject + " <: C val";
    std::string body = "let x: (OnlyTag[A] | None) = None";
    const std::string forms[] =
    {
      "  fun f[A: C box]() => " + cond + " then " + body + " end\n",
      "  fun f[A: C box]() => None\n"
      "  fun f[A: C box]() " + cond + " => " + body + "\n",
      "  fun f[A: C box]() => {() => " + cond + " then " + body + " end }\n"
    };

    for(const std::string& form : forms)
    {
      std::string src = "class C\n"
        "type Id[X: Any #any*] is X\n"
        "trait OnlyTag[X: C tag]\n"
        "primitive P\n" + form +
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, ConditionThatNeverHoldsAfterANarrowingWithModifiers)
{
  // With the first clause, A is a box.
  const char* src =
    "class C\n"
    "type Id[X: Any #any*] is X\n"
    "trait OnlyTag[X: C tag]\n"
    "primitive P\n"
    "  fun f[A: C #any*]() => None\n"
    "  fun f[A: C #any*]() iftype A <: C box and Id[A!]! <: C val =>\n"
    "    let x: (OnlyTag[A] | None) = None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// The branch runs for a trn, which isn't a C tag.
TEST_F(IftypeTest, ConditionThatHoldsForASubjectWithModifiers)
{
  for(const char* subject : {"A!", "Id[A!]!", "Id[A!]^"})
  {
    std::string cond = std::string("iftype ") + subject + " <: C box";
    std::string body = "let x: (OnlyTag[A] | None) = None";
    const std::string forms[] =
    {
      "  fun f[A: C trn]() => " + cond + " then " + body + " end\n",
      "  fun f[A: C trn]() => None\n"
      "  fun f[A: C trn]() " + cond + " => " + body + "\n",
      "  fun f[A: C trn]() => {() => " + cond + " then " + body + " end }\n"
    };

    for(const std::string& form : forms)
    {
      std::string src = "class C\n"
        "type Id[X: Any #any*] is X\n"
        "trait OnlyTag[X: C tag]\n"
        "primitive P\n" + form +
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "type argument is outside its constraint");
    }
  }
}

// `(A!)!` is a tag for an iso and a box for a trn. So A and B can have
// different type arguments when `(A!)!` is compared with B or is the constraint
// of B.
TEST_F(IftypeTest, DifferentGuardsThatNameTwoTypeParameters)
{
  const char* rows[][4] =
  {
    // The type parameters, the condition of each guard, and one of the type
    // argument lists that only the last guard matches.
    {"A: C #any*, B: C tag", "A <: B", "Id[A!]! <: B", "C iso, C tag"},
    {"A: C #any*, B: C box", "B <: A", "Id[A!]! <: B", "C trn, C box"},
    {"A: C #send*, B: C tag", "A <: B", "Id[A!]! <: B", "C iso, C tag"},
    {"A: C #any*, B: Id[A!]!", "A <: C tag", "B <: C tag", "C iso, C tag"}
  };

  for(const auto& row : rows)
  {
    std::string head = std::string("  fun f[") + row[0] + "]() ";
    std::string src = "class C\n"
      "type Id[X: Any #any*] is X\n"
      "primitive P\n" +
      head + "=> None\n" +
      head + "iftype " + row[1] + " => None\n" +
      head + "iftype " + row[2] + " => None\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[" + row[3] + "]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// B is a tag, so `B!` is B. A is a box or a tag, so `A!` and `(A!)!` are both
// A. The two guards are the same.
TEST_F(IftypeTest, EqualGuardsThatNameTwoTypeParameters)
{
  const char* src =
    "class C\n"
    "type Id[X: Any #any*] is X\n"
    "primitive P\n"
    "  fun f[A: (C box | C tag), B: C tag]() => None\n"
    "  fun f[A: (C box | C tag), B: C tag]() iftype A! <: B! => None\n"
    "  fun f[A: (C box | C tag), B: C tag]() iftype Id[A!]! <: B => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERROR(src, "specialization is unreachable because a previous guard "
    "matches all the same types");
}

TEST_F(IftypeTest, AliasSubjectErrorsSayWhatIsWrong)
{
  const char* cases[][3] = {
    {"Str[A]", "the subtype in an iftype condition must be a type parameter or "
      "a tuple of type parameters",
      "this type alias stands for something else"},
    {"Val[A]", "the subtype in an iftype condition can't have a capability",
      "the capability is here"}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();

    std::string src = std::string(
      "type Str[X] is String\n"
      "type Val[X: Any val] is X val\n"
      "primitive P\n"
      "  fun f[A: Any val]() => iftype ") + c[0] + " <: U8 then None end\n";

    DO(test_expected_error_with_frame(src.c_str(), "name", c[1], c[2]));
  }
}


TEST_F(IftypeTest, AliasSupertypeOfTupleSubject)
{
  // Each condition and guard narrows A to a String and B to a U8.
  const char* decls =
    "type Late is Id[Id[Want]]\n"
    "type Want is (String val, U8)\n"
    "type Id[X] is X\n"
    "type Two[X, Y] is (X, Y)\n"
    "type Swapped[X, Y] is Two[Id[Y], X]\n"
    "type Defaulted[X, Y = U8] is (X, Y)\n"
    "type Subject[X, Y] is (X, Y)\n";

  for(const char* super : {"Want", "Late", "Id[(String val, U8)]",
    "Two[String val, U8]", "Two[Id[String val], U8]", "Swapped[U8, String val]",
    "Defaulted[String val]", "Want!"})
  {
    for(const char* subject : {"(A, B)", "(Id[A], B)", "Subject[A, B]"})
    {
      SCOPED_TRACE(super);
      SCOPED_TRACE(subject);
      TearDown();
      SetUp();

      std::string cond = std::string(subject) + " <: " + super;
      std::string src = std::string(decls) +
        "primitive S\n"
        "  fun apply(s: String, n: U8): U8 => n\n"
        "primitive P\n"
        "  fun f[A: Any val, B: Any val](a: A, b: B): U8 =>\n"
        "    iftype A <: None then 0\n"
        "    elseif " + cond + " then S(a, b) else 0 end\n"
        "  fun g[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
        "  fun g[A: Any val, B: Any val](a: A, b: B): U8\n"
        "    iftype " + cond + " => S(a, b)\n"
        "  fun h[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
        "  fun h[A: Any val, B: Any val](a: A, b: B): U8\n"
        "    iftype " + cond + " and A <: Any val => S(a, b)\n"
        "  fun i[A: Any val, B: Any val](a: A, b: B): U8 =>\n"
        "    object val\n"
        "      fun apply(a': A, b': B): U8 =>\n"
        "        iftype " + cond + " then S(a', b') else 0 end\n"
        "    end(a, b)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f[String, U8](\"a\", 1) + P.g[String, U8](\"a\", 1) +\n"
        "      P.h[String, U8](\"a\", 1) + P.i[String, U8](\"a\", 1)\n";

      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(IftypeTest, AliasSupertypeFromAnotherPackage)
{
  for(const char* use : {"use \"pkg\"\n", "use p = \"pkg\"\n"})
  {
    SCOPED_TRACE(use);
    TearDown();
    SetUp();
    add_module("pkg",
      "type Want is _Want[_C]\n"
      "type _Want[X] is (X, U8)\n"
      "type C is _C\n"
      "class val _C\n"
      "  fun c(): U8 => 1\n");

    // `_C` here is a different type.
    std::string src = std::string(use) +
      "class val _C\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](a: A, b: B): U8 =>\n"
      "    iftype (A, B) <: " + (strchr(use, '=') ? "p." : "") + "Want\n"
      "    then a.c() + b else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[U8, U8](1, 1)\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, AliasSupertypeNamesTheNarrowedTypeParameters)
{
  // `Get[A]` is valid only for the narrowed `A`, with and without the alias.
  const char* decls =
    "type Two[X, Y] is (X, Y)\n"
    "interface val Named\n"
    "  fun name(): U8\n"
    "class val One\n"
    "  fun name(): U8 => 1\n"
    "interface val Get[T: Named val]\n"
    "  fun get(): T\n"
    "class val GetOne\n"
    "  fun get(): One => One\n";

  for(const char* super : {"(Named val, Get[A])", "Two[Named val, Get[A]]"})
  {
    SCOPED_TRACE(super);
    TearDown();
    SetUp();

    std::string cond = std::string("(A, B) <: ") + super;
    std::string src = std::string(decls) +
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](b: B): U8 =>\n"
      "    iftype " + cond + " then b.get().name() else 0 end\n"
      "  fun g[A: Any val, B: Any val](b: B): U8 => 0\n"
      "  fun g[A: Any val, B: Any val](b: B): U8\n"
      "    iftype " + cond + " => b.get().name()\n"
      "  fun h[A: Any val, B: Any val](b: B): U8 => 0\n"
      "  fun h[A: Any val, B: Any val](b: B): U8\n"
      "    iftype A <: Any val and " + cond + " => b.get().name()\n"
      "trait Tr[A: Any val, B: Any val]\n"
      "  fun b(): B\n"
      "  fun f(): U8 =>\n"
      "    iftype " + cond + " then b().get().name() else 0 end\n"
      "class K[A: Any val, B: Any val] is Tr[A, B]\n"
      "  let _b: B\n"
      "  new create(b': B) => _b = b'\n"
      "  fun b(): B => _b\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[One, GetOne](GetOne) + P.g[One, GetOne](GetOne) +\n"
      "      P.h[One, GetOne](GetOne) + K[One, GetOne](GetOne).f()\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, AliasSupertypeInALiteral)
{
  // The body of a literal goes through the passes after the alias, so a copy of
  // the alias's body can be marked as done for later passes. The type argument
  // that replaces its type parameter isn't done.
  const char* src =
    "type WithArray[X: Any #any] is (Array[X] ref, U8)\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any val, D: Any val](a: A, d: D): D =>\n"
    "    let o = object\n"
    "      fun g(x: A, d': D): D =>\n"
    "        iftype (A, B) <: WithArray[D]\n"
    "        then try x(0)? else d' end\n"
    "        else d' end\n"
    "    end\n"
    "    o.g(consume a, d)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Array[String] ref, U8, String](Array[String], \"\")\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, AliasSupertypeWithRecursiveAlias)
{
  // The names in the bodies of these aliases aren't resolved yet when the
  // condition is expanded.
  for(const char* super : {"T", "Tree", "Id[T]", "Defaulted"})
  {
    SCOPED_TRACE(super);
    TearDown();
    SetUp();

    std::string src = std::string(
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](): U8 =>\n"
      "    iftype (A, B) <: ") + super + " then 1 else 0 end\n"
      "type Id[X] is X\n"
      "type T is Two[Rec, U8]\n"
      "type Two[X, Y] is (X, Y)\n"
      "type Rec is (U8 | Array[Rec] val)\n"
      "type Tree is (U8, (None | Array[Tree] val))\n"
      "type Defaulted is WithDefault\n"
      "type WithDefault[X = Rec] is (X, U8)\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[U8, U8]()\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, AliasSupertypeOfTupleSubjectErrors)
{
  const char* decls =
    "type Want is (String val, U8)\n"
    "type Three is (String val, U8, U8)\n"
    "type Id[X] is X\n"
    "type Nested is (String val, (U8, box->String ref))\n"
    "type OfU8[X: U8, Y] is (X, Y)\n"
    "type View[X: Any #any, Y: Any #any] is X->Y\n"
    "type ViewU8[X: Any #any, Y: Any #any] is (X->Y, U8)\n"
    "type Default[X, Y = (X, U8)] is Y\n"
    "type Unused[X: U8] is (String val, U8)\n";

  // These are errors on their own, so only the cases that name one of them
  // declare them.
  const char* illegal =
    "type Loop is Loop\n"
    "type LoopInTuple is (String val, Loop)\n"
    "type M is N\n"
    "type N is M\n";

  const char* args = "type argument is outside its constraint";
  const char* arrow = "constraint contains an arrow type; arrow types can't be "
    "used as type constraints";

  // These errors are different for a condition and a guard.
  const char* cond_other = "iftype subtype is a tuple but supertype isn't";
  const char* guard_other = "the subtype in an iftype guard is a tuple but the "
    "supertype is not";
  const char* cond_illegal = "the supertype in an iftype condition can't use a "
    "type alias that is infinitely recursive";
  const char* guard_illegal = "the supertype in an iftype guard can't use a "
    "type alias that is infinitely recursive";
  const char* cond_count = "the subtype and the supertype in an iftype "
    "condition must have the same cardinality";
  const char* guard_count = "the subtype and the supertype in an iftype guard "
    "must have the same cardinality";

  const char* cases[][3] = {
    {"Three", cond_count, guard_count},
    {"Id[Three]", cond_count, guard_count},
    {"Id[String val]", cond_other, guard_other},
    {"(Want | None)", cond_other, guard_other},
    {"Loop", cond_illegal, guard_illegal},
    {"Id[M]", cond_illegal, guard_illegal},
    {"LoopInTuple", cond_illegal, guard_illegal},
    {"Nope", "can't find definition of 'Nope'",
      "can't find definition of 'Nope'"},
    {"Want[U8]", "too many type arguments", "too many type arguments"},
    {"Want val", "can't apply a capability to a tuple type alias",
      "can't apply a capability to a tuple type alias"},
    {"Nested", arrow, arrow},
    // Each of these viewpoints reduces to a `String val`.
    {"ViewU8[String ref, String val]", arrow, arrow},
    {"Default[View[String ref, String val]]", arrow, arrow},
    {"Default[box->String val]", arrow, arrow},
    // One that doesn't reduce.
    {"ViewU8[String ref, C]", arrow, arrow},
    {"OfU8[String val, U8]", args, args},
    {"OfU8[B, String val]", args, args},
    // The argument is in the tuple too, but the error is reported once.
    {"Id[(Array[OfU8[String val, U8]] val, U8)]", args, args},
    {"Unused[String val]", args, args}};

  for(auto& c : cases)
  {
    for(const char* form : {"cond", "guard", "and"})
    {
      SCOPED_TRACE(c[0]);
      SCOPED_TRACE(form);
      TearDown();
      SetUp();

      bool guard = strcmp(form, "cond") != 0;
      std::string iftype = std::string("iftype ") +
        ((strcmp(form, "and") == 0) ? "C <: Any val and " : "") +
        "(A, B) <: " + c[0];
      bool uses_illegal = (strstr(c[0], "Loop") != NULL) ||
        (strchr(c[0], 'M') != NULL);
      std::string src = std::string(decls) + (uses_illegal ? illegal : "") +
        "primitive P\n" +
        (guard ?
          "  fun f[A: Any val, B: Any val, C: Any val]() => None\n"
          "  fun f[A: Any val, B: Any val, C: Any val]() " + iftype +
          " => None\n" :
          "  fun f[A: Any val, B: Any val, C: Any val]() =>\n"
          "    " + iftype + " then None end\n");

      TEST_ERROR(src.c_str(), c[guard ? 2 : 1]);
    }
  }
}


// Whether an error, or what is added to one, contains `text`.
static bool errors_contain(errors_t* errors, const char* text)
{
  for(errormsg_t* e = errors_get_first(errors); e != NULL; e = e->next)
  {
    for(errormsg_t* f = e; f != NULL; f = f->frame)
    {
      if(strstr(f->msg, text) != NULL)
        return true;
    }
  }

  return false;
}

#define TUPLE_CONDITION_TYPES \
  "interface HasN\n" \
  "  fun get(): U8\n" \
  "interface HasInc\n" \
  "  fun ref inc()\n" \
  "type Pair is (U8, U8)\n" \
  "class C\n" \
  "  var n: U8 = 1\n" \
  "  fun get(): U8 => n\n" \
  "  fun ref inc() => n = 2\n" \
  "class Hold[A]\n" \
  "  var item: A\n" \
  "  new create(a: A) => item = consume a\n" \
  "  fun box peek(): this->A => item\n"

// In the then branch of an iftype with a tuple as its condition, an A is that
// tuple.
TEST_F(IftypeTest, TupleConditionOfOneTypeParameter)
{
  const struct
  {
    const char* condition;
    const char* body;
    const char* error;
  } cases[] =
  {
    {"A <: (U8, U8)", "let t: (U8, U8) = a", NULL},
    {"A <: Pair", "let t: (U8, U8) = a", NULL},
    {"A <: (U8, U8)", "let x: U8 = a._1", NULL},
    {"A <: (U8, U8)", "(let x, let y) = a; let z: U8 = y", NULL},
    {"A <: (U8, U8)", "let x: U8 = h.item._1 + h.peek()._2", NULL},
    {"A <: ((U8, U8), C ref)", "let x: U8 = a._1._2; a._2.inc()", NULL},
    {"A <: (U8, U8)", "a._3", "tuple index 2 is out of valid range"},
    {"A <: (U8, U8)", "let t: (U8, U16) = a",
      "right side must be a subtype of left side"},
    {"A <: (U8, U8)", "let t: (U8, U8, U8) = a",
      "right side must be a subtype of left side"},
    {"A <: (U8, U8)", "(let x, let y, let z) = a",
      "could not infer type of local"},
    {"A <: (U8, U8)", "a.foo()", "lookup on a tuple must take the form _X"},

    // Each element has its own capability.
    {"A <: (C iso, U8)", "let x: C iso = (consume a)._1", NULL},
    {"A <: (C iso, U8)", "let x: C iso = a._1",
      "right side must be a subtype of left side"},
    {"A <: (C iso, U8)", "(let x, let y) = consume a; let z: C iso = consume x",
      NULL},
    {"A <: (C iso, U8)", "let t: (C iso, U8) = a",
      "right side must be a subtype of left side"},
    {"A <: (C ref, C val)", "a._1.inc()", NULL},
    {"A <: (C ref, C val)", "a._2.inc()",
      "receiver type is not a subtype of target type"},
    {"A <: (C ref, C val)", "h.item._1.inc()",
      "receiver type is not a subtype of target type"},
    {"A <: (C ref, U8)", "let t: Any val = a",
      "right side must be a subtype of left side"},

    // A set has to become one capability, and needs a type.
    {"A <: (C #read, U8)", "let x = a._1; let y: C box = x", NULL},
    {"A <: (C #read, U8)", "a._1.inc()",
      "receiver type is not a subtype of target type"},
    {"A <: (C #read, U8)", "let x: C box = h.item._1; (let y, _) = h.item",
      NULL},
    {"A <: ((C #read | None), U8)", "let x: (C box | None) = a._1", NULL},
    {"A <: ((#read & C #any), U8)", "let x: C box = a._1", NULL},
    {"A <: (#read, U8)", "a._1", "this element has no type"},
    {"A <: ((None | (#read & C #any)), U8)", "let x: (None | C box) = a._1",
      NULL},
    {"A <: ((C #read, U8), U8)", "let x: C box = a._1._1", NULL},
    {"A <: ((#read | None), U8)", "let x = a._1", "this element has no type"},
    {"A <: ((#read, U8), U8)", "let x = a._1", "this element has no type"},
    {"A <: (#read, U8)", "(let x, let y) = a", "this element has no type"},
    {"A <: (#read, U8)", "(_, let y) = a; let z: U8 = y", NULL},

    // Only a value that is always one tuple has elements.
    {"A <: ((U8, U8) | None)", "(let x, let y) = a",
      "could not infer type of local"},
    {"A <: ((U8, U8) | None)",
      "match a | (let x: U8, let y: U8) => x | None => U8(0) end", NULL},

    // The parts of an `&` are combined, also with a union in it.
    {"A <: ((U8, Any val) & (Any val, U8))", "let x: U8 = a._1 + a._2", NULL},
    {"A <: ((U8, Any val) & (Any val, U8))",
      "(let x, let y) = a; let t: (U8, U8) = a; let z: U8 = x + y", NULL},
    {"A <: (((U8, U8) | None) & (Any val, Any val))", "let x: U8 = a._1", NULL},
    {"A <: (((U8, U8) | None) & (Any val, Any val))",
      "match a._1 | (let x: U8, let y: U8) => x end",
      "this pattern can never match"},
    {"A <: (Left & Right)", "(let x, let y) = a; let t: (U8, U8) = a", NULL},
    {"A <: (((U8, Any val) | (U16, Any val)) & "
      "((Any val, U8) | (Any val, U16)))",
      "(let x, let y) = a; let z: (U8 | U16) = x", NULL},
    // A C isn't a String.
    {"A <: (((C ref, U8) | (String ref, U16)) & (C #any, Any #any))",
      "let x: C ref = a._1; let y: U8 = a._2", NULL},
    {"A <: ((C #any, U8) & Any #share)", "let x: C tag = a._1", NULL},
    // Only a tuple meets both unions.
    {"A <: (((U8, U8) | None) & ((U8, U8) | C ref))",
      "let x: U8 = a._1; (let y: U8, _) = a", NULL},
    {"A <: ((U8, U8) & (Any val, U8, U8))", "a._1", "couldn't find '_1'"},
    {"A <: ((C #read, U8) & (Any val, Any val))", "let x: C val = a._1", NULL},

    // The subject has a `!` or a `^`.
    {"A! <: (C tag, U8)", "let x: U8 = a._2", NULL},
    {"A^ <: (C iso^, U8)", "let x: C iso = (consume a)._1", NULL},
    // B can be anything.
    {"A! <: (B, U8)", "let x: U8 = a._2", NULL},
    {"A! <: (B, U8)", "(_, let x) = a; let y: U8 = x", NULL},
    {"A^ <: ((B | None), U8)", "let x: U8 = a._2", NULL},

    {"A <: (A, U8)", "None", "can't appear directly in its own constraint"},
    {"A <: ((C ref & C val), U8)", "None", "has no valid capability"},
    {"A <: ((C ref, U8) & (C val, U8))", "None", "has no valid capability"},
    {"A <: (RefPair & ValPair)", "None", "has no valid capability"},
    {"A <: (((C ref, U8) | (C ref, U16)) & (C val, U8))", "None",
      "has no valid capability"},
    {"A <: ((C ref, U8) & Any val)", "None", "has no valid capability"},
    {"A <: ((RefPair | ValPair) & ValPair)", "let x: C val = a._1", NULL},
    {"A <: NoCap", "None", "has no valid capability"},
    {"A <: (NoCap, U8)", "None", "has no valid capability"},
    {"A <: (NoCap | None)", "None", NULL},
    // A capability alone is no type through a viewpoint either.
    {"A <: (#read, U8)", "h.item._1", "this element has no type"},
    {"A <: (#read, U8)", "(let x, _) = h.item", "this element has no type"},
    {"A <: (Array[A] ref, U8)", "None", NULL},
    {"A <: (box->C ref, U8)", "None",
      "arrow types can't be used as type constraints"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(TUPLE_CONDITION_TYPES
      "type Left is (U8, Any val)\n"
      "type Right is (Any val, U8)\n"
      "type NoCap is ((C ref & C val), U8)\n"
      "type RefPair is (C ref, U8)\n"
      "type ValPair is (C val, U8)\n"
      "primitive P\n"
      "  fun f[A, B](a: A, h: Hold[A] box) =>\n"
      "    iftype ") + c.condition + " then\n"
      "      " + c.body + "\n"
      "      None\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      TEST_ERROR(src.c_str(), c.error);
    }
  }
}


// Other forms of the condition, and what the constraint of the type parameter
// adds to it.
TEST_F(IftypeTest, TupleConditionForms)
{
  for(const char* method : {
    "fun f[A, B](a: A, b: B) =>\n"
    "    iftype (A, B) <: ((U8, U8), U8) then let x: U8 = a._1 + b end",
    "fun f[A, B](a: A, b: B) =>\n"
    "    iftype (A, B) <: PairAndU8 then let x: U8 = a._1 + b end",
    "fun f[A, B](a: A, b: B) => None\n"
    "  fun f[A, B](a: A, b: B) iftype (A, B) <: ((U8, U8), U8) =>\n"
    "    let x: U8 = a._1 + b",
    "fun f[A, B](a: A, b: B) => None\n"
    "  fun f[A, B](a: A, b: B) iftype A <: (U8, U8) and B <: U8 =>\n"
    "    let x: U8 = a._1 + b",
    "fun f[A](a: A) => None\n"
    "  fun f[A](a: A) iftype A <: (U8, U8) or A <: (U8, U16) =>\n"
    "    (let x, let y) = a; let z: (U8 | U16) = y",

    // One condition inside another one.
    "fun f[A](a: A) =>\n"
    "    iftype A <: ((U8, U8) | None) then\n"
    "      iftype A <: (U8, U8) then\n"
    "        (let x, let y) = a; let z: U8 = x + a._2\n"
    "      end\n"
    "    end",
    "fun f[A](a: A) =>\n"
    "    iftype A <: (Any val, U8) then\n"
    "      iftype A <: (U8, Any val) then\n"
    "        let t: (U8, U8) = a; (let x, let y) = a\n"
    "      end\n"
    "    end",

    "fun f[A](a: A) =>\n"
    "    iftype A <: Left then\n"
    "      iftype A <: Right then let t: (U8, U8) = a; (let x, let y) = a end\n"
    "    end",

    // Without the constraint, the C could be a ref.
    "fun f[A: Any val](a: A, h: Hold[A] box) =>\n"
    "    iftype A <: (C #read, U8) then\n"
    "      let x: C val = a._1\n"
    "      (let y, _) = a\n"
    "      let t: (C val, U8) = a\n"
    "      let z: C val = h.item._1\n"
    "      match a | (let c: C val, _) => None end\n"
    "    end",
    "fun f[A: Any #send](a: A) =>\n"
    "    iftype A <: (C #read, U8) then (let x, let y) = a end",
    "fun f[A: Any val](a: A) =>\n"
    "    iftype A <: ((U8, U8) | (U16, U16)) then\n"
    "      (let x, let y) = a; let z: (U8 | U16) = x\n"
    "    end",

    // B is an A, so the condition counts for it too.
    "fun f[A: Any val, B: A](b: B) =>\n"
    "    iftype A <: (U8, U8) then let x: U8 = b._1 end",

    // The first case can't keep the C.
    "fun f[A](a: A): U8 =>\n"
    "    iftype A <: (C iso, Bool) then\n"
    "      match consume a\n"
    "      | (let c: C iso, true) => 1\n"
    "      | (let c: C iso, _) => 2\n"
    "      end\n"
    "    else 0 end"})
  {
    std::string src = std::string(TUPLE_CONDITION_TYPES
      "type PairAndU8 is ((U8, U8), U8)\n"
      "type Left is (U8, Any val)\n"
      "type Right is (Any val, U8)\n"
      "primitive P\n"
      "  ") + method + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// In a box method, an element has the same type as a field with that type.
TEST_F(IftypeTest, TupleConditionThroughAViewpoint)
{
  DO(test_compile(
    "class C\n"
    "class H[A]\n"
    "  let item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun one(c: this->C): this->C =>\n"
    "    iftype A <: (C ref, U8) then item._1 else c end\n"
    "  fun two(c: this->C): this->C =>\n"
    "    iftype A <: (C ref, U8) then (let x, _) = item; x else c end",
    "expr"));

  // The type of `item._1` is a this->C, and not a C.
  TearDown();
  SetUp();
  TEST_ERROR(
    "class C\n"
    "class H[A]\n"
    "  let item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun one(c: C): C =>\n"
    "    iftype A <: (C ref, U8) then item._1 else c end",
    "function body isn't the result type");
}


// An element of a tuple behind a viewpoint has the `!` and the `^` that are
// around the viewpoint. In `val->((iso->A)!)`, the `!` applies to what `iso->A`
// gives, and then `val->` applies to that.
TEST_F(IftypeTest, ElementOfAViewpointKeepsItsModifiers)
{
  const char* iso = "[A: Any #any](h: Cell[A] iso)";
  const char* trn = "[A: Any #any](h: Cell[A] trn)";

  const struct
  {
    const char* signature;
    const char* condition;
    const char* value;
    const char* element;
    const char* pattern;
    const char* fits;
    const char* stronger;
  } cases[] =
  {
    // Reading `v` leaves the object in `v` too, so an iso^ is only a tag, and a
    // trn^ is only a box.
    {iso, "(C #read, U8)", "v", "_1", "(%s, _)", "tag", "val"},
    {iso, "(C iso, U8)", "v", "_1", "(%s, _)", "tag", "box"},
    {iso, "(C val, U8)", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(U8, C ref)", "v", "_2", "(_, %s)", "tag", "val"},
    {iso, "((C ref, U8), U8)", "v", "_1._1", "((%s, _), _)", "tag", "val"},
    {trn, "(C ref, U8)", "v", "_1", "(%s, _)", "box", "val"},
    {"[A: Any #any, T: Cell[A] iso](h: T)", "(C ref, U8)", "v", "_1",
      "(%s, _)", "tag", "val"},
    // If the other element can be non-sendable too, this one can be a val.
    // Otherwise, it's an iso^ or a trn^.
    {iso, "(C ref, C #read)", "v", "_1", "(%s, _)", "tag", "val"},
    {iso, "(C ref, (C ref | U8))", "v", "_1", "(%s, _)", "tag", "val"},
    {trn, "(C ref, C #read)", "v", "_1", "(%s, _)", "box", "val"},
    {"[B, A: Any #any](h: Cell[A] iso)", "(C ref, B)", "v", "_1", "(%s, _)",
      "tag", "val"},
    // If the other element is never sendable, this one is always a val. It's a
    // tag if the other one can be sendable.
    {iso, "(C ref, C ref)", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(C #read, C ref)", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(C #read, C ref)", "v", "_2", "(_, %s)", "tag", "val"},
    {iso, "(C ref, Any box)", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(C ref, (C ref | C box))", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "((C ref, U8), C ref)", "v", "_1._1", "((%s, _), _)", "val", "ref"},
    {iso, "((C ref, C ref), U8)", "v", "_1._2", "((_, %s), _)", "val", "ref"},
    {trn, "(C ref, C ref)", "v", "_1", "(%s, _)", "val", "ref"},
    {"[B: C ref, A: Any #any](h: Cell[A] iso)", "(C ref, B)", "v", "_1",
      "(%s, _)", "val", "ref"},
    {"[B: C #read, A: Any #any](h: Cell[A] iso)", "(C ref, B)", "v", "_1",
      "(%s, _)", "tag", "val"},
    {iso, "((C ref, U8), C ref)", "v", "_2", "(_, %s)", "val", "ref"},
    {iso, "(C ref, (C ref, U8))", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(C ref, (C #read, U8))", "v", "_1", "(%s, _)", "tag", "val"},
    {iso, "(C ref, RefC)", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(C ref, (C ref & I ref))", "v", "_1", "(%s, _)", "val", "ref"},
    {iso, "(C ref, (C #read & I #read))", "v", "_1", "(%s, _)", "tag", "val"},
    {"[D: C ref, B: D, A: Any #any](h: Cell[A] iso)", "(C ref, B)", "v", "_1",
      "(%s, _)", "val", "ref"},
    {"[B: C val, A: Any #any](h: Cell[A] iso)", "(C ref, B ref)", "v", "_1",
      "(%s, _)", "val", "ref"},
    {"[B: C ref, A: Any #any](h: Cell[A] iso)", "(C ref, B val)", "v", "_1",
      "(%s, _)", "tag", "val"},
    // The modifiers around a written viewpoint.
    {"[A: Any #any](a: val->(IsoTo[A]!))", "(C ref, U8)", "a", "_1", "(%s, _)",
      "tag", "val"},
    {"[A](a: iso->A)", "(C ref, U8)", "(consume a)", "_1", "(%s, _)", "iso",
      NULL},
    {"[A](a: trn->A)", "(C trn, U8)", "(consume a)", "_1", "(%s, _)", "trn",
      "iso"},
    {"[A: Any #any](a: trn->(TrnTo[A]^))", "(C trn, U8)", "(consume a)", "_1",
      "(%s, _)", "trn", "iso"}
  };

  for(const auto& c : cases)
  {
    for(const char* cap : {c.fits, c.stronger})
    {
      if(cap == NULL)
        continue;

      bool is_local = strcmp(c.value, "v") == 0;
      std::string typed = std::string("let x: C ") + cap;
      std::string pattern = c.pattern;
      pattern.replace(pattern.find("%s"), 2, typed);
      std::string untyped = c.pattern;
      untyped.replace(untyped.find("%s"), 2, "let y");

      for(const std::string& use : {typed + " = " + c.value + "." + c.element,
        pattern + " = " + c.value, untyped + " = " + c.value + "; " + typed +
        ((c.value[0] == '(') ? " = consume y" : " = y")})
      {
        std::string src = std::string(
          "interface I\n"
          "class C\n"
          "type RefC is C ref\n"
          "class Cell[A]\n"
          "  var f: A\n"
          "  new create(a: A) => f = consume a\n"
          "type IsoTo[A: Any #any] is iso->A\n"
          "type TrnTo[A: Any #any] is trn->A\n"
          "primitive P\n"
          "  fun f") + c.signature + " =>\n"
          "    iftype A <: " + c.condition + " then " +
          (is_local ? "let v = (consume h).f; " : "") + use + " end\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(cap == c.fits)
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          DO(test_error(src.c_str(), "expr"));
          EXPECT_TRUE(errors_contain(opt.check.errors,
            "right side must be a subtype of left side"));
        }
      }
    }
  }
}


// A type argument that fits `Any ref` can be a tuple of two objects, which can
// refer to each other. So it depends on the type argument whether the element
// is an iso^.
TEST_F(IftypeTest, ElementOfAViewpointThatCanBeATuple)
{
  const struct
  {
    const char* condition;
    const char* type;
    bool valid;
  } cases[] =
  {
    {"(C ref, U8)", "C iso", true},
    {"(Any ref, U8)", "Any val", true},
    {"(Any ref, U8)", "Any iso", false}
  };

  for(const auto& c : cases)
  {
    for(const char* element : {"let x: %s = (consume h).f._1",
      "(let x: %s, _) = (consume h).f"})
    {
      std::string use = element;
      use.replace(use.find("%s"), 2, c.type);
      std::string src = std::string(
        "class C\n"
        "class Cell[A]\n"
        "  var f: A\n"
        "  new create(a: A) => f = consume a\n"
        "primitive P\n"
        "  fun f[A: Any #any](h: Cell[A] iso) =>\n"
        "    iftype A <: ") + c.condition + " then " + use + " end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.valid)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        DO(test_error(src.c_str(), "expr"));
        EXPECT_TRUE(errors_contain(opt.check.errors,
          "right side must be a subtype of left side"));
      }
    }
  }
}


// A C iso stays an iso^ also where two other elements aren't sendable.
TEST_F(IftypeTest, SendableElementOfAViewpointStaysIsolated)
{
  for(const char* condition : {"(C iso, C ref, C ref)", "(C iso, Any ref)",
    "(C iso, C ref, C #read)", "((C iso, C ref), C ref)"})
  {
    for(const char* cap : {"iso", "trn"})
    {
      bool nested = condition[1] == '(';
      bool three = strchr(condition, ',') != strrchr(condition, ',');
      const char* uses[] =
      {
        nested ? "let x: C iso = (consume h).f._1._1" :
          "let x: C iso = (consume h).f._1",
        nested ? "((let x: C iso, _), _) = (consume h).f" :
          three ? "(let x: C iso, _, _) = (consume h).f" :
          "(let x: C iso, _) = (consume h).f"
      };

      for(const char* use : uses)
      {
        std::string src = std::string(
          "class C\n"
          "class Cell[A]\n"
          "  var f: A\n"
          "  new create(a: A) => f = consume a\n"
          "primitive P\n"
          "  fun f[A: Any #any](h: Cell[A] ") + cap + ") =>\n"
          "    iftype A <: " + condition + " then\n"
          "      " + use + "\n"
          "    end\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        DO(test_compile(src.c_str(), "expr"));
      }
    }
  }
}


// An ephemeral viewpoint on a condition with several tuples. An element needs a
// match if it has a capability set in one of them, or if the downgrade to a val
// depends on the type argument. A `_` can always take it. `v._1` needs a single
// tuple, and a (U8, C iso^) and a (U8, C val) don't combine into one.
TEST_F(IftypeTest, ElementOfAViewpointOnSeveralTuples)
{
  const char* unknown = "can't read this element, because the value comes from "
    "an iso^ or a trn^ viewpoint and can be one of several tuples";
  const struct
  {
    const char* condition;
    const char* use;
    const char* error;
  } cases[] =
  {
    {"((C #read, U8) | (C iso, U8))", "(_, let x: U8) = v", NULL},
    {"((C #read, U8) | (C iso, U8))", "(let _, let x: U8) = v", NULL},
    {"((C #read, U8) | (C iso, U8))", "(let x, _) = v", unknown},
    {"((C #read, U8) | (C iso, U8))", "(let x: C tag, _) = v", unknown},
    {"((C #read, U8) | (C iso, U8))", "(let _: C tag, _) = v", unknown},
    {"((C #read, U8) | (C iso, U8))", "(o.f, _) = v", unknown},
    {"((C #read, U8) | (C iso, U8))", "let x: U8 = v._2", "couldn't find '_2'"},
    {"(((C #read, U8), U8) | ((C iso, U8), U8))", "((_, let x: U8), _) = v",
      NULL},
    {"(((C #read, U8), U8) | ((C iso, U8), U8))", "((let x, _), _) = v",
      unknown},
    {"(((C #read, U8), U8) | ((C iso, U8), U8))", "(let x, _) = v", unknown},
    // Only an element has several tuples.
    {"(((C #read, U8) | (C iso, U8)), U8)", "((let x: C tag, _), _) = v",
      unknown},
    {"(((C #read, U8) | (C iso, U8)), U8)", "((_, let x: U8), _) = v", NULL},
    // The value can come from other places too.
    {"((C #read, U8) | (C iso, U8))",
      "(let x: C tag, _) = if true then v else (C, 1) end", unknown},
    {"((C #read, U8) | (C iso, U8))",
      "(let x: C tag, _) = try error else v end", unknown},
    // Here it depends on the type argument whether the tuple has two parts that
    // aren't sendable.
    {"((C ref, U8) | (C ref, C #read))", "(let x: C tag, _) = v", unknown},
    {"((C ref, U8) | (C ref, C #read))", "(_, _) = v", NULL},
    {"((C ref, C ref) | (C val, C box))", "(let x: C tag, _) = v", unknown},
    // It always has two, so each of them is a val.
    {"((C ref, C ref) | (C box, C ref))", "(let x: C val, _) = v", NULL},
    {"((C ref, C ref) | (C box, C ref))", "let x: C val = v._1", NULL},
    {"((C #read, C ref, C ref) | (C box, C ref, C ref))",
      "(let x: C val, _, _) = v", NULL},
    {"(((C ref, C ref), U8) | ((C box, C ref), U8))", "(_, let x: U8) = v",
      NULL},
    {"((RefC, C ref) | (C box, C ref))", "(let x: C val, _) = v", NULL},
    {"(((C ref & I ref), C ref) | (C box, C ref))", "(let x: C val, _) = v",
      NULL},
    // An iso stays an iso.
    {"((C iso, C ref, C ref) | (C box, C ref, C ref))",
      "(let x: C tag, _, _) = v", unknown},
    // Only one part isn't sendable, so nothing downgrades.
    {"((U8, C ref) | (U8, C val))", "(let x: U8, _) = v", NULL},
    {"((U8, C ref) | (U8, C val))", "(_, let x: C tag) = v", NULL},
    {"((U8, C ref) | (U8, C val))", "(_, let x: C val) = v",
      "right side must be a subtype of left side"},
    {"((U8, C ref) | (U8, C val))", "let x: U8 = v._1", "couldn't find '_1'"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "interface I\n"
      "class C\n"
      "type RefC is C ref\n"
      "class Cell[A]\n"
      "  var f: A\n"
      "  new create(a: A) => f = consume a\n"
      "primitive P\n"
      "  fun f[A: Any #any](h: Cell[A] iso, o: Cell[C tag] iso) =>\n"
      "    iftype A <: ") + c.condition + " then\n"
      "      let v = (consume h).f\n"
      "      " + c.use + "\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


// The type parameter with several tuples can also be an element itself, or the
// value can come from a branch of an iftype. A viewpoint that isn't ephemeral
// never needs a match.
TEST_F(IftypeTest, ElementOnSeveralTuplesInAnotherPlace)
{
#define SEVERAL "((C #read, U8) | (C iso, U8))"
  const char* unknown = "can't read this element, because the value comes from "
    "an iso^ or a trn^ viewpoint and can be one of several tuples";
  const struct
  {
    const char* signature;
    const char* body;
    const char* error;
  } cases[] =
  {
    {"[A: Any #any, D: Any #any](h: Cell[(A, D)] iso)", "iftype A <: " SEVERAL
      " then let v = (consume h).f; ((let x, _), _) = v end", unknown},
    {"[A: Any #any, D: Any #any](h: Cell[(A, D)] trn)", "iftype A <: " SEVERAL
      " then let v = (consume h).f; ((let x: C tag, _), _) = v end", unknown},
    // D can be non-sendable, so it isn't known if the other parts downgrade.
    {"[A: Any #any, D: Any #any](h: Cell[(A, D)] iso)", "iftype A <: " SEVERAL
      " then let v = (consume h).f; ((_, let x: U8), _) = v end", unknown},
    {"[A: Any #any](h: Cell[(A, U8)] iso)", "iftype A <: " SEVERAL
      " then let v = (consume h).f; ((_, let x: U8), _) = v end", NULL},
    {"[A: Any #any](h: Cell[(A, U8)] iso)", "iftype A <: " SEVERAL
      " then let v = (consume h).f; ((let x: C tag, _), _) = v end", unknown},
    // Each condition on A counts.
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((C ref, C #read) | "
      "(C box, C #read)) then iftype A <: (Any #any, C ref) then "
      "(let x: C tag, _) = (consume h).f end end", NULL},
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((C ref, C #read) | "
      "(C box, C #read)) then (let x: C tag, _) = (consume h).f end", unknown},
    // The capability that is written for B counts, and not the one of B.
    {"[B: C #any, A: Any #any](h: Cell[A] iso)", "iftype A <: ((C ref, B val) "
      "| (C box, B val)) then (let x: C tag, _) = (consume h).f end", NULL},
    {"[B: C #any, A: Any #any](h: Cell[A] iso)", "iftype A <: ((C ref, B box) "
      "| (C box, B box)) then (let x: C val, _) = (consume h).f end", NULL},
    {"[B: C #any, A: Any #any](h: Cell[A] iso)", "iftype A <: ((C ref, B) | "
      "(C box, B)) then (let x: C tag, _) = (consume h).f end", unknown},
    // B can be an iso, unless its constraint says something else.
    {"[B, A: Any #any](h: Cell[A] iso)", "iftype A <: ((B, C ref, C ref) | "
      "(B, C box, C ref)) then (let x, _, _) = (consume h).f end", unknown},
    {"[B: C ref, A: Any #any](h: Cell[A] iso)", "iftype A <: ((B, C ref) | "
      "(B, C box)) then (_, let x: C val) = (consume h).f end", NULL},
    // As an element, B stays as it is.
    {"[B: C #read, A: Any #any](h: Cell[A] iso)", "iftype A <: ((B, U8) | "
      "(C iso, U8)) then (let x: C tag, _) = (consume h).f end", NULL},
    // Two equivalent tuples are one.
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, AB) | "
      "(Any ref, BA)) then (let x, _) = (consume h).f end", NULL},
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, AB) | "
      "(Any ref, U8)) then (let x, _) = (consume h).f end", unknown},
    // So are two that are the same, also if that's from two conditions.
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, U8) | "
      "(Any ref, U8)) then (_, let x: U8) = (consume h).f end", NULL},
    {"[B: C #read, A: Any #any](h: Cell[A] iso)", "iftype A <: ((C ref, B) | "
      "(C ref, B)) then (let x: C tag, _) = (consume h).f end", NULL},
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, U8) | "
      "(Any ref, (U8 | None))) then iftype A <: (Any ref, U8) then "
      "(_, let x: U8) = (consume h).f end end", NULL},
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, U8) | "
      "(Any ref, (U8 | None))) then iftype A <: (Any ref, U8) then "
      "let x: U8 = (consume h).f._2 end end", NULL},
    // Or if they're the same type, but written in two ways.
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, (U8 | U8)) | "
      "(Any ref, U8)) then (_, let x: U8) = (consume h).f end", NULL},
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((Any ref, (U8 | Any val)) "
      "| (Any ref, U8)) then iftype A <: (Any ref, U8) then "
      "(_, let x: Any tag) = (consume h).f end end", NULL},
    {"[A](h: Cell[A] iso)", "iftype A <: ((((Any ref, U8) | (Any ref, U8)), "
      "U8) | ((Any ref, U8), U8)) then (_, let x: U8) = (consume h).f end",
      NULL},
    // A box fits both, but the first one can also be something else.
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((C #read, U8) | "
      "(C box, U8)) then (_, let x: U8) = (consume h).f end", NULL},
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((C #read, U8) | "
      "(C box, U8)) then (let x: C tag, _) = (consume h).f end", unknown},
    // Two equivalent structs can't be joined, so these are two.
    {"[A](h: Cell[A] iso)", "iftype A <: ((Any ref, S[AB] val) | "
      "(Any ref, S[BA] val)) then (let x: Any tag, _) = (consume h).f end",
      unknown},
    // A tuple counts although it's a subtype of the other one.
    {"[A: Any #any](h: Cell[A] iso)", "iftype A <: ((C #read, U8) | (C box, "
      "U8)) then (let x: C tag, _) = (consume h).f end", unknown},
    {"[A: Any #any](h: Cell[A] trn)", "iftype A <: " SEVERAL
      " then (let x: C tag, _) = (consume h).f end", unknown},
    {"[A: Any #any](h: Cell[A] ref)", "iftype A <: " SEVERAL
      " then (let x: C tag, _) = h.f end", NULL},
    {"[A: Any #any](h: Cell[A] box)", "iftype A <: " SEVERAL
      " then (let x: C tag, _) = h.f end", NULL},
    {"[W: C ref, T: C iso, A: Any #any](v: W->T^->A)", "iftype A <: " SEVERAL
      " then (let x: C tag, _) = v end", unknown},
    {"[A: Any #any, B](h: Cell[A] iso, b: B)", "iftype A <: " SEVERAL
      " then (let x, _) = iftype B <: (C tag, #read) then b "
      "else (consume h).f end end", unknown},
    {"[A: Any #any, B](h: Cell[A] iso, b: B)", "iftype A <: " SEVERAL
      " then (let x: C tag, _) = iftype B <: (C tag, U8) then b "
      "else (consume h).f end end", unknown},
    {"[A: Any #any, B](h: Cell[A] iso, b: B)", "iftype A <: " SEVERAL
      " then (let x: C tag, _) = iftype B <: U8 then (consume h).f "
      "else (C, 1) end end", unknown},
    {"[A: Any #any, B](h: Cell[A] iso, b: B)", "iftype A <: " SEVERAL
      " then (_, let x: U8) = iftype B <: (C tag, U8) then b "
      "else (consume h).f end end", NULL}
  };
#undef SEVERAL

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "interface val AB\n"
      "  fun a(): U8\n"
      "  fun b(): U8\n"
      "interface val BA\n"
      "  fun b(): U8\n"
      "  fun a(): U8\n"
      "struct S[X: Any val]\n"
      "class C\n"
      "class Cell[A]\n"
      "  var f: A\n"
      "  new create(a: A) => f = consume a\n"
      "primitive P\n"
      "  fun f") + c.signature + " =>\n"
      "    " + c.body + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


// The viewpoint can be in an alias, or in a union with a tuple.
TEST_F(IftypeTest, ElementOfAnAliasedViewpointOnSeveralTuples)
{
  const char* unknown = "can't read this element, because the value comes from "
    "an iso^ or a trn^ viewpoint and can be one of several tuples";
  const struct
  {
    const char* type;
    const char* use;
    const char* error;
  } cases[] =
  {
    {"View[T, A]!", "(_, let x: U8) = v", NULL},
    {"View[T, A]!", "(let x: C tag, _) = v", unknown},
    {"View[T, A]!", "let x: C tag = v._1", "couldn't find '_1'"},
    {"Same[T, A]", "(let x: C tag, _) = v", unknown},
    {"(View[T, A]! | (C tag, U8))", "(_, let x: U8) = v", NULL},
    {"(View[T, A]! | (C tag, U8))", "(let x: C tag, _) = v", unknown}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "type View[T: C iso, A: Any #any] is T^->A\n"
      "type Same[T: C iso, A: Any #any] is View[T, A]!\n"
      "primitive P\n"
      "  fun f[T: C iso, A: Any #any](v: ") + c.type + ") =>\n"
      "    iftype A <: ((C #read, U8) | (C iso, U8)) then " + c.use + " end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


TEST_F(IftypeTest, OldValueOfAFieldUsesTheCondition)
{
  // The old value of a trn field is a val if the object is a trn or an iso. The
  // condition says what the field can hold.
  const char* one = "(C trn, U8)";
  const char* val = "(C val, C trn)";
  const char* ref = "(C ref, U8)";
  const char* iso = "(C iso, U8)";
  const char* either = "(C trn | D val)";
  const char* mixed = "(C trn | D box)";
  const char* send = "(C iso | D val)";
  const char* unique = "(C iso | D trn)";

  const struct
  {
    const char* cap;
    const char* condition;
    const char* type;
    const char* index;
    bool valid;
  } cases[] =
  {
    {"trn", one, "C val", "._1", true},
    {"trn", one, "C trn", "._1", false},
    {"trn", one, "(C val, U8)", "", true},
    {"trn", val, "(C val, C val)", "", true},
    {"trn", val, "(C val, C trn)", "", false},
    {"trn", ref, "C box", "._1", true},
    {"trn", ref, "C val", "._1", false},
    {"trn", ref, "C ref", "._1", false},
    {"trn", either, "Any val", "", true},
    {"trn", either, "Any trn", "", false},
    {"trn", mixed, "Any box", "", true},
    {"trn", mixed, "Any val", "", false},
    {"trn", iso, "C iso", "._1", true},
    {"trn", send, "(C iso | D val)", "", true},
    {"trn", unique, "Any tag", "", true},
    {"trn", unique, "Any iso", "", false},
    {"iso", either, "Any val", "", true},
    {"iso", iso, "C iso", "._1", true},
    {"iso", send, "(C iso | D val)", "", true},
    {"iso", unique, "Any tag", "", true},
    {"iso", unique, "Any iso", "", false},
    {"iso", one, "C val", "._1", true},
    {"iso", one, "C trn", "._1", false},
    {"iso", val, "(C val, C val)", "", true},
    {"iso", ref, "C tag", "._1", true},
    {"iso", ref, "C box", "._1", false},
    {"ref", one, "C trn", "._1", true},
    {"ref", ref, "C ref", "._1", true}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "class D\n"
      "class Cell[A]\n"
      "  var f: A\n"
      "  new create(a: A) => f = consume a\n"
      "primitive Use\n"
      "  fun apply[T, N](old: T, next: Cell[N] iso): Cell[N] iso^ =>\n"
      "    consume next\n"
      "primitive P\n"
      "  fun f[A: Any #any](h: Cell[A] ") + c.cap + ", next: Cell[A] iso) =>\n"
      "    iftype A <: " + c.condition + " then\n"
      "      h.f = Use[" + c.type + ", A]((consume h.f)" + c.index + ",\n"
      "        consume next).f\n"
      "    end\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.valid)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors,
        "argument not assignable to parameter"));
    }
  }
}


TEST_F(IftypeTest, OldValueOfAFieldUsesTheConstraint)
{
  const char* src =
    "class C\n"
    "class D\n"
    "class Cell[A]\n"
    "  var f: A\n"
    "  new create(a: A) => f = consume a\n"
    "primitive P\n"
    "  fun f[A: (C trn | D val)](h: Cell[A] trn, next: A): Any val =>\n"
    "    h.f = consume next\n";

  DO(test_compile(src, "expr"));
}


// A whole tuple behind a viewpoint has the same types as its elements.
TEST_F(IftypeTest, TupleBehindAViewpointFitsATuple)
{
  const char* one = "(C #read, C ref)";
  const char* nested = "((C #read, C ref), U8)";
  const char* both = "((C ref, C ref) | (C box, C ref))";
  const char* some = "((C ref, C ref) | (C #read, C ref))";
  const char* three = "(C iso, C ref, C ref)";
  const char* none = "((C #read, C ref) | None)";

  const struct
  {
    const char* cap;
    const char* condition;
    const char* use;
    bool valid;
  } cases[] =
  {
    {"iso", one, "let x: (C val, C tag) = v", true},
    {"iso", one, "let x: (C val, C val) = v", false},
    {"trn", one, "let x: (C val, C box) = v", true},
    {"trn", one, "let x: (C val, C val) = v", false},
    {"iso", one, "take(v)", true},
    {"iso", one, "let x: (C val, C tag) = if true then v else (c, c) end",
      true},
    {"iso", one, "(let x: C val, _) = iftype B <: (C val, #read) then b "
      "else v end", true},
    {"iso", one, "(_, let x: C val) = iftype B <: (#read, C val) then b "
      "else v end", false},
    {"iso", nested, "let x: ((C val, C tag), U8) = v", true},
    {"iso", nested, "let x: ((C val, C val), U8) = v", false},
    {"iso", both, "let x: (C val, C val) = v", true},
    {"iso", some, "let x: (C val, C tag) = v", true},
    {"iso", some, "let x: (C val, C val) = v", false},
    {"iso", three, "let x: (C iso, C val, C val) = consume v", true},
    {"iso", none, "let x: ((C val, C tag) | None) = v", true},
    {"iso", none, "let x: ((C val, C val) | None) = v", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "class Cell[A]\n"
      "  var f: A\n"
      "  new create(a: A) => f = consume a\n"
      "primitive P\n"
      "  fun take(t: (C val, C tag)) => None\n"
      "  fun f[A: Any #any, B](h: Cell[A] ") + c.cap + ", b: B, c: C val) =>\n"
      "    iftype A <: " + c.condition + " then\n"
      "      let v = (consume h).f\n"
      "      " + c.use + "\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.valid)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors,
        "right side must be a subtype of left side"));
    }
  }
}


// Each target of a tuple pattern takes its element from each branch of an
// iftype. So an element that goes to a `_` doesn't need a type outside of it.
TEST_F(IftypeTest, DiscardedElementOfAnIftypeNeedsNoType)
{
  const struct
  {
    const char* use;
    const char* error;
  } cases[] =
  {
    {"(let x, _) = iftype A <: (U8, #read) then a else (U8(0), \"\") end; "
      "let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: (String val, #read) then a else (U8(0), \"\") "
      "end; let y: (U8 | String) = x", NULL},
    {"(let x, _) = iftype A <: (U8, #read) then a elseif A <: (#read, U8) then "
      "(U8(1), a) else (U8(0), \"\") end; let y: U8 = x", NULL},
    {"((let x, _), _) = iftype A <: ((U8, #read), #any) then a else "
      "((U8(0), \"\"), U8(1)) end; let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: (U8, #read) then a else return end; "
      "let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: (U8, #read) then iftype B <: (U8, #any) then b "
      "else a end else (U8(0), \"\") end; let y: U8 = x", NULL},
    {"(_, let x) = iftype A <: (#read, U8) then a else (\"\", U8(0)) end; "
      "let y: U8 = x", NULL},
    {"(let x, let _) = (iftype A <: (U8, #read) then a else (U8(0), \"\") "
      "end); let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: (U8, #read) then a else iftype B <: (U8, #read) "
      "then b else (U8(0), \"\") end end; let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: (S1 val, #read) then a else (S2, \"\") end",
      "a struct can't be a member of"},
    {"(o.f, _) = iftype A <: (C val, #read) then a else (c, \"\") end", NULL},
    {"(o.f, _) = iftype A <: (C ref, #read) then a else (c, \"\") end",
      "not safe to write right side to left side"},
    {"(let x, let y) = iftype A <: (U8, #read) then a else (U8(0), \"\") end",
      "this element has no type"},
    {"(let x, _) = iftype A <: (C #read, #send) then a else (c, U8(1)) end; "
      "let y: C val = x", "right side must be a subtype of left side"},
    {"(let x, _) = iftype A <: (U8, #read) then a else U8(1) end",
      "could not infer type of local"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "struct S1\n"
      "struct S2\n"
      "  new val create() => None\n"
      "class Cell[A]\n"
      "  var f: A\n"
      "  new create(a: A) => f = consume a\n"
      "primitive P\n"
      "  fun f[A, B](a: A, b: B, c: C val, o: Cell[C box] iso): None =>\n"
      "    ") + c.use + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


// A literal in another branch gets its type from the same element, also if the
// whole value has no number type outside of the iftype.
TEST_F(IftypeTest, LiteralNextToADiscardedElementOfAnIftype)
{
  const char* none = "could not infer literal type, no valid types found";
  const char* several = "Multiple possible types for literal";

  const struct
  {
    const char* use;
    const char* error;
  } cases[] =
  {
    {"(let x, _) = iftype A <: (U8, #read) then a else (3, \"\") end; "
      "let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: (F32, #read) then a else (3.5, \"\") end; "
      "let y: F32 = x", NULL},
    {"(_, let x) = iftype A <: (#read, U8) then a else (\"\", 3) end; "
      "let y: U8 = x", NULL},
    {"((let x, _), let y) = iftype A <: ((U8, #read), U16) then a else "
      "((3, \"\"), 4) end; let z: (U8, U16) = (x, y)", NULL},
    {"iftype A <: (B, String) then ((let x, _), _) = iftype B <: (U8, #read) "
      "then a else ((3, \"\"), \"\") end; let y: U8 = x end", NULL},
    {"(let x, _) = iftype A <: (U8, #read) then a elseif A <: (U8, #send) "
      "then a else (3, \"\") end; let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: ((U8, #read) | (U8, #send)) then a else "
      "(3, \"\") end; let y: U8 = x", NULL},
    {"(let x, _) = iftype A <: ((U8, #read) | (U16, #read)) then a else "
      "(3, \"\") end", several},
    {"(let x, _) = iftype A <: (U8, #read) then a elseif A <: (U16, #read) "
      "then a else (3, \"\") end", several},
    {"(let x, _) = iftype A <: (U8, #read) then a else (300, \"\") end",
      "Literal value is out of range for type (U8)"},
    // The element for the `_` gives no number type either.
    {"(let x, _) = iftype A <: (U8, #read) then a else (U8(3), 4) end", none},
    // Some elements have a declared type.
    {"(let x: U8, let y, _) = iftype A <: (U8, U16, #read) then a else "
      "(3, 4, \"\") end; let z: U16 = y", NULL},
    {"((let x, _), let y: U16) = iftype A <: ((U8, #read), U16) then a else "
      "((3, \"\"), 4) end; let z: U8 = x", NULL},
    // The other branch counts too.
    {"(let x, _) = iftype A <: (U8, #read) then a elseif A <: None then "
      "(U16(1), \"\") else (300, \"\") end", several},
    {"(let x: Any val, _) = iftype A <: (U8, #read) then a elseif A <: None "
      "then (U16(1), \"\") else (300, \"\") end", several},
    {"(let x, _) = iftype A <: (U8, #read) then a else iftype B <: "
      "(U8, #read) then b elseif B <: None then (U16(1), \"\") else "
      "(300, \"\") end end", several},
    // An inner iftype's own branches go first.
    {"(let x, _) = iftype A <: (U8, #read) then a else iftype B <: "
      "(U16, #read) then b else (300, \"\") end end; let y: (U8 | U16) = x",
      NULL},
    // Nothing takes this value apart, or this element.
    {"let x = iftype A <: (U8, #read) then a else (3, \"\") end", none},
    {"(let x, _) = iftype B <: (U8, #read) then (b, \"\") else "
      "((3, \"\"), \"\") end", none},
    {"(let x, _) = iftype B <: (U8, #read) then (b, \"\") elseif B <: None "
      "then ((U16(1), \"\"), \"\") else ((300, \"\"), \"\") end", NULL},
    {"(let x: String, let y) = iftype B <: (U8, #share) then (\"\", b) "
      "elseif B <: None then (\"\", (U16(1), \"\")) else "
      "(\"\", (300, \"\")) end", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "primitive P\n"
      "  fun f[A, B](a: A, b: B): None =>\n"
      "    ") + c.use + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


// Codegen has no type for the whole value of such an iftype.
TEST_F(IftypeTest, DiscardedElementOfAnIftypeHasCode)
{
  for(const char* use : {"(let x, _) = ", "(let x: U8, _) = ", "(c.f, _) = ",
    "(let x, let _) = ", "_ = "})
  {
    for(const char* other : {"(U8(7), None)", "return",
      "iftype A <: (#read, U8) then (U8(1), a) else (U8(7), None) end"})
    {
      std::string src = std::string(
        "class C\n"
        "  var f: U8 = 0\n"
        "primitive P\n"
        "  fun f[A](a: A, c: C): None =>\n"
        "    ") + use + "iftype A <: (U8, #read) then a else " + other +
        " end\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f[(U8, C)]((1, C), C)\n"
        "    P.f[(U8, (U8, None))]((1, (2, None)), C)\n"
        "    P.f[None](None, C)\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "ir"));
    }
  }
}


// Each of these types has the one before twice, and the pattern is as deep.
TEST_F(IftypeTest, DeepPatternOnAliasesThatRepeatTakesLittleWork)
{
  const size_t depth = 30;
  std::string src = "type P0 is ((U8, U8) | (U16, U8))\n";
  std::string pattern = "(let x, _)";

  for(size_t i = 1; i < depth; i++)
  {
    std::string last = "P" + std::to_string(i - 1);
    src += "type P" + std::to_string(i) + " is ((" + last + ", U8) | (" + last +
      ", U16))\n";
    pattern = "(" + pattern + ", _)";
  }

  src += "primitive P\n"
    "  fun f(v: P" + std::to_string(depth - 1) + ") => " + pattern + " = v\n";
  DO(test_compile(src.c_str(), "expr"));
}


// A struct can't be in a union. So a field write checks each struct that the
// element can be.
TEST_F(IftypeTest, FieldWriteOfAnElementThatIsOneOfSeveralStructs)
{
  const struct
  {
    const char* type;
    const char* value;
    bool valid;
  } cases[] =
  {
    {"Box[W]", "((Box[W] val, U8) | (Box[H] val, U8))", true},
    {"Box[W]", "((Box[W] val, Box[W] val) | (Box[W] val, Other val))", true},
    {"Box[W]", "((Box[W] ref, U8) | (Box[H] val, U8))", false},
    {"Other", "((Other ref, U8) | (Other val, U8))", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "interface val W\n"
      "  fun a(): U8\n"
      "  fun b(): U8\n"
      "interface val H\n"
      "  fun b(): U8\n"
      "  fun a(): U8\n"
      "struct Box[X: Any val]\n"
      "struct Other\n"
      "class Cell\n"
      "  var f: ") + c.type + " box\n"
      "  new create(a: " + c.type + " box) => f = a\n"
      "primitive P\n"
      "  fun f(o: Cell iso, v: " + c.value + ") => (o.f, _) = v\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.valid)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors,
        "not safe to write right side to left side"));
    }
  }
}


// An element that is written to a field keeps the `!` and the `^` too. A
// consumed `trn->A` gives a C trn^, which can go into a field of a trn. Where
// `v` still has the object, its element can't.
TEST_F(IftypeTest, FieldWriteOfAnElementOfAViewpoint)
{
  const struct
  {
    const char* value;
    const char* condition;
    bool valid;
  } cases[] =
  {
    {"(consume a)", "(C trn, U8)", true},
    {"v", "(C val, U8)", true},
    {"v", "(C #read, U8)", false},
    {"v", "(C ref, C #read)", false}
  };

  for(const auto& c : cases)
  {
    bool is_local = strcmp(c.value, "v") == 0;

    for(const std::string& use : {std::string("(o.f, _) = ") + c.value,
      std::string("o.f = ") + c.value + "._1"})
    {
      std::string src = std::string(
        "class C\n"
        "class Cell[A]\n"
        "  var f: A\n"
        "  new create(a: A) => f = consume a\n"
        "primitive P\n"
        "  fun f[A: Any #any](o: Cell[C box] trn, ") +
        (is_local ? "h: Cell[A] trn" : "a: trn->A") + ") =>\n"
        "    iftype A <: " + c.condition + " then " +
        (is_local ? "let v = (consume h).f; " : "") + use + " end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.valid)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        DO(test_error(src.c_str(), "expr"));
        EXPECT_TRUE(errors_contain(opt.check.errors,
          "not safe to write right side to left side"));
      }
    }
  }
}


// A tuple condition allows each element to have another capability. So no
// single capability of A says which cases are safe.
TEST_F(IftypeTest, MatchOnATupleConditionChecksCapabilities)
{
  const char* unsafe = "this capture violates capabilities";
  const struct
  {
    const char* condition;
    const char* match;
    const char* error;
  } cases[] =
  {
    {"((C ref, U8) | (C val, U8))", "match h.item | (let x: C val, _) => None",
      unsafe},
    {"(C #any, C ref)", "match h.item | (let x: C val, _) => None", unsafe},
    {"(C #read, U8)", "match h.peek() | (let x: C val, _) => None", unsafe},
    // Without the guard, no value goes on to the second case.
    {"(C iso, Bool)", "match consume a | (let c: C iso, let b: Bool) if "
      "take(consume c) => None | (let c: C iso, _) => None",
      "an earlier case can expose it"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(TUPLE_CONDITION_TYPES
      "primitive P\n"
      "  fun take(c: C iso): Bool => false\n"
      "  fun f[A](a: A, h: Hold[A] box) =>\n"
      "    iftype A <: ") + c.condition + " then " + c.match + " end end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
  }
}


// The limit counts each pair of members in an `&` of unions.
TEST_F(IftypeTest, TupleConditionWithManyCombinations)
{
  auto tuples = [](int count, const char* format) {
    std::string type;

    for(int i = 0; i < count; i++)
    {
      std::string tuple = format;
      tuple.replace(tuple.find('#'), 1, std::to_string(i));
      type += ((i > 0) ? " | " : "(") + tuple;
    }

    return type + ")";
  };
  const struct
  {
    std::string condition;
    bool fits;
  } cases[] =
  {
    {tuples(128, "(C#, U8)"), true},
    {tuples(129, "(C#, U8)"), false},
    {"(" + tuples(8, "(C#, U8)") + " & " + tuples(16, "(C#, U8)") + ")", true},
    {"(" + tuples(9, "(C#, U8)") + " & " + tuples(15, "(C#, U8)") + ")", false},
    {"(" + tuples(15, "(C#, U8)") + " & " + tuples(9, "(C#, U8)") + ")", false},
    // In an element.
    {"((" + tuples(9, "C#") + ", U8) & (" + tuples(15, "C#") + ", U8))", false},
    {"((" + tuples(15, "C#") + ", U8) & (" + tuples(9, "C#") + ", U8))", false},
    {"((" + tuples(15, "C#") + " & " + tuples(8, "C#") + "), U8)", true},
    {"((" + tuples(15, "C#") + " & " + tuples(9, "C#") + "), U8)", false}
  };

  for(const auto& c : cases)
  {
    std::string classes;

    for(int i = 0; i < 129; i++)
      classes += "class val C" + std::to_string(i) + "\n";

    std::string head = "primitive P\n  fun f[A](a: A) =>\n    ";
    std::string inside = head + "iftype A <: " + c.condition +
      " then (let x, let y) = a end\n" + classes;
    std::string outside = head + "let r = iftype A <: " + c.condition +
      " then a else None end\n" + classes;
    SCOPED_TRACE(c.condition);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(inside.c_str(), "expr"));
      continue;
    }

    TEST_ERROR(inside.c_str(), "could not infer type of local");
    DO(check_frame_contains(0, "more than 128 combinations of types"));

    TearDown();
    SetUp();
    std::string element = inside;
    element.replace(element.find("(let x, let y) = a"), 18, "a._2");
    DO(test_error(element.c_str(), "expr"));
    EXPECT_TRUE(errors_contain(opt.check.errors,
      "more than 128 combinations of types"));

    // A union without an `&` has no limit outside.
    if(c.condition.find('&') == std::string::npos)
      continue;

    TearDown();
    SetUp();
    DO(test_error(outside.c_str(), "expr"));
    EXPECT_TRUE(errors_contain(opt.check.errors,
      "more than 128 combinations of types"));
  }
}


// Each level of tuples in tuples multiplies the combinations.
TEST_F(IftypeTest, TupleConditionWithNestedUnionsHasAWorkLimit)
{
  std::string src = "class val K0\nclass val K1\nclass val K2\n"
    "type T0 is U8\ntype S0 is U8\n";

  for(int i = 1; i <= 12; i++)
  {
    for(const char* name : {"T", "S"})
    {
      std::string inner = name + std::to_string(i - 1);
      src += "type " + std::string(name) + std::to_string(i) + " is ((" +
        inner + ", K0) | (" + inner + ", K1) | (" + inner + ", K2))\n";
    }
  }

  src += "primitive P\n"
    "  fun small[A](a: A) =>\n"
    "    iftype A <: (T4 & S4) then (let x, let y) = a end\n"
    "  fun large[A](a: A) =>\n"
    "    iftype A <: (T8 & S8) then (let x, let y) = a end\n";

  TEST_ERROR(src.c_str(), "could not infer type of local");
  DO(check_frame_contains(0, "more than 4096 combinations of types"));
}


// If a value has no elements, the error says why.
TEST_F(IftypeTest, TupleConditionWithoutASingleTupleSaysWhy)
{
  const struct
  {
    const char* typeparam;
    const char* condition;
    const char* body;
    const char* error;
    const char* reason;
  } cases[] =
  {
    {"A", "((U8, U8) | None)", "a._1", "couldn't find '_1' in 'None'",
      "use a match"},
    {"A", "((U8, U8) | (U16, U16))", "a._1", "couldn't find _1 in",
      "use a match"},
    {"A: HasName val", "(U8, U8)", "a._1", "couldn't find '_1'",
      "no type argument meets both"},
    {"A: HasName val", "(U8, U8)", "(let x, let y) = a",
      "could not infer type of local", "no type argument meets both"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("interface HasName\n  fun name(): U8\n"
      "primitive P\n  fun f[") + c.typeparam +
      "](a: A) =>\n    iftype A <: " + c.condition + " then " + c.body +
      "; None end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    EXPECT_TRUE(errors_contain(opt.check.errors, c.reason));
  }
}


// In the branch, the type parameter still is what its constraint says.
TEST_F(IftypeTest, TupleConditionKeepsTheConstraint)
{
  const char* cases[] =
  {
    "fun f[A: (B & Any val), B: Any val](a: A) =>\n"
    "    iftype A <: (U8, U8) then let b: B = a; let x: U8 = a._1 end",
    "fun f[A: (B & Any val), B: Any val](a: A): B =>\n"
    "    iftype A <: (U8, U8) then a else a end",
    "fun g[A: B, B: Any val](a: A) => None\n"
    "  fun f[A: (B & Any val), B: Any val](a: A) =>\n"
    "    iftype A <: (U8, U8) then g[A, B](a) end",
    "fun f[A: Any val, B: Any val](a: A) =>\n"
    "    iftype A <: (B & (U8, U8)) then\n"
    "      let b: B = a; (let x: U8, let y: U8) = a\n"
    "    end",
    "fun f[A: Any val, B: Any val](a: A) =>\n"
    "    iftype A <: B then\n"
    "      iftype A <: (U8, U8) then let b: B = a; let x: U8 = a._1 end\n"
    "    end",
    // The order of the conditions doesn't matter.
    "fun f[A: Any val, B: Any val](a: A) =>\n"
    "    iftype A <: (U8, Any val) then\n"
    "      iftype A <: B then\n"
    "        iftype A <: (Any val, U8) then\n"
    "          let b: B = a; let t: (U8, U8) = a\n"
    "        end\n"
    "      end\n"
    "    end"
  };

  for(const char* c : cases)
  {
    std::string src = std::string("primitive P\n  ") + c + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// Outside the branch, each element has the least capability that covers the
// ones that it can have. If an element has no type, the value keeps the type
// parameter. `too_strong` has a type that the value must not have. `typeparams`
// is "A, U" if it's NULL.
TEST_F(IftypeTest, TypeOutsideATupleCondition)
{
  const struct
  {
    const char* condition;
    const char* value;
    const char* type;
    const char* too_strong;
    const char* typeparams = NULL;
    const char* subject = "A";
  } cases[] =
  {
    {"(C ref, U8)", "consume a", "(C ref, U8)", "(C val, U8)"},
    {"(C ref, U8)", "a", "(C ref, U8)", "(C iso, U8)"},
    {"(C iso, U8)", "consume a", "(C iso, U8)", "(C iso, U16)"},
    {"(C iso, U8)", "a", "(C tag, U8)", "(C iso, U8)"},
    {"(C iso, C trn)", "consume a", "(C iso, C trn)", "(C iso, C iso)"},
    {"(C #read, U8)", "consume a", "(C box, U8)", "(C ref, U8)"},
    {"(C #read, U8)", "consume a", "(C box, U8)", "(C val, U8)"},
    {"(Any #send, U8)", "consume a", "(Any tag, U8)", "(Any val, U8)"},
    {"((C ref, C val), U8)", "consume a", "((C ref, C val), U8)",
      "((C val, C val), U8)"},
    {"((C ref, U8) | String val)", "consume a", "((C ref, U8) | String val)",
      "String val"},
    {"Pair", "a", "(U8, U8)", "(U8, U16)"},
    {"(U, Array[U] ref)", "consume a", "(U, Array[U] ref)", "(U, U)"},
    {"((U | None), U8)", "consume a", "((U | None), U8)", "(None, U8)"},
    {"((U & C ref), U8)", "consume a", "(C ref, U8)", "(C val, U8)"},
    {"((U8, Any val) & (Any val, U8))", "a", "(U8, U8)", "(U8, U16)"},
    {"(((C ref, U8) | None) & (Any #any, Any val))", "consume a",
      "(C ref, U8)", "(C val, U8)"},
    {"(#read, U8)", "consume a", "A", "(Any box, U8)"},

    // The constraint counts for each element, also through a type parameter.
    {"(C #read, U8)", "consume a", "(C val, U8)", "(C iso, U8)",
      "B: Any val, A: B"},
    {"(C #read, U8)", "consume a", "(C val, U8)", "(C iso, U8)", "A: Any val"},
    {"(C #any, U8)", "consume a", "(C tag, U8)", "(C val, U8)",
      "A: Any #send"},
    {"(Pair & (Any val, Any val))", "a", "(U8, U8)", "(U8, U16)"},

    {"(C #read, U8)", "consume a", "(C val, U8)", "(C iso, U8)",
      "B, A: (B & Any val)"},
    // An `&` in an element.
    {"((Any val & (C #read, U8)), U8)", "consume a", "((C val, U8), U8)",
      "((C iso, U8), U8)"},
    {"(((C #any, U8) & (Any val, U8)), U8)", "consume a", "((C val, U8), U8)",
      "((C iso, U8), U8)"},

    // Nothing is both a tuple and a HasN.
    {"((C ref, U8) | C val)", "consume a", "C val", "C ref",
      "A: (HasN #any & HasInc #any)"},

    // What the `!` or the `^` on the subject says about each element.
    {"(C tag, U8)", "consume a", "(C tag, U8)", "(C iso, U8)", NULL, "A!"},
    {"(C iso^, U8)", "consume a", "(C iso, U8)", "(C iso, U16)", NULL, "A^"},
    {"(C iso^, U8)", "a", "(C tag, U8)", "(C val, U8)", NULL, "A^"},
    {"((C iso^ | C val), U8)", "consume a", "(C val, U8)", "(C iso, U8)", NULL,
      "A^"},
    {"((C iso^ | C val), U8)", "a", "(C tag, U8)", "(C val, U8)", NULL, "A^"},
    {"((C iso^, U8) | (C val, U8))", "a", "(C tag, U8)", "(C val, U8)", NULL,
      "A^"},
    {"((C trn^ | C val), U8)", "a", "(C box, U8)", "(C val, U8)", NULL, "A^"},
    {"(((C iso^ | C val), U8), U8)", "a", "((C tag, U8), U8)",
      "((C val, U8), U8)", NULL, "A^"},
    {"((C iso^ | None), U8)", "consume a", "((C iso | None), U8)", "(None, U8)",
      NULL, "A^"},
    {"((C iso^, U8) | None)", "consume a", "((C iso, U8) | None)", "None", NULL,
      "A^"},
    {"((C tag | None), U8)", "consume a", "((C tag | None), U8)", "(None, U8)",
      NULL, "A!"},

    // An element that is a type parameter.
    {"(B, U8)", "consume a", "(B, U8)", "(C iso, U8)", "A, B: Any val", "A!"},
    {"(B, U8)", "a", "(B, U8)", "(C val, U8)", "A, B: C ref", "A!"},
    {"(B, U8)", "consume a", "A", "(C iso, U8)", "A, B: Any iso", "A!"},
    {"(B, U8)", "consume a", "(B, U8)", "(C iso, U8)", "A, B: C #any", "A^"},
    {"(B, U8)", "a", "(B!, U8)", "(B, U8)", "A, B: C #any", "A^"},
    {"((B | C tag), U8)", "a", "((B | C tag), U8)", "(B, U8)", "A, B: Any val",
      "A!"},

    // A type parameter that is an A.
    {"(C ref, U8)", "consume b", "(C ref, U8)", "(C val, U8)", "A, B: A"},

    // The tuple must not disappear from the union.
    {"((#read, U8) | String val)", "consume a", "A", "String val"},
    {"(((#read, U8), U8) | String val)", "consume a", "A", "String val"}
  };

  for(const auto& c : cases)
  {
    for(bool fits : {true, false})
    {
      std::string src = std::string(TUPLE_CONDITION_TYPES
        "primitive P\n"
        "  fun f[") + ((c.typeparams != NULL) ? c.typeparams : "A, U") +
        "](a: A" + ((c.value == std::string("consume b")) ? ", b: B" : "") +
        ") =>\n"
        "    let r = iftype " + c.subject + " <: " + c.condition + " then " +
        c.value + " else None end\n"
        "    let s: (" + (fits ? c.type : c.too_strong) +
        " | None) = consume r\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(fits)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
      }
    }
  }
}


// If the tuple is only in the constraints of other type parameters, the value
// keeps the type parameter. A `!` on one of those changes each element.
TEST_F(IftypeTest, TypeOutsideAConditionWithTuplesInConstraints)
{
  const struct
  {
    const char* outer;
    const char* condition;
    const char* too_strong;
  } cases[] =
  {
    {"iftype B <: (C iso, C val) then iftype B2 <: (C tag, C val) then",
      "A <: (B! & B2)", "((C iso^, C val) | None)"},
    {"iftype B <: (C iso, C val) then iftype B2 <: (C tag, C val) then",
      "A <: ((B! & B2), U8)", "(((C iso^, C val), U8) | None)"},
    {"iftype B <: (C box, C iso) then iftype B2 <: (C box, C tag) then",
      "A! <: ((B! & B2) | String val)", "(String val | None)"}
  };

  for(const auto& c : cases)
  {
    for(bool fits : {true, false})
    {
      std::string src = std::string(TUPLE_CONDITION_TYPES
        "primitive P\n"
        "  fun f[A, B, B2](a: A): ") + (fits ? "(A | None)" : c.too_strong) +
        " =>\n    " + c.outer + "\n"
        "      iftype " + c.condition + " then consume a else None end\n"
        "    end end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(fits)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERROR(src.c_str(), "function body isn't the result type");
      }
    }
  }
}


// The constraint of a type parameter next to a tuple counts for each element.
TEST_F(IftypeTest, TupleConditionWithTheConstraintOfAnotherTypeParameter)
{
  const struct
  {
    const char* function;
    const char* error;
  } cases[] =
  {
    {"[B: Any val, A: B](a: A) =>\n"
      "    iftype A <: (C #any, U8) then let t: (C val, U8) = a; take(a) end",
      NULL},
    {"[B: Any val, A: B](a: A) =>\n"
      "    iftype A <: (C #any, U8) then let b: B = a end", NULL},
    {"[B: Any #read, A: B](a: A) =>\n"
      "    iftype A <: (C #any, U8) then let t: (C val, U8) = a end",
      "right side must be a subtype of left side"},

    // Two type parameters that are tuples.
    {"[A, A2, B: (A & A2)](b: B) =>\n"
      "    iftype A <: (C val, Any val) then\n"
      "      iftype A2 <: (Any val, U8) then\n"
      "        let t: (C val, U8) = b; let a: A = b\n"
      "      end\n"
      "    end", NULL},
    {"[A, A2, B: (A | A2)](b: B) =>\n"
      "    iftype A <: (C val, Any val) then\n"
      "      iftype A2 <: (Any val, U8) then let t: (C val, U8) = b end\n"
      "    end", "right side must be a subtype of left side"},

    // A chain of constraints.
    {"[X: Any val, B: X, A: B](a: A) =>\n"
      "    iftype A <: (C #any, U8) then let t: (C val, U8) = a end", NULL},

    // A condition on B only counts in its branch.
    {"[B, A: B](a: A) =>\n"
      "    iftype A <: (C #any, U8) then\n"
      "      iftype B <: Any val then None\n"
      "      else let t: (C val, U8) = a end\n"
      "    end", "right side must be a subtype of left side"},

    // An iso is an alias until the value is consumed.
    {"[B: Any iso, A: B](a: A) =>\n"
      "    iftype A <: (C #any, C #any) then let t: (C iso, C iso) = a end",
      "right side must be a subtype of left side"},
    {"[B: Any iso, A: B](a: A) =>\n"
      "    iftype A <: (C #any, C #any) then\n"
      "      let t: (C iso, C iso) = consume a\n"
      "    end", NULL},
    {"[B, A: B](a: A) =>\n"
      "    iftype B^ <: Any iso^ then\n"
      "      iftype B <: Any #any then\n"
      "        iftype A <: (C #any, C #any) then\n"
      "          let t: (C iso, C iso) = a\n"
      "        end\n"
      "      end\n"
      "    end", "right side must be a subtype of left side"},

    // The type parameters name each other.
    {"[A, B](a: A) =>\n"
      "    iftype A <: (B & (C val, Any val)) then\n"
      "      iftype B <: (A & (Any val, U8)) then\n"
      "        let t: (C val, Any val) = a\n"
      "      end\n"
      "    end", NULL},

    // Each element can have its own capability, also through another type
    // parameter.
    {"[B, A: (B & Any #any)](h: Hold[A] box) =>\n"
      "    iftype B <: (C #any, C ref) then\n"
      "      match h.item | (let x: C val, _) => None end\n"
      "    end", "this capture violates capabilities"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(TUPLE_CONDITION_TYPES
      "primitive P\n"
      "  fun take(t: (C val, U8)) => None\n"
      "  fun f") + c.function + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


// The constraint of B adds combinations. Over the limit, the condition still
// counts without it.
TEST_F(IftypeTest, TupleConditionWithALargeConstraintOfAnotherTypeParameter)
{
  std::string constraint = "(Any ref";
  std::string first;
  std::string tags = "(";
  std::string classes;

  for(int n = 0; n < 12; n++)
  {
    std::string c = "C" + std::to_string(n);
    constraint += " | " + c + " val";
    first += ((n > 0) ? " | (" : "((") + c + " #any, Any #any)";
    tags += ((n > 0) ? " | " : "") + c + " tag";
    classes += "class " + c + "\n";
  }

  std::string src = classes +
    "class D\n"
    "primitive P\n"
    "  fun f[B: " + constraint + "), A: B](a: A) =>\n"
    "    iftype A <: (" + first + ") & (Any #any, D ref)) then\n"
    "      let t: (" + tags + "), D) = a\n"
    "    end\n";

  DO(test_compile(src.c_str(), "expr"));
}


// Type parameters that share their constraints don't multiply the work. With
// this many, their constraints don't count for the elements.
TEST_F(IftypeTest, TupleConditionWithSharedConstraintsTakesLittleWork)
{
  std::string params = "X0: Any val, Y0: Any val";
  const int count = 14;

  for(int n = 1; n < count; n++)
  {
    std::string both = "(X" + std::to_string(n - 1) + " & Y" +
      std::to_string(n - 1) + ")";
    params += ", X" + std::to_string(n) + ": " + both;
    params += ", Y" + std::to_string(n) + ": " + both;
  }

  std::string last = std::to_string(count - 1);
  std::string src = "class C\n"
    "primitive P\n"
    "  fun f[" + params + ", A: (X" + last + " & Y" + last + ")](a: A) =>\n"
    "    iftype A <: (C val, U8) then let t: (C val, U8) = a end\n";

  DO(test_compile(src.c_str(), "expr"));
}


// A large element isn't worked out completely. That doesn't mean that nothing
// meets it, so the tuple stays in the type outside.
TEST_F(IftypeTest, TypeOutsideATupleConditionWithALargeElement)
{
  std::string nested = "class K0\nclass K1\ntype T0 is (K0 tag | K1 tag)\n";

  for(int i = 1; i <= 8; i++)
  {
    std::string inner = "T" + std::to_string(i - 1);
    nested += "type T" + std::to_string(i) + " is ((" + inner +
      ", K0 tag) | (" + inner + ", K1 tag))\n";
  }

  std::string wide;
  std::string members = "(K0 tag";

  for(int i = 0; i < 1001; i++)
  {
    wide += "class K" + std::to_string(i) + "\n";

    if(i > 0)
      members += " | K" + std::to_string(i) + " tag";
  }

  const std::string cases[][2] =
  {
    {nested, "((T8, U8), U8)"},
    {wide, "((" + members + "), U8), U8)"}
  };

  for(const auto& c : cases)
  {
    for(const char* subject : {"A!", "A^"})
    {
      std::string src = c[0] +
        "primitive P\n"
        "  fun f[A](a: A): (String val | None) =>\n"
        "    iftype " + subject + " <: (" + c[1] + " | String val) then a "
        "else None end\n";
      SCOPED_TRACE(subject);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }
  }
}


// A condition can narrow a type parameter that is also on its right side.
// Outside, that type parameter isn't narrowed. What the condition and its own
// constraint say about it takes its place.
TEST_F(IftypeTest, TypeOutsideAConditionThatNarrowsATypeParameterInIt)
{
  const char* types =
    "class K\n  fun m() => None\n"
    "class L\n"
    "class Foo[X]\n"
    "interface J\n  fun m()\n"
    "trait T\n"
    "type Id[X: Any #any] is X\n"
    "type And[X: Any #any, Y: Any #any] is (X & Y)\n";
  const char* any = "A: Any val, P: Any val";
  const char* caps = "A: Any #any, P: Any #any";
  const char* three = "A: Any val, P: Any val, Q: Any val";

  const struct
  {
    const char* typeparams;
    const char* condition;
    const char* outside;
    bool fits;
  } cases[] =
  {
    {any, "(A, P) <: (P, K val)", "K val", true},
    {any, "(P, A) <: (K val, P)", "K val", true},
    {any, "(A, P) <: (P, K val)", "P", false},
    {any, "(A, P) <: (P, K val)", "L val", false},
    {any, "(A, P) <: ((P | L val), K val)", "(K val | L val)", true},
    {any, "(A, P) <: ((P | L val), K val)", "K val", false},
    {any, "(A, P) <: ((P & J val), K val)", "K val", true},
    {any, "(A, P) <: ((P, U8), K val)", "(K val, U8)", true},
    {any, "(A, P) <: ((P, U8), K val)", "(P, U8)", false},
    {any, "(A, P) <: (P, (K val, L val))", "(K val, L val)", true},
    {any, "(A, P) <: (Id[P], K val)", "K val", true},
    {three, "(A, P, Q) <: (P, Q, K val)", "K val", true},

    // A type parameter in a type argument stays.
    {any, "(A, P) <: (Foo[P] val, K val)", "Foo[P] val", true},

    // The condition doesn't narrow the type parameter that the value leaves
    // as.
    {any, "A <: P", "P", true},
    {"U: K val, A: Any val, P: Any val", "(A, P) <: (P, U)", "U", true},

    // The constraint of the type parameter that is replaced still counts.
    {"A: Any val, P: K val", "(A, P) <: (P, J val)", "K val", true},
    {"A: Any val, P: T val", "(A, P) <: (P, J val)", "(T val & J val)", true},
    {"A: Any val, P: T val", "(A, P) <: ((P, U8), J val)", "(T val, U8)",
      true},
    {"A: Any val, P: K val, Q: P", "(A, Q) <: (Q, J val)", "K val", true},

    // In a cycle, P is an A again. What else the condition and the constraint
    // say still counts.
    {any, "(A, P) <: (P, A)", "A", true},
    {any, "(A, P) <: (P, A)", "P", false},
    {any, "(A, P) <: ((P & J val), A)", "J val", true},
    {any, "(A, P) <: ((P | J val), A)", "(A | J val)", true},
    {any, "(A, P) <: ((P | J val), A)", "(P | J val)", false},
    {three, "(A, P, Q) <: (P, Q, P)", "P", true},
    {three, "(A, P, Q) <: (P, (Q & J val), P)", "J val", true},
    {"A: K #read, P: K val", "(A, P) <: ((P | K ref), A)", "(K val | K ref)",
      true},
    {"A: K #read, P: (K val | K ref)", "(A, P) <: (P, A)", "(K val | K ref)",
      true},
    {"A: J #read, P: J val", "(A, P) <: ((P | L ref), A)", "(J val | L ref)",
      true},
    {"A: K #share, P: A", "(A, P) <: ((P & Any #any), Any #share)", "K tag",
      true},
    {"A: K #send, P: Any #any, Q: A", "(A, P, Q^) <: (Q iso!, A, Any #share)",
      "K tag", true},

    // A can also be in a union or behind an alias there. The order of the types
    // in an `&` makes no difference.
    {"A: K #read, P: K val", "(A, P) <: ((P | K ref), (A | L val))",
      "(K val | K ref)", true},
    {"A: K #read, P: K val", "(A, P) <: ((P | K ref), Id[A])",
      "(K val | K ref)", true},
    {"A: K #read, P: K val", "(A, P) <: ((P | K ref), (Id[A] & J val))",
      "(K val | K ref)", true},
    {"A: J val, P: Any val, Q: Any val, W: T val",
      "(A, P, Q, W) <: ((W | L val), A, A, And[P, Q])", "T val", true},
    {three, "(A, P, Q) <: (P, (A & Q), (A & P))", "A", true},
    {three, "(A, P, Q) <: (P, (Q & A), (P & A))", "A", true},
    {"A: Q, P: J val, Q: Any val", "(A, P, Q) <: (P, A, K val)", "K val",
      true},

    // P doesn't have to have a constraint.
    {"A, P", "(A, P) <: (P, K val)", "K val", true},
    {"A, P", "(A, P) <: (P, K val)", "P", false},

    // With nothing that meets the condition, the value leaves as it is.
    {"A: Any val, P: T val", "(A, P) <: (P, L val)", "A", true},

    // The value has the capability that the condition gives it.
    {caps, "(A, P) <: (P val, K #any)", "K val", true},
    {caps, "(A, P) <: (P!, K iso)", "K tag", true},
    {caps, "(A, P) <: (P!, K iso)", "K iso", false},
    {caps, "(A, P) <: (P!, (K iso, L val))", "(K tag, L val)", true},
    {caps, "(A, P) <: (P!, (K iso, L val))", "(K iso, L val)", false},
    {"A: Any val, P: Any val, Q: J val", "(A, P!) <: (P, Q)", "J val", true},
    {"A: Any val, P: Any val, Q: J val", "(A, P!) <: (P, Q)", "Q", false},
    {caps, "(A, P!) <: (P, K box)", "K box", true},
    {caps, "(A, P!) <: (P, K box)", "K ref", false}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(types) +
      "primitive F\n"
      "  fun f[" + c.typeparams + "](a: A) =>\n"
      "    let r = iftype " + c.condition + " then consume a else None end\n"
      "    let s: (" + c.outside + " | None) = consume r\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


// With a declared type, the value only has to fit in the branch, where an A is
// a P.
TEST_F(IftypeTest, DeclaredTypeForAConditionThatNarrowsATypeParameterInIt)
{
  const char* src =
    "class K\n"
    "primitive F\n"
    "  fun f[A: Any val, P: Any val](a: A): (P | None) =>\n"
    "    iftype (A, P) <: (P, K val) then a else None end\n";
  DO(test_compile(src, "expr"));
}


// A value of a type parameter B leaves with what the condition says about the
// ones in its constraint. That can name another type parameter that the
// condition narrows.
TEST_F(IftypeTest, TypeOutsideOfADependentWithATypeParameterInTheCondition)
{
  const struct
  {
    const char* typeparams;
    const char* condition;
    const char* outside;
    bool fits;
  } cases[] =
  {
    {"A: Any val, P: Any val, B: A", "(A, P) <: (P, K val)", "K val", true},
    {"A: Any val, P: Any val, B: A", "(A, P) <: (P, K val)", "P", false},
    {"A: Any val, P: Any val, B: (A | L val)", "(A, P) <: ((P, U8), K val)",
      "((K val, U8) | L val)", true},
    {"A: Any val, P: T val, B: A", "(A, P) <: (P, J val)", "T val", true},
    {"A: Any val, P: K val, B: A", "(A, P) <: (P, Any val)", "K val", true}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class K\n  fun m() => None\n"
      "class L\n"
      "interface J\n  fun m()\n"
      "trait T\n"
      "primitive F\n"
      "  fun f[") + c.typeparams + "](b: B) =>\n"
      "    let r = iftype " + c.condition + " then b else None end\n"
      "    let s: (" + c.outside + " | None) = r\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


// A lambda captures the value with the type that it has outside.
TEST_F(IftypeTest, CaptureInAConditionThatNarrowsATypeParameterInIt)
{
  for(bool fits : {true, false})
  {
    std::string src = std::string("class K\n"
      "primitive F\n"
      "  fun f[A: Any val, P: Any val](a: A) =>\n"
      "    iftype (A, P) <: (P, K val) then\n"
      "      let g = {()(a): ") + (fits ? "K val" : "P") + " => a }\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"function body isn't the result type", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


// There is a limit of 128 on the combinations of two unions. These two don't
// need any, because each type in the one of the condition is in the constraint
// too.
TEST_F(IftypeTest, ConditionWithAPartOfALargeUnionInAConstraint)
{
  std::string classes;
  std::string some;
  std::string all;

  for(int i = 0; i < 20; i++)
  {
    std::string n = "C" + std::to_string(i);
    classes += "class " + n + "\n";
    all += ((i > 0) ? " | " : "") + n + " val";

    if(i < 15)
      some += ((i > 0) ? " | " : "") + n + " val";
  }

  std::string src = classes +
    "type Some is (" + some + ")\n"
    "type All is (" + all + ")\n"
    "primitive F\n"
    "  fun f[A: Any val, P: All](a: A) =>\n"
    "    let r = iftype (A, P) <: (P, Some) then a else None end\n"
    "    let s: (Some | None) = r\n";
  DO(test_compile(src.c_str(), "expr"));
}


// Each element doubles the work for the one before it. Past a limit, the
// iftype needs a declared type.
TEST_F(IftypeTest, ConditionThatNarrowsManyTypeParametersInItHasALimit)
{
  const struct
  {
    int count;
    bool declared;
    bool fits;
  } cases[] = {{4, false, true}, {16, false, false}, {16, true, true}};

  for(const auto& c : cases)
  {
    std::string typeparams = "A: Any val";
    std::string subjects = "A";
    std::string supers;

    for(int i = 0; i < c.count; i++)
    {
      std::string p = "P" + std::to_string(i);
      typeparams += ", " + p + ": Any val";
      subjects += ", " + p;
      supers += "(" + p + ", " + p + "), ";
    }

    std::string src = "class K\n"
      "primitive F\n"
      "  fun f[" + typeparams + "](a: A) =>\n"
      "    let r" + (c.declared ? ": (A | None)" : "") + " =\n"
      "      iftype (" + subjects + ") <: (" + supers + "K val) then a\n"
      "      else None end\n"
      "    let s: Any val = r\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"is too large to work out: the condition and the "
        "constraints of the type parameters in it", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


// An inner condition can narrow a type parameter that is an element of a tuple
// in an outer condition. What the inner one says takes the place of that
// element.
TEST_F(IftypeTest, TypeOutsideAConditionThatNarrowsAnElementOfAnOuterOne)
{
  const struct
  {
    const char* inner;
    const char* outside;
    bool fits;
  } cases[] =
  {
    {"A <: K val", "(K val, U8)", true},
    {"A <: K val", "(L val, U8)", false},
    {"A <: J val", "(J val, U8)", true}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class K\n  fun m() => None\n"
      "class L\n"
      "interface J\n  fun m()\n"
      "primitive F\n"
      "  fun f[A: Any val, B: Any val](b: B) =>\n"
      "    iftype B <: (A, U8) then\n"
      "      let r = iftype ") + c.inner + " then b else None end\n"
      "      let s: (" + c.outside + " | None) = r\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


// The conditions of two iftypes can lead back to the same type parameter. What
// its constraint says counts once.
TEST_F(IftypeTest, TypeOutsideANestedIftypeWithConditionsInACycle)
{
  const struct
  {
    const char* typeparams;
    const char* outer;
    const char* inner;
    const char* outside;
  } cases[] =
  {
    {"A: Any #any, P: Any #any*", "(P, A) <: ((A & (K box | L val)), P^)",
      "(P^, A) <: (A, P box)", "(K box | L tag)"},
    {"A: (K val | L ref), P: Any #any", "(P, A) <: (A, (P & P))",
      "(P, A) <: (J #send, P)", "(K val | L tag)"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class K\n  fun m() => None\n"
      "class L\n"
      "interface J\n  fun m()\n"
      "primitive F\n"
      "  fun f[") + c.typeparams + "](a: A) =>\n"
      "    iftype " + c.outer + " then\n"
      "      let r = iftype " + c.inner + " then a else None end\n"
      "      let s: (" + c.outside + " | None) = r\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// There is a limit on the work of unfolding aliases. An alias that doesn't name
// a narrowed type parameter isn't unfolded, so a large one is fine.
TEST_F(IftypeTest, LargeAliasNextToATypeParameterThatTheConditionNarrows)
{
  std::string src = "class K\n  fun m() => None\n"
    "class L\n"
    "interface J\n  fun m()\n"
    "type B0 is (K val, L val)\n";

  for(int i = 1; i <= 12; i++)
  {
    std::string inner = "B" + std::to_string(i - 1);
    src += "type B" + std::to_string(i) + " is (" + inner + ", " + inner +
      ")\n";
  }

  src += "primitive F\n"
    "  fun f[A: Any val, P: Any val](a: A) =>\n"
    "    let r = iftype (A, P) <: ((P, B12), J val) then a else None end\n"
    "    let s: Any val = r\n";
  DO(test_compile(src.c_str(), "expr"));
}


// A tuple is an A if each element fits each type that the same element of a
// type argument can have.
TEST_F(IftypeTest, TupleForATypeParameterWithATupleCondition)
{
  const char* no = "right side must be a subtype of left side";
  const struct
  {
    const char* typeparams;
    const char* condition;
    const char* body;
    const char* error;
  } cases[] =
  {
    {"A", "A <: Pair", "let t: A = (U8(1), U8(2))", NULL},
    {"A", "A <: Pair", "let p: Pair = (1, 2); let t: A = p", NULL},
    {"A", "A <: Pair", "let t: A! = (U8(1), U8(2))", NULL},
    {"A", "A <: Pair", "let t: A = (U8(1), U16(2))", no},
    {"A", "A <: Pair", "let t: A = (U8(1), U8(2), U8(3))", no},
    {"A", "A <: (Pair, C ref)", "let t: A = ((U8(1), U8(2)), C)", NULL},
    {"A, B: A", "A <: Pair", "let t: B = (U8(1), U8(2))", NULL},
    {"A, B: U8", "A <: (B, U8)", "let t: A = (U8(1), U8(2))", NULL},
    {"A", "A <: ((U8, Any val) & (Any val, U8))", "let t: A = (U8(1), U8(2))",
      NULL},

    // The type argument can be a part of the condition.
    {"A", "A <: ((U8 | U16), U8)", "let t: A = (U8(1), U8(2))", no},
    {"A", "A <: (Any val, U8)", "let t: A = (U8(1), U8(2))", no},
    {"A", "A <: (Pair | None)", "let t: A = (U8(1), U8(2))", no},
    {"A", "A <: (Pair | (U16, U16))", "let t: A = (U8(1), U8(2))", no},
    {"A, B", "A <: (B, U8)", "let b: B! = b'; let t: A = (b, U8(2))", no},
    {"A, B: A", "A <: (B, U8)", "let t: A = (U8(1), U8(2))", no},
    {"A, B: A!", "A <: Pair", "let t: B = (U8(1), U8(2))", no},

    // Each type argument for A meets the tuple too, whatever B is.
    {"A, B", "A <: (B & (U8, U8))", "let t: A = (U8(1), U8(2))", NULL},
    {"B: Any val, A: B", "A <: Pair", "let t: A = (U8(1), U8(2))", NULL},
    {"B: Any val, A: B", "A <: Pair", "let t: B = (U8(1), U8(2))", no},

    {"B: Any val, A: B", "A <: (C #any, U8)", "let t: A = (v, U8(1))", NULL},
    {"B: Any val, A: B", "A <: (C #any, U8)", "let t: A = (r, U8(1))", no},

    // A tuple has to fit each one that A can be.
    {"A", "A <: ((C val, U8) | (C box, U8))", "let t: A = (v, U8(1))", NULL},
    {"A", "A <: ((C val, U8) | (C box, U8))", "let t: A = (r, U8(1))", no},
    {"A", "A <: ((U8, U8) | (U8, U8, U8))", "let t: A = (U8(1), U8(2))", no},

    // Each element has its own capability.
    {"A", "A <: (C ref, C iso)", "let t: A = (r, recover iso C end)", NULL},
    {"A", "A <: (C ref, C iso)", "let t: A = (r, r)", no},
    {"A", "A <: (C iso, U8)", "let t: A = (consume i, U8(1))", NULL},
    {"A", "A <: (C iso, U8)", "let t: A = (i, U8(1))", no},
    {"A", "A <: (C iso, U8)", "let t: A! = (i, U8(1))", NULL},
    {"A", "A <: (C #read, U8)", "let t: A = (r, U8(1))", no},
    {"A", "A <: (C #read, U8)", "let t: A = (v, U8(1))", no},
    {"A", "A <: (C #read, U8)", "let t: A = (consume i, U8(1))", NULL},
    {"A: Any val", "A <: (C #any, U8)", "let t: A = (v, U8(1))", NULL},
    {"A: Any val", "A <: (C #any, U8)", "let t: A = (r, U8(1))", no},
    {"A", "A^ <: (C iso^, U8)", "let t: A = (consume i, U8(1))", NULL},
    {"A", "A^ <: (C iso^, U8)", "let t: A = (r, U8(1))", no},
    {"A", "A! <: (C tag, U8)", "let t: A = (i, U8(1))", no},

    // As a type argument.
    {"A", "A <: (C ref, U8)", "Is[A, (C ref, U8)]", NULL},
    {"A", "A <: (C ref, U8)", "Is[(C ref, U8), A]", NULL},
    {"A", "A <: (C ref, U8)", "Is[A, (C val, U8)]",
      "type argument is outside its constraint"},
    {"A", "A <: (C #read, C iso)", "Is[A, (C val, C iso)]",
      "type argument is outside its constraint"},

    // Literals.
    {"A", "A <: Pair", "let t: A = (1, 2)", NULL},
    {"A", "A <: Pair", "let t: (A | None) = (1, 2)", NULL},
    {"A", "A <: Pair", "let t: val->A = (1, 2)", NULL},
    {"A", "A <: Pair", "let t: (A | (U16, U16)) = (1, 2)",
      "Multiple possible types for literal"},
    {"A", "A <: ((U8, U8) | (U8, U8, U8))", "match a | (7, _) => None end",
      "could not infer literal type"},
    {"A", "A <: ({(U8): U8} val, U8)", "let t: A = ({(x) => x}, 2)",
      "every type argument. A._1 is the first element"},
    {"A", "A <: (Pair, U16)", "let t: A = ((1, 2), 300)", NULL},
    {"A", "A <: Pair", "let t: A = (1, 300)", "out of range"},
    {"A", "A <: (Pair | None)", "let t: A = (1, 2)",
      "could not infer literal type"},
    {"A", "A <: Pair", "match a | (_, 7) => None | (1, _) => None end", NULL},
    {"A", "A <: Pair", "match a | (7, _, _) => None end",
      "could not infer literal type"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(TUPLE_CONDITION_TYPES
      "class Is[X, Y: X]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[") + c.typeparams + "](a: A, r: C ref, v: C val, i: C iso" +
      ((strstr(c.body, "b'") != NULL) ? ", b': B!" : "") + ") =>\n"
      "    iftype " + c.condition + " then " + c.body + "; None end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      DO(test_error(src.c_str(), "expr"));
      EXPECT_TRUE(errors_contain(opt.check.errors, c.error));
    }
  }
}


// An array literal in the tuple gets the capability that the element needs.
TEST_F(IftypeTest, ArrayForAnElementOfATupleCondition)
{
  for(const char* cap : {"ref", "val", "iso", "#read", "#share", "#any"})
  {
    for(const char* tuple : {"fun f[A](a: A) =>\n    iftype A <: (Array[U8] CAP"
      ", U8) then let t: A = ([1], 2) end",
      "fun f[A](a: A): A^ =>\n    iftype A <: (Array[U8] CAP, U8) then "
      "([1], 2) else consume a end"})
    {
      std::string src = std::string("primitive P\n  ") + tuple + "\n";
      src.replace(src.find("CAP"), 3, cap);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }
}


// Outside an iftype, the type argument of a trait can make a type parameter a
// tuple.
TEST_F(IftypeTest, TupleForATypeParameterOfATraitWithATuple)
{
  const char* src =
    "interface val W[X]\n"
    "  fun m[Y: X](y: X): None\n"
    "class val K[X]\n"
    "  new val create() => None\n"
    "  fun m[Y: X](y: Y): None => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let w: W[(U8, U8)] = K[(U8, U8)]\n";

  DO(test_compile(src, "expr"));

  TearDown();
  SetUp();
  std::string other = src;
  other += "    let x: W[(U8, U8)] = K[(U8, U16)]\n";
  TEST_ERROR(other.c_str(), "right side must be a subtype of left side");
}


// B can rule out a (D, U8), so each type argument for Y is a (C, U8). If ponyc
// leaves out B, it can't say that a K[S, T] isn't an I[S, T].
TEST_F(IftypeTest, TupleThatOnlyATypeParameterNextToItAllows)
{
  const char* src =
    "class val C\n"
    "class val D\n"
    "type S is ((C | D), U8)\n"
    "type T is (C, U8)\n"
    "interface val I[X, Z]\n"
    "  fun m[B: Z, Y: (B & X)](y: Z): None\n"
    "class val K[X, Z]\n"
    "  new val create() => None\n"
    "  fun m[B: Z, Y: (B & X)](y: Y): None => None\n"
    "primitive P\n"
    "  fun f(i: I[S, T], k: K[S, T]) => None\n";

  DO(test_compile(src, "expr"));
  ast_t* params = ast_childidx(lookup_member("P", "f"), 3);
  ast_t* i = ast_childidx(ast_child(params), 1);
  ast_t* k = ast_childidx(ast_childidx(params, 1), 1);
  bool stopped = false;
  bool ok = is_subtype_noting_guard(k, i, &stopped, &opt);
  ASSERT_TRUE(ok || stopped);
}


// In the branch, an A and the tuple are the same type, so a union of two types
// that only differ in these is one type, in each order.
TEST_F(IftypeTest, TypesWithATypeParameterAndItsTupleJoin)
{
  for(const char* branches : {"then (hp, r) else (ha, r)",
    "then (ha, r) else (hp, r)"})
  {
    std::string src = std::string(TUPLE_CONDITION_TYPES
      "primitive P\n"
      "  fun f[A](r: C ref, ha: Hold[A], hp: Hold[Pair]) =>\n"
      "    let q = iftype A <: Pair then\n"
      "      if true ") + branches + " end\n"
      "    else\n"
      "      (ha, r)\n"
      "    end\n"
      "    let z: (Hold[A], C) = q\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// An outer condition says what each element is, however it's written.
TEST_F(IftypeTest, TypeOutsideATupleConditionInAnotherOne)
{
  const char* outer[][2] =
  {
    {"iftype A <: (C ref, C val) then", "end"},
    {"iftype A <: RefAndVal then", "end"},
    {"iftype A <: (C ref, Any #any) then iftype A <: (Any #any, C val) then",
      "end end"},
    {"iftype A <: (RefAndVal | String val) then", "end"}
  };

  for(const auto& o : outer)
  {
    for(const char* type : {"(C ref, C val)", "(C val, C val)"})
    {
      std::string src = std::string(TUPLE_CONDITION_TYPES
        "type RefAndVal is (C ref, C val)\n"
        "primitive P\n"
        "  fun f[A](a: A) =>\n"
        "    ") + o[0] + "\n"
        "      let r = iftype A <: (C #read, C #read) then a else None end\n"
        "      let s: (" + type + " | None) = r\n"
        "    " + o[1] + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(type[3] == 'r')
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
      }
    }
  }
}


// Code generation reports this, and not the expr pass.
TEST_F(IftypeTest, TupleConditionForAnFFIArgument)
{
  const char* src =
    "use @f[None](x: Any tag)\n"
    "primitive P\n"
    "  fun f[A](a: A) => iftype A <: (U8, U8) then @f(a) end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[(U8, U8)]((1, 2))";

  const char* errs[] = {"cannot pass tuples as FFI arguments", NULL};
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(IftypeTest, AliasSupertypeErrorIsAtTheCondition)
{
  const char* src =
    "type Nested is (String val, (U8, box->String ref))\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val]() =>\n"
    "    iftype (A, B) <: Nested then None end\n";

  TEST_ERROR(src, "constraint contains an arrow type; arrow types can't be "
    "used as type constraints");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  DO(check_error_at(0, 4, 22));
}


TEST_F(IftypeTest, AliasSupertypeWithInvalidTupleSubject)
{
  const char* cases[][2] = {
    {"(A, String val)", "must be a type parameter or a tuple of type "
      "parameters"},
    {"(A, A)", "names the type parameter 'A' more than once"}};

  for(auto& c : cases)
  {
    for(bool guard : {false, true})
    {
      SCOPED_TRACE(c[0]);
      SCOPED_TRACE(guard ? "guard" : "condition");
      TearDown();
      SetUp();

      std::string iftype = std::string("iftype ") + c[0] + " <: Want";
      std::string src = std::string("type Want is (String val, U8)\n"
        "primitive P\n"
        "  fun f[A: Any val]()") + (guard ?
          " => None\n  fun f[A: Any val]() " + iftype + " => None\n" :
          " =>\n    " + iftype + " then None end\n");

      TEST_ERROR(src.c_str(), c[1]);
    }
  }
}


TEST_F(IftypeTest, AliasSupertypeOfAUnionIsNotATuple)
{
  // A union in an alias can be folded already when the passes reach a literal.
  const char* decls =
    "type Want is ((String val, U8) | (String val, U8))\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val]() =>\n";
  const char* error = "iftype subtype is a tuple but supertype isn't";

  std::string method = std::string(decls) +
    "    iftype (A, B) <: Want then None end\n";
  TEST_ERROR(method.c_str(), error);

  TearDown();
  SetUp();

  std::string literal = std::string(decls) +
    "    object\n"
    "      fun g() => iftype (A, B) <: Want then None end\n"
    "    end\n";
  TEST_ERROR(literal.c_str(), error);
}


TEST_F(IftypeTest, AliasSupertypeKeepsAnEnclosingNarrowing)
{
  const char* src =
    "type Two[X, Y] is (X, Y)\n"
    "interface val Named\n"
    "  fun name(): U8\n"
    "interface val Get[T: Named val]\n"
    "  fun get(): T\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val, C: Any val](b: B): U8 =>\n"
    "    iftype A <: Named val then\n"
    "      iftype (B, C) <: Two[Get[A], U8] then b.get().name() else 0 end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "class val One\n"
    "  fun name(): U8 => 1\n"
    "class val GetOne\n"
    "  fun get(): One => One\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[One, GetOne, U8](GetOne)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, AliasSubjectInALiteralIsNotATypeParameter)
{
  // The body of an object literal goes through the passes after the alias. The
  // alias's body then has its capabilities filled in and its unions folded.
  const char* cases[][2] = {
    {"X val", "the subtype in an iftype condition can't have a capability"},
    {"(X | X)", "the subtype in an iftype condition must be a type parameter "
      "or a tuple of type parameters"},
    {"Id[(X | X)]", "the subtype in an iftype condition must be a type "
      "parameter or a tuple of type parameters"}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();

    std::string src = std::string(
      "type Id[X: Any val] is X\n"
      "type Alias[X: Any val] is ") + c[0] + "\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    object val\n"
      "      fun g() => iftype Alias[A] <: String val then None end\n"
      "    end\n";

    TEST_ERROR(src.c_str(), c[1]);
  }
}


TEST_F(IftypeTest, NarrowedConstraintOfAnotherTypeParameterInALiteral)
{
  // B's constraint is A, so B is sendable where A is narrowed to a val.
  const char* src =
    "actor Z\n"
    "  be z[X: Any #send](x: X) => None\n"
    "primitive P[A: Any #any, B: A]\n"
    "  fun f(b: B, c: B) =>\n"
    "    let o =\n"
    "      object\n"
    "        fun condition(b': B) =>\n"
    "          iftype A <: Any val then\n"
    "            iftype B <: Any #any then Z.z[B](consume b') end\n"
    "          end\n"
    "        fun guard(b': B) => None\n"
    "        fun guard(b': B) iftype A <: Any val =>\n"
    "          iftype B <: Any #any then Z.z[B](consume b') end\n"
    "      end\n"
    "    o.condition(consume b)\n"
    "    o.guard(consume c)\n"
    "actor Main\n"
    "  new create(env: Env) => P[String val, String val].f(\"\", \"\")\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, Cond_PackageQualifiedSubtype)
{
  // `p.A` names the package's interface, not the type parameter `A`.
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[A: p.A #read]\n"
    "  fun f(a: A): USize =>\n"
    "    iftype p.A <: Stringable #read then a.string().size() else 0 end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in an iftype condition must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, TupleCond_PackageQualifiedSubtype)
{
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[B: Any val, A: p.A #read]\n"
    "  fun f(b: B, a: A): USize =>\n"
    "    iftype (B, p.A) <: (Stringable val, Stringable #read) then\n"
    "      a.string().size()\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in an iftype condition must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, TupleGuard_PackageQualifiedSubtype)
{
  // The guard narrows `B` before the compiler reports the error on `p.A`; a
  // later iftype on `B` must not read a freed node (#6789).
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[B: Any val, A: Any val]\n"
    "  fun check(b: B, a: A): U64 iftype (B, p.A) <: (Stringable val,\n"
    "    Stringable val) =>\n"
    "    iftype B <: Stringable val then 1 else 2 end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, Guard_PackageQualifiedSubtype)
{
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[A: Any val]\n"
    "  fun check(a: A): U64 => 0\n"
    "  fun check(a: A): U64 iftype p.A <: Stringable val => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, AndGuard_PackageQualifiedSubtype)
{
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[A: Any val]\n"
    "  fun check(a: A): U64 => 0\n"
    "  fun check(a: A): U64 iftype A <: Stringable val and\n"
    "    p.A <: Stringable val => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, Guard_ValueSubtype)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(x: U8): U8 => 0\n"
    "  fun f(x: U8): U8 iftype x <: Stringable val => 1\n";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}

TEST_F(IftypeTest, Guard_TypeSubtype)
{
  // D is declared after the method.
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype D <: Stringable val => 1\n"

    "primitive D\n";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}

TEST_F(IftypeTest, TupleGuard_BuiltinSubtype)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype (A, U8) <: (Stringable val, U8) => 1\n";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}

TEST_F(IftypeTest, BuiltinSubtype)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): U8 => iftype U8 <: Stringable #read then 1 else 0 end\n";

  TEST_ERROR(src, "the subtype in an iftype condition must be a type "
    "parameter or a tuple of type parameters");
}

TEST_F(IftypeTest, TupleSubjectRepeatsTypeParameter)
{
  const char* src =
    "trait val Bar\n"

    "class C[A: Any val]\n"
    "  fun f(): U8 => iftype (A, A) <: (Bar, Bar) then 1 else 0 end\n";

  TEST_ERROR(src, "the subtype in an iftype condition names the type "
    "parameter 'A' more than once");
}

TEST_F(IftypeTest, TupleGuardRepeatsTypeParameter)
{
  const char* src =
    "trait val Bar\n"

    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype (A, A) <: (Bar, Bar) => 1\n";

  TEST_ERROR(src, "the subtype in an iftype guard names the type parameter "
    "'A' more than once");
}

TEST_F(IftypeTest, OrGuard_BuiltinSubtype)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype U8 <: Stringable val or U8 <: Any val => 1\n";

  TEST_ERROR(src, "the subtype in each branch of an iftype 'or' guard must "
    "be a single type parameter");
}

TEST_F(IftypeTest, OrGuard_ValueSubtype)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(x: U8): U8 => 0\n"
    "  fun f(x: U8): U8 iftype x <: Stringable val or x <: Any val => 1\n";

  TEST_ERROR(src, "the subtype in each branch of an iftype 'or' guard must "
    "be a single type parameter");
}

TEST_F(IftypeTest, OrGuard_TupleSubtype)
{
  const char* src =
    "trait val Bar\n"
    "trait val Qux\n"

    "class C[A: Any val, B: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype (A, B) <: (Bar, Bar) or (A, B) <: (Qux, Qux) => 1\n";

  TEST_ERROR(src, "the subtype in each branch of an iftype 'or' guard must "
    "be a single type parameter");
}

TEST_F(IftypeTest, OrGuard_LaterBranchBuiltinSubtype)
{
  const char* src =
    "trait val Foo\n"

    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Foo or U8 <: Foo => 1\n";

  TEST_ERROR(src, "the subtype in each branch of an iftype 'or' guard must "
    "be a single type parameter");
}

TEST_F(IftypeTest, TupleGuard_UndefinedSubtype)
{
  const char* src =
    "trait Foo\n"
    "trait Bar\n"

    "class G[A: Any val, B: Any val]\n"
    "  fun check(a: A, b: B): U64 iftype (A, Q) <: (Foo val, Bar val) =>\n"
    "    iftype A <: Foo val then 1 else 2 end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "can't find definition of 'Q'");
}


TEST_F(IftypeTest, TupleGuard_NarrowsBeforeAnInvalidSubtype)
{
  // The guard narrows `A` before it fails on `U8`; a later iftype on `A` must
  // not read a freed node (#6789).
  const char* src =
    "trait Foo\n"
    "trait Bar\n"

    "class G[A: Any val, B: Any val]\n"
    "  fun check(a: A, b: B): U64 iftype (A, U8) <: (Foo val, Bar val) =>\n"
    "    iftype A <: Foo val then 1 else 2 end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type parameter "
    "or a tuple of type parameters");
}


TEST_F(IftypeTest, OrGuard_PackageQualifiedFirstBranch)
{
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[A: Any val]\n"
    "  fun check(a: A): U64 iftype p.A <: Stringable val or\n"
    "    A <: Stringable val => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in each branch of an iftype 'or' guard must "
    "be a single type parameter");
}


TEST_F(IftypeTest, OrGuard_PackageQualifiedLaterBranch)
{
  add_module("pkg", "interface A\n  fun foo(): U8");

  const char* src =
    "use p = \"pkg\"\n"

    "class G[A: Any val]\n"
    "  fun check(a: A): U64 iftype A <: Stringable val or\n"
    "    p.A <: Stringable val => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "the subtype in each branch of an iftype 'or' guard must "
    "be a single type parameter");
}


TEST_F(IftypeTest, TupleCond_Valid)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C1 is T1\n"
    "class C2 is T2\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C1, C2]()\n"

    "  fun foo[A: T1, B: T2]() =>\n"
    "    iftype (A, B) <: (C1, C2) then\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, TupleCond_InvalidType)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C1 is T1\n"
    "class C2 is T2\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C1, C2]()\n"

    "  fun foo[A: T1, B: T2]() =>\n"
    "    iftype (A, B) <: C1 then\n"
    "      None\n"
    "    end";

  TEST_ERROR(src, "iftype subtype is a tuple but supertype isn't");
}


TEST_F(IftypeTest, TupleCond_InvalidCardinality)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C1 is T1\n"
    "class C2 is T2\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C1, C2]()\n"

    "  fun foo[A: T1, B: T2]() =>\n"
    "    iftype (A, B) <: (C1, C2, C1) then\n"
    "      None\n"
    "    end";

  TEST_ERROR(src, "the subtype and the supertype in an iftype condition must "
    "have the same cardinality");
}

TEST_F(IftypeTest, UnconstrainedTypeparam)
{
  const char* src =
    "class C\n"
    "  fun tag c() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A](x: A) =>\n"
    "    iftype A <: C then\n"
    "      x.c()\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, RecursiveConstraint)
{
  const char* src =
    "trait T[X: T[X] #any]\n"
    "  fun tag m(): X\n"

    "class val C is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A](x': A) =>\n"
    "    var x = x'\n"
    "    iftype A <: T[A] then\n"
    "      x = x.m()\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, Tuple_MutuallyRecursiveConstraint)
{
  const char* src =
    "trait T[X]\n"
    "  fun tag m(): X\n"

    "class val C is T[D]\n"
    "  fun tag m(): D => D.create()\n"

    "class val D is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C,D](C, D)\n"

    "  fun foo[A, B](x': A, y': B) =>\n"
    "    var x = x'\n"
    "    var y = y'\n"
    "    iftype (A, B) <: (T[B], T[A]) then\n"
    "      x = y.m()\n"
    "      y = x.m()\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, RecursiveConstraintInLambda)
{
  // The RecursiveConstraint case (a valid F-bounded iftype condition) inside a
  // lambda. The lambda's body is processed through the object-literal "catch
  // up" path, which empties the iftype node's scope; the narrowed type
  // parameter must be made there so the condition's `T[A]` and the narrowed
  // `x.m()` call both resolve, exactly as at method scope. This compiled at
  // method scope but was wrongly rejected here (ponylang/ponyc#5422).
  const char* src =
    "trait T[X: T[X] #any]\n"
    "  fun tag m(): X\n"

    "class val C is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A](x': A) =>\n"
    "      var x = x'\n"
    "      iftype A <: T[A] then\n"
    "        x = x.m()\n"
    "      end}\n"
    "    f[C](C)";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, RecursiveConstraintInObjectLiteral)
{
  // The same valid F-bounded condition inside an object literal's method.
  // Object literals share the lambda catch-up path (ponylang/ponyc#5422).
  const char* src =
    "trait T[X: T[X] #any]\n"
    "  fun tag m(): X\n"

    "class val C is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun foo[A](x': A) =>\n"
    "        var x = x'\n"
    "        iftype A <: T[A] then\n"
    "          x = x.m()\n"
    "        end\n"
    "    end\n"
    "    o.foo[C](C)";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, RecursiveConstraintInNestedLambda)
{
  // The valid F-bounded condition is two catch-up copies deep: a lambda nested
  // inside another lambda. The narrowed parameter must be made at each
  // level (ponylang/ponyc#5422).
  const char* src =
    "trait T[X: T[X] #any]\n"
    "  fun tag m(): X\n"

    "class val C is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let outer = {() =>\n"
    "      let inner = {[A](x': A) =>\n"
    "        var x = x'\n"
    "        iftype A <: T[A] then\n"
    "          x = x.m()\n"
    "        end}\n"
    "      inner[C](C)}\n"
    "    outer()";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, RecursiveConstraintTupleInLambda)
{
  // A valid F-bounded tuple condition inside a lambda. The catch-up must
  // make both narrowed parameters (ponylang/ponyc#5422). The then branch
  // calls the narrowed method on both `x` (A) and `y` (B), so a fix that
  // made only the first parameter would fail to resolve `y.m()`.
  const char* src =
    "trait T[X: T[X] #any]\n"
    "  fun tag m(): X\n"

    "class val C is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A, B](x': A, y': B) =>\n"
    "      var x = x'\n"
    "      var y = y'\n"
    "      iftype (A, B) <: (T[A], T[B]) then\n"
    "        x = x.m()\n"
    "        y = y.m()\n"
    "      end}\n"
    "    f[C, C](C, C)";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, RecursiveConstraintNestedIftypeInLambda)
{
  // A second iftype nested in the then branch of the first, inside a lambda.
  // The catch-up must descend into the outer then branch so the inner iftype's
  // own narrowing is re-established; otherwise the inner `T[B]` reference binds
  // to the un-narrowed `B` and fails its constraint check (ponylang/ponyc
  // #5422).
  const char* src =
    "trait T[X: T[X] #any]\n"
    "  fun tag m(): X\n"

    "class val C is T[C]\n"
    "  fun tag m(): C => C.create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A, B](x': A, y': B) =>\n"
    "      var x = x'\n"
    "      var y = y'\n"
    "      iftype A <: T[A] then\n"
    "        iftype B <: T[B] then\n"
    "          x = x.m()\n"
    "          y = y.m()\n"
    "        end\n"
    "      end}\n"
    "    f[C, C](C, C)";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, NarrowedTypeparamUsedInLambdaBody)
{
  // The fix is not specific to F-bounded constraints: any narrowing condition
  // whose narrowed parameter is used in the then branch was rejected inside a
  // lambda and compiles at method scope. Here `hello()` only resolves once `A`
  // is narrowed to `Speak`, so this exercises the same path with a
  // plain (non-recursive) constraint (ponylang/ponyc#5422).
  const char* src =
    "trait Speak\n"
    "  fun tag hello(): None\n"

    "class val Dog is Speak\n"
    "  fun tag hello(): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A](x': A) =>\n"
    "      iftype A <: Speak then\n"
    "        x'.hello()\n"
    "      end}\n"
    "    f[Dog](Dog)";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, LocalBindingInLambdaIftypeThenBranch)
{
  // A local binding in the then branch of an iftype inside a lambda. The scope
  // pass has to go into the branch, or the binding has no symbol status and a
  // later pass asserts on it (ponylang/ponyc#5441).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A](x': A) =>\n"
    "      iftype A <: U8 then\n"
    "        let z = x'\n"
    "        None\n"
    "      end}\n"
    "    f[U8](0)";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ElseClause_NoTypeConstraintInLambda)
{
  // The narrowing must not leak into the else branch: in the
  // else clause `A` is not narrowed, so the narrowed method does not resolve.
  // Mirrors ElseClause_NoTypeConstraint on the lambda catch-up path
  // (ponylang/ponyc#5422).
  const char* src =
    "trait Speak\n"
    "  fun tag hello(): None\n"

    "class val Dog is Speak\n"
    "  fun tag hello(): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A](x': A) =>\n"
    "      iftype A <: Speak then\n"
    "        None\n"
    "      else\n"
    "        x'.hello()\n"
    "      end}\n"
    "    f[Dog](Dog)";

  TEST_ERROR(src, "couldn't find 'hello' in 'A'");
}


TEST_F(IftypeTest, SelfReferentialSubtypeConstraint)
{
  // An iftype whose subtype bound names the tested parameter through a
  // union desugars to a synthetic type parameter whose constraint
  // references itself. That self-referential constraint used to crash the
  // compiler (same recursion as ponylang/ponyc#2497); it must now be a
  // clean error.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[U8](0)\n"

    "  fun foo[A](x: A) =>\n"
    "    iftype A <: (A | None) then None end";

  TEST_ERROR(src, "can't appear directly in its own constraint");
}


TEST_F(IftypeTest, SelfReferentialSubtypeConstraintInLambda)
{
  // Same self-referential iftype constraint as above, but inside a lambda.
  // The lambda's body is processed through the object-literal catch-up
  // path, where the constraint's reference binds back to the original type
  // parameter rather than the synthetic iftype one. The self-reference
  // check must recognize both bindings, so this is rejected just like the
  // method-scope case (ponylang/ponyc#5404).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A](x: A) =>\n"
    "      iftype A <: (A | None) then None end}\n"
    "    f[U8](0)";

  TEST_ERROR(src, "can't appear directly in its own constraint");
}


TEST_F(IftypeTest, SelfReferentialSubtypeConstraintInObjectLiteral)
{
  // The same self-referential iftype constraint inside an object literal's
  // method. Object literals share the lambda catch-up path, so this must be
  // rejected too (ponylang/ponyc#5404).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun foo[A](x: A) =>\n"
    "        iftype A <: (A | None) then None end\n"
    "    end\n"
    "    o.foo[U8](0)";

  TEST_ERROR(src, "can't appear directly in its own constraint");
}


TEST_F(IftypeTest, SelfReferentialSubtypeConstraintTupleInLambda)
{
  // A tuple iftype condition whose first element's supertype names that
  // element through a union, inside a lambda. The self-reference reaches the
  // synthetic parameter through a tuple member rather than a bare union, so
  // it exercises a distinct branch of the constraint walk (ponylang/ponyc
  // #5404).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A, B](x: A, y: B) =>\n"
    "      iftype (A, B) <: ((A | None), B) then None end}\n"
    "    f[U8, U8](0, 0)";

  TEST_ERROR(src, "can't appear directly in its own constraint");
}


TEST_F(IftypeTest, SelfReferentialSubtypeConstraintIntersectionInLambda)
{
  // The self-referential supertype reaches the synthetic parameter through an
  // intersection member rather than a union, inside a lambda (ponylang/ponyc
  // #5404).
  //
  // This produces the same diagnostic as the equivalent method-scope condition
  // (parity restored by ponylang/ponyc#5422, which makes the narrowed
  // parameter on the lambda catch-up path).
  const char* src =
    "trait Tr\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {[A](x: A) =>\n"
    "      iftype A <: (A & Tr) then None end}\n"
    "    f[U8](0)";

  const char* errs[] = {
    "type parameter 'A' can't appear directly in its own constraint",
    NULL
  };
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(IftypeTest, SelfReferentialSubtypeConstraintInNestedLambda)
{
  // The self-referential iftype is two catch-up copies deep — a lambda nested
  // inside another lambda. Resolving the parameter to the root of its
  // ast_data chain must still collapse both copies to one identity so this is
  // rejected like the single-level cases (ponylang/ponyc#5404).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let outer = {() =>\n"
    "      let inner = {[A](x: A) =>\n"
    "        iftype A <: (A | None) then None end}\n"
    "      inner[U8](0)}\n"
    "    outer()";

  TEST_ERROR(src, "can't appear directly in its own constraint");
}


TEST_F(IftypeTest, NestedCond)
{
  const char* src =
    "trait T\n"
    "class C is T\n"
    "  fun tag c() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo[C](C)\n"

    "  fun foo[A](x: A) =>\n"
    "    iftype A <: T then\n"
    "      iftype A <: C then\n"
    "        x.c()\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReplaceTypeargs)
{
  const char* src =
    "class A\n"
    "  fun m() => None\n"
    "trait Cell[X]\n"
    "  fun get(): X\n"

    "actor Main\n"
    "  fun foo[X: Any #read](cell: Cell[X]) =>\n"
    "    iftype X <: A #read\n"
    "    then cell.get().m()\n"
    "    end\n"
    "  new create(env: Env) => None";
  TEST_COMPILE(src);
}

TEST_F(IftypeTest, InsideLambda)
{
  // From #3762
  const char* src =
    "primitive DoIt[T: (U8 | I8)]\n"
    "  fun apply(arg: T): T =>\n"
    "    let do_it = {(v: T): T =>\n"
    "      iftype T <: U8 then\n"
    "        v\n"
    "      else\n"
    "        v\n"
    "      end\n"
    "    }\n"
    "    do_it(arg)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

    TEST_COMPILE(src);
}

TEST_F(IftypeTest, AsAroundIftypeWithNarrowedCall)
{
  // Regression test for #2042: `as` wrapping an `iftype` whose body calls a
  // method on a narrowed type parameter previously crashed the compiler with
  // a use-after-free during AST replacement in expr_as.
  const char* src =
    "class LitString\n"
    "interface AST\n"
    "interface HasDocs\n"
    "  fun val docs(): (LitString | None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun foo[A: AST val](node: A) =>\n"
    "    try\n"
    "      iftype A <: HasDocs val\n"
    "      then node.docs()\n"
    "      end as LitString\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, AsAroundIftypeTupleTypeparam)
{
  // Variant of #2042 with a tuple typeparam constraint that narrows two
  // type parameters at once.
  const char* src =
    "class LitString\n"
    "interface AST\n"
    "interface HasDocs\n"
    "  fun val docs(): (LitString | None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun foo[A: AST val, B: AST val](a: A, b: B) =>\n"
    "    try\n"
    "      iftype (A, B) <: (HasDocs val, HasDocs val)\n"
    "      then a.docs()\n"
    "      end as LitString\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, AsAroundNestedIftypeWithNarrowedCall)
{
  // Variant of #2042 with a doubly-nested iftype that narrows the same
  // type parameter further before the method call.
  const char* src =
    "class LitString\n"
    "interface AST\n"
    "interface HasText\n"
    "interface HasDocs is HasText\n"
    "  fun val docs(): (LitString | None)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun foo[A: AST val](node: A) =>\n"
    "    try\n"
    "      iftype A <: HasText val then\n"
    "        iftype A <: HasDocs val\n"
    "        then node.docs()\n"
    "        end\n"
    "      end as LitString\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, AsTupleAroundIftypeWithNarrowedCall)
{
  // Variant of #2042 with a tuple target type, exercising add_as_type's
  // tuple-recursion branch.
  const char* src =
    "class LitString\n"
    "interface AST\n"
    "interface HasDocs\n"
    "  fun val docs(): (LitString, LitString)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun foo[A: AST val](node: A) =>\n"
    "    try\n"
    "      iftype A <: HasDocs val\n"
    "      then node.docs()\n"
    "      end as (LitString, LitString)\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnTypeParam_ClassTypes)
{
  // Returning concrete class values from iftype branches when the return type
  // is a type parameter (ponylang/ponyc#2121).
  const char* src =
    "class val Foo\n"
    "class val Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Foo val then recover Foo end\n"
    "    elseif J <: Bar val then recover Bar end\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnTypeParam_Primitives)
{
  // Returning primitive values from iftype branches when the return type
  // is a type parameter (ponylang/ponyc#2121).
  const char* src =
    "primitive Foo\n"
    "primitive Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Foo val then Foo\n"
    "    elseif J <: Bar val then Bar\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnTypeParam_MachineWords)
{
  // Returning machine-word types from iftype branches when the return type
  // is a type parameter (ponylang/ponyc#2121).
  const char* src =
    "type Nums is (F64 | I64)\n"

    "primitive Helper\n"
    "  fun test[J: Nums val](): J ? =>\n"
    "    iftype J <: F64 val then F64(0)\n"
    "    elseif J <: I64 val then I64(0)\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[F64]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnTypeParam_ThreeVariants)
{
  // Three-variant iftype returning concrete values for a type parameter
  // (ponylang/ponyc#2121).
  const char* src =
    "class val A\n"
    "class val B\n"
    "class val C\n"
    "type ABC is (A | B | C)\n"

    "primitive Helper\n"
    "  fun test[J: ABC val](): J ? =>\n"
    "    iftype J <: A val then recover A end\n"
    "    elseif J <: B val then recover B end\n"
    "    elseif J <: C val then recover C end\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[A]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnTypeParam_ThreeVariantMachineWords)
{
  // Three-variant iftype with machine-word types — exercises ast_settype on
  // intermediate elseif TK_IFTYPE_SET nodes (ponylang/ponyc#2121).
  const char* src =
    "type Nums is (F64 | I64 | U32)\n"

    "primitive Helper\n"
    "  fun test[J: Nums val](): J ? =>\n"
    "    iftype J <: F64 val then F64(1)\n"
    "    elseif J <: I64 val then I64(2)\n"
    "    elseif J <: U32 val then U32(3)\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[F64]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnTypeParam_WrongBranchTypes)
{
  // Each branch must return a value that matches the narrowed type parameter,
  // not just any member of the union (ponylang/ponyc#2121).
  const char* src =
    "class val Foo\n"
    "class val Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Foo val then recover Bar end\n"
    "    elseif J <: Bar val then recover Foo end\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_ERROR(src, "function body isn't the result type");
}


TEST_F(IftypeTest, ExplicitReturn_TypeParam)
{
  // Explicit return of concrete values from iftype branches when the return
  // type is a type parameter (ponylang/ponyc#2121).
  const char* src =
    "class val Foo\n"
    "class val Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Foo val then return recover Foo end\n"
    "    elseif J <: Bar val then return recover Bar end\n"
    "    end\n"
    "    error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ExplicitReturn_MachineWords)
{
  // Explicit return of machine-word types from iftype branches
  // (ponylang/ponyc#2121).
  const char* src =
    "type Nums is (F64 | I64)\n"

    "primitive Helper\n"
    "  fun test[J: Nums val](): J ? =>\n"
    "    iftype J <: F64 val then return F64(0)\n"
    "    elseif J <: I64 val then return I64(0)\n"
    "    end\n"
    "    error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[F64]()? end";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ExplicitReturn_WrongType)
{
  // Explicit return of wrong type from iftype branch must still fail
  // (ponylang/ponyc#2121).
  const char* src =
    "class val Foo\n"
    "class val Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Foo val then return recover Bar end\n"
    "    end\n"
    "    error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_ERROR(src, "returned value isn't the return type");
}

TEST_F(IftypeTest, NestedIftypeThatNoTypeReachesDoesntConsumeItsResult)
{
  // X is a P, so if P is a U8, no type reaches the innermost branch. The s in
  // the try's else is then not consumed there, and the try's then clause can
  // use it. If P is an I, a type can reach the branch, and that use is an
  // error.
  const char* before =
    "trait val I\n"
    "class val D is I\n"
    "class S\n"
    "  fun box size(): U8 => 0\n"
    "class C[P: Any val]\n"
    "  fun f[X: P](s: S iso): S iso^ =>\n"
    "    iftype X <: D then\n"
    "      iftype P <: ";
  const char* after =
    " then\n"
    "        try error else s then s.size() end\n"
    "      else\n"
    "        consume s\n"
    "      end\n"
    "    else\n"
    "      consume s\n"
    "    end\n";

  DO(test_compile((std::string(before) + "U8" + after).c_str(), "verify"));

  TearDown();
  SetUp();
  const char* errs[] = {
    "can't use a consumed local or field in an expression", NULL};
  DO(test_expected_errors((std::string(before) + "I" + after).c_str(), "verify",
    errs));
}

TEST_F(IftypeTest, NestedIftypeThatNoTypeReachesInBothOrders)
{
  // No type satisfies both conditions, whichever one is outside, so x isn't
  // consumed in the innermost branch. X is a P.
  const char* conditions[][2] = {
    {"A <: Any val", "A <: I box"},
    {"A <: I box", "A <: Any val"},
    {"A <: I ref", "A <: D box"},
    {"A <: D box", "A <: I ref"},
    {"X <: U8", "P <: String"},
    {"P <: String", "X <: U8"},
    {"X <: U8", "(P, A) <: (String, U8)"},
    {"(P, A) <: (String, U8)", "X <: U8"},
    {"X <: U8", "P! <: String"},
    {"P! <: String", "X <: U8"}
  };

  for(size_t i = 0; i < (sizeof(conditions) / sizeof(conditions[0])); i++)
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "trait I\n"
      "class D is I\n"
      "primitive O\n"
      "  fun f[A: Any #any, P: Any val, X: P](x: D iso)\n"
      "    : (D iso^, D iso^) ?\n"
      "  =>\n"
      "    iftype ") + conditions[i][0] + " then\n"
      "      iftype " + conditions[i][1] + " then (x, x) else error end\n"
      "    else error end\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(IftypeTest, NestedIftypeThatNoTypeReachesUnderModifiedSubject)
{
  // The type arguments of X and P can't meet both conditions on them. The
  // condition with a `!` doesn't change that.
  const char* methods[] = {
    "  fun f[A: Any #any, P: Any val, X: P](x: D iso)\n"
    "    : (D iso^, D iso^) ?\n"
    "  =>\n"
    "    iftype A! <: I box then\n"
    "      iftype X <: U8 then\n"
    "        iftype P <: String then (x, x) else error end\n"
    "      else error end\n"
    "    else error end\n",

    "  fun f[A: Any #any, P: Any val, X: P](x: D iso)\n"
    "    : (D iso^, D iso^) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[A: Any #any, P: Any val, X: P](x: D iso)\n"
    "    : (D iso^, D iso^) iftype A! <: I box ?\n"
    "  =>\n"
    "    iftype X <: U8 then\n"
    "      iftype P <: String then (x, x) else error end\n"
    "    else error end\n",

    "  fun f[P: Any #any, X: P](x: D iso): (D iso^, D iso^) ? =>\n"
    "    iftype X! <: I box then\n"
    "      iftype P <: U8 then (x, x) else error end\n"
    "    else error end\n",

    "  fun f[A: Any #any, P: Any val, X: P](x: D iso)\n"
    "    : (D iso^, D iso^) ?\n"
    "  =>\n"
    "    iftype A^ <: I iso^ then\n"
    "      iftype X <: U8 then\n"
    "        iftype P <: String then (x, x) else error end\n"
    "      else error end\n"
    "    else error end\n"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    std::string src = std::string("trait I\n"
      "class D is I\n"
      "primitive O\n") + method;
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(IftypeTest, NestedIftypeThatATypeReachesInBothOrders)
{
  // A type satisfies both conditions, so x is consumed twice in the innermost
  // branch. (I trn)! is an I box, and (I iso)! is an I tag. X is a P.
  const char* conditions[][2] = {
    {"X! <: I box", "X <: I trn"},
    {"X! <: I tag", "X <: I iso"},
    {"X! <: I tag", "P <: I iso"},
    {"P! <: I box", "X <: I trn"},
    {"(X!, Z) <: (I box, U8)", "X <: I trn"},
    {"Z <: V", "W <: E"}
  };

  for(size_t i = 0; i < (sizeof(conditions) / sizeof(conditions[0])); i++)
  {
    for(size_t outer = 0; outer < 2; outer++)
    {
      TearDown();
      SetUp();

      std::string src = std::string(
        "trait val V\n"
        "class val E is V\n"
        "trait I\n"
        "class D is I\n"
        "primitive O\n"
        "  fun f[P: Any #any, X: P, Z: Any val, W: Z](x: D iso)\n"
        "    : (D iso^, D iso^) ?\n"
        "  =>\n"
        "    iftype ") + conditions[i][outer] + " then\n"
        "      iftype " + conditions[i][1 - outer] + "\n"
        "      then (x, x) else error end\n"
        "    else error end\n";
      SCOPED_TRACE(src);
      const char* errs[] = {
        "can't use a consumed local or field in an expression", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(IftypeTest, NestedIftypeThatATypeReachesUnderAliasedClause)
{
  // The type arguments in the comments meet every condition, so they reach the
  // innermost branch, where x is consumed twice.
  const char* methods[] = {
    // C trn, Array[C trn] val and Array[C trn] val
    "  fun f[X: C #any, Y: Any val, Z: Y](x: D iso): (D iso^, D iso^) ? =>\n"
    "    iftype Z <: Array[C trn] val then\n"
    "      iftype X! <: C box then\n"
    "        iftype Y <: Array[X] val then (x, x) else error end\n"
    "      else error end\n"
    "    else error end\n",

    // C trn, C trn^ and C trn^
    "  fun f[X: C #any, Y: Any #any*, Z: Y](x: D iso): (D iso^, D iso^) ? =>\n"
    "    iftype X! <: C box then\n"
    "      iftype Z <: X^ then\n"
    "        iftype Y <: C trn^ then (x, x) else error end\n"
    "      else error end\n"
    "    else error end\n",

    // C iso and C iso
    "  fun f[X: Any #any, Y: (C box | X)](x: D iso): (D iso^, D iso^) ? =>\n"
    "    error\n"
    "  fun f[X: Any #any, Y: (C box | X)](x: D iso): (D iso^, D iso^)\n"
    "    iftype X! <: Any tag ?\n"
    "  =>\n"
    "    iftype Y <: C iso then (x, x) else error end\n",

    // C iso for each
    "  fun f[X: Any #any, Y: (C tag | X), Z: (C tag | Y)](x: D iso)\n"
    "    : (D iso^, D iso^) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[X: Any #any, Y: (C tag | X), Z: (C tag | Y)](x: D iso)\n"
    "    : (D iso^, D iso^) iftype X! <: C tag ?\n"
    "  =>\n"
    "    iftype Z <: C iso then (x, x) else error end\n",

    "  fun f[X: Any #any, Y: (C tag | D tag | X), Z: (C tag | D tag | Y)]\n"
    "    (x: D iso): (D iso^, D iso^) ?\n"
    "  =>\n"
    "    error\n"
    "  fun f[X: Any #any, Y: (C tag | D tag | X), Z: (C tag | D tag | Y)]\n"
    "    (x: D iso): (D iso^, D iso^) iftype X! <: C tag ?\n"
    "  =>\n"
    "    iftype Z <: C iso then (x, x) else error end\n",

    // C trn, where the method that uses X is in an object literal
    "  fun f[X: C #any](x: D iso): (D iso^, D iso^) ? => error\n"
    "  fun f[X: C #any](x: D iso): (D iso^, D iso^) iftype X! <: C box ? =>\n"
    "    let o = object\n"
    "      fun g(y: D iso): (D iso^, D iso^) ? =>\n"
    "        iftype X <: C trn then (y, y) else error end\n"
    "    end\n"
    "    o.g(consume x)?\n",

    // C trn, in a lambda
    "  fun f[X: C #any](x: D iso): (D iso^, D iso^) ? => error\n"
    "  fun f[X: C #any](x: D iso): (D iso^, D iso^) iftype X! <: C box ? =>\n"
    "    let l =\n"
    "      {(y: D iso): (D iso^, D iso^) ? =>\n"
    "        iftype X <: C trn then (y, y) else error end\n"
    "      }\n"
    "    l(consume x)?\n"
  };

  for(const char* method : methods)
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "class D\n"
      "primitive O\n") + method;
    SCOPED_TRACE(src);
    const char* errs[] = {
      "can't use a consumed local or field in an expression", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(IftypeTest, NestedIftypeThatNoTypeReachesInAGenericClass)
{
  // X, which no condition names, is an M and an N.
  const char* conditions[][2] = {
    {"M <: U8", "N <: String"},
    {"N <: String", "M <: U8"}
  };

  for(size_t i = 0; i < (sizeof(conditions) / sizeof(conditions[0])); i++)
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "class D\n"
      "class O[M: Any val, N: Any val, X: (M & N)]\n"
      "  fun f(x: D iso): (D iso^, D iso^) ? =>\n"
      "    iftype ") + conditions[i][0] + " then\n"
      "      iftype " + conditions[i][1] + " then (x, x) else error end\n"
      "    else error end\n";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(IftypeTest, IftypeInASpecializationThatNoTypeReaches)
{
  // The guard of the method counts like an iftype around its body.
  const struct
  {
    const char* guard;
    const char* condition;
    bool reached;
  } programs[] = {
    {"X <: String", "P <: U8", false},
    {"X <: String or X <: U16", "P <: U8", false},
    {"X <: String or X <: U8", "P <: U8", true},
    {"Y! <: Any tag", "Y <: D iso", true}
  };

  for(size_t i = 0; i < (sizeof(programs) / sizeof(programs[0])); i++)
  {
    TearDown();
    SetUp();

    std::string method =
      "  fun f[P: Any val, X: P, Y: Any #any](x: D iso): (D iso^, D iso^)";
    std::string src = std::string(
      "class D\n"
      "primitive O\n") +
      method + " ? => error\n" +
      method + " iftype " + programs[i].guard + " ? =>\n"
      "    iftype " + programs[i].condition + " then (x, x) else error end\n";
    SCOPED_TRACE(src);

    if(programs[i].reached)
    {
      const char* errs[] = {
        "can't use a consumed local or field in an expression", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    } else {
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(IftypeTest, WithInAnIftypeThatNoTypeReaches)
{
  // The initialiser of a with block can't be an iso, except where no type
  // reaches the block. X is a P.
  const std::string before =
    "trait val I\n"
    "class val D is I\n"
    "class Dd\n"
    "  fun tag dispose() => None\n"
    "primitive O\n"
    "  fun mk(): Dd iso^ => recover iso Dd end\n"
    "  fun f[P: Any val, X: P]() =>\n"
    "    iftype X <: D then\n"
    "      iftype P <: ";
  const std::string after =
    " then\n"
    "        with d = O.mk() do None end\n"
    "      end\n"
    "    end\n";

  DO(test_compile((before + "U8" + after).c_str(), "verify"));

  TearDown();
  SetUp();
  const char* errs[] = {
    "the initialiser of a with block can't be iso or trn", NULL};
  DO(test_expected_errors((before + "I" + after).c_str(), "verify", errs));
}

TEST_F(IftypeTest, WithInALiteralThatNoTypeReaches)
{
  // As in WithInAnIftypeThatNoTypeReaches, with the block in a lambda or an
  // object literal.
  const std::string before =
    "class Dd\n"
    "  fun tag dispose() => None\n"
    "primitive O\n"
    "  fun mk(): Dd iso^ => recover iso Dd end\n"
    "class C[A: ";
  const std::string lambda =
    " val]\n"
    "  fun f(): Any => None\n"
    "  fun f(): Any iftype A <: U8 =>\n"
    "    {() => with d = O.mk() do None end}\n";
  const std::string object =
    " val]\n"
    "  fun f(): Any =>\n"
    "    iftype A <: U8 then\n"
    "      object\n"
    "        fun g() => with d = O.mk() do None end\n"
    "      end\n"
    "    end\n";

  for(const std::string& literal : {lambda, object})
  {
    SCOPED_TRACE(literal);
    TearDown();
    SetUp();
    DO(test_compile((before + "String" + literal).c_str(), "verify"));

    TearDown();
    SetUp();
    const char* errs[] = {
      "the initialiser of a with block can't be iso or trn", NULL};
    DO(test_expected_errors((before + "Any" + literal).c_str(), "verify",
      errs));
  }
}

TEST_F(IftypeTest, NestedIftype_ImplicitReturn)
{
  // Nested iftype where the outer then-branch body is another iftype
  // (ponylang/ponyc#2121).
  const char* src =
    "trait val Base\n"
    "trait val Sub is Base\n"
    "class val Foo is Sub\n"
    "class val Bar is Base\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Base val then\n"
    "      iftype J <: Sub val then\n"
    "        iftype J <: Foo val then recover Foo end\n"
    "        else error\n"
    "        end\n"
    "      else error\n"
    "      end\n"
    "    elseif J <: Bar val then recover Bar end\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NestedIftype_ExplicitReturn)
{
  // Explicit return inside nested iftype branches (ponylang/ponyc#2121).
  const char* src =
    "trait val Base\n"
    "trait val Sub is Base\n"
    "class val Foo is Sub\n"
    "class val Bar is Base\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Base val then\n"
    "      iftype J <: Sub val then\n"
    "        iftype J <: Foo val then return recover Foo end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NestedIftype_WrongType)
{
  // Wrong type inside nested iftype must still fail (ponylang/ponyc#2121).
  const char* src =
    "trait val Base\n"
    "class val Foo is Base\n"
    "class val Bar is Base\n"
    "type FooBar is (Foo | Bar)\n"

    "primitive Helper\n"
    "  fun test[J: FooBar val](): J ? =>\n"
    "    iftype J <: Base val then\n"
    "      iftype J <: Foo val then recover Bar end\n"
    "      else error\n"
    "      end\n"
    "    else error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Helper.test[Foo]()? end";

  TEST_ERROR(src, "function body isn't the result type");
}


TEST_F(IftypeTest, ReturnGenericContainer_CapNarrowing)
{
  const char* src =
    "class MyBox[A]\n"
    "  new create() => None\n"

    "  fun clone(): MyBox[A]^ =>\n"
    "    iftype A <: Any val then\n"
    "      recover iso MyBox[A].create() end\n"
    "    else\n"
    "      MyBox[A].create()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = MyBox[String val].create()\n"
    "    a.clone()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnGenericContainer_ShareConstraint)
{
  const char* src =
    "class MyBox[A]\n"
    "  new create() => None\n"

    "  fun clone(): MyBox[A]^ =>\n"
    "    iftype A <: Any #share then\n"
    "      recover iso MyBox[A].create() end\n"
    "    else\n"
    "      MyBox[A].create()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = MyBox[U32].create()\n"
    "    a.clone()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnGenericContainer_UnionConstraint)
{
  const char* src =
    "type StringOrU32 is (String | U32)\n"

    "class MyBox[A: StringOrU32]\n"
    "  new create() => None\n"

    "  fun clone(): MyBox[A]^ =>\n"
    "    iftype A <: String val then\n"
    "      recover iso MyBox[A].create() end\n"
    "    else\n"
    "      MyBox[A].create()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = MyBox[String val].create()\n"
    "    a.clone()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnGenericContainer_ExplicitReturn)
{
  const char* src =
    "class MyBox[A]\n"
    "  new create() => None\n"

    "  fun clone(): MyBox[A]^ ? =>\n"
    "    iftype A <: Any val then\n"
    "      return recover iso MyBox[A].create() end\n"
    "    end\n"
    "    error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = MyBox[String val].create()\n"
    "    try a.clone()? end\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, ReturnGenericContainer_WrongTypeArg)
{
  const char* src =
    "class MyBox[A]\n"
    "  new create() => None\n"

    "  fun clone(): MyBox[A]^ =>\n"
    "    iftype A <: Any val then\n"
    "      recover iso MyBox[U8].create() end\n"
    "    else\n"
    "      MyBox[A].create()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = MyBox[String val].create()\n"
    "    a.clone()\n";

  TEST_ERROR(src, "function body isn't the result type");
}


TEST_F(IftypeTest, ReturnGenericContainer_MultipleTypeParams)
{
  const char* src =
    "class Pair[A, B]\n"
    "  new create() => None\n"

    "  fun clone(): Pair[A, B]^ =>\n"
    "    iftype (A, B) <: (Any val, Any val) then\n"
    "      recover iso Pair[A, B].create() end\n"
    "    else\n"
    "      Pair[A, B].create()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = Pair[String val, U32].create()\n"
    "    p.clone()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedExpressionNarrowingThroughTraitChain)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "trait Base[A: Any val]\n"
    "  fun check(item: A): U64 =>\n"
    "    iftype A <: Scored then item.score() else 10 end\n"

    "trait Middle[B: Any val] is Base[B]\n"
    "primitive Combined[C: Any val] is Middle[C]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedSpecializationNarrowingWithRenamedParameter)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "trait Group[A: Any val]\n"
    "  fun check(item: A): U64 => 10\n"
    "  fun check(item: A): U64 iftype A <: Scored => item.score()\n"

    "primitive Combined[B: Any val] is Group[B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedNestedNarrowingRetainsEnclosingConstraint)
{
  // An iftype narrowing C nested in one narrowing A, in a default method a
  // generic primitive takes from its trait: the inner branch still has A
  // narrowed.
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "interface val Ranked\n"
    "  fun rank(): U64\n"

    "trait Group[A: Any val, C: Any val]\n"
    "  fun check(a: A, c: C): U64 =>\n"
    "    iftype A <: Scored then\n"
    "      a.score()\n"
    "      iftype C <: Ranked then a.score() + c.rank() else a.score() end\n"
    "    else\n"
    "      10\n"
    "    end\n"

    "primitive Combined[B: Any val] is Group[B, B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "verify"));

  ast_t* method = lookup_member("Combined", "check");
  ASSERT_ID(TK_FUN, method);
  ast_t* body = ast_childidx(method, 7);
  ASSERT_ID(TK_SEQ, body);

  // The outer iftype's then branch: `a.score()`, then the inner iftype.
  ast_t* outer = ast_child(ast_child(body));
  ASSERT_ID(TK_IFTYPE, outer);
  ast_t* outer_then = ast_childidx(outer, 2);
  ASSERT_ID(TK_SEQ, outer_then);
  ast_t* inner_set = ast_childlast(outer_then);
  ASSERT_ID(TK_IFTYPE_SET, inner_set);
  ast_t* inner = ast_child(inner_set);
  ASSERT_ID(TK_IFTYPE, inner);

  // The inner then branch: `a.score() + c.rank()`. The receiver `a` of
  // score() still has A narrowed to Scored.
  ast_t* add = ast_child(ast_childidx(inner, 2));
  ASSERT_ID(TK_CALL, add);
  ast_t* score_call = ast_child(ast_child(add));
  ASSERT_ID(TK_CALL, score_call);
  ast_t* a = ast_child(ast_child(score_call));
  ASSERT_ID(TK_PARAMREF, a);

  const char* a_type = ast_print_type(ast_type(a), opt.strtab);
  ASSERT_NE(nullptr, strstr(a_type, "Scored")) << a_type;
}


TEST_F(IftypeTest, InheritedNarrowingBindsGenericResult)
{
  const char* src =
    "primitive Foo\n"
    "primitive Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "trait Group[A: FooBar val]\n"
    "  fun check(): A ? =>\n"
    "    iftype A <: Foo val then Foo else error end\n"

    "primitive Combined[B: FooBar val] is Group[B]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Combined[Foo].check()? end\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedGuardNarrowingBindsGenericSignature)
{
  const char* src =
    "primitive Foo\n"
    "primitive Bar\n"
    "type FooBar is (Foo | Bar)\n"

    "trait Group[A: FooBar val]\n"
    "  fun check(a: A): A => a\n"
    "  fun check(a: A): A iftype A <: Foo val => Foo\n"

    "primitive Combined[B: FooBar val] is Group[B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedDisjunctionRetainsBothAlternatives)
{
  const char* src =
    "interface val Left\n"
    "  fun score(): U64\n"
    "  fun left()\n"

    "interface val Right\n"
    "  fun score(): U64\n"
    "  fun right()\n"

    "trait Group[A: Any val]\n"
    "  fun check(a: A): U64 => 10\n"
    "  fun check(a: A): U64 iftype A <: Left or A <: Right => a.score()\n"

    "primitive Combined[B: Any val] is Group[B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "verify"));

  ast_t* group = lookup_member("Combined", "check");
  ASSERT_ID(TK_METHODGROUP, group);
  ast_t* guard = ast_childidx(ast_sibling(ast_child(group)), 5);
  ASSERT_ID(TK_IFTYPEGUARD_OR, guard);
  ast_t* first_clause = ast_child(guard);
  ast_t* store = ast_childidx(first_clause, 2);
  ast_t* constraint = ast_childidx(ast_child(store), 1);
  ASSERT_ID(TK_ISECTTYPE, constraint);
  ast_t* alternatives = ast_childlast(constraint);
  ASSERT_ID(TK_UNIONTYPE, alternatives);
  ASSERT_EQ(2u, ast_childcount(alternatives));
  EXPECT_EQ(lookup_type("Left"), ast_data(ast_child(alternatives)));
  EXPECT_EQ(lookup_type("Right"), ast_data(ast_childlast(alternatives)));
}


TEST_F(IftypeTest, InheritedGuardOnMethodParameter)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "trait Group\n"
    "  fun check[A: Any val](arg: A): U64 => 10\n"
    "  fun check[A: Any val](arg: A): U64 iftype A <: Scored => 20\n"

    "primitive Combined is Group\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedExpressionRetainsEnclosingGuard)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "interface val Ranked\n"
    "  fun rank(): U64\n"

    "trait Group[A: Any val, C: Any val]\n"
    "  fun check(a: A, c: C): U64 => 10\n"
    "  fun check(a: A, c: C): U64 iftype A <: Scored =>\n"
    "    iftype C <: Ranked then a.score() + c.rank() else a.score() end\n"

    "primitive Combined[B: Any val] is Group[B, B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedRecursiveConstraintThroughTraitChain)
{
  const char* src =
    "trait Recursive[X: Recursive[X] #any]\n"
    "  fun tag next(): X\n"

    "class val Item is Recursive[Item]\n"
    "  fun tag next(): Item => Item.create()\n"

    "trait Base[A]\n"
    "  fun check(arg: A) =>\n"
    "    var item = arg\n"
    "    iftype A <: Recursive[A] then item = item.next() end\n"

    "trait Middle[B] is Base[B]\n"
    "primitive Combined[C] is Middle[C]\n"

    "actor Main\n"
    "  new create(env: Env) => Combined[Item].check(Item)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedConstraintsDoNotBindToEachOther)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "trait Group[C: Scored, E: Scored, A, D]\n"
    "  fun check(a: A, d: D): U64 =>\n"
    "    iftype (A, D) <: (C, E) then a.score() + d.score() else 10 end\n"

    "primitive Combined[X: Scored, Y: Scored] is Group[Y, X, X, Y]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedConstraintsKeepDonorDependencies)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "interface val Ranked\n"
    "  fun rank(): U64\n"

    "trait Group[A, C, D, E]\n"
    "  fun check(a: A, c: C, d: D, e: E): U64 =>\n"
    "    iftype (A, C, D, E) <: (C, Scored, E, Ranked) then\n"
    "      a.score() + c.score() + d.rank() + e.rank()\n"
    "    else\n"
    "      10\n"
    "    end\n"

    "primitive Combined[B, F] is Group[B, F, F, B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedNarrowingKeepsReceiverConstraint)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "interface val Ranked\n"
    "  fun rank(): U64\n"

    "trait Group[A: Any val, C: Scored]\n"
    "  fun check(a: A, c: C): U64 =>\n"
    "    iftype A <: Ranked then a.rank() + c.score() else 10 end\n"

    "primitive Combined[B: Scored] is Group[B, B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedGuardNarrowsSignatureCapability)
{
  const char* src =
    "class Cell\n"
    "  fun ref update() => None\n"

    "trait Group[A: Any #any]\n"
    "  fun check(a: A): Bool => false\n"
    "  fun check(a: A): Bool iftype A <: Cell ref =>\n"
    "    let cell: A = a\n"
    "    cell.update()\n"
    "    true\n"

    "primitive Combined[B: Any #any] is Group[B]\n"

    "actor Main\n"
    "  new create(env: Env) => Combined[Cell ref].check(Cell)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedNarrowingUpdatesExplicitLocalType)
{
  const char* src =
    "class Cell\n"
    "  fun ref update() => None\n"

    "trait Group[A: Any #any]\n"
    "  fun check(a: A): Bool =>\n"
    "    iftype A <: Cell ref then\n"
    "      let cell: A = a\n"
    "      cell.update()\n"
    "      true\n"
    "    else\n"
    "      false\n"
    "    end\n"

    "primitive Combined[B: Any #any] is Group[B]\n"

    "actor Main\n"
    "  new create(env: Env) => Combined[Cell ref].check(Cell)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedExpressionKeepsSameNamedMethodParameter)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "interface val Labeled\n"
    "  fun label(): U64\n"

    "trait Group[A: Any val]\n"
    "  fun check[BB: Labeled](arg: A): U64 =>\n"
    "    iftype A <: Scored then\n"
    "      let arr = Array[BB]\n"
    "      try arr(0)?.label() end\n"
    "      arg.score()\n"
    "    else\n"
    "      10\n"
    "    end\n"

    "primitive Combined[BB: Any val] is Group[BB]\n"
    "primitive CaseOnly[Bb: Any val] is Group[Bb]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedGuardKeepsSameNamedMethodParameter)
{
  const char* src =
    "interface val Scored\n"
    "  fun score(): U64\n"

    "interface val Labeled\n"
    "  fun label(): U64\n"

    "trait Group[A: Any val]\n"
    "  fun check[BB: Labeled](arg: A): U64 => 10\n"
    "  fun check[BB: Labeled](arg: A): U64 iftype A <: Scored =>\n"
    "    let arr = Array[BB]\n"
    "    try arr(0)?.label() end\n"
    "    arg.score()\n"

    "primitive Combined[BB: Any val] is Group[BB]\n"
    "primitive CaseOnly[Bb: Any val] is Group[Bb]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedGuardedSignatureThroughDiamond)
{
  const char* src =
    "class Cell\n"

    "trait Base[A: Any #any]\n"
    "  fun check(arg: A): Bool => false\n"
    "  fun check(arg: A): Bool iftype A <: Cell ref => true\n"

    "trait First[C: Any #any] is Base[C]\n"
    "trait Second[D: Any #any] is Base[D]\n"
    "primitive Combined[B: Any #any] is (First[B] & Second[B])\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedGuardedSignatureThroughDiamondInTrait)
{
  // As InheritedGuardedSignatureThroughDiamond, with a trait where the two
  // paths meet. The specialization is compared with itself.
  const char* src =
    "class Cell\n"

    "trait Base[A: Any #any]\n"
    "  fun check(arg: A): Bool => false\n"
    "  fun check(arg: A): Bool iftype A <: Cell ref => true\n"

    "trait First[C: Any #any] is Base[C]\n"
    "trait Second[D: Any #any] is Base[D]\n"
    "trait Combined[B: Any #any] is (First[B] & Second[B])\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedBareConstraintsRemainValid)
{
  const char* src =
    "trait Base[A, C]\n"
    "  fun direct(a: A): U64 => iftype A <: A then 20 else 10 end\n"
    "  fun reciprocal(a: A, c: C): U64 =>\n"
    "    iftype (A, C) <: (C, A) then 20 else 10 end\n"

    "primitive Combined[B, D] is Base[B, D]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Combined[None, None].direct(None)\n"
    "    Combined[None, None].reciprocal(None, None)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedSpecializationWithTypeParameterGivenTwice)
{
  // C gives T the same type parameter for both of its own. The guard narrows
  // the capability of the type parameter in the parameters and the result.
  struct { const char* set; const char* f; const char* guard; } cases[] =
  {
    {"Any #any", "(t: P): None", "P <: U8"},
    {"Any #any", "(t: Q): None", "Q <: U8"},
    {"Any #send", "(t: P): None", "P <: U8"},
    {"Any #read", "(t: P): None", "P <: U8"},
    {"Any #share", "(t: P): None", "P <: U8"},
    {"Any val", "(t: P): None", "P <: U8"},
    {"Any #any", "(t: Array[P] box): None", "P <: U8"},
    {"Any #any", "(t: P, u: Q): None", "P <: Any val and Q <: U8"},
    {"Any #any", "(t: P): None", "P <: U8 or P <: U16"},
    {"Any #any", "(t: P): (P | None)", "P <: Any val"},
    {"Any #any", "[X: P](t: X): None", "P <: U8"},
    // The guard narrows f's own type parameter.
    {"Any #any", "[X: Any #any](t: X): None", "X <: U8"},
    {"Any #any", "[X: P](t: X): None", "X <: U8"},
    {"Any #any", "[X: P](t: X): None", "X <: U8 and P <: U8"},
    // With P and Q the same, a narrowed one in a constraint would be a
    // constraint that refers to itself.
    {"Any #any", "[X: P, Y: Q](t: P): None", "Y <: Q and Q <: X"},
    {"Any #any", "[X: P, Y: Q](t: P): None", "P <: Y or P <: Any val"},
    {"Any #any", "[X: P, Y: X](t: P): None", "Q <: Y or Q <: X"}};

  for(auto& t : cases)
  {
    for(const char* provides : {"T[P, P]", "T2[P]"})
    {
      SCOPED_TRACE(t.set);
      SCOPED_TRACE(t.f);
      SCOPED_TRACE(provides);
      TearDown();
      SetUp();

      std::string set(t.set);
      std::string f = std::string("  fun f") + t.f;
      std::string src = "trait val T[P: " + set + ", Q: " + set + "]\n" +
        f + " => None\n" +
        f + " iftype " + t.guard + " => None\n"
        "trait val T2[P: " + set + "] is T[P, P]\n"
        "primitive C[P: " + set + "] is " + provides + "\n"
        "actor Main\n"
        "  new create(env: Env) => C[U8]; C[None]";

      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, InheritedSpecializationWithTypeParameterInTypeArgument)
{
  for(const char* provides : {"T[P, Array[P] ref]", "T[P, (P | None)]",
    "T[P, Array[Array[P] ref] ref]", "T[Array[P] ref, P]", "T[P!, P]",
    "T[P!, U8]", "T[P^, U8]"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();

    std::string src = std::string("trait val T[P: Any #any*, Q: Any #any]\n"
      "  fun f(t: P!, u: Q): (Q | None) => None\n"
      "  fun f(t: P!, u: Q): (Q | None) iftype P <: U8 => None\n"
      "  fun f(t: P!, u: Q): (Q | None) iftype Q <: U8 => None\n"
      "primitive C[P: Any #any] is ") + provides + "\n"
      "actor Main\n"
      "  new create(env: Env) => C[U8]; C[None]";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, ObjectLiteralInheritsSpecializationThatNarrowsTwice)
{
  // Both clauses narrow the same type parameter of V. The literal is in a
  // trait's method, so C gets a copy of it.
  const char* params_and_provides[][3] = {
    {"P: Any #any", "P", "T[P, P]"},
    {"P: Any #any, R: Any #any", "P, R", "T[P, R]"},
    {"P: Any #read, R: Any #read", "P, R", "T[P, R]"}};

  for(auto& c : params_and_provides)
  {
    for(const char* guard : {"Q <: U8 and Q <: Any val",
      "Q <: Any val and Q <: U8", "P <: Any val and Q <: U8"})
    {
      SCOPED_TRACE(std::string(c[0]) + " " + guard);
      TearDown();
      SetUp();

      std::string src = std::string("trait val T[P: Any #any, Q: Any #any]\n"
        "  fun f(t: Q): (Q | None) => None\n"
        "  fun f(t: Q): (Q | None) iftype ") + guard + " => t\n"
        "trait val V[" + c[0] + "]\n"
        "  fun v(): Any val => object val is " + c[2] + " end\n"
        "primitive C[" + c[0] + "] is V[" + c[1] + "]\n"
        "actor Main\n"
        "  new create(env: Env) => None";

      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, InheritedSpecializationOtherParameterThanDefaultRejected)
{
  // The unguarded f is C's own.
  const char* src =
    "trait val T[P: Any #any, Q: Any #any]\n"
    "  fun f(t: P): None => None\n"
    "  fun f(t: P): None iftype P <: U8 => None\n"
    "primitive C[P: Any #any] is T[P, P]\n"
    "  fun f(t: (P | None)): None => None\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "specialization parameter type does not match the default");
}

TEST_F(IftypeTest, InheritedDefaultBodyUpdatesExplicitLocalType)
{
  const char* src =
    "class Cell\n"
    "  fun ref update() => None\n"

    "trait Signature[A: Any #any]\n"
    "  fun check(a: A): Bool\n"

    "trait Implementation[A: Any #any] is Signature[A]\n"
    "  fun check(a: A): Bool =>\n"
    "    iftype A <: Cell ref then\n"
    "      let cell: A = a\n"
    "      cell.update()\n"
    "      true\n"
    "    else\n"
    "      false\n"
    "    end\n"

    "primitive Combined[B: Any #any] is Implementation[B]\n"

    "actor Main\n"
    "  new create(env: Env) => Combined[Cell ref].check(Cell)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, DisjunctionGuardOnMethodParameter)
{
  const char* src =
    "interface val Left\n"
    "  fun score(): U64\n"
    "  fun left()\n"

    "interface val Right\n"
    "  fun score(): U64\n"
    "  fun right()\n"

    "primitive LeftVal\n"
    "  fun score(): U64 => 1\n"
    "  fun left() => None\n"

    "primitive RightVal\n"
    "  fun score(): U64 => 2\n"
    "  fun right() => None\n"

    "primitive Checker\n"
    "  fun check[A: Any val](a: A): U64 => 0\n"
    "  fun check[A: Any val](a: A): U64"
    " iftype A <: Left or A <: Right => a.score()\n"
    "  fun renamed[A: Any val](a: A): U64 => 0\n"
    "  fun renamed[B: Any val](a: B): U64"
    " iftype B <: Left or B <: Right => a.score()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Checker.check[LeftVal](LeftVal)\n"
    "    Checker.check[RightVal](RightVal)\n"
    "    Checker.check[None](None)\n"
    "    Checker.renamed[LeftVal](LeftVal)\n"
    "    Checker.renamed[RightVal](RightVal)\n"
    "    Checker.renamed[None](None)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, DisjunctionGuardOnMethodParameterInObjectLiteral)
{
  const char* src =
    "interface val Left\n"
    "  fun score(): U64\n"
    "  fun left()\n"

    "interface val Right\n"
    "  fun score(): U64\n"
    "  fun right()\n"

    "primitive LeftVal\n"
    "  fun score(): U64 => 1\n"
    "  fun left() => None\n"

    "primitive RightVal\n"
    "  fun score(): U64 => 2\n"
    "  fun right() => None\n"

    "trait Group\n"
    "  fun check[A: Any val](a: A): U64 => 0\n"
    "  fun check[A: Any val](a: A): U64"
    " iftype A <: Left or A <: Right => 99\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o1 = object\n"
    "      fun check[A: Any val](a: A): U64 => 0\n"
    "      fun check[A: Any val](a: A): U64"
    " iftype A <: Left or A <: Right => a.score()\n"
    "    end\n"
    "    let o2 = object is Group\n"
    "      fun check[A: Any val](a: A): U64"
    " iftype A <: Left or A <: Right => a.score()\n"
    "    end\n"
    "    o2.check[LeftVal](LeftVal)\n"
    "    o2.check[RightVal](RightVal)\n"
    "    o2.check[None](None)\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedDisjunctionOnMethodParameter)
{
  const char* src =
    "interface val Left\n"
    "  fun score(): U64\n"
    "  fun left()\n"

    "interface val Right\n"
    "  fun score(): U64\n"
    "  fun right()\n"

    "primitive LeftVal\n"
    "  fun score(): U64 => 1\n"
    "  fun left() => None\n"

    "primitive RightVal\n"
    "  fun score(): U64 => 2\n"
    "  fun right() => None\n"

    "trait Group\n"
    "  fun check[A: Any val](a: A): U64 => 0\n"
    "  fun check[A: Any val](a: A): U64"
    " iftype A <: Left or A <: Right => a.score()\n"

    "primitive Combined is Group\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Combined.check[LeftVal](LeftVal)\n"
    "    Combined.check[RightVal](RightVal)\n"
    "    Combined.check[None](None)\n";

  TEST_COMPILE(src);
}

// ponylang/ponyc#6999: a type parameter narrowed by an iftype holds the same
// type argument as the parameter, so a value of the narrowed type is a value
// of the parameter.
TEST_F(IftypeTest, NarrowedTypeParamIsSubtypeOfParam)
{
  const char* src =
    "primitive P[T: Any #any]\n"
    "  fun a(x: T) =>\n"
    "    let y: T = iftype T <: Any #read then consume x else consume x end\n"
    "  fun b(x: T) =>\n"
    "    let y: T = iftype T <: Any box then consume x else consume x end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NarrowedTypeParamBehindAViewpointIsSubtypeOfParam)
{
  // An `if` with the same branches is the control.
  for(const char* view : {"this->T", "iso->T", "trn->T", "T->Foo val",
    "T->Foo ref", "T"})
  {
    for(const char* cond : {"if true", "iftype T <: Any box"})
    {
      // Only a type parameter that is always one concrete type can be a
      // viewpoint. The constructor makes T one.
      std::string src = std::string("class Foo\n"
        "trait Makes\n"
        "  new create()\n"
        "class H[T: Makes #read]\n"
        "  fun f(x: ") + view + ") =>\n"
        "    let y: " + view + " = " + cond +
        " then consume x else consume x end\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// A `box->T` is a T if T is a #share.
TEST_F(IftypeTest, ViewpointOfANarrowedTypeParamIsTheTypeParam)
{
  for(const char* set : {"#share", "#any"})
  {
    std::string src = std::string("class H[T: Any #any]\n"
      "  fun f(x: box->T, fallback: T) =>\n"
      "    let y: T = iftype T <: Any ") + set +
      " then x else consume fallback end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(strcmp(set, "#share") == 0)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
    }
  }
}

TEST_F(IftypeTest, NarrowedTypeParamAliasKeepsEphemerality)
{
  // x isn't consumed: a #read alias is the same capability, and a #send
  // alias isn't, since iso! is tag.
  const char* src =
    "primitive P[T: Any #any]\n"
    "  fun a(x: T) =>\n"
    "    let y: T = iftype T <: Any #read then x else consume x end\n"
    "  fun b(x: T) =>\n"
    "    let y: T = iftype T <: Any #send then x else consume x end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "right side must be a subtype of left side");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_EQ(5u, errormsg->line);
}

// A narrowed type parameter is still only a subtype of its own parameter.
TEST_F(IftypeTest, NarrowedTypeParamIsNotAnotherParam)
{
  const char* src =
    "primitive P[T: Any #any, U: Any #any]\n"
    "  fun a(x: T) =>\n"
    "    let y: U = iftype T <: Any #read then consume x else consume x end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

// The nodes with token `id` under `ast`, in source order.
static void collect_nodes(ast_t* ast, token_id id, std::vector<ast_t*>& out)
{
  if(ast_id(ast) == id)
    out.push_back(ast);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    collect_nodes(child, id, out);
}

TEST_F(IftypeTest, OriginOfNarrowingIsIftypeOrGuardClause)
{
  const char* src =
    "trait val Bar\n"
    "  fun bar(): U8\n"

    "trait val Qux\n"
    "  fun qux(): U8\n"

    "primitive P[A: Any val]\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun f(a: A): U8 iftype A <: Bar =>\n"
    "    iftype A <: Qux then a.qux() else a.bar() end\n"
    "  fun g(a: A): U8 => 0\n"
    "  fun g(a: A): U8 iftype A <: Bar or A <: Qux => 1\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "expr"));

  ast_t* entity = lookup_type("P");
  ASSERT_ID(TK_PRIMITIVE, entity);
  ast_t* param = ast_child(ast_childidx(entity, 1));
  ASSERT_ID(TK_TYPEPARAM, param);
  ASSERT_EQ((ast_t*)NULL, typeparam_origin(param));
  ASSERT_EQ((ast_t*)NULL, typeparam_narrowing_store(entity));

  std::vector<ast_t*> iftypes;
  collect_nodes(entity, TK_IFTYPE, iftypes);
  ASSERT_EQ(1u, iftypes.size());
  ast_t* store = typeparam_narrowing_store(iftypes[0]);
  ASSERT_ID(TK_TYPEPARAMS, store);
  ASSERT_EQ(iftypes[0], typeparam_origin(ast_child(store)));

  // f's guard, then the two clauses of g's `or` guard.
  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(3u, guards.size());
  ast_t* f_narrowing = ast_child(typeparam_narrowing_store(guards[0]));
  ASSERT_ID(TK_TYPEPARAM, f_narrowing);
  ASSERT_EQ(guards[0], typeparam_origin(f_narrowing));

  // An `or` guard keeps its one narrowing on its first clause.
  ast_t* g_narrowing = ast_child(typeparam_narrowing_store(guards[1]));
  ASSERT_ID(TK_TYPEPARAM, g_narrowing);
  ASSERT_EQ(guards[1], typeparam_origin(g_narrowing));
  ASSERT_ID(TK_NONE, typeparam_narrowing_store(guards[2]));
}

// The single narrowing an iftype on one type parameter makes.
static ast_t* iftype_narrowing(ast_t* iftype)
{
  return ast_child(ast_childidx(iftype, 3));
}

static const char* nested_narrowing_src =
  "trait val Bar\n"
  "  fun bar(): U8\n"

  "trait val Qux\n"
  "  fun qux(): U8\n";

TEST_F(IftypeTest, NestedNarrowingParentIsOuterNarrowing)
{
  std::string src = std::string(nested_narrowing_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A): U8 =>\n"
    "    iftype A <: Bar then\n"
    "      iftype A <: Qux then a.qux() else a.bar() end\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* method = lookup_member("P", "f");
  ASSERT_ID(TK_FUN, method);
  ast_t* param = ast_child(ast_childidx(method, 2));
  ASSERT_ID(TK_TYPEPARAM, param);

  std::vector<ast_t*> iftypes;
  collect_nodes(method, TK_IFTYPE, iftypes);
  ASSERT_EQ(2u, iftypes.size());
  ast_t* outer = iftype_narrowing(iftypes[0]);
  ast_t* inner = iftype_narrowing(iftypes[1]);

  ASSERT_EQ(iftypes[0], typeparam_origin(outer));
  ASSERT_EQ(iftypes[1], typeparam_origin(inner));
  ASSERT_EQ(param, typeparam_parent(outer));
  ASSERT_EQ(outer, typeparam_parent(inner));
  ASSERT_EQ(param, typeparam_root(inner));
  ASSERT_EQ(NULL, typeparam_parent(param));
}

TEST_F(IftypeTest, NestedNarrowingParentInTraitDefaultCopy)
{
  std::string src = std::string(nested_narrowing_src) +
    "trait T[A: Any val]\n"
    "  fun f(a: A): U8 =>\n"
    "    iftype A <: Bar then\n"
    "      iftype A <: Qux then a.qux() else a.bar() end\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "primitive P[B: Any val] is T[B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* entity = lookup_type("P");
  ASSERT_ID(TK_PRIMITIVE, entity);
  ast_t* param = ast_child(ast_childidx(entity, 1));
  ASSERT_ID(TK_TYPEPARAM, param);

  ast_t* method = lookup_member("P", "f");
  ASSERT_ID(TK_FUN, method);

  std::vector<ast_t*> iftypes;
  collect_nodes(method, TK_IFTYPE, iftypes);
  ASSERT_EQ(2u, iftypes.size());
  ast_t* outer = iftype_narrowing(iftypes[0]);
  ast_t* inner = iftype_narrowing(iftypes[1]);

  ASSERT_EQ(param, typeparam_parent(outer));
  ASSERT_EQ(outer, typeparam_parent(inner));
  ASSERT_EQ(param, typeparam_root(inner));

  ASSERT_STREQ("B", ast_name(ast_child(outer)));
  ASSERT_STREQ("B", ast_name(ast_child(inner)));
}

TEST_F(IftypeTest, NestedNarrowingParentInLambda)
{
  std::string src = std::string(nested_narrowing_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A): {(): U8} val =>\n"
    "    {()(a): U8 =>\n"
    "      iftype A <: Bar then\n"
    "        iftype A <: Qux then a.qux() else a.bar() end\n"
    "      else\n"
    "        0\n"
    "      end\n"
    "    } val\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  // The lambda's class is the only anonymous type.
  std::vector<ast_t*> iftypes;
  ast_t* module = ast_child(ast_child(program));

  for(ast_t* entity = ast_child(module); entity != NULL;
    entity = ast_sibling(entity))
  {
    ast_t* id = ast_child(entity);
    if((ast_id(id) == TK_ID) && (ast_name(id)[0] == '$'))
      collect_nodes(entity, TK_IFTYPE, iftypes);
  }

  ASSERT_EQ(2u, iftypes.size());
  ast_t* outer = iftype_narrowing(iftypes[0]);
  ast_t* inner = iftype_narrowing(iftypes[1]);

  ast_t* lambda_class = ast_nearest(outer, TK_CLASS);
  ASSERT_NE((ast_t*)NULL, lambda_class);
  ast_t* lambda_param = ast_child(ast_childidx(lambda_class, 1));
  ASSERT_ID(TK_TYPEPARAM, lambda_param);

  ASSERT_EQ(lambda_param, typeparam_parent(outer));
  ASSERT_EQ(outer, typeparam_parent(inner));
}

TEST_F(IftypeTest, NarrowingInGuardedMethodParentIsGuardNarrowing)
{
  std::string src = std::string(nested_narrowing_src) +
    "primitive P[A: Any val]\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun f(a: A): U8 iftype A <: Bar =>\n"
    "    iftype A <: Qux then a.qux() else a.bar() end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* entity = lookup_type("P");
  ASSERT_ID(TK_PRIMITIVE, entity);
  ast_t* param = ast_child(ast_childidx(entity, 1));
  ASSERT_ID(TK_TYPEPARAM, param);

  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(1u, guards.size());
  ast_t* guard_narrowing = ast_child(ast_childidx(guards[0], 2));
  ASSERT_ID(TK_TYPEPARAM, guard_narrowing);

  std::vector<ast_t*> iftypes;
  collect_nodes(entity, TK_IFTYPE, iftypes);
  ASSERT_EQ(1u, iftypes.size());
  ast_t* inner = iftype_narrowing(iftypes[0]);

  ASSERT_EQ(guards[0], typeparam_origin(guard_narrowing));
  ASSERT_EQ(param, typeparam_parent(guard_narrowing));
  ASSERT_EQ(guard_narrowing, typeparam_parent(inner));
}

TEST_F(IftypeTest, NarrowingInGuardedMethodDefaultParentIsGuardNarrowing)
{
  // The guard holds wherever the guarded method's defaults are used, so an
  // iftype in a default narrows the guard's narrowing, and the then branch can
  // use A as a Bar.
  std::string src = std::string(nested_narrowing_src) +
    "class NeedBar[B: Bar val]\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "primitive P[A: Any val]\n"
    "  fun f(y: U8 = 0): U8 => y\n"
    "  fun f(y: U8 = iftype A <: Qux then NeedBar[A].v() else 0 end): U8\n"
    "    iftype A <: Bar\n"
    "  =>\n"
    "    y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* entity = lookup_type("P");
  ASSERT_ID(TK_PRIMITIVE, entity);

  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(1u, guards.size());
  ast_t* guard_narrowing = ast_child(ast_childidx(guards[0], 2));
  ASSERT_ID(TK_TYPEPARAM, guard_narrowing);

  std::vector<ast_t*> iftypes;
  collect_nodes(entity, TK_IFTYPE, iftypes);
  ASSERT_EQ(1u, iftypes.size());
  ASSERT_EQ(guard_narrowing, typeparam_parent(iftype_narrowing(iftypes[0])));
}

TEST_F(IftypeTest, GuardCapabilityConflictsWithIftypeInDefault)
{
  // Under the guard, A is a val, so the default never takes the branch.
  auto program = [](const char* right)
  {
    return std::string(
      "trait val Bar\n"
      "trait Qux\n"

      "class D[A: Any #read]\n"
      "  fun g(y: U8 = iftype A <: ") + right + " then 1 else 2 end): U8\n"
      "    iftype A <: Bar val\n"
      "  =>\n"
      "    y\n"
      "  fun g(y: U8 = 2): U8 => y\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  };

  TEST_COMPILE(program("Qux ref").c_str());

  // No type at all meets this one.
  TearDown();
  SetUp();
  TEST_ERROR(program("(Qux ref & Bar val)").c_str(),
    "type parameter constraint has no valid capability");
}

TEST_F(IftypeTest, GuardNarrowsLiteralsInDefaults)
{
  // An object literal or a lambda in a guarded method's default can use the
  // guard's narrowing, as a plain default such as NeedBar[A].v() can.
  const char* src =
    "trait val Bar\n"

    "interface val Sz\n"
    "  fun apply(): U8\n"

    "class NeedBar[B: Bar val]\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "class C[A: Any val]\n"
    "  fun f(x: U8 = NeedBar[A].v(),\n"
    "    y: Sz = object val is Sz fun apply(): U8 => NeedBar[A].v() end,\n"
    "    z: {(): U8} val = {(): U8 => NeedBar[A].v()}): U8\n"
    "    iftype A <: Bar\n"
    "  =>\n"
    "    x\n"
    "  fun f(x: U8 = 0, y: Sz = object val is Sz fun apply(): U8 => 0 end,\n"
    "    z: {(): U8} val = {(): U8 => 0}): U8\n"
    "  =>\n"
    "    x\n"

    "actor Act[A: Any val]\n"
    "  be b(x: {(): U8} val = {(): U8 => NeedBar[A].v()}) iftype A <: Bar =>\n"
    "    None\n"
    "  be b(x: {(): U8} val = {(): U8 => 0}) => None\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, GuardNarrowsDefaultInLiteralText)
{
  // In the object literal's text, A in g's default names g's guard narrowing,
  // not the enclosing iftype's narrowing, because the default is used only
  // where g's guard holds. A in g's parameter type names the type parameter, as
  // in the rest of the text. A specialization's parameter types must equal the
  // unguarded method's.
  const char* src =
    "trait val Bar\n"
    "trait val Qux\n"

    "class NeedBar[B: Bar val]\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "class C[A: Any val]\n"
    "  fun f(a: A): U8 =>\n"
    "    iftype A <: Qux then\n"
    "      let o = object\n"
    "        fun g(z: A, x: U8 = NeedBar[A].v()): U8 iftype A <: Bar => x\n"
    "        fun g(z: A, x: U8 = 0): U8 => 100\n"
    "      end\n"
    "      o.g(a)\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, MethodTypeParameterGuardNarrowsIftypeInDefault)
{
  // A guard on a method type parameter narrows an iftype in a default too.
  const char* src =
    "trait val Bar\n"
    "trait val Qux\n"

    "class NeedBar[B: Bar val]\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A,\n"
    "    y: U8 = iftype A <: Qux then NeedBar[A].v() else 0 end): U8\n"
    "    iftype A <: Bar\n"
    "  =>\n"
    "    y\n"
    "  fun f[A: Any val](a: A, y: U8 = 0): U8 => y\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NarrowingInGuardedTraitDefaultCopyParentIsGuardNarrowing)
{
  // The body's narrowing narrows the guard's, which is not an ancestor of the
  // body in the tree.
  std::string src = std::string(nested_narrowing_src) +
    "trait T[A: Any val]\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun f(a: A): U8 iftype A <: Bar =>\n"
    "    iftype A <: Qux then a.qux() else a.bar() end\n"

    "primitive P[B: Any val] is T[B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* entity = lookup_type("P");
  ASSERT_ID(TK_PRIMITIVE, entity);
  ast_t* param = ast_child(ast_childidx(entity, 1));
  ASSERT_ID(TK_TYPEPARAM, param);

  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(1u, guards.size());
  ast_t* guard_narrowing = ast_child(ast_childidx(guards[0], 2));

  std::vector<ast_t*> iftypes;
  collect_nodes(entity, TK_IFTYPE, iftypes);
  ASSERT_EQ(1u, iftypes.size());
  ast_t* inner = iftype_narrowing(iftypes[0]);

  ASSERT_STREQ("B", ast_name(ast_child(guard_narrowing)));
  ASSERT_STREQ("B", ast_name(ast_child(inner)));
  ASSERT_EQ(param, typeparam_parent(guard_narrowing));
  ASSERT_EQ(guard_narrowing, typeparam_parent(inner));
}

TEST_F(IftypeTest, NestedNarrowingOfMethodParamParentInTraitDefault)
{
  std::string src = std::string(nested_narrowing_src) +
    "trait T\n"
    "  fun f[X: Any val](x: X): U8 =>\n"
    "    iftype X <: Bar then\n"
    "      iftype X <: Qux then x.qux() else x.bar() end\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "primitive P is T\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* method = lookup_member("P", "f");
  ASSERT_ID(TK_FUN, method);
  ast_t* param = ast_child(ast_childidx(method, 2));
  ASSERT_ID(TK_TYPEPARAM, param);

  std::vector<ast_t*> iftypes;
  collect_nodes(method, TK_IFTYPE, iftypes);
  ASSERT_EQ(2u, iftypes.size());
  ast_t* outer = iftype_narrowing(iftypes[0]);
  ast_t* inner = iftype_narrowing(iftypes[1]);

  ASSERT_EQ(param, typeparam_parent(outer));
  ASSERT_EQ(outer, typeparam_parent(inner));
}

TEST_F(IftypeTest, AndGuardSecondClauseParentIsFirstClauseNarrowing)
{
  std::string src = std::string(nested_narrowing_src) +
    "primitive P[A: Any val]\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun f(a: A): U8 iftype A <: Bar and A <: Qux =>\n"
    "    a.bar() + a.qux()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* entity = lookup_type("P");
  ASSERT_ID(TK_PRIMITIVE, entity);
  ast_t* param = ast_child(ast_childidx(entity, 1));
  ASSERT_ID(TK_TYPEPARAM, param);

  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(2u, guards.size());
  ast_t* first = ast_child(ast_childidx(guards[0], 2));
  ast_t* second = ast_child(ast_childidx(guards[1], 2));
  ASSERT_ID(TK_TYPEPARAM, first);
  ASSERT_ID(TK_TYPEPARAM, second);

  ASSERT_EQ(param, typeparam_parent(first));
  ASSERT_EQ(first, typeparam_parent(second));
}

// U passes B for both of T's parameters, so its copy of f's default argument
// keeps one narrowing of B for the tuple condition. A trait keeps its
// unchecked copy of T's signature (including default arguments) after the
// traits pass, so that copy can be inspected.
void IftypeTest::check_merged_trait_copy(const char* nested_param)
{
  std::string src = std::string(nested_narrowing_src) +
    "trait T[A1: Any val, A2: Any val]\n"
    "  fun f(x: U8 =\n"
    "    iftype (A1, A2) <: (Bar, Bar) then\n"
    "      iftype " + nested_param + " <: Qux then 1 else 0 end\n"
    "    else\n"
    "      0\n"
    "    end): U8 => x\n"

    "trait U[B: Any val] is T[B, B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "traits"));

  ast_t* method = lookup_member("U", "f");
  ASSERT_ID(TK_FUN, method);

  std::vector<ast_t*> iftypes;
  collect_nodes(method, TK_IFTYPE, iftypes);
  ASSERT_EQ(2u, iftypes.size());
  ast_t* outer_store = ast_childidx(iftypes[0], 3);
  ASSERT_EQ(1u, ast_childcount(outer_store));
  ast_t* outer = ast_child(outer_store);
  ast_t* inner = iftype_narrowing(iftypes[1]);

  ASSERT_EQ(outer, typeparam_parent(inner));
}

TEST_F(IftypeTest, NestedNarrowingOfFirstMergedParamParentIsMergedNarrowing)
{
  DO(check_merged_trait_copy("A1"));
}

TEST_F(IftypeTest, NestedNarrowingOfSecondMergedParamParentIsMergedNarrowing)
{
  DO(check_merged_trait_copy("A2"));
}

TEST_F(IftypeTest, NestedNarrowingParentInTraitDefaultCopyWithSharedArg)
{
  // P passes B for both of T's parameters.
  std::string src = std::string(nested_narrowing_src) +
    "trait T[A1: Any val, A2: Any val]\n"
    "  fun f(a: A1, b: A2): U8 =>\n"
    "    iftype A1 <: Bar then\n"
    "      iftype A1 <: Qux then a.qux() else a.bar() end\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "primitive P[B: Any val] is T[B, B]\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "verify"));

  ast_t* entity = lookup_type("P");
  ast_t* param = ast_child(ast_childidx(entity, 1));
  ast_t* method = lookup_member("P", "f");
  ASSERT_ID(TK_FUN, method);

  std::vector<ast_t*> iftypes;
  collect_nodes(method, TK_IFTYPE, iftypes);
  ASSERT_EQ(2u, iftypes.size());
  ast_t* outer = iftype_narrowing(iftypes[0]);
  ast_t* inner = iftype_narrowing(iftypes[1]);

  ASSERT_STREQ("B", ast_name(ast_child(inner)));
  ASSERT_EQ(param, typeparam_parent(outer));
  ASSERT_EQ(outer, typeparam_parent(inner));
}

// The narrowing of `param_name` in an iftype's or guard clause's store.
static ast_t* narrowing_named(ast_t* owner, const char* param_name)
{
  ast_t* store = typeparam_narrowing_store(owner);

  for(ast_t* n = ast_child(store); n != NULL; n = ast_sibling(n))
  {
    if(strcmp(ast_name(ast_child(n)), param_name) == 0)
      return n;
  }

  return NULL;
}

TEST_F(IftypeTest, NarrowingParentIsTheOuterNarrowingOfItsOwnParam)
{
  std::string src = std::string(nested_narrowing_src) +
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 =>\n"
    "    iftype (A, B) <: (Bar, Bar) then\n"
    "      iftype B <: Qux then b.qux() else b.bar() end\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun g[A: Any val, B: Any val](a: A, b: B): U8 =>\n"
    "    iftype B <: Bar then\n"
    "      iftype A <: Qux then a.qux() else 1 end\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* f = lookup_member("P", "f");
  std::vector<ast_t*> f_iftypes;
  collect_nodes(f, TK_IFTYPE, f_iftypes);
  ASSERT_EQ(2u, f_iftypes.size());
  ast_t* outer_b = narrowing_named(f_iftypes[0], "B");
  ASSERT_NE((ast_t*)NULL, outer_b);
  ASSERT_EQ(outer_b, typeparam_parent(iftype_narrowing(f_iftypes[1])));

  // The outer iftype narrows only B, so A's narrowing narrows A itself.
  ast_t* g = lookup_member("P", "g");
  ast_t* a_param = ast_child(ast_childidx(g, 2));
  std::vector<ast_t*> g_iftypes;
  collect_nodes(g, TK_IFTYPE, g_iftypes);
  ASSERT_EQ(2u, g_iftypes.size());
  ASSERT_EQ(a_param, typeparam_parent(iftype_narrowing(g_iftypes[1])));
}

TEST_F(IftypeTest, NarrowingInElseOrElseifParentIsTheParam)
{
  std::string src = std::string(nested_narrowing_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A): U8 =>\n"
    "    iftype A <: Bar then\n"
    "      a.bar()\n"
    "    elseif A <: Qux then\n"
    "      a.qux()\n"
    "    else\n"
    "      iftype A <: Qux then a.qux() else 0 end\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* f = lookup_member("P", "f");
  ast_t* param = ast_child(ast_childidx(f, 2));
  std::vector<ast_t*> iftypes;
  collect_nodes(f, TK_IFTYPE, iftypes);
  ASSERT_EQ(3u, iftypes.size());

  for(size_t i = 0; i < iftypes.size(); i++)
    ASSERT_EQ(param, typeparam_parent(iftype_narrowing(iftypes[i])));
}

TEST_F(IftypeTest, NarrowingUnderOrGuardParentIsTheGuardNarrowing)
{
  std::string src = std::string(nested_narrowing_src) +
    "trait val Baz\n"
    "  fun baz(): U8\n"

    "primitive P[A: Any val]\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun f(a: A): U8 iftype A <: Bar or A <: Qux =>\n"
    "    iftype A <: Baz then a.baz() else 1 end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* entity = lookup_type("P");
  ast_t* param = ast_child(ast_childidx(entity, 1));
  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(2u, guards.size());
  ast_t* guard_narrowing = ast_child(typeparam_narrowing_store(guards[0]));
  ASSERT_ID(TK_TYPEPARAM, guard_narrowing);

  std::vector<ast_t*> iftypes;
  collect_nodes(entity, TK_IFTYPE, iftypes);
  ASSERT_EQ(1u, iftypes.size());

  ASSERT_EQ(param, typeparam_parent(guard_narrowing));
  ASSERT_EQ(guard_narrowing, typeparam_parent(iftype_narrowing(iftypes[0])));
}

TEST_F(IftypeTest, NarrowingUnderAndGuardParentIsTheLastClauseNarrowing)
{
  std::string src = std::string(nested_narrowing_src) +
    "trait val Baz\n"
    "  fun baz(): U8\n"

    "trait val Zed\n"
    "  fun zed(): U8\n"

    "primitive P[A: Any val]\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun f(a: A): U8 iftype A <: Bar and A <: Qux and A <: Baz =>\n"
    "    iftype A <: Zed then a.zed() else a.baz() end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src.c_str(), "expr"));

  ast_t* entity = lookup_type("P");
  std::vector<ast_t*> guards;
  collect_nodes(entity, TK_IFTYPEGUARD, guards);
  ASSERT_EQ(3u, guards.size());
  ast_t* second = ast_child(typeparam_narrowing_store(guards[1]));
  ast_t* third = ast_child(typeparam_narrowing_store(guards[2]));

  std::vector<ast_t*> iftypes;
  collect_nodes(entity, TK_IFTYPE, iftypes);
  ASSERT_EQ(1u, iftypes.size());

  ASSERT_EQ(second, typeparam_parent(third));
  ASSERT_EQ(third, typeparam_parent(iftype_narrowing(iftypes[0])));
}

static const char* bar_baz_src =
  "trait val Bar\n"
  "  fun bar(): None\n"

  "class val Baz is Bar\n"
  "  new val create() => None\n"
  "  fun bar(): None => None\n";

static const char* bar_baz_main_src =
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    P.f[Baz](Baz)\n";

TEST_F(IftypeTest, PlainParamCantGoIntoTheIftypeResult)
{
  // The iftype's type is Bar (a Baz is a Bar), so `w` can't take a plain A.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    var w = iftype A <: Bar then a else Baz end\n"
    "    w = a\n"
    "    w.bar()\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, IftypeResultHasTheConditionType)
{
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    let w: (Bar | Baz) = iftype A <: Bar then a else Baz end\n"
    "    let v = iftype A <: Bar then a else return end\n"
    "    var u = iftype A <: Bar then a else return end\n"
    "    u = Baz\n"
    "    w.bar()\n"
    "    v.bar()\n"
    "    u.bar()\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, ConcreteValueOutsideBranchFitsTheConditionType)
{
  // `w` is a (U8 | Baz), so storing a U8 in it doesn't store it as an A.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    var w = iftype A <: U8 then a else Baz end\n"
    "    w = U8(200)\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, PlainParamCantGoIntoABreakValueFromABranch)
{
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    var w = while true do\n"
    "      iftype A <: Bar then break a else break Baz end\n"
    "    else\n"
    "      Baz\n"
    "    end\n"
    "    w = a\n"
    "    w.bar()\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, InnerIftypeResultKeepsTheOuterNarrowing)
{
  // Inside the outer branch, `a` is still the outer narrowing, a Bar.
  std::string src = std::string(bar_baz_src) +
    "trait val Qux\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar then\n"
    "      let w = iftype A <: Qux then Baz else a end\n"
    "      w.bar()\n"
    "    end\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, IftypeValueFitsADeclaredTypeThroughEachBranch)
{
  // Most of these iftypes have the type (U8 | A), which isn't an A, but each
  // branch's value is an A where that branch runs: `a` is the narrowed A,
  // and `b` is an A.
  const char* src =
    "primitive P\n"
    "  fun take[A: (U8 | U16)](a: A): A => a\n"
    "  fun f[A: (U8 | U16)](a: A, b: A, c: Bool): A =>\n"
    "    let x: A = (iftype A <: U8 then a else b end)\n"
    "    let y: A = take[A](iftype A <: U8 then a else b end)\n"
    "    take[A](x)\n"
    "    take[A](y)\n"
    "    if c then\n"
    "      return (iftype A <: U8 then a else b end)\n"
    "    end\n"
    "    if not c then\n"
    "      return iftype A <: U8 then a else b end\n"
    "    end\n"
    "    iftype A <: U8 then a elseif A <: U16 then a else b end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8](3, 4, true)\n"
    "    P.f[U16](3, 4, false)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LiteralOutsideTheBranchHasTheThenBranchType)
{
  // Outside the then branch, the then branch's value `a` has the condition's
  // type U8, so the literal in the else branch unifies with U8, as it would
  // in an `if`.
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A): U8 =>\n"
    "    let y = iftype A <: U8 then a else 7 end\n"
    "    y.mul(2)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U16](3)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LiteralOutsideTheBranchIsNotAnA)
{
  // The else branch's literal is a U8, which isn't an A, so the iftype
  // doesn't fit A even branch by branch.
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A): A =>\n"
    "    iftype A <: U8 then a else 7 end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U16](3)\n";

  TEST_ERROR(src, "function body isn't the result type");
}

static const char* inc_src =
  "interface Show\n"
  "  fun show(): None\n"

  "class val Inc[B: (U8 | None)]\n"
  "  new val create(b: B) => None\n";

static const char* inc_main_src =
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    P.make[U8](4)\n"
  "    P.make[U16](4)\n";

TEST_F(IftypeTest, UsedResultWhoseClassProvidesNothingIsRejected)
{
  // Outside the branch, Inc[B] breaks Inc's constraint, and Inc provides
  // nothing to write it as.
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Any val =>\n"
    "    let w = iftype B <: U8 then Inc[B](b) else None end\n"
    "    w\n" +
    inc_main_src;

  TEST_ERROR(src.c_str(),
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

// A type argument can also need the condition if that is about another type
// parameter.
TEST_F(IftypeTest, UsedResultThatNeedsAConnectedConditionIsRejected)
{
  struct { const char* method; bool valid; } cases[] =
  {
    // Outside of the iftype, A can be a String.
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then Need[A] else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then Alias[A] else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then (Need[A], U8(1)) else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then Box[Need[A]] else None end\n"
      "    w", false},

    {"f[A: Any val, B: Box[A], D: Need[U8] #read](): Any tag ? =>\n"
      "    let w = iftype B <: Box[U8] then mk[A, D]()? else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](x: U8): Any val =>\n"
      "    let w = iftype B <: Box[U8] then\n"
      "      if x == 0 then iftype A <: U8 then Need[A] else None end else\n"
      "      None end else None end\n"
      "    w", false},

    // The type is an alias.
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then let q: Alias[A] = Need[A]; q else\n"
      "      None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then\n"
      "      let q: (OrNone[A] | U16) = None; q else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then\n"
      "      let q: Alias[A] = Need[A]; (q, U8(1)) else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then Box[OrNone[A]] else None end\n"
      "    w", false},
    {"f[A: Any val, B: Box[A]](): Any val =>\n"
      "    let w = iftype B <: Box[U8] then let q: Nothing[A] = None; q else\n"
      "      None end\n"
      "    w", true},

    // The value can be written as what its class provides, or isn't used.
    {"f[A: Any val, B: Box[A], D: Need[U8] #read]() ? =>\n"
      "    iftype B <: Box[U8] then mk[A, D]()? else None end\n"
      "    None", true},
    {"f[A: Any val, B: Box[A]](): T val =>\n"
      "    let w = iftype B <: Box[U8] then Provides[A] else Other end\n"
      "    w", true},
    {"f[A: Any val, B: Box[A]]() =>\n"
      "    iftype B <: Box[U8] then Need[A] else None end\n"
      "    None", true},

    // The declared type is valid outside, also for a part of the value.
    {"f[A: Any val, B: Box[A]](): (Need[U8] | None) =>\n"
      "    iftype B <: Box[U8] then Need[A] else None end", true},
    {"f[A: Any val, B: Box[A]]() =>\n"
      "    let x: ((Need[U8] | None), U8) =\n"
      "      iftype B <: Box[U8] then (Need[A], U8(1)) else (None, U8(2)) end",
      true},
    {"f[A: Any val, B: Box[A]](): (Need[U8] | None) =>\n"
      "    iftype B <: Box[U8] then let q: (Need[A] | None) = Need[A]; q else\n"
      "      None end", true},
    {"f[A: Any val, B: Box[A]](): (Need[U8] | None) =>\n"
      "    iftype B <: Box[U8] then\n"
      "      if true then Need[A] else None end else None end", true},
    {"f[A: Any val, B: Box[A]](): (Box[U16] | None) =>\n"
      "    iftype B <: Box[U8] then let q: (Need[A] | None) = Need[A]; q else\n"
      "      None end", false},

    // A is a U8 in the whole method, so the condition doesn't matter.
    {"f[A: Any val, B: (Box[A] & Box[U8])](): Any val =>\n"
      "    let w = iftype A <: (U8 | U16) then Need[A] else None end\n"
      "    w", true},
    {"f[A: Any val, B: (Box[A] & Box[U8]), K](): Any val =>\n"
      "    let w = iftype K <: U8 then Need[A] else None end\n"
      "    w", true}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class val Box[X]\n"
      "class val Need[N: U8]\n"
      "type Alias[N: U8] is Need[N]\n"
      "type OrNone[N: U8] is (Need[N] | None)\n"
      "type Nothing[N: U8] is None\n"
      "trait T\n"
      "class val Provides[N: U8] is T\n"
      "primitive Other is T\n"
      "primitive P\n"
      "  fun mk[N: U8, D: Need[U8] #read](): D->Need[N] ? => error\n"
      "  fun ") + c.method + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.valid)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(),
        "this value is used outside the iftype, but its type is valid only "
        "where the iftype's condition holds");
    }
  }
}

TEST_F(IftypeTest, UnusedResultWhoseClassBreaksItsConstraintIsAccepted)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B) =>\n"
    "    iftype B <: U8 then Inc[B](b) else None end\n"
    "    None\n" +
    inc_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, UsedResultWithAConstraintBreakingTypeArgumentIsRejected)
{
  // A type argument is part of the runtime type, so Array[Inc[B]] can't be
  // written as anything else, even though Inc provides Show.
  std::string src =
    "interface Show\n"
    "  fun show(): None\n"

    "class val Inc[B: (U8 | None)] is Show\n"
    "  new val create(b: B) => None\n"
    "  fun show(): None => None\n"

    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Any val =>\n"
    "    let w =\n"
    "      iftype B <: U8 then\n"
    "        recover val Array[Inc[B]] end\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    w\n" +
    std::string(inc_main_src);

  TEST_ERROR(src.c_str(),
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(IftypeTest, ConditionTypeBreakingAConstraintFallsBackToTheParam)
{
  // For A, the condition's type is Foo[B], which breaks Foo's constraint
  // outside the branch, so A's value is written as A: `w` is an (A | None)
  // and can take a plain A.
  const char* src =
    "trait val Foo[Y: (U8 | None)]\n"

    "class val C is Foo[U8]\n"
    "  new val create() => None\n"

    "primitive P\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B) =>\n"
    "    var w = iftype (A, B) <: (Foo[B], U8) then a else None end\n"
    "    w = a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C, U8](C, 1)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LiteralClassKeepsTheParameterConstraint)
{
  // The lambda's class is outside the iftype, where G.g[A] breaks G.g's
  // constraint.
  std::string src = std::string(bar_baz_src) +
    "primitive G\n"
    "  fun g[X: Bar val](x: X) => None\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar then\n"
    "      let l = {(x: A) => G.g[A](x)}\n"
    "      l(a)\n"
    "    end\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "type argument is outside its constraint");
}

static const char* fit_main_src =
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    P.f[U8](3, 4)\n"
  "    P.f[U16](3, 4)\n";

TEST_F(IftypeTest, IftypeAssignedToADeclaredTypeWithAnElseThatDoesntFit)
{
  // The else branch's U16 isn't an A, so the error names that branch.
  std::string src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) =>\n"
    "    let x: A = iftype A <: U8 then a else U16(1) end\n" +
    std::string(fit_main_src);

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "this branch's value has type U16 val",
    "is not a subtype of A val", NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src.c_str(), "ir", errs, frames));
}

TEST_F(IftypeTest, IftypeAssignedToAFieldWithAThenThatDoesntFit)
{
  std::string src =
    "class H[A: (U8 | U16)]\n"
    "  var x: A\n"
    "  new create(a: A) => x = a\n"
    "  fun ref set(a: A, b: A) =>\n"
    "    x = iftype A <: U8 then U16(1) else b end\n"

    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) => H[A](a).set(a, b)\n" +
    std::string(fit_main_src);

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, IftypeAssignedToAVarWithAnElseThatDoesntFit)
{
  std::string src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) =>\n"
    "    var x: A = b\n"
    "    x = iftype A <: U8 then a else U8(1) end\n" +
    std::string(fit_main_src);

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, IftypeWithANestedIftypeInItsElseThatDoesntFit)
{
  // The check goes into an iftype at the end of a branch, so the inner else
  // branch's U8 is checked too.
  std::string src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) =>\n"
    "    let x: A =\n"
    "      iftype A <: U8 then\n"
    "        a\n"
    "      else\n"
    "        iftype A <: U16 then a else U8(1) end\n"
    "      end\n" +
    std::string(fit_main_src);

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {"this branch's value has type U8 val", "", NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src.c_str(), "ir", errs, frames));
}

TEST_F(IftypeTest, IftypeWithANestedIftypeInItsElseThatFits)
{
  std::string src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) =>\n"
    "    let x: A =\n"
    "      iftype A <: U8 then\n"
    "        a\n"
    "      else\n"
    "        iftype A <: U16 then a else b end\n"
    "      end\n" +
    std::string(fit_main_src);

  TEST_COMPILE(src.c_str());
}

static const char* show_src =
  "interface Show\n"
  "  fun show(): None\n"

  "class val Other is Show\n"
  "  new val create() => None\n"
  "  fun show(): None => None\n";

static const char* show_main_src =
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    P.make[U8](4)\n"
  "    P.make[U16](4)\n";

TEST_F(IftypeTest, ProvidedTypesThatBreakAConstraintAreLeftOut)
{
  // Outside the branch, Inc[B] is written as what Inc provides: Show holds,
  // and Sized[B] breaks Sized's constraint and provides nothing, so it is
  // left out.
  std::string src = std::string(show_src) +
    "trait val Sized[X: (U8 | None)]\n"

    "class val Inc[B: (U8 | None)] is (Show & Sized[B])\n"
    "  new val create(b: B) => None\n"
    "  fun show(): None => None\n"

    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Show val =>\n"
    "    let w = iftype B <: U8 then Inc[B](b) else Other end\n"
    "    w\n" +
    show_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, ProvidedTypeThatBreaksAConstraintIsWrittenAsWhatItProvides)
{
  // Inc provides Shown[B], which breaks Shown's constraint outside the branch
  // and provides Show in turn.
  std::string src = std::string(show_src) +
    "trait val Shown[X: (U8 | None)] is Show\n"

    "class val Inc[B: (U8 | None)] is Shown[B]\n"
    "  new val create(b: B) => None\n"
    "  fun show(): None => None\n"

    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Show val =>\n"
    "    let w = iftype B <: U8 then Inc[B](b) else Other end\n"
    "    w\n" +
    show_main_src;

  TEST_COMPILE(src.c_str());
}

static const char* struct_with_trait_src =
  "trait Show\n"
  "  fun show(): None => None\n"

  "struct Inc[B: (U8 | None)] is Show\n"
  "  var x: U32 = 5\n"
  "  new create() => None\n"

  "primitive Other is Show\n"

  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    try P.make[U8]()? end\n"
  "    try P.make[U16]()? end\n";

TEST_F(IftypeTest, UsedStructThatBreaksItsConstraintIsRejected)
{
  // Inc provides Show, but a struct isn't a subtype of a trait. So Inc[B] has
  // no type outside the branch, not even as an element of a tuple.
  const char* bodies[] =
  {
    "    let w = iftype B <: U8 then P.inc[B]() else Other end\n"
    "    w.show()\n",

    "    P.take(iftype B <: U8 then P.inc[B]() else error end)\n",

    "    let w = iftype B <: U8 then (P.inc[B](), U8(1)) else error end\n"
    "    w._1.show()\n"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string(struct_with_trait_src) +
      "primitive P\n"
      "  fun inc[B: (U8 | None)](): Inc[B] => Inc[B]\n"
      "  fun take(s: Show) => s.show()\n"
      "  fun make[B: (U8 | U16)]() ? =>\n"
      "    if false then error end\n" + body;

    TEST_ERROR(src.c_str(),
      "this value is used outside the iftype, but its type is valid only "
      "where the iftype's condition holds");
  }
}

TEST_F(IftypeTest, ClassOrStructThatBreaksItsConstraintFitsADeclaredType)
{
  // Inc[B] has no type outside the branch, but it's an Inc[U8] in it.
  const char* uses[] =
  {
    "  fun make[B: (U8 | U16)]() =>\n"
    "    let w: Inc[U8] = iftype B <: U8 then P.inc[B]() else Inc[U8] end\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    var w: Inc[U8] = Inc[U8]\n"
    "    w = (iftype B <: U8 then P.inc[B]() else Inc[U8] end)\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    P.take(iftype B <: U8 then P.inc[B]() else Inc[U8] end)\n",

    "  fun make[B: (U8 | U16)](): Inc[U8] =>\n"
    "    iftype B <: U8 then P.inc[B]() else Inc[U8] end\n",

    "  fun make[B: (U8 | U16)](): Inc[U8] =>\n"
    "    if true then\n"
    "      return iftype B <: U8 then P.inc[B]() else Inc[U8] end\n"
    "    end\n"
    "    Inc[U8]\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    let w: (Inc[U8], U8) =\n"
    "      iftype B <: U8 then (P.inc[B](), 1) else (Inc[U8], 2) end\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    let w: (Inc[U8], U8) =\n"
    "      iftype B <: U8 then (P.inc[B](), U8(1)) else (Inc[U8], 2) end\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    let w: Inc[U8] =\n"
    "      iftype B <: (U8 | U16) then\n"
    "        iftype B <: U8 then P.inc[B]() else Inc[U8] end\n"
    "      else\n"
    "        Inc[U8]\n"
    "      end\n",

    // An else literal that only the then branch gives a type.
    "  fun make[B: (U8 | U16)]() =>\n"
    "    let w: (Inc[U8], (U8 | U16)) =\n"
    "      iftype B <: U8 then (P.inc[B](), U8(1)) else (Inc[U8], 2) end\n",

    // A then branch with a literal in one of its own branches.
    "  fun make[B: (U8 | U16)](c: Bool = true) =>\n"
    "    let w: ((Inc[U8], U8) | U8) =\n"
    "      iftype B <: U8 then\n"
    "        if c then (P.inc[B](), U8(1)) else 3 end\n"
    "      else\n"
    "        (Inc[U8], U8(2))\n"
    "      end\n",

    // Only a part of the target has a declared type.
    "  fun make[B: (U8 | U16)]() =>\n"
    "    (let w: Inc[U8], _) =\n"
    "      iftype B <: U8 then (P.inc[B](), U8(1)) else (Inc[U8], U8(2)) end\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    (let w: Inc[U8], let n) =\n"
    "      iftype B <: U8 then (P.inc[B](), U8(1)) else (Inc[U8], U8(2)) end\n",

    // The value's type is an alias of a tuple.
    "  fun pair[B: (U8 | None)](): Pair[B] => (Inc[B], 1)\n"
    "  fun make[B: (U8 | U16)]() =>\n"
    "    (let w: Inc[U8], _) =\n"
    "      iftype B <: U8 then P.pair[B]() else (Inc[U8], U8(2)) end\n",

    "  fun pair[B: (U8 | None)](): Pair[B] => (Inc[B], 1)\n"
    "  fun make[B: (U8 | U16)]() =>\n"
    "    (let w: Inc[U8], let n) =\n"
    "      iftype B <: U8 then P.pair[B]() else (Inc[U8], U8(2)) end\n"
    "    let m: U8 = n\n",

    "  fun make[B: (U8 | U16)]() =>\n"
    "    {()(w: Inc[U8] = iftype B <: U8 then P.inc[B]() else Inc[U8] end) =>\n"
    "      None } ref\n"
  };

  const char* kinds[][2] =
    {{"class", ""}, {"struct", ""}, {"struct", " is Show"}};

  for(auto& kind : kinds)
  {
    for(const char* use : uses)
    {
      SCOPED_TRACE(kind[0]);
      SCOPED_TRACE(kind[1]);
      SCOPED_TRACE(use);

      std::string src = std::string("trait Show\n") + kind[0] +
        " Inc[B: (U8 | None)]" + kind[1] + "\n"
        "  new create() => None\n"

        "type Pair[B: (U8 | None)] is (Inc[B], U8)\n"

        "primitive P\n"
        "  fun inc[B: (U8 | None)](): Inc[B] => Inc[B]\n"
        "  fun take(i: Inc[U8]) => None\n" +
        use +

        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.make[U8]()\n"
        "    P.make[U16]()\n";

      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, BreakInABranchDoesNotTakeTheTypeDeclaredForTheIftype)
{
  // The Inc[B] goes to the loop, and not to `z`.
  const char* src =
    "class Inc[B: (U8 | None)]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) => P.make[U16]()\n"

    "primitive P\n"
    "  fun inc[B: (U8 | None)](): Inc[B] => Inc[B]\n"
    "  fun make[B: (U8 | U16)]() =>\n"
    "    let w =\n"
    "      while true do\n"
    "        let z: Inc[U8] =\n"
    "          iftype B <: U8 then break P.inc[B]() else Inc[U8] end\n"
    "        break z\n"
    "      else\n"
    "        Inc[U8]\n"
    "      end";

  TEST_ERROR(src,
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(IftypeTest, ElseThatDoesNotFitTheDeclaredTypeIsReported)
{
  // The then branches fit, so only the else branches are at fault.
  const char* bodies[] =
  {
    "    let w: Inc[U8] = iftype B <: U8 then P.inc[B]() else None end\n",

    "    let w: (Inc[U8], Inc[U8]) =\n"
    "      iftype B <: U8 then\n"
    "        iftype C <: U8 then\n"
    "          (P.inc[B](), P.inc[C]())\n"
    "        else\n"
    "          (P.inc[B](), Inc[U8])\n"
    "        end\n"
    "      else\n"
    "        (Inc[U8], None)\n"
    "      end\n"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class Inc[B: (U8 | None)]\n"
      "  new create() => None\n"

      "actor Main\n"
      "  new create(env: Env) => P.make[U16, U8]()\n"

      "primitive P\n"
      "  fun inc[B: (U8 | None)](): Inc[B] => Inc[B]\n"
      "  fun make[B: (U8 | U16), C: (U8 | U16)]() =>\n") + body;

    TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
  }
}

TEST_F(IftypeTest, ClassThatBreaksItsConstraintAndDoesNotFitADeclaredType)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): (U8 | None) =>\n"
    "    iftype B <: U8 then Inc[B](b) else None end\n" +
    inc_main_src;

  TEST_ERROR(src.c_str(),
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(IftypeTest, StructThatBreaksItsConstraintIsAcceptedInTheBranch)
{
  // Nothing uses the struct outside the branch.
  std::string src = std::string(struct_with_trait_src) +
    "primitive P\n"
    "  fun inc[B: (U8 | None)](): Inc[B] => Inc[B]\n"
    "  fun make[B: (U8 | U16)]() ? =>\n"
    "    iftype B <: U8 then P.inc[B]() else Other end\n"
    "    let x = iftype B <: U8 then P.inc[B]().x else error end\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, UsedBreakValueWhoseClassBreaksItsConstraintIsRejected)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Any val =>\n"
    "    while true do\n"
    "      iftype B <: U8 then break Inc[B](b) else break None end\n"
    "    else\n"
    "      None\n"
    "    end\n" +
    inc_main_src;

  TEST_ERROR(src.c_str(),
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(IftypeTest, UnusedBreakValueWhoseClassBreaksItsConstraintIsAccepted)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B) =>\n"
    "    while true do\n"
    "      iftype B <: U8 then break Inc[B](b) else break None end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    None\n" +
    inc_main_src;

  TEST_COMPILE(src.c_str());
}

// The condition would make a value read through `iso^->A` a `B tag` outside the
// branch. ponyc doesn't use that, because B can be a bare type, and a bare type
// can only be a `val`. So the value stays an `iso^->A`, and a `val->A` can hold
// it.
TEST_F(IftypeTest, ViewpointWhoseSupertypeCantHaveTheCapability)
{
  static const struct
  {
    const char* method;
    const char* error;
  } cases[] =
  {
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r =\n"
      "      iftype A! <: (B | None) then (consume h).item else None end\n"
      "    let s: (val->A | None) = consume r", NULL},
    // The constraint of A is a type that can be written without the B.
    {"fun f[A: Any #any, B](h: Hold[A] iso) =>\n"
      "    let r =\n"
      "      iftype A! <: (B | None) then (consume h).item else None end\n"
      "    let a = [consume r]\n"
      "    let s: Array[Any tag] = a", NULL},
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r = iftype A! <: (B | None) then\n"
      "        ((consume h).item, U8(1))\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: ((val->A, U8) | None) = consume r", NULL},
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r = iftype A! <: (B | None) then\n"
      "        iftype B <: C box then (consume h).item else None end\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: (val->A | None) = consume r", NULL},

    // The value is one member of a union.
    {"fun f[A, B](c: Bool, h: Hold[A] iso, b: B) =>\n"
      "    let r = iftype A! <: (B | None) then\n"
      "        if c then (consume h).item else consume b end\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: (val->A | B | None) = consume r", NULL},

    // U can be a `tag` outside, and nothing can be read through that.
    {"fun f[A, B, U: Hold[A] #any](u: U) =>\n"
      "    let r = iftype (A!, U) <: ((B | None), Hold[A] iso) then\n"
      "        (consume u).item\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: (val->A | None) = consume r", NULL},

    // The value is in a local variable first.
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r = iftype A! <: (B | None) then\n"
      "        let y = (consume h).item\n"
      "        consume y\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: (val->A | None) = consume r", NULL},
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r = iftype A! <: (B | None) then\n"
      "        let y = (consume h).item\n"
      "        y\n"
      "      else\n"
      "        None\n"
      "      end", NULL},
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r = iftype A! <: (B | None) then\n"
      "        let y = (consume h).item\n"
      "        y\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: (val->A | None) = consume r",
      "right side must be a subtype of left side"},

    // The condition narrows two type parameters.
    {"fun f[A, B, D](h: Hold[A] iso, g: Hold[D] iso, c: Bool) =>\n"
      "    let r = iftype (A!, D!) <: ((B | None), (B | None)) then\n"
      "        if c then (consume h).item else (consume g).item end\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    let s: (val->A | val->D | None) = consume r", NULL},

    // The value isn't a B outside.
    {"fun f[A, B](h: Hold[A] iso) =>\n"
      "    let r =\n"
      "      iftype A! <: (B | None) then (consume h).item else None end\n"
      "    let s: (B | None) = consume r",
      "right side must be a subtype of left side"},

    // The supertype isn't used here either. But it's still an error if ponyc
    // can't tell whether any type can be a U. The first U is one it can decide.
    {"fun f[A, B, U: Grow[U8] ref](h: Hold[U->A] iso) =>\n"
      "    let r =\n"
      "      iftype A! <: (B | None) then (consume h).item else None end",
      NULL},
    {"fun f[A, B, U: (Grow[U8] ref & Loop ref)](h: Hold[U->A] iso) =>\n"
      "    let r =\n"
      "      iftype A! <: (B | None) then (consume h).item else None end",
      "ponyc can't tell if the constraints of the type parameters in"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class C\n"
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "class Hold[A]\n"
      "  var item: A\n"
      "  new create(a: A) => item = consume a\n"
      "primitive P\n"
      "  " + std::string(c.method);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// Nothing can meet the constraints and conditions here, so there is no value,
// and no supertype for it. Outside the branch, it has the type that it has
// without the iftype, and not one with a `C`, which has an `m`.
TEST_F(IftypeTest, ViewpointThatHasNoValue)
{
  static const struct
  {
    const char* typeparams;
    const char* field;
    const char* value;
    const char* error;
  } cases[] =
  {
    // A `Hold[A]` is never a `Boxed`.
    {"A: Any #any, U: (Hold[A] iso & Boxed iso)", "U",
      "iftype A <: C #read then (consume h).item else C end",
      "couldn't find 'm' in 'Any'"},
    {"A: Any #any, U: (Hold[A] iso & Boxed iso)", "U",
      "iftype A <: C #read then\n"
      "        let y = (consume h).item\n"
      "        y\n"
      "      else\n"
      "        C\n"
      "      end", "couldn't find 'm' in 'Any'"},

    // The view is fine by itself, but not in the outer iftype.
    {"U: String val, A: Any #any", "Hold[U->A] iso",
      "iftype U <: U8 val then\n"
      "        iftype A! <: C box then (consume h).item else C end\n"
      "      else\n"
      "        C\n"
      "      end", "couldn't find 'm' in 'Any'"},

    // ponyc can't tell if anything can be a U.
    {"U: (Grow[U8] ref & Loop ref), A: Any #any", "Hold[U->A] iso",
      "iftype A! <: C box then (consume h).item else C end",
      "ponyc can't tell if any type argument for 'A' can meet the constraints"},
    {"U: Grow[U8] ref, A: Any #any", "Hold[U->A] iso",
      "iftype A! <: C box then (consume h).item else C end", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Hold[A]\n"
      "  var item: A\n"
      "  new create(a: A) => item = consume a\n"
      "class Boxed\n"
      "class Grow[X]\n"
      "  fun f(): Grow[Array[X]] => Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "class C\n"
      "  fun tag m() => None\n"
      "primitive P\n"
      "  fun f[" + std::string(c.typeparams) + "](h: " + c.field + ") =>\n"
      "    let r =\n"
      "      " + c.value + "\n"
      "    r.m()";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else if(strstr(c.error, "find") != NULL) {
      const char* errs[] = {c.error, "couldn't find m in", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

// The value can still leave the branch if it has no value.
TEST_F(IftypeTest, ViewpointThatHasNoValueLeavesTheBranch)
{
  const char* src =
    "class Holder[X]\n"
    "  let f: X\n"
    "  new ref create(x: X) => f = consume x\n"
    "class Boxed\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "primitive P\n"
    "  fun f[A: Any #any, U: (Holder[A] iso & Boxed iso)](u: U) =>\n"
    "    let r =\n"
    "      iftype A <: Foo #read then\n"
    "        let y = (consume u).f\n"
    "        y\n"
    "      else\n"
    "        None\n"
    "      end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(IftypeTest, BreakValueLeavesEachEnclosingIftype)
{
  // The array's type argument is the inner narrowing, which is written as
  // its parent, the outer narrowing, and then as the outer one's parent, A.
  std::string src = std::string(bar_baz_src) +
    "trait val Qux\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    let w = while true do\n"
    "      iftype A <: Bar then\n"
    "        iftype A <: Qux then break recover val [a] end end\n"
    "      end\n"
    "      break recover val Array[A] end\n"
    "    else\n"
    "      recover val Array[A] end\n"
    "    end\n"
    "    let v: Array[A] val = w\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, TypeTestInALiteralKeepsNamingTheParameter)
{
  // In the lambda's class, the type a value is matched against is still A,
  // so the matched value isn't a subtype of Bar.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar then\n"
    "      let l = {(y: Any val) =>\n"
    "        match y\n"
    "        | let z: A => z.bar()\n"
    "        end\n"
    "      }\n"
    "      l(a)\n"
    "    end\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "couldn't find 'bar' in 'Any'");
}

TEST_F(IftypeTest, LiteralTextVariantsThatNeedNoNarrowingAreAccepted)
{
  // A nested literal names A, the literal's own text narrows A again, and an
  // A in a type argument stays A.
  std::string src = std::string(bar_baz_src) +
    "trait val Qux\n"
    "  fun qux() => None\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar then\n"
    "      let l = {(x: A) =>\n"
    "        let m = {(y: A): A => y}\n"
    "        m(x)\n"
    "        iftype A <: Qux then x.qux() end\n"
    "      }\n"
    "      l(a)\n"
    "      let n = {(xs: Array[A] val) => None}\n"
    "      n(recover val [a] end)\n"
    "    end\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

// The declarations and the method for a literal in the then branch of an iftype
// that narrows A to HasV. `body` is the branch.
static const char* literal_decls =
  "interface val HasV\n"
  "  fun v(): U32\n"
  "class val C\n"
  "  new val create() => None\n"
  "  fun v(): U32 => 9\n"
  "interface val Holder[X: Any val]\n"
  "  fun get(): X\n"
  "class Box1[X: Any val]\n"
  "  let x: X\n"
  "  new create(x': X) => x = x'\n"
  "class NeedsV[X: HasV]\n"
  "  new create() => None\n"
  "type Pair[X: Any val] is (X, U8)\n"
  "primitive Id\n"
  "  fun apply[X: Any val](x: X): X => x\n";

static std::string literal_method(const char* body)
{
  return std::string(
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: HasV then\n"
    "      ") + body + "\n"
    "    end\n";
}

static std::string literal_in_iftype(const char* body)
{
  return std::string(literal_decls) + "primitive P\n" + literal_method(body) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C](C)\n"
    "    P.f[U8](1)\n";
}

// A literal's class is defined outside the iftype, so a type parameter in its
// text is the parameter, and the literal fits a type written with it.
TEST_F(IftypeTest, TypeParameterInLiteralTextIsTheTypeParameter)
{
  const char* bodies[] =
  {
    "let l: {(A): U32} val = {(x: A): U32 => 7} val",
    "let l: {(A): A} val = {(x: A): A => x} val",
    "let l: {(A): A} val = {(x) => x} val",
    "let l: @{(A): A} = @{(x: A): A => x}",
    "let l = {(x: A): Array[A] => [x; x]}",
    "let l = {(p: Pair[A]): A => p._1}",
    "let l = {(x: A): Box1[A] => Box1[A](x)}",
    "let l = {(xs: Array[A] ref, x: A) => xs.push(x)}",
    "let l = {(x: A): A => let m = {(y: A): A => y}; m(x)}",
    "let l = {(x: A): U32 => iftype A <: HasV then x.v() else 0 end}",
    "let l = {(x: Any val): (A | None) => match x | let y: A => y end}",
    "let l = {(x: Any val): (A | None) => try x as A end}",
    "let o: Holder[A] = object val is Holder[A] let _v: A = a\n"
    "        fun get(): A => _v\n"
    "      end",
    "let o = object val fun g(x: A): A => let l = Id~apply[A](x); l() end",
    // A field's value is checked where the literal is written.
    "let l = {()(b: A = a, c: U32 = b.v()): U32 => c}",
    "let o = object\n"
    "        let b: A = a\n"
    "        let c: U32 = b.v()\n"
    "      end",
    // An inferred or implicit capture leaves the branch with the condition's
    // type.
    "let l = {()(b = a): U32 => b.v()}",
    "let l = {(): U32 => a.v()}",
    "let l = {(): HasV => a}",
    "let l = {()(_: A = a, b: A = a): A => b}",
    // An actor's field initialiser is text of its class.
    "let o = object\n"
    "        let l: {(A): A} val = {(x: A): A => x}\n"
    "        be go() => None\n"
    "      end",
    // The branch's own code has the condition for the field.
    "let o = object let b: A = a end\n"
    "      let v: U32 = o.b.v()\n"
    "      let b: A = o.b",
    // The parameter outside both conditions, not the outer narrowing.
    "iftype A <: C then\n"
    "        let l: {(A): A} val = {(x: A): A => x} val\n"
    "      end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    TEST_COMPILE(literal_in_iftype(body).c_str());
    DO(compile_in_defaults(literal_decls, literal_method(body).c_str()));
  }
}

// In a literal, `A` has the type parameter's capability and not the
// condition's, also in a type that the compiler infers and in a type argument
// of a partial application.
TEST_F(IftypeTest, IftypeConditionCapabilityIsNotInInferredLiteralTypes)
{
  const char* decls =
    "class M\n"
    "class Box[X: Any #any]\n"
    "primitive Q\n"
    "  fun size[X: Any #any](): U8 => 3\n"
    "  fun call[X: Any #any](x: X, f: {(X): X^}): X^ => f(consume x)\n";
  const char* bounds[] = {"Any #any", "Any #share"};
  const char* conditions[] = {"M val", "M tag"};
  const char* bodies[] =
  {
    "let l: {(A): U8} = {(x) => 1}",
    "let l: @{(A): U8} = @{(x) => 1}",
    "let l: {(A): U8} = {(_) => 1}",
    "let l: {(A): A^} val = {(x) => consume x}",
    "let l: Array[{(A): U8}] = [{(x) => 1}]",
    "let x: A = Q.call[A](a, {(x) => consume x})",
    "let l = Q~size[A]()",
    "let l = object let g: {(): U8} = Q~size[A]() end",
    "let g = {(x: A): U8 => 4}; let l = {()(g): U8 => 5}",
    "let g = {(x: A): U8 => 4}; let l = {()(g): U8 => {()(g): U8 => 5}()}",
    "let l = {()(g = {(x: A): U8 => 4}): U8 => 5}",
    "let l = {()(g = {(): (A | None) => None}): U8 => 5}",
    "let l = {()(g = object fun h(x: A): U8 => 4 end): U8 => 5}",
    "let l = {()(g = Box[A]): U8 => 5}",
    "let l = {()(g: Box[A] = Box[A]): U8 => 5}",
    "let l = {()(g = [as {(A): U8}: {(x: A): U8 => 4}]): U8 => 5}",
    "let l = {()(g = Q~size[A]()): U8 => g()}"
  };

  for(const char* bound : bounds)
  {
    for(const char* condition : conditions)
    {
      for(const char* body : bodies)
      {
        std::string method = std::string("  fun f[A: ") + bound + "](a: A) =>\n"
          "    iftype A <: " + condition + " then\n"
          "      " + body + "\n"
          "    end\n";
        std::string src = std::string(decls) + "primitive P\n" + method +
          "actor Main\n"
          "  new create(env: Env) =>\n"
          "    P.f[M val](recover M end)\n"
          "    P.f[M tag](M)\n";
        SCOPED_TRACE(method);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
        DO(compile_in_defaults(decls, method.c_str()));
      }
    }
  }
}

// If `A` is sendable only under the condition, it isn't sendable in the
// literal. If an alias of an `A` is an `A` only under the condition, it isn't
// one in the literal.
TEST_F(IftypeTest, IftypeConditionCapabilityDoesNotCountInLiteral)
{
  const char* not_sendable = "this parameter must be sendable";
  const char* not_result = "function body isn't the result type";
  const char* runtime_cap = "this capture violates capabilities";
  const struct { const char* body; const char* error; } cases[] =
  {
    {"let o = object val let _v: A = a end", not_sendable},
    {"let o = {()(v: A = a) => None} val", not_sendable},
    {"let o = object be go(x: A) => None end", not_sendable},
    {"let o = {(x: A): A => let y = x; y}", not_result},
    {"let o: {(A): A} = {(x) => let y = x; y}", not_result},
    {"let o: @{(A): A} = @{(x) => let y = x; y}", not_result},
    {"let o = {(x: A) ? => x as M val}", runtime_cap},
    {"let o = object val let _v: M val = a end", NULL},
    {"let o = {()(v: M val = a) => None} val", NULL},
    {"let o = object be go(x: M val) => None end", NULL},
    {"let o = {(x: M val): M val => let y = x; y}", NULL}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.body);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class M\n"
      "primitive P\n"
      "  fun f[A: Any #any](a: A) =>\n"
      "    iftype A <: M val then\n"
      "      ") + c.body + "\n"
      "    end\n"

      "actor Main\n"
      "  new create(env: Env) => None\n";

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), c.error);
    }
  }
}

// Concrete explicit capabilities on a type parameter are allowed in lambdas
// and object literals, including inside an iftype branch.
TEST_F(IftypeTest, WrittenCapabilityOnTypeParameterInLiteral)
{
  const struct { const char* bound; const char* cap; bool in_iftype; } types[] =
  {
    {"M ref", "iso", false},
    {"Any #share", "val", true}
  };
  const char* bodies[] =
  {
    "{(x: A CAP): U8 => 7}",
    "@{(x: A CAP): U8 => 7}",
    "{(x: G[A CAP]): U8 => 7}",
    "{(): (A CAP | None) => None}",
    "{(): U8 => let y: (A CAP | None) = None; 7}",
    "{(): U8 => Q.size[A CAP]()}",
    "{(): U8 => {(x: A CAP): U8 => 7}; 7}",
    "object let y: (A CAP | None) = None end"
  };

  for(const auto& t : types)
  {
    for(const char* b : bodies)
    {
      std::string body(b);
      body.replace(body.find("CAP"), 3, t.cap);
      std::string method = std::string("  fun f[A: ") + t.bound +
        "](a: A) =>\n" +
        (t.in_iftype ? "    iftype A <: M val then\n" : "    if true then\n") +
        "      let l = " + body + "\n"
        "    end\n";

      for(const char* owner : {"primitive P\n", "trait P\n"})
      {
        std::string src = std::string(
          "class M\n"
          "class G[X: Any #any]\n"
          "primitive Q\n"
          "  fun size[X: Any #any](): U8 => 3\n") + owner + method +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        TEST_COMPILE(src.c_str());
      }
    }
  }
}

// The alias's type arguments are checked in the literal's class. `U8` isn't
// a `Q`, and `A` is one only under the condition.
TEST_F(IftypeTest, IftypeDefaultLambdaAliasArgOutsideConstraintRejected)
{
  const char* decls =
    "trait val Q\n"
    "type Both[X, Y: Q val] is (X | Y)\n";

  for(const char* arg : {"U8", "A"})
  {
    std::string method = std::string(
      "  fun f[A: Any val]() =>\n"
      "    iftype A <: Q val then\n"
      "      let l = {(x: (Both[A, ") + arg + "] | None)) => None}\n"
      "    end\n";

    for(const char* kind : {"trait", "interface"})
    {
      SCOPED_TRACE(std::string(kind) + ": " + arg);
      TearDown();
      SetUp();
      TEST_ERROR(in_default(kind, decls, method.c_str()).c_str(),
        "type argument is outside its constraint");
    }
  }
}

// Text of a literal can't rely on the condition of an enclosing iftype.
TEST_F(IftypeTest, LiteralTextCantUseTheConditionOfAnEnclosingIftype)
{
  const struct { const char* body; const char* error; } cases[] =
  {
    {"let l = {(x: A): U32 => x.v()}", "couldn't find 'v' in 'Any'"},
    {"let l: {(A): U32} val = {(x) => x.v()} val",
      "couldn't find 'v' in 'Any'"},
    {"let l = @{(x: A): U32 => x.v()}", "couldn't find 'v' in 'Any'"},
    {"let l = {()(b: A = a): U32 => b.v()}", "couldn't find 'v' in 'Any'"},
    {"let o = object\n"
      "        let b: A = a\n"
      "        fun g(): U32 => b.v()\n"
      "      end",
      "couldn't find 'v' in 'Any'"},
    {"let l = {(x: A): HasV => x}", "function body isn't the result type"},
    {"let l = {(): A => a}", "function body isn't the result type"},
    {"let o = object fun g() => let y: A = a end",
      "right side must be a subtype of left side"},
    {"let l = {(x: NeedsV[A]) => None}",
      "type argument is outside its constraint"},
    {"let l = {(x: (A & HasV)) => None}",
      "so it can't be a member of an intersection type"},
    {"let l = {(x: A) => let m = {(y: A): U32 => y.v()}; m(x)}",
      "couldn't find 'v' in 'Any'"},

    // The initialisers and captures of a literal in a method of the literal.
    {"let l = {(x: A) => let o = object let y: HasV = x end}",
      "right side must be a subtype of left side"},
    {"let l = {(x: A) => let m = {()(y: HasV = x) => None}}",
      "right side must be a subtype of left side"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.body);
    TearDown();
    SetUp();
    TEST_ERROR(literal_in_iftype(c.body).c_str(), c.error);

    for(const char* kind : {"trait", "interface"})
    {
      TearDown();
      SetUp();
      TEST_ERROR(in_default(kind, literal_decls,
        literal_method(c.body).c_str()).c_str(), c.error);
    }
  }
}

TEST_F(IftypeTest, PatternInLiteralThatMatchesOnlyUnderTheCondition)
{
  // A U8 meets the condition, but not the constraint.
  const char* literals[] =
  {
    "{(x: A): Bool => match x | let y: U8 => true else false end}",
    "object fun g(x: A): Bool => match x | let y: U8 => true else false end end"
  };

  for(const char* literal : literals)
  {
    SCOPED_TRACE(literal);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun f[A: (U64 | String)]() =>\n"
      "    iftype A <: (U8 | U64) then\n"
      "      let l = ") + literal + "\n"
      "    end\n";
    TEST_ERROR(src.c_str(), "this pattern can never match");
  }
}

TEST_F(IftypeTest, IftypeConditionDecidesALiteralValueOnlyWhereItIsWritten)
{
  const char* not_a_number =
    "could not infer literal type, no valid types found";
  const struct
  {
    const char* condition;
    const char* literal;
    const char* error;
  } cases[] =
  {
    {"U8", "object let x: A = 3 end", NULL},
    {"U8", "{()(x: A = 3): A => x}", NULL},
    {"String val", "object let x: A = \"hello\" end", NULL},
    {"String val", "{()(x: A = \"hello\"): A => x}", NULL},
    {"U8", "{(): A => 3}", not_a_number},
    {"U8", "{(x: A = 3): A => x}", not_a_number},
    {"U8", "object fun g(): A => 3 end", not_a_number},
    {"String val", "{(): A => \"hello\"}",
      "function body isn't the result type"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.literal);
    TearDown();
    SetUp();

    std::string src = std::string(
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    iftype A <: ") + c.condition + " then\n"
      "      let l = " + c.literal + "\n"
      "    end\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[U8]()\n"
      "    P.f[String]()\n";

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), c.error);
    }
  }
}

TEST_F(IftypeTest, CaptureWhoseTypeBreaksAConstraintOutsideIsRejected)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B) =>\n"
    "    iftype B <: U8 then\n"
    "      let arr: Array[Inc[B]] val = recover val Array[Inc[B]] end\n"
    "      let l = {() => arr}\n"
    "      l()\n"
    "    end\n" +
    inc_main_src;

  TEST_ERROR(src.c_str(), "this value can't be captured");
}

TEST_F(IftypeTest, AliasInTheResultIsWrittenAsWhatItStandsFor)
{
  // Opt[A] stands for (A | Baz), so outside the branch the then branch's
  // value is a Bar (a Baz is a Bar), as if the union were written out.
  std::string src = std::string(bar_baz_src) +
    "type Opt[X] is (X | Baz)\n"

    "primitive Mk\n"
    "  fun alias[X: Any val](x: X): Opt[X] => x\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    let w = iftype A <: Bar val then Mk.alias[A](a) else Baz end\n"
    "    w.bar()\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, IftypeInAnIfArmDoesNotNarrowTheDeclaredType)
{
  // Only an iftype that is directly the value of a declared type narrows that
  // type in its branches. In an if arm, `a` counts with the type that it has
  // outside the iftype. That's Bar, which isn't an A.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A, b: A, c: Bool): A =>\n"
    "    if c then\n"
    "      iftype A <: Bar then a else b end\n"
    "    else\n"
    "      b\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Baz](Baz, Baz, true)\n";

  TEST_ERROR(src.c_str(), "function body isn't the result type");
}

TEST_F(IftypeTest, IftypeResultKeepsTheParameterOwnConstraint)
{
  // `w` is a ((Foo & Bar) | A), and an A is a Foo.
  std::string src = std::string(bar_baz_src) +
    "trait val Foo\n"
    "  fun foo(): None\n"

    "class val C3 is (Foo & Bar)\n"
    "  new val create() => None\n"
    "  fun foo(): None => None\n"
    "  fun bar(): None => None\n"

    "primitive P\n"
    "  fun f[A: Foo val](a: A, b: A) =>\n"
    "    let w = iftype A <: Bar val then a else b end\n"
    "    w.foo()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C3](C3, C3)\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, ThenBranchWithALiteralTypeDoesntCarryTheNarrowingOut)
{
  // The then branch's type is a literal type whose other part is the
  // narrowed A, which is written as the condition's type outside the branch.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    var w = iftype A <: Bar then (a, 7) else (Baz, U8(1)) end\n"
    "    w = (a, U8(2))\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, BreakWithALiteralTypeDoesntCarryTheNarrowingOut)
{
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    var w = while true do\n"
    "      iftype A <: Bar then break (a, 7) end\n"
    "      break (Baz, U8(1))\n"
    "    else\n"
    "      (Baz, U8(0))\n"
    "    end\n"
    "    w = (a, U8(2))\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, LambdaWhoseTypeLeavesTheBranchKeepsTheTypeParameter)
{
  // Both lambdas take and return an A, so the members of `l`'s union type have
  // compatible apply methods.
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | F32)](a: A) =>\n"
    "    let l =\n"
    "      iftype A <: U8 then {(x: A): A => x} else {(x: A): A => x} end\n"
    "    l(a)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8](1)\n"
    "    P.f[F32](1)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LambdaOfTheConditionTypeInOneBranch)
{
  // The lambda in the then branch takes and returns a U8, and the one in the
  // else branch an A, so a call on `l` needs an argument that is both.
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | F32)](a: A) =>\n"
    "    let l =\n"
    "      iftype A <: U8 then {(x: U8): U8 => x} else {(x: A): A => x} end\n"
    "    l(a)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8](1)\n";

  TEST_ERROR(src, "argument not assignable to parameter");
}

TEST_F(IftypeTest, ShareCapabilitySetIsWrittenAsTag)
{
  // #share is made concrete as tag, the capability every one of its members
  // can be seen as, so the value can't be read.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any #share](a: A) =>\n"
    "    let w = iftype A <: Bar #share then a else Baz end\n"
    "    w.bar()\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "receiver type is not a subtype of target type");
}

TEST_F(IftypeTest, LambdaTypeInLiteralTextKeepsTheTypeParameter)
{
  // The parameter `f` takes an A, and so does the literal.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar then\n"
    "      let l = {(f: {(A)} val, x: A) => f(x)}\n"
    "    end\n" +
    bar_baz_main_src;

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, IftypeArgumentErrorNamesTheBranch)
{
  std::string src =
    "primitive P\n"
    "  fun take[A: (U8 | U16)](a: A): A => a\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) =>\n"
    "    take[A](iftype A <: U8 then a else U8(1) end)\n" +
    std::string(fit_main_src);

  const char* errs[] = {"argument not assignable to parameter", NULL};
  const char* frame0[] = {"argument type is", "parameter type requires",
    "this branch's value has type U8 val", "is not a subtype of", NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src.c_str(), "ir", errs, frames));
}

TEST_F(IftypeTest, IftypeThenBranchErrorNamesTheBranch)
{
  std::string src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A, b: A) =>\n"
    "    let x: A = iftype A <: U8 then U16(1) else b end\n" +
    std::string(fit_main_src);

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {"this branch's value has type U16 val",
    "it isn't a subtype of U8 val, an element of (U8 val | U16 val)", NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src.c_str(), "ir", errs, frames));
}

TEST_F(IftypeTest, LiteralTypedThenBranchErrorIsReportedOnce)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Any val =>\n"
    "    let w =\n"
    "      iftype B <: U8 then (Inc[B](b), 7) else (None, U8(1)) end\n"
    "    w\n" +
    inc_main_src;

  TEST_ERROR(src.c_str(),
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(IftypeTest, LiteralTypedBreakErrorIsReportedOnce)
{
  std::string src = std::string(inc_src) +
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B): Any val =>\n"
    "    while true do\n"
    "      iftype B <: U8 then break (Inc[B](b), 7) end\n"
    "      break (None, U8(1))\n"
    "    else\n"
    "      (None, U8(0))\n"
    "    end\n" +
    inc_main_src;

  TEST_ERROR(src.c_str(),
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(IftypeTest, MethodTypeParameterConstraintInLiteralKeepsTheParameter)
{
  // In the literal's class, X's constraint is still A, so an X isn't known
  // to be a Bar.
  std::string src = std::string(bar_baz_src) +
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    iftype A <: Bar then\n"
    "      let o = object\n"
    "        fun g[X: A](x: X) => x.bar()\n"
    "      end\n"
    "    end\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "couldn't find 'bar' in 'Any'");
}

TEST_F(IftypeTest, TraitLiteralTextBreakingAConstraintOutsideIsRejected)
{
  // The field type Inc[B] is checked in the literal's class, outside the
  // iftype, where it breaks Inc's constraint.
  const char* src =
    "class val Inc[B: (U8 | None)]\n"
    "  new val create(b: B) => None\n"

    "trait T[B: (U8 | U16)]\n"
    "  fun make(b: B): USize =>\n"
    "    iftype B <: U8 then\n"
    "      let o = object\n"
    "        let _i: Inc[B] = Inc[B](b)\n"
    "        fun apply(): USize => 1\n"
    "      end\n"
    "      o()\n"
    "    else\n"
    "      0\n"
    "    end\n"

    "class C is T[U8]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.make(4)\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(IftypeTest, NarrowingOnTheRightOfAnArrowIsWrittenAsTheCondition)
{
  // `_a` is this->A, narrowed in the branch, so outside it the value is a
  // Bar, and `w` can't take a plain A.
  std::string src = std::string(bar_baz_src) +
    "class H[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun f(b: A) =>\n"
    "    var w = iftype A <: Bar then _a else Baz end\n"
    "    w = b\n"

    "primitive P\n"
    "  fun f[A: Any val](a: A) => H[A](a).f(a)\n" +
    bar_baz_main_src;

  TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, LiteralOutsideTheBranchBoundAsAnAIsRejected)
{
  // The else branch's literal is a U8, which isn't an A.
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | U16)](a: A) =>\n"
    "    let x: A = iftype A <: U8 then a else 7 end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U16](3)\n";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

// A call on a union takes the members' selected specializations when they
// share a signature, and their default methods' otherwise. See
// ponylang/ponyc#7494.

TEST_F(IftypeTest, UnionWithDisagreeingSpecializationsTypesCallAsDefault)
{
  // Q1[U8] selects a U8 specialization and Q2[U8] a String one, so the call
  // takes the defaults' (U8 | String).
  const char* src =
    "class Q1[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 1\n"
    "  fun g(): (U8 | String) => 0\n"

    "class Q2[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): String iftype X <: U8 => \"two\"\n"
    "  fun g(): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q: (Q1[U8] | Q2[U8]) = Q2[U8]\n"
    "    let r: (U8 | String) = q.g()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, UnionWithAgreeingSpecializationsKeepsTheirType)
{
  const char* src =
    "class C1[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 1\n"
    "  fun g(): (U8 | String) => 0\n"

    "class C2[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 2\n"
    "  fun g(): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: (C1[U8] | C2[U8]) = C2[U8]\n"
    "    let r: U8 = c.g()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, UnionWithDisagreeingSpecializationsIsNotNarrowed)
{
  const char* src =
    "class Q1[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 1\n"
    "  fun g(): (U8 | String) => 0\n"

    "class Q2[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): String iftype X <: U8 => \"two\"\n"
    "  fun g(): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q: (Q1[U8] | Q2[U8]) = Q2[U8]\n"
    "    let r: U8 = q.g()\n";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

TEST_F(IftypeTest, UnionWithMembersReorderedIsNotNarrowed)
{
  const char* src =
    "class Q1[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 1\n"
    "  fun g(): (U8 | String) => 0\n"

    "class Q2[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): String iftype X <: U8 => \"two\"\n"
    "  fun g(): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q: (Q2[U8] | Q1[U8]) = Q2[U8]\n"
    "    let r: U8 = q.g()\n";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

TEST_F(IftypeTest, CallAfterDisagreeingUnionKeepsItsSpecialization)
{
  // The union call takes the defaults; the call on Q1[U8] after it still
  // takes Q1's U8 specialization.
  const char* src =
    "class Q1[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 1\n"
    "  fun g(): (U8 | String) => 0\n"

    "class Q2[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): String iftype X <: U8 => \"two\"\n"
    "  fun g(): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q: (Q1[U8] | Q2[U8]) = Q2[U8]\n"
    "    let r: (U8 | String) = q.g()\n"
    "    let n: U8 = Q1[U8].g()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, UnionWithUndecidedMemberTypesCallFromDefaults)
{
  // A[X]'s guard is undecided in Call, so the call returns the types of every
  // member's default, and B's default can return a String.
  const char* src =
    "class A[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U8 iftype X <: U8 => 1\n"
    "  fun g(): (U8 | U16) => U8(0)\n"

    "class B[Y: Any val]\n"
    "  new create() => None\n"
    "  fun g(): U16 iftype Y <: U8 => 2\n"
    "  fun g(): (U16 | String) => \"b\"\n"

    "primitive Call[X: Any val]\n"
    "  fun apply(u: (A[X] | B[U8])): (U8 | U16) => u.g()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, DefaultArgumentInUnionMemberKeepsItsSpecialization)
{
  // Checking Q1's default argument during the union lookup must not take the
  // default method for the call in it, whatever order the types come in.
  const char* src =
    "class Box[T: Any val]\n"
    "  new create() => None\n"
    "  fun h(): U8 iftype T <: U8 => 1\n"
    "  fun h(): (U8 | String) => \"s\"\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q: (Q1[U8] | Q2[U8]) = Q2[U8]\n"
    "    let r: (U8 | String) = q.g()\n"

    "class Q1[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(y: U8 = 5): U8 iftype X <: U8 => y\n"
    "  fun g(y: U8 = Box[U8].h()): (U8 | String) => y\n"

    "class Q2[X: Any val]\n"
    "  new create() => None\n"
    "  fun g(y: U8 = 6): String iftype X <: U8 => \"two\"\n"
    "  fun g(y: U8 = 7): (U8 | String) => y\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NestedTupleSubjectIsAnError)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B) =>\n"
    "    iftype ((B, A), A) <: ((U8, U8), U8) then None end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8, U8](1, 2)\n";

  TEST_ERROR(src, "the subtype in an iftype condition must be a type "
    "parameter or a tuple of type parameters");
}

TEST_F(IftypeTest, NestedTupleGuardSubjectIsAnError)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0\n"
    "  fun f[A: Any val, B: Any val](a: A, b: B): U8\n"
    "    iftype (A, (B, A)) <: (U8, (U8, U8))\n"
    "  =>\n"
    "    1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8, U8](1, 2)\n";

  TEST_ERROR(src, "the subtype in an iftype guard must be a type "
    "parameter or a tuple of type parameters");
}

// A call is typed by the specialization lookup selects before full
// instantiation. If a guard holds for some instantiations and not for others,
// it's undecided, and the call then takes the default method's signature. See
// ponylang/ponyc#7495 and ponylang/ponyc#7504.

TEST_F(IftypeTest, MethodTypeArgumentSelectsBeforeLaterGuard)
{
  // For C[U8].f[U8](), the `M <: U8` specialization runs, so the call returns a
  // String even though C[U8] passes the later `A <: U8` guard.
  std::string src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): String iftype M <: U8 => \"first\"\n"
    "  fun f[M: Any val](): U8 iftype A <: U8 => 2\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n";

  std::string good = src + "    let x: String = C[U8].f[U8]()\n";
  TEST_COMPILE(good.c_str());

  std::string bad = src + "    let x: U8 = C[U8].f[U8]()\n";
  TEST_ERROR(bad.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, GuardOnTypeArgumentNamingTypeParameterTypesCallAsDefault)
{
  // For T = U8, C[Array[T] val]'s first guard holds, so the call can return
  // a String.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): String iftype A <: Array[U8] val => \"first\"\n"
    "  fun f(): U8 iftype A <: Any val => 2\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Array[T] val]): U8 =>\n"
    "    c.f()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, GuardOnAliasNamingTypeParameterTypesCallAsDefault)
{
  const char* src =
    "type Boxed[X] is Array[X] val\n"

    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): String iftype A <: Array[U8] val => \"first\"\n"
    "  fun f(): U8 iftype A <: Any val => 2\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Boxed[T]]): U8 =>\n"
    "    c.f()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TrueGuardBeforeGuardOnMethodTypeParameterTypesCall)
{
  // C[U8]'s first guard holds, so the later guard on M doesn't matter.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun f[M: Any val](): String iftype M <: U8 => \"m\"\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C[U8].f[U16]()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, MethodTypeArgumentSelectsAfterFalseGuard)
{
  // C[U16]'s first guard is false, and the next one holds for the call's type
  // argument.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 => 2\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C[U16].f[U8]()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, UndecidedAndClauseMakesGuardUndecided)
{
  // `A <: U8` holds for C[U8], but the `M <: U8` clause is undecided for T. So
  // the call can't have the type of the first guard, nor of the second one,
  // which holds.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): U8 iftype A <: U8 and M <: U8 => 1\n"
    "  fun f[M: Any val](): String iftype A <: U8 => \"s\"\n"
    "  fun f[M: Any val](): (U8 | String) => \"d\"\n"

    "primitive G\n"
    "  fun g[T: Any val]() =>\n"
    "    let x: U8 = C[U8].f[T]()\n"
    "    let y: String = C[U8].f[T]()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_2(src, "right side must be a subtype of left side",
    "right side must be a subtype of left side");
}

TEST_F(IftypeTest, OrGuardOnClosedTypeArgumentTypesCall)
{
  // Both branches of the `or` test A, which C[U16] closes, and one holds.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: U8 or A <: U16 => 1\n"
    "  fun f(): (U8 | String) => \"d\"\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C[U16].f()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, AndGuardWithFalseClosedClauseIsFalse)
{
  // `A <: U16` is false for C[U8], so the `and` is false whatever M is, and
  // the next specialization is selected.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): String iftype A <: U16 and M <: U8 => \"s\"\n"
    "  fun f[M: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun f[M: Any val](): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C[U8].f[U8]()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, OrGuardWithTrueClosedBranchIsTrue)
{
  // For C[U8, T], `A <: U8` holds whatever T is, so the `or` holds.
  const char* src =
    "class C[A: Any val, B: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: Array[B] val or A <: U8 => 1\n"
    "  fun f(): (U8 | String) => \"d\"\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[U8, T]): U8 =>\n"
    "    c.f()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U16](C[U8, U16])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ClosedGuardDecidesWithOtherTypeArgumentOpen)
{
  // C's guard tests only A, which C[U8, T] closes.
  const char* src =
    "class C[A: Any val, B: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "  fun f(): (U8 | String) => \"d\"\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[U8, T]): U8 =>\n"
    "    c.f()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U16](C[U8, U16])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, GuardOnThisTypesCallOnIso)
{
  // An iso receiver of a `fun box` is a ref in it, so the first guard holds.
  std::string src =
    "class Foo\n"
    "class Cell[T: Any #read]\n"
    "class C[A: Any ref]\n"
    "  new iso create() => None\n"
    "  fun box get(): String iftype A <: Cell[this->Foo ref] ref => \"s\"\n"
    "  fun box get(): U8 iftype A <: Any ref => 2\n"
    "  fun box get(): (U8 | String) => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[Cell[Foo ref] ref] iso = C[Cell[Foo ref] ref]\n";

  std::string good = src + "    let x: String = c.get()\n";
  TEST_COMPILE(good.c_str());

  std::string bad = src + "    let x: U8 = c.get()\n";
  TEST_ERROR(bad.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, CapabilityOnlyGuardDecidesWithOpenTypeArgument)
{
  // `A <: Any val` tests only A's capability, and C[Array[T] val] fixes it
  // as val whatever T is.
  const char* src =
    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"
    "  fun f(): (U8 | String) => \"d\"\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Array[T] val]): U8 =>\n"
    "    c.f()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U16](C[Array[U16] val])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, OrGuardWithFalseClausesOnOpenTypeIsFalse)
{
  // For C[U8, T], `A <: Array[B] val` is false whatever T is.
  const char* src =
    "class C[A: Any val, B: Any val]\n"
    "  new create() => None\n"
    "  fun f(): String iftype A <: Array[B] val or A <: U16 => \"s\"\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[U8, T]): U8 =>\n"
    "    c.f()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, OrGuardWithFalseAndUndecidedBranchesIsUndecided)
{
  // For C[Array[U8] val, T], `A <: U16` is false, but `A <: Array[B] val` holds
  // when T is U8.
  const char* src =
    "class C[A: Any val, B: Any val]\n"
    "  new create() => None\n"
    "  fun f(): String iftype A <: Array[B] val or A <: U16 => \"s\"\n"
    "  fun f(): U8 iftype A <: Array[U8] val => 1\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Array[U8] val, T]): U8 =>\n"
    "    c.f()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, GuardWithOpenSupertypeTypesCallAsDefault)
{
  // For C[Array[U8] val, T], `A <: Array[B] val` holds when T is U8.
  const char* src =
    "class C[A: Any val, B: Any val]\n"
    "  new create() => None\n"
    "  fun f(): String iftype A <: Array[B] val => \"first\"\n"
    "  fun f(): U8 iftype A <: Any val => 2\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Array[U8] val, T]): U8 =>\n"
    "    c.f()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, CapabilityOnlyGuardDecidesFalseWithOpenTypeArgument)
{
  // Array[T] val is never ref, so the first guard is false and the second
  // holds whatever T is.
  const char* src =
    "class C[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f(): String iftype A <: Any ref => \"ref\"\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"
    "  fun f(): (U8 | String) => 0\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Array[T] val]): U8 =>\n"
    "    c.f()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U16](C[Array[U16] val])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, CapabilityOnlyGuardDecidesThroughAlias)
{
  const char* src =
    "type Boxed[X] is Array[X] val\n"

    "class C[A: Any val]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"
    "  fun f(): (U8 | String) => \"d\"\n"

    "primitive G[T: Any val]\n"
    "  fun apply(c: C[Boxed[T]]): U8 =>\n"
    "    c.f()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U16](C[Boxed[U16]])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ConstraintThatAdmitsOtherCapabilitiesLeavesGuardUndecided)
{
  // T can be a Foo ref, for which the guard doesn't hold.
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #any](): U8 iftype A <: Foo box => 1\n"
    "  fun f[A: Any #any](): (U8 | String) => \"d\"\n"

    "primitive G[T: Foo #read]\n"
    "  fun apply(): U8 => P.f[T]()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, InferredTypeArgumentSelectsSpecialization)
{
  const char* src =
    "class C\n"
    "  fun f[B: Any val](b: B): (B | String) => \"d\"\n"
    "  fun f[B: Any val](b: B): B iftype B <: U8 => b\n"
    "  fun apply[B: Any val](b: B): (B | String) => \"d\"\n"
    "  fun apply[B: Any val](b: B): B iftype B <: U8 => b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let x: U8 = c.f(U8(1))\n"
    "    let y: U8 = c(U8(2))\n"
    "    let z: U8 = c~f(U8(3))()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, InferredTypeArgumentSelectsDefault)
{
  const char* src =
    "class C\n"
    "  fun f[B: Any val](b: B): (B | String) => \"d\"\n"
    "  fun f[B: Any val](b: B): B iftype B <: U8 => b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U16 = C.f(U16(1))\n";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

TEST_F(IftypeTest, DefaultTypeArgumentSelectsSpecialization)
{
  const char* src =
    "class C\n"
    "  fun f[B: Any val = U8](): (U8 | String) => \"d\"\n"
    "  fun f[B: Any val = U8](): U8 iftype B <: U8 => 1\n"
    "  fun g[A: Any val, B: Any val = U8](): (U8 | String) => \"d\"\n"
    "  fun g[A: Any val, B: Any val = U8](): U8 iftype B <: U8 => 2\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C.f()\n"
    "    let y: U8 = C.g[String]()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, AddressOfMethodWithTypeArgumentsSelectsSpecialization)
{
  const char* src =
    "use @sink[None](callback: @{(U8): U8})\n"
    "primitive P\n"
    "  fun @f[B: Any val = U8](n: U8): (U8 | String) => \"d\"\n"
    "  fun @f[B: Any val = U8](n: U8): U8 iftype B <: U8 => n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @sink(addressof P.f)\n"
    "    @sink(addressof P.f[U8])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, SpecializationCallsItselfWithItsNarrowedTypeParameter)
{
  // B is a U8 here, so the call runs this specialization again.
  const char* src =
    "primitive P\n"
    "  fun f[B: Any val](b: B, n: Bool): B => b\n"
    "  fun f[B: Any val](b: B, n: Bool): B iftype B <: U8 =>\n"
    "    if n then return b end\n"
    "    let x: U8 = f[B](b, true)\n"
    "    x + 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = P.f[U8](3, false)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, SpecializationCallsItselfWithTheTypesNarrowedTypeParameter)
{
  const char* src =
    "class C[A: Any val]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun f(n: Bool): A => a\n"
    "  fun f(n: Bool): A iftype A <: U8 =>\n"
    "    if n then return a end\n"
    "    let o = C[A](a)\n"
    "    o.f(true) + this.f(true) + 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C[U8](3).f(false)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, DefaultCallsItselfWithItsOwnTypeParameter)
{
  // B can be a U8, for which the other method runs.
  const char* src =
    "primitive P\n"
    "  fun f[B: Any val](n: U8): String iftype B <: U8 => \"s\"\n"
    "  fun f[B: Any val](n: U8): (U8 | String) =>\n"
    "    let x: U8 = f[B](n)\n"
    "    x\n";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

TEST_F(IftypeTest, PartialDefaultNeedsNoQuestionMarkForTotalSpecialization)
{
  const char* src =
    "class C\n"
    "  fun f[B: Any val](b: B): B ? => error\n"
    "  fun f[B: Any val](b: B): B iftype B <: U8 => b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f[U8](1)\n"
    "    C.f(U8(2))\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, QuestionMarkOnCallThatSelectsTotalSpecialization)
{
  const char* src =
    "class C\n"
    "  fun f[B: Any val](b: B): B ? => error\n"
    "  fun f[B: Any val](b: B): B iftype B <: U8 => b\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try C.f[U8](1)?; C.f[U16](1)? end\n";

  TEST_ERROR(src, "call is partial but the method is not");
}

TEST_F(IftypeTest, CastOfCallToTypeOfSelectedSpecialization)
{
  std::string src =
    "primitive P\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: U8 => a\n"
    "  fun f[A: Any val](a: A): (U8 | String) => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try ";

  std::string narrow = src + "P.f[U8](3) as U8 end\n";
  TEST_ERROR(narrow.c_str(), "Cannot cast to same type");

  TearDown();
  SetUp();
  std::string wide = src + "P.f[U16](3) as U8 end\n";
  TEST_COMPILE(wide.c_str());
}

TEST_F(IftypeTest, AddressOfHasResultOfSelectedSpecialization)
{
  std::string decls =
    "primitive P\n"
    "  fun @f[A: Any val](a: A): (U8 | U16) => U8(0)\n"
    "  fun @f[A: Any val](a: A): U16 iftype A <: U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => @take(addressof P.f[U8])\n";

  std::string narrow = "use @take[None](f: @{(U8): U16})\n" + decls;
  TEST_COMPILE(narrow.c_str());

  // Two bare lambda types need the same result.
  TearDown();
  SetUp();
  std::string wide = "use @take[None](f: @{(U8): (U8 | U16)})\n" + decls;
  TEST_ERROR(wide.c_str(), "argument not assignable to parameter");
}

TEST_F(IftypeTest, PartialOperatorThatSelectsTotalSpecialization)
{
  // `C - U8(1)` would call `sub`.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun sub[A: Any val](a: A): U8 => 9\n"
    "  fun sub_partial[A: Any val](a: A): U8 ? => error\n"
    "  fun sub_partial[A: Any val](a: A): U8 iftype A <: U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try C -? U8(1) end";

  TEST_ERRORS_2(src, "call is partial but the method is not - call "
    "'sub_partial' by its name, without a question mark",
    "try expression never results in an error");
}

TEST_F(IftypeTest, QuestionMarkOnConstructorThatSelectsTotalSpecialization)
{
  std::string src =
    "class C\n"
    "  new create[B: Any val](x: B) ? => error\n"
    "  new create[B: Any val](x: B) iftype B <: U8 => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P[C ref]()\n"
    "primitive P[T: C ref]\n"
    "  fun apply() => ";

  std::string total = src + "T.create[U8](3)\n";
  TEST_COMPILE(total.c_str());

  TearDown();
  SetUp();
  std::string marked = src + "try T.create[U8](3)? end\n";
  TEST_ERRORS_2(marked.c_str(), "call is partial but the method is not",
    "try expression never results in an error");
}

// The members of a union can be called through one signature, so code
// generation has to select the same methods as the call.
TEST_F(IftypeTest, MethodTypeArgumentSelectsForUnionAndIntersectionReceivers)
{
  const char* types =
    "trait T1\n"
    "  fun g[B: Any val](b: B): (B | USize) => 1\n"
    "  fun g[B: Any val](b: B): USize iftype B <: U8 => 2\n"
    "  fun p[B: Any val](b: B) ? => error\n"
    "  fun p[B: Any val](b: B) iftype B <: U8 => None\n"
    "trait T2\n"
    "  fun g[B: Any val](b: B): (B | USize) => 3\n"
    "  fun g[B: Any val](b: B): USize iftype B <: U8 => 4\n"
    "  fun p[B: Any val](b: B) ? => error\n"
    "  fun p[B: Any val](b: B) iftype B <: U8 => None\n"
    "class M is (T1 & T2)\n"
    "  fun g[B: Any val](b: B): (B | USize) => 5\n"
    "  fun g[B: Any val](b: B): USize iftype B <: U8 => 6\n"
    "  fun p[B: Any val](b: B) ? => error\n"
    "  fun p[B: Any val](b: B) iftype B <: U8 => None\n"
    "class N\n"
    "  fun g[B: Any val](b: B): (B | USize) => 7\n"
    "  fun g[B: Any val](b: B): USize iftype B <: U8 => 8\n"
    "  fun p[B: Any val](b: B) ? => error\n"
    "  fun p[B: Any val](b: B) iftype B <: U8 => None\n"
    "primitive P[T: (M | N)]\n"
    "  fun apply(t: T): USize => t.p[U8](0); t.g[U8](0)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  const char* bodies[] =
  {
    "    let u: (M | N) = N\n"
    "    let y: USize = u.g[U8](0)\n"
    "    let z: USize = u.g(U8(0))\n"
    "    u.p[U8](0)\n",

    "    let u: (T1 & T2) = M\n"
    "    let y: USize = u.g[U8](0)\n"
    "    u.p[U8](0)\n",

    "    let u: ((T1 & T2) | N) = M\n"
    "    let y: USize = u.g[U8](0)\n"
    "    u.p[U8](0)\n",

    "    P[(M | N)](N)\n",
    "    P[M](M)\n"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    std::string src = std::string(types) + body;
    TEST_COMPILE(src.c_str());
    TearDown();
    SetUp();
  }
}

// A guard that mentions `this` is decided with the capability that `this` has
// in the method that runs.

static const char* const this_guard_prefix =
  "class Foo\n"
  "class Cell[T: Any #any]\n"
  "class C[A: Any #any]\n"
  "  fun box get(): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
  "  fun box get(): (U8 | String) => \"d\"\n"
  "  fun box add(o: U8): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
  "  fun box add(o: U8): (U8 | String) => \"d\"\n"
  "type OfRef is C[Cell[Foo ref] ref]\n"
  "type OfVal is C[Cell[Foo val] ref]\n"
  "type OfBox is C[Cell[Foo box] ref]\n"
  "actor Main\n"
  "  new create(env: Env) => None\n"
  "primitive P\n";

TEST_F(IftypeTest, GuardThatMentionsThisIsDecidedForReceiver)
{
  // An iso or consumed trn^ receiver of a `fun box` is `ref`; a non-ephemeral
  // trn receiver is `box`.
  const char* methods[] =
  {
    "  fun f(c: OfRef ref): U8 => c.get()\n",
    "  fun f(c: OfVal val): U8 => c.get()\n",
    "  fun f(c: OfBox box): U8 => c.get()\n",
    "  fun f(c: OfRef iso): U8 => c.get()\n",
    "  fun f(c: OfBox trn): U8 => c.get()\n",
    "  fun f(c: OfRef trn): U8 => (consume c).get()\n",
    "  fun f(c: OfRef iso): U8 => (consume c).get()\n",
    "  fun f(c: OfRef ref): U8 => c + 1\n",
    "  fun f(c: OfBox trn): U8 => c + 1\n",
    "  fun f(c: OfRef trn): U8 => (consume c) + 1\n"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    std::string src = std::string(this_guard_prefix) + method;
    TEST_COMPILE(src.c_str());
    TearDown();
    SetUp();
  }
}

TEST_F(IftypeTest, GuardThatMentionsThisIsFalseForReceiver)
{
  const char* methods[] =
  {
    "  fun f(c: OfRef box): U8 => c.get()\n",
    "  fun f(c: OfRef val): U8 => c.get()\n",
    "  fun f(c: OfRef trn): U8 => c.get()\n",
    "  fun f(c: OfRef trn): U8 => c + 1\n",
    "  fun f(c: OfVal ref): U8 => c.get()\n",
    "  fun f(c: OfVal iso): U8 => c.get()\n",
    "  fun f(c: OfBox ref): U8 => c.get()\n",
    "  fun f(c: OfBox trn): U8 => (consume c).get()\n",
    "  fun f(c: OfBox trn): U8 => (consume c) + 1\n"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    std::string src = std::string(this_guard_prefix) + method;
    TEST_ERROR(src.c_str(), "function body isn't the result type");
    TearDown();
    SetUp();
  }
}

TEST_F(IftypeTest, OpenObjectTrnEphemeralitySelectsSpecialization)
{
  // Intersection constraints leave `this` open while fixing the receiver's
  // capability to `trn`.
  const char* prefix =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "interface HasGet[A: Any #any]\n"
    "  fun box get(): (U8 | String)\n"
    "  fun box get(): U8 iftype A <: Cell[this->Foo ref] ref\n"
    "interface Marker\n"
    "  fun box mark(): None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n";

  TEST_COMPILE((std::string(prefix) +
    "  fun ok_eph[T: (HasGet[Cell[Foo ref] ref] trn & Marker trn)](\n"
    "    x: T): U8 => (consume x).get()\n").c_str());
  TearDown();
  SetUp();

  TEST_ERROR((std::string(prefix) +
    "  fun bad_eph[T: (HasGet[Cell[Foo box] ref] trn & Marker trn)](\n"
    "    x: T): U8 => (consume x).get()\n").c_str(),
    "function body isn't the result type");
  TearDown();
  SetUp();

  // Single-cap `trn->iso` arrow resolves `this` to `ref`, not `box`.
  TEST_COMPILE((std::string(prefix) +
    "  fun ok_trn_iso[O: Foo trn,\n"
    "    S: (HasGet[Cell[Foo ref] ref] iso & Marker iso)](\n"
    "    x: O->S): U8 => x.get()\n").c_str());
  TearDown();
  SetUp();

  TEST_ERROR((std::string(prefix) +
    "  fun bad_trn_iso[O: Foo trn,\n"
    "    S: (HasGet[Cell[Foo box] ref] iso & Marker iso)](\n"
    "    x: O->S): U8 => x.get()\n").c_str(),
    "function body isn't the result type");
  TearDown();
  SetUp();

  // Non-ephemeral `trn` instantiates `this` as `box`, so `Cell[Foo box]`
  // matches the specialization and `Cell[Foo ref]` uses the default.
  TEST_COMPILE((std::string(prefix) +
    "  fun ok_noneph[T: (HasGet[Cell[Foo box] ref] trn & Marker trn)](\n"
    "    x: T): U8 => x.get()\n").c_str());
  TearDown();
  SetUp();

  TEST_ERROR((std::string(prefix) +
    "  fun bad_noneph[T: (HasGet[Cell[Foo ref] ref] trn & Marker trn)](\n"
    "    x: T): U8 => x.get()\n").c_str(),
    "function body isn't the result type");
  TearDown();
  SetUp();

  // Consumed `trn^` on `~` partial application instantiates `this` as `box`.
  TEST_COMPILE((std::string(prefix) +
    "  fun ok_partial[T: (HasGet[Cell[Foo box] ref] trn & Marker trn)](\n"
    "    x: T): U8 =>\n"
    "    let g = (consume x)~get()\n"
    "    g()\n").c_str());
  TearDown();
  SetUp();

  TEST_ERROR((std::string(prefix) +
    "  fun bad_partial[T: (HasGet[Cell[Foo ref] ref] trn & Marker trn)](\n"
    "    x: T): U8 =>\n"
    "    let g = (consume x)~get()\n"
    "    g()\n").c_str(),
    "function body isn't the result type");
  TearDown();
  SetUp();

  // Consumed `trn^` on `.>` instantiates `this` as `box`, so `Cell[Foo box]`
  // matches the non-partial specialization and `Cell[Foo ref]` uses the
  // partial default.
  const char* chain_prefix =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "interface HasCheck[A: Any #any]\n"
    "  fun box check() ?\n"
    "  fun box check() iftype A <: Cell[this->Foo ref] ref\n"
    "interface Marker\n"
    "  fun box mark(): None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n";

  TEST_COMPILE((std::string(chain_prefix) +
    "  fun ok_chain[T: (HasCheck[Cell[Foo box] ref] trn & Marker trn)](\n"
    "    x: T) => (consume x).>check()\n").c_str());
  TearDown();
  SetUp();

  TEST_ERROR((std::string(chain_prefix) +
    "  fun bad_chain[T: (HasCheck[Cell[Foo ref] ref] trn & Marker trn)](\n"
    "    x: T) => try (consume x).>check() end\n").c_str(),
    "a question mark is required after this call");
}

TEST_F(IftypeTest, GuardThatMentionsThisIsUndecidedForOpenReceiver)
{
  // D's `this` can be a val, and then so is `c`.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any]\n"
    "  fun box get(): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
    "  fun box get(): (U8 | String) => \"d\"\n"
    "class D\n"
    "  let c: C[Cell[Foo ref] ref] ref = C[Cell[Foo ref] ref]\n"
    "  fun box f(): U8 => c.get()\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, GuardThatMentionsThisIsUndecidedForUnionInConstraint)
{
  // For G[(OfRef ref | OfVal val)], a call through the union has one `this` for
  // both members.
  std::string src = std::string(this_guard_prefix) +
    "primitive G[T: (OfRef ref | OfVal val)]\n"
    "  fun apply(c: T): U8 => c.get()\n";

  TEST_ERROR(src.c_str(), "function body isn't the result type");
}

TEST_F(IftypeTest, GuardThatMentionsThisIsUndecidedForIntersectionInConstraint)
{
  // The object is a T, which can have another capability than a member of its
  // constraint. So the first specialization can run in all of these, but it
  // isn't the only one.
  const char* types =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "trait T0\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "    => 1\n"
    "  fun box get[X: Any #any](): String iftype X <: Any ref => \"s\"\n"
    "  fun box get[X: Any #any](): (U8 | String) => \"d\"\n"
    "trait T1\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* callers[] =
  {
    // T can be a ref, val or box.
    "primitive G[T: (T0 #read & T1 #read)]\n"
    "  fun g(x: T): RESULT => x.get[Cell[Foo ref] ref]()\n",

    "primitive G[T: Any #any]\n"
    "  fun g(x: T, d: RESULT): RESULT =>\n"
    "    iftype T <: T0 #read then x.get[Cell[Foo ref] ref]() else d end\n",

    // `t` is a T box in a box G.
    "class G[T: (T0 ref & T1 ref)]\n"
    "  let t: T\n"
    "  new create(t': T) => t = t'\n"
    "  fun box g(): RESULT => t.get[Cell[Foo box] ref]()\n",

    // The intersection is a member of a union, and T2's method can run too.
    "trait T2\n"
    "  fun box get[X: Any #any](): String => \"t2\"\n"
    "primitive G[T: ((T0 trn & T1 trn) | T2 trn)]\n"
    "  fun g(x: T!): RESULT => x.get[Cell[Foo box] ref]()\n"
  };

  for(const char* caller : callers)
  {
    SCOPED_TRACE(caller);

    for(const char* type : {"U8", "String"})
    {
      std::string src = std::string(types) + caller;

      for(size_t at = src.find("RESULT"); at != std::string::npos;
        at = src.find("RESULT"))
        src.replace(at, 6, type);

      TEST_ERROR(src.c_str(), "function body isn't the result type");
      TearDown();
      SetUp();
    }
  }
}

TEST_F(IftypeTest, GuardThatMentionsThisIsDecidedForIntersectionReceiver)
{
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "trait T0\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "    => 1\n"
    "  fun box get[X: Any #any](): (U8 | String) => \"d\"\n"
    "trait T1\n"
    "type Isect is (T0 ref & T1 ref)\n"
    "type Alias is Isect\n"
    "class D is (T0 & T1)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: (T0 ref & T1 ref) = D\n"
    "    let x: U8 = r.get[Cell[Foo ref] ref]()\n"
    "    let b: (T0 box & T1 box) = r\n"
    "    let y: U8 = b.get[Cell[Foo box] ref]()\n"
    "    let q: Alias = r\n"
    "    let z: U8 = q.get[Cell[Foo ref] ref]()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, GuardThatMentionsThisIsDecidedForTypeParameterInUnion)
{
  // The call uses the one capability that the whole union has.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "trait T0\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "    => 1\n"
    "  fun box get[X: Any #any](): (U8 | String) => \"d\"\n"
    "trait T1\n"
    "class C\n"
    "  fun box get[X: Any #any](): U8 => 2\n"
    "class D is (T0 & T1)\n"
    "primitive G[T: (T0 ref & T1 ref)]\n"
    "  fun g(x: (T | C ref)): U8 => x.get[Cell[Foo ref] ref]()\n"
    "actor Main\n"
    "  new create(env: Env) => G[D ref].g(D)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, CallOnNarrowedTypeParameterNeedsPartialSpecializationsMark)
{
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class D\n"
    "  fun box get[X: Any #any]() ? => error\n"
    "  fun box get[X: Any #any]() iftype X <: Cell[this->Foo ref] ref ? =>\n"
    "    error\n"
    "  fun box get[X: Any #any]() iftype X <: Any ref => None\n"
    "primitive G\n"
    "  fun g[T: Any #any](x: T) ? =>\n"
    "    iftype T <: D #read then x.get[Cell[Foo ref] ref]() end\n"
    "    error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try G.g[D ref](D)? end\n";

  TEST_ERROR(src, "a question mark is required after this call");
}

TEST_F(IftypeTest, GuardsThatNameEachOtherCompileInReasonableTime)
{
  // The check of one of these guards compares each method's guards again, one
  // level deeper. Without LOOKUP_WORK_LIMIT, this takes minutes.
  const char* src =
    "interface box I[A: Any #any]\n"
    "  fun box f0[M: Any #any](): Any val\n"
    "  fun box f0[M: Any #any](): U8 iftype A <: I[M] #any\n"
    "  fun box f1[M: Any #any](): Any val\n"
    "  fun box f1[M: Any #any](): U8 iftype M <: I[A] #any\n"
    "class K[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box f0[M: Any #any](): Any val => None\n"
    "  fun box f0[M: Any #any](): U8 iftype A <: I[M] #any => 1\n"
    "  fun box f1[M: Any #any](): Any val => None\n"
    "  fun box f1[M: Any #any](): U8 iftype M <: I[A] #any => 1\n"
    "primitive G\n"
    "  fun a[B: Any #any]() =>\n"
    "    let x: Any val = K[K[B] ref].f0[K[B] ref]()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE_WORK(src, 700000);
}

TEST_F(IftypeTest, LongCheckDecidesGuardWithoutTypeParameters)
{
  std::string src = ring_of_types(20) +
    "class X[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f(): U8 iftype A <: J0 ref => 1\n"
    "  fun f(): (U8 | String) => \"default\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = X[K0 ref].f()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, GuardThatMentionsThisIsUndecidedForFieldOfThis)
{
  // In go, `this` can be a Bar ref, a Bar val or a Bar box, so the first guard
  // of f can hold or not. The second always holds.
  const char* types =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "class Foo\n"
    "  new create() => None\n"
    "class Cell[T: Any #any]\n"
    "  new create() => None\n"
    "class C[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box f(): (U8 | String) => \"default\"\n"
    "  fun box f(): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
    "  fun box f(): String iftype A <: Any ref => \"\"\n"
    "class Bar\n"
    "  let c: C[Cell[Foo ref] ref] ref = C[Cell[Foo ref] ref]\n"
    "  let d: C[Cell[Foo val] ref] ref = C[Cell[Foo val] ref]\n"
    "  new create() => None\n";

  for(const char* field: {"c", "d"})
  {
    for(const char* type: {"U8", "String"})
    {
      std::string src = std::string(types) +
        "  fun box go(): " + type + " => " + field + ".f()\n";
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(IftypeTest, LongCheckNextToOpenClauseIsDecided)
{
  // K0 is a J0 and isn't a Long. That decides both guards, whatever M is, and
  // in whatever order they list their clauses.
  std::string types = ring_of_types(20) +
    "interface Long\n"
    "  fun a(): J1\n"
    "  fun c()\n";

  const char* guards[][2] =
  {
    {"A <: J0 ref and A <: Long ref and M <: U8",
      "A <: J0 ref or A <: Array[M] ref"},
    {"M <: U8 and A <: Long ref and A <: J0 ref",
      "A <: Array[M] ref or A <: J0 ref"}
  };

  for(auto& guard: guards)
  {
    std::string src = types +
      "class X[A: Any #any]\n"
      "  new create() => None\n"
      "  fun f[M: Any val](): (U8 | String) => \"default\"\n"
      "  fun f[M: Any val](): (U8 | String) iftype " + guard[0] + " => \"\"\n"
      "  fun f[M: Any val](): U8 iftype A <: Any ref => 1\n"
      "  fun g[M: Any val](): (U8 | String) => \"default\"\n"
      "  fun g[M: Any val](): U8 iftype " + guard[1] + " => 1\n"
      "primitive G\n"
      "  fun f[M: Any val](): U8 => X[K0 ref].f[M]()\n"
      "  fun g[M: Any val](): U8 => X[K0 ref].g[M]()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G.f[U16]()\n"
      "    G.g[U16]()\n";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, ClauseThatMentionsThisDoesntHideTheOthers)
{
  // The receiver is a type parameter with two capabilities, so nothing is known
  // about a clause that mentions `this`. The other clause decides the guard.
  const char* guards[][2] =
  {
    {"A <: Cell[this->Foo ref] ref or A <: Foo ref",
      "A <: Cell[this->Foo ref] ref and A <: Cell[Foo ref] ref"},
    {"A <: Foo ref or A <: Cell[this->Foo ref] ref",
      "A <: Cell[Foo ref] ref and A <: Cell[this->Foo ref] ref"}
  };

  for(auto& guard: guards)
  {
    std::string src = std::string(
      "class Foo\n"
      "  new create() => None\n"
      "class Cell[T: Any #any]\n"
      "class C[A: Any #any]\n"
      "  new create() => None\n"
      "  fun box f(): (U8 | String) => \"default\"\n"
      "  fun box f(): U8 iftype ") + guard[0] + " => 1\n"
      "  fun box g(): (U8 | String) => \"default\"\n"
      "  fun box g(): (U8 | String) iftype " + guard[1] + " => \"\"\n"
      "  fun box g(): U8 iftype A <: Any ref => 1\n"
      "primitive G[T: (C[Foo ref] ref | C[Foo ref] val)]\n"
      "  fun f(c: T): U8 => c.f()\n"
      "  fun g(c: T): U8 => c.g()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[C[Foo ref] ref].f(C[Foo ref])\n"
      "    G[C[Foo ref] ref].g(C[Foo ref])\n";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, GuardWithManyPartsIsDecided)
{
  // This is more than GUARD_PARTS_LIMIT (guard.c), where guard_eval gives up.
  std::string src = "primitive T0\n";
  std::string members = "T0";

  for(int i = 1; i <= 300; i++)
  {
    std::string name = "T" + std::to_string(i);
    src += "primitive " + name + "\n";
    members += " | " + name;
  }

  src += "type All is (" + members + ")\n"
    "class C[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f(): (U8 | String) => \"default\"\n"
    "  fun f(): U8 iftype A <: Any val => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = C[All].f()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, GuardOnVeryLargeTypeCompilesInReasonableTime)
{
  // T20 has about a million parts, and M4 and R4 have 256 members each, in
  // another order. Nothing calls G.a. If an evaluation goes on after
  // LOOKUP_WORK_LIMIT, or doesn't count the work of splitting the types, this
  // takes minutes.
  std::string src = "type T1[A: Any #any] is (A, U8)\n";

  for(int i = 2; i <= 20; i++)
  {
    std::string prev = "T" + std::to_string(i - 1) + "[A]";
    src += "type T" + std::to_string(i) + "[A: Any #any] is (" + prev + ", " +
      prev + ")\n";
  }

  src +=
    "primitive K1[A: Any val]\n"
    "primitive K2[A: Any val]\n"
    "primitive K3[A: Any val]\n"
    "primitive K4[A: Any val]\n"
    "type M1[A: Any val] is (K1[A] | K2[A] | K3[A] | K4[A])\n"
    "type R1[A: Any val] is (K4[A] | K3[A] | K2[A] | K1[A])\n";

  for(int i = 2; i <= 4; i++)
  {
    std::string n = std::to_string(i);
    std::string m = "M" + std::to_string(i - 1);
    std::string r = "R" + std::to_string(i - 1);
    src += "type M" + n + "[A: Any val] is (" + m + "[K1[A]] | " + m +
      "[K2[A]] | " + m + "[K3[A]] | " + m + "[K4[A]])\n"
      "type R" + n + "[A: Any val] is (" + r + "[K4[A]] | " + r +
      "[K3[A]] | " + r + "[K2[A]] | " + r + "[K1[A]])\n";
  }

  src +=
    "primitive P\n"
    "  fun f[A: Any #any](): (U8 | String) => \"default\"\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any val => 1\n"
    "  fun g[A: Any val](): (U8 | String) => \"default\"\n"
    "  fun g[A: Any val](): U8 iftype A <: R4[U8] => 1\n"
    "primitive G\n"
    "  fun a[M: Any val]() =>\n"
    "    P.f[T20[U8]]()\n"
    "    P.f[T20[M]]()\n";

  for(int i = 0; i < 40; i++)
    src += "    P.g[M4[M]]()\n";

  src +=
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE_WORK(src.c_str(), 40000000);
}

TEST_F(IftypeTest, LongCheckAfterFalseGuardCompilesInReasonableTime)
{
  // The first guard is false, but not because of the receiver's type arguments
  // alone. The second takes a very long check. Nothing calls G.a, so only the
  // call evaluates it.
  const char* types =
    "interface box I[A: Any #any]\n"
    "  fun box f0[M: Any #any](): Any val\n"
    "  fun box f0[M: Any #any](): U8 iftype A <: I[M] #any\n"
    "  fun box f1[M: Any #any](): Any val\n"
    "  fun box f1[M: Any #any](): U8 iftype M <: I[A] #any\n"
    "class K[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box f0[M: Any #any](): Any val => None\n"
    "  fun box f0[M: Any #any](): U8 iftype A <: I[M] #any => 1\n"
    "  fun box f1[M: Any #any](): Any val => None\n"
    "  fun box f1[M: Any #any](): U8 iftype M <: I[A] #any => 1\n"
    "class L\n"
    "  new create() => None\n"
    "class X[A: Any #any, B: Any #any]\n"
    "  new create() => None\n"
    "  fun f[M: Any #any](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any #any](): U8 iftype M <: U8 => 1\n"
    "  fun f[M: Any #any](): (U8 | String) iftype A <: I[B] #any => 2\n"
    "  fun g(): (U8 | String) => \"default\"\n"
    "  fun g(): U8 iftype A <: Array[this->L ref] ref => 1\n"
    "  fun g(): (U8 | String) iftype A <: I[B] #any => 2\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun a() =>\n";

  for(const char* call: {"f[U16]()", "g()"})
  {
    std::string src = types;

    for(int i = 0; i < 4; i++)
      src += std::string("    X[K[K[K[L ref] ref] ref] ref, "
        "K[K[L ref] ref] ref].") + call + "\n";

    TearDown();
    SetUp();
    TEST_COMPILE_WORK(src.c_str(), 2500000);
  }
}

TEST_F(IftypeTest, LongCheckAfterGuardThatReceiverMakesFalseIsDecided)
{
  // The receiver's type arguments make the first guard false, whatever M is.
  // The second depends only on them, so its check has no limit.
  std::string src = ring_of_types(33) +
    "class X[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any val](): U8 iftype M <: String and A <: String => 1\n"
    "  fun f[M: Any val](): U8 iftype A <: J0 ref => 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = X[K0 ref].f[U8]()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, CapabilitiesOfConstraintDoNotCountAsWorkOfOneCheck)
{
  // The guard compares two generic methods, and needs the capabilities that the
  // constraint of X allows. To find those takes more work than
  // LOOKUP_WORK_LIMIT. The last line needs them for the same type arguments.
  // Each of the two calls to m has to give a U8, whether or not it's the first
  // one.
  const char* src =
    "type D4[A: Any #any] is (((A, A), (A, A)), ((A, A), (A, A)))\n"
    "type D[A: Any #any] is D4[D4[D4[D4[A]]]]\n"
    "interface Big\n"
    "  fun big(w: D[U8], x: D[U16], y: D[U32], z: D[U64]): None\n"
    "class iso Foo\n"
    "  new iso create() => None\n"
    "  fun big(w: D[(U8 | None)], x: D[(U16 | None)], y: D[(U32 | None)],\n"
    "    z: D[(U64 | None)]): None => None\n"
    "class Cell[T: Any #any]\n"
    "  new tag create() => None\n"
    "interface Sub[A: Any #any]\n"
    "  fun f[X: (A & Big #any)](b: Cell[X iso] tag): U8\n"
    "class C[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f[X: (A & Big #any)](b: Cell[X iso] tag): U8 => 7\n"
    "primitive P\n"
    "  fun m[B: Any #any](): (U8 | String) => \"default\"\n"
    "  fun m[B: Any #any](): U8 iftype B <: Sub[Foo iso] ref => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = P.m[C[Foo iso] ref]()\n"
    "    let y: U8 = P.m[C[Foo iso] ref]()\n"
    "    C[Foo iso].f[Foo iso](Cell[Foo iso])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ClauseAfterFalseClauseOfAndIsNotEvaluatedForReach)
{
  // The clause about A takes a long check. No result needs it, and the call
  // itself has a limit there, because the guard before it depends on the call.
  std::string types = ring_of_types(40) +
    "class X[A: Any ref]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any val](): U8 iftype M <: U16 => 1\n"
    "  fun f[M: Any val](): U8 iftype M <: U8 and A <: J0 ref => 2\n"
    "class Y\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): (U8 | String) => \"default\"\n";

  const char* mains[] = {
    "class F\n"
    "  new create() => None\n"
    "  fun _final() => X[K0 ref].f[U32]()\n"
    "actor Main\n"
    "  new create(env: Env) => F\n",

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: (X[K0 ref] | Y) = X[K0 ref]\n"
    "    u.f[U32]()\n"
  };

  for(size_t i = 0; i < 2; i++)
  {
    TearDown();
    SetUp();
    std::string src = types + mains[i];
    size_t before = subtype_work_count();
    subtype_count_work(true);
    DO(test_compile(src.c_str(), "reach"));
    subtype_count_work(false);
    ASSERT_LT(subtype_work_count() - before, 1000000u);
  }
}

TEST_F(IftypeTest, LongClausesShareTheWorkLimit)
{
  // Each clause takes a long check. LOOKUP_WORK_LIMIT is for all clauses of one
  // lookup together.
  std::string src = ring_of_types(40) +
    "primitive P\n"
    "  fun f[M: Any ref](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any ref](): U8 iftype M <: J0 ref";

  for(int i = 1; i < 40; i++)
    src += " or M <: J" + std::to_string(i) + " ref";

  src +=
    " => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun a() => P.f[K0 ref]()\n";

  // The compiler looks up the method more than once for a call.
  TEST_COMPILE_WORK(src.c_str(), 60000000);
}

TEST_F(IftypeTest, ResultAfterTheWorkLimitIsNotUsed)
{
  // All members but the last match the guard. The work can run out at the end
  // of any of them, and then the last one isn't checked.
  const char* params[] = {"a", "b", "c", "d", "e", "f", "g", "h"};
  std::string sigs;
  std::string methods;

  for(const char* p: params)
  {
    sigs += std::string("  fun ") + p + "(x: T): T\n";
    methods += std::string("  fun ") + p + "(x: T): T => x\n";
  }

  const int first = 72;
  const int last = 128;

  for(int count = first; count <= last; count += 8)
  {
    SCOPED_TRACE(count);
    std::string src = "interface val I[T: Any val]\n" + sigs;
    std::string members;

    for(int i = 0; i < count; i++)
    {
      std::string name = "C" + std::to_string(i);
      src += "class val " + name + "[T: Any val]\n" + methods;
      members += name + "[T] val | ";
    }

    src +=
      "class val Bad[T: Any val]\n"
      "primitive P\n"
      "  fun f[M: Any val, N: Any val](): (U8 | String) => \"default\"\n"
      "  fun f[M: Any val, N: Any val](): U8 iftype M <: I[N] val => 1\n"
      "primitive G\n"
      "  fun a[T: Any val](): U8 => P.f[(" + members + "Bad[T] val), T]()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "function body isn't the result type");

    // Without Bad, the guard holds. The smallest count shows that the work is
    // enough for that many members, and the largest that it can run out.
    src.replace(src.find("Bad[T] val), T]"), 15, "C0[T] val), T]");
    TearDown();
    SetUp();

    if(count == first)
    {
      TEST_COMPILE(src.c_str());
    } else if(count == last) {
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(IftypeTest, FirstFalseClauseOfAndDecides)
{
  // N's clause depends on the call too, but it isn't needed. It would take all
  // the work that LOOKUP_WORK_LIMIT allows, and the next guard needs some.
  std::string src = ring_of_types(33) +
    "primitive P\n"
    "  fun f[M: Any val, N: Any ref](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any val, N: Any ref](): String iftype M <: U8 and\n"
    "    N <: J0 ref => \"\"\n"
    "  fun f[M: Any val, N: Any ref](): U8 iftype M <: String => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = P.f[String, K0 ref]()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, ClauseThatMentionsThisNextToOpenClauseIsUndecided)
{
  // `this` in `x.o.d.get` is `box` for `T = ref`/`box` and `val` for `T = val`.
  // With `X = Cell[Foo box] ref`, `X <: Cell[this->Foo ref] ref` holds for
  // `T = ref`/`box` and fails for `T = val`, so it is undecided next to the
  // open `Y <: HasA ref` clause. With `X = Cell[Foo ref] ref`, `this` is never
  // `ref`, so the first guard is provably false and `String` is decided.
  struct { const char* guard; const char* x_cap; const char* result;
    bool decided; } cases[] =
  {
    {"X <: Cell[this->Foo ref] ref and Y <: HasA ref", "box", "String", false},
    {"Y <: HasA ref and X <: Cell[this->Foo ref] ref", "box", "String", false},
    {"Y <: HasA ref and X <: Cell[this->Foo ref] ref", "box", "U8", false},
    {"Y <: HasA ref", "box", "U8", true},
    {"X <: Cell[this->Foo ref] ref and Y <: HasA ref", "ref", "String", true},
    {"Y <: HasA ref and X <: Cell[this->Foo ref] ref", "ref", "U8", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.guard) + " [" + c.x_cap + "] -> " + c.result);
    std::string src = std::string(
      "interface HasA\n"
      "  fun a(): U8\n"
      "class E[T: Any val]\n"
      "  fun a(): U8 => 1\n"
      "class Foo\n"
      "class Cell[T: Any #any]\n"
      "class D\n"
      "  new create() => None\n"
      "  fun box get[X: Any #any, Y: Any #any](): U8 iftype ") + c.guard +
      " => 1\n"
      "  fun box get[X: Any #any, Y: Any #any](): String iftype X <: Any ref\n"
      "    => \"s\"\n"
      "  fun box get[X: Any #any, Y: Any #any](): (U8 | String) => \"d\"\n"
      "class O\n"
      "  let d: D ref\n"
      "  new create(d': D ref) => d = d'\n"
      "class Q\n"
      "  let o: O trn\n"
      "  new create(o': O trn) => o = consume o'\n"
      "primitive G\n"
      "  fun g[U: Any val, T: Q #read](x: T): " + c.result + " =>\n"
      "    x.o.d.get[Cell[Foo " + c.x_cap + "] ref, E[U] ref]()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    TearDown();
    SetUp();

    if(c.decided)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(IftypeTest, LargeAliasInOpenClauseCompilesInReasonableTime)
{
  // D12 stands for a type with thousands of parts. The compiler can have to
  // unfold it to find out if a clause is open, and again to evaluate each open
  // clause. LOOKUP_WORK_LIMIT is for that too, or these calls take a minute.
  std::string src =
    "class Cell[A: Any #any]\n"
    "class P2[A: Any #any, B: Any #any]\n"
    "type D0[X: Any #any] is Cell[X] ref\n";

  for(int i = 1; i <= 12; i++)
    src += "type D" + std::to_string(i) + "[X: Any #any] is D" +
      std::to_string(i - 1) + "[P2[X, X] ref]\n";

  for(int i = 0; i < 30; i++)
    src += "interface X" + std::to_string(i) + "\n  fun x" +
      std::to_string(i) + "()\n";

  src +=
    "primitive P\n"
    "  fun f[M: Any #any](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any #any](): U8 iftype M <: X0 ref";

  for(int i = 1; i < 30; i++)
    src += " or M <: X" + std::to_string(i) + " ref";

  src +=
    " => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive K\n"
    "  fun go[T: Any #any]() =>\n";

  for(int i = 0; i < 6; i++)
    src += "    P.f[D12[T]]()\n    P.f[Cell[D12[T]] ref]()\n";

  TEST_COMPILE_WORK(src.c_str(), 20000000);
}

TEST_F(IftypeTest, GuardWithUnionsInManyMethodsIsWithinTheWorkLimit)
{
  // To fill in the type arguments of each method, ponyc compares each member of
  // one union with each member of the other.
  std::string src;
  std::string args;

  for(const char* arg : {"P", "Q"})
  {
    args += args.empty() ? "(" : "), (";

    for(int i = 0; i < 20; i++)
    {
      std::string name = arg + std::to_string(i);
      src += "primitive " + name + "\n";
      args += ((i == 0) ? "" : " | ") + name;
    }
  }

  std::string c, i;

  for(int n = 0; n < 40; n++)
  {
    std::string m = "  fun m" + std::to_string(n) + "(): ";
    c += m + "(A | B) => m" + std::to_string(n) + "()\n";
    i += m + "Any val\n";
  }

  src +=
    "class C[A: Any val, B: Any val]\n" + c +
    "interface I\n" + i +
    "primitive X\n"
    "  fun f[M: Any #any](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any #any](): U8 iftype M <: I ref => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = X.f[C[" + args + ")] ref]()\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, SearchForUnsatisfiableConstraintSharesTheWorkLimit)
{
  // T is an intersection of unions, so to show that no T can satisfy a clause
  // of the guard takes a long search. That has to stop when the work of the
  // lookup runs out. `max_work` is more than the lookups of the call need, and
  // less than they need if the search doesn't stop.
  struct
  {
    int unions;
    int types;
    int clauses;
    size_t max_work;
  } cases[] =
  {
    // One long search.
    {8, 8, 1, 450000},

    // Many short ones.
    {40, 1, 40, 450000}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class val K[Z: Any tag]\n"
      "primitive M\n"
      "  fun f[X: Any val](): U8 => 0\n"
      "  fun f[X: Any val](): U8 iftype ";
    std::string interfaces;

    for(int i = 0; i < c.clauses; i++)
    {
      std::string n = std::to_string(i);
      src += ((i == 0) ? "X <: H" : " or X <: H") + n + " val";
      interfaces += "interface H" + n + "\n  fun h" + n + "(): USize\n";
    }

    src += " => 1\n";
    std::string constraint;
    int count = 0;

    for(int i = 0; i < c.unions; i++)
    {
      constraint += (i == 0) ? "(" : " & (";

      for(int j = 0; j < 2; j++)
      {
        constraint += (j == 0) ? "K[(S" : " | K[(S";

        for(int k = 0; k < c.types; k++, count++)
        {
          std::string n = std::to_string(count);
          interfaces += "interface tag G" + n + "\n  fun tag g" + n +
            "(): U8\n";
          constraint += " | G" + n;
        }

        constraint += ")]";
      }

      constraint += ")";
    }

    src += interfaces +
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "class C[S: Any tag, T: (" + constraint + ")]\n"
      "  fun g(): U8 => ";

    size_t work[2];

    for(int i = 0; i < 2; i++)
    {
      std::string program = src + ((i == 0) ? "0\n" : "M.f[T]()\n");
      TearDown();
      SetUp();
      size_t before = subtype_work_count();
      subtype_count_work(true);
      TEST_COMPILE(program.c_str());
      subtype_count_work(false);
      work[i] = subtype_work_count() - before;
    }

    EXPECT_LT(work[1] - work[0], c.max_work);
  }
}

TEST_F(IftypeTest, AliasesInAConstraintShareTheWorkLimit)
{
  const std::string method =
    "primitive M\n"
    "  fun f[X: Any #any](): (U8 | None) => None\n"
    "  fun f[X: Any #any](): U8 iftype X <: Any val => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  // A18 stands for a type with 2^18 parts.
  std::string doubled =
    "class Pair[A: Any #any, B: Any #any]\n"
    "type A0 is Pair[U8, U8]\n";

  for(int i = 1; i <= 18; i++)
  {
    std::string prev = std::to_string(i - 1);
    doubled += "type A" + std::to_string(i) + " is Pair[A" + prev + ", A" +
      prev + "]\n";
  }

  doubled += method +
    "  fun g[T: A18 #read](): (U8 | None) => M.f[T]()\n";
  TEST_COMPILE_WORK(doubled.c_str(), 700000);

  // Unfolding P gives P with its type arguments in 7! different orders.
  std::string orders =
    "class Pair[A: Any #any, B: Any #any]\n"
    "type P[A: Any #any, B: Any #any, C: Any #any, D: Any #any,\n"
    "  E: Any #any, F: Any #any, G: Any #any] is\n"
    "  (None | Pair[P[B, A, C, D, E, F, G], P[B, C, D, E, F, G, A]])\n" +
    method +
    "  fun g[A: Any #any, B: Any #any, C: Any #any, D: Any #any,\n"
    "    E: Any #any, F: Any #any, G: Any #any](): (U8 | None) =>\n"
    "    M.f[P[A, B, C, D, E, F, G]]()\n";
  TearDown();
  SetUp();
  TEST_COMPILE_WORK(orders.c_str(), 700000);
}

TEST_F(IftypeTest, SplitOfAGuardStopsWhenTheWorkRunsOut)
{
  // Each member of R gives a clause with a copy of the tuple.
  std::string src;
  std::string members = "Part0";
  std::string elements = "A";

  for(int i = 0; i < 600; i++)
  {
    std::string n = std::to_string(i);
    src += "interface Part" + n + "\n  fun m" + n + "(): U8\n";

    if(i > 0)
      members += " & Part" + n;
  }

  for(int i = 0; i < 350; i++)
    elements += ", U8";

  src +=
    "type R is (" + members + ")\n"
    "type Big[A] is (" + elements + ")\n"
    "primitive M\n"
    "  fun f[T](): (U8 | String) => 0\n"
    "  fun f[T](): U8 iftype T <: R => 1\n"
    "class C[A]\n"
    "  fun g() => M.f[Big[A]]()\n"
    "actor Main\n"
    "  new create(env: Env) => C[U8].g()\n";

  size_t before = subtype_work_count();
  TEST_COMPILE_WORK(src.c_str(), 700000);

  // The copies count as work. Otherwise the split wouldn't stop.
  ASSERT_GT(subtype_work_count() - before, (size_t)200000);
}

TEST_F(IftypeTest, CheckOfEightTypesThatNameEachOtherIsDecided)
{
  // A check of a ring of types takes much more work with each type. This one is
  // small enough for LOOKUP_WORK_LIMIT.
  std::string src = ring_of_types(8) +
    "class X\n"
    "  new create() => None\n"
    "  fun f[M: Any #any](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any #any](): U8 iftype M <: J0 ref => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = X.f[K0 ref]()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, LongCheckNextToCapabilityThatDecides)
{
  // The capability of W[T] ref decides the first clause, whatever T is. The
  // second clause takes a long check.
  std::string src = ring_of_types(33) +
    "interface E[T: Any #any]\n"
    "interface L\n"
    "  fun c(): J0\n"
    "class W[T: Any #any]\n"
    "  new create() => None\n"
    "  fun c(): K0 => K0\n"
    "class X[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any val](): U8 iftype A <: Any ref or\n"
    "    A <: (E[M] ref & L ref) => 1\n"
    "primitive G\n"
    "  fun f[T: Any val](): U8 => X[W[T] ref].f[T]()\n"
    "actor Main\n"
    "  new create(env: Env) => G.f[U8]()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, LongCheckNextToThisIsLeftToReach)
{
  // K0 is a J0, whatever `this` is, but that takes a long check. The call has
  // the default method's type, and the specialization runs.
  std::string src = ring_of_types(20) +
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class X[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box f(): (U8 | String) => \"default\"\n"
    "  fun box f(): U8 iftype A <: (Cell[this->Foo ref] ref | J0 ref) => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  std::string good = src + "    let x: (U8 | String) = X[K0 ref].f()\n";
  TEST_COMPILE(good.c_str());

  std::string bad = src + "    let x: U8 = X[K0 ref].f()\n";
  TEST_ERROR(bad.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, LongCheckOfMethodTypeArgumentIsLeftToReach)
{
  // The call has the default method's type, and the specialization runs.
  std::string src = ring_of_types(20) +
    "class X\n"
    "  new create() => None\n"
    "  fun f[M: Any #any](): (U8 | String) => \"default\"\n"
    "  fun f[M: Any #any](): U8 iftype M <: J0 ref => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  std::string good = src + "    let x: (U8 | String) = X.f[K0 ref]()\n";
  TEST_COMPILE(good.c_str());

  std::string bad = src + "    let x: U8 = X.f[K0 ref]()\n";
  TEST_ERROR(bad.c_str(), "right side must be a subtype of left side");
}

TEST_F(IftypeTest, GuardThatOnlyReachDecidesCompilesInReasonableTime)
{
  // Nothing at the call is generic, and nothing calls G.a. Without
  // LOOKUP_WORK_LIMIT, this takes minutes.
  const char* src =
    "interface box I[A: Any #any]\n"
    "  fun box f0[M: Any #any](): Any val\n"
    "  fun box f0[M: Any #any](): U8 iftype A <: I[M] #any\n"
    "  fun box f1[M: Any #any](): Any val\n"
    "  fun box f1[M: Any #any](): U8 iftype M <: I[A] #any\n"
    "class K[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box f0[M: Any #any](): Any val => None\n"
    "  fun box f0[M: Any #any](): U8 iftype A <: I[M] #any => 1\n"
    "  fun box f1[M: Any #any](): Any val => None\n"
    "  fun box f1[M: Any #any](): U8 iftype M <: I[A] #any => 1\n"
    "class L\n"
    "  new create() => None\n"
    "primitive G\n"
    "  fun a() =>\n"
    "    let x: Any val = K[K[K[L] ref] ref].f0[K[K[L] ref] ref]()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE_WORK(src, 700000);
}

TEST_F(IftypeTest, LongCheckInGuardWithTypeParameterDoesntStopReach)
{
  // The reach pass looks up `f` before it knows M, so that lookup can stop at
  // LOOKUP_WORK_LIMIT. Then it needs the check without a limit.
  std::string src = ring_of_types(33) +
    "class X[A: Any #any]\n"
    "  new create() => None\n"
    "  fun f[M: Any val](): String iftype M <: U8 and A <: J0 ref => \"\"\n"
    "  fun f[M: Any val](): String => \"default\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    X[K0 ref].f[U8]()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(IftypeTest, LongCheckInReachAgreesWithCallOnUnion)
{
  // At the call, the constraint of T proves the guard at once. In the reach
  // pass, T is a K0, and the same guard needs more than LOOKUP_WORK_LIMIT. The
  // reach pass keeps the answer once it has one, so each call is in a program
  // of its own, and looks up the method for a box receiver first.
  std::string types = ring_of_types(20);

  for(const char* name: {"X", "Y"})
  {
    types += std::string("class ") + name + "[A: Any #any]\n"
      "  new create() => None\n"
      "  fun f(): (U8 | String) => \"default\"\n"
      "  fun f(): U8 iftype A <: J0 ref => 1\n"
      "  fun g[M: Any #any](): (U8 | String) => \"default\"\n"
      "  fun g[M: Any #any](): U8 iftype M <: J0 ref => 1\n";
  }

  std::string of_class = types +
    "primitive G\n"
    "  fun f[T: J0 ref](u: (X[T] box | Y[T] box)): U8 => u.f()\n"
    "actor Main\n"
    "  new create(env: Env) => G.f[K0 ref](Y[K0 ref])\n";
  TEST_COMPILE(of_class.c_str());

  std::string of_method = types +
    "primitive G\n"
    "  fun g[T: J0 ref](u: (X[U8] box | Y[U8] box)): U8 => u.g[T]()\n"
    "actor Main\n"
    "  new create(env: Env) => G.g[K0 ref](Y[U8])\n";
  TEST_COMPILE(of_method.c_str());
}

TEST_F(IftypeTest, ActorCallsSelectSpecialization)
{
  // Only the specializations take a second argument that can be left out.
  std::string src =
    "actor A\n"
    "  new create[M: Any val](x: M, y: U8) => None\n"
    "  new create[M: Any val](x: M, y: U8 = 1) iftype M <: U8 => None\n"
    "  be b[M: Any val](x: M, y: U8) => None\n"
    "  be b[M: Any val](x: M, y: U8 = 1) iftype M <: U8 => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  for(const char* call : {"A.create[MM](1)", "A.create(MM(1))",
    "A.create[U8](1).b[MM](1)", "A.create[U8](1).b(MM(1))"})
  {
    SCOPED_TRACE(call);

    for(const char* type : {"U8", "U16"})
    {
      std::string program = src + "    " + call + "\n";
      program.replace(program.find("MM"), 2, type);
      TearDown();
      SetUp();

      if(strcmp(type, "U8") == 0)
      {
        TEST_COMPILE(program.c_str());
      } else {
        TEST_ERROR(program.c_str(), "not enough arguments");
      }
    }
  }
}

// The narrowed constraint of S is an intersection.
TEST_F(IftypeTest, GuardThatMentionsThisIsDecidedForNarrowedTypeParameter)
{
  // S is a ref in the branch, so the guard holds.
  std::string src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box get(): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
    "  fun box get(): (U8 | String) => \"d\"\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n"
    "  fun a[S: C[Cell[Foo ref] ref] #any](s: S): U8 =>\n"
    "    iftype S <: C[Cell[Foo ref] ref] ref then\n";

  std::string direct = src + "      s.get()\n    else 0 end\n";
  TEST_COMPILE(direct.c_str());

  // S can also be a val or a box here, and then the guard is false.
  std::string open = src;
  std::string narrowed = "ref then";
  open.replace(open.rfind(narrowed), narrowed.size(), "#read then");
  open += "      s.get()\n    else 0 end\n";

  TearDown();
  SetUp();
  TEST_ERROR(open.c_str(), "function body isn't the result type");
}

// The members of the constraint can have other capabilities than the object,
// but the object can have only one.
TEST_F(IftypeTest, GuardThatMentionsThisIsDecidedForConstraintWithOneCapability)
{
  const char* types =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box get(): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
    "  fun box get(): (U8 | String) => \"d\"\n"
    "class D[A: Any #any]\n"
    "  new create() => None\n"
    "  fun box get(): U8 iftype A <: Cell[this->Foo ref] ref => 1\n"
    "  fun box get(): (U8 | String) => \"d\"\n"
    "trait T1\n"
    "type Id[A: Any #any] is A\n"
    "type Both is (C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] val)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  struct { const char* constraint; const char* receiver; bool decided; } cases[] =
  {
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] ref)", "S", true},
    {"(C[Cell[Foo val] ref] val | D[Cell[Foo val] ref] val)", "S", true},
    {"(C[Cell[Foo ref] ref] #any & T1 ref)", "S!", true},
    {"(C[Cell[Foo ref] ref] #read & T1 ref)", "S", true},
    {"(T1 ref & C[Cell[Foo ref] ref] #read)", "S", true},
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] ref)", "ref->S", true},
    {"(C[Cell[Foo val] ref] ref | D[Cell[Foo val] ref] ref)", "val->S", true},
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] ref)", "Id[S]", true},
    {"(C[Cell[Foo box] ref] trn | D[Cell[Foo box] ref] trn)", "Id[S]!", true},

    // The guard is false for the second member.
    {"(C[Cell[Foo ref] ref] ref | C[Cell[Foo ref] val] ref)", "S", false},
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo val] ref] ref)", "S", false},

    // The guard is false for the capability that the object has.
    {"(C[Cell[Foo ref] ref] val | D[Cell[Foo ref] ref] val)", "S", false},
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] ref)", "val->S", false},
    {"(C[Cell[Foo ref] ref] #read & T1 val)", "S", false},

    // The object can have several capabilities.
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] val)", "S", false},
    {"(C[Cell[Foo ref] ref] #read & T1 #read)", "S", false},
    {"(C[Cell[Foo ref] ref] ref | D[Cell[Foo ref] ref] val)", "Id[S]", false},

    // The object is a C or a D, and the alias has no capability.
    {"Any #any", "Both", false}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.receiver) + ": " + c.constraint);
    std::string src = std::string(types) + "primitive P[S: " + c.constraint +
      "]\n  fun f(s: " + c.receiver + "): U8 => s.get()\n";

    if(c.decided)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }

    TearDown();
    SetUp();
  }
}

TEST_F(IftypeTest, GuardThatMentionsThisIsUndecidedForBoundOfThis)
{
  // An O trn seen through `T: Q #read` dispatches `this` in `x.o.d.get` as
  // `box` (for `T = ref`/`box`) or `val` (for `T = val`), never `ref`.
  // `Cell[Foo box] ref` and `Cell[Foo val] ref` are therefore undecided, while
  // `Cell[Foo ref] ref` provably fails the first guard and selects `String`.
  const std::string types =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class D\n"
    "  new create() => None\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "    => 1\n"
    "  fun box get[X: Any #any](): String iftype X <: Any ref => \"s\"\n"
    "  fun box get[X: Any #any](): (U8 | String) => \"d\"\n"
    "class O\n"
    "  let d: D ref\n"
    "  new create(d': D ref) => d = d'\n"
    "class Q\n"
    "  let o: O trn\n"
    "  new create(o': O trn) => o = consume o'\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive G\n"
    "  fun g[T: Q #read](x: T): ";

  for(const char* cap : {"box", "val"})
  {
    for(const char* type : {"U8", "String"})
    {
      std::string src = types + type + " => x.o.d.get[Cell[Foo " + cap +
        "] ref]()\n";
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }
  }

  {
    std::string src = types + "String => x.o.d.get[Cell[Foo ref] ref]()\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  {
    std::string src = types + "U8 => x.o.d.get[Cell[Foo ref] ref]()\n";
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(IftypeTest, RecoveredReceiverNeedsSelectedResultToBeSendable)
{
  const char* types =
    "class B\n"
    "class C\n"
    "  new iso create() => None\n"
    "  fun box wide[M: Any val](): Any tag => B\n"
    "  fun box wide[M: Any val](): B ref iftype M <: U8 => B\n"
    "  fun box narrow[M: Any val](): Any ref => B\n"
    "  fun box narrow[M: Any val](): B iso^ iftype M <: U8 =>\n"
    "    recover iso B end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = C\n";

  std::string bad = std::string(types) + "    let y: Any tag = c.wide[U8]()\n";
  TEST_ERROR(bad.c_str(), "receiver type is not a subtype of target type");
  TearDown();
  SetUp();

  std::string good = std::string(types) +
    "    let y: Any tag = c.narrow[U8]()\n";
  TEST_COMPILE(good.c_str());
}

TEST_F(IftypeTest, OtherClausesDecideGuardThatMentionsThis)
{
  // As in GuardThatMentionsThisIsUndecidedForUnionInConstraint, `this` isn't
  // known for a call on G's `c`. The other clauses are.
  const char* before =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any, B: Any #any]\n"
    "  fun box get(): String\n"
    "    iftype A <: Cell[this->Foo ref] ref ";
  const char* after =
    " => \"s\"\n"
    "  fun box get(): U8 iftype B <: Any val => 1\n"
    "  fun box get(): (U8 | String) => 0\n"
    "type OfRef is C[Cell[Foo ref] ref, Foo val]\n"
    "type OfVal is C[Cell[Foo val] ref, Foo val]\n"
    "primitive G[T: (OfRef ref | OfVal val)]\n"
    "  fun apply(c: T): ";
  const char* main =
    " => c.get()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  struct { const char* clause; const char* result; bool decided; } cases[] =
  {
    // The first guard fails.
    {"and B <: Foo ref", "U8", true},
    // It holds.
    {"or A <: Any ref", "String", true},
    // It depends on `this`.
    {"and B <: Foo val", "String", false},
    {"or A <: Foo val", "U8", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.clause);
    std::string src = std::string(before) + c.clause + after + c.result + main;

    if(c.decided)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "function body isn't the result type");
    }

    TearDown();
    SetUp();
  }
}

TEST_F(IftypeTest, ChainedCallThatDispatchesAsBoxSelectsPartialDefault)
{
  // `this` is a box in a `.>` call on a trn, so the guard doesn't hold.
  const char* types =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any]\n"
    "  new trn create() => None\n"
    "  fun box get() ? => error\n"
    "  fun box get() iftype A <: Cell[this->Foo ref] ref => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  std::string partial = std::string(types) +
    "    try C[Cell[Foo ref] ref].>get()? end\n";
  TEST_COMPILE(partial.c_str());
  TearDown();
  SetUp();

  std::string total = std::string(types) +
    "    try C[Cell[Foo ref] ref].>get() end\n";
  TEST_ERROR(total.c_str(), "a question mark is required after this call");
}

TEST_F(IftypeTest, DefaultThatCanRunMustNotReadConsumedField)
{
  // The compiler checks the methods that a call can run without the capability
  // of its receiver, so a guard that mentions `this` excludes none.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any]\n"
    "  fun box get(m: Main ref): None\n"
    "    iftype A <: Cell[this->Foo ref] ref => None\n"
    "  fun box get(m: Main ref): None => m.s\n"
    "class D[A: Any #any]\n"
    "  fun box get(m: Main ref): None\n"
    "    iftype A <: Cell[this->Foo ref] ref => None\n"
    "  fun box get(m: Main ref): None => m.s\n"
    "actor Main\n"
    "  var s: Foo iso = Foo\n"
    "  new create(env: Env) => go(C[Cell[Foo ref] ref])\n"
    "  fun ref pick(a: Foo iso, n: None): Foo iso^ => consume a\n"
    "  fun ref go(\n"
    "    u: (C[Cell[Foo ref] ref] ref | D[Cell[Foo val] ref] val))\n"
    "  =>\n"
    "    s = pick(consume s, u.get(this))\n";

  TEST_ERROR(src, "can't call 'get' while 's' is consumed");
}

TEST_F(IftypeTest, DefaultThatCanRunMustBeNoAlloc)
{
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C[A: Any #any]\n"
    "  fun \\noalloc\\ box get(): None\n"
    "    iftype A <: Cell[this->Foo ref] ref => None\n"
    "  fun box get(): None => Foo; None\n"
    "class D[A: Any #any]\n"
    "  fun \\noalloc\\ box get(): None\n"
    "    iftype A <: Cell[this->Foo ref] ref => None\n"
    "  fun box get(): None => Foo; None\n"
    "primitive P\n"
    "  fun \\noalloc\\ go(\n"
    "    u: (C[Cell[Foo ref] ref] ref | D[Cell[Foo val] ref] val))\n"
    "  => u.get()\n";

  TEST_ERROR(src, "cannot make a virtual call to a non-'noalloc' method");
}

// An iftype whose subject is constrained by another type parameter, or whose
// supertype is a type parameter, compiles. See ponylang/ponyc#6920.

TEST_F(IftypeTest, SubjectConstrainedByTypeParam)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A: Any val, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 =>\n"
    "    iftype B <: Show val then b.show() else 0 end\n"

    "actor Main\n"
    "  new create(env: Env) => G[Item, Item].f(Item)";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, GuardSubjectConstrainedByTypeParam)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A: Any val, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 iftype B <: Show val => b.show()\n"
    "  fun f(b: B): U8 => 0\n"

    "actor Main\n"
    "  new create(env: Env) => G[Item, Item].f(Item)";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LambdaSubjectConstrainedByTypeParam)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A: Any val, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 =>\n"
    "    {(b': B): U8 =>\n"
    "      iftype B <: Show val then b'.show() else 0 end\n"
    "    }(b)\n"

    "actor Main\n"
    "  new create(env: Env) => G[Item, Item].f(Item)";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, SubjectInConstraintCycle)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A: B, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 =>\n"
    "    iftype B <: Show val then b.show() else 0 end\n"

    "actor Main\n"
    "  new create(env: Env) => G[Item, Item].f(Item)";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, SupertypeIsTypeParam)
{
  const char* src =
    "primitive Item\n"
    "primitive P\n"
    "  fun f[T: Any val, U: Any val](u: U): U32 =>\n"
    "    iftype U <: T then 1 else 0 end\n"

    "actor Main\n"
    "  new create(env: Env) => P.f[Item, Item](Item)";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, SubjectConstrainedByUnconstrainedTypeParam)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive Item\n"
    "  fun show(): U8 => 3\n"
    "class G[A, B: A]\n"
    "  new create() => None\n"
    "  fun f(b: B): U8 =>\n"
    "    iftype B <: Show val then b.show() else 0 end\n"

    "actor Main\n"
    "  new create(env: Env) => G[Item, Item].f(Item)";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, TupleConditionMakesConstraintLoop)
{
  // In the branch, A is narrowed to B and B to A, a loop that constrains
  // nothing, so an A has no `show`.
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive P\n"
    "  fun f[A, B](a: A): U8 =>\n"
    "    iftype (A, B) <: (B, A) then a.show() else 0 end\n";

  TEST_ERROR(src, "couldn't find 'show' in 'A'");
}

TEST_F(IftypeTest, GuardOnATypeParamThatIsAConstraintGivesNoMembers)
{
  // Under the guard, A is narrowed to B, and a B is an A, which has no
  // constraint. So a B has no `show`.
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "primitive P\n"
    "  fun f[A, B: A](b: B): U8 iftype A <: B => b.show()\n"
    "  fun f[A, B: A](b: B): U8 => 0\n";

  TEST_ERROR(src, "couldn't find 'show' in 'A'");
}

// Outside the then branch, a narrowed value's type is the condition's
// supertype, and a type parameter there keeps its own start capability. See
// ponylang/ponyc#8047 and ponylang/ponyc#8053.

TEST_F(IftypeTest, TypeParamSupertypeKeepsAllMembers)
{
  // With R = U = A ref, the value is an A ref, not a B.
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), U: R](u: U): B tag =>\n"
    "    iftype U <: R then u else B end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeKeepsAllMembersOfReadConstraint)
{
  const char* src =
    "class A\n"
    "class C\n"
    "primitive P\n"
    "  fun f[R: (A ref | C box), U: R](u: U): C box =>\n"
    "    iftype U <: R then u else C end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamInSupertypeUnionKeepsAllMembers)
{
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "actor C\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), U: R](u: U): (B tag | C tag) =>\n"
    "    iftype U <: (R | C tag) then u else B end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamInSupertypeIntersectionKeepsAllMembers)
{
  auto program = [](const char* cap)
  {
    return std::string(
      "class A\n"
      "actor B\n"
      "  be go() => None\n"
      "primitive P\n"
      "  fun f[R: (A ref | B tag), U: R](u: U): B tag =>\n"
      "    iftype U <: (R & Any ") + cap + ") then u else B end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
  };

  TEST_ERROR(program("#alias").c_str(), "function body isn't the result type");

  // Only a B tag is left.
  TearDown();
  SetUp();
  TEST_COMPILE(program("tag").c_str());
}

TEST_F(IftypeTest, TypeParamSupertypeKeepsAllMembersThroughNestedIftypes)
{
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), S: (A ref | B tag), U: R](u: U): B tag =>\n"
    "    iftype R <: S then\n"
    "      iftype U <: R then u else B end\n"
    "    else\n"
    "      B\n"
    "    end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, AliasedTypeParamSupertypeStaysAliasedWhenConsumed)
{
  // With R = A iso and U = A tag, `consume u` is still an A tag, not an
  // A iso^.
  const char* src =
    "class A\n"
    "class C\n"
    "primitive P\n"
    "  fun f[R: (A iso | C tag), U: R!](u: U): (A iso^ | C tag) =>\n"
    "    iftype U <: R! then consume u else recover A end end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, AliasedTypeParamInSupertypeUnionStaysAliasedWhenConsumed)
{
  const char* src =
    "class A\n"
    "actor C\n"
    "actor D\n"
    "primitive P\n"
    "  fun f[R: (A iso | C tag), U: (R! | D tag)](u: U):\n"
    "    (A iso^ | C tag | D tag)\n"
    "  =>\n"
    "    iftype U <: (R! | D tag) then consume u else D end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeKeepsAllMembersInBreakValue)
{
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), U: R](u: U): B tag =>\n"
    "    while true do\n"
    "      iftype U <: R then break u else B end\n"
    "    else\n"
    "      B\n"
    "    end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeKeepsAllMembersInMatchSubject)
{
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), U: R](u: U): B tag =>\n"
    "    match iftype U <: R then u else B end\n"
    "    | let x: B tag => x\n"
    "    end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeKeepsAllMembersForTupleSubject)
{
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), U: R, V: R](u: U, v: V): B tag =>\n"
    "    iftype (U, V) <: (R, R) then u else B end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeThroughAliasKeepsAllMembers)
{
  const char* src =
    "class A\n"
    "actor B\n"
    "  be go() => None\n"
    "actor C\n"
    "type Or[X] is (X | C tag)\n"
    "primitive P\n"
    "  fun f[R: (A ref | B tag), U: R](u: U): (B tag | C tag) =>\n"
    "    iftype U <: Or[R] then u else B end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeReplaysValConversion)
{
  // `consume val u` is a C val, and no member of R's constraint is a C val.
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun f[R: (C iso | C ref | D val), U: C iso](u: U): (R | None) =>\n"
    "    iftype U <: R then consume val u else None end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeReplaysRecoverConversion)
{
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun f[R: (C iso | C trn | D val), U: C iso](u: U): (R | None) =>\n"
    "    iftype U <: R then recover ref consume u end else None end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, TypeParamSupertypeKeepsCapabilitiesOfOtherMembers)
{
  // R can be `(A ref | C val)` while U is a C val. If x were written as
  // `R ref`, T = `R ref` would meet `I ref` through R's A ref member alone,
  // but T reifies as `(A ref | C val)`, so `g` would return the C val as an
  // `Any ref`.
  const char* src =
    "interface I\n"
    "  fun ref bump(): U64\n"
    "class A\n"
    "  var n: U64 = 0\n"
    "  fun ref bump(): U64 => n = n + 1\n"
    "class C\n"
    "primitive Q\n"
    "  fun g[T: I ref](t: T, c: C val): (Any ref | None) =>\n"
    "    let z: (T | C val) = c\n"
    "    match z\n"
    "    | let y: T => y\n"
    "    else None end\n"
    "primitive P\n"
    "  fun f[R: (A ref | C val), U: Any #read](u: U, c: C val):\n"
    "    (Any ref | None)\n"
    "  =>\n"
    "    let x = iftype U <: R then u else return None end\n"
    "    Q.g(x, c)\n";

  TEST_ERROR(src, "type argument is outside its constraint");
}

// Members of primitive P, with the types that the tests of unreachable code
// use. A `C box` isn't a valid type argument for `[A: C tag]`, so no type
// argument takes `iftype A <: C box` there.
static std::string in_unreachable(const char* members,
  const char* call = "None")
{
  return std::string(
    "trait T\n"
    "class C is T\n"
    "class D\n"
    "class TagArg[X: C tag]\n"
    "  new create() => None\n"
    "class BoxArg[X: C box]\n"
    "  new create() => None\n"
    "trait Pair[X: C tag, Y: X]\n"
    "class Of[X: Any #any*]\n"
    "trait TraitOf[X]\n"
    "class OfIso is TraitOf[C iso]\n"
    "interface TakesTag\n"
    "  fun take(x: C tag)\n"
    "class TakesIso\n"
    "  fun take(x: C iso) => None\n"
    "type Id[X: Any #any*] is X\n"
    "type Marked[X] is X!\n"
    "type Tag is C tag\n"
    "type TagAlias[X: C tag] is TagArg[X]\n"
    "type Unused[X: Any #any] is C ref\n"
    "type OrRef[X: Any #any] is (X | C ref)\n"
    "type OrT[X: Any #any] is (X | T tag)\n"
    "type IsoOrTrn is (C iso | C trn)\n"
    "type Iso is C iso\n"
    "type MarkedIso is Iso!\n"
    "trait ValArg[X: T val]\n"
    "trait RefArg[X: C ref]\n"
    "primitive P\n"
    "  fun g[B: C tag](b: B) => None\n"
    "  fun s[B: C tag](): U8 => 0\n"
    "  fun s[B: C tag](): U8 iftype B <: C tag => 1\n") + members + "\n"
    "actor Main\n"
    "  new create(env: Env) => " + call + "\n";
}

TEST_F(IftypeTest, TypeArgInUnreachableCodeMeetsAnyConstraint)
{
  const char* programs[] =
  {
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x: (TagArg[A] | None) = None end",

    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x = TagArg[A] end",

    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then P.g[A](a) end",

    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then P~g[A]() end",

    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then P.f[A, A](a) end",

    // The specialization that is selected doesn't matter.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then P.s[A]() end",

    // The interface of a lambda type has type parameters too.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x: ({(A): A} | None) = None end",

    // The type argument names A, but isn't A.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x: (TagArg[TagArg[A]] | None) = None end",

    // The iftype is in a lambda or an object literal.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    {() => iftype A <: C box then\n"
    "      let x: (TagArg[A] | None) = None end }()",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    {() => {() => iftype A <: C box then\n"
    "      let x: (TagArg[A] | None) = None end }() }()",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    object fun g() => iftype A <: C box then\n"
    "      let x: (TagArg[A] | None) = None end end",

    // The guard is what no type argument meets.
    "  fun f[A: C tag, B: C tag](a: A): None => None\n"
    "  fun f[A: C tag, B: C tag](a: A): None iftype A <: C box =>\n"
    "    let x: (TagArg[A] | None) = None",

    // The types name type parameters that the guard and the iftype narrow.
    "  fun f[A: C tag, B: C tag](a: A): None => None\n"
    "  fun f[A: C tag, B: C tag](a: A): None iftype B <: C tag =>\n"
    "    iftype A <: C box then\n"
    "      let x: (Pair[A, B] | None) = None\n"
    "      let y: (Pair[B, A] | None) = None end",

    // A type argument for A meets each condition, but none meets both.
    "  fun f[A: C #any, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      iftype A <: C tag then let x: (TagArg[A] | None) = None end end",

    // Both conditions compare the type argument for A itself.
    "  fun f[A: C #any, B: C tag](a: A) =>\n"
    "    iftype A <: C iso then\n"
    "      iftype A <: C tag then let x: (RefArg[A] | None) = None end end",

    // The type argument doesn't name B, but the constraint of B names A.
    "  fun f[A: C #any, B: A](a: A) =>\n"
    "    iftype B <: C box then\n"
    "      iftype A <: C tag then let x: (BoxArg[A] | None) = None end end",

    // The conditions connect A to B through E and F.
    "  fun f[A: C tag, B: C tag](a: A) => P.h[C tag, C tag, C tag, C tag]()\n"
    "  fun h[A: Any #any, B: C tag, E: Any #any, F: Any #any]() =>\n"
    "    iftype B <: C box then iftype F <: B then\n"
    "      iftype E <: F then iftype A <: E then\n"
    "        let x: (ValArg[A] | None) = None end end end end",
    "  fun f[A: C tag, B: C tag](a: A) => P.h[C tag, C tag, C tag, C tag]()\n"
    "  fun h[A: Any #any, B: C tag, E: Any #any, F: Any #any]() =>\n"
    "    iftype B <: C box then iftype E <: F then\n"
    "      iftype F <: B then iftype A <: E then\n"
    "        let x: (ValArg[A] | None) = None end end end end",

    // The conditions compare the type argument, and also what is inside it.
    "  fun f[A: C tag, B: C tag](a: A) => P.h[C tag]()\n"
    "  fun h[A: Any #any]() =>\n"
    "    iftype A <: Of[C iso] ref then iftype A <: Of[C tag] ref then\n"
    "      let x: (ValArg[A] | None) = None end end",

    // Classes conflict by name, also if they provide a trait with type
    // arguments.
    "  fun f[A: C tag, B: C tag](a: A) => P.h[OfIso ref]()\n"
    "  fun h[A: (OfIso ref | D ref)]() =>\n"
    "    iftype A <: C ref then let x: (ValArg[A] | None) = None end",

    // The order of the conditions doesn't matter.
    "  fun f[A: C #any, B: A](a: A) =>\n"
    "    iftype A <: C tag then\n"
    "      iftype B <: C box then let x: (BoxArg[A] | None) = None end end",
    "  fun f[A: C #any, B: C #any](a: A) =>\n"
    "    iftype A <: C tag then iftype B <: A then iftype B <: C iso then\n"
    "      let x: (ValArg[A] | None) = None end end end",
    "  fun f[A: C #any, B: C #any](a: A) =>\n"
    "    iftype B <: C iso then iftype B <: A then iftype A <: C tag then\n"
    "      let x: (ValArg[A] | None) = None end end end",

    // No condition is on B, but its constraint names A.
    "  fun f[A: C tag, B: A](a: A) =>\n"
    "    iftype A <: C box then let x: (BoxArg[B] | None) = None end",

    // An Array and a Pointer take every type argument that isn't ephemeral.
    "  fun f[A: C #any*, B: (A & C tag)](a: B) =>\n"
    "    iftype A <: C iso^ then let x: (Array[A] | None) = None end",
    "  fun f[A: C #any*, B: (A & C tag)](a: B) =>\n"
    "    iftype A <: C iso^ then let x = Pointer[A] end",

    // Each member of the union is concrete.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (TagArg[(A | C ref)] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (TagArg[OrRef[A]] | None) = None end",

    // The checked type is an alias.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x: (TagAlias[A] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (TagArg[(A | C tag)] | None) = None end",

    // An alias behind a viewpoint is replaced by its body before it is checked.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (this->TagAlias[A] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (box->this->(TagAlias[A], C) | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then iftype B <: C tag then\n"
    "      let x: (this->TagAlias[A] | None) = None end end",
    "  fun f[A: C tag, B: C tag](a: A): None => None\n"
    "  fun f[A: C tag, B: C tag](a: A): None iftype A <: C box =>\n"
    "    let x: (this->TagAlias[A] | None) = None",
    "  fun f[A: C tag, B: C tag](a: A): Any tag => C\n"
    "  fun f[A: C tag, B: C tag](a: A): (this->TagAlias[A] | None)\n"
    "    iftype A <: C box => None",

    // The lambda's class is made after the rest of the method is checked.
    "  fun f[A: C tag, B: C tag](a: A, x: Any tag = {(): Any tag =>\n"
    "    object let g: Any tag =\n"
    "      iftype A <: C box then\n"
    "        let y: (box->TagAlias[C tag] | None) = None; C\n"
    "      else C end end}) => None",

    // The body of the alias doesn't have its type argument.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (this->Unused[TagArg[A]] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then\n"
    "      let x: (this->Unused[TagAlias[A]] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    let y = object\n"
    "      fun g() => iftype A <: C box then\n"
    "        let x: (this->Unused[TagArg[A]] | None) = None end end",

    // The type is valid outside the branch.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    let x = iftype A <: C box then TagArg[A] else None end",

    // No constraint is the same as Any #any.
    "  fun f[A: C tag, B: C tag](a: A) => P.h[C tag]()\n"
    "  fun h[A]() =>\n"
    "    iftype A <: C box then iftype A <: C trn then\n"
    "      let x: (ValArg[A] | None) = None end end",
    "  fun f[A: C tag, B: C tag](a: A) => P.h[C tag]()\n"
    "  fun h[A: #any]() =>\n"
    "    iftype A <: C box then iftype A <: C trn then\n"
    "      let x: (ValArg[A] | None) = None end end",

    // A capability set without a type.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: #any* then iftype A <: C box then\n"
    "      let x: (ValArg[A] | None) = None end end",
    "  fun f[A: C tag, B: C tag](a: A) => P.h[C tag]()\n"
    "  fun h[A: #any*]() =>\n"
    "    iftype A <: C box then iftype A <: C trn then\n"
    "      let x: (ValArg[A] | None) = None end end",

    // The constraint is an alias.
    "  fun f[A: Tag, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x: (TagArg[A] | None) = None end",

    // Only the right side of a condition connects B to A.
    "  fun f[A: Any #any, B: Any #any](a: A) =>\n"
    "    iftype B <: C box then iftype B <: A then iftype A <: C tag then\n"
    "      let x: (ValArg[A] | None) = None end end end"
  };

  for(const char* program : programs)
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_COMPILE(in_unreachable(program, "P.f[C tag, C tag](C)").c_str());
  }
}

TEST_F(IftypeTest, TypeLeavesABranchInUnreachableCodeAsInOtherCode)
{
  // RefOnly[A] isn't valid outside the inner branch, so x is a Named.
  const char* src =
    "class C\n"
    "trait Named\n"
    "class RefOnly[X: C ref] is Named\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[A: C tag](n: Named) =>\n"
    "    iftype A <: C box then\n"
    "      var x = iftype A <: C ref then RefOnly[A] else n end\n"
    "      x = n\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, UnreachableCodeInfersTheSameTypeArgsAsOtherCode)
{
  // Foo[A] ref doesn't satisfy the constraint of E, so E is Foo[A] box.
  const char* src =
    "class C\n"
    "trait Foo[X: C #any]\n"
    "class G[X: C #any] is Foo[X]\n"
    "class Q[Z: C #any]\n"
    "  fun h[E: Foo[Z] box](e: E): Array[E] => Array[E]\n"
    "primitive P\n"
    "  fun f[A: C tag](k: Foo[A] ref) =>\n"
    "    iftype A <: C box then\n"
    "      let x: Array[Foo[A] box] = Q[A].h(k)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[C tag](G[C tag])\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, UnreachableCodeCallsTheSameMethodAsOtherCode)
{
  // Only the m of M1 accepts the type argument.
  const char* src =
    "class C\n"
    "trait Foo[X: C #any]\n"
    "trait M1[Z: C #any]\n"
    "  fun m[E: Foo[Z] box](e: E): U8\n"
    "trait M2[Z: C #any]\n"
    "  fun m[E: Foo[Z] val](e: E): String\n"
    "primitive P\n"
    "  fun f[A: C tag](x: (M2[A] & M1[A]), k: Foo[A] box) =>\n"
    "    iftype A <: C box then let y: U8 = x.m[Foo[A] box](k) end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ConstraintConnectsConditionsToAClassTypeParam)
{
  // The constraint of B, a type parameter of the method, names the A of the
  // class. So does the constraint of E, another one of the class.
  const char* methods[] =
  {
    "  fun f[B: A]() =>\n"
    "    iftype B <: C box then iftype A <: C tag then\n"
    "      let x: (BoxArg[A] | None) = None end end\n",

    "  fun f[B: A]() =>\n"
    "    iftype A <: C tag then iftype B <: C box then\n"
    "      let x: (BoxArg[A] | None) = None end end\n",

    "  fun f[B: A]() => None\n"
    "  fun f[B: A]() iftype B <: C box =>\n"
    "    iftype A <: C tag then let x: (BoxArg[A] | None) = None end\n",

    "  fun f[B: C tag]() =>\n"
    "    iftype E <: C box then iftype A <: C tag then\n"
    "      let x: (BoxArg[A] | None) = None end end\n"
  };

  for(const char* method : methods)
  {
    std::string src = std::string(
      "class C\n"
      "class BoxArg[X: C box]\n"
      "class K[A: C #any, E: A]\n") + method +
      "actor Main\n"
      "  new create(env: Env) => K[C tag, C tag].f[C tag]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, TypeArgInABranchThatAConstraintRulesOutMeetsAnyConstraint)
{
  const char* programs[] =
  {
    // The A! of a C iso is a C tag, and the A! of a C trn is a C box.
    "  fun f[A: C iso, B: A!](a: A) =>\n"
    "    iftype B <: C iso then let x: (ValArg[B] | None) = None end",
    "  fun f[A: C iso, B: (A! & T #any)](a: A) =>\n"
    "    iftype B <: C iso then let x: (ValArg[B] | None) = None end",
    "  fun f[A: C iso, B: A!](a: A): None => None\n"
    "  fun f[A: C iso, B: A!](a: A): None iftype B <: C iso =>\n"
    "    let x: (ValArg[B] | None) = None",
    "  fun f[A: C iso, B: E, E: A!](a: A) =>\n"
    "    iftype B <: C iso then let x: (ValArg[B] | None) = None end",
    "  fun f[A: C iso, B: C iso, E: A!](a: A) =>\n"
    "    iftype B <: E then let x: (ValArg[B] | None) = None end",
    "  fun f[A: C trn, B: Id[A!]](a: A) =>\n"
    "    iftype B <: C trn then let x: (ValArg[B] | None) = None end",
    "  fun f[A: C trn, B: A!](a: A) =>\n"
    "    iftype A <: B then let x: (ValArg[A] | None) = None end",
    "  fun f[A: C #any, B: C #any](a: A!) =>\n"
    "    iftype B <: A! then iftype B <: (C trn | D ref) then\n"
    "      let x: (ValArg[B] | None) = None end end",

    // The constraint of B names a type parameter that the guard narrows.
    "  fun f[A: T iso, B: (A! | C tag)](a: A): None => None\n"
    "  fun f[A: T iso, B: (A! | C tag)](a: A): None\n"
    "    iftype A <: C iso and B <: C iso =>\n"
    "    let x: (ValArg[B] | None) = None",
    "  fun f[A: T iso, B: (D ref | A! | C tag)](a: A): None => None\n"
    "  fun f[A: T iso, B: (D ref | A! | C tag)](a: A): None\n"
    "    iftype A <: C iso and B <: C iso =>\n"
    "    let x: (ValArg[B] | None) = None",
    "  fun f[A: T iso, B: (C tag | A!)](a: A): None => None\n"
    "  fun f[A: T iso, B: (C tag | A!)](a: A): None\n"
    "    iftype A <: C iso and B <: C iso =>\n"
    "    let x: (ValArg[B] | None) = None",
    "  fun f[A: (C iso | C trn), B: (C iso | C tag)](a: A): None => None\n"
    "  fun f[A: (C iso | C trn), B: (C iso | C tag)](a: A): None\n"
    "    iftype A <: C iso and B <: A^ =>\n"
    "    let x: (ValArg[A] | None) = None",

    // The constraint of A leaves out the capability in the condition.
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C iso then let x: (ValArg[A] | None) = None end",
    "  fun f[A: C box, B: C tag](a: A) =>\n"
    "    iftype A <: C trn then let x: (ValArg[A] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A): None => None\n"
    "  fun f[A: C tag, B: C tag](a: A): None iftype A <: C iso =>\n"
    "    let x: (ValArg[A] | None) = None",
    "  fun f[A: IsoOrTrn, B: Tag](a: B) =>\n"
    "    iftype B <: A then let x: (ValArg[B] | None) = None end",
    "  fun f[A: C iso, B: C tag](a: A) =>\n"
    "    iftype A <: C tag then let x: (RefArg[A] | None) = None end",
    "  fun f[A: C trn, B: C tag](a: A) =>\n"
    "    iftype A <: C box then let x: (RefArg[A] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C val then let x: (RefArg[A] | None) = None end",
    "  fun f[A: C val, B: C tag](a: A) =>\n"
    "    iftype A <: C tag then let x: (RefArg[A] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) =>\n"
    "    iftype A <: C iso^ then let x: (RefArg[A] | None) = None end",
    "  fun f[A: C box, B: C tag](a: A) =>\n"
    "    iftype A <: C trn^ then let x: (RefArg[A] | None) = None end",

    // The type arguments in the condition and in the constraint are different
    // types.
    "  fun f[A: Of[C tag] ref, B: C tag](a: A) =>\n"
    "    iftype A <: Of[C iso] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Of[C iso] ref, B: C tag](a: A) =>\n"
    "    iftype A <: Of[C iso^] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Of[C iso^] ref, B: C tag](a: A) =>\n"
    "    iftype A <: Of[C iso] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Of[C trn] ref, B: C tag](a: A) =>\n"
    "    iftype A <: Of[C trn^] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Of[Of[C iso] ref] ref, B: C tag](a: A) =>\n"
    "    iftype A <: Of[Of[C iso^] ref] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Of[(C iso, D val)] ref, B: C tag](a: A) =>\n"
    "    iftype A <: Of[(C iso^, D val)] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Id[Of[C iso] ref], B: C tag](a: A) =>\n"
    "    iftype A <: Of[C iso^] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: C tag, B: C tag](a: A) => None\n"
    "  fun h[A: Any #any, B: A]() =>\n"
    "    iftype A <: Of[C iso] ref then iftype B <: Of[C iso^] ref then\n"
    "      let x: (ValArg[B] | None) = None end end",
    "  fun f[A: C tag, B: C tag](a: A) => None\n"
    "  fun h[A: Any #any, B: C tag]() =>\n"
    "    iftype A <: Of[B] ref then iftype A <: Of[C iso] ref then\n"
    "      let x: (ValArg[A] | None) = None end end",
    "  fun f[A: (D ref | Of[C iso] ref), B: C tag](a: A) =>\n"
    "    iftype A <: Of[C iso^] ref then\n"
    "      let x: (ValArg[A] | None) = None end",
    "  fun f[A: Of[C iso] ref, B: Any #any](a: A) =>\n"
    "    iftype B <: A then iftype A <: Of[C iso^] ref then\n"
    "      let x: (ValArg[A] | None) = None end end",
    "  fun f[A: TraitOf[C tag] ref, B: C tag](a: A) =>\n"
    "    iftype A <: OfIso ref then let x: (ValArg[A] | None) = None end",

    // The parameters of the methods are different.
    "  fun f[A: TakesTag ref, B: C tag](a: A) =>\n"
    "    iftype A <: TakesIso ref then\n"
    "      let x: (ValArg[A] | None) = None end",

    // Only the constraint of B says that A is a C tag.
    "  fun f[A: C #any, B: (A & C tag)](a: A) =>\n"
    "    iftype A <: C iso then let x: (ValArg[A] | None) = None end",

    // A capability set without a type.
    "  fun f[A: #read, B: C tag](a: A) =>\n"
    "    iftype A <: (C trn | D ref) then iftype A <: C #any then\n"
    "      let x: (ValArg[A] | None) = None end end",
    "  fun f[A: C #any, B: A](a: A) =>\n"
    "    iftype A <: #share then iftype B <: (C iso | D val) then\n"
    "      let x: (RefArg[B] | None) = None end end",

    // The narrowed A! says something about A.
    "  fun f[A: C #any, B: C tag](a: A) =>\n"
    "    iftype A! <: C ref then iftype A <: C tag then\n"
    "      let x: (ValArg[A] | None) = None end end",
    "  fun f[A: C #any*, B: C #any](a: A!) =>\n"
    "    iftype B <: Marked[A!] then iftype B <: (C trn | D ref) then\n"
    "      let x: (ValArg[B] | None) = None end end",

    // The capability is in what the alias stands for.
    "  fun f[A: MarkedIso, B: C tag](a: A) =>\n"
    "    iftype A <: C iso then let x: (RefArg[A] | None) = None end",
    "  fun f[A: Id[Id[C tag]], B: C tag](a: A) =>\n"
    "    iftype A <: C iso then let x: (RefArg[A] | None) = None end",
    "  fun f[A: (Id[D ref] | Id[C tag]), B: C tag](a: A) =>\n"
    "    iftype A <: C iso then let x: (ValArg[A] | None) = None end",
    "  fun f[A: Marked[C iso], B: C tag](a: A) =>\n"
    "    iftype A <: C iso then let x: (RefArg[A] | None) = None end",
    "  fun f[A: Marked[C trn], B: C tag](a: A) =>\n"
    "    iftype A <: C trn then let x: (RefArg[A] | None) = None end",

    // The constraint of B connects it to the condition on A.
    "  fun f[A: C #any, B: A](a: A) =>\n"
    "    iftype A <: C tag then iftype B <: C iso then\n"
    "      let x: (RefArg[B] | None) = None end end",
    "  fun f[A: C #any, B: A](a: A) =>\n"
    "    iftype A <: C box then iftype B <: C trn then\n"
    "      let x: (RefArg[B] | None) = None end end",

    // The guard connects B to the constraint of A.
    "  fun f[A: C tag, B: C #any](a: A): None => None\n"
    "  fun f[A: C tag, B: C #any](a: A): None iftype B <: A =>\n"
    "    iftype B <: C iso then let x: (RefArg[B] | None) = None end",
    "  fun f[A: C tag, B: C #any](a: A): None => None\n"
    "  fun f[A: C tag, B: C #any](a: A): None\n"
    "    iftype B <: A or B <: C ref =>\n"
    "    iftype B <: C iso then let x: (RefArg[B] | None) = None end",
    "  fun f[A: C tag, B: C #any](a: A): None => None\n"
    "  fun f[A: C tag, B: C #any](a: A): None iftype B <: C iso =>\n"
    "    iftype B <: A then let x: (RefArg[B] | None) = None end"
  };

  for(const char* program : programs)
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_COMPILE(in_unreachable(program).c_str());
  }
}

TEST_F(IftypeTest, TypeArgOutsideItsConstraintIsRejectedInReachableCode)
{
  const char* outside = "type argument is outside its constraint";
  const char* programs[][2] =
  {
    // A C box takes the branch.
    {"  fun f[A: C #any, B: C tag](a: A) =>\n"
     "    iftype A <: C box then let x: (TagArg[A] | None) = None end",
     outside},

    // Only the inner branch can't run.
    {"  fun f[A: C #any, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      iftype A <: C tag then None end\n"
     "      let x: (TagArg[A] | None) = None end", outside},

    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then None\n"
     "    else let x: (BoxArg[A] | None) = None end", outside},

    // A C tag meets one alternative of the guard.
    {"  fun f[A: C tag, B: C tag](a: A): None => None\n"
     "  fun f[A: C tag, B: C tag](a: A): None\n"
     "    iftype A <: C box or A <: C tag =>\n"
     "    let x: (BoxArg[A] | None) = None", outside},

    // A C trn takes the branch, though no capability is left for A in it.
    {"  fun f[A: C trn, B: C tag](a: A) =>\n"
     "    iftype A! <: (C box & T #read) then\n"
     "      let x: (TagArg[A] | None) = None end", outside},

    // Nothing connects the condition on B to A.
    {"  fun f[A: C tag, B: C tag](a: A) => None\n"
     "  fun h[A: Any #any, B: C tag, E: Any #any, F: Any #any]() =>\n"
     "    iftype B <: C box then iftype F <: B then\n"
     "      iftype A <: E then\n"
     "        let x: (ValArg[A] | None) = None end end end", outside},

    // A C iso takes each of these, though the narrowed A looks like a C tag.
    {"  fun f[A: C #any, B: C tag](a: A) =>\n"
     "    iftype A! <: C tag then iftype A <: (C iso | C ref) then\n"
     "      let x: (ValArg[A] | None) = None end end", outside},
    {"  fun f[A: C #any, B: C iso](a: A) =>\n"
     "    iftype A! <: C tag then iftype B <: A then\n"
     "      let x: (ValArg[B] | None) = None end end", outside},
    {"  fun f[A: C #any, B: C tag](a: A): None => None\n"
     "  fun f[A: C #any, B: C tag](a: A): None\n"
     "    iftype A! <: C tag and A <: (C iso | C ref) =>\n"
     "    let x: (ValArg[A] | None) = None", outside},
    {"  fun f[A: C #any, B: C tag](a: A): None => None\n"
     "  fun f[A: C #any, B: C tag](a: A): None iftype A! <: C tag =>\n"
     "    {() => iftype A <: (C iso | C ref) then\n"
     "      let x: (ValArg[A] | None) = None end }()", outside},

    // With a guard on A! or A^, B is narrowed too, because its constraint names
    // A. The type arguments in the comments take the branch.
    // C iso, C iso
    {"  fun f[A: C #any, B: A](a: A): None => None\n"
     "  fun f[A: C #any, B: A](a: A): None\n"
     "    iftype A! <: C tag and B <: C iso =>\n"
     "    let x: (ValArg[B] | None) = None", outside},
    {"  fun f[A: C #any, B: A](a: A): None => None\n"
     "  fun f[A: C #any, B: A](a: A): None iftype A! <: C tag =>\n"
     "    iftype B <: C iso then let x: (ValArg[B] | None) = None end",
     outside},
    {"  fun f[A: C #any, B: A](a: A): None => None\n"
     "  fun f[A: C #any, B: A](a: A): None iftype A! <: C tag =>\n"
     "    iftype B <: C iso then let x: (ValArg[A] | None) = None end",
     outside},
    // C iso, C iso, C iso
    {"  fun f[A: C #any, E: B, B: A](a: A): None => None\n"
     "  fun f[A: C #any, E: B, B: A](a: A): None iftype A! <: C tag =>\n"
     "    iftype E <: C iso then let x: (ValArg[E] | None) = None end",
     outside},
    // With the narrowed A, the compiler drops B from the constraint of E.
    {"  fun f[A: Any #any, B: (Any tag | A), E: (Any tag | B)](a: A): None =>\n"
     "    None\n"
     "  fun f[A: Any #any, B: (Any tag | A), E: (Any tag | B)](a: A): None\n"
     "    iftype A! <: Any tag =>\n"
     "    iftype E <: C iso then let x: (ValArg[E] | None) = None end",
     outside},
    {"  fun f[A: Any #any, B: (Any tag | A), E: (Any tag | B)](a: A): None =>\n"
     "    None\n"
     "  fun f[A: Any #any, B: (Any tag | A), E: (Any tag | B)](a: A): None\n"
     "    iftype A! <: Any tag =>\n"
     "    {() => iftype E <: C iso then\n"
     "      let x: (ValArg[E] | None) = None end }()", outside},
    // C trn, C trn
    {"  fun f[A: C #any, B: A](a: A): None => None\n"
     "  fun f[A: C #any, B: A](a: A): None iftype A^ <: C trn^ =>\n"
     "    iftype B! <: C box then let x: (ValArg[B] | None) = None end",
     outside}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program[0]);
    TearDown();
    SetUp();
    TEST_ERROR(in_unreachable(program[0]).c_str(), program[1]);
  }
}

TEST_F(IftypeTest, ThisInUnreachableCodeOfAGenericType)
{
  const char* bodies[] =
  {
    "  fun f() => iftype A <: C box then g() end\n",
    "  fun f() => iftype A <: C box then let x: K[A] box = this end\n",
    "  fun ref f() => iftype A <: C box then this.n = n + 1 end\n",
    "  fun f() => None\n"
    "  fun f() iftype A <: C box => g()\n"
  };

  for(const char* body : bodies)
  {
    std::string src = std::string(
      "class C\n"
      "class K[A: C tag]\n"
      "  var n: U8\n"
      "  new create(b: Bool = false) =>\n"
      "    n = 0\n"
      "    iftype A <: C box then\n"
      "      while b do g(); let x: K[A] ref = this end\n"
      "    end\n"
      "  fun g() => None\n") + body +
      "actor Act[A: C tag]\n"
      "  be b() => iftype A <: C box then b() end\n"
      "trait T[A: C tag]\n"
      "  fun g() => None\n"
      "  fun f() => iftype A <: C box then g() end\n"
      "class TC is T[C tag]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    K[C tag].f()\n"
      "    Act[C tag].b()\n"
      "    TC.f()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, BranchOfALambdaThatRunsIsNotUnreachable)
{
  // B can be a C box, so the branch runs.
  const char* src =
    "trait T\n"
    "class C is T\n"
    "primitive U\n"
    "  fun freeze[X: T val](x: X): T val => x\n"
    "primitive P\n"
    "  fun f[A: C #any*, B: (A! | C ref)](b: B): (T val | None) =>\n"
    "    {(b': B): (T val | None) =>\n"
    "      iftype B <: C #alias then\n"
    "        iftype B <: C box then U.freeze(consume b') end\n"
    "      end\n"
    "    }(consume b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C trn = C\n"
    "    P.f[C trn, C box](c)\n";

  TEST_ERROR(src, "type argument is outside its constraint");
}

TEST_F(IftypeTest, TypeArgInUnreachableCodeIsRejectedIfOtherChecksFail)
{
  const char* outside = "type argument is outside its constraint";
  const char* concrete = "a constructable constraint can only be fulfilled by a "
    "concrete type argument";
  const char* programs[][2] =
  {
    // The condition says nothing about B or about a C ref.
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then let x: (BoxArg[B] | None) = None end",
     outside},
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      iftype B <: C tag then let x: (BoxArg[B] | None) = None end end",
     outside},
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then let x: (BoxArg[C ref] | None) = None end",
     outside},

    // A lambda is outside the branch, so the condition isn't used in it.
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      {() => let x: (BoxArg[A] | None) = None }() end", outside},

    // The same goes for an object literal, and for a lambda with another
    // condition in it.
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      object fun g() => let x: (BoxArg[A] | None) = None end end",
     outside},
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      {() => iftype B <: C tag then\n"
     "        let x: (BoxArg[A] | None) = None end }() end", outside},

    // A guard of the method around it only makes A a C box there.
    {"  fun f[A: C tag, B: C tag](a: A) => None\n"
     "  fun f[A: C tag, B: C tag](a: A) iftype A <: C box =>\n"
     "    {() => let x: (ValArg[A] | None) = None }()", outside},
    {"  fun f[A: C tag, B: C tag](a: A) => None\n"
     "  fun f[A: C tag, B: C tag](a: A) iftype A <: C box =>\n"
     "    object fun g() => let x: (ValArg[A] | None) = None end", outside},

    // The condition isn't used in a partial application either.
    {"  fun id[X: C val](x: X): X => x\n"
     "  fun f[A: C box, B: C tag](a: A) =>\n"
     "    iftype A <: C tag then let y = P~id[A]() end", outside},

    // The same for an alias behind a viewpoint.
    {"  fun f[A: C box, B: C box](a: A) =>\n"
     "    iftype A <: C tag then\n"
     "      let x: (this->Unused[TagArg[B]] | None) = None end", outside},
    {"  fun f[A: C box, B: C tag](a: A) =>\n"
     "    iftype A <: C tag then None else\n"
     "      let x: (this->Unused[TagArg[A]] | None) = None end", outside},
    {"  fun f[A: C box, B: C tag](a: A) =>\n"
     "    iftype A <: C tag then None end\n"
     "    let x: (this->Unused[TagArg[A]] | None) = None", outside},
    {"  fun f[A: C box, B: C tag](a: A) =>\n"
     "    iftype A <: C tag then\n"
     "      let y = {()(x: (box->Unused[TagArg[A]] | None) = None) => None}\n"
     "    end", outside},
    {"  fun f[A: C box, B: C tag](a: A): None => None\n"
     "  fun f[A: C box, B: C tag](a: A): None\n"
     "    iftype A <: C tag and B <: Of[box->Unused[TagArg[A]]] ref => None",
     outside},
    {"  fun f[A: C box, B: C tag](a: A) =>\n"
     "    iftype A <: Of[box->Unused[TagArg[A]]] ref then None end", outside},

    // The guard is evaluated to select the method.
    {"  fun f[A: C tag, B: C tag](a: A) => None\n"
     "  fun f[A: C tag, B: C tag](a: A) iftype A <: BoxArg[A] ref => None",
     outside},
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: BoxArg[A] ref then None end", outside},

    // Each member of a union has to be concrete, and unrelated ones have to be
    // the same type.
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      let x: (TagArg[(A | T tag)] | None) = None end", concrete},
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      let x: (TagArg[OrT[A]] | None) = None end", concrete},
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    iftype A <: C box then\n"
     "      let x: (TagArg[(C ref | C val)] | None) = None end", outside},

    // The type leaves the branch, and isn't valid outside it.
    {"  fun f[A: C tag, B: C tag](a: A) =>\n"
     "    let x = iftype A <: C box then BoxArg[A] else None end",
     "this value is used outside the iftype, but its type is valid only where "
     "the iftype's condition holds"},

    // This branch never runs, but the compiler doesn't decide that.
    {"  fun f[A: C tag, B: C tag](a: A) => None\n"
     "  fun h[A: Any #any, B: C iso]() =>\n"
     "    iftype A <: Of[B] ref then iftype A <: Of[C iso^] ref then\n"
     "      let x: (ValArg[A] | None) = None end end", outside}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program[0]);
    TearDown();
    SetUp();
    TEST_ERROR(in_unreachable(program[0]).c_str(), program[1]);
  }
}

TEST_F(IftypeTest, LambdaParameterThroughAliasedTypeParamSupertype)
{
  const char* src =
    "class A\n"
    "class C\n"
    "primitive P\n"
    "  fun f[R: (A iso | C tag), U: R!](u: U): (A tag | C tag) =>\n"
    "    iftype U <: R! then\n"
    "      let g = {(x: U): (A tag | C tag) => x}\n"
    "      g(u)\n"
    "    else\n"
    "      A\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A ref = A\n"
    "    P.f[A iso, A tag](a)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NarrowedValueThroughNominalSupertypeKeepsCapability)
{
  const char* src =
    "class A\n"
    "class C\n"
    "primitive P\n"
    "  fun f[U: (A ref | C ref)](u: U): A ref =>\n"
    "    iftype U <: A box then u else A end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[A ref](A)\n"
    "    P.f[C ref](C)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NarrowedValueThroughAliasSupertype)
{
  const char* src =
    "class A\n"
    "type Id[X] is X\n"
    "type V is Id[A ref] box\n"
    "primitive P\n"
    "  fun f[U: A #read](u: U): A box =>\n"
    "    iftype U <: V then u else A end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[A box](A)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NarrowedValueThroughAliasInSupertypeUnion)
{
  const char* src =
    "class A\n"
    "type Id[X] is X\n"
    "type V is Id[A ref] box\n"
    "primitive P\n"
    "  fun f[U: (A #read | None)](u: U): (A box | None) =>\n"
    "    iftype U <: (V | None) then u else None end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[A ref](A)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ObjectLiteralParameterThroughAliasSupertype)
{
  const char* src =
    "class A\n"
    "type Id[X] is X\n"
    "type V is Id[A ref] box\n"
    "primitive P\n"
    "  fun f[U: A #read](u: U): Bool =>\n"
    "    iftype U <: V then\n"
    "      let o = object fun h(x: U): Bool => true end\n"
    "      true\n"
    "    else\n"
    "      false\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[A ref](A)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LiteralsThroughEphemeralAliasSupertype)
{
  // In the literals, A is a `String iso`, not an ephemeral one.
  const char* src =
    "type Ephem is String iso^\n"
    "primitive P\n"
    "  fun f[A](a: A): Bool =>\n"
    "    iftype A <: Ephem then\n"
    "      let o = object fun h(x: A): Bool => true end\n"
    "      let c = {(x: A): A^ => consume x } val\n"
    "      let t: {(A): Bool} val = {(x: A): Bool => true } val\n"
    "      true\n"
    "    else\n"
    "      false\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[String iso](recover String end)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, LambdaTypeThroughAliasedTypeParamSupertype)
{
  const char* src =
    "class A\n"
    "class C\n"
    "primitive P\n"
    "  fun f[R: (A iso | C tag), U: R!](u: U): (A tag | C tag) =>\n"
    "    iftype U <: R! then\n"
    "      let t: {(U): (A tag | C tag)} val =\n"
    "        {(x: U): (A tag | C tag) => x} val\n"
    "      t(u)\n"
    "    else\n"
    "      A\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A ref = A\n"
    "    P.f[A iso, A tag](a)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, FieldThroughUnionSupertypeInBoxMethod)
{
  // Read in a box method, the field is `this->U`, so the written union gets
  // the viewpoint on each member.
  const char* src =
    "class A\n"
    "class H[U: (A ref | None)]\n"
    "  let x: U\n"
    "  new create(x': U) => x = x'\n"
    "  fun get(): (A box | None) =>\n"
    "    iftype U <: (A ref | None) then x else None end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    H[A ref](A).get()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, FieldThroughUnionAliasSupertypeInBoxMethod)
{
  const char* src =
    "class A\n"
    "  fun hi(): String => \"hi\"\n"
    "type Opt[X] is (X | None)\n"
    "class H[R: A ref, U: (A ref | None)]\n"
    "  let x: U\n"
    "  new create(x': U) => x = x'\n"
    "  fun get(): (A box | None) =>\n"
    "    iftype U <: Opt[R] then x else None end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match H[A ref, A ref](A).get()\n"
    "    | let a: A box => a.hi()\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, FieldThroughUnionSupertypeKeepsViewpoint)
{
  // In a box method the field is `this->U`, so its value is not a ref.
  const char* src =
    "class A\n"
    "class C\n"
    "class H[U: (A ref | C ref)]\n"
    "  let x: U\n"
    "  new create(x': U) => x = x'\n"
    "  fun get(): (A ref | C ref) =>\n"
    "    iftype U <: (A ref | C ref) then x else C end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

TEST_F(IftypeTest, FieldThroughIntersectionSupertypeInBoxMethod)
{
  const char* src =
    "interface I\n"
    "  fun hi(): String\n"
    "trait A\n"
    "class C is A\n"
    "  fun hi(): String => \"hi\"\n"
    "class H[U: A ref]\n"
    "  let x: U\n"
    "  new create(x': U) => x = x'\n"
    "  fun get(): (A box & I box) =>\n"
    "    iftype U <: (A ref & I ref) then x else C end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    H[C ref](C).get().hi()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, FieldThroughIntersectionSupertypeKeepsViewpoint)
{
  const char* src =
    "interface I\n"
    "  fun hi(): String\n"
    "trait A\n"
    "class C is A\n"
    "  fun hi(): String => \"hi\"\n"
    "class H[U: A ref]\n"
    "  let x: U\n"
    "  new create(x': U) => x = x'\n"
    "  fun get(): (A ref & I ref) =>\n"
    "    iftype U <: (A ref & I ref) then x else C end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

// In the text of a lambda or object literal inside an iftype, an arrow whose
// right side is a union stays an arrow until flatten in the literal's class
// applies it to each member.
TEST_F(IftypeTest, IftypeLambdaParameterViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: B->(A | None)) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeObjectMethodParameterViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let o = object fun g(x: B->(A | None)) => None end\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeLambdaParameterNestedViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, D: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: D->((B->A) | None)) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeLambdaParameterViewpointOverNestedUnion)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, D: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: D->(B->(A | None))) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeLambdaParameterViewpointUnderUnionCondition)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: (Foo ref | None) then\n"
    "      let l = {(x: B->A) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeObjectFieldViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let o = object let x: B->(A | None) = None end\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// The written type of a capture keeps the type parameter. The captured value
// has the condition's type, a union.
TEST_F(IftypeTest, IftypeCaptureTypeViewpointUnderUnionCondition)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: (Foo ref | None) then\n"
    "      let l = {()(y: box->A = a) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => P.f[Foo ref](Foo)\n";

  TEST_COMPILE(src);
}

// `y` is a `box->A`, and A can be None, so `3` doesn't fit.
TEST_F(IftypeTest, IftypeCaptureTypeViewpointUnderUnionConditionLiteralValue)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: (U8 val | None) then\n"
    "      let l = {()(y: box->A = 3): None => None}\n"
    "      l()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => P.f[U8](0)\n";

  TEST_ERROR(src, "could not infer literal type, no valid types found");
}

TEST_F(IftypeTest, IftypeCaptureViewpointOverNarrowingUnion)
{
  const char* src =
    "class A\n"
    "class H[U: (A ref | None)]\n"
    "  let x: U\n"
    "  new create(x': U) => x = x'\n"
    "  fun get(): Bool =>\n"
    "    iftype U <: (A ref | None) then\n"
    "      let v: box->U = x\n"
    "      let l = {()(v): Bool => v is None}\n"
    "      l()\n"
    "    else\n"
    "      false\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => H[A ref](A).get()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeLambdaParameterViewpointOverIntersection)
{
  const char* src =
    "trait Foo\n"
    "trait Bar\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l = {(x: (B->(Foo box & Bar box), A)) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeLambdaParameterViewpointUnderIntersectionCondition)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: (Foo ref & Any ref) then\n"
    "      let l = {(x: B->A) => None}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeLambdaParameterViewpointOverUnionInNestedIftypes)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Any #read, C: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      iftype B <: Bar ref then\n"
    "        let l = {(x: C->(A | B | None)) => None}\n"
    "      end\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeNestedLambdaParameterViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {() => {(x: B->(A | None)) => None}}\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

// The constraints of the type arguments in a literal's text are checked in the
// literal's class, after the flatten pass has applied each arrow to the
// members of its right side, a tuple included.
TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverTupleInUnion)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any #read]\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->((A, U8) | None)]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaArrayTypeArgViewpointOverTupleInUnion)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Array[B->((A, U8) | None)]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverAliasInUnion)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "type Opt[X] is (X | None)\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->(Opt[A] | None)]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverTuple)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any #read]\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[B->(A, None)]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverUnionWithTuple)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any #read]\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[B->(A | (A, None))]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverTupleAlias)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "type Tp[X] is (X, None)\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[B->Tp[A]]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverNestedMember)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any #read]\n",
    "  fun f[A: Any #read, D: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[D->((box->(A | None)) | U8)]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgViewpointOverIntersection)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "trait Foo2\n"
    "trait Bar2\n"
    "class Bag[X: Bar2 box, Y: Any #read]\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->(Foo2 box & Bar2 box), A]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgValViewpointOverUnion)
{
  TEST_COMPILE_IN_DEFAULTS(
    "class Foo\n"
    "class Bag[X: Any val]\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[val->(A | Foo ref)]) => None}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTypeArgBreakingAConstraintIsRejected)
{
  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* decls =
    "class Foo\n"
    "class Bag[X: Any val]\n";
  const char* method =
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->(None | A)]) => None}\n"
    "    end\n";

  DO(test_expected_errors(in_default("trait", decls, method).c_str(), "ir",
    errs));
  TearDown();
  SetUp();
  DO(test_expected_errors(in_default("interface", decls, method).c_str(),
    "ir", errs));
}

// An alias in the literal's text names the type parameter, also as an element
// of a tuple.
TEST_F(IftypeTest, IftypeDefaultLambdaAliasInTupleKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Named\n"
    "  fun name(): String\n"
    "type Id[X] is X\n",
    "  fun f[A: Any #read](a: A): String =>\n"
    "    iftype A <: Named box then\n"
    "      let l: {((A, U8)): A} = {(p: (Id[A], U8)): A => p._1}\n"
    "      l((a, 0)).name()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaViewpointOfAliasKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Named\n"
    "  fun name(): String\n"
    "type Pair[X] is (X, U8)\n",
    "  fun f[A: Any #read](a: A): String =>\n"
    "    iftype A <: Named box then\n"
    "      let l: {(box->(A, U8)): box->A} =\n"
    "        {(p: box->Pair[A]): box->A => p._1}\n"
    "      l((a, 0)).name()\n"
    "    else\n"
    "      \"\"\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaAliasUnderViewpointKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Foo\n"
    "  fun foo(): None => None\n"
    "type Al[X] is X\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l: {(B->A): B->A} = {(x: B->Al[A]): B->A => x}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaConstrainedAliasKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Foo\n"
    "  fun foo(): None => None\n"
    "type Al[X: Any #read] is X\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l: {((A | None)): (A | None)} =\n"
    "        {(x: (Al[A] | None)): (A | None) => x}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaAliasOfClassTypeKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Named\n"
    "  fun name(): String val\n"
    "type Many[X: Any val] is Array[X]\n",
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: Named val then\n"
    "      let l = {(x: Many[A], y: A) => x.push(y)}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaTupleAliasInTupleKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Foo\n"
    "  fun foo(): None => None\n"
    "type Pair[X] is (X, X)\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l: {(((A, A), U8)): A} =\n"
    "        {(x: (Pair[A], U8)): A => x._1._1}\n"
    "    end\n");
}

// An alias of a type parameter is a viewpoint's left side the flatten pass
// accepts.
TEST_F(IftypeTest, IftypeDefaultLambdaAliasOfAliasViewpointKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Foo\n"
    "  fun foo(): None => None\n"
    "type Al[X] is X\n"
    "type Id[X] is X\n",
    "  fun f[A: Any #read, B: Con #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l: {((B->A, U8)): B->A} =\n"
    "        {(x: (Al[Id[B]->A], U8)): B->A => x._1}\n"
    "    end\n");
}

TEST_F(IftypeTest, IftypeDefaultLambdaUnionAliasKeepsTypeParameter)
{
  TEST_COMPILE_IN_DEFAULTS(
    "interface Foo\n"
    "  fun foo(): None => None\n"
    "type Opt[X] is (X | None)\n",
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l: {((A | None | U8)): (A | None | U8)} =\n"
    "        {(x: (Opt[A] | U8)): (A | None | U8) => x}\n"
    "    end\n");
}

// The constraints of the type arguments in a literal's text are checked in the
// literal's class, after the flatten pass applies each arrow to the members of
// its right side.
TEST_F(IftypeTest, IftypeTraitLambdaTypeArgViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->(A | None)]) => None}\n"
    "    end\n"
    "class U1 is T1\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeInterfaceLambdaTypeArgViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "interface T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->(A | None)]) => None}\n"
    "    end\n"
    "class U1 is T1\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeTraitObjectTypeArgViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = object fun g(x: Bag[box->(A | None)]) => None end\n"
    "    end\n"
    "class U1 is T1\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeTraitLambdaTypeArgViewpointOverIntersection)
{
  const char* src =
    "trait Foo\n"
    "trait Bar\n"
    "class Bag[X: Any #read, Y: Any #read]\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo box then\n"
    "      let l = {(x: Bag[box->(Foo box & Bar box), A]) => None}\n"
    "    end\n"
    "class U1 is T1\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo box]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeTraitLambdaNestedTypeArgViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[Bag[box->(A | None)] box]) => None}\n"
    "    end\n"
    "class U1 is T1\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeTraitLambdaUnconstrainedTypeArgViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Array[box->(A | None)]) => None}\n"
    "    end\n"
    "class U1 is T1\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeTraitLambdaTypeArgTraitParamViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "trait T1[B: Con #read]\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[B->(A | None)]) => None}\n"
    "    end\n"
    "class U1 is T1[Foo box]\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, IftypeClassLambdaTypeArgViewpointOverUnion)
{
  const char* src =
    "class Foo\n"
    "class Bag[X: Any #read]\n"
    "class U1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Bag[box->(A | None)]) => None}\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => U1.f[Foo ref]()";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ReturnInDeepIftypeNesting)
{
  // A return inside 40 nested iftypes gets every narrowing, the outermost
  // too.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val, B: Any val](s: String val, a: A): A =>\n"
    "    iftype A <: String val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    iftype B <: Any val then\n"
    "    return s\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    a\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ReturnInDeepIftypeNestingNotReturnType)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](x: A): String =>\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    iftype A <: Any val then\n"
    "    return x\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    else None end\n"
    "    \"\"\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR(src, "returned value isn't the return type");
}


// The branches of an iftype whose value goes directly to a declared type are
// each checked against that type. Two different struct types have no union, so
// that type is the only one that the iftype can have.

#define STRUCT_BRANCHES(body) \
  "class G[A: Any #read, B: Any #read]\n" \
  "  var _f: Pointer[A] = Pointer[A]\n" \
  "  var _p: Pointer[U8] iso = Pointer[U8]\n" \
  "  var _q: Pointer[A] iso = Pointer[A]\n" \
  "  new create() => None\n" \
  "  fun box take(x: Pointer[A] val, n: U8 = 0) => None\n" \
  "  fun box update(i: U8, value: Pointer[A] val) => None\n" \
  body \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    G[U8, U16]\n" \
  "    G[U16, U8]\n"

#define STRUCT_IN_UNION \
  "and a struct can't be a member of a union type"


TEST_F(IftypeTest, StructBranchesFitDeclaredType)
{
  // A local.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val = iftype A <: U8 then p else q end\n"));

  // A field.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun ref f(p: Pointer[U8], q: Pointer[A]) =>\n"
    "    _f = iftype A <: U8 then p else q end\n"));

  // An argument, by position and by name.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    take(iftype A <: U8 then p else q end)\n"
    "    take(where n = 1, x = iftype A <: U8 then p else q end)\n"
    "    this(0) = iftype A <: U8 then p else q end\n"));

  // A bound argument of a partial application.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    this~take(iftype A <: U8 then p else q end)()\n"));

  // The type is narrowed by each condition in turn.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, r: Pointer[U16] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val =\n"
    "      iftype A <: U8 then p elseif A <: U16 then r else q end\n"));

  // A default argument.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(q: Pointer[A] = iftype A <: U8 then Pointer[U8] else\n"
    "    Pointer[A] end)\n"
    "  =>\n"
    "    None\n"
    "  fun g() => f()\n"));

  // A method's result and a return.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val): Pointer[A] val =>\n"
    "    iftype A <: U8 then p else q end\n"
    "  fun g(c: Bool, p: Pointer[U8] val, q: Pointer[A] val):\n"
    "    Pointer[A] val\n"
    "  =>\n"
    "    if c then return iftype A <: U8 then p else q end end\n"
    "    q\n"));

  // An iso field that isn't consumed fits an iso result.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun ref f(): Pointer[A] iso => _q\n"
    "  fun ref g(): Pointer[A] iso => iftype A <: U8 then _p else _q end\n"
    "  fun ref h(c: Bool): Pointer[A] iso =>\n"
    "    if c then return iftype A <: U8 then _p else _q end end\n"
    "    _q\n"));
}


TEST_F(IftypeTest, StructBranchesFitDeclaredTypeInOuterIftype)
{
  // The outer iftype narrows the type that the inner one is checked against.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val =\n"
    "      iftype A <: U8 then\n"
    "        iftype B <: U16 then p else q end\n"
    "      else\n"
    "        q\n"
    "      end\n"));

  // When two iftypes narrow `A`, the condition of the inner one counts.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val =\n"
    "      iftype A <: (U8 | U16) then\n"
    "        iftype A <: U8 then\n"
    "          iftype B <: U16 then p else q end\n"
    "        else\n"
    "          q\n"
    "        end\n"
    "      else\n"
    "        q\n"
    "      end\n"
    "  fun g(c: Bool, p: Pointer[U8] val, q: Pointer[A] val):\n"
    "    Pointer[A] val\n"
    "  =>\n"
    "    iftype A <: (U8 | U16) then\n"
    "      iftype A <: U8 then\n"
    "        if c then return iftype B <: U16 then p else q end end\n"
    "        if c then return p end\n"
    "      end\n"
    "    end\n"
    "    q\n"));

  // Every iftype around a return narrows the result type.
  TEST_COMPILE(STRUCT_BRANCHES(
    "  fun f(c: Bool, r: Pointer[U8] ref, v: Pointer[A] val,\n"
    "    q: Pointer[A] box): Pointer[A] box\n"
    "  =>\n"
    "    iftype A <: U8 then\n"
    "      if c then return iftype B <: U16 then r else v end end\n"
    "    end\n"
    "    q\n"));
}


TEST_F(IftypeTest, StructBranchesDontFitDeclaredType)
{
  // The narrowing holds only in the then branch.
  TEST_ERROR_FRAME(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val = iftype A <: U8 then q else p end\n"),
    STRUCT_IN_UNION,
    "this branch's value has type Pointer[U8 val] val, which isn't a subtype "
    "of Pointer[A #read] val^");

  TEST_ERROR_FRAME(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, r: Pointer[U16] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val =\n"
    "      iftype A <: U8 then p elseif A <: U16 then q else r end\n"),
    STRUCT_IN_UNION,
    "this branch's value has type Pointer[U16 val] val, which isn't a subtype "
    "of Pointer[A #read] val^");

  TEST_ERROR_FRAME(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] box, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val = iftype A <: U8 then p else q end\n"),
    STRUCT_IN_UNION,
    "this branch's value has type Pointer[U8 val] box, which isn't a subtype "
    "of Pointer[A val] val^");
}


TEST_F(IftypeTest, StructBranchesWithoutDeclaredType)
{
  // No declared type.
  TEST_ERROR(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    let x = iftype A <: U8 then p else q end\n"),
    STRUCT_IN_UNION);

  // The value isn't kept.
  TearDown();
  SetUp();
  TEST_ERROR(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    _ = iftype A <: U8 then p else q end\n"),
    STRUCT_IN_UNION);

  // The types of the locals come from the value, so the error doesn't compare
  // the branches with them.
  TearDown();
  SetUp();
  TEST_ERROR(STRUCT_BRANCHES(
    "  fun f(p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    (let x, let y: U8) = iftype A <: U8 then (p, U8(1)) else q end\n"),
    STRUCT_IN_UNION);
  EXPECT_TRUE(errors_get_first(opt.check.errors)->frame == NULL);
}


TEST_F(IftypeTest, StructBranchesInsideAnotherExpression)
{
  // TODO(#7330): this program is valid. The compiler doesn't narrow the
  // declared type in the branches of an iftype in an `if` arm.
  TEST_ERROR(STRUCT_BRANCHES(
    "  fun f(c: Bool, p: Pointer[U8] val, q: Pointer[A] val) =>\n"
    "    let x: Pointer[A] val =\n"
    "      if c then iftype A <: U8 then p else q end else q end\n"),
    STRUCT_IN_UNION);
}


// Writes to fields of `h`, an H[A] with the capability `type`.

#define WRITE_FIELD(type, body) \
  "class H[A: Any #read]\n" \
  "  var i: Pointer[A] iso = Pointer[A]\n" \
  "  var r: Pointer[A] ref = Pointer[A]\n" \
  "  var b: Pointer[A] box = Pointer[A]\n" \
  "  new create() => None\n" \
  "class G[A: Any #read]\n" \
  "  fun f(h: H[A] " type ", p: Pointer[U8] val, q: Pointer[A] val,\n" \
  "    pi: Pointer[U8] iso, qi: Pointer[A] iso)\n" \
  "  =>\n" \
  body \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    G[U8]\n"


TEST_F(IftypeTest, StructBranchesFitDeclaredTypeOfField)
{
  // The field seen through iso^ is iso^, but the value must fit iso.
  TEST_COMPILE(WRITE_FIELD("iso",
    "    (consume h).i =\n"
    "      iftype A <: U8 then consume pi else consume qi end\n"));

  const char* const types[] = {"iso", "trn", "ref"};

  for(const char* type : types)
  {
    SCOPED_TRACE(type);
    std::string src = WRITE_FIELD("ref",
      "    h.i = iftype A <: U8 then Pointer[U8] else Pointer[A] end\n"
      // Through iso and trn, each branch is safe to write, though box isn't.
      "    h.b = q\n"
      "    h.b = iftype A <: U8 then p else q end\n"
      "    h.r = consume qi\n");
    src.replace(src.find("H[A] ref"), 8, std::string("H[A] ") + type);
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, StructBranchesUnsafeToWriteToField)
{
  const char* const srcs[] =
  {
    WRITE_FIELD("iso", "    h.r = Pointer[A]\n"),
    WRITE_FIELD("iso",
      "    h.r = iftype A <: U8 then Pointer[U8] else Pointer[A] end\n"),
    WRITE_FIELD("trn",
      "    h.r = iftype A <: U8 then Pointer[U8] else Pointer[A] end\n"),
    WRITE_FIELD("iso",
      "    h.r = iftype A <: U8 then consume pi else Pointer[A] end\n"),
  };

  for(const char* src : srcs)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "not safe to write right side to left side");
  }

  TearDown();
  SetUp();
  TEST_COMPILE(WRITE_FIELD("iso",
    "    h.r = iftype A <: U8 then consume pi else consume qi end\n"));
}


// A constructor call that is a branch's value is recovered to the capability
// of the type that the branch is checked against.

#define RECOVER_BRANCHES(body) \
  "class Foo\n" \
  "  new create() => None\n" \
  "  new hold(b: Bar ref) => None\n" \
  "class Bar\n" \
  "  new create() => None\n" \
  "class G[A: Any #read]\n" \
  "  fun take(x: Foo val) => None\n" \
  "  fun side() => None\n" \
  body \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    G[U8]\n"


TEST_F(IftypeTest, ConstructorBranchesAreRecovered)
{
  TEST_COMPILE(RECOVER_BRANCHES(
    "  fun f() =>\n"
    "    take(iftype A <: U8 then Foo else Foo.create() end)\n"));
  TEST_COMPILE(RECOVER_BRANCHES(
    "  fun f() =>\n"
    "    let x: Foo iso = iftype A <: U8 then Foo else Foo end\n"));
  TEST_COMPILE(RECOVER_BRANCHES(
    "  fun f(): Foo iso^ =>\n"
    "    iftype A <: U8 then Foo else Foo end\n"));

  // An early return.
  TEST_COMPILE(RECOVER_BRANCHES(
    "  fun f(c: Bool): Foo val =>\n"
    "    if c then return iftype A <: U8 then Foo else Foo end end\n"
    "    recover Foo end\n"));

  // The value of a branch is its last expression.
  TEST_COMPILE(RECOVER_BRANCHES(
    "  fun f() =>\n"
    "    take(iftype A <: U8 then side(); Foo else side(); (Foo) end)\n"));
}


TEST_F(IftypeTest, PartialAppIftypeBoundArgRejectedCases)
{
  // An iftype with a valid type of its own, passed as a bound argument of a
  // partial application, does not recover constructors or retype per branch.
  auto expect_untyped_capture_err = [&](const char* src)
  {
    TEST_ERROR_FRAME(src,
      "argument not assignable to parameter",
      "is not a subtype of");

    errormsg_t* e = nth_error(0);
    ASSERT_NE((void*)NULL, e);

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      EXPECT_EQ(nullptr, strstr(f->msg, "this branch's value has type"))
        << f->msg;
  };

  const char* const prefix =
    "class Foo\n"
    "  new create() => None\n"
    "  new trn mk_trn() => None\n"
    "  new box mk_box() => None\n"
    "  new hold(b: Bar ref) => None\n"
    "class Bar\n"
    "  new create() => None\n"
    "struct S[X: Any #read]\n"
    "  new create() => None\n"
    "class Holder\n"
    "  new create(x: Foo val) => None\n"
    "type FooVal is Foo val\n"
    "interface val I1\n"
    "  fun take(x: Foo val)\n"
    "interface val I2\n"
    "  fun take(x: Foo val)\n"
    "actor Recv\n"
    "  new create() => None\n"
    "  be take_be(x: Foo val) => None\n"
    "class G[A: Any #read, B: Any #read]\n"
    "  fun take(x: Foo val) => None\n"
    "  fun box take_this(x: this->Foo ref) => None\n"
    "  fun take_alias(x: FooVal) => None\n"
    "  fun take_a(x: A) => None\n"
    "  fun take_s(x: S[A] val) => None\n"
    "  fun take_gen[X: Any #read](u: X, x: Foo val) => None\n"
    "  fun side() => None\n";

  const char* const suffix =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8, U16]\n";

  const char* const subtype_errs[] =
  {
    "  fun f() => this~take(Foo)()\n",
    "  fun f() => this~take(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f() =>\n"
    "    this~take(where x = iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f() =>\n"
    "    this~take(iftype A <: U8 then\n"
    "      iftype B <: U16 then Foo else Foo end\n"
    "    else Foo end)()\n",
    "  fun f() =>\n"
    "    this~take((side(); iftype A <: U8 then Foo else Foo end))()\n",
    "  fun f(v: Foo val) =>\n"
    "    this~take(iftype A <: U8 then Foo else v end)()\n",
    "  fun f() =>\n"
    "    this~take(iftype A <: U8 then Foo.mk_trn() else Foo.mk_trn() end)()\n",
    "  fun f() =>\n"
    "    this~take(iftype A <: U8 then Foo.mk_box() else Foo.mk_box() end)()\n",
    "  fun f() =>\n"
    "    this~take_alias(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f(r: Recv) =>\n"
    "    r~take_be(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f() =>\n"
    "    Holder~create(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f(r: (I1 | I2)) =>\n"
    "    r~take(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f(r: (I1 & I2)) =>\n"
    "    r~take(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun val f() =>\n"
    "    this~take_this(iftype A <: U8 then Foo else Foo end)()\n",
    "  fun f(a: A) =>\n"
    "    this~take_gen(a, iftype A <: U8 then Foo else Foo end)()\n",
    // Inside an unrelated enclosing iftype (parameter does not name B).
    "  fun f() =>\n"
    "    iftype B <: U16 then\n"
    "      this~take(iftype A <: U8 then Foo else Foo end)()\n"
    "    end\n",
    // Same-type struct branches fold to S[A] ref^ (not a struct union).
    "  fun f() =>\n"
    "    this~take_s(iftype A <: U8 then S[A] else S[A] end)()\n",
    // A jumping branch with a standalone-typable sibling keeps its own type.
    "  fun f() ? =>\n"
    "    this~take(\n"
    "      iftype A <: U8 then\n"
    "        error\n"
    "      else\n"
    "        Foo\n"
    "      end)()\n",
    // Own type (U8 | A) is not a subtype of A (no constructor recovery).
    "  fun f(a: A) =>\n"
    "    this~take_a(iftype A <: U8 then U8(1) else a end)()\n",
  };

  for(const char* body : subtype_errs)
  {
    std::string src = std::string(prefix) + body + suffix;
    SCOPED_TRACE(body);
    expect_untyped_capture_err(src.c_str());
  }

  {
    const char* const num_src =
      "class G[A: (U8 | String)]\n"
      "  fun take(x: A) => None\n"
      "  fun f(a: A) =>\n"
      "    this~take(iftype A <: U8 then 1 else a end)()\n"
      "actor Main\n"
      "  new create(env: Env) => G[U8]\n";
    expect_untyped_capture_err(num_src);
  }

  // Consumed iso^ and unconsumed iso receivers fail the same way as plain Foo.
  {
    const char* const consumed_iso_srcs[] =
    {
      "class Foo\n"
      "  new create() => None\n"
      "class Recv\n"
      "  new create() => None\n"
      "  fun ref take(x: Foo val) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(r: Recv iso) => (consume r)~take(Foo)\n",

      "class Foo\n"
      "  new create() => None\n"
      "class Recv\n"
      "  new create() => None\n"
      "  fun ref take(x: Foo val) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f[A: Any val](r: Recv iso) =>\n"
      "    (consume r)~take(iftype A <: U8 then Foo else Foo end)\n",
    };

    for(const char* src : consumed_iso_srcs)
    {
      SCOPED_TRACE(src);
      expect_untyped_capture_err(src);
    }

    const char* const unconsumed_iso_srcs[] =
    {
      "class Foo\n"
      "  new create() => None\n"
      "class Recv\n"
      "  new create() => None\n"
      "  fun ref take(x: Foo val) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(r: Recv iso) => r~take(Foo)\n",

      "class Foo\n"
      "  new create() => None\n"
      "class Recv\n"
      "  new create() => None\n"
      "  fun ref take(x: Foo val) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f[A: Any val](r: Recv iso) =>\n"
      "    r~take(iftype A <: U8 then Foo else Foo end)\n",

      "class Foo\n"
      "  new create() => None\n"
      "class Recv\n"
      "  new create() => None\n"
      "  fun ref take(x: Foo val) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f[A: Any val, B: Any val](r: Recv iso, v: Foo val) =>\n"
      "    r~take(iftype A <: U8 then\n"
      "      iftype B <: U16 then Foo else Foo end\n"
      "    else v end)\n",
    };

    for(const char* src : unconsumed_iso_srcs)
    {
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src, "receiver type is not a subtype of target type");
    }
  }

  // Failing branches still report per-branch errors, whether the iftype has
  // its own type or another branch fell back to the declared target.
  {
    const char* const branch_errs[] =
    {
      "  fun f() =>\n"
      "    this~take(iftype A <: U8 then Foo else Bar end)()\n",
      "  fun f(b: Bar ref) =>\n"
      "    this~take(iftype A <: U8 then Foo.hold(b) else Foo end)()\n",
    };

    for(const char* body : branch_errs)
    {
      std::string src = std::string(prefix) + body + suffix;
      SCOPED_TRACE(body);
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "this branch's value has type");
    }

    const char* const fallback_sibling_err =
      "trait val Named\n"
      "primitive N is Named\n"
      "class Bar\n"
      "  new create() => None\n"
      "class Foo\n"
      "  new hold(b: Bar ref) => None\n"
      "class BoxNamed[X: Named val]\n"
      "  new create() => None\n"
      "class G[A: Any val]\n"
      "  fun take_val(x: Any val) => None\n"
      "  fun f(b: Bar ref) =>\n"
      "    this~take_val(\n"
      "      iftype A <: Named val then BoxNamed[A] else Foo.hold(b) end)()\n"
      "actor Main\n"
      "  new create(env: Env) => G[N]\n";
    TEST_ERROR_FRAME(fallback_sibling_err,
      "argument not assignable to parameter",
      "this branch's value has type");
  }
}


TEST_F(IftypeTest, PartialAppIftypeBoundArgAcceptedCases)
{
  // Struct branches cannot form a union, so they fall back to the parameter.
  TEST_COMPILE(
    "struct S[X: Any #read]\n"
    "  new create() => None\n"
    "class G[A: Any #read]\n"
    "  fun take(x: S[A] val) => None\n"
    "  fun f() =>\n"
    "    this~take(iftype A <: U8 then S[U8] else S[A] end)()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8].f()\n"
    "    G[U16].f()\n");

  // Branch types invalid outside the iftype fall back to the declared target.
  TEST_COMPILE(
    "trait val Named\n"
    "primitive N is Named\n"
    "interface val H1\n"
    "  fun ping(): U8\n"
    "interface val H2\n"
    "  fun pong(): U8\n"
    "class Foo\n"
    "  new create() => None\n"
    "  new iso mk_iso() => None\n"
    "  fun ping(): U8 => 1\n"
    "  fun pong(): U8 => 2\n"
    "class BoxNamed[X: Named val]\n"
    "  new create() => None\n"
    "  new iso mk_iso() => None\n"
    "  fun ping(): U8 => 3\n"
    "  fun pong(): U8 => 4\n"
    "interface val I1\n"
    "  fun take(x: H1 val)\n"
    "interface val I2\n"
    "  fun take(x: H2 val)\n"
    "primitive P is (I1 & I2)\n"
    "  fun take(x: Any val) => None\n"
    "class G[A: Any val, B: Any #read]\n"
    "  fun side() => None\n"
    "  fun take_val(x: Any val) => None\n"
    "  fun take2(n: U8, x: Any val) => None\n"
    "  fun box take_this(x: this->Any ref) => None\n"
    "  fun take_ref_b(x: (Any ref | B)) => None\n"
    "  fun direct_then_ctor_else() =>\n"
    "    let f: {(): None} box =\n"
    "      this~take_val(\n"
    "        iftype A <: Named val then BoxNamed[A] else Foo end)\n"
    "    f()\n"
    "  fun right_branch_ctor_then() =>\n"
    "    this~take_val(\n"
    "      iftype B <: U16 then Foo\n"
    "      elseif A <: Named val then BoxNamed[A]\n"
    "      else None\n"
    "      end)()\n"
    "  fun left_branch_nested_then() =>\n"
    "    this~take_val(\n"
    "      iftype B <: U16 then\n"
    "        iftype A <: Named val then BoxNamed[A] else Foo end\n"
    "      else\n"
    "        Foo\n"
    "      end)()\n"
    "  fun direct_then_narrowed_elseif(b: B) =>\n"
    "    this~take_ref_b(\n"
    "      iftype A <: Named val then BoxNamed[A]\n"
    "      elseif B <: U16 then U16(1)\n"
    "      else b\n"
    "      end)()\n"
    "  fun direct_then_none_else() =>\n"
    "    this~take_val(\n"
    "      iftype A <: Named val then BoxNamed[A] else None end)()\n"
    "  fun named_unbound_and_seq() =>\n"
    "    this~take2(\n"
    "      where x = iftype A <: Named val then BoxNamed[A] else Foo end)(1)\n"
    "    this~take_val(\n"
    "      (side(); iftype A <: Named val then BoxNamed[A] else Foo end))()\n"
    "  fun union_and_this_recv(r: (I1 | I2)) =>\n"
    "    r~take(\n"
    "      iftype A <: Named val then BoxNamed[A].mk_iso()\n"
    "      else Foo.mk_iso()\n"
    "      end)()\n"
    "    this~take_this(\n"
    "      iftype A <: Named val then BoxNamed[A].mk_iso()\n"
    "      else Foo.mk_iso()\n"
    "      end)()\n"
    "  fun jumping_else() ? =>\n"
    "    this~take_val(\n"
    "      iftype A <: Named val then BoxNamed[A] else error end)()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g1 = G[N, U16]\n"
    "    g1.direct_then_ctor_else()\n"
    "    g1.right_branch_ctor_then()\n"
    "    g1.left_branch_nested_then()\n"
    "    g1.direct_then_narrowed_elseif(1)\n"
    "    g1.direct_then_none_else()\n"
    "    g1.named_unbound_and_seq()\n"
    "    g1.union_and_this_recv(P)\n"
    "    try g1.jumping_else()? end\n"
    "    let g2 = G[N, U32]\n"
    "    g2.direct_then_ctor_else()\n"
    "    g2.right_branch_ctor_then()\n"
    "    g2.left_branch_nested_then()\n"
    "    g2.direct_then_narrowed_elseif(1)\n"
    "    g2.direct_then_none_else()\n"
    "    g2.named_unbound_and_seq()\n"
    "    g2.union_and_this_recv(P)\n"
    "    try g2.jumping_else()? end\n"
    "    let g3 = G[U8, U16]\n"
    "    g3.direct_then_ctor_else()\n"
    "    g3.right_branch_ctor_then()\n"
    "    g3.left_branch_nested_then()\n"
    "    g3.direct_then_narrowed_elseif(1)\n"
    "    g3.direct_then_none_else()\n"
    "    g3.named_unbound_and_seq()\n"
    "    g3.union_and_this_recv(P)\n"
    "    try g3.jumping_else()? end\n"
    "    let g4 = G[U8, U32]\n"
    "    g4.direct_then_ctor_else()\n"
    "    g4.right_branch_ctor_then()\n"
    "    g4.left_branch_nested_then()\n"
    "    g4.direct_then_narrowed_elseif(1)\n"
    "    g4.direct_then_none_else()\n"
    "    g4.named_unbound_and_seq()\n"
    "    g4.union_and_this_recv(P)\n"
    "    try g4.jumping_else()? end\n");

  // When one tuple element falls back, the capture still uses the parameter's
  // written type even when the combined tuple union already fits the parameter.
  TEST_COMPILE(
    "trait val Named\n"
    "primitive N is Named\n"
    "class BoxNamed[X: Named val]\n"
    "  new val create() => None\n"
    "class Foo\n"
    "  new create() => None\n"
    "primitive G[A: Any val]\n"
    "  fun take_vals(x: (Any val, Any val)) => None\n"
    "  fun take_val_tag(x: (Any val, Any tag)) => None\n"
    "  fun ephemeral_tuple_elem(s: String iso) =>\n"
    "    this~take_vals(\n"
    "      iftype A <: Named val then (BoxNamed[A], consume s)\n"
    "      else (None, \"hi\")\n"
    "      end)()\n"
    "  fun val_lambda_sendability(): {(): None} val =>\n"
    "    this~take_val_tag(\n"
    "      iftype A <: Named val then (BoxNamed[A], Foo)\n"
    "      else (None, None)\n"
    "      end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[N].ephemeral_tuple_elem(recover String end)\n"
    "    G[U8].ephemeral_tuple_elem(recover String end)\n"
    "    G[N].val_lambda_sendability()()\n"
    "    G[U8].val_lambda_sendability()()\n");

  // Declared-target fallback during deferred literal coercion.
  TEST_COMPILE(
    "trait val Named\n"
    "primitive N is Named\n"
    "class BoxNamed[X: Named val]\n"
    "  new val create() => None\n"
    "class Holder[X: Any #read]\n"
    "  new val create() => None\n"
    "class G[A: Any val, B: Any #read]\n"
    "  fun take(x: ((U8, Any val) | B)) => None\n"
    "  fun take_gen[T: Any #read](\n"
    "    x: ((U8, Any val) | Holder[T] val), u: T)\n"
    "  =>\n"
    "    None\n"
    "  fun deferred_elseif(b: B) =>\n"
    "    this~take(\n"
    "      iftype B <: U16 then U16(1)\n"
    "      elseif A <: Named val then (1, BoxNamed[A])\n"
    "      else b\n"
    "      end)()\n"
    "  fun deferred_nested_then(b: B) =>\n"
    "    this~take(\n"
    "      iftype B <: U16 then\n"
    "        iftype A <: Named val then (1, BoxNamed[A]) else U16(1) end\n"
    "      else\n"
    "        b\n"
    "      end)()\n"
    "  fun deferred_multi_literal() =>\n"
    "    this~take(\n"
    "      iftype A <: Named val then (1, BoxNamed[A])\n"
    "      elseif B <: U16 then U16(1)\n"
    "      else (2, None)\n"
    "      end)()\n"
    "  fun deferred_generic_unify(b: B) =>\n"
    "    this~take_gen(\n"
    "      iftype A <: Named val then (1, BoxNamed[A])\n"
    "      elseif B <: U16 then Holder[U16]\n"
    "      else (U8(2), None)\n"
    "      end,\n"
    "      b)()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g1 = G[N, U16]\n"
    "    g1.deferred_elseif(1)\n"
    "    g1.deferred_nested_then(1)\n"
    "    g1.deferred_multi_literal()\n"
    "    g1.deferred_generic_unify(1)\n"
    "    let g2 = G[N, U32]\n"
    "    g2.deferred_elseif(1)\n"
    "    g2.deferred_nested_then(1)\n"
    "    g2.deferred_multi_literal()\n"
    "    g2.deferred_generic_unify(1)\n"
    "    let g3 = G[U8, U16]\n"
    "    g3.deferred_elseif(1)\n"
    "    g3.deferred_nested_then(1)\n"
    "    g3.deferred_multi_literal()\n"
    "    g3.deferred_generic_unify(1)\n"
    "    let g4 = G[U8, U32]\n"
    "    g4.deferred_elseif(1)\n"
    "    g4.deferred_nested_then(1)\n"
    "    g4.deferred_multi_literal()\n"
    "    g4.deferred_generic_unify(1)\n");

  // Bare-lambda branches with different signatures combine as the parameter.
  TEST_COMPILE(
    "class G[A: Any val]\n"
    "  fun take(cb: @{(A): U32}) => None\n"
    "  fun f() =>\n"
    "    this~take(\n"
    "      iftype A <: U32 then @{(x: U32): U32 => x}\n"
    "      else @{(x: A): U32 => 7}\n"
    "      end)()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U32].f()\n"
    "    G[Bool].f()\n");

  // Capture takes the parameter's written type inside an enclosing iftype.
  TEST_COMPILE(
    "class BoxF[X: Any #read]\n"
    "  new create() => None\n"
    "class G[A: (U8 | String), B: Any #read]\n"
    "  fun take_box[X: Any #read](x: BoxF[X] val) => None\n"
    "  fun take_a(x: A) => None\n"
    "  fun f(a: A) =>\n"
    "    iftype A <: U8 then\n"
    "      this~take_box[A](iftype B <: U16 then BoxF[U8] else BoxF[A] end)()\n"
    "      this~take_a(iftype B <: U16 then 1 else a end)()\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8, U16].f(1)\n"
    "    G[U8, U32].f(1)\n"
    "    G[String, U16].f(\"\")\n");

  TEST_COMPILE(
    "class Foo\n"
    "  new create() => None\n"
    "class G[A: Any val]\n"
    "  fun take_ref(x: Foo ref) => None\n"
    "  fun take_box(x: Foo box) => None\n"
    "  fun f() =>\n"
    "    this~take_ref(iftype A <: U8 then Foo else Foo end)()\n"
    "    this~take_box(iftype A <: U8 then Foo else Foo end)()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8].f()\n"
    "    G[U16].f()\n");
}


// A constructor call is recovered to the capability of the type that an alias
// stands for.

#define RECOVER_TO_ALIAS(body) \
  "class Bar\n" \
  "class Foo\n" \
  "  let b: Bar box\n" \
  "  new create() => b = Bar\n" \
  "  new hold(b': Bar box) => b = b'\n" \
  "type FooRef is Foo ref\n" \
  "type FooTrn is Foo trn\n" \
  "type FooVal is Foo val\n" \
  "class H\n" \
  "  var r: FooRef = Foo\n" \
  "  var t: FooTrn = Foo\n" \
  "  var v: FooVal = Foo\n" \
  "  new create() => None\n" \
  "primitive P\n" \
  "  fun take(x: FooVal) => None\n" \
  body \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    P\n"


TEST_F(IftypeTest, ConstructorRecoveredToAlias)
{
  TEST_COMPILE(RECOVER_TO_ALIAS(
    "  fun a(h: H iso, h': H trn) =>\n"
    "    h.v = Foo\n"
    "    h'.t = Foo\n"
    "    take(Foo)\n"
    "  fun b[A: Any val](h: H iso) =>\n"
    "    h.v = iftype A <: U8 then Foo else Foo end\n"
    "    take(iftype A <: U8 then Foo else Foo end)\n"
    "  fun c[A: Any val](): FooVal =>\n"
    "    iftype A <: U8 then Foo else Foo end\n"));
}


TEST_F(IftypeTest, ConstructorRecoveredToAliasIsNotIsolated)
{
  const char* const srcs[] =
  {
    // The Foo would refer to `b`, which can still be used outside of `h`.
    RECOVER_TO_ALIAS(
      "  fun f(h: H iso, b: Bar ref) =>\n"
      "    h.r = Foo.hold(b)\n"),
    RECOVER_TO_ALIAS(
      "  fun f[A: Any val](h: H iso, b: Bar ref) =>\n"
      "    h.r = iftype A <: U8 then Foo.hold(b) else Foo.hold(b) end\n"),
    // A trn argument is safe for a trn, but the trn isn't safe for an iso.
    RECOVER_TO_ALIAS(
      "  fun f(h: H iso, b: Bar trn) =>\n"
      "    h.t = Foo.hold(consume b)\n"),
    RECOVER_TO_ALIAS(
      "  fun f[A: Any val](h: H iso, b: Bar trn) =>\n"
      "    h.t = iftype A <: U8 then Foo.hold(consume b) else Foo end\n"),
  };

  for(const char* src : srcs)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "not safe to write right side to left side");
  }
}


// The receiver of a method call is recovered before its arguments are. So
// receiver recovery uses the capability that a constructor call in an argument
// gives, including one in an iftype branch.

#define RECOVER_RECEIVER(type, body) \
  "class Foo\n" \
  "  new create() => None\n" \
  "  new trn unique() => None\n" \
  "  new val constant() => None\n" \
  "class Bar[A: Any #read]\n" \
  "  new create() => None\n" \
  "  new hold(x: Foo val) => None\n" \
  "  new hold_pointer(x: Pointer[A] box) => None\n" \
  "  fun ref foo(x: Foo val) => None\n" \
  "  fun ref foo_iso(x: Foo iso) => None\n" \
  "  fun ref foo_trn(x: Foo trn) => None\n" \
  "  fun ref pointer(x: Pointer[A] val) => None\n" \
  "  fun ref pointer_box(x: Pointer[A] box) => None\n" \
  "  fun ref pointer_tag(x: Pointer[A] tag) => None\n" \
  "  fun ref default(\n" \
  "    x: Foo val = iftype A <: U8 then Foo else Foo end)\n" \
  "  =>\n" \
  "    None\n" \
  "class G[A: Any #read]\n" \
  "  fun take(b: Bar[A] iso) => None\n" \
  "  fun f(b: Bar[A] " type ", c: Bar[A] " type ", v: Foo val,\n" \
  "    p: Pointer[U8] val, q: Pointer[A] val)\n" \
  "  =>\n" \
  body \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    G[U8]\n"


TEST_F(IftypeTest, ConstructorBranchArgumentAfterReceiverRecovery)
{
  // The receiver needs no recovery.
  TEST_COMPILE(RECOVER_RECEIVER("ref",
    "    b.foo(iftype A <: U8 then Foo else Foo end)\n"
    "    b.>foo(iftype A <: U8 then Foo else v end)\n"
    "    b.pointer(iftype A <: U8 then Pointer[U8] else Pointer[A] end)\n"));

  // The arguments are sendable without automatic recovery.
  TEST_COMPILE(RECOVER_RECEIVER("iso",
    "    b.foo(iftype A <: U8 then v else recover Foo end end)\n"
    "    b.pointer(iftype A <: U8 then p else q end)\n"
    "    b.>pointer(iftype A <: U8 then p else q end)\n"
    "    b.foo(iftype A <: U8 then Foo.constant() else v end)\n"));

  // Each branch is safe to write, though the parameter's type isn't.
  TEST_COMPILE(RECOVER_RECEIVER("iso",
    "    b.pointer_box(q)\n"
    "    b.pointer_box(iftype A <: U8 then p else q end)\n"
    "    b.>pointer_box(iftype A <: U8 then p else q end)\n"));
  TEST_COMPILE(RECOVER_RECEIVER("iso",
    "    take((consume b).>pointer_box(q))\n"
    "    take((consume c).>pointer_box(iftype A <: U8 then p else q end))\n"));

  // A default argument has no alias in the caller.
  TEST_COMPILE(RECOVER_RECEIVER("iso", "    b.default()\n"));

  // A trn^ constructor call is safe to write into a trn receiver.
  TEST_COMPILE(RECOVER_RECEIVER("trn",
    "    b.foo(Foo.unique())\n"
    "    b.foo(iftype A <: U8 then Foo.unique() else v end)\n"));
}


TEST_F(IftypeTest, ConstructorBranchArgumentPreventsReceiverRecovery)
{
  const char* const bodies[] =
  {
    // A constructor call as the argument, without an iftype.
    RECOVER_RECEIVER("iso", "    b.foo(Foo)\n"),
    RECOVER_RECEIVER("trn", "    b.foo(Foo)\n"),
    RECOVER_RECEIVER("iso", "    b.pointer(Pointer[A])\n"),
    RECOVER_RECEIVER("iso", "    b.>pointer(Pointer[A])\n"),

    RECOVER_RECEIVER("iso",
      "    b.foo(iftype A <: U8 then Foo else Foo end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.foo_iso(iftype A <: U8 then Foo else Foo end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.foo_trn(iftype A <: U8 then Foo else Foo end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.foo(iftype A <: U8 then Foo else v end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.foo(iftype A <: U8 then v else\n"
      "      iftype A <: U16 then v else Foo end end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.>foo(iftype A <: U8 then Foo else v end)\n"),
    RECOVER_RECEIVER("trn",
      "    b.foo(iftype A <: U8 then Foo else Foo.unique() end)\n"),
    RECOVER_RECEIVER("trn",
      "    b.foo(iftype A <: U8 then Foo.unique() else Foo end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.foo(iftype A <: U8 then Foo else Foo.constant() end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.pointer(iftype A <: U8 then Pointer[U8] else q end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.pointer(iftype A <: U8 then p else Pointer[A] end)\n"),
    RECOVER_RECEIVER("iso",
      "    b.>pointer(iftype A <: U8 then p else Pointer[A] end)\n"),
    // The value goes to a tag, but the constructor call gives a ref.
    RECOVER_RECEIVER("iso",
      "    b.pointer_tag(iftype A <: U8 then Pointer[U8] else q end)\n"),
  };

  for(const char* src : bodies)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "receiver type is not a subtype of target type");
  }
}


TEST_F(IftypeTest, ArgumentWithSafeCombinedType)
{
  // @ is a Foo ref. With q, it makes a Foo tag, which is safe to write into an
  // iso. That's enough for an `if`, also if it's in a branch of an `iftype`.
  // The branches of an `iftype` itself each have to be safe.
  const struct { const char* value; bool safe; } cases[] =
  {
    {"if true then @ else q end", true},
    {"if true then iftype A <: U8 then @ else q end else q end", true},
    {"iftype A <: U8 then q else q end", true},
    {"iftype A <: U8 then if true then @ else q end else q end", true},
    {"iftype A <: U8 then q else (if true then @ else q end) end", true},
    {"iftype A <: U8 then q elseif A <: U16 then\n"
      "      if true then @ else q end else q end", true},
    {"iftype A <: U8 then @ else q end", false},
    {"iftype A <: U8 then q else @ end", false},
    {"iftype A <: U8 then q elseif A <: U16 then @ else q end", false},
    {"iftype A <: U8 then @ else iftype A <: U16 then q else @ end end",
      false},
    {"iftype A <: U8 then q else iftype A <: U16 then q else @ end end", false}
  };

  const char* target = "receiver type is not a subtype of target type";

  // In a `recover`, a Foo ref from outside of it is a Foo tag.
  const struct { const char* before; const char* after; const char* ref;
    const char* error; } calls[] =
  {
    {"b.put(", ")", "p", target},
    {"b.>put(", ")", "Foo", target},
    {"t.put(", ")", "p", target},
    {"recover r.put(", ") end", "Foo",
      "can't call method on non-sendable object inside of a recover "
      "expression"},
    {"recover r.put(", ") end", "p", NULL},
    {"let k: K iso = K(", ")", "p",
      "right side must be a subtype of left side"},

    // An iftype in a tuple can't fit the parameter branch by branch.
    {"b.pair((", ", 1))", "p", NULL},
    {"let k: K iso = K.pair((", ", 1))", "p", NULL}
  };

  for(const auto& c : cases)
  {
    for(const auto& call : calls)
    {
      std::string value = c.value;

      for(size_t at = value.find('@'); at != std::string::npos;
        at = value.find('@'))
        value.replace(at, 1, call.ref);

      std::string src = std::string(
        "class Foo\n"
        "  new create() => None\n"
        "class Bar\n"
        "  fun ref put(x: Foo tag) => None\n"
        "  fun ref pair(x: (Foo tag, U8)) => None\n"
        "class K\n"
        "  new create(x: Foo tag) => None\n"
        "  new pair(x: (Foo tag, U8)) => None\n"
        "primitive P\n"
        "  fun f[A: Any val](b: Bar iso, t: Bar trn, r: Bar ref, p: Foo ref,\n"
        "    q: Foo tag)\n"
        "  =>\n"
        "    ") + call.before + value + call.after + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.safe || (call.error == NULL))
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERROR(src.c_str(), call.error);
      }
    }
  }
}


TEST_F(IftypeTest, IftypeAndTupleArgument)
{
  // p is a Foo ref and q is a Foo tag, so together they are a Foo tag. That's
  // enough for an iftype in a tuple. An iftype of tuples needs each branch to
  // be safe.
  const struct { const char* value; bool safe; } cases[] =
  {
    {"(iftype A <: U8 then p else q end, 1)", true},
    {"(iftype A <: U8 then p else p end, 1)", false},
    {"iftype A <: U8 then (q, 1) else (q, 2) end", true},
    {"iftype A <: U8 then (p, 1) else (q, 1) end", false},
    {"iftype A <: U8 then (q, 1) else (p, 1) end", false}
  };

  const struct { const char* before; const char* error; } calls[] =
  {
    {"b.pair(", "receiver type is not a subtype of target type"},
    {"let k: K iso = K.pair(", "right side must be a subtype of left side"}
  };

  for(const auto& c : cases)
  {
    for(const auto& call : calls)
    {
      std::string src = std::string(
        "class Foo\n"
        "class Bar\n"
        "  fun ref pair(x: (Foo tag, U8)) => None\n"
        "class K\n"
        "  new pair(x: (Foo tag, U8)) => None\n"
        "primitive P\n"
        "  fun f[A: Any val](b: Bar iso, p: Foo ref, q: Foo tag) =>\n"
        "    ") + call.before + c.value + ")\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.safe)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERROR(src.c_str(), call.error);
      }
    }
  }
}


TEST_F(IftypeTest, UnsafeWriteToTupleOfFields)
{
  // One branch is a union of tuples.
  const char* src =
    "trait R\n"
    "class S is R\n"
    "class H\n"
    "  var r: R ref = S\n"
    "  var s: R ref = S\n"
    "primitive P\n"
    "  fun f[A: Any val](h: H iso, t: ((R ref, R ref) | (R ref, S ref)),\n"
    "    u: (R ref, R ref))\n"
    "  =>\n"
    "    (h.r, h.s) = iftype A <: U8 then t else u end\n";

  TEST_ERROR(src, "not safe to write right side to left side");
}


static std::string field_write(const char* write, const char* cap)
{
  return
    "class Foo\n"
    "  new ref create() => None\n"
    "class Bar\n"
    "  new ref create() => None\n"
    "type OrNone[A: Any #any] is (A | None)\n"
    "class G[A: Any #any, B: Any #any]\n"
    "  var a: (A | None) = None\n"
    "  var ab: (A | B | None) = None\n"
    "  var ar: (A | Foo ref | None) = None\n"
    "  var alias: OrNone[A] = None\n"
    "class H\n"
    "  var m: (Foo tag | String ref) = Foo\n"
    "  var t: Foo tag = Foo\n"
    "  var tv: (Foo trn | Foo val) = recover val Foo end\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](g: G[A, B] " + std::string(cap) +
    ",\n"
    "    h: H " + cap + ", c: Bool, r: Foo ref, t: Foo tag, v: Foo val,\n"
    "    b: Bar ref, u: ((Foo ref, U8) | (String ref, U8)), x: Foo trn) ?\n"
    "  =>\n"
    "    " + write + "\n"
    "    if c then error end\n";
}


TEST_F(IftypeTest, SafeWriteToField)
{
  const char* writes[] =
  {
    // The branch is a Foo tag.
    "g.a = iftype A <: Foo tag then (if c then r else t end) else error end",
    "h.m = iftype A <: U8 then (if c then r else t end) else t end",
    "(g.a) = iftype A <: Foo tag then None; if c then r else t end "
      "else error end",
    // The condition makes the type of the field sendable in the branch.
    "g.a = iftype A <: Foo tag then r else None end",
    "g.a = iftype A <: Foo tag then if c then r else error end else None end",
    "g.a = iftype A <: Bar tag then b elseif A <: Foo tag then r "
      "else None end",
    "g.a = iftype A <: Foo tag then (iftype A <: Foo tag then r else t end) "
      "else None end",
    "g.a = iftype A <: Foo #any then (iftype A <: Foo tag then r "
      "else None end) else None end",
    "g.a = iftype A <: Foo tag then (iftype B <: U8 then None else r end) "
      "else None end",
    "g.ab = iftype A <: Foo tag then (iftype B <: Bar tag then r "
      "else None end) else None end",
    "g.alias = iftype A <: Foo tag then r else None end",
    // The inner then branch never runs.
    "g.a = iftype A <: Foo tag then (iftype A <: Foo ref then r "
      "elseif A <: Foo tag then t else None end) else None end",
    // The type of the field is sendable without a narrowing.
    "h.t = iftype A <: U8 then r else t end",
    // The value of the if is a Foo tag.
    "h.m = if c then (iftype A <: U8 then r else t end) else t end",
    // The constructor call recovers to a val.
    "h.tv = Foo",
    "h.tv = if c then Foo else v end",
    "h.tv = match c | true => Foo else v end",
    "h.tv = while c do if c then break Foo end; v else v end",
    "h.tv = if c then Foo else consume x end",
    "h.tv = iftype A <: U8 then Foo else v end",
    "h.tv = iftype A <: U8 then (if c then Foo else v end) else v end",
    "h.tv = if c then (iftype A <: U8 then Foo else v end) else v end",

    "(g.a, let n: U8) = iftype A <: Foo tag then (r, 1) else (None, 2) end",
    "(g.a, let n: U8) = iftype A <: Foo tag then "
      "(if c then (r, 1) else (t, 1) end) else (None, 2) end",
    "(h.m, let n: U8) = if c then (r, 1) else (t, 1) end",
    "(h.m, let n: U8) = iftype A <: U8 then "
      "(if c then (r, 1) else (t, 1) end) else (t, 1) end",
    "(h.t, (g.a, _)) = iftype A <: Foo tag then (r, (r, r)) "
      "else (t, (None, r)) end",
    "(h.m, h.t) = iftype A <: U8 then (t, r) else (v, t) end"
  };

  for(const char* cap : {"iso", "trn"})
  {
    for(const char* write : writes)
    {
      std::string src = field_write(write, cap);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }
}


TEST_F(IftypeTest, UnsafeWriteToField)
{
  // `note` is true if only the type of the whole iftype is safe.
  struct
  {
    const char* write;
    bool note;
  } cases[] =
  {
    // If A is a Foo ref, the field gets r as a Foo ref.
    {"g.alias = iftype A <: Foo ref then r else None end", false},
    {"g.a = iftype A <: Foo ref then r elseif A <: Foo tag then t "
      "else None end", false},
    {"g.a = iftype A <: Foo tag then t elseif A <: Foo ref then r "
      "else None end", false},
    {"g.a = iftype A <: Foo ref then (if c then r else error end) "
      "else None end", false},
    {"g.a = iftype A <: Foo #any then (iftype A <: Foo ref then r "
      "else None end) else None end", false},
    // If the value is an iftype, its branches never count as one type.
    {"h.m = iftype A <: U8 then r else t end", true},
    {"h.m = iftype A <: U8 then t else r end", true},
    {"h.m = iftype A <: U8 then (iftype A <: U16 then r else t end) else t end",
      true},
    {"h.m = iftype A <: U8 then t elseif A <: U16 then r else t end", true},
    // The condition doesn't narrow the type of the field in the else branch.
    {"g.ar = iftype A <: Foo tag then None else r end", false},
    {"g.ar = iftype A <: Foo tag then None elseif A <: Bar tag then r "
      "else None end", false},
    // B can be anything.
    {"g.ab = iftype A <: Foo tag then r else None end", false},
    // The value of the if has to fit the field without the condition.
    {"g.ar = if c then (iftype A <: Foo tag then r else None end) "
      "else None end", false},

    {"(g.a, let n: U8) = iftype A <: Foo ref then (r, 1) else (None, 2) end",
      false},
    {"(h.m, let n: U8) = iftype A <: U8 then (r, 1) else (t, 2) end", true},
    {"(h.m, let n: U8) = iftype A <: U8 then u else (t, 1) end", false},
    {"(h.m, h.t) = iftype A <: U8 then (r, r) else (v, t) end", false},
    {"(h.t, (g.a, _)) = iftype A <: Foo ref then (r, (r, r)) "
      "else (t, (None, r)) end", false}
  };

  for(const char* cap : {"iso", "trn"})
  {
    for(auto& test : cases)
    {
      std::string src = field_write(test.write, cap);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "not safe to write right side to left side");

      bool note = false;

      for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
        f = f->frame)
      {
        if(strstr(f->msg, "every branch of an iftype must be safe") != NULL)
          note = true;
      }

      EXPECT_EQ(test.note, note);
    }
  }

  std::string joined = field_write(
    "h.m = iftype A <: U8 then r else t end", "iso");
  TEST_ERROR_FRAME(joined.c_str(),
    "not safe to write right side to left side",
    "every branch of an iftype must be safe to write. To write this value "
    "with the right side type, assign it to a local first");

  // Everything is safe to write to a ref.
  for(auto& test : cases)
  {
    std::string src = field_write(test.write, "ref");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


TEST_F(IftypeTest, WriteToTupleFromIntersectionOfTuples)
{
  // The type of i has an error. The write is still checked, one branch at a
  // time.
  const char* src =
    "class Foo\n"
    "class G[A: Any #any]\n"
    "  var a: (A | None) = None\n"
    "primitive P\n"
    "  fun f[A: Any #any](g: G[A] iso, i: ((Foo ref, U8) & (Foo tag, U8))) =>\n"
    "    (g.a, let n: U8) = iftype A <: Foo tag then i else (None, 2) end";

  TEST_ERROR(src, "is a tuple type, so it can't be a member of an intersection "
    "type");
}


TEST_F(IftypeTest, ArgumentWithSafeDeclaredType)
{
  // The value goes to a tag, and each branch is a val.
  TEST_COMPILE(RECOVER_RECEIVER("iso",
    "    b.pointer_tag(iftype A <: U8 then p else q end)\n"));

  TEST_COMPILE(
    "class Foo\n"
    "class Bar[A: Any tag]\n"
    "  fun ref note(x: A) => None\n"
    "class G[A: Any tag]\n"
    "  fun g(b: Bar[A] iso, a: A, f: Foo val) =>\n"
    "    b.note(iftype A <: Foo tag then f else a end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[Foo tag]\n");

  // Types that aren't a single named type.
  TEST_COMPILE(
    "trait T\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class Bar\n"
    "  fun ref opt(x: (U8 | None)) => None\n"
    "  fun ref put(x: T val) => None\n"
    "class G[A: Any #read]\n"
    "  fun g(b: Bar iso, t: T val, u: (C1 val | C2 val)) =>\n"
    "    b.opt(iftype A <: U8 then U8(1) else None end)\n"
    "    b.put(iftype A <: U8 then t else u end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[U8]\n");
}


TEST_F(IftypeTest, ConstructorBranchArgumentPreventsCallInRecover)
{
  // A call on an object from outside the recover needs sendable arguments.
  const char* const bodies[] =
  {
    RECOVER_RECEIVER("ref", "    recover b.foo(Foo) end\n"),
    RECOVER_RECEIVER("ref",
      "    recover b.foo(iftype A <: U8 then Foo else v end) end\n"),
  };

  for(const char* src : bodies)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "can't call method on non-sendable object inside of a "
      "recover expression");
  }

  TearDown();
  SetUp();
  TEST_COMPILE(RECOVER_RECEIVER("ref",
    "    recover b.foo(iftype A <: U8 then v else v end) end\n"
    // Each branch is sendable, though the parameter's type isn't.
    "    recover b.pointer_box(iftype A <: U8 then p else q end) end\n"));
}


TEST_F(IftypeTest, ConstructorBranchArgumentPreventsConstructorRecovery)
{
  // As for `Bar[A].hold(Foo)`, the inner constructor call isn't sendable.
  const char* const bodies[] =
  {
    RECOVER_RECEIVER("ref", "    take(Bar[A].hold(Foo))\n"),
    RECOVER_RECEIVER("ref",
      "    take(Bar[A].hold(iftype A <: U8 then Foo else v end))\n"),
  };

  for(const char* src : bodies)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "argument not assignable to parameter");
  }

  TearDown();
  SetUp();
  TEST_COMPILE(RECOVER_RECEIVER("ref",
    "    take(Bar[A].hold(iftype A <: U8 then v else v end))\n"
    // Each branch is sendable, though the parameter's type isn't.
    "    take(Bar[A].hold_pointer(iftype A <: U8 then p else q end))\n"));
}


TEST_F(IftypeTest, ConstructorBranchWithUnsafeArgumentIsNotRecovered)
{
  TEST_ERROR_FRAME(RECOVER_BRANCHES(
    "  fun f(b: Bar ref) =>\n"
    "    let x: Foo val = iftype A <: U8 then Foo.hold(b) else Foo end\n"),
    "right side must be a subtype of left side",
    "this branch's value has type Foo ref^, which isn't a subtype of "
    "Foo val^");
}


TEST_F(IftypeTest, ConstructorBranchIsNotRecoveredFromLocal)
{
  TEST_ERROR_FRAME(RECOVER_BRANCHES(
    "  fun f() =>\n"
    "    let x: Foo val = iftype A <: U8 then let y = Foo; y else Foo end\n"),
    "right side must be a subtype of left side",
    "this branch's value has type Foo ref, which isn't a subtype of "
    "Foo val^");
}


// Whether each type parameter reference in `ast` refers to a type parameter
// that `method` declares.
static bool refers_to_own_typeparams(ast_t* ast, ast_t* method)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def == NULL) || (ast_parent(def) != ast_childidx(method, 2)))
      return false;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!refers_to_own_typeparams(child, method))
      return false;
  }

  return true;
}


// The guard narrows X, but not in the constraint or the default argument of Y.
// The class gets its own copy of the method, so they have to refer to the X of
// that one.
TEST_F(IftypeTest, InheritedSpecializationTypeParamRefersToItsOwnMethod)
{
  const char* const type_params[] =
  {
    "[X: Any val, Y: X]",
    "[X: Any val, Y: Array[X] val]",
    "[X: Any val, Y: Any val = Array[X] val]",
    "[Y: X, X: Any val]",
    "[X: Any val, Z: Any val, Y: Array[Z] val]",
  };

  for(const char* params : type_params)
  {
    SCOPED_TRACE(params);
    TearDown();
    SetUp();

    std::string method = std::string("  fun f") + params + "(): U8";
    std::string src =
      "trait T\n" +
      method + " => 0\n" +
      method + " iftype X <: U8 => 1\n"
      "trait T2 is T\n"
      "class C is T2\n";
    DO(test_compile(src.c_str(), "verify"));

    ast_t* group = ast_get(lookup_type("C"), stringtab(opt.strtab, "f"));
    ASSERT_NE(group, nullptr);
    ASSERT_EQ(ast_id(group), TK_METHODGROUP);

    ast_t* spec = ast_childidx(group, 1);
    ASSERT_TRUE(refers_to_own_typeparams(ast_childidx(spec, 2), spec));
  }
}

TEST_F(IftypeTest, ErrorInTypeOfConditionIsReportedOnce)
{
  // The type is copied into the constraint of the narrowed type parameter.
  const char* arg = "type argument is outside its constraint";
  const char* view =
    "only 'this', refcaps, and type parameters can be viewpoints";

  struct
  {
    const char* method;
    const char* err;
  } const cases[] = {
    {"  fun f[A: Any #any]() =>\n"
      "    iftype A <: G[String] then None end\n", arg},
    {"  fun f[A: Any #any]() => None\n"
      "  fun f[A: Any #any]() iftype A <: G[String] => None\n", arg},
    {"  fun f[A: Any #any]() => None\n"
      "  fun f[A: Any #any]() iftype A <: U8 or A <: G[String] => None\n",
      arg},
    {"  fun f[A: Any #any]() =>\n"
      "    iftype A <: H[Foo box->Foo ref] then None end\n", view},
    {"  fun f[A: Any #any]() => None\n"
      "  fun f[A: Any #any]() iftype A <: H[Foo box->Foo ref] => None\n",
      view},
    {"  fun f[A: Any #any]() =>\n"
      "    {() => iftype A <: G[String] then None end}\n", arg},
    {"  fun f[A: H[Foo box->Foo ref]]() =>\n"
      "    iftype A <: Any ref then None end\n", view},
    {"  fun f[A: G[String]]() =>\n"
      "    iftype A <: Any ref then None end\n"
      "    iftype A <: Any ref then None end\n", arg},
    {"  fun f[A: Any #any]() =>\n"
      "    iftype A <: U8 then None elseif A <: G[String] then None end\n",
      arg},
    {"  fun f[A: Any #any, B: Any #any]() =>\n"
      "    iftype (A, B) <: (U8, G[String]) then None end\n", arg}};

  for(auto& test : cases)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(test.method);
    std::string src = std::string(
      "class Foo\n"
      "class G[X: U8]\n"
      "class H[X]\n"
      "primitive P\n") + test.method;
    TEST_ERROR(src.c_str(), test.err);
  }

  // The constraint of A isn't the same in each copy, so the lines after the
  // first differ.
  TearDown();
  SetUp();
  TEST_ERROR(
    "interface val I1\n"
    "  fun one(): U8\n"
    "interface val I2\n"
    "  fun two(): U8\n"
    "class val G[T: I2]\n"
    "class val H[T: Any val]\n"
    "primitive P\n"
    "  fun f[A: H[G[A]]]() =>\n"
    "    iftype A <: I1 then None end\n", arg);

  // Two errors in one type are still two.
  TearDown();
  SetUp();
  const char* src =
    "class Foo\n"
    "class G[X: U8]\n"
    "primitive P\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype A <: (G[String] | G[Foo]) then None end\n";
  const char* errs[] = {arg, arg, NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(IftypeTest, NarrowedToTypeParameterIsItsSubtype)
{
  // T has no constraint of its own.
  const char* src =
    "class B\n"
    "primitive P\n"
    "  fun f[R: Any val, T](t: T): (R | None) =>\n"
    "    iftype T <: R then\n"
    "      let r: R = t\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun g[S, R, T](t: T): (S | B ref | None) =>\n"
    "    iftype R <: S then\n"
    "      iftype T <: (R | B ref) then consume t else None end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, NarrowedToTypeParameterIsNotAnothersSubtype)
{
  const char* src =
    "primitive P\n"
    "  fun f[R: Any val, S: Any val, T](t: T): (R | None) =>\n"
    "    iftype T <: S then\n"
    "      let r: R = t\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_ERROR(src, "right side must be a subtype of left side");
}

TEST_F(IftypeTest, AliasedSubjectNarrows)
{
  // An alias of a ref, val or box has the same capability, so only a val gets
  // here.
  const char* src =
    "class Foo\n"
    "class Holder[A: Foo #read]\n"
    "  fun f(x: A): Foo val =>\n"
    "    iftype A! <: Foo val then x else recover Foo end end\n"
    "  fun g(x: A): Foo val => recover Foo end\n"
    "  fun g(x: A): Foo val iftype A! <: Foo val => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, AliasedSubjectOfTagIsNotAlwaysIso)
{
  // The alias of an iso and of a tag is a tag.
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Foo #send](x: A): Foo iso =>\n"
    "    iftype A! <: Foo tag then consume x else recover Foo end end\n";

  TEST_ERROR(src, "function body isn't the result type");
}

// Each `method` is in a primitive P. Foo has a method for a tag, a box and a
// ref receiver, and Bar has one for a tag.
static std::string modified_subject(const char* method)
{
  return std::string("class Foo\n"
    "  fun tag t(): U8 => 1\n"
    "  fun box b(): U8 => 2\n"
    "  fun ref r(): U8 => 3\n"
    "class Bar\n"
    "  fun tag t(): U8 => 4\n"
    "class H[X: Any #any]\n"
    "  let f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "class Hold[X: Any #any]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "  fun ref swap(f': X): X^ => f = consume f'\n"
    "class Rel[Y: Any #any, X: Y]\n"
    "trait Eq[X: Eq[X] #read]\n"
    "type D1 is (Foo tag | Foo box)\n"
    "type D2[Z] is (Z | D1)\n"
    "primitive P\n"
    "  fun f") + method + "\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
}

TEST_F(IftypeTest, ModifiedSubjectAllowsEachCapabilityThatTakesTheBranch)
{
  const char* same = "right side must be a subtype of left side";

  // A Foo iso takes a branch for `A! <: Foo tag`, and a Foo trn one for
  // `A! <: Foo box`.
  const char* programs[][2] =
  {
    {"[A: Foo #any](y: Foo ref) =>\n"
     "    iftype A! <: Foo tag then let z: A = y end", same},
    {"[A: Foo #any](y: Foo ref) =>\n"
     "    iftype A! <: Foo box then let z: A = y end", same},
    {"[A](y: Foo ref) =>\n"
     "    iftype A! <: Foo tag then let z: A = y end", same},
    {"[A: Foo #any](a: A) =>\n"
     "    iftype A! <: Foo #share then let z: A = a end", same},
    {"[A: Foo #any](a: A) =>\n"
     "    iftype A! <: Foo #read then let z: A = a end", same},
    {"[A: Any #any](a: A) =>\n"
     "    iftype A! <: (Foo tag | Bar box) then let z: A = a end", same},
    {"[A: Foo #any](a: A) =>\n"
     "    iftype A! <: (Any tag & Foo tag) then let z: A = a end", same},
    {"[A: Foo #any](a: A) =>\n"
     "    iftype A! <: D1 then let z: A = a end", same},
    {"[A: Foo #any](a: A) =>\n"
     "    iftype A! <: D2[Foo val] then let z: A = a end", same},

    // The bound comes from the constraint of another type parameter.
    {"[A: Foo #any, B: Foo tag](a: A) =>\n"
     "    iftype A! <: B then let z: A = a end", same},
    {"[A: Foo #any, C: Foo iso, B: C!](a: A) =>\n"
     "    iftype A! <: B then let z: A = a end", same},
    {"[A: Foo #any, B: Foo iso](a: A) =>\n"
     "    iftype A! <: B! then let z: A = a end", same},

    // B can be a Foo tag where A is a Foo iso.
    {"[A: Foo #any, B: Foo #any]() =>\n"
     "    iftype A! <: B then let z: (Rel[B, A] | None) = None end",
     "type argument is outside its constraint"},
    {"[A: Foo #any, B: Foo #any]() =>\n"
     "    iftype A! <: D2[B] then let z: (Rel[D2[B], A] | None) = None end",
     "type argument is outside its constraint"},

    // Nested conditions, and a tuple.
    {"[A: Any #any](a: A) =>\n"
     "    iftype A! <: Any tag then\n"
     "      iftype A <: Foo #any then let z: A = a end end", same},
    {"[A: Any #any](a: A) =>\n"
     "    iftype A <: Foo #any then\n"
     "      iftype A! <: Foo tag then let z: A = a end end", same},
    {"[A: Any #any](a: A) =>\n"
     "    iftype A! <: Foo #alias then\n"
     "      iftype A! <: Foo tag then let z: A = a end end", same},
    {"[A: Foo #any, B: Foo #any](a: A) =>\n"
     "    iftype (B, A!) <: (Foo tag, Foo tag) then let z: A = a end", same},

    // Capability sets without a type.
    {"[A: Foo #any, B: #share](a: A) =>\n"
     "    iftype A! <: B then let z: A = a end", same},
    {"[A: Foo #any, B: #read](a: A) =>\n"
     "    iftype A! <: B then let z: A = a end", same},

    // Nested conditions on a type parameter without a constraint.
    {"[A](a: A) =>\n"
     "    iftype A! <: Foo tag then\n"
     "      iftype A <: Foo #any then let z: A = a end end", same},
    {"[A](a: A) =>\n"
     "    iftype A! <: Foo box then\n"
     "      iftype A <: Any #any then let z: A = a end end", same},

    // Methods with a guard. In the second one, A is the constraint of B.
    {"[A: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any](a: A) iftype A! <: Foo tag => let z: A = a", same},
    {"[A: Foo #any, B: A](b: B) => None\n"
     "  fun f[A: Foo #any, B: A](b: B) iftype A! <: Foo tag => let z: B = b",
     same},
    {"[A: Foo #any, B: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any, B: Foo #any](a: A)\n"
     "    iftype B <: Foo tag and A! <: Foo tag => let z: A = a", same},
    {"[A: Foo #any, B: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any, B: Foo #any](a: A)\n"
     "    iftype A! <: Foo tag and B <: Foo tag => let z: A = a", same},
    {"[A: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any](a: A)\n"
     "    iftype A! <: Foo tag or A <: Foo box => let z: A = a", same},
    {"[A: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any](a: A)\n"
     "    iftype A <: Foo box or A! <: Foo tag => let z: A = a", same},

    // An object literal and a lambda.
    {"[A: Foo #any](h: Hold[A], y: Foo ref) =>\n"
     "    iftype A! <: Foo box then\n"
     "      let q = object\n"
     "        fun apply(b: Hold[A], z: A) => b.swap(consume z)\n"
     "      end\n"
     "      q(h, y)\n"
     "    end", "argument not assignable to parameter"},
    {"[A: Foo #any](h: Hold[A], y: Foo ref) =>\n"
     "    iftype A! <: Foo box then\n"
     "      let q = {(b: Hold[A], z: A) => b.swap(consume z)}\n"
     "      q(h, y)\n"
     "    end", "argument not assignable to parameter"},

    // The innermost branch runs for a Foo trn.
    {"[X: Foo #any, Y: Any val](s: Foo iso): (Foo iso^, Foo iso^) ? =>\n"
     "    iftype X! <: Foo box then\n"
     "      iftype Y <: Array[X] val then\n"
     "        iftype Y <: Array[Foo trn] val then (s, s) else error end\n"
     "      else error end\n"
     "    else error end",
     "can't use a consumed local or field in an expression"},

    {"[A: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any](a: A)\n"
     "    iftype A <: Foo val or A! <: Foo tag or A <: Foo ref => let z: A = a",
     same},
    {"[A: Foo #any](a: A) => None\n"
     "  new create() => None\n"
     "  new make[A: Foo #any](a: A) => None\n"
     "  new make[A: Foo #any](a: A) iftype A! <: Foo tag => let z: A = a",
     same},

    // `A^ <: Foo iso^` says that A is a Foo iso.
    {"[A: Foo #any](a: A) =>\n"
     "    iftype A^ <: Foo iso^ then let z: Foo iso = a end", same},
    {"[A: Foo #any, B: Foo iso](a: A) =>\n"
     "    iftype A^ <: B^ then let z: A = a end", same},

    // A guard with a tuple.
    {"[A: Foo #any, B: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any, B: Foo #any](a: A)\n"
     "    iftype (A!, B) <: (Foo tag, Foo tag) => let z: A = a", same},

    // Both conditions have a `!`, and one names the subject of the other. A Foo
    // iso takes the branch if B is a Foo tag.
    {"[A: Foo #any, B: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any, B: Foo #any](a: A)\n"
     "    iftype A! <: B and B! <: Foo tag => let z: A = a", same},
    {"[A: Foo #any, B: Foo #any](a: A) => None\n"
     "  fun f[A: Foo #any, B: Foo #any](a: A)\n"
     "    iftype B! <: Foo tag and A! <: B => let z: A = a", same},
    {"[A: Foo #any, B: Foo #any](a: A) =>\n"
     "    iftype (A!, B!) <: (B, Foo tag) then let z: A = a end", same},

    // A view of a trn is a box.
    {"[A: Any #any](x: box->A): (A^ | None) =>\n"
     "    iftype A! <: Foo box then x else None end",
     "function body isn't the result type"},

    // A trn takes the branch, and the constraint of Eq's type parameter is
    // #read.
    {"[A: Any #any](a: A) =>\n"
     "    iftype A! <: Eq[A] box then None end",
     "type argument is outside its constraint"}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program[0]);
    TearDown();
    SetUp();
    TEST_ERROR(modified_subject(program[0]).c_str(), program[1]);
  }
}

// Programs with `body` in a method of a primitive: on its own, in a lambda, and
// in an object literal.
static std::vector<std::string> in_each_literal(const char* params,
  const char* body)
{
  std::string head = std::string("trait T\n"
    "class Foo is T\n"
    "trait OnlyRef[X: T ref]\n"
    "trait NotIsoOrTrn[X: T #alias]\n"
    "trait OnlyVal[X: Foo val]\n"
    "trait IsoOrTag[X: (Foo iso | Foo tag)]\n"
    "trait TrnOrBox[X: (Foo trn | Foo box)]\n"
    "trait OnlyTag[X: Foo tag]\n"
    "trait OnlyBox[X: Foo box]\n"
    "trait OnlyIso[X: Foo iso]\n"
    "primitive P\n"
    "  fun take[X: T #any*](x: X!) => None\n"
    "  fun f[") + params + "]() =>\n    ";
  std::string tail = "\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  std::string lambda = head + "{() => " + body + " }" + tail;
  std::string literal = head + "object fun g() => " + body + " end" + tail;

  return {head + body + tail, lambda, literal};
}

TEST_F(IftypeTest, UnionWithAliasOfAStarTypeParameterKeepsItsCapabilities)
{
  // B can be a Foo box or a Foo tag, when A is a Foo trn or a Foo iso.
  for(const char* set : {"#any*", "#send*", "#any"})
  {
    for(const char* sup : {"#alias", "tag"})
    {
      std::string params = std::string("A: Foo ") + set + ", B: (A! | Foo ref)";
      std::string cond = std::string("iftype B <: Foo ") + sup + " then ";

      for(const auto& src : in_each_literal(params.c_str(),
        (cond + "let x: (OnlyRef[B] | None) = None end").c_str()))
      {
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }

      for(const auto& src : in_each_literal(params.c_str(),
        (cond + "let x: (NotIsoOrTrn[B] | None) = None end").c_str()))
      {
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }

  // The parameter of `take[B]` is a `B!`, so it takes `b'`.
  TearDown();
  SetUp();
  TEST_COMPILE("trait T\n"
    "class Foo is T\n"
    "primitive P\n"
    "  fun take[X: T #any*](x: X!) => None\n"
    "  fun f[A: Foo #any*, B: (A! | Foo ref)](b: B!) =>\n"
    "    {(b': B!) => iftype B <: Foo #alias then P.take[B](b') end }(b)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");
}

TEST_F(IftypeTest, ModifiedSubjectWithAStarConstraintNarrows)
{
  struct
  {
    const char* condition;

    // A trait that takes each A that meets the condition, and one that doesn't.
    const char* takes;
    const char* rejects;
  } const rows[] =
  {
    {"A! <: Foo val", "OnlyVal", "OnlyRef"},
    {"A! <: Foo tag", "IsoOrTag", "OnlyTag"},
    {"A! <: Foo tag", "IsoOrTag", "OnlyIso"},

    // An iso^ meets each of the next two, and none of the traits takes one.
    {"A! <: Foo iso", "None", "OnlyIso"},
    {"A^ <: Foo iso^", "None", "OnlyIso"},
    {"A^ <: Foo tag", "OnlyTag", "OnlyIso"}
  };

  for(const char* params : {"A: Foo #any*", "A: Foo #send*"})
  {
    for(const auto& row : rows)
    {
      std::string cond = std::string("iftype ") + row.condition + " then ";

      if(strcmp(row.takes, "None") != 0)
      {
        for(const auto& src : in_each_literal(params,
          (cond + "let x: (" + row.takes + "[A] | None) = None end").c_str()))
        {
          SCOPED_TRACE(src);
          TearDown();
          SetUp();
          TEST_COMPILE(src.c_str());
        }
      }

      for(const auto& src : in_each_literal(params,
        (cond + "let x: (" + row.rejects + "[A] | None) = None end").c_str()))
      {
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }
    }
  }

  // #send* has no trn or box.
  for(const auto& src : in_each_literal("A: Foo #any*",
    "iftype A! <: Foo box then let x: (TrnOrBox[A] | None) = None end"))
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  for(const auto& src : in_each_literal("A: Foo #any*",
    "iftype A! <: Foo box then let x: (OnlyBox[A] | None) = None end"))
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "type argument is outside its constraint");
  }
}

TEST_F(IftypeTest, ModifiedSubjectWithABoundOnTheAliasOfAStarTypeParameter)
{
  // With B = D trn, A is a D box, so X can be a D box. A D box isn't a D trn.
  const char* head =
    "class C\n"
    "class D\n"
    "trait NoBox[X: (C #any* | D trn)]\n"
    "trait WithBox[X: (C #any* | D trn | D box)]\n"
    "primitive P\n";
  const char* tail =
    "actor Main\n"
    "  new create(env: Env) => None\n";

  for(const char* set : {"#any*", "#send*"})
  {
    for(const char* form : {"iftype", "guard", "lambda"})
    {
      for(const char* use : {"NoBox", "WithBox"})
      {
        std::string sig = std::string("  fun f[B: (C ") + set +
          " | D trn), A: B!, X: (C #any | D #any)]()";
        std::string let = std::string("let x: (") + use +
          "[X] | None) = None";
        std::string src = std::string(head) + sig;

        if(form[0] == 'g')
          src += " => None\n" + sig + " iftype X! <: A => " + let + "\n";
        else if(form[0] == 'i')
          src += " => iftype X! <: A then " + let + " end\n";
        else
          src += " => {() => iftype X! <: A then " + let + " end }\n";

        src += tail;
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(use[0] == 'N')
        {
          TEST_ERROR(src.c_str(), "type argument is outside its constraint");
        } else {
          TEST_COMPILE(src.c_str());
        }
      }
    }
  }
}

TEST_F(IftypeTest, LiteralInABranchOnAModifiedSubjectWithAStarConstraint)
{
  // The condition around the literal doesn't narrow A in it, so A can be
  // anything there.
  const char* sig = "A: Foo #any*, B: Foo #any*";
  const char* outer = "iftype A! <: Foo iso then {() => ";

  for(const auto& src : in_each_literal(sig, (std::string(outer) +
    "iftype A! <: Foo val then let x: (OnlyVal[A] | None) = None end } "
    "end").c_str()))
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  for(const auto& src : in_each_literal(sig, (std::string(outer) +
    "iftype B! <: Foo tag then let x: (OnlyTag[B] | None) = None end } "
    "end").c_str()))
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "type argument is outside its constraint");
  }
}

TEST_F(IftypeTest, ValueInABranchOnAModifiedSubjectWithAStarConstraint)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun takes[B: Foo val](x: B) => None\n"
    "  fun a[A: Foo #any*](x: A!) =>\n"
    "    iftype A! <: Foo val then\n"
    "      let y: Foo val = x\n"
    "      takes[A](x)\n"
    "    end\n"
    "  fun b[A: Foo #any*](x: A!) =>\n"
    "    iftype A! <: Foo iso then let y: Foo iso = consume x end\n"
    "  fun c[A: Foo #send*](x: A!) => None\n"
    "  fun c[A: Foo #send*](x: A!) iftype A! <: Foo val => takes[A](x)\n"
    "  fun d[A: Foo #any*, B: Foo #any*](x: A!, y: B!) =>\n"
    "    iftype (A!, B!) <: (Foo val, Foo iso) then\n"
    "      takes[A](x)\n"
    "      let z: Foo iso = consume y\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ModifiedSubjectInGuardOfEachKindOfMethod)
{
  // G.g needs the narrowing. A Foo iso meets the second guard, but it can't be
  // the type argument of G.t.
  for(const char* method : {"primitive P\n  fun", "actor P\n  be",
    "class P\n  new"})
  {
    SCOPED_TRACE(method);
    std::string head = std::string("class Foo\n"
      "primitive G\n"
      "  fun g[X: Any val]() => None\n"
      "  fun t[X: Any tag]() => None\n") + method + " f[A]() => None\n"
      "  " + (strrchr(method, ' ') + 1) + " f[A]() iftype A! <: ";
    std::string tail = "[A]()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    TearDown();
    SetUp();
    TEST_COMPILE((head + "Foo val => G.g" + tail).c_str());

    TearDown();
    SetUp();
    TEST_ERROR((head + "Foo tag => G.t" + tail).c_str(),
      "type argument is outside its constraint");
  }
}

TEST_F(IftypeTest, SubjectInItsOwnConstraint)
{
  // The number of errors for a guard and for an iftype. An iftype has one
  // condition, so -1 leaves it out.
  struct { const char* params; const char* condition; int guard; int iftype; }
    cases[] =
  {
    {"A: Foo #any", "A! <: A", 1, 1},
    {"A: Foo #any", "A^ <: A", 1, 1},
    {"A: Foo #any", "A! <: Same[A]", 1, 1},
    {"A: Foo #any, B: Foo #any", "A! <: (A | B)", 1, 1},
    {"A: Foo #any, B: A", "A! <: B", 0, 0},
    {"A: Foo #any, B: A", "A <: B", 0, 0},
    {"A: Foo #any, B: Foo #any", "(A, B) <: (B, (B | None))", 1, 1},
    {"A: Foo #any, B: Foo #any", "(A!, B!) <: ((A | B), (B | A))", 2, 2},
    {"A, B: Foo #any", "A! <: B or A <: (A | Foo tag)", 1, -1},
    {"A", "A! <: (A | Foo box)", 1, 1},
    {"A", "A! <: (Foo ref | A) or A <: Foo box", 1, -1},

    // The narrowed type parameter leads to the one outside of the condition.
    // That one's constraint is the declared one, so it doesn't lead back.
    {"A: Foo #any, B: (A | None)", "A <: B", 0, 0},
    {"A: Foo #any, B: Same[A]", "A <: B", 0, 0},
    {"A: Foo #any, B: (A & Any #any)", "A! <: B", 0, 0},
    {"A: Foo #any, B: A!, C: B", "A <: C", 0, 0},
    {"A: Foo #any, B: (A | None)", "A <: B or A <: Foo val", 0, -1},
    {"A: Foo #any, B: A, C: B", "A <: C and C <: Foo box", 0, -1},
    {"A: Foo #any, B: A", "B! <: Foo box and A! <: B", 0, -1},
    {"A: Foo #any, B: A", "A! <: B and B! <: Foo box", 0, -1},
    {"A: Foo #any, B: A", "B! <: Foo tag and A! <: B!", 0, -1},
    {"A, B: A", "B! <: Foo box and A! <: B", 0, -1},

    // Each condition names the type parameter of the other one.
    {"A: Foo #any, B: Foo #any", "(A, B) <: (B, A)", 0, 0},
    {"A: Foo #any, B: Foo #any", "(A!, B!) <: (B, A)", 0, 0},
    {"A: Foo #any, B: Foo #any", "(A, B) <: ((B | None), (A | None))", 0, 0},
    {"A: Foo #any, B: Foo #any", "A <: B and A <: Foo box and B <: A", 0, -1},
    {"A, B: Foo #any", "A <: B and B! <: A", 0, -1},
    {"A, B: Foo #any", "(A, B!) <: (B, A)", 0, 0},

    // A type parameter can lead back to itself if none of the type parameters
    // on the way has a constraint of its own.
    {"A", "A! <: A", 0, 0},
    {"A, B: A", "A! <: B", 0, 0},
    {"A, B: A", "A^ <: B", 0, 0},
    {"A, B: A!", "A! <: B", 0, 0},
    {"A, B: A, C: B", "A! <: C", 0, 0},
    {"A, B", "(A!, B!) <: (B, A)", 0, 0},
    {"A, B", "(A!, B) <: (B, A)", 0, 0},
    {"A, B", "A! <: B and B! <: A", 0, -1},
    {"A, B", "A <: B and B! <: A", 0, -1}
  };

  const char* error = "can't appear directly in its own constraint";
  const char* errors[] = {error, error, error, NULL};

  for(const auto& c : cases)
  {
    std::string method = std::string("[") + c.params + "]()";
    std::string condition = std::string(" iftype ") + c.condition;
    std::string guard = method + " => None\n  fun f" + method + condition +
      " => None";
    std::string iftype = method + " =>\n   " + condition + " then None end";

    SCOPED_TRACE(method + condition);

    for(int i = 0; i < 2; i++)
    {
      int count = (i == 0) ? c.guard : c.iftype;
      std::string src = "type Same[X] is X\n" +
        modified_subject(((i == 0) ? guard : iftype).c_str());

      TearDown();
      SetUp();

      if(count == 0)
        TEST_COMPILE(src.c_str());
      else if(count > 0)
        DO(test_expected_errors(src.c_str(), "ir", &errors[3 - count]));
    }
  }
}

TEST_F(IftypeTest, ConditionsThatLeadBackToATypeParameter)
{
  // The branch knows what the conditions say about each type parameter.
  const char* prelude =
    "class C\n"
    "class D\n"
    "class Same[X: Any #any]\n"
    "interface val Show\n"
    "  fun show(): U8\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n";

  const char* methods[] =
  {
    // A is a B, and B is a Show.
    "  fun f[A: Any val, B: A](a: A): U8 => 0\n"
    "  fun f[A: Any val, B: A](a: A): U8\n"
    "    iftype A <: B and B <: Show\n"
    "  => a.show()",

    "  fun f[A: Any val, B: A](a: A) =>\n"
    "    iftype (A, B) <: (B, Show) then a.show() end",

    "  fun f[A: Any val, B: A](a: A) =>\n"
    "    iftype (B, A) <: (Show, B) then a.show() end",

    // A is an E, E is a B, and B is a Show.
    "  fun f[A: Any val, B: A, E: B](a: A): U8 => 0\n"
    "  fun f[A: Any val, B: A, E: B](a: A): U8\n"
    "    iftype B <: Show and A <: E\n"
    "  => a.show()",

    // The same if A has no constraint outside of the guard, or if two clauses
    // test A.
    "  fun f[A, B: A](a: A): U8 => 0\n"
    "  fun f[A, B: A](a: A): U8\n"
    "    iftype A <: (B & Any val) and B <: Show\n"
    "  => a.show()",

    "  fun f[A: Any val, B: A](a: A): U8 => 0\n"
    "  fun f[A: Any val, B: A](a: A): U8\n"
    "    iftype A <: B and A <: Any val and B <: Show\n"
    "  => a.show()",

    // An A is a B in both sides of the guard.
    "  fun f[A: C #any, B: A](b: B) => None\n"
    "  fun f[A: C #any, B: A](b: B) iftype A <: B or A <: C val =>\n"
    "    iftype B <: (A & C #send) then\n"
    "      let x: Same[A] = recover Same[B] end\n"
    "    end",

    "  fun f[A: C #any, B: C #any](a: A, b: B) =>\n"
    "    iftype B <: A then\n"
    "      iftype (A, B) <: (B, C val) then\n"
    "        let x: C val = a\n"
    "        let y: C val = b\n"
    "      end\n"
    "    end",

    "  fun f[A: (C val | D val), B: (C val | D val)](a: A, b: B) =>\n"
    "    iftype (A, B) <: (B, A) then\n"
    "      let x: B = a\n"
    "      let y: A = b\n"
    "    end",

    "  fun f[A: C #any, B: (A | None)](a: A) =>\n"
    "    iftype A <: B then let x: B = consume a end",

    // Without another constraint, each of them is the same as the others.
    "  fun f[A, B, E](e: E) =>\n"
    "    iftype (A, B, E) <: (B, E, A) then let x: B = consume e end",

    // The class of the literal has the guard's condition in a constraint.
    "  fun f[A: C #any, B: C #any](b: B) => None\n"
    "  fun f[A: C #any, B: C #any](b: B) iftype A <: B =>\n"
    "    {(b: B) => iftype B <: A then let x: A = consume b end }",

    "  fun f[A: C #any, B: C #any](b: B) => None\n"
    "  fun f[A: C #any, B: C #any](b: B) iftype A <: B =>\n"
    "    object\n"
    "      fun g(b: B) => iftype B <: A then let x: A = consume b end\n"
    "    end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(prelude) + method).c_str());
  }

  const char* unsafe[] =
  {
    // B can be a union with an A in it, so a B isn't an A.
    "  fun f[A: C val, B: (A | None)](b: B) =>\n"
    "    iftype A <: B then let x: A = b end",

    // A and B can be a C iso, and `a` isn't consumed.
    "  fun f[A: C #any, B: C #any](a: A) =>\n"
    "    iftype (A, B) <: ((B | None), (A | None)) then let x: B = a end",

    // The second side of the guard is also true for a C val and a None.
    "  fun f[A: C #any, B: (A | None)](a: A) => None\n"
    "  fun f[A: C #any, B: (A | None)](a: A)\n"
    "    iftype A <: B or A <: C val\n"
    "  =>\n"
    "    let x: B = consume a"
  };

  for(const char* method : unsafe)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERROR((std::string(prelude) + method).c_str(),
      "right side must be a subtype of left side");
  }
}

TEST_F(IftypeTest, ModifiedSubjectReportsArrowInAlias)
{
  const char* programs[][2] =
  {
    {"type R is (box->Foo ref | U8)\n",
     "constraint contains an arrow type; arrow types can't be used as type "
     "constraints"},
    {"type R is ((U8, box->Foo ref) | Foo tag)\n",
     "constraint contains an arrow type; arrow types can't be used as type "
     "constraints"}
  };
  const char* methods[] =
  {
    "[A](a: A) => iftype A! <: R then None end",
    "[A](a: A) => iftype A^ <: R then None end",
    "[A](a: A) => None\n"
    "  fun f[A](a: A) iftype A! <: R => None",
    "[A](a: A) => None\n"
    "  fun f[A](a: A) iftype A <: Foo ref or A! <: R => None"
  };

  for(const auto& program : programs)
  {
    for(const char* method : methods)
    {
      SCOPED_TRACE(std::string(program[0]) + method);
      TearDown();
      SetUp();
      TEST_ERROR((program[0] + modified_subject(method)).c_str(), program[1]);
    }
  }
}

TEST_F(IftypeTest, ModifiedSubjectAllowsCapabilityOnAliasToTypeParameterRhs)
{
  // Explicit capabilities on an alias to a type parameter are allowed on the
  // right side of an iftype condition or guard.
  const char* rights[] =
  {
    "U2[B] box",
    "U2[B] tag",
    "W[B]",
    "(Foo tag | U2[B] box)"
  };

  for(const char* right : rights)
  {
    for(const char* subject : {"A", "A!", "A^"})
    {
      SCOPED_TRACE(std::string(subject) + " <: " + right);
      std::string aliases = "type U2[X] is (X | Bar box)\n"
        "type W[X] is (U2[X] box | Foo tag)\n";
      std::string condition = std::string("iftype ") + subject + " <: " + right;
      std::string head = "[A: Foo #any, B: Foo #any](a: A)";
      std::string expr = head + " =>\n    " + condition + " then None end";
      std::string guard = head + " => None\n  fun f" + head + " " + condition +
        " => None";

      TearDown();
      SetUp();
      TEST_COMPILE((aliases + modified_subject(expr.c_str())).c_str());

      TearDown();
      SetUp();
      TEST_COMPILE((aliases + modified_subject(guard.c_str())).c_str());
    }
  }
}

TEST_F(IftypeTest, InheritedOrGuardThatNamesATypeParameterBoundByTheSubject)
{
  // B's constraint is the A outside the guard. So a clause that puts B in the
  // narrowed A's constraint doesn't put B in its own.
  const char* methods[][2] =
  {
    {"A: (Foo trn | Foo val), B: A!", "A! <: B or A <: Foo box"},
    {"A: (Foo trn | Foo val), B: A!", "A! <: (B | Foo tag) or A <: Foo box"},
    {"A: (Foo trn | Foo val), B: A!", "A! <: B or A^ <: Foo box"},
    {"A: Foo trn, B: A!", "A! <: (B | Foo tag) or A^ <: Foo box"}
  };

  for(const auto& method : methods)
  {
    SCOPED_TRACE(method[1]);
    TearDown();
    SetUp();
    std::string src = std::string("class Foo\n"
      "trait val T\n"
      "  fun f[") + method[0] + "](): Bool => false\n"
      "  fun f[" + method[0] + "](): Bool iftype " + method[1] + " => true\n"
      "primitive Q is T\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, InheritedOrGuardOnTypeParameterOfTrait)
{
  // K's guard has no clause for U16 or for String. The subject of the other
  // clause is a type argument.
  for(const char* arg : {"(U8 | U16)", "(U8, U16)", "(I val & Any val)", "U8"})
  {
    for(const char* clause : {"X <: Y", "X! <: Y", "X^ <: Y"})
    {
      SCOPED_TRACE(std::string(arg) + ", " + clause);
      TearDown();
      SetUp();
      std::string src = std::string("interface I\n"
        "trait T[X, Y]\n"
        "  fun f(): U8 => 0\n"
        "  fun f(): U8 iftype ") + clause + " or X <: U16 or X <: String => 1\n"
        "class K[Z] is T[" + arg + ", Z]\n"
        "actor Main\n"
        "  new create(env: Env) => K[" + arg + "].f()\n";
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, InheritedGuardOnModifiedSubjectWithSignatureThatNamesIt)
{
  const char* signatures[] =
  {
    "f[A: P1](a: A): U8",
    "f[A: P1](a: H[A]): U8",
    "f[A: P1](a: A): (A | U8)",

    // The guard doesn't narrow B.
    "f[A: P1, B: P1](b: B): U8",
    "f[A: P1, B: P1](b: H[B]): U8",
    "f[A: P1, B: P1](b: B): (B | U8)",
    "f[A: P1, B: P1](): (B | U8)"
  };

  for(const char* signature : signatures)
  {
    for(const char* args : {"Any val, String val", "(U16 | U8), U16",
      "Any ref, Foo ref", "Any val, Any val", "((U16, U16) | U8), U8"})
    {
      for(const char* subject : {"A", "A!", "A^"})
      {
        SCOPED_TRACE(std::string(signature) + " " + args + " " + subject);
        TearDown();
        SetUp();
        std::string src = std::string("class Foo\n"
          "class H[X]\n"
          "trait T[P1, X]\n"
          "  fun ") + signature + " => 0\n"
          "  fun " + signature + " iftype " + subject + " <: X => 1\n"
          "class K is T[" + args + "]\n"
          "actor Main\n"
          "  new create(env: Env) => K\n";
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(IftypeTest, InheritedOrGuardWithTupleForAModifiedSubject)
{
  // K's guard has no clause on Q.
  for(const char* arg : {"(U8, U8)", "Pair", "(Pair | U8)", "(Foo tag, U8)"})
  {
    for(const char* subject : {"A!", "A^", "A"})
    {
      SCOPED_TRACE(std::string(subject) + " <: " + arg);
      TearDown();
      SetUp();
      std::string src = std::string("class Foo\n"
        "type Pair is (Foo tag, U8)\n"
        "trait val T[P, Q]\n"
        "  fun f[A: Any val](): U8 => 0\n"
        "  fun f[A: Any val](): U8 iftype ") + subject + " <: P or A <: Q =>\n"
        "    iftype A <: U8 then 2 else 1 end\n"
        "  fun g[A](a: A): (P | None) => None\n"
        "  fun g[A](a: A): (P | None) iftype " + subject +
        " <: (P & P) or A <: (Q & Foo val) =>\n"
        "    iftype A <: P then consume a else None end\n"
        "class val K is T[" + arg + ", Foo ref]\n"
        "actor Main\n"
        "  new create(env: Env) => K.f[U8]()\n";
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, ModifiedSubjectWithAliasOfExponentialSize)
{
  // Each alias has twice the members of the one before it.
  std::string aliases = "type X0 is (Foo tag | Bar box)\n";

  for(int i = 1; i <= 24; i++)
  {
    std::string before = "X" + std::to_string(i - 1);
    aliases += "type X" + std::to_string(i) + " is ((" + before +
      " & Foo tag) | (" + before + " & Any tag))\n";
  }

  TEST_COMPILE((aliases + modified_subject("[A](a: A): U8 =>\n"
    "    iftype A! <: X24 then\n"
    "      iftype A <: Foo iso then a.t() else 0 end\n"
    "    else 0 end")).c_str());

  TearDown();
  SetUp();
  TEST_ERROR((aliases + modified_subject("[A](a: A) =>\n"
    "    iftype A! <: X24 then let z: A = a end")).c_str(),
    "right side must be a subtype of left side");
}

TEST_F(IftypeTest, ModifiedSubjectWithTypeParametersThatFanOut)
{
  // There are twice as many ways from each P to P0 as from the one before it.
  std::string params = "P0: C #share, Q0: C #share";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string b = std::to_string(i - 1);
    std::string both = "(P" + b + " | Q" + b + ")";
    params += ", P" + n + ": " + both + ", Q" + n + ": " + both;
  }

  TEST_COMPILE(("class C\n"
    "primitive P\n"
    "  fun f[" + params + ", X: C #share]() =>\n"
    "    iftype X! <: P40 then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n").c_str());
}

TEST_F(IftypeTest, DefaultTypeArgumentWithIntersectionKeepsItsCapability)
{
  // The type argument of the alias comes from the default. All of it counts
  // for the capability of A.
  const char* src =
    "trait T\n"
    "class C is T\n"
    "type Al[Y: Any #any, X: Any #any = (Y & T val)] is X\n"
    "actor Q[B: Any #any, A: Al[B]]\n"
    "  be g(a: A) => None\n"
    "actor Main\n"
    "  new create(env: Env) => Q[C val, C val].g(recover val C end)\n";

  TEST_COMPILE(src);
}

TEST_F(IftypeTest, ModifiedSubjectStillNarrows)
{
  const char* methods[] =
  {
    "[A: Foo #any](a: A): U8 => iftype A! <: Foo box then a.b() else 0 end",
    "[A](a: A): U8 => iftype A! <: Foo box then a.b() else 0 end",
    "[A](a: A): U8 => iftype A! <: Foo tag then a.t() else 0 end",
    "[A](a: A): U8 => iftype A! <: Foo #read then a.b() else 0 end",
    "[A](a: A): U8 => iftype A! <: Foo ref then a.r() else 0 end",
    "[A](a: A): U8 => iftype A! <: (Foo box | Bar tag) then a.t() else 0 end",
    "[A](a: A): U8 => iftype A! <: D1 then a.t() else 0 end",
    "[A](a: A): U8 => iftype A! <: D2[Bar tag] then a.t() else 0 end",
    "[A](a: A) => iftype A! <: Foo box then let z: Foo box = a end",
    "[A](a: A) => iftype A! <: Foo tag then let z: Foo tag = a end",
    "[A: Foo #any, B: #read](a: A): U8 =>\n"
    "    iftype A! <: B then a.b() else 0 end",

    // The right side says nothing about A, and A has no constraint.
    "[A](a: A): U8 =>\n"
    "    iftype A! <: A then\n"
    "      iftype A <: Foo val then a.b() else 0 end\n"
    "    else 0 end",
    "[A](a: A): U8 =>\n"
    "    iftype A^ <: A^ then\n"
    "      iftype A <: Foo val then a.b() else 0 end\n"
    "    else 0 end",
    "[A, B: A](a: A): U8 =>\n"
    "    iftype A^ <: B^ then\n"
    "      iftype A <: Foo val then a.b() else 0 end\n"
    "    else 0 end",
    "[A, B](a: A): U8 =>\n"
    "    iftype A! <: B then\n"
    "      iftype A <: Foo iso then a.b() else 0 end\n"
    "    else 0 end",
    "[A, B](a: A): U8 =>\n"
    "    iftype A^ <: B^ then\n"
    "      iftype A <: Foo val then a.b() else 0 end\n"
    "    else 0 end",
    "[A, B](a: A): U8 =>\n"
    "    iftype A! <: (Foo box | B) then\n"
    "      iftype A <: Foo trn then a.b() else 0 end\n"
    "    else 0 end",
    "[A, B](a: A): U8 =>\n"
    "    iftype A! <: B then\n"
    "      iftype A! <: Foo box then a.b() else 0 end\n"
    "    else 0 end",
    "[A, B](a: A): U8 => 0\n"
    "  fun f[A, B](a: A): U8 iftype A! <: B and A <: Foo iso => a.b()",
    "[A, B](a: A) =>\n"
    "    iftype A! <: B then\n"
    "      let q = object fun g(x: A): U8 =>\n"
    "        iftype A <: Foo box then x.b() else 0 end end\n"
    "    end",

    // The right side still narrows A.
    "[A](a: A) => iftype A! <: Foo val then let z: A = a; let y: Foo val = z\n"
    "    end",
    "[A](a: A) => iftype A! <: Foo #share then\n"
    "    let h = recover val H[A](consume a) end end",
    "[A: Foo #read](a: A) => iftype A! <: Foo box then let z: A = a end",
    "[A](a: A) => iftype A! <: Foo box then\n"
    "    iftype A <: Foo trn then let z: Foo trn = consume a end end",
    "[A: Any #any, B: Foo tag](a: A): U8 =>\n"
    "    iftype A! <: B then a.t() else 0 end",
    "[A, B](a: A): U8 =>\n"
    "    iftype A! <: (B & Foo tag) then a.t() else 0 end",
    "[A: Any #any, C: Foo tag, B: C](a: A): U8 =>\n"
    "    iftype A! <: B then a.t() else 0 end",
    "[A: Any #any, B: Foo val](a: A) =>\n"
    "    iftype A! <: B then let z: B = a end",
    "[A: Any #alias, B: Any #share](a: A) =>\n"
    "    iftype A! <: B then let z: B = a end",
    "[A: Foo #alias, B: Foo #any]() =>\n"
    "    iftype A! <: B then let z: (Rel[B, A] | None) = None end",
    "[A](a: A) => iftype A^ <: Foo iso^ then let z: Foo iso = consume a end",
    "[A](a: A): U8 => iftype A^ <: Foo box then a.b() else 0 end",
    "[A](a: A): U8 => 0\n"
    "  fun f[A](a: A): U8 iftype A! <: Foo box => a.b()",
    "[A](a: A): U8 => 0\n"
    "  fun f[A](a: A): U8 iftype A! <: Foo box or A! <: Bar box => a.t()",
    "[A](a: A): U8 => 0\n"
    "  fun f[A](a: A): U8 iftype A! <: Foo box and A <: Foo trn => a.b()",

    "[A: Any #any](a: A) =>\n"
    "    iftype A <: Eq[A] #read then None end",
    "[A, B: Foo #any](a: A) => None\n"
    "  fun f[A, B: Foo #any](a: A) iftype A! <: H[D2[B] iso] ref => None",
    "[A: Any #read](a: A) =>\n"
    "    iftype A! <: Eq[A] box then None end",

    // The `!` is only on the subject of one clause: A can't be a Foo trn.
    "[A: Foo #any](a: A, y: Foo ref) => None\n"
    "  fun f[A: Foo #any](a: A, y: Foo ref)\n"
    "    iftype A! <: Foo ref or A <: Foo box => let z: A = y",
    "[A: Foo #any](a: A, y: Foo ref) => None\n"
    "  fun f[A: Foo #any](a: A, y: Foo ref)\n"
    "    iftype A <: Foo box or A! <: Foo ref => let z: A = y"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(modified_subject(method).c_str());
  }
}

// A program with `f` in a primitive, where `item` gives a value of type `A`, or
// a view of one, that isn't consumed. `method` is the rest of `f` after its
// name.
static std::string leaves_ephemeral_subject(const char* method)
{
  return std::string(
    "class K\n"
    "type Id[X: Any #any*] is X\n"
    "interface Get[A: Any #any*]\n"
    "  fun item(): A\n"
    "class Cell[A]\n"
    "  let item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f") + method + "\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
}

TEST_F(IftypeTest, ValueLeavingEphemeralSubjectIsOnlyAliasOfSupertype)
{
  // For A = K iso and B = K iso^, or `B^` with B = K iso, `g.item()` is a K iso
  // and the result a K iso^, although nothing consumed the value.
  const char* methods[] =
  {
    "[A: K #any, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    iftype A^ <: B then g.item() else None end",
    "[A: K #any, B: K #any](g: Get[A]): (B^ | None) =>\n"
    "    iftype A^ <: B^ then g.item() else None end",
    "[A, B](g: {(): A}): (B^ | None) =>\n"
    "    iftype A^ <: B^ then g() else None end",
    "[A: K #any, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    iftype A^ <: Id[B] then g.item() else None end",
    "[A: K #any, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    iftype A^ <: (B & Any #any*) then g.item() else None end",
    "[A: K #any, B: K #any*, C: K #any*](g: Get[A]): (B | C | None) =>\n"
    "    iftype A^ <: (B | C) then g.item() else None end",
    "[A: K #any, B: K #any*, C](g: Get[A]): (B | None) =>\n"
    "    iftype (C, A^) <: (Any val, B) then g.item() else None end",
    "[A: K #any, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    iftype A^ <: B then (if true then g.item() else None end)\n"
    "    else None end",
    "[A: K #any, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    while true do iftype A^ <: B then break g.item() end\n"
    "    else None end",
    "[A: K #any, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    iftype A^ <: B then {(): A => g.item()}() else None end",

    // An element of a tuple is an alias of the value, so for A = K iso it's a
    // K tag.
    "[A: K #any, B: K #any*](g: Get[A]): ((B!, U8) | None) =>\n"
    "    iftype A^ <: B then (g.item(), U8(1)) else None end",

    // For A = K trn and B = K trn^, the result would be a K trn^.
    "[A: K trn, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    iftype A^ <: B then g.item() else None end",

    // A `recover` doesn't make the value unique.
    "[A: K iso, B: K iso](g: Get[A] val): (B^ | None) =>\n"
    "    if true then\n"
    "      iftype A^ <: B^ then recover g.item() end else None end\n"
    "    else None end",

    // The value is read through a view.
    "[A: K #any, B: K #any*, C: Cell[A] #read](c: C): (C->B | None) =>\n"
    "    iftype A^ <: B then c.item else None end",

    // For A = K iso and B = K iso^, `val->A!` is a K tag and `val->B!` a K val.
    "[A: K #any, B: K #any*](g: Get[val->A!]): (val->B! | None) =>\n"
    "    iftype A^ <: B then g.item() else None end",

    // `x` is a K tag for A = K iso, also when it's consumed.
    "[A: K #any, B: K #any*](g: Get[A]): (B! | None) =>\n"
    "    iftype A^ <: B then (let x = g.item(); consume x) else None end",

    // The `then` clause runs before the value is used, so the value is an
    // alias.
    "[A: K #any, B: K #any*](g: Get[A]): (B! | None) =>\n"
    "    iftype A^ <: B then (try g.item() then None end) else None end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERROR(leaves_ephemeral_subject(method).c_str(),
      "function body isn't the result type");
  }
}

TEST_F(IftypeTest, ValueLeavingEphemeralSubjectKeepsSupertype)
{
  const char* methods[] =
  {
    // The value isn't consumed, and the alias of an iso^ is an iso. The `if`
    // makes the type written for the value count, not a check of each branch.
    "[A: K #any, B: K #any*](g: Get[A]): (B! | None) =>\n"
    "    if true then iftype A^ <: B then g.item() else None end\n"
    "    else None end",
    "[A: K #any, B: K #any](g: Get[A]): (B | None) =>\n"
    "    if true then iftype A^ <: B^ then g.item() else None end\n"
    "    else None end",
    "[A: K #any, B: K #any*](g: Get[A]): (B! | None) =>\n"
    "    if true then\n"
    "      iftype A^ <: (B & Any #any*) then g.item() else None end\n"
    "    else None end",
    "[A: K #any, B: K val](g: Get[A]): (B | None) =>\n"
    "    if true then iftype A^ <: B then g.item() else None end\n"
    "    else None end",

    // For A = K iso, a `box` view of the value and of a `B` is a K tag.
    "[A: K #any, B: K #any*](c: Cell[A] box): (box->B | None) =>\n"
    "    iftype A^ <: B then c.item else None end",

    // A `val` view of an A and of an A^ is the same.
    "[A: K #any, B: K #any*](g: Get[val->A]): (val->B | None) =>\n"
    "    if true then iftype A^ <: B then g.item() else None end\n"
    "    else None end",
    "[A: K #any, B: K #any*, C: Any #any](g: Get[val->(A, C)]):\n"
    "    ((val->B, val->C) | None) =>\n"
    "    if true then iftype A^ <: B then g.item() else None end\n"
    "    else None end",

    // The value is consumed. The result of a method is too.
    "[A: K #any, B: K #any*](a: A): (B | None) =>\n"
    "    iftype A^ <: B then consume a else None end",
    "[A: K #any, B: K #any*](a: A): (B | None) =>\n"
    "    iftype A^ <: B then a else None end",
    "[A: K #any, B: K #any](a: A): (B^ | None) =>\n"
    "    iftype A^ <: B^ then consume a else None end",
    "[A: K #any, B: K #any*](a: A): (B | None) =>\n"
    "    let r = iftype A^ <: B then consume a else None end\n"
    "    consume r",

    "[A: K iso, B: K #any*](a: A): (K val | None) =>\n"
    "    iftype A^ <: B then (consume val a) else None end",

    // The condition is about an `A` or an `A!`, so it also holds for the value.
    "[A: K #any*, B: K #any*](g: Get[A]): (B | None) =>\n"
    "    if true then iftype A <: B then g.item() else None end\n"
    "    else None end",
    "[A: K #any, B: K #any](g: Get[A]): (B | None) =>\n"
    "    if true then iftype A! <: B then g.item() else None end\n"
    "    else None end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(leaves_ephemeral_subject(method).c_str());
  }
}

TEST_F(IftypeTest, InheritedDefaultArgumentUsesNarrowedTypeParameter)
{
  // The guard, or the clause of it about f's type parameter, always holds, so
  // the type inherits the specialization without it. The call takes the default
  // argument from the trait's f, which has the whole guard.
  struct { const char* params; const char* guard; const char* call; } cases[] =
  {
    {"[X: U8](l: U8 = D.g[X]())", "X <: U8", "E.f[U8]()"},
    {"[X: U8](l: (X | None) = D.h[X]())", "X <: U8", "E.f[U8]()"},
    {"[X: U8](l: U8 = D.g[Box[X]]())", "X <: U8", "E.f[U8]()"},
    {"[X: U8](l: U8 = Box[X].size())", "X <: U8", "E.f[U8]()"},
    {"[X: U8, Y: U8](l: U8 = D.g[X](), m: U8 = D.g[Y]())",
      "X <: U8 and Y <: U8", "E.f[U8, U8]()"},
    // The iftype narrows X once more.
    {"[X: (U8 | U16)](l: U8 = iftype X <: U8 then D.g[X]() else D.g[X]() end)",
      "X <: Any val", "E.f[U16]()"},
    // This one was an error in the call.
    {"[X: (U8 | U16)](l: (X | None) = D.h[X]())", "X <: Any val",
      "E.f[U8]()"},
    {"[X: U8](l: U8 = D.g[X]())", "P <: U8 and X <: U8", "G[U8].f[U8]()"},
    {"[X: U8](l: U8 = D.g[X]())", "X <: U8 and P <: U8", "G[U8].f[U8]()"}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.params);
    TearDown();
    SetUp();

    std::string f = std::string("  fun f") + t.params + ": None";
    std::string src = std::string("class Box[A: Any val]\n"
      "  new create() => None\n"
      "  fun size(): U8 => 1\n"
      "primitive D\n"
      "  fun g[A: Any #any](): U8 => 1\n"
      "  fun h[A: Any #any](): (A | None) => None\n"
      "trait val T[P: Any val]\n") +
      f + " => None\n" +
      f + " iftype " + t.guard + " => None\n"
      "primitive E is T[U16]\n"
      "class val G[Q: Any val] is T[Q]\n"
      "  new val create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => " + t.call;

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, SpecializationInheritedThroughTwoTraits)
{
  // The guard narrows P, and so the capability of f's own type parameter, whose
  // constraint is P.
  const char* constraints_and_signatures[][2] = {
    {"Any #any", "[X: P](t: P): (X | None)"},
    {"Any #read", "[X: P](t: P): (X | None)"},
    {"Any #share", "[X: P](t: P): (X | None)"},
    {"Any #any", "[X: P](t: X): (X | None)"},
    {"Any #any", "[X: P](t: Array[X] box): None"},
    {"Any #any", "[X: P](t: P): (Array[X] ref | None)"},
    {"Any #any", "[X: P](t: P): (this->X | None)"},
    {"Any #any", "[X: P, Y: X](t: P): (Y | None)"}};

  for(auto& c : constraints_and_signatures)
  {
    SCOPED_TRACE(std::string(c[0]) + " " + c[1]);
    TearDown();
    SetUp();

    std::string src = std::string("trait val T[P: ") + c[0] + "]\n"
      "  fun f" + c[1] + " => None\n"
      "  fun f" + c[1] + " iftype P <: U8 => None\n"
      "trait val T2[P: " + c[0] + "] is T[P]\n"
      "primitive C[P: " + c[0] + "] is T2[P]\n"
      "actor Main\n"
      "  new create(env: Env) => C[U8]";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, SpecializationThroughTraitThatDecidesItsGuard)
{
  // X's constraint is a type parameter of T, and becomes U8 in O. The guard
  // always holds there.
  const char* constraints_signatures_and_args[][4] = {
    {"Any #share", "(w: X): None", "X <: Q", "Z, U8"},
    {"Any #any", "(w: X): None", "X <: Q", "Z, U8"},
    {"Any #read", "(w: X): None", "X <: Q", "Z, U8"},
    {"Any #share", "(w: X): None", "X <: Q", "U8, Z"},
    {"Any #share", "(w: X): None", "X <: Q and P <: Q", "Z, U8"},
    {"Any #share", "(w: X): (X | None)", "X <: Q", "Z, U8"},
    {"Any #share", "(w: Array[X] box): None", "X <: Q", "Z, U8"}};

  for(auto& c : constraints_signatures_and_args)
  {
    SCOPED_TRACE(std::string(c[0]) + " " + c[1] + " " + c[2] + " " + c[3]);
    TearDown();
    SetUp();

    std::string src = std::string("trait val T[P: ") + c[0] + ", Q: " + c[0] +
      "]\n"
      "  fun f[X: P]" + c[1] + " => None\n"
      "  fun f[X: P]" + c[1] + " iftype " + c[2] + " => None\n"
      "trait val D[Z: " + c[0] + "] is T[" + c[3] + "]\n"
      "primitive O is D[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => O";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, SpecializationThroughTraitThatDecidesItsGuardOtherParameter)
{
  // Without the guard, O's own f doesn't take each X that D's f takes.
  const char* src =
    "trait val T[P: Any #share, Q: Any #share]\n"
    "  fun f[X: P](w: X): None => None\n"
    "  fun f[X: P](w: X): None iftype X <: Q => None\n"
    "trait val D[Z: Any #share] is T[Z, U8]\n"
    "primitive O is D[U8]\n"
    "  fun f[X: U8](w: U16): None => None\n"
    "actor Main\n"
    "  new create(env: Env) => O";

  TEST_ERROR(src, "type does not implement its provides list");
}

TEST_F(IftypeTest, SpecializationWhoseGuardAlwaysHoldsForMethodTypeParameter)
{
  // With these type arguments, the clauses about f's own type parameters always
  // hold.
  const char* programs[] = {
    "interface val I[P: Any #any]\n"
    "  fun f[X: P](t: X): None iftype X <: P\n"
    "  fun f[X: P](t: X): None\n"
    "primitive C[P: Any #any]\n"
    "  fun f[X: P](t: X): None iftype P <: U8 => None\n"
    "  fun f[X: P](t: X): None => None\n"
    "primitive Us[P: Any #any]\n"
    "  fun apply(c: C[P]): I[P] => c\n",

    "trait val T[P: Any #any, Q: Any #any]\n"
    "  fun f[X: P, Y: X](t: X): (X | None) iftype P <: Any val and X <: Q =>\n"
    "    None\n"
    "  fun f[X: P, Y: X](t: X): (X | None) => None\n"
    "trait val M[P: Any #any, Q: Any #any] is T[Q, P]\n"
    "primitive C[P: Any #any] is M[P, P]\n",

    "trait val T[P: Any #read, Q: Any #read]\n"
    "  fun f[X: P, Y: P](t: X): None iftype Y <: Q and X <: Q => None\n"
    "  fun f[X: P, Y: P](t: X): None iftype P <: U16 => None\n"
    "  fun f[X: P, Y: P](t: X): None => None\n"
    "trait val D[Z: Any #read] is T[Z, Z]\n"
    "  fun f[X: Z, Y: Z](t: X): None iftype Z <: U16 => None\n"
    "primitive O is D[U16]\n"
  };

  for(const char* types : programs)
  {
    SCOPED_TRACE(types);
    TearDown();
    SetUp();

    std::string src = std::string(types) + "actor Main\n"
      "  new create(env: Env) => None\n";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, RecursiveInterfacesWithSpecializationsAreSubtypes)
{
  // F and G have the same methods. To find that out, the check of a pair of
  // types must notice when it gets to the same pair again.
  const char* constraints_and_signatures[][3] = {
    {"Any val", "(x: X): ", "[Q]"},
    {"Any val", "(x: ", "[Q]): None"},
    {"Any #any", "(x: X): ", "[Q]"},
    {"Any #any", "(x: ", "[Q]): None"}};

  for(auto& c : constraints_and_signatures)
  {
    std::string src;

    for(const char* name : {"F", "G"})
    {
      std::string method = std::string("  fun f[Q: ") + c[0] + "]" + c[1] +
        name + c[2];
      src += std::string("interface val ") + name + "[X: " + c[0] + "]\n" +
        method + "\n" + method + " iftype X <: U8\n";
    }

    src += "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun g(f: F[U8]): G[U8] => f\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, SpecializationThroughTwoTraitsWithOtherResultRejected)
{
  // With this guard, a P doesn't have to be an X.
  for(const char* result : {"(U16 | None)", "(P | None)"})
  {
    SCOPED_TRACE(result);
    TearDown();
    SetUp();

    std::string src = std::string("trait val T[P: Any #any]\n"
      "  fun f[X: P](t: P): (X | None) => None\n"
      "  fun f[X: P](t: P): (X | None) iftype P <: Any val => None\n"
      "trait val T2[P: Any #any] is T[P]\n"
      "primitive C[P: Any #any] is T2[P]\n"
      "  fun f[X: P](t: P): ") + result + " iftype P <: Any val => None\n"
      "actor Main\n"
      "  new create(env: Env) => C[U8]";

    TEST_ERROR(src.c_str(), "type does not implement its provides list");
  }
}

// A program with a method `f[A: C trn, Z: T #read]`, which `method` completes
// from its parameter list on. A trn isn't in #read, so
// `iftype A <: (C box & T #read)` leaves no capability for `A`.
static std::string no_capability_left(const char* method)
{
  return std::string("trait T\n"
    "interface I[X]\n"
    "class C is T\n"
    "  new trn create() => None\n"
    "  fun box me(): this->C => this\n"
    "  fun tag id(): C tag => this\n"
    "class Within[S, R: S]\n"
    "interface Get[X: Any #any]\n"
    "  fun get(): this->X\n"
    "class H[X: Any #any]\n"
    "  let x: X\n"
    "  new create(x': X) => x = consume x'\n"
    "  fun get(): this->X => x\n"
    "class P\n"
    "  fun f[A: C trn, Z: T #read]") + method + "\n"
    "actor Main\n"
    "  new create(env: Env) => None";
}

TEST_F(IftypeTest, NoCapabilityLeftKeepsNarrowedTypeParamsCapability)
{
  const char* methods[] =
  {
    "(a: A) => iftype A <: (C box & T #read) then a.me() end",
    "(a: A) => iftype A <: (T #read & C box) then a.me() end",
    "(a: A) => iftype A <: (C #any & (C box & T #read)) then a.me() end",
    "(a: A) => iftype A <: (C box & Z) then a.me() end",
    "(a: A) => iftype A <: C box then\n"
    "    iftype A <: (C box & T #read) then a.me() end end",
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    iftype A <: C box then a.me() end end",

    // The inner condition names the type parameter that the outer one narrows.
    "(a: A) => iftype A! <: (C box & T #read) then\n"
    "    iftype A! <: I[A] box then a.me() end end",
    "() => {(a: A) => iftype A <: (C box & T #read) then a.me() end}",
    "(a: A) => iftype A <: (C box & T #read) then a~me() end",
    "(a: A) => iftype A <: (C box & T #read) then A.create() end",

    // The type parameter of a class: `this` and a field.
    "(a: A) => None\n"
    "class D[A: C trn]\n"
    "  let x: A\n"
    "  new create(x': A) => x = consume x'\n"
    "  fun f() => iftype A <: (C box & T #read) then this end\n"
    "  fun g() => iftype A! <: (C box & T #read) then x.me() end",

    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let g: box->A = a; g.me() end",
    "(a: A) => iftype A <: (C box & T #read) then recover tag a end end",
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let y: box->A = a; [y] end",

    // The branch's value, checked against a declared type.
    "(a: A) =>\n"
    "    let x: A = iftype A <: (C box & T #read) then consume a\n"
    "      else consume a end",
    "(a: A) =>\n"
    "    let x: A = iftype A! <: (C box & T #read) then consume a\n"
    "      else consume a end",
    "(a: A) =>\n"
    "    let x: (A! | None) = iftype A <: (C box & T #read) then a\n"
    "      else None end",
    "(a: A): A^ =>\n"
    "    iftype A <: (C box & T #read) then consume a else consume a end",

    // A value that leaves one iftype for another.
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = iftype A <: C box then [as A: consume a] else return end\n"
    "    try x(0)?.me() end end",
    "(a: A) => iftype A <: C box then\n"
    "    let x = iftype A <: (C box & T #read) then [as A: consume a]\n"
    "      else return end\n"
    "    try x(0)?.me() end end",

    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = {(b: A!): A! => b}\n"
    "    x(a).me() end",

    // A type parameter with another capability.
    "() => None\n"
    "  fun g[B: C box](b: B) =>\n"
    "    iftype B <: (C #send & T #read) then b~me() end",

    // The type parameter has a set of capabilities.
    "() => None\n"
    "  fun g[B: C #send](b: B) =>\n"
    "    iftype B <: (C box & T #read) then b.id() end",

    // The enclosing narrowing has another capability than the type parameter.
    "() => None\n"
    "  fun g[B: C #any](b: B) =>\n"
    "    iftype B <: C trn then\n"
    "      iftype B <: (C box & T #read) then\n"
    "        let y: box->B = b; y.me() end end",

    // Another type parameter whose constraint names the narrowed one.
    "() => None\n"
    "  fun g[B: C trn, D: C #any](d: D) =>\n"
    "    iftype B! <: (C box & T #read) then\n"
    "      iftype D <: B then d.me() end end",

    // A type parameter whose constraint has a `this`, in a structural check.
    "() => iftype A <: (C box & I[this->T] #read) then\n"
    "    let g = Within[Get[A] box, H[A] box] end",
    "() => iftype A! <: (C box & I[this->T] #read) then\n"
    "    let g = Within[Get[A] box, H[A] box] end",

    // A method guard.
    "(a: A) => None\n"
    "  fun f[A: C trn, Z: T #read](a: A) iftype A <: (C box & Z) =>\n"
    "    a.me()",
    "(a: A) => None\n"
    "  fun f[A: C trn, Z: T #read](a: A) iftype A! <: (C box & Z) =>\n"
    "    a.me()",
    "(a: A) => None\n"
    "  fun f[A: C trn, Z: T #read](a: A) iftype A <: (C box & Z) =>\n"
    "    let y: A = consume a",
    "(a: A) => None\n"
    "  fun f[A: C trn, Z: T #read](a: A) iftype A! <: (C box & Z) =>\n"
    "    a~me()",
    "() => None\n"
    "  fun g[B: C trn, D: B, Z: T #read](d: D) => None\n"
    "  fun g[B: C trn, D: B, Z: T #read](d: D) iftype B! <: (C box & Z) =>\n"
    "    d.me()",
    "() => None\n"
    "  fun g[B: C trn, D: B!, Z: T #read](d: D) => None\n"
    "  fun g[B: C trn, D: B!, Z: T #read](d: D) iftype B! <: (C box & Z) =>\n"
    "    d.me()"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(no_capability_left(method).c_str());
  }
}

TEST_F(IftypeTest, NoCapabilityLeftInInheritedGuard)
{
  // `Y` in `K` makes some clauses of the inherited guard always true.
  const char* methods[][2] =
  {
    {"A: C trn, B: A", "A! <: Z and B! <: C box and A! <: C box"},
    {"A: C trn, B: (A | None)", "A! <: Z and B! <: (C box | None) and "
      "A! <: C box"},
    {"A: C trn, B: C trn",
      "B! <: (A! | Z) and A! <: Z and B! <: C box and A! <: C box"}
  };

  for(const auto& method : methods)
  {
    SCOPED_TRACE(std::string(method[0]) + ": " + method[1]);
    TearDown();
    SetUp();

    std::string head = std::string("  fun f[") + method[0] + "](b: B)";
    std::string src = "trait T\n"
      "class C is T\n"
      "trait Q[Z: Any #any]\n" +
      head + " => None\n" +
      head + "\n"
      "    iftype " + method[1] + " => None\n"
      "class K[Y: T #read] is Q[Y]\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    DO(test_compile(src.c_str(), "ir"));
  }
}

TEST_F(IftypeTest, NoCapabilityLeftNamedInLiteral)
{
  // The type argument refers to the narrowed `A`, and is made after the
  // narrowing's constraint is flattened.
  const char* methods[] =
  {
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = {(b: H[A]): H[A] => b} end",
    "(a: A) => iftype A <: (C box & (T #read)) then\n"
    "    let x = {(b: H[A]): H[A] => b} end",
    "(a: A) => iftype A <: (C box & Z) then\n"
    "    let x = {(b: H[A]): H[A] => b} end",
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = object let h: (H[A] | None) = None end end",
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = {(b: Any tag) =>\n"
    "      match b | let h: H[A] tag => None end} end",
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = this~size[A]() end\n"
    "  fun size[X: Any #any](): U8 => 3",

    // A C trn takes this branch.
    "(a: A) => iftype A! <: (C box & T #read) then\n"
    "    let x = {(b: H[A]): H[A] => b} end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(no_capability_left(method).c_str());
  }
}

TEST_F(IftypeTest, NoCapabilityAsWrittenIsReportedOnce)
{
  const char* branches[] =
  {
    "None",
    "let x: A! = a",
    "let x = {(b: H[A]): H[A] => b}"
  };

  for(const char* branch : branches)
  {
    SCOPED_TRACE(branch);
    TearDown();
    SetUp();

    std::string method = std::string("(a: A) =>\n"
      "    iftype A <: (C iso & C val) then ") + branch + " end";
    TEST_ERROR(no_capability_left(method.c_str()).c_str(),
      "type parameter constraint has no valid capability");
  }
}

TEST_F(IftypeTest, NoCapabilityLeftInLiteralIsStillATrn)
{
  const char* not_subtype = "right side must be a subtype of left side";

  const char* methods[] =
  {
    // A second trn to the same object.
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = {(b: A) => let c: A = b} end",

    // A C trn takes this branch.
    "(a: A) => iftype A! <: (C box & T #read) then\n"
    "    let x = {(b: A!): A! => b}\n"
    "    let c: C val = x(a) end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERROR(no_capability_left(method).c_str(), not_subtype);
  }

  // Nothing takes the branch, so the literal has no result outside it.
  const char* no_value[] =
  {
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = {(b: A): A^ => consume b}\n"
    "    let c: C iso = x(consume a) end",
    "(a: A) => iftype A <: (C box & T #read) then\n"
    "    let x = {(b: A!): A! => b}\n"
    "    let c: C val = x(a) end"
  };

  for(const char* method : no_value)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(no_capability_left(method).c_str());
  }
}

// `body` in the branch of an iftype whose condition narrows the type parameter
// `A`, in a method of a `kind`.
static std::string literal_in_branch(const char* constraint,
  const char* condition, const char* body, const char* kind = "primitive")
{
  return std::string("trait T\n"
    "class C is T\n"
    "class H[X: Any #any]\n"
    "interface J[X: C val]\n"
    "primitive Q\n"
    "  fun size[X: Any #any](): U8 => 3\n"
    "  fun @bare[X: Any #any](n: U8): U8 => n\n"
    "  fun g[B: C val](b: B!) => None\n") +
    kind + " P\n"
    "  fun f[A: " + constraint + "](a: A!) =>\n"
    "    iftype " + condition + " then\n"
    "      " + body + "\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";
}

TEST_F(IftypeTest, LiteralWithNarrowingOutsideTheConstraint)
{
  const char* bodies[] =
  {
    "let x = {(b: A): A^ => consume b}",
    "object let q: (A | None) = None end",
    "let x = {(b: H[A]) => None}",
    "object be go(b: H[A] tag) => None end",
    "let x = {() => {(b: A): A^ => consume b}}",
    "let x = {() => iftype A <: C box then {(b: A) => None} end}",
    "let x = Q~size[A]()",
    "let x = Q~bare[A]()"
  };

  const char* narrowings[][2] =
  {
    {"C tag", "A <: C box"},
    {"C box", "A <: C val"},
    {"Any tag", "A <: T box"}
  };

  for(const char* body : bodies)
  {
    for(const auto& narrowing : narrowings)
    {
      for(const char* kind : {"primitive", "trait"})
      {
        std::string src = literal_in_branch(narrowing[0], narrowing[1], body,
          kind);
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(IftypeTest, LiteralWithConstraintThatNamesANarrowing)
{
  // `B` isn't narrowed, but its constraint in the literal's class names the
  // narrowed `A`.
  const char* literals[] =
  {
    "{(b: B): B => b}",
    "object let q: (B | None) = None end",
    "let x = object fun k() => let z: (B | None) = None end\n"
    "      {()(x) => x.k()}",
    "@{(b: B): B => b}",
    "let x = Q~size[B]()",
    "let x = Q~bare[B]()"
  };

  for(const char* literal : literals)
  {
    std::string body = std::string("() =>\n"
      "    iftype A <: C box then\n"
      "      ") + literal + "\n"
      "    end\n";

    std::string prefix = "class C\n"
      "class HA[A: C #any]\n"
      "primitive Q\n"
      "  fun size[X: Any #any](): U8 => 3\n"
      "  fun @bare[X: Any #any](n: U8): U8 => n\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    std::string method = prefix +
      "primitive P\n"
      "  fun f[A: C #any, B: HA[A] ref]" + body;
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(method.c_str());

    std::string trait = prefix +
      "trait T[A: C #any, B: HA[A] ref]\n"
      "  fun f" + body;

    std::string inside = trait +
      "class K[X: C #any, Y: HA[X] ref] is T[X, Y]";
    TearDown();
    SetUp();
    TEST_COMPILE(inside.c_str());

    std::string outside = trait +
      "class K[X: C #any, Z: C #any, Y: HA[Z] ref] is T[X, Y]";
    TearDown();
    SetUp();
    TEST_ERROR(outside.c_str(), "type argument is outside its constraint");
  }
}

TEST_F(IftypeTest, NarrowedClassTypeParamInTheConstraintOfAMethodTypeParam)
{
  // The clause is on a type parameter of the type. The constraint that
  // conflicts with it is on a type parameter of the method, or on one that
  // leads to it. No type arguments take the branch, so it compiles.
  // Main.g[C iso^] or Main.g[C trn^] would take it, through Z! or G[Z], and is
  // an error.
  struct program_t
  {
    const char* members;
    const char* call;
    const char* cap;
  };

  const program_t programs[] =
  {
    {"class K[A: C #any]\n"
     "  fun f[B: (A & C tag)]() =>\n"
     "    iftype A <: C iso then let x: (V[A] | None) = None end",
     "K[Z!].f[Z!]()", "iso"},
    {"class K[A: C #any]\n"
     "  fun f[B: (A & C box)]() =>\n"
     "    iftype A <: C trn then let x: (V[A] | None) = None end",
     "K[Z!].f[Z!]()", "trn"},
    {"class K[A: C #any]\n"
     "  fun f[B: (A & C tag)]() => None\n"
     "  fun f[B: (A & C tag)]() iftype A <: C iso =>\n"
     "    let x: (V[A] | None) = None",
     "K[Z!].f[Z!]()", "iso"},
    {"class K[A: C #any]\n"
     "  fun f[B: A, E: (B & C tag)]() =>\n"
     "    iftype A <: C iso then let x: (V[A] | None) = None end",
     "K[Z!].f[Z!, Z!]()", "iso"},
    {"class K[A: C #any, E: A]\n"
     "  fun f[B: (E & C tag)]() =>\n"
     "    iftype A <: C iso then let x: (V[A] | None) = None end",
     "K[Z!, Z!].f[Z!]()", "iso"},
    {"trait R[A: C #any]\n"
     "  fun f[B: (A & C tag)]() =>\n"
     "    iftype A <: C iso then let x: (V[A] | None) = None end\n"
     "class K[A: C #any] is R[A]",
     "K[Z!].f[Z!]()", "iso"},
    {"class val K[A: Any val]\n"
     "  fun f[B: (A & N)]() =>\n"
     "    iftype A <: I then let x: (V[A] | None) = None end",
     "K[G[Z]].f[N]()", "iso"}
  };

  for(const auto& program : programs)
  {
    for(bool takes_branch : {false, true})
    {
      std::string cap = program.cap;
      std::string src = std::string(
        "trait Imp\n"
        "trait V[X: Imp val]\n"
        "class C\n"
        "class val N\n"
        "  fun get(): (C iso | None) => None\n"
        "interface val G[Z: C #any*]\n"
        "  fun get(): (Z | None)\n"
        "interface val I\n"
        "  fun get(): (C iso^ | None)\n") + program.members + "\n"
        "actor Main\n"
        "  new create(env: Env) => g[C " + cap + (takes_branch ? "^" : "") +
        "]()\n"
        "  fun g[Z: C " + (takes_branch ? "#any*" : cap) + "]() => " +
        program.call + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(takes_branch)
      {
        TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      } else {
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(IftypeTest, NarrowingOutsideTheConstraintOfAnotherMethod)
{
  // The program names these, and they have type parameters of their own. The
  // first two branches never run. A C trn takes the last one.
  const char* outside = "type argument is outside its constraint";
  const char* narrowings[][3] =
  {
    {"C tag", "A <: C box", NULL},
    {"C trn", "A <: (C box & T #read)", NULL},
    {"C trn", "A! <: (C box & T #read)", outside}
  };

  const char* bodies[] =
  {
    "Q.g[A](a)",
    "let x: (J[A] | None) = None",
    "let x = object fun h[B: C val](b: B!) => None end\n"
    "      x.h[A](a)"
  };

  for(const auto& narrowing : narrowings)
  {
    for(const char* body : bodies)
    {
      std::string src = literal_in_branch(narrowing[0], narrowing[1], body);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(narrowing[2] != NULL)
      {
        TEST_ERROR(src.c_str(), narrowing[2]);
      } else {
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(IftypeTest, NarrowingOutsideTheConstraintOfAnotherMethodInAMutationRun)
{
  // A mutation run marks the methods of a literal, as well as its class.
  opt.mutate = true;

  std::string src = literal_in_branch("C trn", "A! <: (C box & T #read)",
    "let x = object fun h[B: C val](b: B) => None end\n"
    "      x.h[A](a)");
  TEST_ERROR(src.c_str(), "type argument is outside its constraint");
}

TEST_F(IftypeTest, LiteralInAMethodWithAConstraintThatNoTypeSatisfies)
{
  // The error is at the constraint, and not at the type parameter's copy in the
  // class of the literal too.
  const char* bodies[] =
  {
    "let x = {(b: H[A]) => None}",
    "let x = {(b: A) => None}",
    "let x = object fun k(b: H[A]) => None end",
    "let x = object\n"
    "      fun h(): U8 iftype A <: T box => 1\n"
    "      fun h(): U8 => 2\n"
    "      fun k(b: H[A]) => None\n"
    "    end"
  };

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string("trait T\n"
      "trait T2\n"
      "class H[X: Any #any]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive P\n"
      "  fun f[A: (T box & T2 ref)]() =>\n"
      "    ") + body;
    TEST_ERROR(src.c_str(),
      "type parameter constraint has no valid capability");
    EXPECT_EQ(7u, errors_get_first(opt.check.errors)->line);

    // The type argument for X leaves none here.
    TearDown();
    SetUp();
    src = std::string("trait T\n"
      "trait T2\n"
      "class H[X: Any #any]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "trait TT[X: Any #any]\n"
      "  fun f[A: (X & T2 ref)]() =>\n"
      "    ") + body + "\n"
      "class K is TT[T box]\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, LambdaTypeInAliasWithTypeArgumentOutsideTheConstraint)
{
  const char* uses[] =
  {
    "primitive P\n"
    "  fun f[A: C ref]() => let x: (F[A] | None) = None\n",
    "primitive P\n"
    "  fun f[A: C ref]() => {() => let x: (F[A] | None) = None}\n",
    "primitive P\n"
    "  fun f[A: C #any]() =>\n"
    "    iftype A <: C ref then let x: (F[A] | None) = None end\n",
    "class K[A: C ref]\n"
    "  let x: (F[A] | None) = None\n",
    "class K[A: C ref] is F[A]\n"
    "  fun apply(y: A): A => y\n",
    "class K[A: C ref] is (F[A] & T)\n"
    "  fun apply(y: A): A => y\n",
    "trait K[A: C ref] is F[A]\n"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    TearDown();
    SetUp();

    std::string src = std::string("class C\n"
      "trait T\n"
      "type F[Y: C val] is {(Y): Y}\n") + use +
      "actor Main\n"
      "  new create(env: Env) => None";
    TEST_ERROR(src.c_str(), "type argument is outside its constraint");
  }
}

TEST_F(IftypeTest, LambdaTypeValidOnlyInTheBranchCantLeaveIt)
{
  const char* leaves = "this value is used outside the iftype, but its type is "
    "valid only where the iftype's condition holds";

  const struct
  {
    const char* method;
    const char* error;
  } cases[] =
  {
    {"f[A: C #any]() =>\n"
      "    let x = iftype A <: C val then Q.make[A]() else return end\n"
      "    let k = x()", leaves},
    {"f[A: C #any]() =>\n"
      "    let x = iftype A <: C val then Q.written[A]() else return end\n"
      "    let k = x()", leaves},
    {"f[A: C #any]() =>\n"
      "    let x = iftype A <: C val then M[A] else return end\n"
      "    let k = x()", leaves},
    {"f[A: C #any]() =>\n"
      "    iftype A <: C val then\n"
      "      let g = Q.make[A]()\n"
      "      let h = {()(g) => let k = g()}\n"
      "    end", "this value can't be captured"},

    // The method calls itself, so the type parameter of the lambda type is the
    // one that the type argument narrows.
    {"f[A: C #any, B: HA[A] #any](): ({(B): (HA[A] | None)} | None) =>\n"
      "    let x = iftype B <: HA[C val] ref then\n"
      "      f[C val, B]()\n"
      "    else\n"
      "      return None\n"
      "    end\n"
      "    None", leaves}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.method);
    TearDown();
    SetUp();

    std::string src = std::string("class C\n"
      "class HA[X: C #any]\n"
      "class K[X: C val]\n"
      "type F[Y: C val] is {(): (K[Y] | None)}\n"
      "class M[Y: C val] is F[Y]\n"
      "  new create() => None\n"
      "  fun apply(): (K[Y] | None) => None\n"
      "primitive Q\n"
      "  fun make[Y: C val](): F[Y] => {(): (K[Y] | None) => None}\n"
      "  fun written[Y: C val](): {(): (K[Y] | None)} =>\n"
      "    {(): (K[Y] | None) => None}\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive P\n"
      "  fun ") + c.method;
    TEST_ERROR(src.c_str(), c.error);
  }
}

TEST_F(IftypeTest, LiteralWithSpecializationInABranchThatNeverRuns)
{
  // `A` has the capability of its constraint, which isn't the condition's, so
  // the conditions are never true.
  const char* narrowings[][2] =
  {
    {"C tag", "A <: C box"},
    {"Any tag", "A <: T box"},
    {"C box", "A <: C val"}
  };

  const char* literals[] =
  {
    "object\n"
    "        fun h(): U8 iftype B <: U8 => 1\n"
    "        fun h(): U8 => 2\n"
    "        fun k(x: A) => None\n"
    "      end",
    "object is TS[B] fun k(x: A) => None end",
    "object\n"
    "        fun h(): U8 iftype A <: C tag => 1\n"
    "        fun h(): U8 => 2\n"
    "        fun k(x: H[A]) => None\n"
    "      end"
  };

  for(const auto& narrowing : narrowings)
  {
    std::string prefix = std::string("trait T\n"
      "class C is T\n"
      "class H[X: Any #any]\n"
      "trait TS[B: Any val]\n"
      "  fun h(): U8 iftype B <: U8 => 1\n"
      "  fun h(): U8 => 2\n"
      "class K[X: ") + narrowing[0] + "]\n"
      "  fun h(): U8 iftype X <: U8 => 1\n"
      "  fun h(): U8 => 2\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "primitive P\n"
      "  fun f[A: " + narrowing[0] + ", B: Any val]() =>\n"
      "    iftype " + narrowing[1] + " then\n"
      "      let x";

    for(const char* literal : literals)
    {
      std::string src = prefix + " = " + literal + "\n"
        "    end";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }

    std::string named = prefix + ": (K[A] | None) = None\n"
      "    end";
    SCOPED_TRACE(named);
    TearDown();
    SetUp();
    TEST_COMPILE(named.c_str());
  }
}

TEST_F(IftypeTest, IntersectionConstraintHasTheCommonCapabilities)
{
  // The type parameter is only a tag, a val or a box.
  const char* programs[][2] =
  {
    // No error.
    {"primitive P\n"
     "  fun f[A: (I1 tag & I2 #send)](x: A) =>\n"
     "    let a: A = x\n"
     "    let b: A = x\n", NULL},
    {"primitive P\n"
     "  fun f[A: (I2 #send & I1 tag)](x: A) =>\n"
     "    let a: A = x\n"
     "    let b: A = x\n", NULL},
    {"primitive P\n"
     "  fun f[A: (TagOnly & I2 #send)](x: A) =>\n"
     "    let a: A = x\n"
     "    let b: A = x\n", NULL},
    {"class K[A: (I1 tag & I2 #send)]\n"
     "  let _a: A\n"
     "  new create(a: A) => _a = a\n"
     "  fun get(): A => _a\n", NULL},
    {"class K[A: ((I1 tag | I1 val) & I2 #read)]\n"
     "  let _a: A\n"
     "  new create(a: A) => _a = a\n"
     "  fun get(): I1 val => _a\n", NULL},
    {"actor K[A: (I1 tag & I2 #alias)]\n"
     "  be f(a: A) => None\n", NULL},
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) =>\n"
     "    iftype A <: (I1 tag & I2 #send) then\n"
     "      let a: A = x\n"
     "      let b: A = x\n"
     "    end\n", NULL},
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) => None\n"
     "  fun f[A: I1 #any](x: A) iftype A <: (TagOnly & I2 #send) =>\n"
     "    let a: A = x\n"
     "    let b: A = x\n", NULL},
    {"primitive P\n"
     "  fun f[A: (I1 val | (I1 ref & I2 box))](x: A): I1 val => x\n", NULL},
    {"primitive P\n"
     "  fun f[A: I1 #send](x: A!) =>\n"
     "    iftype A <: (I1 box & I2 #read) then let y: I1 tag = x end\n", NULL},

    // The capabilities that both sides allow are still not one.
    {"primitive P\n"
     "  fun f[A: (I1 #share & I2 #send)](x: A): I1 val => x\n",
     "function body isn't the result type"},
    {"primitive P\n"
     "  fun f[A: (I1 #send & I2 #any)](x: A) => let a: A = x\n",
     "right side must be a subtype of left side"},

    // An `A!` that is a tag doesn't make A one, also in a condition inside.
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) =>\n"
     "    iftype A! <: I1 tag then let a: A = x end\n",
     "right side must be a subtype of left side"},
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) =>\n"
     "    iftype A! <: I1 tag then\n"
     "      iftype A <: I2 #send then let a: A = x end\n"
     "    end\n",
     "right side must be a subtype of left side"},
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) => None\n"
     "  fun f[A: I1 #any](x: A) iftype A! <: I1 tag and A <: I2 #send =>\n"
     "    let a: A = x\n",
     "right side must be a subtype of left side"},

    // The constraint of B names one that nothing meets, or nothing takes the
    // branch.
    {"primitive P\n"
     "  fun f[A: (I1 tag & I2 box), B: A]() => None\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 iso, B: I1 #any]() =>\n"
     "    iftype (A, B) <: (I1 tag, (A & I2 box)) then None end\n", NULL},

    // Nothing takes the guarded method, and Z has no constraint outside of it.
    {"primitive P\n"
     "  fun f[A: I1 iso]() => None\n"
     "  fun f[A: I1 iso]() iftype A <: I1 tag =>\n"
     "    object fun g[Z: (A & I2 box)](z: Z) => None end\n", NULL},

    // The capability on one side is that of another type parameter.
    {"primitive P\n"
     "  fun f[A: I1 box, B: (A & I2 val)]() => None\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 box, B: I1 #any]() =>\n"
     "    iftype B <: (A & I2 val) then None end\n",
     "type parameter constraint has no valid capability"},

    // B has only the capability that the condition around it allows.
    {"primitive P\n"
     "  fun f[A: I1 #any, B: I1 #any]() =>\n"
     "    iftype B <: I1 val then\n"
     "      iftype A <: (B & I2 tag) then None end\n"
     "    end\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 #any, B: I1 #any]() => None\n"
     "  fun f[A: I1 #any, B: I1 #any]() iftype B <: I1 val =>\n"
     "    iftype A <: (I2 tag & B) then None end\n",
     "type parameter constraint has no valid capability"},

    // Each place that can have a constraint or a condition.
    {"type Bad[A: (I1 val & I2 box)] is A\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f(x: {[A: (I1 val & I2 box)](A)}) => None\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 #any]() =>\n"
     "    iftype A! <: (I1 val & I2 box) then None end\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 #any]() =>\n"
     "    iftype A <: I1 ref then\n"
     "      None\n"
     "    elseif A <: (I1 val & I2 box) then\n"
     "      None\n"
     "    end\n",
     "type parameter constraint has no valid capability"},

    // No capability is on both sides.
    {"primitive P\n"
     "  fun f[A: (I1 tag & I2 #read)](x: A) => None\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: (I1 ref & I2 box)](x: A, y: A): A => x\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: (I1 ref & I2 box)]() => None\n",
     "type parameter constraint has no valid capability"},
    {"class K[A: (I1 ref & I2 box)]\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: BoxVal](x: A) => None\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) => iftype A <: BoxVal then None end\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 #any](x: A) => None\n"
     "  fun f[A: I1 #any](x: A) iftype A <: (I1 box & I2 val) => None\n",
     "type parameter constraint has no valid capability"},
    {"primitive P\n"
     "  fun f[A: I1 #any, B: I1 #any](x: A) =>\n"
     "    iftype (A, B) <: (I1 box, BoxVal) then None end\n",
     "type parameter constraint has no valid capability"}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program[0]);
    TearDown();
    SetUp();

    std::string src = std::string("interface I1\n"
      "interface I2\n"
      "type TagOnly is I1 tag\n"
      "type BoxVal is (I1 box & I2 val)\n") + program[0] +
      "actor Main\n"
      "  new create(env: Env) => None\n";

    if(program[1] == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), program[1]);
    }
  }
}

TEST_F(IftypeTest, ConstraintWithoutACapabilityIsReportedOnce)
{
  const char* no_cap = "type parameter constraint has no valid capability";
  const char* start =
    "interface I1[X]\n"
    "interface I2\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "primitive P\n";
  const char* methods[] =
  {
    // The constraint names its own type parameter.
    "  fun f[A: (I1[A] #read & I2 iso)]() => None\n",
    // Another type parameter names it first.
    "  fun f[B: A, A: (I1[U8] iso & I2 val)](a: A, b: B) => None\n"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERROR((std::string(start) + method).c_str(), no_cap);
  }

  // Each clause of a guard is a condition.
  TearDown();
  SetUp();
  TEST_ERRORS_2((std::string(start) +
    "  fun f[A: I2 #any, B: I2 #any]() => None\n"
    "  fun f[A: I2 #any, B: I2 #any]()\n"
    "    iftype A <: (I2 ref & I1[U8] box) and B <: (I2 iso & I1[U8] val)\n"
    "  =>\n"
    "    None\n").c_str(), no_cap, no_cap);
}

TEST_F(IftypeTest, BranchThatNoTypeArgumentTakesKeepsCapabilities)
{
  const char* methods[] =
  {
    // The outer condition leaves an A that is a ref.
    "[A: Foo #read](a: A): U8 =>\n"
    "    iftype A <: (J ref | J tag) then\n"
    "      iftype A <: J val then 1 else 2 end\n"
    "    else 3 end\n",

    // The branch uses A as the condition says.
    "[A: Foo box](a: A) =>\n"
    "    iftype A <: Foo val then a.on_val() end\n",
    "[A: Foo tag](a: A) =>\n"
    "    iftype A <: Foo iso then a.on_tag() end\n",

    // A keeps the capability that it has outside.
    "[A: Foo val](a: A) =>\n"
    "    iftype A <: J ref then a.on_val() end\n",
    "[A: Foo val](a: A) =>\n"
    "    iftype A <: J ref then\n"
    "      let x = {(b: A) => b.on_val()}\n"
    "      let y = object let h: (Array[A] | None) = None end\n"
    "    end\n",

    // The condition doesn't name B.
    "[Z: Foo #read, B: Foo #send](b: B) =>\n"
    "    iftype Z <: (Foo ref | Foo tag) then\n"
    "      iftype B <: Z then b.on_tag() end\n"
    "    end\n",

    // The inner condition changes the capability.
    "[A: Foo #read](a: A) =>\n"
    "    iftype A <: Foo tag then\n"
    "      iftype A^ <: Foo #send then a.on_val() end\n"
    "    end\n",
    "[A: Foo #read](a: A) =>\n"
    "    iftype A <: Foo tag then\n"
    "      iftype A! <: Foo #send then a.on_val() end\n"
    "    end\n"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();

    std::string src = std::string("trait J\n"
      "  fun val on_val() => None\n"
      "  fun tag on_tag() => None\n"
      "class Foo is J\n"
      "primitive P\n"
      "  fun f") + method +
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, ValueInABranchThatNothingTakesFitsAnyType)
{
  // It fits a Foo val, but that doesn't make B a val.
  const char* cases[][2] =
  {
    {"let v: Foo val = b", NULL},
    {"b.on_val()", "receiver type is not a subtype of target type"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class Foo\n"
      "  fun val on_val() => None\n"
      "primitive P\n"
      "  fun f[Z: Foo #read, B: Foo #send](b: B) =>\n"
      "    iftype Z <: (Foo ref | Foo tag) then\n"
      "      iftype B <: Z then ") + c[0] + " end\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c[1] == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), c[1]);
    }
  }
}

TEST_F(IftypeTest, LiteralInAGuardedMethod)
{
  // No capability is left for `A` under the first guard. A C trn meets the
  // second one.
  const char* guards[][2] =
  {
    {"A: C trn, B: H[A] ref, Z: T #read", "A <: (C box & Z)"},
    {"A: C trn, B: H[A] ref, Z: T #read", "A! <: (C box & Z)"},
    {"A: C tag, B: H[A] ref, Z: T #read", "A <: C box"},
    {"A: C #any, B: H[A] ref, Z: T #read", "A <: C box"}
  };

  const char* literals[] =
  {
    "{(b: H[A]): H[A] => b}",
    "{(b: A!): A! => b}",
    "{(b: B): B => b}",
    "object let h: (H[A] | None) = None end"
  };

  for(const auto& guard : guards)
  {
    for(const char* literal : literals)
    {
      for(const char* kind : {"primitive", "trait"})
      {
        std::string head = std::string("  fun f[") + guard[0] + "](";
        std::string prefix = std::string("trait T\n"
          "class C is T\n"
          "class H[X: Any #any]\n"
          "actor Main\n"
          "  new create(env: Env) => None\n") +
          kind + " P\n" +
          head + "x: Any = None) => None\n";

        std::string body = prefix +
          head + "x: Any = None) iftype " + guard[1] + " =>\n"
          "    let l = " + literal;
        SCOPED_TRACE(body);
        TearDown();
        SetUp();
        TEST_COMPILE(body.c_str());

        std::string argument = prefix +
          head + "x: Any = " + literal + ") iftype " + guard[1] + " => None";
        SCOPED_TRACE(argument);
        TearDown();
        SetUp();
        TEST_COMPILE(argument.c_str());
      }
    }
  }
}

TEST_F(IftypeTest, NoCapabilityLeftRejected)
{
  const char* runtime_cap = "this capture violates capabilities, because the "
    "match would need to differentiate by capability at runtime instead of "
    "matching on type alone";

  // A C trn takes each branch with the subject `A!` or `B!`.
  const char* programs[][2] =
  {
    {"(a: A) => iftype A <: (C box & T #read) then\n"
     "    try a as C box end end", "Cannot cast to subtype"},
    {"(a: A) => iftype A <: (C box & T #read) then\n"
     "    match a | let y: P => None end end", "this pattern can never match"},
    {"(a: A) => iftype A <: (C box & T #read) then\n"
     "    match a | let y: C box => y.me() else None end end",
     "match is exhaustive, the else clause is unreachable"},
    {"(a: A) => iftype A! <: (C box & T #read) then\n"
     "    match a | let y: C val => None end end", runtime_cap},

    // `i` can be a C iso.
    {"(i: iso->A) => iftype A! <: (C box & T #read) then\n"
     "    match i | let y: C ref => None end end", runtime_cap},

    // The caller still has the C trn.
    {"(a: A!): A^ ? =>\n"
     "    iftype A! <: (C box & T #read) then consume a else error end",
     "function body isn't the result type"},

    // `D` can be a C trn, and not only a C ref.
    {"() => None\n"
     "  fun g[B: C trn, D: C #any](d: D) =>\n"
     "    iftype B! <: (C box & T #read) then\n"
     "      iftype D <: (B | C ref) then let r: C ref = d end end",
     "right side must be a subtype of left side"}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program[0]);
    TearDown();
    SetUp();
    TEST_ERROR(no_capability_left(program[0]).c_str(), program[1]);
  }
}

// The parts of the programs for DependentTypeParamIsNarrowed.
static const char* const dependent_types =
  "trait C\n"
  "class C1 is C\n"
  "trait D\n"
  "class Bag[X]\n"
  "  fun box n(): U32 => 7\n"
  "primitive T\n"
  "  fun a[X: C box](y: Bag[X] ref): U32 => y.n()\n"
  "  fun t[X: C box, Y: Bag[X] ref](y: Y): U32 => y.n()\n"
  "  fun u[X: C box, Y: Bag[X] ref, Z: Bag[Y] ref](z: Z): U32 => z.n()\n"
  "  fun cd[X: (C box | D box)](y: Bag[X] ref): U32 => y.n()\n"
  "  fun d[X: D box](y: Bag[X] ref): U32 => y.n()\n"
  "actor Main\n"
  "  new create(env: Env) => None\n";


static std::string with_dependent_types(const char* code)
{
  return std::string(dependent_types) + code;
}


TEST_F(IftypeTest, DependentTypeParamIsNarrowed)
{
  // Where the condition on `A` holds, a `B` is a Bag of the narrowed A.
  const char* programs[] =
  {
    // Both on the method, both on the type, and one on each.
    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
    "    iftype A <: C box then\n"
    "      let v: Bag[A] ref = b\n"
    "      T.a[A](b)\n"
    "      T.t[A, B](b)\n"
    "    end",

    "class P[A: Any #any, B: Bag[A] ref]\n"
    "  fun f(b: B) =>\n"
    "    iftype A <: C box then\n"
    "      let v: Bag[A] ref = b\n"
    "      T.a[A](b)\n"
    "      T.t[A, B](b)\n"
    "    end",

    "class P[A: Any #any]\n"
    "  fun f[B: Bag[A] ref](b: B) =>\n"
    "    iftype A <: C box then\n"
    "      let v: Bag[A] ref = b\n"
    "      T.a[A](b)\n"
    "      T.t[A, B](b)\n"
    "    end",

    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) iftype A <: C box =>\n"
    "    let v: Bag[A] ref = b\n"
    "    T.a[A](b)\n"
    "    T.t[A, B](b)\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) => None",

    "class P[A: Any #any, B: Bag[A] ref]\n"
    "  fun f(b: B) iftype A <: C box =>\n"
    "    let v: Bag[A] ref = b\n"
    "    T.a[A](b)\n"
    "    T.t[A, B](b)\n"
    "  fun f(b: B) => None",

    "class P[A: Any #any]\n"
    "  fun f[B: Bag[A] ref](b: B) iftype A <: C box =>\n"
    "    let v: Bag[A] ref = b\n"
    "    T.a[A](b)\n"
    "    T.t[A, B](b)\n"
    "  fun f[B: Bag[A] ref](b: B) => None",

    // `E` depends on `A` through `B`. It's declared before it, too.
    "primitive P\n"
    "  fun f[E: Bag[B] ref, B: Bag[A] ref, A: Any #any](e: E) =>\n"
    "    iftype A <: C box then T.u[A, B, E](e) end",

    "class P[E: Bag[B] ref, B: Bag[A] ref, A: Any #any]\n"
    "  fun f(e: E) iftype A <: C box => T.u[A, B, E](e)\n"
    "  fun f(e: E) => None",

    // `E` is the method's, and the guard's `A` and `B` are the type's.
    "class P[A: Any #any, B: Bag[A] ref]\n"
    "  fun f[E: Bag[B] ref](e: E) iftype A <: C box => T.u[A, B, E](e)\n"
    "  fun f[E: Bag[B] ref](e: E) => None",

    // Each clause of an `and` guard, and an `or` guard.
    "class P[A: Any #any, B: Bag[A] ref, E: Any #any, F: Bag[E] ref]\n"
    "  fun f(b: B, e: F) iftype A <: C box and E <: D box =>\n"
    "    T.a[A](b)\n"
    "    T.d[E](e)\n"
    "  fun f(b: B, e: F) => None",

    "class P[A: Any #any, B: Bag[A] ref]\n"
    "  fun f(b: B) iftype A <: C box or A <: D box => T.cd[A](b)\n"
    "  fun f(b: B) => None",

    // A tuple of subjects, a nested iftype, and an `elseif`.
    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref, E: Any #any, F: Bag[E] ref]\n"
    "    (b: B, e: F) =>\n"
    "    iftype (A, E) <: (C box, D box) then\n"
    "      T.a[A](b)\n"
    "      T.d[E](e)\n"
    "    end",

    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
    "    iftype A <: D box then T.d[A](b)\n"
    "    elseif A <: Any #read then\n"
    "      iftype A <: C box then T.t[A, B](b) end\n"
    "    end",

    // The subject has a `!`.
    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
    "    iftype A! <: C box then let v: Bag[A] ref = b end",

    // The constraint is an alias.
    "type Al[X] is Bag[X] ref\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Al[A]](b: B) =>\n"
    "    iftype A <: C box then T.t[A, B](b) end",

    // Types of lambdas.
    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
    "    iftype A <: C box then\n"
    "      let g: {(B): U32} = {(x: B): U32 => x.n()}\n"
    "      let h: @{(B): U32} = @{(x: B): U32 => 7}\n"
    "      g(b)\n"
    "    end",

    // The iftype is in a literal.
    "primitive P\n"
    "  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
    "    {(x: B) => iftype A <: C box then T.t[A, B](x) end}(b)\n"
    "    object\n"
    "      fun g[E: Bag[B] ref](e: E) =>\n"
    "        iftype A <: C box then T.u[A, B, E](e) end\n"
    "    end.g[Bag[B] ref](Bag[B])",

    // Each constraint names the other type parameter.
    "interface I[X]\n"
    "  fun box i(x: X)\n"
    "interface J[X]\n"
    "  fun box j()\n"
    "primitive P\n"
    "  fun g[X: (I[Y] ref & C ref), Y: J[X] ref](x: X, y: Y) => x.i(y)\n"
    "  fun f[A: I[B] ref, B: J[A] ref](a: A, b: B) =>\n"
    "    iftype A <: C ref then g[A, B](a, b) end"
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(program).c_str());
  }
}


TEST_F(IftypeTest, DependentTypeParamInInheritedMethods)
{
  const char* trait =
    "trait Tr[A: Any #any, B: Bag[A] ref]\n"
    "  fun f(b: B) iftype A <: C box => T.t[A, B](b)\n"
    "  fun f(b: B) => None\n"
    "  fun g(b: B) => iftype A <: C box then T.t[A, B](b) end\n";

  const char* types[] =
  {
    "class Q[A: Any #any, B: Bag[A] ref] is Tr[A, B]",
    "class Q[B: Any #any, A: Bag[B] ref] is Tr[B, A]",
    "class Q[X: Any #any] is Tr[X, Bag[X] ref]",
    "class Q is Tr[C box, Bag[C box] ref]",
    "class Q is Tr[D box, Bag[D box] ref]",

    // The type has its own specialization.
    "class Q[X: Any #any, Y: Bag[X] ref] is Tr[X, Y]\n"
    "  fun f(b: Y) iftype X <: C box => T.a[X](b)\n"
    "  fun f(b: Y) => None"
  };

  for(const auto& type : types)
  {
    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    TEST_COMPILE(
      with_dependent_types((std::string(trait) + type).c_str()).c_str());
  }
}


TEST_F(IftypeTest, DependentTypeParamInADroppedOrClause)
{
  // Inheritance can decide a clause of an `or` guard. Without that clause, the
  // narrowing of A changes and the one of B stays a Bag.
  std::string src = with_dependent_types(
    "trait Tr[A: Any #any, B: Bag[A] ref]\n"
    "  fun f(b: B) iftype A <: C box or A <: D box => T.cd[A](b)\n"
    "  fun f(b: B) => None\n"
    "class D1 is D\n"
    "class Q[X: D1 #any, Y: Bag[X] ref] is Tr[X, Y]\n"
    "class R[X: U8, Y: Bag[X] ref] is Tr[X, Y]");

  TEST_COMPILE(src.c_str());
}


TEST_F(IftypeTest, DependentTypeParamWithTypeArgLeavesAsItself)
{
  const char* methods[] =
  {
    "  fun f[A: Any #any, B: Bag[A] ref](b: B): B =>\n"
    "    let v = iftype A <: C box then b else b end\n"
    "    v",

    "  fun f[A: Any #any, B: Bag[A] ref](b: B): Array[B] =>\n"
    "    iftype A <: C box then\n"
    "      if true then return [b] end\n"
    "      let r = Array[B]\n"
    "      r.push(b)\n"
    "      r\n"
    "    else\n"
    "      [b]\n"
    "    end"
  };

  for(const auto& method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(
      with_dependent_types((std::string("primitive P\n") + method).c_str())
      .c_str());
  }
}


// Types for values that leave an `iftype`.
static const char* const leaving_types =
  "interface Foo\n"
  "  fun mark() => None\n"
  "interface Bar\n"
  "  fun bar() => None\n"
  "class C is (Foo & Bar)\n"
  "  new create() => None\n"
  "  fun mark() => None\n"
  "  fun bar() => None\n"
  "  fun m() => None\n"
  "class K\n"
  "  new create() => None\n"
  "class Bag[T: Any #any]\n"
  "  new create() => None\n"
  "struct S1\n"
  "  new create() => None\n"
  "type Al[X: Any #any] is (X | K val)\n"
  "type Opt[X: Any #any] is (X | None)\n"
  "interface J[X: Any #any]\n"
  "  fun box i(): iso->X\n"
  "  fun box b(): box->X\n"
  "interface H[T: Foo #any]\n"
  "  fun h(): T^\n"
  "primitive Tk\n"
  "  fun s[X: Any #any](x: X) => None\n"
  "actor Main\n"
  "  new create(env: Env) => None\n"
  "primitive P\n";


TEST_F(IftypeTest, DependentTypeParamLeavesTheBranchWithConditionType)
{
  // `outside` is the type of a value of `type` after it leaves the branch.
  struct
  {
    const char* typeparams;
    const char* condition;
    const char* type;
    const char* outside;
  } const rows[] =
  {
    {"A: Any #any, B: A", "A <: C box", "B", "C box"},
    {"A: Any #any, B: A!", "A <: C iso", "B", "C tag"},
    {"A: Any #share, B: A", "A! <: C val", "B", "C val"},
    {"A: Any #any, B: A", "A! <: C box", "B", "C box"},
    {"A: Any #any, E: Any #any, B: A!", "A <: E", "B", "E!"},
    {"A: Any #any, E: Any #any, B: A", "A <: E", "B", "E!"},
    {"A: Any #share, E: Any #share, B: A", "A <: E", "B", "E"},
    {"A: Any #any, B: (A | String val)",
      "A <: C val", "B", "(C val | String val)"},
    {"A: Any #any, E: Any #share, F: Any #share, B: (A! | F)",
      "A <: E", "B", "(E | F)"},
    {"A: Any #any, B: (A & Foo #any)", "A <: C box", "B", "C box"},
    {"A: Any #any, B: A, D: B", "A <: C box", "D", "C box"},
    {"A: Any #any, D: A!, B: D!", "A <: C iso", "B", "C tag"},
    {"A: Any #any, B: A, D: B", "B <: C box", "D", "C box"},
    {"A: Any #any, B: A",
      "A <: (C box | String box)", "B", "(C box | String box)"},
    {"A: Any #any, B: Al[A]", "A <: C val", "B", "(C val | K val)"},
    {"A: Any #any, B: Al[A]!", "A <: C val", "B", "(C val | K val)"},
    {"A: Any ref, B: A box", "A <: C ref", "B", "C box"},
    {"A: Any ref, E: Any ref, B: A box", "A <: E", "B", "E box"},
    {"A: Any #any, B: A", "(A, B) <: (C box, K box)", "B", "K box"},
    {"A: Any #any, B: A", "A <: (Foo #any & #read)", "B", "Foo box"},
    {"A: Any #any, B: A",
      "A <: ((C #any | K #any) & #read)", "B", "(C box | K box)"},
    {"A: Any val, B: A, G: B", "A <: (G | None)", "B", "(G | None)"},
    {"A: Any val, B: A", "A <: (B & C val)", "B", "C val"},
    {"A: Any val, B: A", "A <: ((B & C val) | None)", "B", "(C val | None)"},
    {"A: Any #share, D: Bag[A] val, B: (A | D)",
      "A <: C val", "B", "(C val | D)"},
    {"A: Any #share, F: Any #share, E: Any #share, B: (A & F)",
      "(A!, F) <: (E, C val)", "B", "C val"},
    {"A: Any #share, D: A, F: Any #share, E: Any #share, B: (D & F)",
      "(A!, F) <: (E, C val)", "B", "C val"},
    {"A, B: A", "A <: S1 ref", "B", "S1 ref"},
    {"A: Any #share, B: (A & Foo val)", "A <: #share", "B", "Foo val"},

    // More than one capability of A meets the condition. The type is still one
    // type, which matters for a struct.
    {"A: Any #any, B: A", "A! <: C #read", "B", "C box"},
    {"A: Any #any, B: A", "A! <: C tag", "B", "C tag"},
    {"A, B: A", "A! <: S1 box", "B", "S1 box"},
    {"A, B: A", "A! <: S1 #read", "B", "S1 box"},
    {"A: Any #any, B: A", "A! <: (C box | K tag)", "B", "(C box | K tag)"},

    // With `A! <: E` and `A^ <: E`, E can have another capability than A. So
    // the constraint of E takes the place of E.
    {"A: Any #share, E: Any #share, B: A", "A! <: E", "B", "Any tag"},
    {"A: Any #any, E: Any #any, B: A",
      "A! <: (E | None)", "B", "(Any tag | None)"},
    {"A: Any #any, E: Any #any, B: A",
      "A! <: (E & Foo #any)", "B", "Foo tag"},
    {"A: Any #any, E: Any #any, B: A",
      "A! <: Opt[E]", "B", "(Any tag | None)"},
    {"A: Any #any, E: Any #any, B: A", "A^ <: E", "B", "Any tag"},
    {"A: Any #any, E: C #share, B: A", "A! <: E", "B", "C tag"},
    {"A: Any #any, E: C #share, B: A",
      "A! <: (E | K val)", "B", "(C tag | K val)"},
    {"A: Any #any, E: C #share, D: A, B: D", "A! <: E", "B", "C tag"},
    {"A: Any #any, E: C val, B: A!", "A! <: E", "B", "C val"},
    {"A: Any #any, E: E2, E2: C val, B: A!", "A! <: E", "B", "C val"},
    {"A: Any #any, E: (C val | K tag), B: A",
      "A! <: E", "B", "(C val | K tag)"},
    {"A: Any #any, E: C iso, B: A", "A^ <: E", "B", "C tag"},
    {"A: Any #any, E: C box, B: A", "A! <: E", "B", "C box"},
    {"A: C #any, B: A", "A! <: B", "B", "C tag"},

    // An E without a constraint says nothing.
    {"A: Any #any, E, B: A", "A! <: (E & Foo #any)", "B", "Foo tag"},
    {"A: Any #any, E, B: A", "A! <: ((E & C val) | K val)", "B",
      "(C val | K val)"},

    // In the branch, the `A` in the constraint of `B` or `D` adds nothing to
    // the other type there.
    {"A: Any val, B: (A | Foo val)", "A <: Foo val", "B", "Foo val"},
    {"A: Any val, B: (A | Foo val)", "A <: C val", "B", "Foo val"},
    {"A: Any val, E: Any val, B: (A | E)", "A <: E", "B", "E"},
    {"A: Any val, E: Any val, D: (A | E), B: D", "A <: E", "B", "E"},

    // A struct or a bare type can't be in a union.
    {"A, B: A", "A <: S1 ref", "(B | None)", "(B! | None)"},
    {"A", "A <: S1 ref", "(A | None)", "(A! | None)"},
    {"A: Any val, B: A", "A <: @{()} val", "(B | None)", "(B | None)"},
    {"A: Any val", "A <: @{()} val", "(A | None)", "(A | None)"},
    {"A, B: A",
      "A <: S1 ref", "((B | None), B)", "((B! | None), S1 ref)"},
    {"A, B: A",
      "A <: S1 ref", "((B, U8) | None)", "((S1 ref, U8) | None)"},

    // The value keeps its type parameter if its constraint doesn't name the one
    // in the condition, if the condition doesn't limit the values, if the type
    // outside would be that type parameter or a union with it, if the supertype
    // can't be written, or if a constraint names `A` only in a type argument.
    {"A: Any #share, B: A", "B <: C val", "A", "A"},
    {"A, B: A", "A <: #share", "B", "B!"},
    {"A: Any val, B: A", "A <: Opt[B]", "B", "B"},
    {"A: Any val, B: A", "A <: (B & #share)", "B", "B"},
    {"A: Any val, B: A", "A <: ((B & Any val) | None)", "B", "B"},
    {"A: Any val, B: A", "A <: B", "B", "B"},
    {"A: Any val, B: A", "A <: (B | None)", "B", "B"},
    {"A: Any val, B: A", "A <: (None | B)", "B", "B"},
    {"A: Any #any, B: A", "A <: B!", "B", "B!"},
    {"A: Any #any, E: Any #any, B: A",
      "(A, E) <: (H[E] box, Foo #any)", "B", "B!"},
    {"A: Any val, B: A!", "A <: B", "B", "B"},
    {"A: Any val, B: A!", "A <: (B | None)", "B", "B"},
    {"A: Any #share, B: Bag[A] #share", "A <: C val", "B", "B"},
    {"A: Any #share, B: (J[A] #share & Foo #share)", "A <: C val", "B", "B"},
    {"A, E: #share, B: A", "A! <: E", "B", "B!"},
    {"A: Any #any, E, B: A", "A! <: (E | C val)", "B", "B!"},
    {"A: Any #any, E, B: A", "A! <: (E | None)", "B", "B!"},
    {"A, E: S1 ref, F: S1 ref", "A <: ((E & F) | C ref)", "A", "A!"},
    {"A, E: S1 ref, F: S1 ref, B: A",
      "A <: ((E & F) | C ref)", "B", "B!"},

    // A condition that is only a capability set gives no type, so the type
    // comes from the constraint. An `Any` is one.
    {"A: Any #share, B: A", "A <: (#share | Foo)", "B", "Any tag"},
    {"A: Any #share, B: A", "A <: #share", "B", "Any tag"},
    {"A: Any #any, E: #share, B: A", "A! <: E", "B", "Any tag"},
    {"A: Foo #read, B: A", "A <: #share", "B", "Foo val"}
  };

  for(const auto& row : rows)
  {
    // The element type of an array is invariant, so only the exact type fits.
    std::string src = std::string(leaving_types) +
      "  fun f[" + row.typeparams + "](v: " + row.type + ") ? =>\n"
      "    let s = iftype " + row.condition + " then v else error end\n"
      "    let a = [s]\n"
      "    let r: Array[" + row.outside + "] = a";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// The check of the type arguments opens the recursive alias in the union, which
// looks for the scope of the type that leaves the branch.
TEST_F(IftypeTest, UnionWithARecursiveAliasInATypeThatLeavesTheBranch)
{
  struct { const char* constraint; const char* condition; const char* type; }
    cases[] =
  {
    {"Inv[box->(R | U8)] ref", "Inv[box->(R | U8)] ref", "Any box"},
    {"Any ref", "(Inv[box->(R | U8)] ref | Inv[U8] ref)", "Any box"},
    {"Any ref", "(Inv[box->(R | U8)] ref & Any ref)", "Any box"},
    {"Any #any", "(Inv[box->(R | U8)] ref, U8)", "(Any box, U8)"},
    {"Any #any", "(Inv[box->(R | U8)] ref, (U8 | R))", "(Any box, Any box)"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("class Inv[X]\n"
      "type R is (None | Array[R])\n"
      "class C\n"
      "  fun f[B: ") + c.constraint + "](b: B!, e: " + c.type + "): " + c.type +
      " =>\n"
      "    iftype B <: " + c.condition + " then b else e end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// Each type in the condition keeps its own capability outside the branch.
TEST_F(IftypeTest, TypesLeaveTheBranchWithTheirOwnCapabilities)
{
  // `value` uses `v`, which has the type `type`.
  struct
  {
    const char* typeparams;
    const char* condition;
    const char* type;
    const char* value;
    const char* outside;
  } const rows[] =
  {
    {"A: (C trn | K val)", "A <: (C trn | K val)", "A", "consume v",
      "(C trn | K val)"},
    {"A: (C trn | K val)", "A <: (C trn | K val)", "A", "v",
      "(C box | K val)"},
    {"A: Any #any", "A <: (C iso | K ref)", "A", "consume v",
      "(C iso | K ref)"},
    {"A: Any #any", "A <: (C iso | K ref)", "A", "v", "(C tag | K ref)"},
    {"A: Any #any", "A <: (C #read | K #share)", "A", "v", "(C box | K tag)"},
    {"A: Any #any", "A <: (C trn | (K val | String box))", "A", "v",
      "(C box | K val | String box)"},
    {"A: Any #any", "A <: Al[C trn]", "A", "v", "(C box | K val)"},
    {"A: Any #any, E: C val", "A <: (E | K trn)", "A", "consume v",
      "(E | K trn)"},
    {"A: Foo trn, B: (A | K val)", "A <: C trn", "B", "consume v",
      "(C trn | K val)"},

    // Two members with the same class.
    {"A: Any #any", "A <: (C trn | C val)", "A", "v", "(C box | C val)"},
    {"A: Any #any", "A <: (C ref | C val)", "A", "v", "(C ref | C val)"},
    {"A: Any #any, B: A", "A! <: (C ref | C val)", "B", "v",
      "(C ref | C val)"},

    // One member has each capability that the other one has.
    {"A: Any #any", "A <: (C ref | C #read)", "A", "v", "C box"},
    {"A: Any #any", "A <: (C #read | C ref)", "A", "v", "C box"},

    // The constraint of `A` leaves only some capabilities for each type.
    {"A: (C trn | K val)", "A <: C #any", "A", "consume v", "C trn"},
    {"A: (C trn | K val)", "A <: K #any", "A", "v", "K val"},
    {"A: (C trn | K val)", "A <: (C #any | K #any)", "A", "consume v",
      "(C trn | K val)"},

    {"A: ((C trn | K val) & Any #any)", "A <: (C #any | K #any)", "A", "v",
      "(C box | K val)"},
    {"A: Al[C trn]", "A <: (C #any | K #any)", "A", "v", "(C box | K val)"},
    {"E: C trn, A: (E | K val)", "A <: (C #any | K #any)", "A", "v",
      "(C box | K val)"},
    {"A: (Bag[C] ref | Bag[K] val)", "A <: (Bag[C] #any | Bag[K] #any)", "A",
      "v", "(Bag[C] ref | Bag[K] val)"},

    // Here it leaves none for one of the types. So a `match` on the value can't
    // have a case for that type.
    {"A: (C trn | K val)", "A <: (C val | K val)", "A", "v", "K val"},
    {"A: (C trn | K val)", "A <: (String #any | K #any)", "A", "v", "K val"},

    // One type with two capabilities in the constraint stays two types.
    {"A: (C ref | C val)", "A <: C #any", "A", "v", "(C ref | C val)"},
    {"A: (C ref | C val), B: A", "A <: C #any", "B", "v", "(C ref | C val)"},
    {"D: (C ref | C val), A: D", "A <: C #read", "A", "v", "(C ref | C val)"},
    {"A: (C ref | C val)", "A <: C #share", "A", "v", "C val"},
    {"A: Any #any, E: (C ref | C val | K box)", "A! <: (E & (C #any | K #any))",
      "A", "v", "(C ref | C val | K box)"},
    {"A: Any #any, E: (C ref | C val | K box), B: A",
      "A! <: (E & (C #any | K #any))", "B", "v", "(C ref | C val | K box)"},

    // A C is a Foo, but it can have a capability here that a Foo can't.
    {"A: Any #any", "A <: (Foo #read | C ref)", "A", "v", "(Foo box | C ref)"},
    {"A: Any #any", "A <: (C ref | Foo #read)", "A", "v", "(C ref | Foo box)"},

    // The `!` rules out the C.
    {"A: Any #any", "A! <: (C trn | K val)", "A", "v", "K val"},
    {"A: Any #any, B: A", "A! <: (C trn | K val)", "B", "v", "K val"},

    // The same through another type parameter.
    {"D: (C trn | K val), A: D", "A <: (C #any | K #any)", "A", "consume v",
      "(C trn | K val)"},
    {"D: (C trn | K val), A: D!", "A <: (C #any | K #any)", "A", "v",
      "(C box | K val)"},
    {"A: (C trn | K val), B: A", "A <: (C #any | K #any)", "B", "consume v",
      "(C trn | K val)"},
    {"A: (C trn | K val), B: A", "A <: C #any", "B", "consume v", "C trn"},
    {"A: (C trn | K val), B: A!", "A <: (C #any | K #any)", "B", "v",
      "(C box | K val)"},
    {"A: (C trn | K val), B: (A & Any #any)", "A <: (C #any | K #any)", "B",
      "consume v", "(C trn | K val)"},
    {"A: (C trn | K val), D: A, B: D", "A <: (C #any | K #any)", "B",
      "consume v", "(C trn | K val)"},
    {"A: (C trn | K val), B: A", "A! <: (C #any | K #any)", "B", "consume v",
      "(C trn | K val)"},

    // The constraint of a type parameter in the condition.
    {"A: Any #any, E: (C trn | K val)", "A <: (E & C #any)", "A", "consume v",
      "C trn"},
    {"A: Any #any, E: (C trn | K val)", "A <: (E & (C #any | K #any))", "A",
      "consume v", "(C trn | K val)"},
    {"A: Any #any, E: (C box | K val)", "A! <: (E & (C #any | K #any))", "A",
      "consume v", "(C box | K val)"},
    {"A: Any #any, E: Foo #any, F: C val", "A <: ((E & F) | K trn)", "A",
      "consume v", "(C val | K trn)"},
    {"A: Any #any, E: Foo trn", "A <: ((E & Bar #any) | K val)", "A",
      "consume v", "((Foo trn & Bar trn) | K val)"},
    {"A: Any #any, E: (Foo #any | K #any), F: (C val | K trn)", "A <: (E & F)",
      "A", "consume v", "(C val | K trn)"},
    {"A: Any #any, E: C trn, B: A", "A! <: E!", "B", "consume v", "C box"},

    // A trn or a box of A meets a `C box` with the `!`.
    {"A: Any #any, B: (A & (C trn | K val))", "A! <: (C box | K val)", "B",
      "consume v", "(C trn | K val)"},
    {"A: Any #any, E: C box, B: (A & (C trn | K val))", "A! <: (E | K val)",
      "B", "consume v", "(C trn | K val)"},
    {"A: (C trn | K val)", "A! <: (C box | K val)", "A", "consume v",
      "(C trn | K val)"},

    // No type argument meets the condition. If the constraint and the condition
    // have no type in common, the value keeps its type parameter.
    {"A: Any #share", "A <: C trn", "A", "v", "C tag"},
    {"A: K val", "A <: C trn", "A", "v", "A"},

    // An `&` in the condition takes capabilities away from each type.
    {"A: Any #any", "A <: ((C trn | K val) & #send)", "A", "consume v",
      "K val"},
    {"A: Any #any", "A <: ((C #read | K #any) & #send)", "A", "consume v",
      "(C val | K tag)"},
    {"A: Any #any", "A <: ((C trn | K val) & (C #any | K #any))", "A",
      "consume v", "(C trn | K val)"},
    {"A: Any #any", "A <: ((C #read | K #any) & (C #send | K #share))", "A",
      "consume v", "(C val | K tag)"},
    {"A: Any #any", "A <: ((C trn | K val) & (Foo val | K #any))", "A",
      "consume v", "K val"},
    {"A: Any #any", "A <: ((Foo trn | K val) & (Bar #any | K #any))", "A",
      "consume v", "((Foo trn & Bar trn) | K val)"},
    {"A: Any #any", "A <: (C ref | (K #read & #share))", "A", "v",
      "(C ref | K val)"},
    {"A: Any #any", "A! <: (C #any & #read)", "A", "consume v", "C box"},
    {"A: Any #any, B: A", "A! <: (C #any & #read)", "B", "v", "C box"},

    // `K box` stands for a K trn too, before the `!`. The two types with a C
    // stay apart, as for a value of type A.
    {"A: Any #any, B: A", "A! <: (C ref | C val | K box)", "B", "v",
      "(C ref | C val | K box)"},
    {"A: Any #any, E: (C ref | C val | K box), B: A", "A! <: E", "B", "v",
      "(C ref | C val | K box)"},
    {"A: Any #any, E: #read, B: A", "A! <: (E & C #any)", "B", "v", "C box"},
    {"A: Any #any", "A <: (C #any & (#read | K #any))", "A", "v", "C box"},

    // The condition is about `A^`. A value that isn't consumed is a plain `C
    // iso` or `C trn`, and it still counts as a C.
    {"A: (C iso | K val), E: (C #any* | K #any*)",
      "A^ <: (E & (C #any* | K #any*))", "A", "v", "(C tag | K val)"},
    {"A: (C trn | K val), E: (C #any* | K #any*)",
      "A^ <: (E & (C #any* | K #any*))", "A", "v", "(C box | K val)"},

    // The constraint of A counts for the types in the constraint of E too.
    {"A: (C trn | K val), E: (C #any | K #any), F: (C #any | K #any)",
      "A <: (E & F)", "A", "consume v", "(C trn | K val)"},
    {"A: (C #send | K box), E: (K #any | C val), F: (K #share | Foo #share)",
      "A <: (E & F)", "A", "v", "C val"},
    {"A: (C trn | K val), E: (C box | K val)",
      "A! <: (E & (C #any | K #any))", "A", "consume v", "(C trn | K val)"},
    {"A: Any #any, E: (C trn | K val), F: (C val | K trn)",
      "A <: ((E & F) | String val)", "A", "v", "String val"},

    // An iso^ or a trn^ isn't in the constraint of a plain `C trn`.
    {"A: Any #any, E: (C trn | K box)", "A^ <: (E & (C #any | K #any))", "A",
      "v", "K box"},

    // Neither type parameter limits anything.
    {"A: Any #any, E, F, B: A", "A! <: (E & F)", "B", "v", "B!"},

    // Constraints that only name each other.
    {"A: E, E: A", "A <: (C #any | K #any)", "A", "v", "(C tag | K tag)"},
    {"A: Any #any, E: F, F: E, B: A", "A! <: E", "B", "v", "B!"},
    {"A: Any #any, E: F, F: E, B: A", "A! <: (E & C #any)", "B", "v", "C tag"},

    // Each capability of the `#read` is still the same type for a `B: A!`.
    {"A: Any #any, B: A!", "A! <: C #read", "B", "v", "C box"},
    {"A, B: A!", "A! <: S1 #read", "B", "v", "S1 box"},
    {"A: Any #any, E: C #read, B: A!", "A! <: E", "B", "v", "C box"},
    {"A: Any #any, B: (A! & Foo #any)", "A! <: C #read", "B", "v", "C box"},
    {"A: Any #any, B: (A! | None)", "A! <: C #read", "B", "v",
      "(C box | None)"},

    // A struct isn't an Any, so no type argument meets this condition.
    {"A: S1 #read", "A <: (Any ref | K val)", "A", "v", "A!"},

    {"A: Any #any", "A! <: (C box | K val)", "A", "consume v",
      "(C box | K val)"},
    {"A: Any #any", "A! <: (C tag | K val)", "A", "consume v",
      "(C tag | K val)"},
    {"A", "A! <: S1 box", "A", "consume v", "S1 box"},
    {"A: Any #any", "A^ <: (C iso^ | K val)", "A", "consume v",
      "(C iso | K val)"},

    // A part of the value, or what a method gives for it.
    {"A: Any #any", "A <: (C trn | K val)", "(A | None)", "consume v",
      "(C trn | K val | None)"},
    {"A: Any #any", "A <: (C trn | K val)", "(A, U8)", "v",
      "((C box | K val), U8)"},
    {"A: Any #any", "A <: (C trn | K val)", "J[A] box", "v.b()",
      "(C box | K val)"},
    {"A: Any #any", "A <: (C trn | K val)", "J[A] box", "v.i()",
      "(C tag | K val)"},
    {"A: Any #any", "A <: (C #read | K val)", "J[A] box", "v.i()",
      "(C tag | K val)"}
  };

  for(const auto& row : rows)
  {
    // The element type of an array is invariant, so only the exact type fits.
    std::string src = std::string(leaving_types) +
      "  fun f[" + row.typeparams + "](v: " + row.type + ") ? =>\n"
      "    let a = [iftype " + row.condition + " then " + row.value +
      " else error end]\n"
      "    let r: Array[" + row.outside + "] = a";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// The condition of an outer `iftype` or of the method's guard limits the
// capabilities too.
TEST_F(IftypeTest, TypesLeaveTheBranchWithTheCapabilitiesOfOuterConditions)
{
  const char* const methods[] =
  {
    "  fun f[A: Any #any](a: A) ? =>\n"
    "    iftype A <: (C trn | K val) then\n"
    "      let s = [iftype A <: (C #any | K #any) then a else error end]\n"
    "      let r: Array[(C box | K val)] = s\n"
    "    end",

    "  fun f[A: Any #any, B: A](b: B) ? =>\n"
    "    iftype A <: (C trn | K val) then\n"
    "      let s = [iftype A <: (C #any | K #any) then b else error end]\n"
    "      let r: Array[(C box | K val)] = s\n"
    "    end",

    "  fun f[A: Any #any](a: A) => None\n"
    "  fun f[A: Any #any](a: A) iftype A <: C trn or A <: K val =>\n"
    "    let s = [iftype A <: (C #any | K #any) then a else None end]\n"
    "    let r: Array[(C box | K val | None)] = s"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(leaving_types) + method).c_str());
  }
}


// With `A! <: E`, the value has the type from the constraint of `E`. The limits
// are for that too.
TEST_F(IftypeTest, LargeConstraintOfTheConditionsTypeNeedsADeclaredType)
{
  const std::string too_large =
    "the type of this value outside the iftype is too large to work out: ";
  std::string classes;
  std::string wide = "E: (Q0 val";
  std::string deep = "E0: C #any";

  for(int i = 0; i <= 32; i++)
    classes += "class Q" + std::to_string(i) + "\n";

  for(int i = 1; i <= 32; i++)
    wide += " | Q" + std::to_string(i) + " val";

  for(int i = 1; i <= 12; i++)
  {
    std::string e = "E" + std::to_string(i - 1);
    deep += ", E" + std::to_string(i) + ": (" + e + " | " + e + "!)";
  }

  struct
  {
    std::string typeparams;
    std::string condition;
    std::string error;
  } const rows[] =
  {
    {wide + ")", "A! <: E", "it would have more than 32 types in it"},
    {deep, "A! <: E12", "the constraints that link the value's type parameter "
      "to the one in the condition are too large"}
  };

  for(const auto& row : rows)
  {
    for(bool declared : {false, true})
    {
      std::string src = std::string(leaving_types) +
        "  fun f[A: Any #any, " + row.typeparams + ", B: A](b: B) ? =>\n"
        "    let s" + (declared ? ": B!" : "") + " = iftype " + row.condition +
        " then b else error end\n" + classes;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(declared)
      {
        TEST_COMPILE(src.c_str());
      } else {
        std::string error = too_large + row.error;
        TEST_ERROR(src.c_str(), error.c_str());
      }
    }
  }
}


// Each class in a union counts once, however many capabilities of `A` meet the
// condition.
TEST_F(IftypeTest, UnionOfManyClassesLeavesTheBranchOfAnAliasedCondition)
{
  std::string classes;
  std::string types;

  for(int i = 0; i < 32; i++)
  {
    std::string name = "Q" + std::to_string(i);
    classes += "class " + name + "\n";
    types += (types.empty() ? "" : " | ") + name + " #read";
  }

  const std::string conditions[] =
  {
    "(" + types + ")",
    "((" + types + ") & (Any #read | None))"
  };

  for(const std::string& condition : conditions)
  {
    std::string src = std::string(leaving_types) + classes +
      "primitive Q\n"
      "  fun f[A: Any #any, B: A](b: B): Any box ? =>\n"
      "    let s = iftype A! <: " + condition + " then b else error end\n"
      "    s";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// Each alias, or each type parameter, names the one before it twice. So this
// only finishes if one that repeats isn't looked at again.
TEST_F(IftypeTest, ValueWithALargeConstraintLeavesTheBranch)
{
  const int levels = 24;
  std::string aliases = "type T0 is (C trn | K val)\n";
  std::string typeparams = "E0: (C trn | K val)";

  for(int i = 1; i <= levels; i++)
  {
    std::string n = std::to_string(i);
    std::string before = std::to_string(i - 1);
    aliases += "type T" + n + " is (T" + before + " & (T" + before +
      " | C ref))\n";
    typeparams += ", E" + n + ": (E" + before + " | E" + before + "!)";
  }

  std::string last = std::to_string(levels);

  const std::string all_typeparams[] =
  {
    "A: T" + last,
    typeparams + ", A: E" + last
  };

  for(const std::string& params : all_typeparams)
  {
    std::string src = aliases + leaving_types +
      "  fun f[" + params + "](a: A): (C box | K val) ? =>\n"
      "    let s = iftype A <: (C #any | K #any) then a else error end\n"
      "    s";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// A member that isn't sendable can't go into a `val` lambda or an actor, unless
// the capture has a declared type with only sendable members.
TEST_F(IftypeTest, TypeThatIsNotSendableLeavesTheBranch)
{
  const char* error = "this parameter must be sendable (iso, val or tag)";

  struct
  {
    const char* body;
    const char* error;
  } const rows[] =
  {
    {"let g = {()(a) => None} val", error},
    {"let g = object be z() => let q = a end", error},
    {"let g = {()(x: (C tag | K val) = a) => None} val", NULL},
    {"let x: (C tag | K val) = a; let g = object be z() => let q = x end",
      NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(leaving_types) +
      "  fun f[A: (C trn | K val)](a: A) =>\n"
      "    iftype A <: (C trn | K val) then " + row.body + " end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), row.error);
    }
  }
}


TEST_F(IftypeTest, DependentTypeParamLeavesTheBranchInOtherWays)
{
  const char* methods[] =
  {
    // The expected type is checked in the branch, where `b` is still a `B`.
    "  fun f[A: Any #any, B: A](b: B): B^ =>\n"
    "    iftype A <: C box then consume b else consume b end",

    "  fun f[A: Any #any, B: A](b: B) ? =>\n"
    "    let s = iftype A <: C box then b else error end\n"
    "    s.m()",

    "  fun f[A: Any #any, E: Any #any, B: A](b: B): E^ ? =>\n"
    "    let s = iftype A <: E then consume b else error end\n"
    "    consume s",

    // The inner condition is on `B` itself, then on `A`, then both are on `A`.
    "  fun f[A: Any #any, B: A](b: B) ? =>\n"
    "    iftype A <: Foo box then\n"
    "      let s = iftype B <: C box then b else error end\n"
    "      s.m()\n"
    "    end",

    "  fun f[A: Any #any, B: A](b: B) ? =>\n"
    "    iftype B <: Foo box then\n"
    "      let s = iftype A <: C box then b else error end\n"
    "      s.m()\n"
    "    end",

    "  fun f[A: Any #any, B: A](b: B) ? =>\n"
    "    let s =\n"
    "      iftype A <: Foo box then\n"
    "        iftype A <: C box then b else error end\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    s.m()\n"
    "    s.mark()",

    // The outer condition makes `B` depend on `A`.
    "  fun f[A: Any val, B: Any val](b: B) ? =>\n"
    "    iftype B <: A then\n"
    "      let s = iftype A <: C val then b else error end\n"
    "      s.m()\n"
    "    end",

    "  fun f[A: Any #any, B: A](b: B) ? =>\n"
    "    let s = iftype A <: C box then (b, U8(1)) else error end\n"
    "    s._1.m()",

    "  fun f[A: Any #any, B: A](b: B, c: Bool) ? =>\n"
    "    let s =\n"
    "      iftype A <: C box then\n"
    "        while c do break b else b end\n"
    "      else\n"
    "        error\n"
    "      end\n"
    "    s.m()",

    "  fun f[A: Any #any, B: A](j: J[B] box) ? =>\n"
    "    let s = iftype A <: C ref then j.i() else error end\n"
    "    let z: C tag = s",

    "  fun f[A: Any #any, B: A](j: J[B] box) ? =>\n"
    "    let s = iftype A <: C ref then j.b() else error end\n"
    "    s.m()",

    // A union can't get a struct in it.
    "  fun f[A: Any ref, B: A](j: J[(B | None)] box) ? =>\n"
    "    let s = iftype A <: S1 ref then j.i() else error end",

    "  fun f[A: Any ref, E: Any ref, B: (A | E)](b: B) ? =>\n"
    "    let s =\n"
    "      iftype E <: S1 ref then\n"
    "        iftype A <: C ref then b else error end\n"
    "      else\n"
    "        error\n"
    "      end",

    // A capture without a type leaves the branch too.
    "  fun f[A: Any #share, B: A](b: B) =>\n"
    "    iftype A <: C val then\n"
    "      let g = {()(b) => b.m()}\n"
    "    end",

    "  fun f[A: Any #share, B: A](b: B) =>\n"
    "    iftype A <: C val then\n"
    "      let g = object fun apply() => b.m() end\n"
    "    end",

    // The outer condition makes `A` lead back to `B`.
    "  fun f[A: Any val, E: Any val, B: A](b: B) ? =>\n"
    "    iftype A <: (B | E) then\n"
    "      let s = iftype E <: C val then b else error end\n"
    "      let z: B = s\n"
    "    end",

    // The outer conditions make `E` and `F` lead to each other, and `F` to `A`.
    "  fun f[A: Any val, E: A, F: A](e: E) =>\n"
    "    iftype E <: F then\n"
    "      iftype F <: (E & A) then\n"
    "        let s = iftype A <: C val then e else None end\n"
    "        let z: (C val | None) = s\n"
    "      end\n"
    "    end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(leaving_types) + method).c_str());
  }
}


// The calls generate code for a value that has another type outside the branch.
// A number becomes a union there.
TEST_F(IftypeTest, DependentTypeParamLeavesTheBranchInACall)
{
  const char* src =
    "class C\n"
    "  fun box m() => None\n"
    "primitive P\n"
    "  fun f[A: C #any, B: A](a: A, b: B) =>\n"
    "    let s = iftype A <: C box then b else C end\n"
    "    let x: C box = s\n"
    "    x.m()\n"
    "  fun number[A: Any val, B: A](b: B): U16 =>\n"
    "    let s = iftype A <: (U8 | U16) then b else U16(3) end\n"
    "    match s\n"
    "    | let x: U8 => 1\n"
    "    | let x: U16 => x\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C box, C box](C, C)\n"
    "    P.f[C ref, C ref](C, C)\n"
    "    P.number[U8, U8](5)\n"
    "    P.number[U16, U16](500)\n"
    "    P.number[(U8 | U16), U8](5)\n"
    "    P.number[String, String](\"\")";

  TEST_COMPILE(src);
}


// Each constraint doubles the work to find the supertype of the next one. Past
// a limit, the value needs a declared type.
TEST_F(IftypeTest, DependentTypeParamWithTooMuchWorkNeedsADeclaredType)
{
  struct { int levels; bool declared; } const rows[] =
  {
    {4, false},
    {24, false},
    {24, true}
  };

  for(const auto& row : rows)
  {
    int levels = row.levels;
    std::string typeparams = "A: Any iso, B0: A";

    for(int i = 1; i <= levels; i++)
    {
      std::string b = "B" + std::to_string(i - 1);
      typeparams += ", B" + std::to_string(i) + ": (" + b + " | " + b + "!)";
    }

    std::string type = "B" + std::to_string(levels);
    std::string src = std::string(leaving_types) +
      "  fun f[" + typeparams + "](v: " + type + ") ? =>\n"
      "    let s" + (row.declared ? (": " + type + "!") : "") +
      " = iftype A <: C iso then v else error end\n"
      "    let a = [s]\n"
      "    let r: Array[" + ((levels == 4) ? "C tag" : (type + "!")) + "] = a";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if((levels == 4) || row.declared)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "the type of this value outside the iftype is "
        "too large to work out: the constraints that link the value's type "
        "parameter to the one in the condition are too large");
    }
  }
}


// Outside the branch, the value has one of the types in the constraint and one
// in the condition. A union of all those pairs takes too long to compile if
// there are many, so then the value needs a declared type. Each pair counts as
// two types, and the limit is 32 types. No row has more than 128 pairs, because
// another limit refuses those for any value.
TEST_F(IftypeTest, DependentTypeParamWithTooLargeASupertypeNeedsADeclaredType)
{
  // With `params`, the unions are in the constraints of `E` and `F`.
  struct { int xs; int ys; bool alias; bool params; } const rows[] =
  {
    {2, 2, false, false},
    {2, 2, true, false},
    {4, 4, false, false},
    {3, 6, false, false},
    {6, 3, false, false},
    {8, 8, false, false},
    {8, 8, true, false},
    {8, 8, false, true}
  };

  for(const auto& row : rows)
  {
    bool fits = (2 * row.xs * row.ys) <= 32;
    std::string types;
    std::string constraint;
    std::string condition;

    for(int i = 0; i < row.xs; i++)
    {
      std::string n = std::to_string(i);
      types += "interface X" + n + "\n  fun x" + n + "() => None\n";
      constraint += ((i > 0) ? " | X" : "X") + n + " val";
    }

    for(int i = 0; i < row.ys; i++)
    {
      std::string n = std::to_string(i);
      types += "interface Y" + n + "\n  fun y" + n + "() => None\n";
      condition += ((i > 0) ? " | Y" : "Y") + n + " val";
    }

    std::string xs = "(" + constraint + ")";
    std::string ys = "(" + condition + ")";
    types += "type Xs is " + xs + "\n";
    std::string typeparams = row.params ?
      ("E: " + xs + ", F: " + ys + ", A: Any val, B: (A & E)") :
      ("A: Any val, B: (A & " + (row.alias ? "Xs" : xs) + ")");

    for(bool declared : {false, true})
    {
      std::string src = types + leaving_types +
        "  fun f[" + typeparams + "](b: B) ? =>\n"
        "    let s" + (declared ? ": B" : "") + " = iftype A <: " +
        (row.params ? "F" : ys) + " then b else error end\n"
        "    let z: " + (fits && !declared ? ys : "B") + " = s";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(fits || declared)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERROR(src.c_str(), "the type of this value outside the iftype is "
          "too large to work out: it would have more than 32 types in it");
      }
    }
  }
}


#define OVER_THE_LIMIT \
  "the condition and the constraints of the type parameters have more than " \
  "128 combinations of types"

#define VALUE_OVER_THE_LIMIT \
  "the type of this value outside the iftype is too large to work out: " \
  OVER_THE_LIMIT

#define CAPTURE_OVER_THE_LIMIT \
  "is defined outside the enclosing iftype, and the type that the value has " \
  "there is too large to work out: " OVER_THE_LIMIT

// The program with the method `method`, in which each `#` is the `&` of `count`
// unions `(L0 | R0)`, `(L1 | R1)` and so on. Eight of them have 256
// combinations.
static std::string with_unions(const char* method, int count)
{
  std::string src = "actor Main\n"
    "  new create(env: Env) => None\n"
    "interface val Foo\n"
    "  fun m(x: U8) => None\n";
  std::string condition = "(";

  for(int i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    src += "trait val L" + n + "\ntrait val R" + n + "\n";
    condition += ((i > 0) ? " & (L" : "(L") + n + " | R" + n + ")";
  }

  condition += ")";
  src += "class Box[X: Any val]\n"
    "  new create(x: X) => None\n"
    "interface val Bare\n"
    "  new val create()\n"
    "  fun @g(x: U8): None\n"
    "primitive P\n"
    "  fun any(y: Any val) => None\n"
    "  fun same[X: Any val](y: X) => None\n"
    "  fun or_foo[X: Any val](y: (X | Foo)) => None\n";
  src += method;

  for(size_t at = src.find('#'); at != std::string::npos;
    at = src.find('#', at))
  {
    // This one is in a capability set.
    if(src.compare(at, 5, "#read") == 0)
      at++;
    else
      src.replace(at, 1, condition);
  }

  return src;
}


// The type of a value outside of an iftype can be too large to work out. Then
// it's an error to use the value there, unless the iftype has a declared type.
TEST_F(IftypeTest, ValueOverTheLimitNeedsADeclaredType)
{
  const char* const errors[] =
  {
    // The iftype has no declared type.
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = iftype T <: # then x else y end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    same(iftype T <: # then x else y end)",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    [iftype T <: # then x else y end]",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    _ = iftype T <: # then x else y end",

    "  fun f[T: Foo](x: T): None ? =>\n"
    "    (iftype T <: (# & Foo) then x else error end).m(1)",

    // The type of the value is `box->T`.
    "  fun h() => None\n"
    "class G[T: Any #read]\n"
    "  let v: T\n"
    "  new create(v': T) => v = v'\n"
    "  fun f(): None =>\n"
    "    let r = iftype T <: # then v else None end",

    // Each member of the receiver's union has a method to infer X for.
    "  fun f[T: Any val](x: T, y: T, u: (U1 | U2)): None =>\n"
    "    u.z(iftype T <: # then x else y end)\n"
    "class U1\n"
    "  fun z[X: Any val](y: X) => None\n"
    "class U2\n"
    "  fun z[X: Any val](y: X) => None",

    // The combinations are in the constraint of a type parameter.
    "  fun f[A: Any val, E: #](x: A): None =>\n"
    "    let r = iftype A <: (E & Foo) then x else None end",

    // Also if the call infers a type argument of a class, or if the type
    // parameter to infer is the one that the iftype narrows.
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = Box(iftype T <: # then x else y end)",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = Box.create(iftype T <: # then x else y end)",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = f(iftype T <: # then x else y end, y)",

    // The value that a partial application binds keeps its own type.
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let l = P~any(iftype T <: # then x else y end); l()",

    // Each part of a destructuring needs a type.
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    (let a, let b) = iftype T <: # then (x, x) else (y, y) end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    (let a: T, let b) = iftype T <: # then (x, x) else (y, y) end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    (_, let a: T) = iftype T <: # then (x, x) else (y, y) end",

    // A value of B gets its type outside from the condition on A too.
    "  fun f[A: Any val, B: A](x: B, y: B): None =>\n"
    "    let r = iftype A <: # then x else y end",

    // The type of `if c then x else s end` is a union with a class in it.
    "  fun f[T: Any val, S: Any ref](x: T, s: S, c: Bool): None =>\n"
    "    let r = iftype (T, S) <: (#, C1 ref) then if c then x else s end\n"
    "      else None end\n"
    "class C1"
  };

  for(const char* method : errors)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERROR(with_unions(method, 8).c_str(), VALUE_OVER_THE_LIMIT);

    // With fewer unions, it's all valid.
    TearDown();
    SetUp();
    TEST_COMPILE(with_unions(method, 2).c_str());
  }

  // The declared type of an expression around the iftype isn't the iftype's
  // own, so the limit applies.
  const char* const around[] =
  {
    "  fun f[T: Any val](x: T, y: T): T =>\n"
    "    if true then iftype T <: # then x else y end else y end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r: (T, U8) = (iftype T <: # then x else y end, 1)",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r: T = recover val iftype T <: # then x else y end end",

    // A `break` gives its value to the loop.
    "  fun f[T: Any val](x: T, y: T): T =>\n"
    "    while true do iftype T <: # then break x end; y else y end",

    // The limit is reached in the outer one of two iftypes.
    "  fun f[T: Any val, S: Any val](x: T, y: T, s: S): None =>\n"
    "    let r = while true do\n"
    "      iftype T <: # then iftype S <: Foo then break x end end; y\n"
    "    else y end"
  };

  for(const char* method : around)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_ERROR(with_unions(method, 8).c_str(), VALUE_OVER_THE_LIMIT);
  }

  const char* const valid[] =
  {
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r: T = iftype T <: # then x else y end",

    "  fun f[T: Any val](x: T): None ? =>\n"
    "    let r: (L7 | R7) = iftype T <: # then x else error end",

    "  fun f[T: Any val](x: T, y: T): T =>\n"
    "    iftype T <: # then x else y end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    any(iftype T <: # then x else y end)",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r: (T, U8) = iftype T <: # then (x, 1) else (y, 2) end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    (let a: T, let b: T) = iftype T <: # then (x, x) else (y, y) end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = Box[T](iftype T <: # then x else y end)",

    "  fun f[A: Any val, B: A](x: B, y: B): None =>\n"
    "    let r: B = iftype A <: # then x else y end",

    "  fun h() => None\n"
    "class G[T: Any #read]\n"
    "  let v: T\n"
    "  new create(v': T) => v = v'\n"
    "  fun f(): None =>\n"
    "    let r: (this->T | None) = iftype T <: # then v else None end",

    // The value has to fit the parameter of each member's method.
    "  fun f[T: Any val](x: T, u: (U1 | U2)): None ? =>\n"
    "    u.z(iftype T <: # then x else error end)\n"
    "class U1\n"
    "  fun z(y: (L7 box | R7 box)) => None\n"
    "class U2\n"
    "  fun z(y: (L6 | R6)) => None",

    // A union with a struct in it keeps its type parameters, whatever the
    // limits are.
    "  fun f[T: Any val, S](x: T, s: S, c: Bool): None =>\n"
    "    let r = iftype (T, S) <: (#, S1 ref) then if c then x else s end\n"
    "      else None end\n"
    "struct S1",

    // Nothing uses the value.
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    iftype T <: # then x else y end\n"
    "    None",

    // What the errors say to do for a value that leaves the branch in another
    // way than as the value of the iftype.
    "  fun f[T: Any val](x: T, y: T): T =>\n"
    "    var r: T = y\n"
    "    while true do iftype T <: # then r = x; break end end\n"
    "    r",

    "  fun f[T: Any val](x: T): None =>\n"
    "    let r = while true do\n"
    "      iftype T <: # then let z: (L7 | R7) = x; break z end\n"
    "    else None end"
  };

  for(const char* method : valid)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(with_unions(method, 8).c_str());
  }
}


// The value of an iftype and the value of a `break` in it need a declared type
// in different places.
TEST_F(IftypeTest, ValueOverTheLimitSaysWhereToDeclareAType)
{
  TEST_ERROR_FRAME(with_unions(
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = iftype T <: # then x else y end", 8).c_str(),
    VALUE_OVER_THE_LIMIT, "give the iftype itself a declared type");

  // The error is at the value.
  std::string src = with_unions(
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = iftype T <: # then\n"
    "      x\n"
    "    else y end", 8);
  size_t line = 3 + std::count(src.begin(), src.begin() + src.find("  fun f"),
    '\n');
  TearDown();
  SetUp();
  TEST_ERROR(src.c_str(), VALUE_OVER_THE_LIMIT);
  DO(check_error_at(0, line, 7));

  TEST_ERROR_FRAME(with_unions(
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    let r = while true do iftype T <: # then break x end; y else y end",
    8).c_str(),
    VALUE_OVER_THE_LIMIT,
    "assign the value to a variable that is declared outside the iftype");
}


// A number literal can get its type from the other values of an expression, but
// not if one of them has a type over the limit. It doesn't matter whether
// anything uses that value.
TEST_F(IftypeTest, LiteralNextToValueOverTheLimit)
{
  const char* const errors[] =
  {
    // The expected type allows more than one type for the literal.
    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    let r: Any val =\n"
    "      iftype T <: # then if c then x else 1 end else U8(2) end",

    // Nothing uses the values.
    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    if c then iftype T <: # then x else U16(0) end else 1 end\n"
    "    None",

    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    iftype T <: # then if c then x else 1 end else U16(0) end\n"
    "    None",

    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    while c do iftype T <: # then break x end; U16(0) else 1 end\n"
    "    None",

    // The type parameter itself could give the literal a type.
    "  fun f[T: (U8 | L0)](x: T, c: Bool): None =>\n"
    "    if c then iftype T <: # then x else U8(0) end else 1 end\n"
    "    None",

    // The inner `if` can't give the literal a type, so the outer one doesn't
    // either.
    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    if c then\n"
    "      if c then iftype T <: # then x else U8(0) end else 1 end\n"
    "    else\n"
    "      U16(0)\n"
    "    end\n"
    "    None"
  };

  for(const char* method : errors)
  {
    SCOPED_TRACE(method);
    TEST_ERROR_FRAME(with_unions(method, 8).c_str(), VALUE_OVER_THE_LIMIT,
      "a number literal in this expression gets its type from the other "
      "values");
    TearDown();
    SetUp();
    TEST_COMPILE(with_unions(method, 2).c_str());
  }

  // The other values give the literal no type here, but that isn't known.
  const char* const unknown[] =
  {
    "  fun f[T: Any val](x: T): None =>\n"
    "    iftype T <: # then x else 1 end\n"
    "    None",

    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    repeat return until\n"
    "      if c then break iftype T <: # then x else 1 end end\n"
    "      true\n"
    "    end"
  };

  for(const char* method : unknown)
  {
    SCOPED_TRACE(method);
    TEST_ERROR_FRAME(with_unions(method, 8).c_str(), VALUE_OVER_THE_LIMIT,
      "a number literal in this expression gets its type from the other "
      "values");
    TearDown();
    SetUp();
  }

  const char* const valid[] =
  {
    "  fun f[T: Any val](x: T): None =>\n"
    "    let r: (T | U8) = iftype T <: # then x else 1 end",

    "  fun f[T: Any val](x: T, c: Bool): None =>\n"
    "    if c then iftype T <: # then x else U16(0) end else U8(1) end\n"
    "    None",

    // The literal in `(x, 1)` has no type yet, so that value gives the other
    // literals none. The order of the branches doesn't matter.
    "  fun f[T: Any val, S: Any val](x: T): None ? =>\n"
    "    let r: (Any val, Any val) =\n"
    "      iftype S <: Foo then\n"
    "        iftype T <: # then (x, 1) elseif T <: Foo then (1, 1)\n"
    "        else error end\n"
    "      else (U8(1), U8(2)) end",

    "  fun f[T: Any val, S: Any val](x: T): None ? =>\n"
    "    let r: (Any val, Any val) =\n"
    "      iftype S <: Foo then\n"
    "        iftype T <: Foo then (1, 1) elseif T <: # then (x, 1)\n"
    "        else error end\n"
    "      else (U8(1), U8(2)) end"
  };

  for(const char* method : valid)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(with_unions(method, 8).c_str());
  }
}


// The limit isn't the problem if the value doesn't fit the declared type.
TEST_F(IftypeTest, ValueOverTheLimitThatDoesNotFitTheDeclaredType)
{
  const char* const methods[] =
  {
    "  fun f[T: Any val](x: T): None ? =>\n"
    "    let r: Foo = iftype T <: # then x else error end",

    "  fun f[T: Any val](x: T): Foo ? =>\n"
    "    iftype T <: # then x else error end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    (let a: Foo, let b) = iftype T <: # then (x, x) else (y, y) end",

    "  fun f[T: Any val](x: T, u: (U1 | U2)): None ? =>\n"
    "    u.z(iftype T <: # then x else error end)\n"
    "class U1\n"
    "  fun z(y: (L7 box | R7 box)) => None\n"
    "class U2\n"
    "  fun z(y: Foo) => None"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TEST_ERROR_FRAME(with_unions(method, 8).c_str(),
      "this value doesn't fit the declared type",
      "is a subtype of Foo val");
  }

  // Neither tuple fits. The order of the types in the union doesn't matter.
  for(const char* type : {"((Foo, T) | (T, None))", "((T, None) | (Foo, T))"})
  {
    SCOPED_TRACE(type);
    std::string method = std::string(
      "  fun f[T: Any val](x: T): None ? =>\n"
      "    let r: ") + type + " =\n"
      "      iftype T <: # then (x, x) else error end";
    TearDown();
    SetUp();
    TEST_ERROR(with_unions(method.c_str(), 8).c_str(),
      "this value doesn't fit the declared type");
  }

  // A W[T] isn't valid outside the iftype, and that counts more than the limit.
  for(const char* type : {"((Foo, T) | (T, None))", "((T, None) | (Foo, T))"})
  {
    SCOPED_TRACE(type);
    std::string method = std::string(
      "  fun f[T: Any val](x: T): None ? =>\n"
      "    let r: ") + type + " =\n"
      "      iftype T <: (# & L7) then (x, W[T]) else error end\n"
      "class val W[Z: L7]\n"
      "  new val create() => None";
    TearDown();
    SetUp();
    TEST_ERROR(with_unions(method.c_str(), 8).c_str(),
      "this value is used outside the iftype, but its type is valid only where "
      "the iftype's condition holds");
  }
}


// A value can also have too many combinations to compare it with the declared
// type. That limit is higher.
TEST_F(IftypeTest, ValueTooLargeToCompareWithTheDeclaredType)
{
  for(int count : {8, 11})
  {
    // The type has the first and the last union in it.
    std::string last = std::to_string(count - 1);
    std::string method = "  fun f[T: Any val](x: T): None ? =>\n"
      "    let r: ((L0 & L" + last + ") | (L0 & R" + last + ") | R0) =\n"
      "      iftype T <: # then x else error end";
    std::string src = with_unions(method.c_str(), count);
    SCOPED_TRACE(count);
    TearDown();
    SetUp();

    if(count == 8)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "the type of this value is too large to compare "
        "with the declared type");
    }
  }
}


// The error is about the limit of 128 combinations, not about the one of 32
// types, although only two types are left after equal ones are merged.
TEST_F(IftypeTest, DependentTypeParamOverTheLimitOfCombinations)
{
  std::string condition = "(L0 | R0)";

  for(int i = 0; i < 7; i++)
    condition += (i % 2 == 0) ? " & (R0 | L0)" : " & (L0 | R0)";

  std::string method = "  fun f[A: Any val, B: A](x: B): None =>\n"
    "    let r = iftype A <: (" + condition + ") then x else None end";
  TEST_ERROR(with_unions(method.c_str(), 1).c_str(), VALUE_OVER_THE_LIMIT);
}


// The class of a lambda, an object literal or a partial application is outside
// of the iftype, so the type of what it captures is written for the outside.
TEST_F(IftypeTest, CaptureOverTheLimitNeedsADeclaredType)
{
  struct { const char* method; size_t errors; } const rows[] =
  {
    {"  fun f[T: Any val](x: T): None =>\n"
      "    iftype T <: # then let l = {() => x; None}; l() end", 1},

    {"  fun f[T: Any val, S: Any val](x: T, s: S): None =>\n"
      "    iftype T <: # then\n"
      "      iftype S <: Foo then let l = {() => x; None}; l() end\n"
      "    end", 1},

    {"  fun f[T: Any val](x: T): None =>\n"
      "    iftype T <: # then\n"
      "      let l = object tag let q: Any val = consume x be a() => None end\n"
      "    end", 1},

    {"  fun h() => None\n"
      "class G[T: Any val]\n"
      "  let v: T\n"
      "  new create(v': T) => v = v'\n"
      "  fun f(): None =>\n"
      "    iftype T <: # then let l = {()(v) => v; None}; l() end", 1},

    {"  fun f[T: Any val](x: T, y: T): None =>\n"
      "    iftype T <: # then\n"
      "      let l = object tag let q: Any val = consume x let r: Any val = y\n"
      "        be a() => None end\n"
      "    end", 2},

    {"  fun f[T: Any val](x: T): None =>\n"
      "    iftype T <: # then let l = P~any(x); l() end", 1},

    {"  fun f[T: Any val](x: T): None =>\n"
      "    iftype T <: # then let l = P~or_foo[T](x); l() end", 1},

    {"  fun f[T: Foo](x: T): None =>\n"
      "    iftype T <: (# & Foo) then let l = x~m(1); l() end", 1}
  };

  for(const auto& row : rows)
  {
    SCOPED_TRACE(row.method);
    TearDown();
    SetUp();

    if(row.errors == 1)
    {
      TEST_ERROR(with_unions(row.method, 8).c_str(), CAPTURE_OVER_THE_LIMIT);
    } else {
      TEST_ERRORS_2(with_unions(row.method, 8).c_str(), CAPTURE_OVER_THE_LIMIT,
        CAPTURE_OVER_THE_LIMIT);
    }

    // With fewer unions, it's all valid.
    TearDown();
    SetUp();
    TEST_COMPILE(with_unions(row.method, 2).c_str());
  }

  TEST_ERROR_FRAME(with_unions(rows[0].method, 8).c_str(),
    CAPTURE_OVER_THE_LIMIT, "you can write the type of a lambda's capture");

  const char* const valid[] =
  {
    "  fun f[T: Any val](x: T): None =>\n"
    "    iftype T <: # then let l = {()(x: T = x) => x; None}; l() end",

    "  fun f[T: Any val](x: T): None =>\n"
    "    iftype T <: # then\n"
    "      let l = object let q: T = x fun a() => None end\n"
    "    end",

    "  fun f[T: Any val](x: T): None =>\n"
    "    iftype T <: # then\n"
    "      let z: (L7 | R7) = x; let l = P~any(z); l()\n"
    "    end",

    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    var r: T = y\n"
    "    iftype T <: # then r = x end\n"
    "    let l = P~or_foo[T](r); l()",

    "  fun f[T: Foo](x: T): None =>\n"
    "    iftype T <: # then let z: Foo = x; let l = z~m(1); l() end"
  };

  for(const char* method : valid)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE(with_unions(method, 8).c_str());
  }
}


// A bare function takes no receiver, but the type of `x` decides which one it
// is.
TEST_F(IftypeTest, BarePartialApplicationOverTheLimit)
{
  TEST_ERROR(with_unions(
    "  fun f[T: Bare](x: T): None =>\n"
    "    iftype T <: (# & Bare) then let l = x~g(); None end", 8).c_str(),
    "can't partially apply 'g', because the type of its receiver outside the "
    "iftype is too large to work out: " OVER_THE_LIMIT);

  TearDown();
  SetUp();
  TEST_COMPILE(with_unions(
    "  fun f[T: Bare](x: T, y: T): None =>\n"
    "    var z: T = y\n"
    "    iftype T <: (# & Bare) then z = x end\n"
    "    let l = z~g(); None", 8).c_str());
}


TEST_F(IftypeTest, ConsumedCaptureWithATypeArgumentOutsideItsConstraint)
{
  // There's one error, not another one for the missing parameter.
  TEST_ERROR(with_unions(
    "  fun f[T: Any val](x: T, y: T): None =>\n"
    "    iftype T <: L0 then\n"
    "      let w = W[T]\n"
    "      let l = object tag\n"
    "        let q: Any tag = consume w\n"
    "        let r: T = y\n"
    "        be a() => None\n"
    "      end\n"
    "    end\n"
    "class val W[Z: L0]\n"
    "  new val create() => None", 1).c_str(),
    "this value can't be captured");
}


// The error for a type argument that breaks its constraint outside of the
// iftype doesn't mention a limit. The parameter here names no type parameter
// that the iftype narrows, so the argument can't take its type.
TEST_F(IftypeTest, BoundArgumentWithATypeArgumentOutsideItsConstraint)
{
  const char* src =
    "trait val L0\n"
    "class val W[Z: L0]\n"
    "  new val create() => None\n"
    "primitive P\n"
    "  fun any(y: Any val) => None\n"
    "  fun f[T: Any val](x: T): None =>\n"
    "    iftype T <: L0 then let w = W[T]; let l = P~any(w); l() end";
  TEST_ERROR(src, "this value can't be captured");
}


TEST_F(IftypeTest, DependentTypeParamDoesNotLeaveTheBranchAsItself)
{
  // An `iftype` without an expected type gives a value of `B` the type from the
  // condition. `accepted` has ways to write the program that compile.
  struct
  {
    const char* rejected;
    const char* errors[3];
    const char* accepted[2];
  } rows[] =
  {
    // Something needs the value as a `B` later.
    {
      "  fun f[A: Any #share, B: A](b: B) =>\n"
      "    let s = iftype A <: C val then b else b end\n"
      "    let z: B = s",
      {"right side must be a subtype of left side", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B) =>\n"
        "    let s: B = iftype A <: C val then b else b end\n"
        "    let z: B = s",
        NULL
      }
    },

    {
      "  fun f[A: Any #share, B: A](b: B): (B | None) =>\n"
      "    let v = iftype A <: C val then b else None end\n"
      "    v",
      {"function body isn't the result type", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B): (B | None) =>\n"
        "    let v: (B | None) = iftype A <: C val then b else None end\n"
        "    v",

        "  fun f[A: Any #share, B: A](b: B): (B | None) =>\n"
        "    iftype A <: C val then b else None end"
      }
    },

    // A capture without a type.
    {
      "  fun f[A: Any #share, B: A](b: B) =>\n"
      "    iftype A <: C val then\n"
      "      let g = {()(b) => Tk.s[B](b)}\n"
      "    end",
      {"argument not assignable to parameter", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B) =>\n"
        "    iftype A <: C val then\n"
        "      let g = {()(x: B = b) => Tk.s[B](x)}\n"
        "    end",

        "  fun f[A: Any #share, B: A](b: B) =>\n"
        "    iftype A <: C val then\n"
        "      let g = object let q: B = b fun apply() => Tk.s[B](q) end\n"
        "    end"
      }
    },

    // A struct can't be in a union.
    {
      "  fun f[A, E: S1 ref, B: A](b: B) =>\n"
      "    let s = iftype A! <: E then b else None end",
      {"this expression's value would have the type (S1 ref | None val^), and "
        "a struct can't be a member of a union type", NULL},
      {
        "  fun f[A, E: S1 ref, B: A](b: B) =>\n"
        "    let s: (B! | None) = iftype A! <: E then b else None end",
        NULL
      }
    },

    {
      "  fun f[A, B: A](b: B) =>\n"
      "    let s = iftype A <: S1 ref then b else None end",
      {"this expression's value would have the type (S1 ref | None val^), and "
        "a struct can't be a member of a union type", NULL},
      {
        "  fun f[A, B: A](b: B) =>\n"
        "    let s: (B! | None) = iftype A <: S1 ref then b else None end",
        NULL
      }
    },

    {
      "  fun f[A: Any #share, E: Any #share, B: A!](b: B) ? =>\n"
      "    let s = iftype A <: E then b else error end\n"
      "    let z: B = s",
      {"right side must be a subtype of left side", NULL},
      {
        "  fun f[A: Any #share, E: Any #share, B: A!](b: B) ? =>\n"
        "    let s: B = iftype A <: E then b else error end\n"
        "    let z: B = s",
        NULL
      }
    },

    // The tuples have different types.
    {
      "  fun f[A: Any #share, B: A](b: B) =>\n"
      "    let r = iftype A <: C val then (b, U8(1)) else (b, U8(1)) end\n"
      "    let z: (B, U8) = r",
      {"right side must be a subtype of left side", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B) =>\n"
        "    let r: (B, U8) =\n"
        "      iftype A <: C val then (b, U8(1)) else (b, U8(1)) end\n"
        "    let z: (B, U8) = r",
        NULL
      }
    },

    // The value already has the type that these look for.
    {
      "  fun f[A: Any #share, B: A](b: B) ? =>\n"
      "    let s = iftype A <: C val then b else error end\n"
      "    let x = s as C val",
      {"Cannot cast to same type", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B) ? =>\n"
        "    let s = iftype A <: C val then b else error end\n"
        "    let x: C val = s",
        NULL
      }
    },

    {
      "  fun f[A: Any #share, B: A](b: B): U8 =>\n"
      "    match iftype A <: C val then b else None end\n"
      "    | let c: C val => 1\n"
      "    | None => 2\n"
      "    else 3\n"
      "    end",
      {"match is exhaustive, the else clause is unreachable", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B): U8 =>\n"
        "    match iftype A <: C val then b else None end\n"
        "    | let c: C val => 1\n"
        "    | None => 2\n"
        "    end",
        NULL
      }
    },

    // The type from the inner condition is only valid where the outer one
    // holds.
    {
      "  fun f[A: Any val, B: A](b: B): (B | None) =>\n"
      "    iftype A <: Foo val then\n"
      "      iftype A <: H[A] val then b else None end\n"
      "    else\n"
      "      None\n"
      "    end",
      {"this value is used outside the iftype, but its type is valid only "
        "where the iftype's condition holds", NULL},
      {
        "  fun f[A: Any val, B: A](b: B): (B | None) =>\n"
        "    iftype A <: Foo val then\n"
        "      let s: (B | None) = iftype A <: H[A] val then b else None end\n"
        "      s\n"
        "    else\n"
        "      None\n"
        "    end",
        NULL
      }
    },

    // The value of an `A!` is only an `E!`.
    {
      "  fun f[A: Any #any, E: Any #any, B: A!](b: B): E^ ? =>\n"
      "    let s = iftype A <: E then consume b else error end\n"
      "    consume s",
      {"function body isn't the result type", NULL},
      {NULL, NULL}
    },

    // The expected type only counts for an `iftype` that is the whole value.
    {
      "  fun f[A: Any #share, B: A](b: B, c: Bool): B =>\n"
      "    if c then iftype A <: C val then b else b end else b end",
      {"function body isn't the result type", NULL},
      {
        "  fun f[A: Any #share, B: A](b: B, c: Bool): B =>\n"
        "    if c then\n"
        "      let x: B = iftype A <: C val then b else b end\n"
        "      x\n"
        "    else\n"
        "      b\n"
        "    end",
        NULL
      }
    },

    {
      "  fun f[A: Any #share, B: A](b: B): B =>\n"
      "    recover iftype A <: C val then b else b end end",
      {"function body isn't the result type", NULL},
      {NULL, NULL}
    },

    {
      "  fun f[A: Any #share, B: A](b: B, c: Bool): B =>\n"
      "    while c do break iftype A <: C val then b else b end else b end",
      {"function body isn't the result type", NULL},
      {NULL, NULL}
    },

    {
      "  fun f[A: Any #share, B: A](b: B): (B, U8) =>\n"
      "    (iftype A <: C val then b else b end, 1)",
      {"function body isn't the result type", NULL},
      {NULL, NULL}
    },
  };

  for(auto& row : rows)
  {
    SCOPED_TRACE(row.rejected);
    TearDown();
    SetUp();
    DO(test_expected_errors(
      (std::string(leaving_types) + row.rejected).c_str(), "ir", row.errors));

    for(const char* accepted : row.accepted)
    {
      if(accepted == NULL)
        continue;

      SCOPED_TRACE(accepted);
      TearDown();
      SetUp();
      TEST_COMPILE((std::string(leaving_types) + accepted).c_str());
    }
  }
}


// The value keeps what the constraint, or an outer condition, says about it.
TEST_F(IftypeTest, DependentTypeParamLeavesTheBranchWithItsConstraintToo)
{
  const char* methods[] =
  {
    "  fun f[A: Foo #read, B: A](b: B) =>\n"
    "    let s = iftype A <: Bar box then b else b end\n"
    "    s.mark()",

    "  fun f[A: Any #read, B: A](b: B) =>\n"
    "    iftype A <: Foo box then\n"
    "      let s = iftype A <: Bar box then b else b end\n"
    "      s.mark()\n"
    "    end",

    "  fun f[A: Any #read, B: A](b: B) iftype A <: Foo box =>\n"
    "    let s = iftype A <: Bar box then b else b end\n"
    "    s.mark()\n"
    "  fun f[A: Any #read, B: A](b: B) => None",

    "  fun f[A: Foo #read, B: A](b: B) =>\n"
    "    iftype A <: Bar box then\n"
    "      let g = b~mark()\n"
    "      g()\n"
    "    end"
  };

  for(const char* method : methods)
  {
    SCOPED_TRACE(method);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(leaving_types) + method).c_str());
  }
}


// A value leaves with what its constraint says, and with the condition.
TEST_F(IftypeTest, TypeOutsideWithTheConstraintOfTheTypeParameter)
{
  const char* types =
    "interface Foo\n  fun foo() => None\n"
    "interface Bar\n  fun bar() => None\n"
    "interface Baz\n  fun baz() => None\n"
    "interface Cmp[X]\n  fun cmp(x: X) => None\n"
    "class K is (Foo & Bar)\n"
    "  fun foo() => None\n"
    "  fun bar() => None\n"
    "  fun cmp(x: K val) => None\n"
    "class L is Foo\n  fun foo() => None\n"
    "struct S1\n";

  const struct
  {
    const char* typeparams;
    const char* condition;
    const char* value;
    const char* outside;
  } cases[] =
  {
    {"A: Foo val", "A <: Bar val", "a", "(Foo val & Bar val)"},
    {"A: Foo #read", "A <: Bar box", "a", "(Foo box & Bar box)"},
    {"A: Foo iso", "A! <: Bar tag", "a", "(Foo tag & Bar tag)"},
    {"A: (K val | L val)", "A <: Bar val", "a", "K val"},
    {"A: (K val | L val)", "A <: Foo val", "a", "(K val | L val)"},

    // Each type in the constraint only counts with its own capability.
    {"A: (Foo ref | Baz val)", "A <: Bar val", "a", "(Baz val & Bar val)"},
    {"A: (Foo ref | Baz val)", "A <: Bar ref", "a", "(Foo ref & Bar ref)"},
    {"A: (Foo ref | Bar val)", "A <: Foo val", "a", "(Foo val & Bar val)"},
    {"A: (Bar val | Foo ref)", "A <: Foo val", "a", "(Foo val & Bar val)"},

    // A class that fits the constraint is the whole type. An `&` of it and a
    // type that names A isn't valid here.
    {"A: Cmp[A] val", "A <: K val", "a", "K val"},
    {"A: (Cmp[A] val | None)", "A <: K val", "a", "K val"},
    {"A: (K val | L val)", "A <: Cmp[A] val", "a", "K val"},

    // A type parameter that fits the constraint stays.
    {"T: (K val | L val), A: T", "A <: (T | None)", "a", "T"},
    {"T: Any val, A: Foo val", "A <: T", "a", "Foo val"},
    {"T, A: T", "A <: Bar val", "a", "Bar val"},

    // The condition is only a capability set.
    {"A: Foo #read", "A <: #share", "a", "Foo val"},
    {"A: Any #any", "A <: #read", "a", "Any box"},
    {"A: (K ref | L val)", "A <: #share", "a", "L val"},
    {"A: Cmp[A] #read", "A <: #share", "a", "Cmp[A] val"},
    {"A", "A <: #share", "a", "A!"},

    // The `!` or `^` in the condition isn't one on the types in the constraint.
    {"A: (K iso | L val)", "A! <: #any", "consume a", "(K iso | L val)"},
    {"A: (K iso | L val)", "A! <: #send", "a", "(K tag | L val)"},
    {"A: (K trn | L val)", "A^ <: #any", "consume a", "L val"},

    // One in a constraint counts, also in that of another type parameter.
    {"U: (K iso | L val), T: U!, A: T", "A <: Any #share", "a",
      "(K tag | L val)"},

    // No type is in both, so the value stays what it is.
    {"A: K val", "A <: L val", "a", "A"},
    {"A: Any ref", "A <: S1 ref", "a", "A"},

    // A tuple isn't a Foo.
    {"A: Foo val", "A <: (Bar val | (U8, U8))", "a", "(Foo val & Bar val)"}
  };

  for(const auto& c : cases)
  {
    // The element type of an array is invariant, so only the exact type fits.
    std::string src = std::string(types) +
      "primitive F\n"
      "  fun f[" + c.typeparams + "](a: A) ? =>\n"
      "    let r = [iftype " + c.condition + " then " + c.value +
      " else error end]\n"
      "    let s: Array[" + c.outside + "] = r\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// With a `!` in the condition, each type in the constraint is still possible.
// Without the K, this program would use a K as an L.
TEST_F(IftypeTest, ConditionWithAnAliasLosesNoTypeOfTheConstraint)
{
  for(const char* params : {"A: (K iso | L val)", "U: (K iso | L val), A: U"})
  {
    std::string src = std::string("class K\n"
      "class L\n"
      "primitive F\n"
      "  fun f[") + params + "](a: A): (L val | None) =>\n"
      "    let r = iftype A! <: #any then consume a else None end\n"
      "    consume r\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "function body isn't the result type");
  }
}


// There is a limit of 128 on the combinations of two unions. A class counts
// once, with whatever it's combined.
TEST_F(IftypeTest, LargeUnionInTheConstraintAndTheCondition)
{
  const struct
  {
    // Whether the types in the constraint are classes that fit each interface in
    // the condition. Then a class takes the place of each pair.
    bool classes;
    int constraint;
    int condition;
    bool fits;
  } cases[] =
  {
    {true, 12, 11, true},
    {true, 65, 2, true},
    {false, 12, 10, true},
    {false, 12, 11, false},
    {false, 140, 1, true}
  };

  for(const auto& c : cases)
  {
    std::string types;
    std::string constraint;
    std::string condition;

    for(int i = 0; i < c.constraint; i++)
    {
      std::string n = std::to_string(i);
      types += std::string(c.classes ? "class" : "interface") + " P" + n +
        "\n  fun p" + n + "() => None\n";

      for(int j = 0; c.classes && (j < c.condition); j++)
        types += "  fun q" + std::to_string(j) + "() => None\n";

      constraint += ((i > 0) ? " | P" : "P") + n + " val";
    }

    for(int i = 0; i < c.condition; i++)
    {
      std::string n = std::to_string(i);
      types += "interface Q" + n + "\n  fun q" + n + "() => None\n";
      condition += ((i > 0) ? " | Q" : "Q") + n + " val";
    }

    std::string src = types +
      "primitive F\n"
      "  fun f[A: (" + constraint + ")](a: A) =>\n"
      "    let r = iftype A <: (" + condition + ") then a else None end\n"
      "    let s: Any val = r\n";
    SCOPED_TRACE(c.classes);
    SCOPED_TRACE(c.constraint);
    SCOPED_TRACE(c.condition);
    TearDown();
    SetUp();

    if(c.fits)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {"the type of this value outside the iftype is too "
        "large to work out", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


TEST_F(IftypeTest, DependentTypeParamKeepsItsConstraint)
{
  const char* outside = "type argument is outside its constraint";

  const char* methods[][2] =
  {
    // The condition doesn't hold in the `else`, or after the `iftype`.
    {"  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
     "    iftype A <: C box then None else T.t[A, B](b) end", outside},
    {"  fun f[A: Any #any, B: Bag[A] ref](b: B) =>\n"
     "    iftype A <: C box then None end\n"
     "    T.t[A, B](b)", outside},

    // The constraint of `B` names another type parameter.
    {"  fun f[A: Any #any, E: Any #any, B: Bag[E] ref](b: B) =>\n"
     "    iftype A <: C box then T.t[A, B](b) end", outside},

    // The condition is on `B`. It says nothing about `A`.
    {"  fun f[A: Any #any, B: Bag[A] #any](b: B) =>\n"
     "    iftype B <: Bag[A] ref then T.t[A, B](b) end", outside},

    // A `B` is an `A`, and only an `A` is known to be a C.
    {"  fun f[A: Any #any, B: A](a: A, b: B) =>\n"
     "    iftype A <: C box then let v: B = a end",
     "right side must be a subtype of left side"}
  };

  for(const auto& method : methods)
  {
    SCOPED_TRACE(method[0]);
    TearDown();
    SetUp();
    TEST_ERROR(
      with_dependent_types((std::string("primitive P\n") + method[0]).c_str())
      .c_str(), method[1]);
  }
}


TEST_F(IftypeTest, DependentTypeParamInTheConditionOfWhatItDependsOn)
{
  // The right side of the condition leads back to the subject. It doesn't make
  // `B` a part of its own constraint. A `B` is an `A`, and with most of the
  // conditions an `A` is a `B`.
  const char* rows[][2] =
  {
    {"A <: B", "let v: A = b; let w: B = a"},
    {"A <: (B & C val)", "let v: A = b; let w: B = a"},
    {"A <: (B | None)", "let v: A = b"},
    {"A <: Same[B]", "let v: A = b; let w: B = a"},
    {"A <: E", "let v: A = b; let w: B = a"},
    {"A! <: B", "let v: A = b; let w: B = a"},
    {"A^ <: B", "let v: A = b; let w: B = a"}
  };

  for(const auto& row : rows)
  {
    std::string condition = row[0];
    std::string body = row[1];
    SCOPED_TRACE(condition);

    std::string in_iftype = std::string(
      "type Same[X] is X\n"
      "primitive P\n"
      "  fun f[A: Any val, B: A, E: B](a: A, b: B) =>\n"
      "    iftype ") + condition + " then " + body + " end";
    std::string in_guard = std::string(
      "type Same[X] is X\n"
      "class P[A: Any val, B: A, E: B]\n"
      "  fun f(a: A, b: B) iftype ") + condition + " => " + body + "\n"
      "  fun f(a: A, b: B) => None";
    std::string in_method_guard = std::string(
      "type Same[X] is X\n"
      "primitive P\n"
      "  fun f[A: Any val, B: A, E: B](a: A, b: B) iftype ") + condition +
      " => " + body + "\n"
      "  fun f[A: Any val, B: A, E: B](a: A, b: B) => None";

    // Only `B` and `E` are the method's own.
    std::string in_mixed_guard = std::string(
      "type Same[X] is X\n"
      "class P[A: Any val]\n"
      "  fun f[B: A, E: B](a: A, b: B) iftype ") + condition +
      " => " + body + "\n"
      "  fun f[B: A, E: B](a: A, b: B) => None";

    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_iftype.c_str()).c_str());
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_guard.c_str()).c_str());
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_method_guard.c_str()).c_str());
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_mixed_guard.c_str()).c_str());
  }

  TearDown();
  SetUp();
  TEST_COMPILE(with_dependent_types(
    "type Same[X] is X\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: A](b: B) =>\n"
    "    iftype A <: (Same[B] & C val) then let v: C val = b end").c_str());

  // `B` is an `A`, and the condition makes an `A` a `B`.
  TearDown();
  SetUp();
  TEST_COMPILE(with_dependent_types(
    "primitive P\n"
    "  fun f[A: Any val, B: A](a: A, b: B) =>\n"
    "    iftype A <: B then\n"
    "      let v: B = a\n"
    "      let w: A = b\n"
    "    end").c_str());
}


TEST_F(IftypeTest, DependentTypeParamHasTheCapabilityOfItsNarrowedConstraint)
{
  // `Y` has the capability of `X`, aliased. When that is the same capability, a
  // `Y` is an `X`.
  const char* caps[][2] =
  {
    {"val", "ok"}, {"box", "ok"}, {"ref", "ok"}, {"tag", "ok"},
    {"#read", "ok"}, {"#share", "ok"}, {"#alias", "ok"},
    {"iso", NULL}, {"trn", NULL}, {"#send", NULL}, {"#any", NULL}
  };

  for(const auto& cap : caps)
  {
    std::string programs[] =
    {
      std::string("  fun f[X: C1 #any, Y: X!](y: Y): (X | None) =>\n"
        "    iftype X <: C1 ") + cap[0] + " then y else None end",
      std::string("  fun f[X: C1 #any, Y: X, Z: Y!](z: Z): (X | None) =>\n"
        "    iftype Y <: C1 ") + cap[0] + " then z else None end"
    };

    for(const auto& program : programs)
    {
      SCOPED_TRACE(program);
      TearDown();
      SetUp();
      std::string src =
        with_dependent_types(("primitive P\n" + program).c_str());

      if(cap[1] != NULL)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERROR(src.c_str(), "function body isn't the result type");
    }
  }
}


TEST_F(IftypeTest, DependentTypeParamHasTheMethodsOfItsNarrowedConstraint)
{
  // Where every A is a `K ref`, so is every B. `run` isn't partial there.
  const char* constraints[] = {"A", "A!", "(A | K ref)"};
  const char* bodies[] =
  {
    "(b: B): U8 => iftype A <: K ref then b.extra() else 0 end",
    "(b: B): (K | None) => iftype A <: K ref then b else None end",
    "(b: B) => iftype A <: K ref then b.run() end"
  };

  for(const auto& constraint : constraints)
  {
    for(const auto& body : bodies)
    {
      std::string src = std::string(
        "interface Runner\n"
        "  fun run() ?\n"
        "class K\n"
        "  fun run() => None\n"
        "  fun extra(): U8 => 1\n"
        "actor Main\n"
        "  new create(env: Env) => None\n"
        "primitive P\n"
        "  fun f[A: Runner ref, B: ") + constraint + "]" + body;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(IftypeTest, DependentTypeParamIsCheckedLikeItsConstraint)
{
  // A `B: A` has the narrowed constraint in the branch, as an `A` does, and so
  // does an A from a `B: {(): A}`. Code that's an error with an `A` is also an
  // error with a `B`.
  const char* methods[][2] =
  {
    {"  fun f[A: (U8 | U16), B: A](b: B) =>\n"
     "    iftype A <: U8 then\n"
     "      match b | let x: U16 => None end\n"
     "    end", "this pattern can never match"},
    {"  fun f[A: (U8 | U16)](b: A) =>\n"
     "    iftype A <: U8 then\n"
     "      match b | let x: U16 => None end\n"
     "    end", "this pattern can never match"},

    {"  fun f[A: Any val, B: {(): A} val](b: B): A =>\n"
     "    let v = iftype A <: C val then b() else b() end\n"
     "    v", "function body isn't the result type"},
    {"  fun f[A: Any val](b: {(): A} val): A =>\n"
     "    let v = iftype A <: C val then b() else b() end\n"
     "    v", "function body isn't the result type"},

    {"  fun f[A: M val, B: A](b: B) => iftype A <: N val then b.m(3) end",
     "Multiple possible types for literal"},
    {"  fun f[A: M val](b: A) => iftype A <: N val then b.m(3) end",
     "Multiple possible types for literal"}
  };

  for(const auto& method : methods)
  {
    SCOPED_TRACE(method[0]);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait M\n"
      "  fun m(x: U8) => None\n"
      "trait N\n"
      "  fun m(x: U16) => None\n"
      "primitive P\n") + method[0];
    TEST_ERROR(with_dependent_types(src.c_str()).c_str(), method[1]);
  }

  // A declared type keeps the value an `A`.
  TearDown();
  SetUp();
  TEST_COMPILE(with_dependent_types(
    "primitive P\n"
    "  fun f[A: Any val, B: {(): A} val](b: B): A =>\n"
    "    let v: A = iftype A <: C val then b() else b() end\n"
    "    v").c_str());
}


TEST_F(IftypeTest, DependentTypeParamInNestedConditions)
{
  // The outer condition leads from `B` to `E`, and `E` depends on `B`. The
  // inner condition narrows both again.
  const char* cases[][3] =
  {
    {"A: Any #any, B: A, E: B", "B <: (E & C val)", "let v: C val = b"},
    {"A: Any #any, B: A, E: B", "B <: (E | None)", "let v: A = b"},
    {"A: Any #any, B: A, E: B", "B! <: (E & C val)", "let v: C val = b"},
    {"A: Any #any, B: Bag[A] ref, E: B", "B <: (E & Any ref)",
     "let v: Bag[A] ref = b"},
    {"A: Any #any, E: B, B: E", "B <: (Bag[B] ref | A)", "None"},
    {"A: C #any, E: A, B: E", "E <: C val", "iftype A <: B then None end"}
  };

  for(const auto& c : cases)
  {
    std::string method = std::string(" =>\n    iftype A <: C val then ") +
      c[2] + " end";
    std::string in_iftype = std::string("primitive P\n  fun f[") + c[0] +
      "](b: B) => iftype " + c[1] + " then\n    iftype A <: C val then " +
      c[2] + " end end";
    std::string in_guard = std::string("class P[") + c[0] +
      "]\n  fun f(b: B) iftype " + c[1] + method +
      "\n  fun f(b: B) => None";
    std::string in_method_guard = std::string("primitive P\n  fun f[") + c[0] +
      "](b: B) iftype " + c[1] + method + "\n  fun f[" + c[0] +
      "](b: B) => None";

    SCOPED_TRACE(in_iftype);
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_iftype.c_str()).c_str());
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_guard.c_str()).c_str());
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_method_guard.c_str()).c_str());
  }
}


// A method of P with the unguarded method and one with `guard`.
static std::string or_guard_program(const std::string& params,
  const std::string& signature, const std::string& guard,
  const std::string& body, bool on_method = true)
{
  std::string list = "[" + params + "]";
  std::string head = "  fun f" + (on_method ? list : "") + signature;
  return std::string(
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "class Bag[X]\n"
    "type BagOf[X] is Bag[X]\n"
    "type Id[X] is X\n"
    "type And[X, Y] is (X & Y)\n"
    "interface Fn[X, R]\n"
    "  fun apply(x: X): R\n"
    "class Two[X, Y]\n"
    "class OneOf[X: (Bag[C1] ref | Bag[C2] ref)]\n"
    "primitive P") + (on_method ? "" : list) + "\n" +
    head + " => None\n" +
    head + " iftype " + guard + " =>\n    " + body + "\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
}


TEST_F(IftypeTest, OrGuardNarrowsToEachClause)
{
  // The type argument meets one of the clauses. So a Bag[A] is a Bag[C1] or a
  // Bag[C2].
  const char* guard = "A <: C1 ref or A <: C2 ref";
  const char* rows[][3] =
  {
    {"A", "(b: Bag[A])", "let x: (Bag[C1] | Bag[C2]) = b"},
    {"A", "(b: Bag[A])", "let x: (Bag[C2] | Bag[C1] | None) = b"},
    {"A", "(b: Bag[A] box)", "let x: (Bag[C1] box | Bag[C2] box) = b"},
    {"A", "(b: Bag[Bag[A]])", "let x: (Bag[Bag[C1]] | Bag[Bag[C2]]) = b"},
    {"A", "(b: Bag[A])", "let x: ((Bag[C1], U8) | (Bag[C2], U8)) = (b, 1)"},
    {"A", "(b: Two[A, A])", "let x: (Two[C1, C1] | Two[C2, C2]) = b"},
    {"A", "(b: Fn[A, A])", "let x: (Fn[C1, C1] | Fn[C2, C2]) = b"},
    {"A", "(b: Bag[A])", "let x: (OneOf[Bag[A]] | None) = None"},

    // Through an alias.
    {"A", "(b: BagOf[A])", "let x: (Bag[C1] | Bag[C2]) = b"},
    {"A", "(b: Bag[BagOf[A]])", "let x: (Bag[Bag[C1]] | Bag[Bag[C2]]) = b"},

    // Only the supertype names `A`.
    {"A", "(b: Fn[(Bag[C1] | Bag[C2]), None])", "let x: Fn[Bag[A], None] = b"},

    // `B` depends on `A`.
    {"A, B: Bag[A] ref", "(b: B)", "let x: (Bag[C1] | Bag[C2]) = b"},

    // Two type parameters.
    {"A, B", "(b: Two[A, B])",
      "let x: (Two[C1, B] | Two[C2, B]) = b"},

    // In a branch that narrows `A` again.
    {"A", "(b: Bag[A])",
      "iftype A <: Any #alias then let x: (Bag[C1] | Bag[C2]) = b end"},
  };

  for(const auto& row : rows)
  {
    for(bool on_method : {true, false})
    {
      std::string src = or_guard_program(row[0], row[1], guard, row[2],
        on_method);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }

  // Capabilities, and more clauses.
  const char* guards[][2] =
  {
    {"A <: C1 ref or A <: C1 val", "(Bag[C1] | Bag[C1 val])"},
    {"A <: C1 ref or A <: C1 box", "(Bag[C1] | Bag[C1 box])"},
    {"A <: C1 val or A <: C1 box", "(Bag[C1 val] | Bag[C1 box])"},
    {"A <: C1 iso or A <: C1 tag", "(Bag[C1 iso] | Bag[C1 tag])"},
    {"A <: C1 ref or A <: C1 box or A <: C1 tag",
      "(Bag[C1] | Bag[C1 box] | Bag[C1 tag])"},
    {"A <: C1 ref or A <: C2 ref or A <: C3 ref",
      "(Bag[C1] | Bag[C2] | Bag[C3])"},
    {"A <: C1 ref or A <: Bag[C2] ref", "(Bag[C1] | Bag[Bag[C2]])"}
  };

  for(const auto& g : guards)
  {
    std::string src = or_guard_program("A", "(b: Bag[A])", g[0],
      std::string("let x: ") + g[1] + " = b");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // The constraint has a class and a capability set. For each two capabilities
  // in the set, one clause has the first and the other has the second.
  const std::vector<std::string> any = {"iso", "trn", "ref", "val", "box",
    "tag"};
  const std::vector<std::string> read = {"ref", "val", "box"};

  for(const auto& set : {std::make_pair("#any", any),
    std::make_pair("#read", read)})
  {
    for(const auto& first : set.second)
    {
      for(const auto& second : set.second)
      {
        if(first == second)
          continue;

        std::string src = or_guard_program(std::string("A: C1 ") + set.first,
          "(b: Bag[A])", "A <: C1 " + first + " or A <: C1 " + second,
          "let x: (Bag[C1 " + first + "] | Bag[C1 " + second + "]) = b");
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}


TEST_F(IftypeTest, OrGuardWithAClauseOnADependentTypeParam)
{
  // Where `A <: B` holds, A and B are the same type. With `B: A!` that's so
  // because each capability that B can have is the same with a `!`.
  const char* rows[][2] =
  {
    {"A: Any #any, B: A", "A <: B or A <: C1 ref"},
    {"A: Any #any, B: A!", "A <: B or A <: C1 ref"},
    {"A: Any #any, B: A!", "A <: C1 ref or A <: B"}
  };

  for(const auto& row : rows)
  {
    std::string src = or_guard_program(row[0], "(b: Bag[A])", row[1],
      "let x: (Bag[B] | Bag[C1]) = b");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, LiteralKeepsTheBoundsThatDontLeadBackToTheirTypeParam)
{
  // The class of the literal can't have A <: B. It has the other bounds.
  const char* guards[] =
  {
    "A <: Show and A <: B",
    "A <: B and A <: Show",
    "A <: (B & Show)",
    "A <: Both[B]"
  };

  const char* rows[][2] =
  {
    {"A: Any val, B: A", "{()(a): U8 => a.show()}"},
    {"A: Any val, B: A", "{()(b): U8 => b.show()}"},
    {"A: Any val, B: A", "{(q: A, r: B): U8 => q.show() + r.show()}"},
    {"A: Any val, B: A", "object let q: B = b fun g(): U8 => q.show() end"},

    // The declared constraint too.
    {"A: Named, B: A", "{()(a): U8 => a.show() + a.name()}"},
    {"A: (Named & Any val), B: A", "{()(b): U8 => b.show() + b.name()}"},

    // A has no declared constraint.
    {"A, B: A", "{(q: A) => q.show()}"},

    // The declared constraint makes A constructable.
    {"A: (Named & Mk), B: A", "{() => A.create().show()}"}
  };

  for(const auto& guard : guards)
  {
    for(const auto& row : rows)
    {
      for(bool on_method : {true, false})
      {
        std::string list = std::string("[") + row[0] + "]";
        std::string method = "  fun f" + (on_method ? list : "") +
          "(a: A, b: B)";
        std::string src =
          "interface val Show\n"
          "  fun show(): U8\n"
          "interface val Named\n"
          "  fun name(): U8\n"
          "trait val Mk\n"
          "  new val create()\n"
          "type Both[T] is (T & Show)\n"
          "class C" + (on_method ? "" : list) + "\n" +
          method + " iftype " + guard + " => " + row[1] + "\n" +
          method + " => None\n"
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }

  // A capability.
  TEST_COMPILE(
    "class C\n"
    "primitive P\n"
    "  fun f[A: C #any, B: A](a: A): Any iftype A <: C val and A <: B =>\n"
    "    {()(a): C val => a}\n"
    "  fun f[A: C #any, B: A](a: A): Any => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");
}


TEST_F(IftypeTest, LiteralCantConstructATypeParamThatAGuardMakesConstructable)
{
  // In a literal, as in the method, only the declared constraint makes a type
  // parameter constructable. The type argument can be the trait.
  for(const char* guard :
    {"A <: Mk", "A <: Mk and A <: B", "A <: B and A <: Mk"})
  {
    for(bool on_method : {true, false})
    {
      std::string list = "[A: Any val, B: A]";
      std::string method = "  fun f" + (on_method ? list : "") + "()";
      std::string src =
        "trait val Mk\n"
        "  new val create()\n"
        "class C" + (on_method ? "" : list) + "\n" +
        method + " iftype " + guard + " => {() => A.create() }\n" +
        method + " => None\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "can't call a constructor on type parameter A, "
        "because its constraint isn't constructable");
    }
  }
}


TEST_F(IftypeTest, LiteralInAMethodWhoseGuardBoundsTypeParamsByEachOther)
{
  // The class of the literal has A and B too. Their constraints can't lead to
  // each other there.
  const char* params[] =
  {
    "A: Any val, B: A",
    "A, B: A",
    "B: A, A: Any val",
    "A: Any #any, B: A!",
    "A: Any val, B: Any val"
  };

  const char* literals[] =
  {
    "{() => None}",
    "{(q: B): B => consume q}",
    "object fun g(q: B): B => consume q end",
    "b~get()"
  };

  for(const auto& p : params)
  {
    for(const auto& literal : literals)
    {
      for(bool on_method : {true, false})
      {
        std::string list = std::string("[") + p + "]";
        std::string method =
          "  fun f" + (on_method ? list : "") + "(b: Bag[B])";
        std::string src =
          "class Bag[X]\n"
          "  fun get(): None => None\n"
          "class C" + (on_method ? "" : list) + "\n" +
          method + " iftype A <: B => " + literal + "\n" +
          method + " => None\n"
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}


TEST_F(IftypeTest, OrGuardWithAClauseAtTheEndOfAChainOfTypeParams)
{
  // Where `A <: E` holds, all of the type parameters are the same type.
  const std::string params = "A: Any val, B: A, D: B, E: D";

  struct { const char* guard; const char* body; bool ok; } rows[] =
  {
    {"A <: E or A <: C1 val", "let x: (Bag[E] | Bag[C1 val]) = a", true},
    {"A <: C1 val or A <: E", "let x: (Bag[E] | Bag[C1 val]) = a", true},
    {"A <: E or A <: C1 val", "let x: (Bag[A] | Bag[C1 val]) = e", true},
    {"A <: E or A <: C1 val", "let x: Bag[C1 val] = a", false},
    {"A <: D or A <: C1 val", "let x: (Bag[E] | Bag[C1 val]) = a", false}
  };

  for(const auto& row : rows)
  {
    std::string src = or_guard_program(params, "(a: Bag[A], e: Bag[E])",
      row.guard, row.body);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
    }
  }
}

TEST_F(IftypeTest, OrGuardWithAModifiedSubjectNarrowsToEachClause)
{
  const char* rows[][2] =
  {
    {"A! <: C1 val or A! <: C2 val", "(Bag[C1 val] | Bag[C2 val])"},
    {"A! <: C1 ref or A <: C2 ref", "(Bag[C1] | Bag[C2])"}
  };

  for(const auto& row : rows)
  {
    std::string src = or_guard_program("A: Any #any", "(b: Bag[A])", row[0],
      std::string("let x: ") + row[1] + " = b");
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // The right side is another type parameter.
  std::string src = or_guard_program("A: Any #any, B: Any #any", "(a: A)",
    "A^ <: B or A <: C2 ref", "let x: (B | C2) = consume a");
  TearDown();
  SetUp();
  TEST_COMPILE(src.c_str());
}


TEST_F(IftypeTest, OrGuardOnTypeParamsThatLeadToEachOther)
{
  // The bounds that the iftypes give A and B lead back to the guard, so a check
  // that starts again for each clause would never end. No A is a C1 and a Bag,
  // so no clause can hold, and there is no value.
  std::string src = or_guard_program("A: Any #any, B: A", "(b: Bag[A])",
    "A <: C1 ref or A <: C2 ref",
    "iftype A <: B then iftype A <: Bag[B] ref then "
      "let x: (Bag[C1] | Bag[C2]) = b end end");

  TEST_COMPILE(src.c_str());
}


TEST_F(IftypeTest, OrGuardKeepsWhatAnIftypeAddsToEachClause)
{
  const char* rows[][2] =
  {
    {"A <: C1 #read or A <: C2 #read",
      "iftype A <: Any val then let x: (Bag[C1 val] | Bag[C2 val]) = b end"},
    {"A <: C1 #read or A <: C2 #read",
      "iftype A <: C1 #any then iftype A <: Any val then "
        "let x: Bag[C1 val] = b end end"},

    // The iftype narrows A, and the type names only B.
    {"A <: C1 #read or A <: C2 #read",
      "iftype A <: Any val then let x: (Bag[C1 val] | Bag[C2 val]) = c end"},

    // The iftype narrows another type parameter, by A.
    {"A <: C1 ref or A <: C2 ref",
      "iftype D <: Bag[A] ref then let x: (Bag[C1] | Bag[C2]) = d end"},
    {"A <: C1 ref or A <: C2 ref",
      "iftype D <: A then let x: (Bag[C1] | Bag[C2]) = Bag[D] end"},

    // Each clause has a class with another capability.
    {"A <: C1 ref or A <: C1 box",
      "iftype A <: Any #read then let x: (Bag[C1] | Bag[C1 box]) = b end"},

    // A C1 val is a subtype of a C1 box, but it doesn't meet the condition.
    {"A <: C1 #read or A <: C2 #read",
      "iftype A <: Any box then let x: (Bag[C1 box] | Bag[C2 box]) = b end"},

    // The iftype has a `!`, or more than one condition.
    {"A <: C1 #read or A <: C2 #read",
      "iftype A! <: Any val then let x: (Bag[C1 val] | Bag[C2 val]) = b end"},
    {"A <: C1 #read or A <: C2 #read",
      "iftype (A, D) <: (Any val, Any val) then "
        "let x: (Bag[C1 val] | Bag[C2 val]) = b end"},

    // No type argument meets the last clause in the iftype.
    {"A <: C1 ref or A <: C2 ref or A <: C3 ref",
      "iftype A <: (C1 ref | C2 ref) then "
        "let x: (Bag[C1] | Bag[C2]) = b end"},
    {"A <: C1 ref or A <: C2 ref",
      "iftype A <: C1 ref then None else "
        "let x: (Bag[C1] | Bag[C2]) = b end"},

    // No type argument meets the first one.
    {"A <: C1 ref or A <: C2 ref or A <: C3 ref",
      "iftype A <: (C2 ref | C3 ref) then "
        "let x: (Bag[C2] | Bag[C3]) = b end"}
  };

  for(const auto& row : rows)
  {
    std::string src = or_guard_program("A, B: Bag[A] ref, D",
      "(b: Bag[A], c: B, d: D)", row[0], row[1]);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(IftypeTest, OrGuardClauseThatTheConstraintRulesOut)
{
  // A clause that no type argument within the constraint meets doesn't count.
  struct { const char* params; const char* guard; const char* body; bool ok; }
  rows[] =
  {
    {"A: Any val", "A <: C1 ref or A <: C2 val", "let x: Bag[C2 val] = b",
      true},
    {"A: Any val", "A <: C2 val or A <: C1 ref", "let x: Bag[C2 val] = b",
      true},
    {"A: (C1 val | C2 val)", "A <: C3 val or A <: C1 val",
      "let x: Bag[C1 val] = b", true},
    {"A: Any val", "A <: C1 ref or A <: C2 val or A <: C3 val",
      "let x: (Bag[C2 val] | Bag[C3 val]) = b", true},
    {"A: Any val", "A <: C1 ref or A <: C2 val",
      "match \\exhaustive\\ b | let x: Bag[C2 val] => None end", true},

    // A condition on the type parameter that is A's constraint.
    {"B: Any #any, A: B", "A <: C1 ref or A <: C2 val",
      "iftype B <: C2 val then let x: Bag[C2 val] = b end", true},

    // The constraint allows both.
    {"A: Any #any", "A <: C1 ref or A <: C2 val", "let x: Bag[C2 val] = b",
      false},
    {"A: (C1 val | C2 val)", "A <: C2 val or A <: C1 val",
      "let x: Bag[C1 val] = b", false},

    // No clause is left, so there is no value.
    {"A: (C1 val | C2 val)", "A <: C3 val or A <: C1 ref",
      "let x: Bag[C1 val] = b", true},
    {"A: Any val", "A <: C1 val or A <: C2 val",
      "iftype A <: C3 val then let x: Bag[C1 val] = b end", true},

    // With an A that's a C1 iso, A! is a C1 tag.
    {"A: Any #send", "A! <: C1 tag or A <: C2 val", "let x: Bag[C2 val] = b",
      false}
  };

  for(const auto& row : rows)
  {
    for(bool on_method : {true, false})
    {
      std::string src = or_guard_program(row.params, "(b: Bag[A])", row.guard,
        row.body, on_method);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(row.ok)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
      }
    }
  }

  // The condition of the iftype is about D. The constraint of A rules out the
  // first clause.
  std::string iftype_on_d = or_guard_program("A: Any val, D", "(d: D)",
    "A <: C1 ref or A <: C2 val",
    "iftype D <: Bag[A] ref then let x: Bag[C2 val] = d end");
  TearDown();
  SetUp();
  TEST_COMPILE(iftype_on_d.c_str());

  // The first clause counts if the set in the constraint has its capability.
  const std::vector<std::pair<std::string, std::vector<std::string>>> sets =
  {
    {"#any", {"iso", "trn", "ref", "val", "box", "tag"}},
    {"#read", {"ref", "val", "box"}},
    {"#send", {"iso", "val", "tag"}},
    {"#share", {"val", "tag"}},
    {"#alias", {"ref", "val", "box", "tag"}}
  };

  for(const auto& set : sets)
  {
    for(const auto& first : sets[0].second)
    {
      bool in_set = std::find(set.second.begin(), set.second.end(), first) !=
        set.second.end();

      for(const auto& second : set.second)
      {
        // With a set other than #any, `A <: C2 tag` alone doesn't make a
        // Bag[A] a Bag[C2 tag] either.
        if((second == "tag") && (set.first != "#any"))
          continue;

        std::string src = or_guard_program("A: Any " + set.first,
          "(b: Bag[A])", "A <: C1 " + first + " or A <: C2 " + second,
          "let x: Bag[C2 " + second + "] = b");
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(in_set)
        {
          TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
        } else {
          TEST_COMPILE(src.c_str());
        }
      }
    }
  }
}

TEST_F(IftypeTest, OrGuardOnTypeParamsThatLeadToEachOtherThroughAnAlias)
{
  // Id[B] is B, so it also closes the loop between A and B. If the bounds have
  // that loop, a check of them never ends.
  const char* rows[][4] =
  {
    // The type parameters bound each other through the constraint of B.
    {"A: Any val, B: A", "B <: C1 val or B <: C2 val", "Id[B]", NULL},
    {"A: Any val, B: A", "B <: C1 val or B <: C2 val", "Id[Id[B]]", NULL},
    {"A: Any val, B: A", "B <: C1 val or B <: C2 val", "(Id[B] & Any val)",
      NULL},
    {"A: Any val, B: A", "B <: C1 val or B <: C2 val", "And[B, Any val]",
      NULL},
    {"A: Any val, B: A, D: Id[B]", "B <: C1 val or B <: C2 val", "Id[D]",
      NULL},

    // The type parameters bound each other through the guard.
    {"A: Any val, B: Any val", "B <: A or B <: C1 val", "Id[B]",
      "(Bag[A] | Bag[C1 val])"},
    {"A: Any val, B: Any val", "B <: Id[A] or B <: C1 val", "Id[B]",
      "(Bag[A] | Bag[C1 val])"}
  };

  for(const auto& row : rows)
  {
    for(bool on_method : {true, false})
    {
      std::string condition = std::string("iftype A <: ") + row[2];

      {
        std::string src = or_guard_program(row[0], "(b: B)", row[1],
          condition + " then let x: String = b end", on_method);
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
      }

      if(row[3] == NULL)
        continue;

      std::string src = or_guard_program(row[0], "(b: Bag[B])", row[1],
        condition + " then let x: " + row[3] + " = b end", on_method);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(IftypeTest, OrGuardWithManyConditions)
{
  // The condition on A is the last one.
  std::string src = or_guard_program("A, D, E, F, G", "(b: Bag[A])",
    "A <: C1 #read or A <: C2 #read",
    "iftype (D, E, F, G, A) <: (Any val, Any val, Any val, Any val, Any val) "
      "then let x: (Bag[C1 val] | Bag[C2 val]) = b end");

  TEST_COMPILE(src.c_str());
}


TEST_F(IftypeTest, InheritedOrGuardNarrowsToEachClause)
{
  // A type can inherit the method, also with a type argument that isn't a type
  // parameter.
  const char* src =
    "class C1\n"
    "class C2\n"
    "class Bag[X]\n"
    "trait val T[A]\n"
    "  fun f(b: Bag[A]) => None\n"
    "  fun f(b: Bag[A]) iftype A <: C1 ref or A <: C2 ref =>\n"
    "    let x: (Bag[C1] | Bag[C2]) = b\n"
    "primitive Q[Z] is T[Z]\n"
    "primitive S[Z] is T[Bag[Z]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q[C1].f(Bag[C1])\n"
    "    Q[String].f(Bag[String])\n"
    "    S[C1].f(Bag[Bag[C1]])\n";
  TEST_COMPILE(src);
}

TEST_F(IftypeTest, OrGuardNeedsEachClause)
{
  const char* rows[][3] =
  {
    // One clause isn't covered.
    {"A", "A <: C1 ref or A <: C2 ref", "let x: (Bag[C1] | None) = b"},
    {"A", "A <: C1 ref or A <: C2 ref", "let x: (Bag[C1] | Bag[C3]) = b"},
    {"A", "A <: C1 ref or A <: C2 ref or A <: C3 ref",
      "let x: (Bag[C1] | Bag[C2]) = b"},
    {"A", "A <: C1 ref or A <: C1 val", "let x: (Bag[C1] | Bag[C1 box]) = b"},

    // No type argument meets the first clause in the iftype, and the others
    // aren't both covered.
    {"A", "A <: C1 ref or A <: C2 ref or A <: C3 ref",
      "iftype A <: (C2 ref | C3 ref) then "
        "let x: (Bag[C2] | Bag[C1]) = b end"},

    // B can have another capability than A.
    {"A: Any #any, B: Any #any", "A^ <: B or A <: C2 ref",
      "let x: (Bag[B] | Bag[C2]) = b"},
    {"A: Any #any, B: A", "A! <: B or A <: C2 ref",
      "let x: (Bag[B] | Bag[C2]) = b"},
    {"A: Any #any, B: A!", "A! <: B or A <: C2 ref",
      "let x: (Bag[B] | Bag[C2]) = b"},

    // No type argument is a union of the right sides, and no clause has one.
    {"A", "A <: C1 ref or A <: C2 ref", "let x: Bag[(C1 | C2)] = b"},

    // The type argument can be the union.
    {"A", "A <: (C1 ref | C2 ref)", "let x: (Bag[C1] | Bag[C2]) = b"},
    {"A", "A <: (C1 ref | C2 ref) or A <: C1 ref",
      "let x: (Bag[C1] | Bag[C2]) = b"},
    {"A", "A <: C1 ref or A <: (C1 ref | C2 ref)",
      "let x: (Bag[C1] | Bag[(C1 | C2)]) = b"},

    // The iftype leaves both clauses, and only one is covered.
    {"A", "A <: C1 #read or A <: C2 #read", "iftype A <: Any val then "
      "let x: (Bag[C1 val] | Bag[C2 box]) = b end"},

    // A C1 iso also meets the first clause.
    {"A: Any #any", "A! <: C1 tag or A! <: C2 tag",
      "let x: (Bag[C1 tag] | Bag[C2 tag]) = b"},

    // The guard is about another type parameter.
    {"A, B", "B <: C1 ref or B <: C2 ref", "let x: (Bag[C1] | Bag[C2]) = b"}
  };

  for(const auto& row : rows)
  {
    for(bool on_method : {true, false})
    {
      std::string src = or_guard_program(row[0], "(b: Bag[A])", row[1], row[2],
        on_method);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
    }
  }

  // Only the supertype names `A`.
  const char* supers[][2] =
  {
    {"(b: Fn[Bag[C1], None])", "let x: Fn[Bag[A], None] = b"},
    {"(b: (Bag[C1] | Bag[C2]))", "let x: (Bag[A] | None) = b"}
  };

  for(const auto& row : supers)
  {
    std::string src = or_guard_program("A", row[0],
      "A <: C1 ref or A <: C2 ref", row[1]);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
  }

  // The error says why, and for which clause.
  std::string src = or_guard_program("A", "(b: Bag[A])",
    "A <: C1 ref or A <: C2 ref", "let x: (Bag[C1] | None) = b");
  TearDown();
  SetUp();
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    "right side must be a subtype of left side",
    "C2 ref is not a subtype of C1 ref"));
  TearDown();
  SetUp();
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    "right side must be a subtype of left side",
    "for each side of the guard's 'or', and the compiler can't show that where "
    "A ref is a subtype of C2 ref"));

  src = or_guard_program("A", "(b: Bag[A])", "A <: C1 ref or A <: C2 ref",
    "let x: (Bag[C2] | None) = b");
  TearDown();
  SetUp();
  DO(test_expected_error_with_frame(src.c_str(), "ir",
    "right side must be a subtype of left side",
    "for each side of the guard's 'or', and the compiler can't show that where "
    "A ref is a subtype of C1 ref"));
}

TEST_F(IftypeTest, OrGuardMatchIsExhaustiveIfEachClauseIsCovered)
{
  const char* guard = "A <: C1 ref or A <: C2 ref";
  const char* two = "match b | let x: Bag[C1] => 1 | let y: Bag[C2] => 2";

  // The match covers every case, so its result can't be None.
  std::string src = or_guard_program("A", "(b: Bag[A])", guard,
    std::string("let r: USize = ") + two + " end");
  TEST_COMPILE(src.c_str());

  struct { std::string body; const char* error; } rows[] =
  {
    {std::string(two) + " else 3 end",
      "match is exhaustive, the else clause is unreachable"},
    {std::string(two) + " | let z: Bag[A] => 3 end",
      "match contains unreachable cases"},

    // Each case returns, so nothing gets past the match. And without a None in
    // the type of a match, its result can't be a None later.
    {"match b | let x: Bag[C1] => return | let y: Bag[C2] => return end\n"
      "    None", "unreachable code"},
    {"var r = match b | let x: Bag[C1] => \"a\" | let y: Bag[C2] => \"b\" end\n"
      "    r = None", "right side must be a subtype of left side"},

    {"try b as (Bag[C1] | Bag[C2]) end", "Cannot cast to subtype"},
    {"let r: USize = match b | let x: Bag[C1] => 1 end",
      "right side must be a subtype of left side"}
  };

  for(const auto& row : rows)
  {
    src = or_guard_program("A", "(b: Bag[A])", guard, row.body);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(), row.error);
  }
}


TEST_F(IftypeTest, OrGuardOnStructs)
{
  // A match on a union with a struct in it is an error. The type of `a` is A.
  const char* src =
    "struct S1\n"
    "  fun box tag_id(): U8 => 1\n"
    "struct S2\n"
    "  fun box tag_id(): U8 => 2\n"
    "class Box[A]\n"
    "  fun f(a: A): U8 iftype A <: S1 ref or A <: S2 ref =>\n"
    "    match a\n"
    "    | let x: S1 ref => x.tag_id()\n"
    "    | let y: S2 ref => y.tag_id()\n"
    "    end\n"
    "  fun f(a: A): U8 => 0\n"
    "  fun g(a: A): U8 iftype A <: S1 ref or A <: S2 ref => a.tag_id()\n"
    "  fun g(a: A): U8 => 0\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, InheritedGuardWithAModifiedStarTypeArgument)
{
  for(const char* arg : {"A", "A!", "A^", "Id[A!]^", "Id[A^]!"})
  {
    for(const char* sub : {"X", "X!", "X^"})
    {
      std::string src = std::string("class C\n"
        "type Id[X: Any #any*] is X\n"
        "trait T[P: Any #any*]\n"
        "  fun d[X: P]() => None\n"
        "  fun d[X: P]() iftype ") + sub + " <: P => None\n"
        "class K[A: C #any*] is T[" + arg + "]\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// No type argument for A meets the second clause in K, so K's guard has only
// the first one, about a type argument with a converted capability.
TEST_F(IftypeTest, InheritedGuardWithAConvertedTypeArgument)
{
  for(const char* set : {"#any", "#any*", "#send*"})
  {
    for(const char* arg : {"Id[A] iso", "Id[A] trn", "Iso[A]", "Id[A] iso^"})
    {
      for(const char* sub : {"P!", "P^", "P"})
      {
        std::string src = std::string("class C\n"
          "class D\n"
          "type Id[X: Any #any*] is X\n"
          "type Iso[X: Any #any*] is Id[X] iso\n"
          "trait T[P: Any #any*]\n"
          "  fun d() => None\n"
          "  fun d() iftype ") + sub + " <: C iso or P <: D iso => None\n"
          "class K[A: C " + set + "] is T[" + arg + "]\n"
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

// An iso^ isn't a B, which can't be ephemeral. So A isn't an iso or a trn in
// the branch, and an alias of it is still an A.
TEST_F(IftypeTest, EphemeralSubjectOfAPlainTypeParameterIsNotAnIsoOrATrn)
{
  const char* methods[] =
  {
    "f[A: C #any, B: C #any](a: A) =>\n"
    "    iftype A^ <: B then let z: A = a end",

    "f[A: C #any, B: C #any](a: A) =>\n"
    "    iftype A^ <: B then let z: B = a end",

    "f[A: C #any, B: C #any](a: A) => None\n"
    "  fun f[A: C #any, B: C #any](a: A) iftype A^ <: B and B! <: C tag =>\n"
    "    let z: A = a",

    "f[A: C #any, B: C #any](a: A) => None\n"
    "  fun f[A: C #any, B: C #any](a: A) iftype B! <: C tag and A^ <: B =>\n"
    "    let z: A = a",

    "f[A: C #any, B: C #any](a: A) =>\n"
    "    iftype (A^, B!) <: (B, C tag) then let z: A = a end"
  };

  for(const char* method : methods)
  {
    std::string src = std::string("class C\n"
      "primitive P\n"
      "  fun ") + method + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// A type parameter with a capability of its own on the right side has the types
// of its constraint, each with that capability.
TEST_F(IftypeTest, ModifiedSubjectWithACapabilityOnATypeParameterOnTheRight)
{
  const char* same = "right side must be a subtype of left side";
  const char* receiver = "receiver type is not a subtype of target type";

  // The method's type parameters and parameter, then the condition, what the
  // branch does, and the error if there is one.
  struct
  {
    const char* method;
    const char* condition;
    const char* body;
    const char* error;
  } rows[] =
  {
    {"[A: Foo #any, B: Foo #any](a: A)", "A! <: B ref", "a.r()", NULL},
    {"[A: Foo #any, B: Foo #any](a: A)", "A^ <: B ref", "a.r()", NULL},
    {"[A, B: Foo #any](a: A)", "A! <: B ref", "a.r()", NULL},
    {"[A, B: Foo ref](a: A)", "A! <: B ref", "a.r()", NULL},
    {"[A, B: Foo val](a: A)", "A! <: B ref", "a.r()", NULL},
    {"[A, B: Foo #any](a: A)", "A! <: (B ref | B val)", "a.b()", NULL},
    {"[A, B: Foo #any](a: A)", "A! <: Id[B] ref", "a.r()", NULL},
    {"[A, B: Foo #any](a: A)", "A! <: Id[B ref]!", "a.r()", NULL},
    {"[A, B: (Foo #any | Bar #any)](a: A)", "A! <: B tag", "a.t()", NULL},
    {"[A, B: Foo #any, E: B](a: A)", "A! <: E ref", "a.r()", NULL},
    {"[A, B: Foo #any, E: B ref](a: A)", "A! <: E", "a.r()", NULL},
    {"[A, B: Foo trn, E: B trn!](a: A)", "A! <: E", "a.b()", NULL},
    {"[A, B: Foo #any](a: A)", "A! <: B ref", "let z: B ref = a", NULL},
    {"[A: Foo #any, B: Foo #any](a: A)", "A! <: B box", "a.b()", NULL},
    {"[A: Foo #any, B: Foo #any](a: A)", "A! <: B trn!", "a.b()", NULL},
    {"[A, B: Foo val](a: A)", "A! <: B box", "a.b()", NULL},
    {"[A, B: Foo #any](a: A)", "A! <: B box", "let z: B box = a", NULL},
    {"[A, B: Foo #any](a: A)", "A^ <: B iso^", "let z: Foo iso = consume a",
      NULL},
    {"[A, B: (Foo #any & Any #any)](a: A)", "A! <: B ref",
      "let z: Foo ref = a", NULL},
    {"[A, B: FooOrBar #any](a: A)", "A! <: B ref", "a.t()", NULL},
    {"[A, B: Any #any](a: A)", "(A!, B!) <: (B ref, Foo box)", "a.r()", NULL},

    // The capability on the right side takes the place of the one in E's
    // constraint.
    {"[A, B: Foo #any, E: B box](a: A)", "A! <: E ref", "a.r()", NULL},
    {"[A, B: Foo #any, E: B box](a: A)", "A! <: E ref", "let z: Foo val = a",
      same},
    {"[A: Foo #any, B: Foo #any, E: B ref](a: A)", "A! <: E box", "a.r()",
      receiver},

    // A can be a Foo trn or a Foo box. The capability of B doesn't matter.
    {"[A: Foo #any, B: Foo val](a: A)", "A! <: B box", "let z: Foo val = a",
      same},
    {"[A: Foo #any, B: Foo ref](a: A)", "A! <: B box", "let z: Foo ref = a",
      same},
    {"[A: Foo #any, B: Foo ref](a: Foo box)", "A! <: B box", "let z: A = a",
      same},

    // A can be a Foo iso or a Foo tag.
    {"[A: Foo #any, B: Foo #any](a: Foo ref)", "A! <: B tag", "let z: A = a",
      same}
  };

  for(const auto& row : rows)
  {
    for(bool guard : {false, true})
    {
      std::string src = std::string("type Id[X: Any #any*] is X\n"
        "type FooOrBar is (Foo | Bar)\n") +
        (guard ? modified_subject((std::string(row.method) + " => None\n"
          "  fun f" + row.method + " iftype " + row.condition + " =>\n"
          "    " + row.body).c_str()) :
        modified_subject((std::string(row.method) + " =>\n"
          "    iftype " + row.condition + " then\n"
          "      " + row.body + "\n"
          "    end").c_str()));
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(row.error == NULL)
        TEST_COMPILE(src.c_str());
      else
        TEST_ERROR(src.c_str(), row.error);
    }
  }

  // The first one can't be a guard. In the others, another condition narrows
  // the type parameter on the right side.
  const char* nested[][2] =
  {
    {"[A: Foo #any, B: A](a: A) => iftype A! <: B ref then a.r() end", NULL},
    {"[A, B: Any #any](a: A) =>\n"
     "    iftype B! <: Foo box then iftype A! <: B ref then a.r() end end",
     NULL},
    {"[A: Foo #any, B: Foo #any, E: Foo #any](a: A) =>\n"
     "    iftype E! <: B ref then iftype A! <: E box then a.b() end end",
     NULL},
    {"[A: Foo #any, B: Foo #any, E: Foo #any](a: A) =>\n"
     "    iftype E! <: B ref then iftype A! <: E box then a.r() end end",
     receiver}
  };

  for(const auto& row : nested)
  {
    SCOPED_TRACE(row[0]);
    TearDown();
    SetUp();

    if(row[1] == NULL)
      TEST_COMPILE(modified_subject(row[0]).c_str());
    else
      TEST_ERROR(modified_subject(row[0]).c_str(), row[1]);
  }
}

// The outer condition leaves an A that is a C val or a C tag.
TEST_F(IftypeTest, ConditionThatNothingMeetsInsideOfOneOnAnEphemeralSubject)
{
  const std::string head = "class C\n"
    "class ShareArg[X: C #share]\n"
    "primitive P\n"
    "  fun f[A: C #any](): U8 =>\n"
    "    iftype A^ <: C #send then\n";
  const std::string tail = "    else 3 end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE((head +
    "      let x: (ShareArg[A] | None) = None\n"
    "      iftype A <: C val then 1 else 2 end\n" + tail).c_str());

  // No type argument takes the inner branch.
  TearDown();
  SetUp();
  TEST_COMPILE((head +
    "      iftype A <: C iso then 1 else 2 end\n" + tail).c_str());

  // No type at all meets this condition, and the error is there.
  TearDown();
  SetUp();
  TEST_ERROR((head +
    "      iftype A <: (C iso & C val) then 1 else 2 end\n" + tail).c_str(),
    "type parameter constraint has no valid capability");
  EXPECT_EQ(6u, errors_get_first(opt.check.errors)->line);

  // One condition that no type argument meets.
  for(const char* condition : {"A^ <: C #any", "A! <: C iso"})
  {
    TearDown();
    SetUp();
    TEST_COMPILE((std::string("class C\n"
      "class G[A: C trn]\n"
      "  fun g(): U8 =>\n"
      "    iftype ") + condition + " then 1 else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str());
  }
}

TEST_F(IftypeTest, ModifiedSubjectWithAnAliasOnTheRightKeepsTheAlias)
{
  // The compiler has checked the types in the alias before it gets to P.
  const char* head =
    "class C\n"
    "class Many[X: Any #any]\n"
    "type OneOrMany[X: Any #any] is (X | Many[X])\n";
  const char* sig = "[A: C #any, B: Any #any](b: B)";
  const char* tail =
    "actor Main\n"
    "  new create(env: Env) => None\n";

  for(const std::string cond :
    {"B <: OneOrMany[A]", "B^ <: OneOrMany[A]", "B! <: OneOrMany[A]"})
  {
    // A C iso can take the branch with a `B!`, and its alias is a C tag.
    std::string body = (cond[1] == '!') ? "None" :
      "let y: OneOrMany[A] = consume b";
    std::string iftype = std::string("primitive P\n"
      "  fun f") + sig + " => iftype " + cond + " then " + body + " end\n";
    std::string guard = std::string("primitive P\n"
      "  fun f") + sig + " => None\n"
      "  fun f" + sig + " iftype " + cond + " => " + body + "\n";
    std::string inherited = "trait T[A: C #any, B: Any #any]\n"
      "  fun f(b: B) => None\n"
      "  fun f(b: B) iftype " + cond + " => " + body + "\n"
      "class K[A: C #any, B: Any #any] is T[A, B]\n";

    for(const auto& form : {iftype, guard, inherited})
    {
      std::string src = head + form + tail;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// A tuple meets a condition if each of its elements does, and they can have
// different capabilities. A union of types with one capability each leaves out
// such a tuple.
TEST_F(IftypeTest, ModifiedSubjectThatCanBeATuple)
{
  struct
  {
    const char* constraint;
    const char* condition;
    const char* takes;
    const char* rejects;
  } const rows[] =
  {
    // `(C trn, C val)!` is `(C box, C val)`.
    {"Any #any", "A! <: Any #read", "Any #any",
      "(Any trn | Any ref | Any val | Any box)"},
    {"Any #any*", "A! <: Any #read", "Any #any",
      "(Any trn | Any ref | Any val | Any box)"},

    // `(C iso, C tag)!` is `(C tag, C tag)`.
    {"Any #any", "A! <: Any tag", "Any #send", "(Any iso | Any tag)"},
    {"Any #any*", "A! <: Any tag", "Any #send", "(Any iso | Any tag)"},
    {"Any #send*", "A! <: Any tag", "Any #send", "(Any iso | Any tag)"},

    // A tuple can have an iso^ or a trn^ too.
    {"Any #any*", "A^ <: Any iso^", "Any #send*", "Any #any"},
    {"Any #send*", "A^ <: Any iso^", "Any #send*", "Any #any"},
    {"Any #any*", "A^ <: Any trn^", "Any #any*", "Any #any"},

    // No tuple is a C.
    {"C #any", "A! <: C #read", "(C trn | C ref | C val | C box)",
      "(C ref | C val | C box)"},
    {"C #any*", "A! <: C #read", "(C trn | C ref | C val | C box)",
      "(C ref | C val | C box)"}
  };

  for(const auto& row : rows)
  {
    for(const char* use : {row.takes, row.rejects})
    {
      std::string head = std::string("  fun f[A: ") + row.constraint + "]() ";
      std::string cond = std::string("iftype ") + row.condition;
      const char* body = "let x: (Use[A] | None) = None";

      const std::string forms[] =
      {
        head + "=> " + cond + " then " + body + " end\n",
        head + "=> {() => " + cond + " then " + body + " end }\n"
      };

      for(const std::string& form : forms)
      {
        std::string src = std::string("class C\n"
          "trait Use[X: ") + use + "]\n"
          "primitive P\n" + form +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(use == row.takes)
          TEST_COMPILE(src.c_str());
        else
          TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }
    }
  }
}


// `(B!)^` is an iso^ for an iso^ B, so A can be an iso^ in the branch. Without
// the `^`, it's an iso, and in a condition an `A^` never meets that. `(B^)!`
// and `((B!)!)^` are never an iso^, so A can't be an iso there.
TEST_F(IftypeTest, ModifiedSubjectWithTwoModifiersOnTheRight)
{
  const std::vector<const char*> can_be_ephemeral = {"Id[B!]^", "Aliased[B]^",
    "Consumed[B!]", "AliasThenConsume[B]", "(Id[B!]^ | D val)",
    "ConsumedDefault[B!]", "AliasThenDefault[B]", "RenamedDefault[B]"};
  const std::vector<const char*> never_ephemeral = {"Id[B^]!", "Aliased[B^]",
    "Consumed[B]!", "(Id[B^]! | D val)", "Id[Id[B!]!]^",
    "AliasedDefault[B^]", "ConsumeThenDefault[B]"};

  const struct
  {
    const std::vector<const char*>& rights;
    const char* set;
    const char* use;
    bool ok;
  } rows[] =
  {
    {can_be_ephemeral, "#any*", "OrIsoEph[A]", true},
    {can_be_ephemeral, "#any*", "NoEph[A]", false},
    {can_be_ephemeral, "#any*", "NoTrnEph[A]", false},
    {can_be_ephemeral, "#send*", "OrIsoEph[A]", true},
    {can_be_ephemeral, "#send*", "NoEph[A]", false},
    {never_ephemeral, "#any*", "OnlyAlias[A]", true},
    {never_ephemeral, "#any*", "OnlyTag[A]", false},
    {never_ephemeral, "#send*", "OnlyAlias[A]", true},
    {never_ephemeral, "#send*", "OnlyTag[A]", false}
  };

  for(const auto& row : rows)
  {
    for(const char* right : row.rights)
    {
      std::string sig = std::string("  fun f[A: C ") + row.set + ", B: C " +
        row.set + "]() ";
      std::string cond = std::string("iftype A^ <: ") + right;
      std::string body = std::string("let x: (") + row.use + " | None) = None";
      const std::string forms[] =
      {
        sig + "=> " + cond + " then " + body + " end\n",
        sig + "=> None\n" + sig + cond + " => " + body + "\n",
        sig + "=> {() => " + cond + " then " + body + " end }\n"
      };

      for(const auto& form : forms)
      {
        std::string src = "class C\n"
          "class D\n"
          "type Id[X: Any #any*] is X\n"
          "type Aliased[X: Any #any*] is X!\n"
          "type Consumed[X: Any #any*] is X^\n"
          "type AliasThenConsume[X: Any #any*] is Id[X!]^\n"
          "type AliasedDefault[X: Any #any*, Y: Any #any* = X!] is Y\n"
          "type ConsumedDefault[X: Any #any*, Y: Any #any* = X^] is Y\n"
          "type AliasThenDefault[X: Any #any*] is ConsumedDefault[X!]\n"
          "type ConsumeThenDefault[X: Any #any*] is AliasedDefault[X^]\n"
          "type RenamedDefault[X: Any #any*] is AliasThenDefault[X]\n"
          "trait OrIsoEph[X: C #any*]\n"
          "trait NoEph[X: C #any]\n"
          "trait NoTrnEph[X: (C #send* | C #any)]\n"
          "trait OnlyAlias[X: C #alias]\n"
          "trait OnlyTag[X: C tag]\n"
          "primitive P\n" + form +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(row.ok)
          TEST_COMPILE(src.c_str());
        else
          TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }
    }
  }
}

// For an iso^ B, each right side other than the last one is a tag, and `B!` is
// an iso. The last one is `B!`.
TEST_F(IftypeTest, AliasOfAnAliasOnTheRightIsNotTheAlias)
{
  const struct
  {
    const char* right;
    const char* use;
    bool ok;
  } rows[] =
  {
    {"Id[B!]!", "B!", false},
    {"Id[B!]!", "Id[B!]!", true},
    {"Id[Id[B!]!]!", "B!", false},
    {"Id[Id[B^]!]!", "B!", false},
    {"Id[Id[B!]!]^", "B!", false},
    {"Id[Id[B!]!]^", "Id[B!]!", true},
    {"Id[Id[B!]^]!", "B!", true}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string("class C\n"
      "type Id[X: Any #any*] is X\n"
      "primitive P\n"
      "  fun f[A: C tag, B: C #send*](a: A) =>\n"
      "    iftype A! <: ") + row.right + " then let x: " + row.use +
      " = consume a end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.ok)
      TEST_COMPILE(src.c_str());
    else
      TEST_ERROR(src.c_str(), "right side must be a subtype of left side");
  }
}

// An alias can write the same type with other modifiers, or with more of them.
TEST_F(IftypeTest, GuardThatRepeatsWithMoreModifiersOnTheRightIsUnreachable)
{
  const char* pairs[][2] =
  {
    {"B^", "Id[B^]^"},
    {"B!", "Id[Id[B!]^]!"},
    {"Id[B!]^", "AliasThenConsume[B]"}
  };

  for(const std::string set : {"#any*", "#any", "#send"})
  {
    for(const auto& pair : pairs)
    {
      std::string sig = "  fun f[A: C " + set + ", B: C " + set + "]() ";
      std::string src = std::string("class C\n"
        "type Id[X: Any #any*] is X\n"
        "type AliasThenConsume[X: Any #any*] is Id[X!]^\n"
        "primitive P\n") +
        sig + "=> None\n" +
        sig + "iftype A <: " + pair[0] + " => None\n" +
        sig + "iftype A <: " + pair[1] + " => None\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "specialization is unreachable");
    }
  }
}

// The outer condition makes a B an A, also after the inner one narrows A, and
// B with it.
TEST_F(IftypeTest, NestedConditionKeepsWhatTheOuterOneSaysAboutAModifiedSubject)
{
  const char* cases[][3] = {
    {"B: C #share, E: B", "E", "b"},
    {"B: C #share, E: Id[B]", "E", "b"},
    {"B: C #any, E: B", "E", "consume b"},
    {"B: C #share", "B", "b"}};

  for(const auto& c : cases)
  {
    for(const std::string outer : {"B", "B!", "B^"})
    {
      // A C iso can take the branch with a `B!`, and then A is a C tag.
      if((outer == "B!") && (std::string(c[2]) != "b"))
        continue;

      std::string params = std::string("[A: C #any, ") + c[0] + "](b: B) =>\n";
      std::string body = std::string("iftype ") + outer +
        " <: A then iftype A <: " + c[1] + " then let z: A = " + c[2] +
        " end end\n";
      std::string src = "class C\n"
        "type Id[X: Any #any] is X\n"
        "primitive P\n"
        "  fun f" + params + "    " + body +
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// Only an iso^ would take the branch through the C iso, and only a trn or a box
// through the C box. A can't be one of those, and the program still compiles.
TEST_F(IftypeTest, ModifiedSubjectWithAUnionThatNothingMeets)
{
  TEST_COMPILE("class C\n"
    "primitive P\n"
    "  fun f[A: C #send, B: A!]() =>\n"
    "    iftype A! <: (C iso | C box) then None end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n");
}

// Nothing meets the first clause, so A is a C tag in the method.
TEST_F(IftypeTest, OrGuardWithAModifiedSubjectThatNothingMeets)
{
  for(const char* clause : {"A! <: C box", "A! <: C ref"})
  {
    std::string src = std::string("class C\n"
      "primitive P\n"
      "  fun f[A: C #send](a: A) => None\n"
      "  fun f[A: C #send](a: A) iftype ") + clause + " or A <: C tag =>\n"
      "    let z: A = a\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// The condition holds for each type argument, so A is what it is outside.
TEST_F(IftypeTest, ConditionOnAStarredSubjectThatAlwaysHolds)
{
  for(const char* cond : {"D! <: C #any", "D! <: C #any*", "D^ <: C #any*",
    "D! <: C #send*", "D <: C #any*"})
  {
    std::string src = std::string("class C\n"
      "trait OnlyVal[X: C val]\n"
      "primitive P\n"
      "  fun f[A: (D! & C #read), D: C #send*]() =>\n"
      "    iftype ") + cond + " then\n"
      "      let x: (OnlyVal[A] | None) = None end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// The condition makes a B an E in the branch, also when E has B or B! as its
// constraint.
TEST_F(IftypeTest, ModifiedSubjectIsASubtypeOfATypeParameterThatItConstrains)
{
  const char* cases[][3] = {
    {"B: C #share, E: B", "B^ <: E", "let z: E = b"},
    {"B: C #share, E: B", "B! <: E", "let z: E = b"},
    {"B: C #read, E: B", "B! <: E", "let z: E = b"},
    {"B: C #share, E: B!", "B^ <: E", "let z: E = b"},
    {"B: C #any, E: B", "B^ <: E", "let z: E = consume b"},
    {"B: C #share, E: B", "B^ <: E", "let z: (Sub[E, B] | None) = None"},
    {"B: C #share, E: B", "B^ <: (E & C val)", "let z: E = b"}};

  for(const auto& c : cases)
  {
    std::string params = std::string("[") + c[0] + "]";
    std::string iftype = std::string("iftype ") + c[1] + " then " + c[2] +
      " end\n";
    std::string src = std::string("class C\n"
      "trait Sub[X: C #any, Y: X]\n"
      "primitive P\n"
      "  fun f") + params + "(b: B) => " + iftype +
      "  fun g" + params + "() => {(b: B) => " + iftype + "  }\n"
      "class G" + params + "\n"
      "  fun f(b: B) => None\n"
      "  fun f(b: B) iftype " + c[1] + " => " + c[2] + "\n"
      "trait T" + params + "\n"
      "  fun f(b: B) => None\n"
      "  fun f(b: B) iftype " + c[1] + " => " + c[2] + "\n"
      "class K" + params + " is T[B, E]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// A program with each pair of conditions: the outer one, and an iftype with the
// inner one in its branch. They are in a method, in a lambda and in a trait's
// method that a type inherits. The outer one is also the guard of a method.
// `then` is the body of the inner branch.
struct nested_t
{
  std::string outer;
  std::string inner;
  std::string then;
};

static std::string nested_conditions(const std::string& params,
  const std::vector<nested_t>& conditions)
{
  std::string methods;
  std::string lambdas;
  std::string inherited;
  std::string types;

  for(size_t i = 0; i < conditions.size(); i++)
  {
    const nested_t& c = conditions[i];
    std::string n = std::to_string(i);
    std::string in = "iftype " + c.inner + " then " + c.then + " end\n";
    std::string method = "[" + params + "]() =>\n"
      "    iftype " + c.outer + " then " + in + "    end\n";
    methods += "  fun f" + n + method;
    lambdas += "  fun g" + n + "[" + params + "]() =>\n"
      "    {() => iftype " + c.outer + " then " + in + "    end }\n";
    inherited += "  fun h" + n + method;

    types += "primitive G" + n + "[" + params + "]\n"
      "  fun f() => None\n"
      "  fun f() iftype " + c.outer + " => " + in;
    types += "primitive M" + n + "\n"
      "  fun f[" + params + "]() => None\n"
      "  fun f[" + params + "]() iftype " + c.outer + " => " + in;
  }

  return "class C\n"
    "trait OnlyVal[X: C val]\n"
    "trait OnlyTag[X: C tag]\n"
    "trait IsoOrTag[X: (C iso | C tag)]\n"
    "trait T\n" + inherited +
    "primitive P is T\n" + methods + lambdas + types +
    "actor Main\n"
    "  new create(env: Env) => None\n";
}

// The right side of each condition names the type parameter that the other one
// narrows.
TEST_F(IftypeTest, NestedConditionsThatNameEachOther)
{
  const std::string cases[][3] = {
    {"B: A", "A", "B"},
    {"B: A", "(A | None)", "(B | None)"},
    {"B: C ", "A", "B"}};

  for(const auto& c : cases)
  {
    for(const std::string set : {"#any", "#any*"})
    {
      std::vector<nested_t> conditions;

      for(const std::string outer : {"", "!", "^"})
      {
        for(const std::string inner : {"", "!", "^"})
          conditions.push_back({"B" + outer + " <: " + c[1],
            "A" + inner + " <: " + c[2], "None"});
      }

      std::string b = (c[0] == "B: C ") ? (c[0] + set) : c[0];
      std::string params = "A: C " + set + ", " + b;
      std::string src = nested_conditions(params, conditions);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}

// The outer condition is a tuple or a guard with more than one clause.
TEST_F(IftypeTest, NestedConditionsInATupleOrAnOrGuardThatNameEachOther)
{
  for(const std::string set : {"#any", "#any*"})
  {
    std::string params = "[A: C " + set + ", B: C " + set + ", D: C #any]";
    std::string src = "class C\n";
    int n = 0;

    for(const char* outer : {"(B, D) <: (A, C val)", "(B!, D) <: (A, C val)"})
    {
      for(const char* inner : {"A <: B", "A! <: B"})
        src += "primitive I" + std::to_string(n++) + "\n"
          "  fun f" + params + "() =>\n"
          "    iftype " + outer + " then iftype " + inner +
          " then None end end\n";
    }

    for(const char* outer : {"B! <: A or B <: C tag", "B! <: A or B^ <: A"})
    {
      for(const char* inner : {"A <: B", "A! <: B"})
        src += "primitive G" + std::to_string(n++) + "\n"
          "  fun f" + params + "() => None\n"
          "  fun f" + params + "() iftype " + outer + " =>\n"
          "    iftype " + inner + " then None end\n";
    }

    src += "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// Each condition names the other one's type parameter. A constraint that
// repeats what the one outside of it says would get twice as large with each.
TEST_F(IftypeTest, DeeplyNestedConditionsThatNameEachOther)
{
  std::string src = "class C\n"
    "primitive P\n"
    "  fun g[A: C #any*]() => None\n"
    "  fun f[A: C #any*, B: C #any*]() =>\n";
  std::string ends;

  for(int i = 0; i < 10; i++)
  {
    src += (i % 2) == 0 ? "    iftype A! <: B then\n" :
      "    iftype B^ <: A then\n";
    ends += "    end\n";
  }

  TEST_COMPILE((src + "    g[A]()\n    g[B]()\n" + ends + "actor Main\n"
    "  new create(env: Env) => None\n").c_str());
}

// B follows A in each branch. If A had the B of the condition around it in its
// constraint, each condition would double the paths through that constraint.
// The check of the call would then take minutes.
TEST_F(IftypeTest, RepeatedConditionOnATypeParameterThatAnotherOneFollows)
{
  std::string src = "trait T\n"
    "  fun box m(): U8 => 0\n"
    "primitive P\n"
    "  fun f[A: T #share, B: A](a: A): U8 =>\n";
  std::string ends;

  for(int i = 0; i < 8; i++)
  {
    src += "    iftype A <: B then\n";
    ends += "    else 0 end\n";
  }

  TEST_ERROR((src + "    a.m()\n" + ends + "actor Main\n"
    "  new create(env: Env) => None\n").c_str(),
    "receiver type is not a subtype of target type");
}

// The constraint of E is B, and the outer condition has E on the right side.
// Narrowing A gives B and E a new constraint too.
TEST_F(IftypeTest, NestedConditionsOnTypeParametersThatLeadToEachOther)
{
  const std::string cases[][2] = {
    {"A: C #any, B: A, E: B", "A <: C tag"},
    {"A: C #any*, B: A, E: B", "A <: C tag"},
    {"A: C #send*, B: A, E: B", "A <: C tag"},
    {"A: C #send, B: A, E: B", "A <: B^"},
    {"A: C #send*, B: A!, E: B!", "A! <: C tag"}};

  for(const auto& c : cases)
  {
    std::string src = nested_conditions(c[0],
      {{"B! <: (E | C tag)", c[1], "None"}, {"B! <: (E | A^)", c[1], "None"}});
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// The outer condition has B on the left and A on the right, so what the inner
// one says about A also restricts B.
TEST_F(IftypeTest, NestedConditionNarrowsATypeParameterThatTheOuterOneNames)
{
  for(const std::string set : {"#any", "#send", "#share"})
  {
    std::string src = nested_conditions("A: C #any, B: C " + set,
      {{"B <: A", "A <: C val", "let x: (OnlyVal[B] | None) = None"},
        {"B^ <: A", "A <: C val", "let x: (OnlyVal[B] | None) = None"},
        {"B! <: A", "A <: C val", "let x: (OnlyVal[B] | None) = None"},
        {"B! <: A!", "A <: C val", "let x: (OnlyVal[B] | None) = None"}});
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    // B can be a C iso too, if its constraint allows that.
    std::string takes = (set == "#share") ? "OnlyTag" : "IsoOrTag";
    src = nested_conditions("A: C #any, B: C " + set,
      {{"B! <: A", "A <: C tag", "let x: (" + takes + "[B] | None) = None"}});
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// A type parameter of the method, and one of a lambda in it, have the guard's
// condition in their constraint.
TEST_F(IftypeTest, ConditionInAMethodWithAGuardThatNamesTheSameTypeParameters)
{
  const char* methods[] =
  {
    "f[A: C #share, B: A, D: C #any]() => None\n"
    "  fun f[A: C #share, B: A, D: C #any]() iftype A^ <: D^ =>\n"
    "    iftype D <: B then None end",

    "f[A: C #any, B: C #share]() => None\n"
    "  fun f[A: C #any, B: C #share]() iftype B! <: A^ =>\n"
    "    {() => iftype A^ <: B then None end }",

    "f[A: C #any, B: C #read]() => None\n"
    "  fun f[A: C #any, B: C #read]() iftype B! <: A^ =>\n"
    "    object fun g() => iftype A^ <: B then None end end"
  };

  for(const char* method : methods)
  {
    std::string src = std::string("class C\n"
      "primitive P\n"
      "  fun ") + method + "\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(IftypeTest, NestedConditionsThatNameEachOtherKeepTheirCapabilities)
{
  // A trait that takes each type argument that meets the conditions, and one
  // that doesn't, or NULL.
  struct
  {
    const char* params;
    const char* outer;
    const char* inner;
    const char* takes;
    const char* rejects;
  } const rows[] =
  {
    // The B on the inner right side is the one from outside of the outer
    // condition. A isn't limited to a C val in the inner branch.
    {"A: C #any, B: A", "B <: A", "A <: B", NULL, "OnlyVal[A]"},
    {"A: C #any, B: C val", "B <: A", "A <: B", "OnlyVal[A]", "OnlyRef[A]"},
    {"A: C #any*, B: C #any*", "B! <: A", "A! <: B", NULL, "OnlyTag[A]"},
    {"A: C #any, B: C #any", "B! <: A", "A <: C tag", "IsoOrTag[B]",
      "OnlyTag[B]"},
    {"A: C #any, B: C #any", "A! <: OrNone[B]", "B <: C tag", NULL,
      "OnlyTag[A]"},

    // D leads to B, and B to A.
    {"A: C #any, B: A, D: B", "A! <: D", "B <: C val", "OnlyVal[A]",
      "OnlyRef[A]"},

    // A condition with a C val around two that name each other narrows both.
    {"A: C #any, B: C #any", "A <: C val", "A <: B then iftype B <: A",
      "OnlyVal[A]", "OnlyRef[A]"},
    {"A: C #any, B: C #any", "A <: C val", "A <: B then iftype B <: A",
      "OnlyVal[B]", "OnlyRef[B]"},

    // Inside of those two, it narrows the type parameter that it names.
    {"A: C #any, B: C #any", "A <: B", "B <: A then iftype A <: C val",
      "OnlyVal[A]", "OnlyRef[A]"}
  };

  for(const auto& row : rows)
  {
    for(const char* use : {row.takes, row.rejects})
    {
      if(use == NULL)
        continue;

      // Two conditions in `inner` need two ends.
      std::string end = (strstr(row.inner, " then ") != NULL) ? " end" : "";
      std::string params = std::string("[") + row.params + "]";
      std::string outer = std::string("iftype ") + row.outer;
      std::string inner = std::string("iftype ") + row.inner +
        " then let x: (" + use + " | None) = None end" + end;

      // Each form gets its narrowing in another way. A lambda reports only one
      // error, so each form is a program.
      const std::string forms[] =
      {
        "primitive P\n"
        "  fun f" + params + "() => " + outer + " then " + inner + " end\n",

        "primitive P" + params + "\n"
        "  fun f() => None\n"
        "  fun f() " + outer + " => " + inner + "\n",

        "primitive P\n"
        "  fun f" + params + "() => None\n"
        "  fun f" + params + "() " + outer + " => " + inner + "\n",

        "primitive P\n"
        "  fun f" + params + "() =>\n"
        "    {() => " + outer + " then " + inner + " end }\n",

        "trait T\n"
        "  fun f" + params + "() => " + outer + " then " + inner + " end\n"
        "primitive P is T\n"
      };

      for(const std::string& form : forms)
      {
        std::string src = "class C\n"
          "type OrNone[X: C #any] is (X | None)\n"
          "trait OnlyVal[X: C val]\n"
          "trait OnlyTag[X: C tag]\n"
          "trait OnlyRef[X: C ref]\n"
          "trait IsoOrTag[X: (C iso | C tag)]\n" + form +
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(use == row.takes)
          TEST_COMPILE(src.c_str());
        else
          TEST_ERROR(src.c_str(), "type argument is outside its constraint");
      }
    }
  }
}

TEST_F(IftypeTest, DependentTypeParamInATypeArgumentOfTheCondition)
{
  // A `B` in a type argument on the right side is the same `B` as in the
  // branch.
  const char* cases[][4] =
  {
    {"A: Any #any, B: A, E: Any #any", "(A, E) <: (C val, Bag[B] ref)",
     "A <: C val and E <: Bag[B] ref", "e: E"},
    {"A: Any #any, B: A, E: Any #any", "(A, E) <: (C val, BagOf[B])",
     "A <: C val and E <: BagOf[B]", "e: E"},
    {"A: Any #any, B: A, E: Bag[B] #any", "(A, E) <: (C val, Any ref)",
     "A <: C val and E <: Any ref", "e: E"},
    {"A: Any #any, B: A, E: Bag[B] ref", "A <: H[B] val",
     "A <: H[B] val", "e: E"},
    {"A: Any #any, B: A, E: Bag[B] ref", "A <: HOf[B]",
     "A <: HOf[B]", "e: E"}
  };

  for(const auto& c : cases)
  {
    std::string prefix = "interface H[X]\n"
      "  fun box h(x: Bag[X] ref)\n"
      "type HOf[X] is H[X] val\n"
      "type BagOf[X] is Bag[X] ref\n";
    std::string in_iftype = prefix + "primitive P\n  fun f[" + c[0] + "](" +
      c[3] + ") =>\n    iftype " + c[1] + " then let v: Bag[B] ref = e end";
    std::string in_guard = prefix + "class P[" + c[0] + "]\n  fun f(" + c[3] +
      ") iftype " + c[2] + " => let v: Bag[B] ref = e\n  fun f(" + c[3] +
      ") => None";

    SCOPED_TRACE(in_iftype);
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_iftype.c_str()).c_str());
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(in_guard.c_str()).c_str());
  }

  TearDown();
  SetUp();
  TEST_COMPILE(with_dependent_types(
    "interface H[X]\n"
    "  fun box h(x: Bag[X] ref)\n"
    "type HOf[X] is H[X] val\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: A](a: A, b: Bag[B] ref) =>\n"
    "    iftype A <: H[B] val then a.h(b) end\n"
    "  fun g[A: Any #any, B: A](a: A, b: Bag[B] ref) =>\n"
    "    iftype A <: HOf[B] then a.h(b) end\n"
    "class Q[A: Any #any, B: A]\n"
    "  fun f(a: A, b: Bag[B] ref) iftype A <: H[B] val => a.h(b)\n"
    "  fun f(a: A, b: Bag[B] ref) => None").c_str());
}


TEST_F(IftypeTest, DependentTypeParamWithNoCapabilityLeft)
{
  // No type arguments meet the condition. It doesn't name `B`, so that's not an
  // error.
  TEST_COMPILE(with_dependent_types(
    "class P[A: C #any, B: (A & C #read)]\n"
    "  fun f(b: B) => iftype A <: C iso then let v: B = b end\n"
    "  fun g(b: B) iftype A <: C iso => let v: B = b\n"
    "  fun g(b: B) => None").c_str());
}


TEST_F(IftypeTest, DependentTypeParamOfASubjectInTwoClauses)
{
  TEST_COMPILE(with_dependent_types(
    "class P[A: Any #any, B: Bag[A] ref]\n"
    "  fun f(b: B) iftype A <: Any box and A <: C box => T.t[A, B](b)\n"
    "  fun f(b: B) => None").c_str());
}


TEST_F(IftypeTest, DependentTypeParamsInEachOrder)
{
  const char* programs[] =
  {
    // Declared before what it depends on.
    "primitive P\n"
    "  fun f[E: Bag[B] ref, B: Bag[A] ref, A: Any #any](e: E) =>\n"
    "    iftype A <: C box then T.u[A, B, E](e) end",
    "class P[E: Bag[B] ref, B: Bag[A] ref, A: Any #any]\n"
    "  fun f(e: E) iftype A <: C box => T.u[A, B, E](e)\n"
    "  fun f(e: E) => None",

    // The same, where the capability of `B` changes too.
    "primitive P\n"
    "  fun f[E: Bag[B] ref, B: A, A: Any #any](e: E) =>\n"
    "    iftype A <: C val then let v: Bag[B] ref = e end",

    // `B` depends on `E` only inside the outer condition.
    "primitive P\n"
    "  fun f[E: Any #any, B: Any #any](b: B) =>\n"
    "    iftype B <: Bag[E] ref then\n"
    "      iftype E <: C box then T.a[E](b) end\n"
    "    end",

    // `B` is the right side for another subject, and depends on `A`.
    "primitive P\n"
    "  fun f[A: Any #any, B: A, E: Any #any](e: E) =>\n"
    "    iftype (A, E) <: (C val, B) then let v: C val = e end",

    // In a generic lambda.
    "primitive P\n"
    "  fun f() =>\n"
    "    {[A: Any #any, B: Bag[A] ref](b: B) =>\n"
    "      iftype A <: C box then T.t[A, B](b) end }"
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_COMPILE(with_dependent_types(program).c_str());
  }
}


TEST_F(IftypeTest, DependentTypeParamInADroppedAndClause)
{
  // Inheritance can decide either clause.
  const char* guards[] =
  {
    "A <: C box and E <: D box", "E <: D box and A <: C box"
  };

  for(const auto& guard : guards)
  {
    SCOPED_TRACE(guard);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait Tr[A: Any #any, B: Bag[A] ref, E: Any #any]\n"
      "  fun f(b: B) iftype ") + guard + " => T.t[A, B](b)\n"
      "  fun f(b: B) => None\n"
      "class Q[X: Any #any, Y: Bag[X] ref] is Tr[X, Y, D box]\n"
      "class R[X: Any #any] is Tr[C box, Bag[C box] ref, X]";
    TEST_COMPILE(with_dependent_types(src.c_str()).c_str());
  }
}


TEST_F(IftypeTest, DependentTypeParamInTheConditionOfADroppedOrClause)
{
  // Without the clause that inheritance decides, the narrowing of `A` is made
  // from the right side of the other one.
  TEST_COMPILE(with_dependent_types(
    "class D1 is D\n"
    "class D2 is D\n"
    "trait Tr[A: Any #any, B: A]\n"
    "  fun f(b: B) iftype A <: (B & D box) or A <: D1 box => let v: D box = b\n"
    "  fun f(b: B) => None\n"
    "class Q[X: D2 #any, Y: X] is Tr[X, Y]").c_str());
}

TEST_F(IftypeTest, UnionCallIftypeArgChecksAllMembersRejected)
{
  const char* const orders[] = { "(I1 | I2)", "(I2 | I1)" };

  for(const char* recv : orders)
  {
    SCOPED_TRACE(recv);

    // Passing Foo val to (Foo val & Foo ref) via an iftype must fail Foo ref.
    {
      std::string src = std::string(
        "class Foo\n"
        "  var n: U8 = 0\n"
        "  new create() => None\n"
        "interface val I1\n"
        "  fun take(x: Foo val)\n"
        "interface val I2\n"
        "  fun take(x: Foo ref)\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + recv + ", x_val: Foo val) =>\n"
        "    r.take(iftype A <: U8 then recover Foo end else x_val end)\n";
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "this branch's value has type Foo val, which isn't a subtype of "
        "Foo ref^");
    }

    // Neither an automatic nor an explicit `recover` helps a constructor call
    // with a non-sendable argument, so there is no advice to use one.
    for(const char* arg : {"Foo.hold(b)",
      "iftype A <: U8 then Foo.hold(b) else consume x_iso end"})
    {
      SCOPED_TRACE(arg);
      std::string src = std::string(
        "class Bar\n"
        "  new create() => None\n"
        "class Foo\n"
        "  new hold(b: Bar ref) => None\n"
        "interface val I1\n"
        "  fun take(x: Foo val)\n"
        "interface val I2\n"
        "  fun take(x: Foo ref)\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + recv + ", b: Bar ref, x_iso: Foo iso) =>\n"
        "    r.take(" + arg + ")\n";
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "Foo ref^ is not a subtype of Foo val^");

      for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
        e = e->frame)
        EXPECT_EQ(strstr(e->msg, "recovered automatically"), nullptr) << e->msg;
    }

    // Partial application reports the failing union member's branch error.
    {
      std::string src = std::string(
        "class Foo\n"
        "  new create() => None\n"
        "interface val I1\n"
        "  fun take(x: Foo val)\n"
        "interface val I2\n"
        "  fun take(x: Foo ref)\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + recv + ", x_val: Foo val) =>\n"
        "    r~take(iftype A <: U8 then recover Foo end else x_val end)()\n";
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "this branch's value has type Foo val, which isn't a subtype of "
        "Foo ref^");
    }

    // In a partial application whose iftype branches fit every union member,
    // the iftype keeps its own type on the untyped capture and fails in
    // apply(). The tuples fit only branch by branch.
    {
      std::string generic = (strncmp(recv, "(I1", 3) == 0) ?
        "(I1[A] | I2[A])" : "(I2[A] | I1[A])";
      std::string src = std::string(
        "class Foo\n"
        "  new create() => None\n"
        "interface val I1[X: Any val]\n"
        "  fun take(x: (X, Foo val))\n"
        "interface val I2[X: Any val]\n"
        "  fun take(x: (X, Foo ref))\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + generic + ", a: A) =>\n"
        "    r~take(iftype A <: String then (\"hi\", recover iso Foo end)\n"
        "      else (a, recover iso Foo end) end)()\n";
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "argument type is ((String val, Foo iso) | (A val, Foo iso))");
    }

    // Nested iftype on an unconsumable union parameter must check all members.
    {
      std::string src = std::string(
        "class Foo\n"
        "  new create() => None\n"
        "interface val I1\n"
        "  fun take(x: Foo val)\n"
        "interface val I2\n"
        "  fun take(x: Foo ref)\n"
        "class G[A: Any val, B: Any val]\n"
        "  fun f(r: ") + recv + ", x_val: Foo val) =>\n"
        "    r.take(iftype A <: U8 then\n"
        "      iftype B <: U16 then recover Foo end else x_val end\n"
        "    else recover Foo end end)\n";
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "this branch's value has type Foo val, which isn't a subtype of "
        "Foo ref^");
    }
  }

  // Unrelated types (A vs Foo ref) must not pass U8 as Foo ref.
  const char* const generic_orders[] = { "(I1[A] | I2)", "(I2 | I1[A])" };

  for(const char* recv : generic_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "class Foo\n"
      "  var n: U8 = 0\n"
      "  new create() => None\n"
      "interface val I1[T: Any val]\n"
      "  fun take(x: T)\n"
      "interface val I2\n"
      "  fun take(x: Foo ref)\n"
      "class G[A: Any val]\n"
      "  fun f(r: ") + recv + ", a: A) =>\n"
      "    r.take(iftype A <: U8 then U8(1) else a end)\n";
    TEST_ERROR_FRAME(src.c_str(),
      "argument not assignable to parameter",
      "this branch's value has type U8 val^, which isn't a subtype of "
      "Foo ref^");
  }

  // Three mutually incomparable interfaces where only the third rejects.
  {
    const char* const src =
      "interface val H1\n"
      "  fun m1(): U8\n"
      "interface box H2\n"
      "  fun box m2(): U8\n"
      "interface ref H3\n"
      "  fun ref m3(): U8\n"
      "class Foo\n"
      "  new create() => None\n"
      "  fun m1(): U8 => 1\n"
      "  fun box m2(): U8 => 2\n"
      "  fun ref m3(): U8 => 3\n"
      "interface val I1\n"
      "  fun take(x: H1 val)\n"
      "interface val I2\n"
      "  fun take(x: H2 box)\n"
      "interface val I3\n"
      "  fun take(x: H3 ref)\n"
      "class G[A: Any val]\n"
      "  fun f(r: (I1 | I2 | I3), x_val: Foo val) =>\n"
      "    r.take(iftype A <: U8 then recover Foo end else x_val end)\n";
    TEST_ERROR_FRAME(src,
      "argument not assignable to parameter",
      "this branch's value has type Foo val, which isn't a subtype of "
      "H3 ref^");
  }

  // Union of actors with distinct uncombinable sendable parameters
  // (H1 val vs H2 iso).
  const char* const actor_orders[] = { "(A1 | A2)", "(A2 | A1)" };

  for(const char* recv : actor_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface iso H2\n"
      "  fun ref pong(): U8\n"
      "class Foo\n"
      "  new create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun ref pong(): U8 => 2\n"
      "actor A1\n"
      "  be take(x: H1 val) => None\n"
      "actor A2\n"
      "  be take(x: H2 iso) => None\n"
      "class G[A: Any val]\n"
      "  fun f(r: ") + recv + ", x_val: Foo val) =>\n"
      "    r.take(iftype A <: U8 then recover Foo end else x_val end)\n";
    TEST_ERROR_FRAME(src.c_str(),
      "argument not assignable to parameter",
      "this branch's value has type Foo val, which isn't a subtype of "
      "H2 iso^");
  }

  // Un-retyped branches keep their own types for receiver-cap and chain
  // checks so Foo trn cannot enter an iso union receiver.
  const char* const iso_orders[] =
  {
    "(I1[A] iso | I2[A] iso)",
    "(I2[A] iso | I1[A] iso)"
  };

  for(const char* recv : iso_orders)
  {
    SCOPED_TRACE(recv);

    {
      std::string src = std::string(
        "class Foo\n"
        "  var n: U8 = 0\n"
        "  new trn create() => None\n"
        "interface I1[A: (U8 | U16)]\n"
        "  fun ref take(x: (Foo val | A))\n"
        "interface I2[A: (U8 | U16)]\n"
        "  fun ref take(x: (Foo ref | A))\n"
        "class G[A: (U8 | U16)]\n"
        "  fun f(r: ") + recv + ", t: Foo trn) =>\n"
        "    r.take(iftype A <: U8 then U8(1) else consume t end)\n";
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "receiver type is not a subtype of target type");
    }

    {
      std::string src = std::string(
        "class Foo\n"
        "  var n: U8 = 0\n"
        "  new trn create() => None\n"
        "interface I1[A: (U8 | U16)]\n"
        "  fun ref take(x: (Foo val | A))\n"
        "interface I2[A: (U8 | U16)]\n"
        "  fun ref take(x: (Foo ref | A))\n"
        "class G[A: (U8 | U16)]\n"
        "  fun f(r: ") + recv + ", t: Foo trn) =>\n"
        "    r .> take(iftype A <: U8 then U8(1) else consume t end)\n";
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "receiver type is not a subtype of target type");
    }
  }

  // Inside recover, calling an outer non-sendable union receiver with a trn
  // branch must still be rejected.
  const char* const ref_orders[] =
  {
    "(I1[A] ref | I2[A] ref)",
    "(I2[A] ref | I1[A] ref)"
  };

  for(const char* recv : ref_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "class Foo\n"
      "  var n: U8 = 0\n"
      "  new trn create() => None\n"
      "interface I1[A: (U8 | U16)]\n"
      "  fun ref take(x: (Foo val | A))\n"
      "interface I2[A: (U8 | U16)]\n"
      "  fun ref take(x: (Foo ref | A))\n"
      "class G[A: (U8 | U16)]\n"
      "  fun f(r: ") + recv + ") =>\n"
      "    recover val\n"
      "      let t: Foo trn = Foo\n"
      "      r.take(iftype A <: U8 then U8(1) else consume t end)\n"
      "    end\n";
    TearDown();
    SetUp();
    TEST_ERROR(src.c_str(),
      "can't call method on non-sendable object inside of a recover");
  }

  // Bare union call with uncombinable Pointer[None] parameters must reject a
  // branch whose capability fails any member.
  for(const char* recv : orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "interface val I1\n"
      "  fun @take(x: Pointer[None] val): U8\n"
      "interface val I2\n"
      "  fun @take(x: Pointer[None] ref): U8\n"
      "class G[A: Any val]\n"
      "  fun f(r: ") + recv + ", p_val: Pointer[U8] val,\n"
      "    p_iso: Pointer[U8] iso): U8\n"
      "  =>\n"
      "    r.take(iftype A <: U8 then p_val else consume p_iso end)\n";
    TEST_ERROR_FRAME(src.c_str(),
      "argument not assignable to parameter",
      "this branch's value has type Pointer[U8 val] val, which isn't a "
      "subtype of Pointer[None val] ref^");
  }

  // Undecided iftype condition in a flagged bare union-of-intersection call
  // reports an error during reachability. The iftype is flagged because the
  // tuples fit only branch by branch.
  {
    const char* const src =
      "interface HasG\n"
      "  fun box g(): Any val\n"
      "interface GivesG[X: Any val]\n"
      "  fun box g(): X\n"
      "class TagG\n"
      "  fun box g(): String tag => \"\"\n"
      "interface Target\n"
      "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
      "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
      "interface J2\n"
      "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
      "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
      "    iftype M <: TagG val\n"
      "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
      "class Foo\n"
      "  new create() => None\n"
      "interface val I1[X: Any val]\n"
      "  fun @take(x: (X, Foo val)): U8\n"
      "interface val I2[X: Any val]\n"
      "  fun @take(x: (X, Foo val)): U8\n"
      "interface val I3[X: Any val]\n"
      "  fun @take(x: (X, Foo ref)): U8\n"
      "primitive P1[X: Any val] is (I1[X] & I2[X])\n"
      "  fun @take(x: (X, Foo val)): U8 => 1\n"
      "primitive P3[X: Any val] is I3[X]\n"
      "  fun @take(x: (X, Foo ref)): U8 => 2\n"
      "class C[B: J2 val, A: Any val]\n"
      "  fun f(r: ((I1[A] & I2[A]) | I3[A]), x: Foo iso, a: A): U8 =>\n"
      "    r.take(iftype A <: Array[Target val] val then\n"
      "      (recover val Array[Target val] end, recover iso Foo end)\n"
      "      else (a, consume x) end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a = recover val Array[J2 val] end\n"
      "    C[J2 val, Array[J2 val] val].f(P1[Array[J2 val] val], Foo, a)\n"
      "    C[J2 val, Array[J2 val] val].f(P3[Array[J2 val] val], Foo, a)\n";
    TEST_ERROR_FRAME(src,
      "cannot decide whether Array[J2 val] val is a subtype of "
      "Array[Target val] val in this iftype condition",
      "can't tell whether a method of the one and a method of");
  }
}


TEST_F(IftypeTest, UnionCallIftypeArgChecksAllMembersAccepted)
{
  const char* const orders[] = { "(I1 | I2)", "(I2 | I1)" };

  for(const char* recv : orders)
  {
    SCOPED_TRACE(recv);

    // Every branch fits both Foo val and Foo ref.
    {
      std::string src = std::string(
        "class Foo\n"
        "  var n: U8 = 7\n"
        "  new create() => None\n"
        "interface val I1\n"
        "  fun take(x: Foo val): U8\n"
        "interface val I2\n"
        "  fun take(x: Foo ref): U8\n"
        "primitive P1 is I1\n"
        "  fun take(x: Foo val): U8 => x.n\n"
        "primitive P2 is I2\n"
        "  fun take(x: Foo ref): U8 => x.n = 9; x.n\n"
        "class G[A: Any #any, B: Any val]\n"
        "  fun side() => None\n"
        "  fun ctor_and_iso(r: ") + recv + ", x: Foo iso): U8 =>\n"
        "    r.take(iftype A <: U8 then recover Foo end\n"
        "      else consume x end)\n"
        "  fun narrowed_iso(r: " + recv + ", a: A): U8 =>\n"
        "    r.take(iftype A <: Foo iso then consume a\n"
        "      else recover Foo end end)\n"
        "  fun nested_and_seq(r: " + recv + ", x: Foo iso): U8 =>\n"
        "    r.take((side(); iftype A <: U8 then\n"
        "      iftype B <: U16 then recover Foo end else consume x end\n"
        "    else recover Foo end end))\n"
        "  fun chain_ctor(r: " + recv + ", x: Foo iso) =>\n"
        "    r .> take(iftype A <: U8 then recover Foo end\n"
        "      else consume x end)\n"
        "  fun jump_left(r: " + recv + "): U8 ? =>\n"
        "    r.take(iftype A <: U8 then error else recover Foo end end)\n"
        "  fun jump_right(r: " + recv + "): U8 ? =>\n"
        "    r.take(iftype A <: U8 then recover Foo end else error end)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    G[U8, U16].ctor_and_iso(P1, recover iso Foo end)\n"
        "    G[U8, U16].ctor_and_iso(P2, recover iso Foo end)\n"
        "    G[Foo iso, U16].ctor_and_iso(P1, recover iso Foo end)\n"
        "    G[Foo iso, U16].ctor_and_iso(P2, recover iso Foo end)\n"
        "    G[Foo iso, U16].narrowed_iso(P1, recover iso Foo end)\n"
        "    G[Foo iso, U16].narrowed_iso(P2, recover iso Foo end)\n"
        "    G[U8, U16].narrowed_iso(P1, 1)\n"
        "    G[U8, U16].narrowed_iso(P2, 1)\n"
        "    G[U8, U16].nested_and_seq(P1, recover iso Foo end)\n"
        "    G[U8, U32].nested_and_seq(P2, recover iso Foo end)\n"
        "    G[Foo iso, U16].nested_and_seq(P1, recover iso Foo end)\n"
        "    G[U8, U16].chain_ctor(P1, recover iso Foo end)\n"
        "    G[Foo iso, U16].chain_ctor(P2, recover iso Foo end)\n"
        "    try G[U8, U16].jump_left(P1)? end\n"
        "    try G[Foo iso, U16].jump_left(P2)? end\n"
        "    try G[U8, U16].jump_right(P1)? end\n"
        "    try G[Foo iso, U16].jump_right(P2)? end\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }

    // Distinct interfaces with incompatible caps (H1 val vs H2 ref).
    {
      std::string src = std::string(
        "interface val H1\n"
        "  fun ping(): U8\n"
        "interface ref H2\n"
        "  fun ref pong(): U8\n"
        "class Foo\n"
        "  var n: U8 = 0\n"
        "  new create() => None\n"
        "  fun ping(): U8 => n\n"
        "  fun ref pong(): U8 => n = 1; n\n"
        "interface val I1\n"
        "  fun take(x: H1 val): U8\n"
        "interface val I2\n"
        "  fun take(x: H2 ref): U8\n"
        "primitive P1 is I1\n"
        "  fun take(x: H1 val): U8 => x.ping()\n"
        "primitive P2 is I2\n"
        "  fun take(x: H2 ref): U8 => x.pong()\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + recv + ", x: Foo iso): U8 =>\n"
        "    r.take(iftype A <: U8 then recover Foo end\n"
        "      else consume x end)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    G[U8].f(P1, recover iso Foo end)\n"
        "    G[U8].f(P2, recover iso Foo end)\n"
        "    G[U16].f(P1, recover iso Foo end)\n"
        "    G[U16].f(P2, recover iso Foo end)\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
    // In a bare call on a union whose members take uncombinable Pointer[None]
    // types, a branch can have another pointer type.
    {
      std::string src = std::string(
        "interface val I1\n"
        "  fun @take(x: Pointer[None] val): U8\n"
        "interface val I2\n"
        "  fun @take(x: Pointer[None] ref): U8\n"
        "primitive P1 is I1\n"
        "  fun @take(x: Pointer[None] val): U8 => 1\n"
        "primitive P2 is I2\n"
        "  fun @take(x: Pointer[None] ref): U8 => 2\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + recv + ", p: Pointer[U8] iso): U8 =>\n"
        "    r.take(iftype A <: U8 then recover Pointer[U8] end\n"
        "      else consume p end)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    G[U8].f(P1, recover iso Pointer[U8] end)\n"
        "    G[U8].f(P2, recover iso Pointer[U8] end)\n"
        "    G[U16].f(P1, recover iso Pointer[U8] end)\n"
        "    G[U16].f(P2, recover iso Pointer[U8] end)\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }

  const char* const gen_orders[] =
  {
    "(I1[A] | I2[A])",
    "(I2[A] | I1[A])"
  };

  for(const char* recv : gen_orders)
  {
    SCOPED_TRACE(recv);

    // Taken branch whose own node doesn't reach its result type (digestof ->
    // USize, is -> Bool) must still reach that result type for boxing.
    // Avoid String here because String's fields reach USize independently,
    // and use interfaces with a method (HasU64 / HasNot) so the Bar tuple
    // branch does not fit the interface and forces
    // AST_FLAG_IFTYPE_TAKEN_BRANCH.
    {
      std::string src = std::string(
        "interface val HasU64\n"
        "  fun u64(): U64\n"
        "interface val HasNot\n"
        "  fun op_not(): Any val\n"
        "class val Bar\n"
        "  new val create() => None\n"
        "class Foo\n"
        "  new create() => None\n"
        "interface val I1[A: Any val]\n"
        "  fun take_u(x: (HasU64 val | (A, Foo val)))\n"
        "  fun take_b(x: (HasNot val | (A, Foo val)))\n"
        "interface val I2[A: Any val]\n"
        "  fun take_u(x: (HasU64 val | (A, Foo ref)))\n"
        "  fun take_b(x: (HasNot val | (A, Foo ref)))\n"
        "primitive P1[A: Any val] is I1[A]\n"
        "  fun take_u(x: (HasU64 val | (A, Foo val))) => None\n"
        "  fun take_b(x: (HasNot val | (A, Foo val))) => None\n"
        "primitive P2[A: Any val] is I2[A]\n"
        "  fun take_u(x: (HasU64 val | (A, Foo ref))) => None\n"
        "  fun take_b(x: (HasNot val | (A, Foo ref))) => None\n"
        "class G[A: Any val]\n"
        "  fun f_digest(r: ") + recv + ", p1: Foo val, a: A) =>\n"
        "    r.take_u(iftype A <: U8 then digestof p1\n"
        "      elseif A <: Bar then (Bar, recover iso Foo end)\n"
        "      else (a, recover iso Foo end) end)\n"
        "  fun f_is(r: " + recv + ", p1: Foo val, p2: Foo val, a: A) =>\n"
        "    r.take_b(iftype A <: U8 then p1 is p2\n"
        "      elseif A <: Bar then (Bar, recover iso Foo end)\n"
        "      else (a, recover iso Foo end) end)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let v: Foo val = recover val Foo end\n"
        "    G[U8].f_digest(P1[U8], v, 5)\n"
        "    G[U8].f_digest(P2[U8], v, 5)\n"
        "    G[Bar].f_digest(P1[Bar], v, Bar)\n"
        "    G[U8].f_is(P1[U8], v, v, 5)\n"
        "    G[U8].f_is(P2[U8], v, v, 5)\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }

    // Untaken branches of top-level and nested flagged iftypes must not be
    // reached via the iftype's un-retyped union type.
    {
      std::string src = std::string(
        "class val DeadTop\n"
        "  new val create() => None\n"
        "class val DeadNested\n"
        "  new val create() => None\n"
        "class Foo\n"
        "  new create() => None\n"
        "interface val I1[A: Any val]\n"
        "  fun take(x: (A, Foo val))\n"
        "interface val I2[A: Any val]\n"
        "  fun take(x: (A, Foo ref))\n"
        "primitive P1[A: Any val] is I1[A]\n"
        "  fun take(x: (A, Foo val)) => None\n"
        "primitive P2[A: Any val] is I2[A]\n"
        "  fun take(x: (A, Foo ref)) => None\n"
        "class G[A: Any val, B: Any val]\n"
        "  fun f(r: ") + recv + ", a: A) =>\n"
        "    r.take(iftype A <: DeadTop then (DeadTop, recover iso Foo end)\n"
        "      else (a, recover iso Foo end) end)\n"
        "    r.take(iftype B <: U16 then\n"
        "      iftype A <: DeadNested then (DeadNested, recover iso Foo end)\n"
        "      else (a, recover iso Foo end) end\n"
        "    else (a, recover iso Foo end) end)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    G[U8, U16].f(P1[U8], 5)\n"
        "    G[U8, U16].f(P2[U8], 5)\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      size_t ti = HASHMAP_BEGIN;
      reach_type_t* rt;

      while((rt = reach_types_next(&compile->reach->types, &ti)) != NULL)
      {
        EXPECT_EQ(strstr(rt->name, "DeadTop"), nullptr) << rt->name;
        EXPECT_EQ(strstr(rt->name, "DeadNested"), nullptr) << rt->name;
      }
    }

    // Un-retyped whole union mixes (String, Foo iso) and (U8, Foo iso).
    std::string src = std::string(
      "class Foo\n"
      "  var n: U8 = 7\n"
      "  new create() => None\n"
      "interface Empty\n"
      "interface val I1[A: Any val]\n"
      "  fun take(x: (A, Foo val)): U8\n"
      "  fun union_tup(x: ((A, Foo val) | None)): U8\n"
      "  fun empty_vs_tup(x: Empty val): U8\n"
      "  fun any_vs_a(x: (Any val, Foo val)): U8\n"
      "  fun combined_tup(x: ((A | None), Foo val)): U8\n"
      "interface val I2[A: Any val]\n"
      "  fun take(x: (A, Foo ref)): U8\n"
      "  fun union_tup(x: (A, Foo ref)): U8\n"
      "  fun empty_vs_tup(x: (A, Foo ref)): U8\n"
      "  fun any_vs_a(x: (A, Foo ref)): U8\n"
      "  fun combined_tup(x: ((A | Bool), Foo ref)): U8\n"
      "primitive P1[A: Any val] is I1[A]\n"
      "  fun take(x: (A, Foo val)): U8 => x._2.n\n"
      "  fun union_tup(x: ((A, Foo val) | None)): U8 =>\n"
      "    match x | (_, let f: Foo val) => f.n else 0 end\n"
      "  fun empty_vs_tup(x: Empty val): U8 => 1\n"
      "  fun any_vs_a(x: (Any val, Foo val)): U8 => x._2.n\n"
      "  fun combined_tup(x: ((A | None), Foo val)): U8 => x._2.n\n"
      "primitive P2[A: Any val] is I2[A]\n"
      "  fun take(x: (A, Foo ref)): U8 => x._2.n = 9; x._2.n\n"
      "  fun union_tup(x: (A, Foo ref)): U8 => x._2.n = 9; x._2.n\n"
      "  fun empty_vs_tup(x: (A, Foo ref)): U8 => x._2.n = 9; x._2.n\n"
      "  fun any_vs_a(x: (A, Foo ref)): U8 => x._2.n = 9; x._2.n\n"
      "  fun combined_tup(x: ((A | Bool), Foo ref)): U8 => x._2.n = 9; x._2.n\n"
      "class G[A: Any val, B: Any val]\n"
      "  fun run(r: ") + recv + ", a: A) =>\n"
      "    r.take(iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "    r .> take(iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "    r.union_tup(iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "    r.empty_vs_tup(iftype A <: String then\n"
      "      (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "    r.any_vs_a(iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "    r.combined_tup(iftype A <: String then\n"
      "      (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "  fun nested_then(r: " + recv + ", a: A): U8 =>\n"
      "    r.take(iftype B <: U16 then\n"
      "      iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end\n"
      "    else (a, recover iso Foo end) end)\n"
      "  fun nested_else(r: " + recv + ", a: A): U8 =>\n"
      "    r.take(iftype B <: U16 then (a, recover iso Foo end)\n"
      "    elseif A <: String then (\"hi\", recover iso Foo end)\n"
      "    else (a, recover iso Foo end) end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P1[U8].union_tup(None)\n"
      "    P1[U8].combined_tup((None, recover val Foo end))\n"
      "    P2[U8].combined_tup((true, Foo))\n"
      "    G[String, U16].run(P1[String], \"ok\")\n"
      "    G[String, U16].run(P2[String], \"ok\")\n"
      "    G[U8, U16].run(P1[U8], 5)\n"
      "    G[U8, U16].run(P2[U8], 5)\n"
      "    G[String, U16].nested_then(P1[String], \"ok\")\n"
      "    G[U8, U16].nested_then(P2[U8], 5)\n"
      "    G[U8, U32].nested_then(P1[U8], 5)\n"
      "    G[U8, U16].nested_else(P1[U8], 5)\n"
      "    G[String, U32].nested_else(P1[String], \"ok\")\n"
      "    G[U8, U32].nested_else(P2[U8], 5)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Inline message send (gen_send_message) with a flagged iftype whose
  // un-retyped union mixes String and U8 tuple elements: only A1 is
  // instantiated so the union send inlines directly into gen_send_message.
  const char* const inline_send_orders[] =
  {
    "(A1[A] | I2[A])",
    "(I2[A] | A1[A])"
  };

  for(const char* recv : inline_send_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface iso H2\n"
      "  fun ref pong(): U8\n"
      "class val Bar\n"
      "  new val create() => None\n"
      "class Foo\n"
      "  new create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun ref pong(): U8 => 2\n"
      "actor A1[A: Any val]\n"
      "  be take(x: ((A, H1 val) | None | Bar val)) => None\n"
      "interface I2[A: Any val]\n"
      "  be take(x: ((A, H2 iso) | None))\n"
      "class G[A: Any val, B: Any val]\n"
      "  fun f(r: ") + recv + ", a: A) =>\n"
      "    r.take(iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end)\n"
      "  fun nested(r: " + recv + ", a: A) =>\n"
      "    r.take(iftype B <: U16 then\n"
      "      iftype A <: String then (\"hi\", recover iso Foo end)\n"
      "      else (a, recover iso Foo end) end\n"
      "    else (a, recover iso Foo end) end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    A1[U8].take(None)\n"
      "    G[String, U16].f(A1[String], \"ok\")\n"
      "    G[U8, U16].f(A1[U8], 5)\n"
      "    G[String, U16].nested(A1[String], \"ok\")\n"
      "    G[U8, U16].nested(A1[U8], 5)\n"
      "    G[U8, U32].nested(A1[U8], 5)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Non-inlined actor union send with distinct uncombinable sendable
  // parameters (H1 val vs H2 iso). BoxNamed[A] is valid only in its branch, so
  // the branches have no type together.
  const char* const actor_orders[] = { "(A1 | A2)", "(A2 | A1)" };

  for(const char* recv : actor_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "trait val Named\n"
      "  fun num(): U8\n"
      "primitive N is Named\n"
      "  fun num(): U8 => 7\n"
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface iso H2\n"
      "  fun ref pong(): U8\n"
      "class BoxNamed[X: Named val]\n"
      "  let _x: X\n"
      "  new create(x: X) => _x = x\n"
      "  fun ping(): U8 => _x.num()\n"
      "  fun ref pong(): U8 => _x.num()\n"
      "class Foo\n"
      "  new create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun ref pong(): U8 => 2\n"
      "actor A1\n"
      "  be take(x: H1 val) => x.ping()\n"
      "actor A2\n"
      "  be take(x: H2 iso) => x.pong()\n"
      "class G[A: Any val]\n"
      "  fun f(r: ") + recv + ", a: A) =>\n"
      "    r.take(iftype A <: Named val then recover BoxNamed[A](a) end\n"
      "      else recover Foo end end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[N].f(A1, N)\n"
      "    G[N].f(A2, N)\n"
      "    G[U8].f(A1, 1)\n"
      "    G[U8].f(A2, 1)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Sendable branches on iso union receivers (direct and chained) and outer
  // ref union receivers inside recover val pass receiver-cap and recover
  // checks.
  const char* const iso_orders[] =
  {
    "(I1[A] iso | I2[A] iso)",
    "(I2[A] iso | I1[A] iso)"
  };

  for(const char* recv : iso_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "class Foo\n"
      "  var n: U8 = 0\n"
      "  new iso create() => None\n"
      "interface I1[A: (U8 | U16)]\n"
      "  fun ref take(x: (Foo val | A))\n"
      "interface I2[A: (U8 | U16)]\n"
      "  fun ref take(x: (Foo ref | A))\n"
      "class C1[A: (U8 | U16)] is I1[A]\n"
      "  new iso create() => None\n"
      "  fun ref take(x: (Foo val | A)) => None\n"
      "class C2[A: (U8 | U16)] is I2[A]\n"
      "  new iso create() => None\n"
      "  fun ref take(x: (Foo ref | A)) => None\n"
      "class G[A: (U8 | U16)]\n"
      "  fun f(r: ") + recv + ", x: Foo iso) =>\n"
      "    r.take(iftype A <: U8 then U8(1) else consume x end)\n"
      "  fun chain(r: " + recv + ", x: Foo iso) =>\n"
      "    r .> take(iftype A <: U8 then U8(1) else consume x end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[U8].f(C1[U8], Foo)\n"
      "    G[U16].f(C2[U16], Foo)\n"
      "    G[U8].chain(C1[U8], Foo)\n"
      "    G[U16].chain(C2[U16], Foo)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  const char* const ref_orders[] =
  {
    "(I1[A] ref | I2[A] ref)",
    "(I2[A] ref | I1[A] ref)"
  };

  for(const char* recv : ref_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "class Foo\n"
      "  var n: U8 = 0\n"
      "  new iso create() => None\n"
      "interface I1[A: (U8 | U16)]\n"
      "  fun ref take(x: (Foo val | A))\n"
      "interface I2[A: (U8 | U16)]\n"
      "  fun ref take(x: (Foo ref | A))\n"
      "class C1[A: (U8 | U16)] is I1[A]\n"
      "  new create() => None\n"
      "  fun ref take(x: (Foo val | A)) => None\n"
      "class C2[A: (U8 | U16)] is I2[A]\n"
      "  new create() => None\n"
      "  fun ref take(x: (Foo ref | A)) => None\n"
      "class G[A: (U8 | U16)]\n"
      "  fun f(r: ") + recv + ") =>\n"
      "    recover val\n"
      "      let x: Foo iso = Foo\n"
      "      r.take(iftype A <: U8 then U8(1) else consume x end)\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[U8].f(C1[U8])\n"
      "    G[U16].f(C2[U16])\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // Bare method call on a union of intersections.
  const char* const bare_orders[] =
  {
    "((I1[A] & I2[A]) | (I3[A] & I4[A]))",
    "((I3[A] & I4[A]) | (I1[A] & I2[A]))"
  };

  for(const char* recv : bare_orders)
  {
    SCOPED_TRACE(recv);
    std::string src = std::string(
      "class Foo\n"
      "  var n: U8 = 7\n"
      "  new create() => None\n"
      "trait val I1[A: Any val]\n"
      "  fun \\noalloc\\ @take(x: (A, Foo val)): U8\n"
      "  fun @jump(x: Foo val): U8\n"
      "trait val I2[A: Any val]\n"
      "  fun \\noalloc\\ @take(x: ((A, Foo val) | None)): U8\n"
      "  fun @jump(x: Foo val): U8\n"
      "trait val I3[A: Any val]\n"
      "  fun \\noalloc\\ @take(x: (A, Foo ref)): U8\n"
      "  fun @jump(x: Foo ref): U8\n"
      "trait val I4[A: Any val]\n"
      "  fun \\noalloc\\ @take(x: ((A, Foo ref) | None)): U8\n"
      "  fun @jump(x: Foo ref): U8\n"
      "primitive P1[A: Any val] is (I1[A] & I2[A])\n"
      "  fun \\noalloc\\ @take(x: ((A, Foo val) | None)): U8 =>\n"
      "    match x | (_, let f: Foo val) => f.n else 0 end\n"
      "  fun @jump(x: Foo val): U8 => x.n\n"
      "primitive P3[A: Any val] is (I3[A] & I4[A])\n"
      "  fun \\noalloc\\ @take(x: ((A, Foo ref) | None)): U8 =>\n"
      "    match x | (_, let f: Foo ref) => f.n = 9; f.n else 0 end\n"
      "  fun @jump(x: Foo ref): U8 => x.n = 9; x.n\n"
      "class G[A: Any val, B: Any val]\n"
      "  fun \\noalloc\\ f(r: ") + recv + ", a: A, x: Foo iso): U8 =>\n"
      "    r.take(iftype A <: String then (\"hi\", consume x)\n"
      "      else (a, consume x) end)\n"
      "  fun \\noalloc\\ nested(r: " + recv + ", a: A, x: Foo iso): U8 =>\n"
      "    r.take(iftype B <: U16 then\n"
      "      iftype A <: String then (\"hi\", consume x)\n"
      "      else (a, consume x) end\n"
      "    else (a, consume x) end)\n"
      "  fun j(r: " + recv + "): U8 ? =>\n"
      "    r.jump(iftype A <: U8 then error else recover Foo end end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[String, U16].f(P1[String], \"ok\", recover iso Foo end)\n"
      "    G[String, U16].f(P3[String], \"ok\", recover iso Foo end)\n"
      "    G[U8, U16].f(P1[U8], 5, recover iso Foo end)\n"
      "    G[U8, U16].f(P3[U8], 5, recover iso Foo end)\n"
      "    G[String, U16].nested(P1[String], \"ok\", recover iso Foo end)\n"
      "    G[U8, U16].nested(P3[U8], 5, recover iso Foo end)\n"
      "    G[U8, U32].nested(P1[U8], 5, recover iso Foo end)\n"
      "    try G[U8, U16].j(P1[U8])? end\n"
      "    try G[U8, U16].j(P3[U8])? end\n"
      "    try G[String, U16].j(P1[String])? end\n"
      "    try G[String, U16].j(P3[String])? end\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    // Bare-method narrowing on the union of intersections must use the taken
    // branch's tuple type rather than the un-retyped iftype union, narrowing
    // the call parameter from boxed ((A, Foo) | None) to unboxed (A, Foo).
    size_t narrowed_tuple_params = 0;
    size_t boxed_union_params = 0;
    size_t ti = HASHMAP_BEGIN;
    reach_type_t* rt;

    while((rt = reach_types_next(&compile->reach->types, &ti)) != NULL)
    {
      if(rt->underlying != TK_UNIONTYPE)
        continue;

      reach_method_name_t* mn = reach_method_name(rt,
        stringtab(opt.strtab, "take"));

      if(mn == NULL)
        continue;

      size_t mi = HASHMAP_BEGIN;
      reach_method_t* rm;

      while((rm = reach_mangled_next(&mn->r_mangled, &mi)) != NULL)
      {
        if((rm->param_count == 1) && (rm->params[0].type != NULL))
        {
          if(rm->params[0].type->underlying == TK_TUPLETYPE)
            narrowed_tuple_params++;
          else if(rm->params[0].type->underlying == TK_UNIONTYPE)
            boxed_union_params++;
        }
      }
    }

    EXPECT_GT(narrowed_tuple_params, 0u);
    EXPECT_EQ(boxed_union_params, 0u);
  }
}

TEST_F(IftypeTest, UnionCallUncombinableParamsConstructorBranchNotRecovered)
{
  // There is no one type to recover the constructor call to for both members,
  // so it isn't recovered, in a plain argument or in a branch.
  const char* const orders[] = { "(I1 | I2)", "(I2 | I1)" };
  const char* const args[] =
  {
    "Foo",
    "if c then Foo else Foo end",
    "iftype A <: U8 then Foo else Foo end",
    "iftype A <: U8 then Foo else recover Foo end end",
    "iftype A <: U8 then\n"
    "      iftype A <: U16 then recover Foo end else Foo end\n"
    "    else recover Foo end end",
    "if c then iftype A <: U8 then Foo else Foo end else Foo end"
  };

  for(const char* recv : orders)
  {
    for(const char* arg : args)
    {
      SCOPED_TRACE(std::string(recv) + " " + arg);
      std::string src = std::string(
        "class Foo\n"
        "  new create() => None\n"
        "interface val I1\n"
        "  fun take(x: Foo val)\n"
        "interface val I2\n"
        "  fun take(x: Foo ref)\n"
        "class G[A: Any val]\n"
        "  fun f(r: ") + recv + ", c: Bool) =>\n"
        "    r.take(" + arg + ")\n";
      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "Foo ref^ is not a subtype of Foo val^: ref^ is not a subcap of val^");

      // Only a constructor call that is the whole argument gets the advice.
      if(strcmp(arg, "Foo") != 0)
        continue;

      TEST_ERROR_FRAME(src.c_str(),
        "argument not assignable to parameter",
        "the union's members take types that can't be combined into one type, "
        "so this value isn't recovered automatically. Perhaps you meant to "
        "put it in a 'recover' expression");
    }

    SCOPED_TRACE(recv);
    std::string src = std::string(
      "class Foo\n"
      "  new create() => None\n"
      "interface val I1\n"
      "  fun take(x: Foo val)\n"
      "interface val I2\n"
      "  fun take(x: Foo ref)\n"
      "primitive P1 is I1\n"
      "  fun take(x: Foo val) => None\n"
      "primitive P2 is I2\n"
      "  fun take(x: Foo ref) => None\n"
      "class G[A: Any val]\n"
      "  fun f(r: ") + recv + ", c: Bool) =>\n"
      "    r.take(recover Foo end)\n"
      "    r.take(if c then recover Foo end else recover Foo end end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[U8].f(P1, true)\n"
      "    G[U8].f(P2, true)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // There is no advice if an explicit `recover` doesn't help: the value fits
  // only one member, or a partial application stores it.
  for(const char* use : {"fun f(r: (I1 | I3)) => r.take(Foo)",
    "fun f(r: (I3 | I1)) => r.take(Foo)",
    "fun f(r: (I1 | I2)) => r~take(Foo)()"})
  {
    SCOPED_TRACE(use);
    std::string src = std::string(
      "class Foo\n"
      "  new create() => None\n"
      "class Bar\n"
      "  new create() => None\n"
      "interface val I1\n"
      "  fun take(x: Foo val)\n"
      "interface val I2\n"
      "  fun take(x: Foo ref)\n"
      "interface val I3\n"
      "  fun take(x: Bar ref)\n"
      "primitive P\n"
      "  ") + use + "\n";
    TEST_ERROR_FRAME(src.c_str(),
      "argument not assignable to parameter",
      "argument type is Foo ref^");

    for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
      e = e->frame)
      EXPECT_EQ(strstr(e->msg, "recovered automatically"), nullptr) << e->msg;
  }

  // The members' types have the same capability here, but one that is a union
  // can't be in an intersection.
  {
    const char* src =
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface val H2\n"
      "  fun pong(): U8\n"
      "class Foo\n"
      "  new create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun pong(): U8 => 2\n"
      "interface val I1\n"
      "  fun take(x: H1 val)\n"
      "interface val I2[T: Any val]\n"
      "  fun take(x: (T | H2 val))\n"
      "primitive P[T: Any val]\n"
      "  fun f(r: (I1 | I2[T])) => r.take(Foo)\n";
    TEST_ERROR_FRAME(src,
      "argument not assignable to parameter",
      "Perhaps you meant to put it in a 'recover' expression");
  }

  // Bare calls follow the same rule.
  {
    const char* src =
      "interface val I1\n"
      "  fun @take(x: Pointer[None] val)\n"
      "interface val I2\n"
      "  fun @take(x: Pointer[None] ref)\n"
      "primitive P\n"
      "  fun f(r: (I1 | I2)) => r.take(Pointer[U8])\n";
    TEST_ERROR_FRAME(src,
      "argument not assignable to parameter",
      "Perhaps you meant to put it in a 'recover' expression");
  }
}


TEST_F(IftypeTest, UnionCallUncombinableParamsBranchesWithoutCombinedType)
{
  const char* const orders[] = { "(I1 | I2)", "(I2 | I1)" };

  for(const char* recv : orders)
  {
    SCOPED_TRACE(recv);

    // The branches are pointers of different types, which can't be in a union.
    std::string decls = std::string(
      "interface val I1\n"
      "  fun @take(x: Pointer[None] val): U8\n"
      "interface val I2\n"
      "  fun @take(x: Pointer[None] ref): U8\n"
      "primitive P1 is I1\n"
      "  fun @take(x: Pointer[None] val): U8 => 1\n"
      "primitive P2 is I2\n"
      "  fun @take(x: Pointer[None] ref): U8 => 2\n"
      "class G[A: Any val, B: Any val]\n"
      "  fun f(r: ") + recv + ", p1: Pointer[U8] iso, p2: Pointer[U16] iso,\n"
      "    p3: Pointer[U32] iso, v: Pointer[U32] val): U8\n"
      "  =>\n";
    std::string main =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[U8, U8].f(P1, recover Pointer[U8] end, recover Pointer[U16] end,\n"
      "      recover Pointer[U32] end, recover Pointer[U32] end)\n"
      "    G[U16, U8].f(P2, recover Pointer[U8] end,\n"
      "      recover Pointer[U16] end, recover Pointer[U32] end,\n"
      "      recover Pointer[U32] end)\n"
      "    G[U16, U16].f(P2, recover Pointer[U8] end,\n"
      "      recover Pointer[U16] end, recover Pointer[U32] end,\n"
      "      recover Pointer[U32] end)\n";

    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r.take(iftype A <: U8 then consume p1 else consume p2 end)\n" +
      main).c_str());

    // The iftype keeps a union of the two, but no value ever has that type.
    size_t ti = HASHMAP_BEGIN;
    reach_type_t* rt;

    while((rt = reach_types_next(&compile->reach->types, &ti)) != NULL)
    {
      EXPECT_FALSE((ast_id(rt->ast) == TK_UNIONTYPE) &&
        (strstr(rt->name, "Pointer") != NULL)) << rt->name;
    }

    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r.take(iftype A <: U8 then consume p1\n"
      "      elseif B <: U8 then consume p2 else consume p3 end)\n" +
      main).c_str());

    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r.take(iftype A <: U8 then\n"
      "      iftype B <: U8 then consume p1 else consume p2 end\n"
      "    else consume p3 end)\n" +
      main).c_str());

    // Each branch is checked against each member.
    TEST_ERROR_FRAME((decls +
      "    r.take(iftype A <: U8 then consume p1 else v end)\n").c_str(),
      "a struct can't be a member of a union type",
      "this branch's value has type Pointer[U32 val] val, which isn't a "
      "subtype of Pointer[None val] ref^");

    TEST_ERROR_FRAME((decls +
      "    r.take(iftype A <: U8 then Pointer[U8] else consume p2 end)\n")
        .c_str(),
      "a struct can't be a member of a union type",
      "this branch's value has type Pointer[U8 val] ref^, which isn't a "
      "subtype of Pointer[None val] val^");
  }

  // Bare lambdas with different signatures don't fit the parameter of any
  // member.
  {
    const char* src =
      "interface Str\n"
      "  fun string(): String\n"
      "interface val I1\n"
      "  fun @take(x: @{(Str val)})\n"
      "interface val I2\n"
      "  fun @take(x: @{((Any val & Str val))})\n"
      "class G[A: Any val]\n"
      "  fun f(r: (I1 | I2)) =>\n"
      "    r.take(iftype A <: U8 then @{(x: U8): U8 => x}\n"
      "      else @{(x: U16): U16 => x} end)\n";
    TEST_ERROR_FRAME(src,
      "the branches of this expression have different bare lambda types",
      "the branches don't all fit");
    EXPECT_EQ(errors_get_count(opt.check.errors), (size_t)1);
  }

  // The type of the `then` branch is valid only where the condition holds.
  const char* const generic_orders[] = { "(I1[T] | I2[T])", "(I2[T] | I1[T])" };

  for(const char* recv : generic_orders)
  {
    SCOPED_TRACE(recv);
    std::string decls = std::string(
      "trait val Named\n"
      "primitive N is Named\n"
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface val H2\n"
      "  fun pong(): U8\n"
      "class BoxNamed[X: Named val]\n"
      "  new val create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun pong(): U8 => 2\n"
      "class val Foo\n"
      "  new val create() => None\n"
      "  fun ping(): U8 => 3\n"
      "  fun pong(): U8 => 4\n"
      "class val OnlyPing[X: Named val]\n"
      "  new val create() => None\n"
      "  fun ping(): U8 => 5\n"
      "interface val I1[T: Any val]\n"
      "  fun take(x: (T | H1 val)): U8\n"
      "interface val I2[T: Any val]\n"
      "  fun take(x: (T | H2 val)): U8\n"
      "primitive P1[T: Any val] is I1[T]\n"
      "  fun take(x: (T | H1 val)): U8 =>\n"
      "    match x | let h: H1 => h.ping() else 0 end\n"
      "primitive P2[T: Any val] is I2[T]\n"
      "  fun take(x: (T | H2 val)): U8 =>\n"
      "    match x | let h: H2 => h.pong() else 0 end\n"
      "class G[A: Any val, T: Any val]\n"
      "  fun f(r: ") + recv + "): U8 =>\n";
    const char* main =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[N, U8].f(P1[U8])\n"
      "    G[U8, U8].f(P2[U8])\n";

    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r.take(iftype A <: Named val then BoxNamed[A] else Foo end)\n" +
      main).c_str());

    TEST_ERROR_FRAME((decls +
      "    r.take(iftype A <: Named val then OnlyPing[A] else Foo end)\n")
        .c_str(),
      "this value is used outside the iftype",
      "has no method 'pong'");
  }

  // These members take a val and a ref. No type is both.
  const char* const cap_orders[] = { "(I1 | I2)", "(I2 | I1)" };

  for(const char* recv : cap_orders)
  {
    SCOPED_TRACE(recv);
    std::string decls = std::string(
      "trait val Named\n"
      "primitive N is Named\n"
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface ref H2\n"
      "  fun ref pong(): U8\n"
      "class BoxNamed[X: Named val]\n"
      "  new create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun ref pong(): U8 => 2\n"
      "class Foo\n"
      "  new create() => None\n"
      "  fun ping(): U8 => 3\n"
      "  fun ref pong(): U8 => 4\n"
      "interface val I1\n"
      "  fun take(x: H1 val): U8\n"
      "interface val I2\n"
      "  fun take(x: H2 ref): U8\n"
      "primitive P1 is I1\n"
      "  fun take(x: H1 val): U8 => x.ping()\n"
      "primitive P2 is I2\n"
      "  fun take(x: H2 ref): U8 => x.pong()\n"
      "class G[A: Any val, B: Any val]\n"
      "  fun f(r: ") + recv + "): U8 =>\n";
    const char* main =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[N, N].f(P1)\n"
      "    G[N, U8].f(P2)\n"
      "    G[U8, N].f(P2)\n"
      "    G[U8, U8].f(P1)\n";

    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r.take(iftype A <: Named val then recover BoxNamed[A] end\n"
      "      else recover Foo end end)\n" +
      main).c_str());

    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r.take(iftype A <: Named val then\n"
      "      iftype B <: Named val then recover BoxNamed[B] end\n"
      "      else recover BoxNamed[A] end end\n"
      "    else recover Foo end end)\n" +
      main).c_str());

    TEST_ERROR_FRAME((decls +
      "    r.take(iftype A <: Named val then BoxNamed[A]\n"
      "      else recover Foo end end)\n").c_str(),
      "this value is used outside the iftype",
      "BoxNamed[A val] ref^ is not a subtype of H1 val^: ref^ is not a "
      "subcap of val^");
  }

  // The branch that isn't taken isn't compiled for a type argument that the
  // condition rejects, although the whole value fits every member. The types
  // that the members take differ in their capability, or one is a union
  // with a type parameter.
  const char* const h2_caps[] = { "ref", "val" };

  for(const char* cap : h2_caps)
  {
    SCOPED_TRACE(cap);
    bool is_ref = strcmp(cap, "ref") == 0;
    std::string ref = is_ref ? "ref " : "";
    std::string param = is_ref ? "H2 ref" : "(T | H2 val)";
    std::string body = is_ref ? "x.pong()" :
      "match x | let h: H2 => h.pong() else 0 end";
    std::string src = std::string(
      "trait val Named\n"
      "  fun num(): U8\n"
      "primitive N is Named\n"
      "  fun num(): U8 => 7\n"
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface ") + cap + " H2\n"
      "  fun " + ref + "pong(): U8\n"
      "class BoxNamed[X: Named val]\n"
      "  let _x: X\n"
      "  new create(x: X) => _x = x\n"
      "  fun ping(): U8 => _x.num() + 1\n"
      "  fun " + ref + "pong(): U8 => _x.num() + 2\n"
      "class Foo\n"
      "  fun ping(): U8 => 3\n"
      "  fun " + ref + "pong(): U8 => 4\n"
      "interface val I1\n"
      "  fun take(x: H1 val): U8\n"
      "interface val I2[T: Any val]\n"
      "  fun take(x: " + param + "): U8\n"
      "primitive P1 is I1\n"
      "  fun take(x: H1 val): U8 => x.ping()\n"
      "primitive P2[T: Any val] is I2[T]\n"
      "  fun take(x: " + param + "): U8 => " + body + "\n"
      "class G[A: Any val, T: Any val]\n"
      "  fun f(r: (I1 | I2[T]), a: A): U8 =>\n"
      "    r.take(iftype A <: Named val then recover BoxNamed[A](a) end\n"
      "      else recover Foo end end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[N, U8].f(P1, N)\n"
      "    G[U8, U8].f(P2[U8], 1)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // The value `N` fits the type `A` only where the condition holds.
  {
    const char* src =
      "trait val Named\n"
      "primitive N is Named\n"
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface ref H2\n"
      "  fun ref pong(): U8\n"
      "class BoxNamed[X: Named val]\n"
      "  new iso create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun ref pong(): U8 => 2\n"
      "class Foo\n"
      "  new iso create() => None\n"
      "  fun ping(): U8 => 3\n"
      "  fun ref pong(): U8 => 4\n"
      "interface val I1[T: Any val]\n"
      "  fun take(x: (H1 val, T)): U8\n"
      "interface val I2[T: Any val]\n"
      "  fun take(x: (H2 ref, T)): U8\n"
      "primitive P1[T: Any val] is I1[T]\n"
      "  fun take(x: (H1 val, T)): U8 => x._1.ping()\n"
      "primitive P2[T: Any val] is I2[T]\n"
      "  fun take(x: (H2 ref, T)): U8 => x._1.pong()\n"
      "class G[A: Any val, B: Any val]\n"
      "  fun f(r: (I1[A] | I2[A]), a: A): U8 =>\n"
      "    r.take(iftype A <: N then (BoxNamed[A], N) else (Foo, a) end)\n"
      "  fun g(r: (I1[A] | I2[A]), a: A): U8 =>\n"
      "    r.take(iftype A <: N then\n"
      "      iftype B <: Named val then (BoxNamed[B], N)\n"
      "      else (Foo, a) end\n"
      "    else (Foo, a) end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[N, N].f(P1[N], N)\n"
      "    G[U16, N].f(P2[U16], 1)\n"
      "    G[N, N].g(P2[N], N)\n"
      "    G[N, U8].g(P1[N], N)\n";
    TearDown();
    SetUp();
    TEST_COMPILE(src);
  }

  // The iftype in `f` has no valid type of its own. In `g`, only the inner
  // iftype has a branch whose type isn't valid outside it. The types that the
  // members take combine into one tuple type with `val`. With `ref` they don't,
  // because no value has both capabilities.
  const char* const caps[] = { "val", "ref" };
  const char* const nested_orders[] = { "(I1[A] | I2[A])", "(I2[A] | I1[A])" };

  for(const char* cap : caps)
  {
    for(const char* recv : nested_orders)
    {
      SCOPED_TRACE(std::string(recv) + " " + cap);
      std::string ref = (strcmp(cap, "ref") == 0) ? "ref " : "";
      std::string src = std::string(
        "trait val Named\n"
        "primitive N is Named\n"
        "interface val H1\n"
        "  fun ping(): U8\n"
        "interface ") + cap + " H2\n"
        "  fun " + ref + "pong(): U8\n"
        "class Cell[X: Any val]\n"
        "class BoxNamed[X: Named val]\n"
        "  new iso create() => None\n"
        "  fun ping(): U8 => 1\n"
        "  fun " + ref + "pong(): U8 => 2\n"
        "class Foo\n"
        "  new iso create() => None\n"
        "  fun ping(): U8 => 3\n"
        "  fun " + ref + "pong(): U8 => 4\n"
        "interface val I1[T: Any val]\n"
        "  fun take(x: (H1 val, Cell[T] val)): U8\n"
        "interface val I2[T: Any val]\n"
        "  fun take(x: (H2 " + cap + ", Cell[T] val)): U8\n"
        "primitive P1[T: Any val] is I1[T]\n"
        "  fun take(x: (H1 val, Cell[T] val)): U8 => x._1.ping()\n"
        "primitive P2[T: Any val] is I2[T]\n"
        "  fun take(x: (H2 " + cap + ", Cell[T] val)): U8 => x._1.pong()\n"
        "class G[A: Any val, B: Any val]\n"
        "  fun f(r: " + recv + ", c: Cell[A] val): U8 =>\n"
        "    r.take(iftype A <: Named val then\n"
        "      (BoxNamed[A], recover Cell[A] end)\n"
        "    else (Foo, c) end)\n"
        "  fun g(r: " + recv + ", c: Cell[A] val): U8 =>\n"
        "    r.take(iftype A <: Named val then\n"
        "      iftype B <: Named val then (BoxNamed[B], recover Cell[A] end)\n"
        "      else (Foo, c) end\n"
        "    else (Foo, c) end)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let c = recover val Cell[N] end\n"
        "    let d = recover val Cell[U8] end\n"
        "    G[N, N].f(P1[N], c)\n"
        "    G[U8, N].f(P2[U8], d)\n"
        "    G[N, N].g(P2[N], c)\n"
        "    G[N, U8].g(P1[N], c)\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(IftypeTest, InvalidIntersectionTakesBranchesWithoutCombinedType)
{
  // The compiler reports an intersection that isn't valid, wherever the value
  // of an iftype goes. The iftype has no valid type of its own.
  const char* const branches[] =
  {
    "iftype A <: Named val then recover BoxNamed[A] end\n"
    "      else recover Foo end end",
    "iftype A <: Named val then recover Pointer[U8] end\n"
    "      else recover Pointer[U16] end end"
  };
  const char* const uses[] =
  {
    "  fun f() => let x: (H1 val & H2 ref) = @@",
    "  var x: (H1 val & H2 ref)\n"
    "  new create(y: (H1 val & H2 ref)) => x = y\n"
    "  fun ref f() => x = @@",
    "  fun f() => [as (H1 val & H2 ref): @@]",
    "  fun f(x: (H1 val & H2 ref) = @@) => None",
    "  fun f() => {()(x: (H1 val & H2 ref) = @@) => None }",
    "  fun f() => @foo(@@)",
    "  fun f(): (H1 val & H2 ref) => @@",
    "  fun take(x: (H1 val & H2 ref)) => None\n"
    "  fun f() => take(@@)",
    "  fun take(x: (H1 val & H2 ref)) => None\n"
    "  fun f() => this~take(@@)()"
  };

  for(const char* use : uses)
  {
    for(const char* branch : branches)
    {
      SCOPED_TRACE(std::string(use) + " " + branch);
      std::string body = use;
      body.replace(body.find("@@"), 2, branch);
      std::string src = std::string(
        "use @foo[None](x: (H1 val & H2 ref))\n"
        "trait val Named\n"
        "interface val H1\n"
        "  fun ping(): U8\n"
        "interface ref H2\n"
        "  fun ref pong(): U8\n"
        "class BoxNamed[X: Named val]\n"
        "  new create() => None\n"
        "  fun ping(): U8 => 1\n"
        "  fun ref pong(): U8 => 2\n"
        "class Foo\n"
        "  new create() => None\n"
        "  fun ping(): U8 => 3\n"
        "  fun ref pong(): U8 => 4\n"
        "class G[A: Any val]\n") + body + "\n";
      TearDown();
      SetUp();
      DO(test_error(src.c_str(), "ir"));
      errormsg_t* e = errors_get_first(opt.check.errors);
      ASSERT_NE((errormsg_t*)NULL, e);
      EXPECT_TRUE(strstr(e->msg,
        "can't be members of the same intersection type") != NULL) << e->msg;
    }
  }
}


TEST_F(IftypeTest, UnionPartialApplicationStoresCombinedParam)
{
  // The lambda can't store the argument with its own type, because a Box1[X]
  // isn't valid outside the iftype. It uses the type that fits both methods.
  const char* const decls =
    "interface H1\n  fun h1()\n"
    "interface H2\n  fun h2()\n"
    "interface Named\n  fun name()\n"
    "class Foo\n"
    "  new create() => None\n"
    "  fun h1() => None\n  fun h2() => None\n"
    "class Box1[Z: Named val]\n"
    "  new create() => None\n"
    "  fun h1() => None\n  fun h2() => None\n";
  const char* const val_arg = "iftype X <: Named val then "
    "recover val Box1[X] end else recover val Foo end end";
  const char* const ref_arg =
    "iftype X <: Named val then Box1[X] else Foo end";

  // `apply` is the type of the lambda.
  static const struct
  {
    const char* a;
    const char* b;
    bool is_val;
    const char* apply;
    const char* error;
  } cases[] =
  {
    {"H1 val", "H2 box", true, "{box(U8)}", NULL},
    {"(H1 val | U8)", "(H2 box | U8)", true, "{box(U8)}", NULL},

    // A box lambda can't pass on a ref that it stores.
    {"H1 ref", "H2 box", false, "{ref(U8)}", NULL},
    {"H1 ref", "H2 box", false, "{box(U8)}",
      "right side must be a subtype of left side"}
  };

  for(const auto& c : cases)
  {
    for(const char* type : {"(A | B)", "(B | A)"})
    {
      for(bool generic : {false, true})
      {
        std::string method = std::string("  fun f") +
          (generic ? "[T: Any val]" : "");
        std::string src = std::string(decls) +
          "class A\n" + method + "(x: " + c.a + ", n: U8) => None\n"
          "class B\n" + method + "(x: " + c.b + ", n: U8) => None\n"
          "primitive Q\n"
          "  fun q[X: Any #any](x: " + type + ") =>\n"
          "    let g: " + c.apply + " = x~f" + (generic ? "[U16]" : "") + "(" +
          (c.is_val ? val_arg : ref_arg) + ")\n";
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
  }

  // The stored type names the `this` of the method around the lambda.
  TearDown();
  SetUp();
  std::string src = std::string(decls) +
    "class A[T]\n  fun f(x: (H1 val, Array[T] box), n: U8) => None\n"
    "class B[T]\n  fun f(x: (H2 box, Array[T] box), n: U8) => None\n"
    "class W\n"
    "  let foo: Foo = Foo\n"
    "  fun go[X: Any #any](x: (A[this->Foo ref] | B[this->Foo ref])) =>\n"
    "    let g: {box(U8)} = x~f(iftype X <: Named val then\n"
    "      (recover val Box1[X] end, [foo])\n"
    "    else\n"
    "      (recover val Foo end, [foo])\n"
    "    end)\n";
  DO(test_compile(src.c_str(), "verify"));

  // The lambda's class can't name A[X]. That's the only error.
  TearDown();
  SetUp();
  src = std::string(decls) +
    "class A[Z: Named val]\n"
    "  new create() => None\n"
    "  fun f(x: H1 val, n: U8) => None\n"
    "class B\n"
    "  new create() => None\n"
    "  fun f(x: H2 box, n: U8) => None\n"
    "primitive Q\n"
    "  fun q[X: Any val, Y: Any val]() =>\n"
    "    iftype X <: Named val then\n"
    "      let x: (A[X] | B) = B\n"
    "      let g = x~f(iftype Y <: Named val then\n"
    "        recover val Box1[Y] end else recover val Foo end end)\n"
    "    end\n";
  const char* errs[] = {"this value can't be captured", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));
}

TEST_F(IftypeTest, UnionPartialApplicationCantStoreUncombinableParam)
{
  // The value needs a field with the type of the parameter, and the types that
  // the members take can't be combined into a valid one.
  const char* const error =
    "the partial application can't store this argument with its own type, and "
    "the types that the union's members take for this parameter can't be "
    "combined into one type to store it as";
  const char* const orders[] = { "(I1 | I2[T])", "(I2[T] | I1)" };

  for(const char* recv : orders)
  {
    SCOPED_TRACE(recv);
    std::string decls = std::string(
      "trait val Named\n"
      "interface val H1\n"
      "  fun ping(): U8\n"
      "interface val H2\n"
      "  fun pong(): U8\n"
      "class BoxNamed[X: Named val]\n"
      "  new val create() => None\n"
      "  fun ping(): U8 => 1\n"
      "  fun pong(): U8 => 2\n"
      "class Foo\n"
      "  new val create() => None\n"
      "  fun ping(): U8 => 3\n"
      "  fun pong(): U8 => 4\n"
      "interface val I1\n"
      "  fun take(x: H1 val)\n"
      "interface val I2[T: Any val]\n"
      "  fun take(x: (T | H2 val))\n"
      "class G[A: Any val, T: Any val]\n"
      "  fun f(r: ") + recv + ", p: Foo val) =>\n";

    // The type of the iftype isn't valid outside its branches.
    TEST_ERROR_FRAME((decls +
      "    r~take(iftype A <: Named val then BoxNamed[A] else p end)()\n")
        .c_str(), error, "this takes H1 val");
    EXPECT_EQ(errors_get_count(opt.check.errors), (size_t)1);
    TEST_ERROR_FRAME((decls +
      "    r~take(iftype A <: Named val then BoxNamed[A] else p end)()\n")
        .c_str(), error, "this takes (T val | H2 val)");

    // The lambda's class is outside the iftype, where the value has no type of
    // its own.
    TEST_ERROR_FRAME((decls +
      "    iftype T <: Named val then r~take(BoxNamed[T])() end\n").c_str(),
      error, "this takes H1 val");
    EXPECT_EQ(errors_get_count(opt.check.errors), (size_t)1);

    // A value with a type of its own needs no field with the type of the
    // parameter.
    TearDown();
    SetUp();
    TEST_COMPILE((decls +
      "    r~take(p)()\n"
      "    iftype T <: Named val then r~take(p)() end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str());
  }
}


TEST_F(IftypeTest, MethodGuardCapabilitySetsWithBaseType)
{
  const char* src =
    "class Foo\n"
    "  fun box read(): U8 => 1\n"
    "primitive NeedRead[A: Any #read]\n"
    "primitive NeedSend[A: Any #send]\n"
    "primitive NeedSendStar[A: Any #send*]\n"
    "primitive NeedShare[A: Any #share]\n"
    "primitive NeedAlias[A: Any #alias]\n"
    "primitive NeedAny[A: Any #any]\n"
    "primitive NeedAnyStar[A: Any #any*]\n"
    "primitive P\n"
    "  fun r[A: Any #any](x: A): U8 iftype A <: Foo #read =>\n"
    "    NeedRead[A]; x.read()\n"
    "  fun r[A: Any #any](x: A): U8 => 0\n"
    "  fun s[A: Any #any*](): U8 iftype A <: Any #send => NeedSend[A]; 1\n"
    "  fun s[A: Any #any*](): U8 => 0\n"
    "  fun ss[A: Any #any*](): U8 iftype A <: Any #send* =>\n"
    "    NeedSendStar[A]; 1\n"
    "  fun ss[A: Any #any*](): U8 => 0\n"
    "  fun sh[A: Any #any](x: A): U8 iftype A <: Any #share =>\n"
    "    NeedShare[A]; let pair: (A, A) = (x, x); 1\n"
    "  fun sh[A: Any #any](x: A): U8 => 0\n"
    "  fun al[A: Any #any](x: A): U8 iftype A <: Any #alias =>\n"
    "    NeedAlias[A]; let pair: (A, A) = (x, x); 1\n"
    "  fun al[A: Any #any](x: A): U8 => 0\n"
    "  fun an[A: Any #any*](): U8 iftype A <: Any #any => NeedAny[A]; 1\n"
    "  fun an[A: Any #any*](): U8 => 0\n"
    "  fun ans[A: Any #any*](): U8 iftype A <: Any #any* => NeedAnyStar[A]; 1\n"
    "  fun ans[A: Any #any*](): U8 => 0\n"
    "  fun se[A: Any #any*](): U8 iftype A <: Any #send^ =>\n"
    "    NeedSendStar[A]; 1\n"
    "  fun se[A: Any #any*](): U8 => 0\n"
    "  fun ae[A: Any #any*](): U8 iftype A <: Any #any^ => NeedAnyStar[A]; 1\n"
    "  fun ae[A: Any #any*](): U8 => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.r[Foo ref](Foo)\n"
    "    P.s[Foo val]()\n"
    "    P.ss[Foo iso^]()\n"
    "    P.sh[U8](1)\n"
    "    P.al[Foo box](Foo)\n"
    "    P.an[Foo trn]()\n"
    "    P.ans[Foo trn^]()\n"
    "    P.se[Foo iso^]()\n"
    "    P.ae[Foo trn^]()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, MethodGuardCapabilitySetNarrowingRejectsWiderUse)
{
  const char* read_not_share =
    "primitive NeedShare[A: Any #share]\n"
    "primitive P\n"
    "  fun f[A: Any #any]() iftype A <: Any #read => NeedShare[A]\n"
    "  fun f[A: Any #any]() => None\n";

  TEST_ERROR(read_not_share, "type argument is outside its constraint");

  TearDown();
  SetUp();
  const char* mod_alias_not_share =
    "class Foo\n"
    "primitive NeedShare[A: Any #share]\n"
    "primitive P\n"
    "  fun f[A: Foo #any]() iftype A! <: Foo #share => NeedShare[A]\n"
    "  fun f[A: Foo #any]() => None\n";

  TEST_ERROR(mod_alias_not_share, "type argument is outside its constraint");

  TearDown();
  SetUp();
  const char* mod_eph_not_share =
    "class Foo\n"
    "primitive NeedShare[A: Any #share]\n"
    "primitive P\n"
    "  fun f[A: Foo #any]() iftype A^ <: Foo #send^ => NeedShare[A]\n"
    "  fun f[A: Foo #any]() => None\n";

  TEST_ERROR(mod_eph_not_share, "type argument is outside its constraint");

  TearDown();
  SetUp();
  const char* send_eph_not_plain_send =
    "primitive NeedSend[A: Any #send]\n"
    "primitive P\n"
    "  fun f[A: Any #any*]() iftype A <: Any #send^ => NeedSend[A]\n"
    "  fun f[A: Any #any*]() => None\n";

  TEST_ERROR(send_eph_not_plain_send,
    "type argument is outside its constraint");

  // Narrowing `A!` against a top type must not produce a union of
  // single-capability types, which excludes mixed-capability tuples.
  TearDown();
  SetUp();
  const char* top_type_aliased_interface_exploit =
    "interface I[X: (Any trn | Any ref | Any val | Any box)]\n"
    "  fun call(): String\n"
    "class val C[X: Any #any]\n"
    "  fun call(): Any tag => U64(0)\n"
    "  fun call(): String\n"
    "    iftype X <: (Any trn | Any ref | Any val | Any box) => \"ok\"\n"
    "primitive P\n"
    "  fun f[A: Any #any](): String iftype A! <: Any #read =>\n"
    "    let i: I[A] val = C[A]\n"
    "    i.call()\n"
    "  fun f[A: Any #any](): String => \"\"\n";
  const char* exploit_errors[] = {
    "type argument is outside its constraint",
    "right side must be a subtype of left side",
    NULL
  };
  DO(test_expected_errors(top_type_aliased_interface_exploit, "ir",
    exploit_errors));

  const char* top_type_aliased_soundness[] =
  {
    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A: #any]() iftype A! <: #read => NeedUnion[A]\n"
    "  fun f[A: #any]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any box)]\n"
    "primitive P\n"
    "  fun f[A: Any #any]() iftype A! <: Any box => NeedUnion[A]\n"
    "  fun f[A: Any #any]() => None\n",

    "primitive NeedUnion[X: (Any iso | Any tag)]\n"
    "primitive P\n"
    "  fun f[A: Any #any]() iftype A! <: Any tag => NeedUnion[A]\n"
    "  fun f[A: Any #any]() => None\n",

    "interface Empty\n"
    "primitive NeedUnion[X: (Empty trn | Empty ref | Empty val | Empty box)]\n"
    "primitive P\n"
    "  fun f[A: Empty #any]() iftype A! <: Empty #read => NeedUnion[A]\n"
    "  fun f[A: Empty #any]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A]() iftype A! <: Any #read => NeedUnion[A]\n"
    "  fun f[A]() => None\n",

    "class Foo\n"
    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A: (Foo #any | Any #any)]() iftype A! <: Any #read =>\n"
    "    NeedUnion[A]\n"
    "  fun f[A: (Foo #any | Any #any)]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A: (Any #any & #any)]() iftype A! <: Any #read => NeedUnion[A]\n"
    "  fun f[A: (Any #any & #any)]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A: Any #any]() iftype A! <: Any #alias and A! <: Any #read =>\n"
    "    NeedUnion[A]\n"
    "  fun f[A: Any #any]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[B: Any #any, A: B]() iftype A! <: Any #read => NeedUnion[A]\n"
    "  fun f[B: Any #any, A: B]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[B, A: B]() iftype A! <: Any #read => NeedUnion[A]\n"
    "  fun f[B, A: B]() => None\n",

    "type MyAny is Any\n"
    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A: MyAny #any]() iftype A! <: Any #read => NeedUnion[A]\n"
    "  fun f[A: MyAny #any]() => None\n",

    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "primitive P\n"
    "  fun f[A: Any #any]() => iftype A! <: Any #read then NeedUnion[A] end\n"
  };

  for(const char* src : top_type_aliased_soundness)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "type argument is outside its constraint");
  }

  TearDown();
  SetUp();
  const char* aliased_any_tag_still_narrows_to_send =
    "primitive NeedSend[A: Any #send]\n"
    "primitive NeedUnion[X: (Any trn | Any ref | Any val | Any box)]\n"
    "class Foo\n"
    "class Bar\n"
    "class Baz\n"
    "type Or[X: Any #any, Y: Any #any] is (X | Y)\n"
    "primitive P\n"
    "  fun tag_send[A: Any #any](): U8 iftype A! <: Any tag =>\n"
    "    NeedSend[A]; 1\n"
    "  fun tag_send[A: Any #any](): U8 => 0\n"
    "  fun non_tuple_nom[A: Foo #any](): U8 iftype A! <: Any #read =>\n"
    "    NeedUnion[A]; 1\n"
    "  fun non_tuple_nom[A: Foo #any](): U8 => 0\n"
    "  fun non_tuple_union[A: (Foo #any | Bar #any)](): U8\n"
    "    iftype A! <: Any #read => NeedUnion[A]; 1\n"
    "  fun non_tuple_union[A: (Foo #any | Bar #any)](): U8 => 0\n"
    "  fun non_tuple_isect[A: (Foo #any & Any #any)](): U8\n"
    "    iftype A! <: Any #read => NeedUnion[A]; 1\n"
    "  fun non_tuple_isect[A: (Foo #any & Any #any)](): U8 => 0\n"
    "  fun non_tuple_tp[B: Foo #any, A: B](): U8 iftype A! <: Any #read =>\n"
    "    NeedUnion[A]; 1\n"
    "  fun non_tuple_tp[B: Foo #any, A: B](): U8 => 0\n"
    "  fun non_tuple_nested_alias[A: Or[Foo trn, Or[Bar trn, Baz trn]]]():\n"
    "    U8 iftype A! <: Any #read => NeedUnion[A]; 1\n"
    "  fun non_tuple_nested_alias[A: Or[Foo trn, Or[Bar trn, Baz trn]]]():\n"
    "    U8 => 0\n"
    "  fun non_tuple_dup_alias[\n"
    "    A: Or[Or[Foo trn, Bar trn], Or[Foo trn, Bar trn]]]():\n"
    "    U8 iftype A! <: Any #read => NeedUnion[A]; 1\n"
    "  fun non_tuple_dup_alias[\n"
    "    A: Or[Or[Foo trn, Bar trn], Or[Foo trn, Bar trn]]]():\n"
    "    U8 => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.tag_send[(String iso, String tag)]()\n"
    "    P.non_tuple_nom[Foo trn]()\n"
    "    P.non_tuple_union[Bar val]()\n"
    "    P.non_tuple_isect[Foo ref]()\n"
    "    P.non_tuple_tp[Foo box, Foo box]()\n"
    "    P.non_tuple_nested_alias[Baz trn]()\n"
    "    P.non_tuple_dup_alias[Foo trn]()\n";
  TEST_COMPILE(aliased_any_tag_still_narrows_to_send);
}


TEST_F(IftypeTest, MethodGuardCapabilitySetsCompoundAndModifiedForms)
{
  const char* src =
    "class Foo\n"
    "  fun box read(): U8 => 1\n"
    "primitive NeedVal[A: Any val]\n"
    "primitive NeedRead[A: Any #read]\n"
    "primitive NeedSend[A: Any #send]\n"
    "primitive NeedBareSend[A: #send]\n"
    "primitive NeedSendStar[A: #send*]\n"
    "type MyFoo is Foo\n"
    "type Id[X: Any #any] is X\n"
    "class GenericHolder[A: Any #any]\n"
    "  fun f(): U8 iftype A <: Any #read => NeedRead[A]; 1\n"
    "  fun f(): U8 => 0\n"
    "primitive P\n"
    "  fun and_val[A: Any #any](x: A): Any val\n"
    "    iftype A <: Any #read and A <: Any #send =>\n"
    "    NeedVal[A]; x\n"
    "  fun and_val[A: Any #any](x: A): Any val => None\n"
    "  fun or_sets[A: Any #any](x: A): U8\n"
    "    iftype A <: Foo #read or A <: Foo #send => 1\n"
    "  fun or_sets[A: Any #any](x: A): U8 => 0\n"
    "  fun or_modified[A: Foo #any*](): U8\n"
    "    iftype A! <: Foo #read or A^ <: Foo #send^ => 1\n"
    "  fun or_modified[A: Foo #any*](): U8 => 0\n"
    "  fun or_bare_modified[A: #any*](): U8\n"
    "    iftype A! <: #share or A <: #read => 1\n"
    "  fun or_bare_modified[A: #any*](): U8 => 0\n"
    "  fun tuple_guard[A: Any #any, B: #any*](): U8\n"
    "    iftype (A, B) <: (Any #read, #send*) =>\n"
    "    NeedRead[A]; NeedSendStar[B]; 1\n"
    "  fun tuple_guard[A: Any #any, B: #any*](): U8 => 0\n"
    "  fun mod_alias[A: Foo #any](): U8 iftype A! <: Foo #share =>\n"
    "    NeedSend[A]; 1\n"
    "  fun mod_alias[A: Foo #any](): U8 => 0\n"
    "  fun mod_eph[A: #any](): U8 iftype A^ <: #send^ =>\n"
    "    NeedBareSend[A]; 1\n"
    "  fun mod_eph[A: #any](): U8 => 0\n"
    "  fun mod_alias_typearg[A: Any #any, B: Any #any](): U8\n"
    "    iftype A! <: Box[Id[B] val] ref => 1\n"
    "  fun mod_alias_typearg[A: Any #any, B: Any #any](): U8 => 0\n"
    "  fun with_alias[A: Any #any](x: A): U8 iftype A <: MyFoo #read =>\n"
    "    x.read()\n"
    "  fun with_alias[A: Any #any](x: A): U8 => 0\n"
    "  fun lambda_cap[A: Any #any](): U8 iftype A <: {(): None} #read => 1\n"
    "  fun lambda_cap[A: Any #any](): U8 => 0\n"
    "  fun lambda_tp_constraint[A: Any #any](): U8\n"
    "    iftype A <: {[B: #read](B): None} val => 1\n"
    "  fun lambda_tp_constraint[A: Any #any](): U8 => 0\n"
    "trait Tr[A: Any #any, B: Any #any]\n"
    "  fun f(): U8 iftype A <: Foo #read or A <: B => 1\n"
    "  fun f(): U8 => 0\n"
    "class InheritedOr is Tr[U8, String val]\n"
    "  fun g(): U8 => f()\n"
    "class InheritedOrMatch is Tr[Foo ref, String val]\n"
    "  fun g(): U8 => f()\n"
    "class Box[X: Any #any]\n"
    "class WithArrows\n"
    "  fun box in_typearg[A: Any #any](): U8\n"
    "    iftype A <: Box[this->String] ref => 1\n"
    "  fun box in_typearg[A: Any #any](): U8 => 0\n"
    "  fun box in_lambda[A: Any #any](): U8\n"
    "    iftype A <: {(this->String)} val => 1\n"
    "  fun box in_lambda[A: Any #any](): U8 => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    GenericHolder[Foo val].f()\n"
    "    P.and_val[U8](1)\n"
    "    P.or_sets[Foo ref](Foo)\n"
    "    P.or_modified[Foo iso^]()\n"
    "    P.or_bare_modified[Foo tag]()\n"
    "    P.tuple_guard[Foo box, Foo iso^]()\n"
    "    P.mod_alias[Foo iso]()\n"
    "    P.mod_eph[Foo iso]()\n"
    "    P.mod_alias_typearg[Box[Foo val] ref, Foo ref]()\n"
    "    P.with_alias[Foo ref](Foo)\n"
    "    P.lambda_cap[U8]()\n"
    "    P.lambda_cap[{(): None} ref]()\n"
    "    P.lambda_tp_constraint[U8]()\n"
    "    P.lambda_tp_constraint[{[B: #read](B): None} val]()\n"
    "    InheritedOr.g()\n"
    "    InheritedOrMatch.g()\n"
    "    WithArrows.in_typearg[Box[String val] ref]()\n"
    "    WithArrows.in_lambda[U8]()\n"
    "    WithArrows.in_lambda[{(String box)} val]()\n";

  TEST_COMPILE(src);
}


TEST_F(IftypeTest, MethodGuardCapabilitySetShadowingAndOverrides)
{
  const char* shadow_err =
    "specialization is unreachable because a previous guard matches all the "
    "same types";

  const char* shadowed =
    "primitive P\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any val => 2\n"
    "  fun f[A: Any #any](): U8 => 3\n";
  TEST_ERROR(shadowed, shadow_err);

  TearDown();
  SetUp();
  const char* concrete_union_shadows =
    "class C\n"
    "primitive P\n"
    "  fun f[A: C #any](): U8 iftype A <: (C ref | C val | C box) => 1\n"
    "  fun f[A: C #any](): U8 iftype A <: C #read => 2\n"
    "  fun f[A: C #any](): U8 => 3\n";
  TEST_ERROR(concrete_union_shadows, shadow_err);

  TearDown();
  SetUp();
  const char* capset_shadows_union =
    "class C\n"
    "primitive P\n"
    "  fun f[A: Any #any](): U8 iftype A <: C #read => 1\n"
    "  fun f[A: Any #any](): U8 iftype A <: (C ref | C val | C box) => 2\n"
    "  fun f[A: Any #any](): U8 => 3\n";
  TEST_ERROR(capset_shadows_union, shadow_err);

  TearDown();
  SetUp();
  const char* bare_lambda_and_bare_capset_shadows =
    "primitive P\n"
    "  fun f[A: #any](): U8 iftype A <: @{(): None} and A <: #share => 1\n"
    "  fun f[A: #any](): U8 iftype A <: @{(): None} => 2\n"
    "  fun f[A: #any](): U8 => 3\n";
  TEST_ERROR(bare_lambda_and_bare_capset_shadows, shadow_err);

  TearDown();
  SetUp();
  const char* bare_lambda_and_any_share_not_shadowed =
    "primitive P\n"
    "  fun f[A: #any](): U8 iftype A <: @{(): None} and A <: Any #share => 1\n"
    "  fun f[A: #any](): U8 iftype A <: @{(): None} => 2\n"
    "  fun f[A: #any](): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  TEST_COMPILE(bare_lambda_and_any_share_not_shadowed);

  TearDown();
  SetUp();
  const char* bare_share_shadows_any_share =
    "primitive P\n"
    "  fun f[A: #any](): U8 iftype A <: #share => 1\n"
    "  fun f[A: #any](): U8 iftype A <: Any #share => 2\n"
    "  fun f[A: #any](): U8 => 3\n";
  TEST_ERROR(bare_share_shadows_any_share, shadow_err);

  TearDown();
  SetUp();
  const char* any_share_does_not_shadow_bare_share =
    "primitive P\n"
    "  fun f[A: #any](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A: #any](): U8 iftype A <: #share => 2\n"
    "  fun f[A: #any](): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  TEST_COMPILE(any_share_does_not_shadow_bare_share);

  TearDown();
  SetUp();
  const char* open_bare_lambda_share_not_refuted =
    "interface H\n"
    "  fun f[T: #any, U: #any, B: @{(T): None}, A: @{(U): None}](): Any tag\n"
    "  fun f[T: #any, U: #any, B: @{(T): None}, A: @{(U): None}](): U8\n"
    "    iftype A <: (#share & B)\n"
    "class K\n"
    "  fun f[T: #any, U: #any, B: @{(T): None}, A: @{(U): None}](): Any tag\n"
    "  =>\n"
    "    \"no\"\n"
    "actor Main\n"
    "  new create(env: Env) => let h: H val = K\n";
  TEST_ERROR(open_bare_lambda_share_not_refuted,
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  const char* open_bare_lambda_any_share_refuted =
    "interface H\n"
    "  fun f[T: #any, U: #any, B: @{(T): None}, A: @{(U): None}](): Any tag\n"
    "  fun f[T: #any, U: #any, B: @{(T): None}, A: @{(U): None}](): U8\n"
    "    iftype A <: (Any #share & B)\n"
    "class K\n"
    "  fun f[T: #any, U: #any, B: @{(T): None}, A: @{(U): None}](): Any tag\n"
    "  =>\n"
    "    \"no\"\n"
    "actor Main\n"
    "  new create(env: Env) => let h: H val = K\n";
  TEST_COMPILE(open_bare_lambda_any_share_refuted);

  const char* open_bare_vs_unconstrained_tp[] =
  {
    "interface H\n"
    "  fun f[X, U: #any, A: @{(U): None}](): Any tag\n"
    "  fun f[X, U: #any, A: @{(U): None}](): U8 iftype A <: X\n"
    "class K\n"
    "  fun f[X, U: #any, A: @{(U): None}](): Any tag => \"no\"\n"
    "actor Main\n"
    "  new create(env: Env) => let h: H val = K\n",

    "interface H\n"
    "  fun f[X: #any, T: #any, U: #any, B: @{(T): None}, A: @{(U): None}]():\n"
    "    Any tag\n"
    "  fun f[X: #any, T: #any, U: #any, B: @{(T): None}, A: @{(U): None}]():\n"
    "    U8 iftype A <: (X & B)\n"
    "class K\n"
    "  fun f[X: #any, T: #any, U: #any, B: @{(T): None}, A: @{(U): None}]():\n"
    "    Any tag => \"no\"\n"
    "actor Main\n"
    "  new create(env: Env) => let h: H val = K\n"
  };

  for(const char* src : open_bare_vs_unconstrained_tp)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "right side must be a subtype of left side");
  }

  // (Any ref | Any val | Any box) does not shadow Any #read because
  // mixed-capability tuples match Any #read but not any union member.
  TearDown();
  SetUp();
  const char* empty_iface_union_not_shadowed =
    "primitive P\n"
    "  fun f[A: Any #any](): U8\n"
    "    iftype A <: (Any ref | Any val | Any box) => 1\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any #read => 2\n"
    "  fun f[A: Any #any](): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  TEST_COMPILE(empty_iface_union_not_shadowed);

  TearDown();
  SetUp();
  const char* reachable_order =
    "primitive P\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any val => 1\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any #share => 2\n"
    "  fun f[A: Any #any](): U8 => 3\n"
    "  fun g[A: #any*](): U8 iftype A <: #send => 1\n"
    "  fun g[A: #any*](): U8 iftype A <: #send* => 2\n"
    "  fun g[A: #any*](): U8 => 3\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  TEST_COMPILE(reachable_order);

  TearDown();
  SetUp();
  const char* valid_trait_override =
    "trait T\n"
    "  fun f[A: Any #any*](): Any tag\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send\n"
    "  fun g[A: #any*](): Any tag\n"
    "  fun g[A: #any*](): U8 iftype A <: #send\n"
    "class Good is T\n"
    "  fun f[A: Any #any*](): Any tag => None\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send* => 1\n"
    "  fun g[A: #any*](): Any tag => None\n"
    "  fun g[A: #any*](): U8 iftype A <: #send* => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T val = Good\n"
    "    t.f[U8]()\n"
    "    t.g[U8]()\n";
  TEST_COMPILE(valid_trait_override);

  const char* invalid_overrides[] =
  {
    "trait T\n"
    "  fun f[A: Any #any*](): Any tag\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send*\n"
    "class Bad is T\n"
    "  fun f[A: Any #any*](): Any tag => None\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send => 1\n"
    "  fun f[A: Any #any*](): String iftype A <: Any #any* => \"a\"\n",

    "trait T\n"
    "  fun f[A: #any*](): Any tag\n"
    "  fun f[A: #any*](): U8 iftype A <: #send*\n"
    "class Bad is T\n"
    "  fun f[A: #any*](): Any tag => None\n"
    "  fun f[A: #any*](): U8 iftype A <: #send => 1\n"
    "  fun f[A: #any*](): String iftype A <: #any* => \"a\"\n",

    "trait T\n"
    "  fun f[A: #any](): Any tag\n"
    "  fun f[A: #any](): U8 iftype A <: #share\n"
    "class Bad is T\n"
    "  fun f[A: #any](): Any tag => None\n"
    "  fun f[A: #any](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A: #any](): String iftype A <: #any => \"a\"\n"
  };

  for(const char* src : invalid_overrides)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERROR(src, "type does not implement its provides list");
  }
}


TEST_F(IftypeTest, MethodGuardCapabilitySetInterfaceNotIndeterminate)
{
  // Each case has a witness (Any iso^, Any trn^, C iso^, a struct tuple, or a
  // mixed-capability tuple) where H.f returns U8 and K.f returns String.
  const char* cases[] =
  {
    "interface H\n"
    "  fun f[A: Any #any*](): Any tag\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send*\n"
    "class K\n"
    "  fun f[A: Any #any*](): Any tag => None\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send => 1\n"
    "  fun f[A: Any #any*](): String iftype A <: Any #any* => \"a\"\n",

    "interface H\n"
    "  fun f[A: #any*](): Any tag\n"
    "  fun f[A: #any*](): U8 iftype A <: #send*\n"
    "class K\n"
    "  fun f[A: #any*](): Any tag => None\n"
    "  fun f[A: #any*](): U8 iftype A <: #send => 1\n"
    "  fun f[A: #any*](): String iftype A <: #any* => \"a\"\n",

    "interface H\n"
    "  fun f[A: (#any* | None)](): Any tag\n"
    "  fun f[A: (#any* | None)](): U8 iftype A <: #send*\n"
    "class K\n"
    "  fun f[A: (#any* | None)](): Any tag => None\n"
    "  fun f[A: (#any* | None)](): U8 iftype A <: #send => 1\n"
    "  fun f[A: (#any* | None)](): String iftype A <: #any* => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any*](): Any tag\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #any*\n"
    "class K\n"
    "  fun f[A: Any #any*](): Any tag => None\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send* => 1\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #any => 1\n"
    "  fun f[A: Any #any*](): String iftype A <: Any #any* => \"a\"\n",

    "class C\n"
    "interface H\n"
    "  fun f[A: Any #any*](): Any tag\n"
    "  fun f[A: Any #any*](): U8 iftype A <: C #send^\n"
    "class K\n"
    "  fun f[A: Any #any*](): Any tag => None\n"
    "  fun f[A: Any #any*](): U8 iftype A <: C #send => 1\n"
    "  fun f[A: Any #any*](): String iftype A <: Any #any* => \"a\"\n",

    "interface H\n"
    "  fun f[A: #any](): Any tag\n"
    "  fun f[A: #any](): U8 iftype A <: #share\n"
    "class K\n"
    "  fun f[A: #any](): Any tag => None\n"
    "  fun f[A: #any](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A: #any](): String iftype A <: #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: #share](): Any tag\n"
    "  fun f[A: #share](): U8 iftype A <: #share\n"
    "class K\n"
    "  fun f[A: #share](): Any tag => None\n"
    "  fun f[A: #share](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A: #share](): String iftype A <: #share => \"a\"\n",

    "interface H\n"
    "  fun f[A: (#share | None)](): Any tag\n"
    "  fun f[A: (#share | None)](): U8 iftype A <: #share\n"
    "class K\n"
    "  fun f[A: (#share | None)](): Any tag => None\n"
    "  fun f[A: (#share | None)](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A: (#share | None)](): String iftype A <: #share => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any](): Any tag\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any #read\n"
    "class K\n"
    "  fun f[A: Any #any](): Any tag => None\n"
    "  fun f[A: Any #any](): U8\n"
    "    iftype A <: (Any ref | Any val | Any box) => 1\n"
    "  fun f[A: Any #any](): String iftype A <: Any #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: #any](): Any tag\n"
    "  fun f[A: #any](): U8 iftype A <: Any #share\n"
    "class K\n"
    "  fun f[A: #any](): Any tag => None\n"
    "  fun f[A: #any](): U8 iftype A <: (Any val | Any tag) => 1\n"
    "  fun f[A: #any](): String iftype A <: #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: #any](): Any tag\n"
    "  fun f[A: #any](): U8 iftype A <: (Any #share | None)\n"
    "class K\n"
    "  fun f[A: #any](): Any tag => None\n"
    "  fun f[A: #any](): U8 iftype A <: (Any val | Any tag) => 1\n"
    "  fun f[A: #any](): String iftype A <: #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any](): Any tag\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any #alias\n"
    "class K\n"
    "  fun f[A: Any #any](): Any tag => None\n"
    "  fun f[A: Any #any](): U8 iftype A <: (Any #read | Any #send) => 1\n"
    "  fun f[A: Any #any](): String iftype A <: Any #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any*](): Any tag\n"
    "  fun f[A: Any #any*](): U8 iftype A <: Any #send*\n"
    "class K\n"
    "  fun f[A: Any #any*](): Any tag => None\n"
    "  fun f[A: Any #any*](): U8 iftype A <: (Any #send | Any #send^) => 1\n"
    "  fun f[A: Any #any*](): String iftype A <: Any #any* => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any](): Any tag\n"
    "  fun f[A: Any #any](): U8 iftype A <: Any #alias and A <: Any #send\n"
    "class K\n"
    "  fun f[A: Any #any](): Any tag => None\n"
    "  fun f[A: Any #any](): U8 iftype A <: (Any val | Any tag) => 1\n"
    "  fun f[A: Any #any](): String iftype A <: Any #any => \"a\"\n",

    "type MyAny is Any\n"
    "interface H\n"
    "  fun f[A: MyAny #any](): Any tag\n"
    "  fun f[A: MyAny #any](): U8 iftype A <: MyAny #share\n"
    "class K\n"
    "  fun f[A: MyAny #any](): Any tag => None\n"
    "  fun f[A: MyAny #any](): U8 iftype A <: (Any val | Any tag) => 1\n"
    "  fun f[A: MyAny #any](): String iftype A <: MyAny #any => \"a\"\n",

    "interface H\n"
    "  fun f[A](): Any tag\n"
    "  fun f[A](): U8 iftype A <: #share\n"
    "class K\n"
    "  fun f[A](): Any tag => None\n"
    "  fun f[A](): U8 iftype A <: Any #share => 1\n"
    "  fun f[A](): String iftype A <: #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any](): Any tag\n"
    "  fun f[A: Any #any](): U8 iftype A <: (Any #send* | None)\n"
    "class K\n"
    "  fun f[A: Any #any](): Any tag => None\n"
    "  fun f[A: Any #any](): U8\n"
    "    iftype A <: (Any iso | Any val | Any tag) => 1\n"
    "  fun f[A: Any #any](): String iftype A <: Any #any => \"a\"\n",

    "interface H\n"
    "  fun f[A: Any #any](): Any tag\n"
    "  fun f[A: Any #any](): U8 iftype A <: (Any #alias & Any #send)\n"
    "class K\n"
    "  fun f[A: Any #any](): Any tag => None\n"
    "  fun f[A: Any #any](): U8 iftype A <: (Any val | Any tag) => 1\n"
    "  fun f[A: Any #any](): String iftype A <: Any #any => \"a\"\n",

    "interface H\n"
    "  fun f[A](): U8\n"
    "class K\n"
    "  fun f[A](): Any tag => None\n"
    "  fun f[A](): U8 iftype A! <: #read => 1\n"
    "  fun f[A](): U8 iftype A <: #send => 1\n"
  };

  for(const char* decl : cases)
  {
    SCOPED_TRACE(decl);
    std::string decide_src = std::string(decl) +
      "primitive P\n"
      "  fun g[X: Any #any](): U8 => iftype X <: H val then 1 else 2 end\n"
      "actor Main\n"
      "  new create(env: Env) => P.g[K val]()\n";
    TearDown();
    SetUp();
    DO(test_compile(decide_src.c_str(), "reach"));

    std::string reject_src = std::string(decl) +
      "actor Main\n"
      "  new create(env: Env) => let h: H val = K\n";
    TearDown();
    SetUp();
    TEST_ERROR(reject_src.c_str(), "right side must be a subtype of left side");
  }
}


TEST_F(IftypeTest, MethodGuardCapabilitySetInvalidContexts)
{
  const char* cap_err =
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard";
  const char* arrow_err = "arrow types can't be used as type constraints";

  struct
  {
    const char* name;
    const char* src;
    const char* err;
    const char* pass;
  } const cases[] =
  {
    {"SubjectWithCapSet",
     "primitive P\n"
     "  fun f[A: Any #any]() iftype A #read <: Any #read => None\n"
     "  fun f[A: Any #any]() => None\n",
     cap_err, "syntax"},
    {"BareCapSetSubject",
     "primitive P\n"
     "  fun f[A: Any #any]() iftype #read <: Any #read => None\n"
     "  fun f[A: Any #any]() => None\n",
     cap_err, "syntax"},
    {"NominalTypeArgInGuard",
     "class Box[X: Any #any]\n"
     "primitive P\n"
     "  fun f[A: Any #any]() iftype A <: Box[Any #read] ref => None\n"
     "  fun f[A: Any #any]() => None\n",
     cap_err, "syntax"},
    {"LambdaParamInGuard",
     "primitive P\n"
     "  fun f[A: Any #any]() iftype A <: {(String #read)} val => None\n"
     "  fun f[A: Any #any]() => None\n",
     cap_err, "syntax"},
    {"LambdaReturnInGuard",
     "primitive P\n"
     "  fun f[A: Any #any]() iftype A <: {(): String #read} val => None\n"
     "  fun f[A: Any #any]() => None\n",
     cap_err, "syntax"},
    {"LambdaDefaultTypeArgInGuard",
     "primitive P\n"
     "  fun f[A: Any #any]()\n"
     "    iftype A <: {[B: Any #read = String #read](B)} val => None\n"
     "  fun f[A: Any #any]() => None\n",
     cap_err, "syntax"},
    {"DirectArrowInSingleGuard",
     "primitive P\n"
     "  fun f[A: Any #any]() iftype A <: box->String => None\n"
     "  fun f[A: Any #any]() => None\n",
     arrow_err, "syntax"},
    {"DirectArrowInAndGuard",
     "primitive P\n"
     "  fun f[A: Any #any, B: Any #any]()\n"
     "    iftype A <: U8 and B <: box->String => None\n"
     "  fun f[A: Any #any, B: Any #any]() => None\n",
     arrow_err, "syntax"},
    {"DirectArrowInOrGuard",
     "primitive P\n"
     "  fun f[A: Any #any]()\n"
     "    iftype A <: U8 or A <: box->String => None\n"
     "  fun f[A: Any #any]() => None\n",
     arrow_err, "syntax"},
    {"DirectArrowInTupleGuard",
     "primitive P\n"
     "  fun f[A: Any #any, B: Any #any]()\n"
     "    iftype (A, B) <: (U8, box->String) => None\n"
     "  fun f[A: Any #any, B: Any #any]() => None\n",
     arrow_err, "syntax"},
    {"TypeParamAliasCapSetInGuard",
     "type Id[X: Any #any] is X\n"
     "primitive P\n"
     "  fun f[A: Any #any, B: Any #any]()\n"
     "    iftype A <: (Id[B] #read | None) => None\n"
     "  fun f[A: Any #any, B: Any #any]() => None\n",
     "can't apply a capability set to an alias to a type parameter", "flatten"},
    {"TypeParamAliasCapSetInModifiedGuard",
     "type Id[X: Any #any] is X\n"
     "primitive P\n"
     "  fun f[A: Any #any, B: Any #any]()\n"
     "    iftype A! <: (Id[B] #read | None) => None\n"
     "  fun f[A: Any #any, B: Any #any]() => None\n",
     "can't apply a capability set to an alias to a type parameter", "flatten"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errors[] = {c.err, NULL};
    DO(test_expected_errors(c.src, c.pass, errors));
  }

  TearDown();
  SetUp();
  const char* tuple_alias =
    "type Tup is (U8, U8)\n"
    "primitive P\n"
    "  fun f[A: Any #any]() iftype A <: Tup #read => None\n"
    "  fun f[A: Any #any]() => None\n";
  const char* tuple_errors[] = {
    "can't apply a capability to a tuple type alias",
    NULL
  };
  DO(test_expected_errors(tuple_alias, "flatten", tuple_errors));
}

TEST_F(IftypeTest, ExplicitCapWrittenIftypeSubjectRejected)
{
  // Written iftype subjects cannot apply an explicit capability to an open
  // type parameter (directly or through an alias), even when the written
  // capability matches the declared constraint.
  const char* decls =
    "type Id[X] is X\n"
    "type ToVal[X] is X val\n";

  const struct { const char* src; const char* kind; const char* note; }
    bad_cases[] = {
    // Direct written capability even when matching constraint.
    {"primitive P\n"
      "  fun f[T: String val]() =>\n"
      "    iftype T val <: String val then None end\n",
      "iftype condition", "test the capability on the right side"},
    // Guard with `and`.
    {"trait T1[A: String val, B: Any #any]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: U8 and A val <: String val => None\n",
      "iftype guard", "test the capability on the right side"},
    // Guard with non-first `or` branch.
    {"trait T1[A: String val, B: Any #any]\n"
      "  fun f() => None\n"
      "  fun f() iftype B <: U8 or A val <: String val => None\n",
      "iftype guard", "test the capability on the right side"},
    // Tuple subject with written capability on an element.
    {"primitive P\n"
      "  fun f[A: Any val, B: Any val]() =>\n"
      "    iftype (Id[A], B val) <: (U8, U8) then None end\n",
      "iftype condition", "the capability is here"},
    // Alias-expanded capability in subject (direct and via alias body).
    {"primitive P\n"
      "  fun f[T: Any #any]() =>\n"
      "    iftype Id[T] val <: String val then None end\n",
      "iftype condition", "the capability is here"},
    {"primitive P\n"
      "  fun f[T: Any #any]() =>\n"
      "    iftype ToVal[T] <: String val then None end\n",
      "iftype condition", "the capability is here"},
    // `elseif` branch with written capability on subject.
    {"primitive P\n"
      "  fun f[T: String val]() =>\n"
      "    iftype T <: U8 then None\n"
      "    elseif T val <: String val then None end\n",
      "iftype condition", "test the capability on the right side"},
    // Inside a lambda and inside an object literal.
    {"primitive P\n"
      "  fun f[T: String val]() =>\n"
      "    let l = {() => iftype T val <: String val then None end}\n",
      "iftype condition", "test the capability on the right side"},
    {"primitive P\n"
      "  fun f[T: String val]() =>\n"
      "    let o = object\n"
      "      fun g() => iftype ToVal[T] <: String val then None end\n"
      "    end\n",
      "iftype condition", "the capability is here"},
  };

  for(const auto& c : bad_cases)
  {
    std::string src = std::string(decls) + c.src;
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "verify"));
    EXPECT_EQ(1u, errors_get_count(opt.check.errors));
    errormsg_t* err = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, err);
    ASSERT_NE((void*)NULL, strstr(err->msg, c.kind));
    ASSERT_NE((void*)NULL, strstr(err->msg, "can't have a capability"));
    ASSERT_NE((void*)NULL, err->frame);
    ASSERT_NE((void*)NULL, strstr(err->frame->msg, c.note));
  }

  // A capability set on an iftype left-hand side is rejected by syntax.
  const char* lhs_capset_bad =
    "primitive P\n"
    "  fun f[T: Any #any]() =>\n"
    "    iftype T #read <: String val then None end\n";

  TearDown();
  SetUp();
  const char* lhs_capset_errs[] = {
    "a capability set can only appear in a type parameter's constraint",
    NULL
  };
  DO(test_expected_errors(lhs_capset_bad, "syntax", lhs_capset_errs));

  // Substituted specialization guards where a trait parameter is instantiated
  // with `T val` are NOT written subjects and remain valid.
  const char* substituted_ok =
    "trait T1[P: Any #any]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype P <: String val => 1\n"
    "class C[T: Any #any] is T1[T val]\n";

  TearDown();
  SetUp();
  DO(test_compile(substituted_ok, "verify"));
}

TEST_F(IftypeTest, ExplicitCapConstructiveRefutation)
{
  // `iftype Foo val <: Q val` (`Q: MyTrait ref`) and
  // `iftype MyTrait val <: Q val` (`Q: Foo #read`) stay undecided because an
  // explicit capability on the right-hand type parameter does not fix the
  // underlying concrete type. `iftype Bar val <: Q val` (`Q: MyTrait ref`) is
  // always false because `Bar` does not provide `MyTrait`.
  const char* guard_src =
    "trait MyTrait\n"
    "class Foo is MyTrait\n"
    "class Bar\n"
    "trait TGuard[S: Any #any, Q: MyTrait ref]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype S <: Q val => 1\n"
    "trait TGuardFoo[S: Any #any, Q: Foo #read]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype S <: Q val => 1\n"
    "class CKeep1[Q: MyTrait ref] is TGuard[Foo val, Q]\n"
    "class CKeep2[Q: Foo #read] is TGuardFoo[MyTrait val, Q]\n"
    "class CRefute[Q: MyTrait ref] is TGuard[Bar val, Q]\n"
    "class CRefuteCap[Q: MyTrait ref] is TGuard[Foo ref, Q]\n";

  DO(test_compile(guard_src, "verify"));
  EXPECT_EQ(TK_METHODGROUP,
    ast_id(ast_get(lookup_type("CKeep1"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_METHODGROUP,
    ast_id(ast_get(lookup_type("CKeep2"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("CRefute"), stringtab(opt.strtab, "f"))));
  EXPECT_EQ(TK_FUN,
    ast_id(ast_get(lookup_type("CRefuteCap"), stringtab(opt.strtab, "f"))));

  // In an iftype expression with open S, `Foo val <: Q val` compiles and is
  // not falsely refuted even when Q is constrained to `MyTrait ref`: the
  // `then` branch stays reachable. Outside, the value is a Foo. With a declared
  // type, it can be a `Q val`.
  const char* expr_src =
    "trait MyTrait\n"
    "class Foo is MyTrait\n"
    "primitive P\n"
    "  fun f[S: Foo val, Q: MyTrait ref](s: S): (Foo val | None) =>\n"
    "    let r = iftype S <: Q val then s else None end\n"
    "    r\n"
    "  fun g[S: Foo val, Q: MyTrait ref](s: S): (Q val | None) =>\n"
    "    let q: (Q val | None) = iftype S <: Q val then s else None end\n"
    "    q\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let res: (Foo val | None) =\n"
    "      P.f[Foo val, Foo ref](recover val Foo end)\n";

  TearDown();
  SetUp();
  DO(test_compile(expr_src, "verify"));
  ast_t* r_type = type_of("r");
  ASSERT_NE((void*)NULL, r_type);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(r_type));
}

TEST_F(IftypeTest, ExplicitCapGuardSolverPaths)
{
  // Regression: aliasing an ephemeral recursive alias (`RecIso^`) in a
  // type-parameter constraint must cancel `^` to `RecIso`, not overwrite it
  // with `!` (`tag`), preventing an unsound `tag`-to-`iso` cast.
  const char* rec_iso_unsat_check =
    "class A\n"
    "class Box[X: Any #any]\n"
    "type RecIso is (A iso | Box[RecIso] iso)\n"
    "trait TRec[X: Any #any*, Y: Any #any*, Z: Any #any*]\n"
    "  fun f[U: (X! & Y)](u: U iso) => None\n"
    "  fun g[U: (X! & Z)](u: U tag) => None\n"
    "class CRecHat is\n"
    "  TRec[(RecIso^, RecIso^), (A iso, A iso), (A tag, A tag)]\n"
    "class CRecPlain is\n"
    "  TRec[(RecIso, RecIso), (A iso, A iso), (A tag, A tag)]\n";

  DO(test_compile(rec_iso_unsat_check, "verify"));
  // On `CRecHat`, `X! = (RecIso^)! = (RecIso, RecIso)` (`iso`), so `f` is
  // satisfiable with single cap `iso` (canonicalizes) while `g` is
  // unsatisfiable (does NOT canonicalize).
  ast_t* hat_f = lookup_member("CRecHat", "f");
  ASSERT_NE((void*)NULL, hat_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(hat_f, 3), 0), 1)));
  ast_t* hat_g = lookup_member("CRecHat", "g");
  ASSERT_NE((void*)NULL, hat_g);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(hat_g, 3), 0), 1)));
  // On `CRecPlain`, `X! = (RecIso)!` (`tag`), so `f` is unsatisfiable (does
  // NOT canonicalize) while `g` is satisfiable with single cap `tag`
  // (canonicalizes).
  ast_t* plain_f = lookup_member("CRecPlain", "f");
  ASSERT_NE((void*)NULL, plain_f);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(plain_f, 3), 0), 1)));
  ast_t* plain_g = lookup_member("CRecPlain", "g");
  ASSERT_NE((void*)NULL, plain_g);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(plain_g, 3), 0), 1)));

  // Guard solver paths: tuple conjunctions (via generic substitution),
  // unsatisfiable nominal type arguments, viewpoint constraints, and pure
  // unmodified cycles.
  const char* solver_paths_src =
    "class A\n"
    "class B\n"
    "trait TTuple[X: Any #any, Y: Any #any]\n"
    "  fun f[U: (X & Y)](u: U iso) => None\n"
    "class TupleSat is TTuple[(A iso, B iso), (Any iso, Any iso)]\n"
    "class TupleUnsat is TTuple[(A iso, B iso), (A ref, B iso)]\n"
    "class NomArgUnsat[X: (A val & B val), U: Array[X] val]\n"
    "  fun f(u: U val) => None\n"
    "trait TView1[V: Any #any, R: Any #any]\n"
    "  fun f[U: (V & R)](u: U val)\n"
    "trait TView2[V: Any #any, R: Any #any]\n"
    "  fun f[U: (V & R)](u: U val)\n"
    "trait ViewSat[T: A val] is\n"
    "  (TView1[T->A ref, A val] & TView2[T->A ref, A val])\n"
    "trait ViewUnsat[T: A val] is\n"
    "  (TView1[T->A ref, A iso] & TView2[T->A ref, A iso])\n"
    "class PureCycle[X: Y, Y: X]\n"
    "  fun f(x: X val) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(solver_paths_src, "verify"));
  const struct { const char* cls; bool has_conv; } solver_checks[] = {
    {"TupleSat", false},
    {"TupleUnsat", true},
    {"NomArgUnsat", true},
    {"ViewSat", false},
    {"ViewUnsat", true},
    {"PureCycle", true},
  };

  for(const auto& sc : solver_checks)
  {
    ast_t* m = lookup_member(sc.cls, "f");
    ASSERT_NE((void*)NULL, m) << sc.cls;
    EXPECT_EQ(sc.has_conv, cap_series_has_conversion(
      ast_childidx(ast_childidx(ast_childidx(m, 3), 0), 1))) << sc.cls;
  }

  // Partial function forwarding `T val` to an iftype specialization must not
  // be rejected as self-recursive.
  const char* partial_spec_ok =
    "primitive P\n"
    "  fun foo[T: Any #any]() ? =>\n"
    "    foo[T val]()?\n"
    "  fun foo[T: Any #any]() iftype T <: String val ? =>\n"
    "    error\n";

  TearDown();
  SetUp();
  DO(test_compile(partial_spec_ok, "verify"));

  // Applying `^` to an aliased or `tag` type parameter reference must not turn
  // `iso!` (`tag`) or `tag` into `iso^` when evaluating `iftype U^ <: A iso^`.
  const char* aliased_hat_src =
    "class A\n"
    "trait TTag[U: A tag]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype U^ <: A iso^ => 1\n"
    "class CTag[U: A tag] is TTag[U]\n"
    "trait TAlias[X: A iso, U: X!]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype U^ <: A iso^ => 1\n"
    "class CAlias[X: A iso, U: X!] is TAlias[X, U]\n";

  TearDown();
  SetUp();
  DO(test_compile(aliased_hat_src, "verify"));
  ast_t* ctag_f = lookup_member("CTag", "f");
  ASSERT_NE((void*)NULL, ctag_f);
  EXPECT_EQ(TK_FUN, ast_id(ctag_f));
  ast_t* calias_f = lookup_member("CAlias", "f");
  ASSERT_NE((void*)NULL, calias_f);
  EXPECT_EQ(TK_FUN, ast_id(calias_f));

  // Taken and untaken `iftype U <: T val` narrowing with explicit capability
  // on the right-hand side, compiled through IR generation so branch selection
  // and reification run on both taken and same-class untaken instantiations.
  const char* narrow_tval_src =
    "class A\n"
    "primitive NarrowTVal\n"
    "  fun check[T: Any #any, U: Any #any](u: U): (T val | None) =>\n"
    "    iftype U <: T val then\n"
    "      u\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun run() =>\n"
    "    let taken: (String val | None) =\n"
    "      check[String ref, String val](\"ok\")\n"
    "    let untaken: (A val | None) = check[A ref, A ref](A)\n"
    "actor Main\n"
    "  new create(env: Env) => NarrowTVal.run()\n";

  TearDown();
  SetUp();
  DO(test_compile(narrow_tval_src, "ir"));

  // Tuple intersection with a capability set: `((RRead, U8), U8) & #share`
  // narrows to single cap `val`, while `((A box, U8), U8) & #share` is
  // unsatisfiable.
  const char* tup_filter_src =
    "class A\n"
    "type RRead is (A val | A box)\n"
    "trait TTupVal[X]\n"
    "  fun f[U: (X & #share)](u: U val) => None\n"
    "class CTupVal is TTupVal[((RRead, U8), U8)]\n"
    "class CTupUnsat is TTupVal[((A box, U8), U8)]\n";

  TearDown();
  SetUp();
  DO(test_compile(tup_filter_src, "verify"));
  ast_t* ctv_f = lookup_member("CTupVal", "f");
  ASSERT_NE((void*)NULL, ctv_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ctv_f, 3), 0), 1)));
  ast_t* ctu_f = lookup_member("CTupUnsat", "f");
  ASSERT_NE((void*)NULL, ctu_f);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(ctu_f, 3), 0), 1)));

  // Complexity and accuracy regressions: deep diamonds ending in a mutual cycle
  // (multi-cap root bound, pure unmodified, and single-cap root bound),
  // diamond above an F-bounded cycle, diamond tuple alias, long chain of
  // modified type parameters, and deeply nested linear tuples intersected with
  // `#read`.
  std::string diamond_src = "class A\n"
    "interface Cmp[X]\n"
    "  fun box cmp(x: X): Bool\n";

  // 1) Diamond with multi-cap root bound ending in a mutual cycle.
  diamond_src += "class CyclicBound[T0: (T1 & V1 & Any #read)";
  for(int i = 1; i <= 18; i++)
  {
    std::string next_t = (i == 18) ? "C0" : ("T" + std::to_string(i + 1));
    std::string next_v = (i == 18) ? "C1" : ("V" + std::to_string(i + 1));
    diamond_src += ", T" + std::to_string(i) + ": (" + next_t + " & " +
      next_v + ")";
    diamond_src += ", V" + std::to_string(i) + ": (" + next_t + " & " +
      next_v + ")";
  }
  diamond_src += ", C0: C1, C1: C0]\n  fun f(x: T0 val) => None\n";

  // 2) Pure unmodified diamond ending in a mutual cycle.
  diamond_src += "class PureDiamond[A0: (A1 & B1)";
  for(int i = 1; i <= 18; i++)
  {
    std::string next_a = (i == 18) ? "C0" : ("A" + std::to_string(i + 1));
    std::string next_b = (i == 18) ? "C1" : ("B" + std::to_string(i + 1));
    diamond_src += ", A" + std::to_string(i) + ": (" + next_a + " & " +
      next_b + ")";
    diamond_src += ", B" + std::to_string(i) + ": (" + next_a + " & " +
      next_b + ")";
  }
  diamond_src += ", C0: C1, C1: C0]\n  fun f(x: A0 val) => None\n";

  // 3) Single-cap root-bound diamond ending in a mutual cycle MUST
  // canonicalize `S0 val` to plain `S0`.
  diamond_src += "class SingleCapDiamond[S0: (S1 & W1 & Any val)";
  for(int i = 1; i <= 18; i++)
  {
    std::string next_s = (i == 18) ? "C0" : ("S" + std::to_string(i + 1));
    std::string next_w = (i == 18) ? "C1" : ("W" + std::to_string(i + 1));
    diamond_src += ", S" + std::to_string(i) + ": (" + next_s + " & " +
      next_w + ")";
    diamond_src += ", W" + std::to_string(i) + ": (" + next_s + " & " +
      next_w + ")";
  }
  diamond_src += ", C0: C1, C1: C0]\n  fun f(x: S0 val) => None\n";

  // 4) Diamond above a mutual F-bounded cycle canonicalizes `F0 val` in
  // bounded time.
  diamond_src += "class FBoundDiamond[F0: (F1 & G1 & Any val)";
  for(int i = 1; i <= 16; i++)
  {
    std::string next_f = (i == 16) ? "M0" : ("F" + std::to_string(i + 1));
    std::string next_g = (i == 16) ? "M1" : ("G" + std::to_string(i + 1));
    diamond_src += ", F" + std::to_string(i) + ": (" + next_f + " & " +
      next_g + ")";
    diamond_src += ", G" + std::to_string(i) + ": (" + next_f + " & " +
      next_g + ")";
  }
  diamond_src += ", M0: (Cmp[M1] #read & Any #read),"
    " M1: (Cmp[M0] #read & Any #read)]\n"
    "  fun f(x: F0 val) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(diamond_src.c_str(), "traits"));
  ast_t* cb_f = lookup_member("CyclicBound", "f");
  ASSERT_NE((void*)NULL, cb_f);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(cb_f, 3), 0), 1)));
  ast_t* pd_f = lookup_member("PureDiamond", "f");
  ASSERT_NE((void*)NULL, pd_f);
  EXPECT_TRUE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(pd_f, 3), 0), 1)));
  ast_t* scd_f = lookup_member("SingleCapDiamond", "f");
  ASSERT_NE((void*)NULL, scd_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(scd_f, 3), 0), 1)));
  ast_t* fbd_f = lookup_member("FBoundDiamond", "f");
  ASSERT_NE((void*)NULL, fbd_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(fbd_f, 3), 0), 1)));

  std::string stress_src = "class A\n";

  // 5) Linear chain of 20 modified type parameters must canonicalize `M0 val`.
  stress_src += "class ModChain[";
  for(int i = 0; i < 20; i++)
  {
    if(i > 0)
      stress_src += ", ";
    stress_src += "M" + std::to_string(i) + ": M" + std::to_string(i + 1) +
      " val";
  }
  stress_src += ", M20: U8 val]\n  fun f(x: M0 val) => None\n";

  // 6) Depth-14 nested linear tuple intersected with `#read`.
  std::string nested_tup = "A val";
  for(int i = 0; i < 14; i++)
    nested_tup = "(" + nested_tup + ", U8)";
  stress_src += "trait TTup[X]\n"
    "  fun f[U: (X & #read)](u: U val) => None\n"
    "class DeepTup is TTup[" + nested_tup + "]\n";

  // 7) Depth-8 diamond tuple alias (512 leaves) intersected with `#read`
  // compiles in bounded time.
  stress_src += "type DT0 is (A val, A val)\n";
  for(int i = 1; i <= 8; i++)
  {
    stress_src += "type DT" + std::to_string(i) + " is (DT" +
      std::to_string(i - 1) + ", DT" + std::to_string(i - 1) + ")\n";
  }
  stress_src += "class DiamondTup is TTup[DT8]\n";

  TearDown();
  SetUp();
  DO(test_compile(stress_src.c_str(), "verify"));
  ast_t* mc_f = lookup_member("ModChain", "f");
  ASSERT_NE((void*)NULL, mc_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(mc_f, 3), 0), 1)));
  ast_t* dt_f = lookup_member("DeepTup", "f");
  ASSERT_NE((void*)NULL, dt_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(dt_f, 3), 0), 1)));
  ast_t* dmt_f = lookup_member("DiamondTup", "f");
  ASSERT_NE((void*)NULL, dmt_f);
  EXPECT_FALSE(cap_series_has_conversion(
    ast_childidx(ast_childidx(ast_childidx(dmt_f, 3), 0), 1)));
}


TEST_F(IftypeTest, CallInIftypeBranchOnIntersectionRejected)
{
  const char* src =
    "class Bar\n"
    "  var n: U8 = 0\n"
    "  new create() => None\n"
    "  fun ref mutate(x: U8): U8 => n = n + x; n\n"
    "trait val Mut\n"
    "  fun ref mutate(x: String): U8\n"
    "trait T[A: Bar #read]\n"
    "  fun f(a: A): U8 =>\n"
    "    iftype A <: Mut ref then a.mutate(C) else 0 end\n"
    "class C is T[Bar val]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => C.f(recover val Bar end)\n";

  const char* errs[] = {"argument not assignable to parameter", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 9));
  DO(check_info_count(0, 5));
  DO(check_frame_exact(0, "argument type is C ref^"));
  DO(check_frame_exact(0,
    "parameter type requires (U8 val^ | String val^)"));
  DO(check_no_frame_contains(0, "inherited by"));
}

TEST_F(IftypeTest, FieldlessObjectLiteralReturnedAsRefRejected)
{
  const char* src =
    "interface val Showable\n"
    "  fun show(): String\n"
    "primitive N is Showable\n"
    "  fun show(): String => \"n\"\n"
    "primitive Empty is Showable\n"
    "  fun show(): String => \"e\"\n"
    "trait Foo[A: Any val]\n"
    "  fun mk(): A\n"
    "  fun f(): String =>\n"
    "    iftype A <: Showable val then mk().show() else \"other\" end\n"
    "primitive Mk\n"
    "  fun make[B2: Any val](): Foo[(B2 | Empty)] =>\n"
    "    object is Foo[(B2 | Empty)] fun mk(): (B2 | Empty) => Empty end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Mk.make[N]().f()\n"
    "    Mk.make[Array[U8] val]().f()\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 13));
  DO(check_info_count(0, 3));
  DO(check_frame_exact(0,
    "function return type: Foo[(B2 val | Empty val)] ref"));
  DO(check_frame_exact(0,
    "function body type: object literal[B2 val] val^"));
  DO(check_frame_exact(0,
    "object literal[B2 val] val^ is not a subtype of "
    "Foo[(B2 val | Empty val)] ref: val^ is not a subcap of ref"));
}

TEST_F(IftypeTest, IftypeBranchCheckedAgainstTraitOrInterfaceConstraint)
{
  struct Case
  {
    const char* name;
    const char* src;
    size_t err_line;
  } const cases[] = {
    {"unprovided_interface",
      "interface val Showable\n"
      "  fun show(): String\n"
      "interface Foo[In: Any val]\n"
      "  fun f(x: In): String =>\n"
      "    iftype In <: Showable val then (x + 1).show() else \"o\" end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      5},
    {"provided_trait_narrower_type_arg",
      "interface val Showable\n"
      "  fun show(): String\n"
      "primitive N is Showable\n"
      "  fun add(y: U8): N => this\n"
      "  fun show(): String => \"n\"\n"
      "trait Foo[In: Any val]\n"
      "  fun f(x: In): String =>\n"
      "    iftype In <: Showable val then (x + 1).show() else \"o\" end\n"
      "class Bar is Foo[N]\n"
      "actor Main\n"
      "  new create(env: Env) => Bar.f(N)\n",
      8}
  };

  const char* errs[] = {"couldn't find 'add'", NULL};

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_expected_errors(c.src, "expr", errs));
    DO(check_error_line(0, c.err_line));
    DO(check_no_frame_contains(0, "inherited by"));
  }
}

TEST_F(IftypeTest, IftypeBranchErrorAndOtherErrorNoInheritor)
{
  const char* src =
    "interface val Showable\n"
    "  fun show(): String\n"
    "trait Foo[In: Any val]\n"
    "  fun f(x: In): String =>\n"
    "    iftype In <: Showable val then (x + 1).show() else \"o\" end\n"
    "  fun g(): U8 => \"notU8\"\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "couldn't find 'add'",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 5));
  DO(check_error_line(1, 6));
  DO(check_info_count(1, 3));
  DO(check_frame_exact(1, "String val is not a subtype of U8 val"));
}

TEST_F(IftypeTest, IftypeTupleErrorsInTraitLiteralRejected)
{
  {
    SCOPED_TRACE("repeating_type_parameter");
    const char* src =
      "interface val Showable\n"
      "  fun show(): String\n"
      "trait T[A]\n"
      "  fun f(): String =>\n"
      "    let o = object\n"
      "      fun g(): String =>\n"
      "        iftype (A, A) <: (Showable, Showable) then \"y\""
      " else \"n\" end\n"
      "    end\n"
      "    o.g()\n"
      "class C is T[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n";

    const char* errs[] = {
      "the subtype in an iftype condition names the type parameter 'A' "
      "more than once",
      NULL
    };
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_at(0, 7, 20));
    DO(check_info_count(0, 0));
  }

  {
    SCOPED_TRACE("non_parameter_in_tuple");
    TearDown();
    SetUp();
    const char* src =
      "interface val Showable\n"
      "  fun show(): String\n"
      "trait T[A]\n"
      "  fun f(): String =>\n"
      "    let o = object\n"
      "      fun g(): String =>\n"
      "        iftype (A, String) <: (Showable, Showable) then \"y\" else \"n\""
      " end\n"
      "    end\n"
      "    o.g()\n"
      "class C is T[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => C.f()\n";

    const char* errs[] = {
      "the subtype in an iftype condition must be a type parameter or a tuple "
      "of type parameters",
      NULL
    };
    DO(test_expected_errors(src, "expr", errs));
    DO(check_error_at(0, 7, 20));
    DO(check_info_count(0, 0));
  }
}

TEST_F(IftypeTest, PartialCallInIftypeBranchOfUnprovidedTraitRejected)
{
  const char* src =
    "primitive P\n"
    "  fun bad(): String ? => error\n"
    "trait T[A: Any val]\n"
    "  fun f(): String =>\n"
    "    iftype A <: U8 then P.bad() else \"x\" end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {
    "call is not partial but the method is - a question mark is required "
    "after this call",
    "function signature is not marked as partial but the function body can "
    "raise an error",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_line(0, 5));
  DO(check_info_count(0, 1));
  DO(check_frame_at_line(0, 2, "method is here"));
  DO(check_error_line(1, 4));
  DO(check_info_count(1, 1));
  DO(check_frame_at_line(1, 5, "an error can be raised here"));
}

// Open iftype checks stay undecided during generic type-checking and resolve
// to the expected branch on concrete instantiations; closed checks with
// viewpoint-arrow intersections in constraint position (CHECK_CAP_EQ) stop as
// indeterminate rather than definitely refuting.
TEST_F(IftypeTest, OpenIftypePreservedAndClosedArrowIsectTransitive)
{
  const char* src =
    "class val C\n"
    "  fun id(): U8 => 1\n"
    "class val D\n"
    "interface val HasId[T: Any val]\n"
    "  fun id(): T\n"
    "primitive Check\n"
    "  fun branch_u8[A: Any val](): (U8 | String) => \"no\"\n"
    "  fun branch_u8[A: Any val](): U8 iftype A <: U8 => 1\n"
    "  fun branch_u8[A: Any val](): String iftype A <: Any val => \"no\"\n"
    "  fun open_mod[A: Any #any*, X: (A! & Any #send)](x: X): (U8 | String)\n"
    "  =>\n"
    "    iftype X <: U8 then x else \"no\" end\n"
    "  fun open_mod[A: Any #any*, X: (A! & Any #send)](x: X): U8\n"
    "    iftype X <: U8\n"
    "  =>\n"
    "    x\n"
    "  fun open_mod[A: Any #any*, X: (A! & Any #send)](x: X): String\n"
    "    iftype X <: String\n"
    "  =>\n"
    "    x\n"
    "  fun open_union_iface[A: Any val, X: ((C | D) & HasId[A])](x: X): U8 =>\n"
    "    iftype X <: C then\n"
    "      let c: C = x\n"
    "      c.id()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U8 = Check.branch_u8[U8]()\n"
    "    let b: String = Check.branch_u8[String]()\n"
    "    let c: U8 = Check.open_mod[U8, U8](1)\n"
    "    let d: String = Check.open_mod[String, String](\"s\")\n"
    "    let e: U8 = Check.open_union_iface[U8, C](C)\n"
    "    None\n";
  DO(test_compile(src, "reach"));

  TearDown();
  SetUp();

  // Viewpoint-arrow intersection in constraint position stops as indeterminate.
  const char* arrow_eq_src =
    "class Boxed\n"
    "  new create() => None\n"
    "interface val I1\n"
    "  fun a(): U8\n"
    "interface val I2\n"
    "  fun b(): U8\n"
    "interface I12\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    "interface val GArr[T: Any #any]\n"
    "  fun f[X: T](): U8\n"
    "class val ImplArr\n"
    "  fun f[X: I12 #read](): U8 => 1\n"
    "interface val Large\n"
    "  fun f[V: Boxed #read](x: ImplArr val):\n"
    "    GArr[(V->I1 ref & V->I2 ref)] val\n"
    "class val Impl\n"
    "  fun f[V: Boxed #read](x: ImplArr val): ImplArr val => x\n"
    "primitive Check\n"
    "  fun test[A: Any val](): U8 =>\n"
    "    iftype A <: Large val then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Check.test[Impl val]()\n";
  DO(test_error(arrow_eq_src, "reach"));
  ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)1);
  ASSERT_NE(nullptr, strstr(errors_get_first(opt.check.errors)->msg,
    "cannot decide whether Impl val is a subtype of Large val"));

  TearDown();
  SetUp();

  // Mixed nominal and viewpoint-arrow intersection (I1 #read & V->I2 ref) in
  // constraint position stops as indeterminate under closed sound refutation
  // in reachability rather than being silently refuted.
  const char* partial_arrow_src =
    "class Boxed\n"
    "  new create() => None\n"
    "interface val I1\n"
    "  fun a(): U8\n"
    "interface val I2\n"
    "  fun b(): U8\n"
    "interface I12\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    "interface val GArr2[P: Any #any]\n"
    "  fun f[X: (I1 #read & P)](): U8\n"
    "class val ImplArr\n"
    "  fun f[X: I12 #read](): U8 => 1\n"
    "interface val Large\n"
    "  fun f[V: Boxed #read](x: ImplArr val):\n"
    "    GArr2[V->I2 ref] val\n"
    "class val Impl\n"
    "  fun f[V: Boxed #read](x: ImplArr val): ImplArr val => x\n"
    "primitive Check\n"
    "  fun test[A: Any val](): U8 =>\n"
    "    iftype A <: Large val then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Check.test[Impl val]()\n";
  DO(test_error(partial_arrow_src, "reach"));
  ASSERT_EQ(errors_get_count(opt.check.errors), (size_t)1);
  ASSERT_NE(nullptr, strstr(errors_get_first(opt.check.errors)->msg,
    "cannot decide whether Impl val is a subtype of Large val"));

  TearDown();
  SetUp();

  // When a nominal intersection member lacks a method and a non-nominal
  // member (`others`) hits an expansive recursion stop (ISECT_PROVIDES_EXP),
  // isect_member_missing records an expansive stop instead of definite false.
  const char* isect_exp_src =
    "trait val Plain\n"
    "  fun a(): U8 => 1\n"
    "interface RecF[T: Any val]\n"
    "  fun box f[A: Any val](): RecF[(A, T)] box\n"
    "interface Rec[T: Any val]\n"
    "  fun a(): U8\n"
    "  fun box f[A: Any val](): RecF[(A, T)] box\n"
    "class SubRec\n"
    "  fun box f[A: Any val](): SubRec box => this\n"
    "class Holder[P: SubRec #read]\n"
    "  let plain_t: Plain val\n"
    "  let p_t: P\n"
    "  let sup_t: Rec[U8] val\n"
    "  new create(pl: Plain val, p: P, y: Rec[U8] val) =>\n"
    "    plain_t = pl; p_t = p; sup_t = y\n";
  DO(test_compile(isect_exp_src, "expr"));
  {
    ast_t* isect = ast_from(type_of("plain_t"), TK_ISECTTYPE);
    ast_append(isect, ast_dup(type_of("plain_t")));
    ast_append(isect, ast_dup(type_of("p_t")));
    bool exp_stopped = false;
    bool other_stopped = false;
    bool ok = is_subtype_noting_stops(isect, type_of("sup_t"),
      &exp_stopped, &other_stopped, &opt);
    ast_free_unattached(isect);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(exp_stopped);
    ASSERT_FALSE(other_stopped);
  }

  TearDown();
  SetUp();

  // An or-guard whose un-split check fails with zero stops but whose clause
  // check in is_x_sub_x_for_each_clause stops preserves the stop instead of
  // restoring `after` (which has no stops).
  const char* or_guard_stop_src =
    "class val C1\n"
    "interface val Rec[T: Any val]\n"
    "  fun val f[A: Any val](): Rec[(A, T)] val\n"
    "class val SubRec\n"
    "  fun val f[A: Any val](): SubRec val => this\n"
    "interface val Out[T: Any val]\n"
    "  fun get(): T\n"
    "primitive Check\n"
    "  fun test[B: Any val](sub_out: Out[B] val,\n"
    "    sup_out: (Out[C1 val] val | Out[Rec[U8] val] val)): U8\n"
    "  => 0\n"
    "  fun test[B: Any val](sub_out: Out[B] val,\n"
    "    sup_out: (Out[C1 val] val | Out[Rec[U8] val] val)): U8\n"
    "    iftype B <: C1 val or B <: SubRec val\n"
    "  =>\n"
    "    let or_sub: Out[B] val = sub_out\n"
    "    let or_sup: (Out[C1 val] val | Out[Rec[U8] val] val) = sup_out\n"
    "    1\n";
  DO(test_compile(or_guard_stop_src, "expr"));
  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("or_sub"), type_of("or_sup"),
      &stopped, &opt);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
  }
}

TEST_F(IftypeTest, GuardThatMentionsThisAgreesAcrossReorderedOpenUnion)
{
  // Open union `(this->C ref | D val)` and `(D val | this->C ref)` dispatch
  // `this` identically (`{val, box}`, never `ref`). Guards rejecting `ref`
  // select `String` regardless of member order, while `box` stays undecided.
  const std::string types =
    "class Foo\n"
    "class Cell[T: Any #any]\n"
    "class C\n"
    "  new create() => None\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "    => 1\n"
    "  fun box get[X: Any #any](): String iftype X <: Any ref => \"s\"\n"
    "  fun box get[X: Any #any](): (U8 | String) => \"d\"\n"
    "class D\n"
    "  new create() => None\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "    => 1\n"
    "  fun box get[X: Any #any](): String iftype X <: Any ref => \"s\"\n"
    "  fun box get[X: Any #any](): (U8 | String) => \"d\"\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  for(const char* u : {"(this->C ref | D val)", "(D val | this->C ref)"})
  {
    std::string ok = types +
      "class W\n"
      "  fun box f(x: " + u + "): String => x.get[Cell[Foo ref] ref]()\n";
    TearDown();
    SetUp();
    TEST_COMPILE(ok.c_str());

    std::string undecided = types +
      "class W\n"
      "  fun box f(x: " + u + "): String => x.get[Cell[Foo box] ref]()\n";
    TearDown();
    SetUp();
    TEST_ERROR(undecided.c_str(), "function body isn't the result type");
  }

  // Non-constructable `T: (HasGet ref | HasGet val)` can be instantiated with
  // a mixed union whose `this` is `box`, so `Cell[Foo box] ref` stays
  // undecided, while `T: (C ref | D ref)` only dispatches `ref` (decided) and
  // `T: (C val | D val)` only dispatches `val` (decided for `Cell[Foo ref]`).
  const std::string tp_types = types +
    "interface HasGet\n"
    "  fun box get[X: Any #any](): U8 iftype X <: Cell[this->Foo ref] ref\n"
    "  fun box get[X: Any #any](): String iftype X <: Any ref\n"
    "  fun box get[X: Any #any](): (U8 | String)\n";
  {
    std::string non_constructable = tp_types +
      "primitive P\n"
      "  fun f[T: (HasGet ref | HasGet val)](x: T): String =>\n"
      "    x.get[Cell[Foo box] ref]()\n";
    TearDown();
    SetUp();
    TEST_ERROR(non_constructable.c_str(),
      "function body isn't the result type");

    std::string ref_only = tp_types +
      "primitive P\n"
      "  fun f[T: (C ref | D ref)](x: T): String =>\n"
      "    x.get[Cell[Foo box] ref]()\n";
    TearDown();
    SetUp();
    TEST_COMPILE(ref_only.c_str());

    std::string val_only = tp_types +
      "primitive P\n"
      "  fun f[T: (C val | D val)](x: T): String =>\n"
      "    x.get[Cell[Foo ref] ref]()\n";
    TearDown();
    SetUp();
    TEST_COMPILE(val_only.c_str());
  }

  // Intersection receiver `(HasSt #read & (Marker ref | Marker val))` can
  // dispatch `this` as `box` when instantiated with `(C ref | D val)`, so
  // specialization `Holder[String box]` must NOT be refuted.
  {
    const char* isect_guard_src =
      "class val Holder[T]\n"
      "  new val create() => None\n"
      "interface Marker\n"
      "interface HasSt\n"
      "  fun box st(): Holder[this->String ref]\n"
      "class C is (HasSt & Marker)\n"
      "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
      "class D is (HasSt & Marker)\n"
      "  fun box st(): Holder[this->String ref] => Holder[this->String ref]\n"
      "primitive Spec\n"
      "  fun check[T](x: T): U32 iftype T <: Holder[String box] => 1\n"
      "  fun check[T](x: T): (U32 | String) => \"wrong\"\n"
      "primitive ExploitGuard\n"
      "  fun run[A: (HasSt #read & (Marker ref | Marker val))](x: A): String\n"
      "  =>\n"
      "    iftype A <: (HasSt ref | HasSt val) then\n"
      "      Spec.check(x.st())\n"
      "    else\n"
      "      \"other\"\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TearDown();
    SetUp();
    TEST_ERROR(isect_guard_src, "function body isn't the result type");
  }
}

TEST_F(IftypeTest, OpenDispatchedThisTupleEscapeFromIftype)
{
  // Returning `Holder[this(A)->String ref]` from `iftype A <: HasSt #read`
  // when outer `A` can be instantiated with a tuple must reject escaping in
  // an unannotated `let` and widen cleanly when returning `Any val` through
  // `"ir"` with `(U8, U8)`.
  {
    const char* tuple_escape_let_src =
      "class val Holder[T]\n"
      "  new val create() => None\n"
      "interface HasSt\n"
      "  fun box st(): Holder[this->String ref]\n"
      "primitive TupleEscape\n"
      "  fun f[A](x: A): Any val =>\n"
      "    let y =\n"
      "      iftype A <: HasSt #read then\n"
      "        x.st()\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    y\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    TupleEscape.f[(U8, U8)]((1, 2))\n";
    TearDown();
    SetUp();
    TEST_ERROR(tuple_escape_let_src, "this value is used outside the iftype");

    const char* tuple_escape_widen_src =
      "class val Holder[T]\n"
      "  new val create() => None\n"
      "interface HasSt\n"
      "  fun box st(): Holder[this->String ref]\n"
      "primitive TupleEscape\n"
      "  fun f[A](x: A): Any val =>\n"
      "    iftype A <: HasSt #read then\n"
      "      x.st()\n"
      "    else\n"
      "      None\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    TupleEscape.f[(U8, U8)]((1, 2))\n";
    TearDown();
    SetUp();
    DO(test_compile(tuple_escape_widen_src, "ir"));
  }
}

TEST_F(IftypeTest, GuardSpecializationOnOpenDispatchedThisOrigins)
{
  {
    const char* arrow_lhs_guard_src =
      "class C\n"
      "  let _s: String ref = String\n"
      "  fun box str(): this->String ref => _s\n"
      "interface HasC\n"
      "  fun box get_c(): this->C ref\n"
      "primitive Spec\n"
      "  fun check_ref[T: Any #any](x: T): (String | U8) => 0\n"
      "  fun check_ref[T: Any #any](x: T): String\n"
      "    iftype T <: (String ref | String val)\n"
      "  =>\n"
      "    \"spec\"\n"
      "primitive Caller\n"
      "  fun bad[A: (HasC ref | HasC val)](a: A): String =>\n"
      "    Spec.check_ref(a.get_c().str())\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TearDown();
    SetUp();
    TEST_ERROR(arrow_lhs_guard_src, "function body isn't the result type");

    const char* kept_guard_src =
      "class val Holder[T]\n"
      "  new val create() => None\n"
      "interface HasH\n"
      "  fun box h(): Holder[this->String ref]\n"
      "primitive Spec\n"
      "  fun check[T: Any #any](x: T): (String | U8) => 0\n"
      "  fun check[T: Any #any](x: T): String\n"
      "    iftype T <: Holder[String ref]\n"
      "  =>\n"
      "    \"ref\"\n"
      "primitive Caller\n"
      "  fun ok_dot[A: (HasH trn | HasH ref)](x: A): String =>\n"
      "    Spec.check((consume x).h())\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(kept_guard_src);

    const char* kept_guard_bad_src =
      "class val Holder[T]\n"
      "  new val create() => None\n"
      "interface HasH\n"
      "  fun box h(): Holder[this->String ref]\n"
      "primitive Spec\n"
      "  fun check[T: Any #any](x: T): (String | U8) => 0\n"
      "  fun check[T: Any #any](x: T): String\n"
      "    iftype T <: Holder[String ref]\n"
      "  =>\n"
      "    \"ref\"\n"
      "primitive Caller\n"
      "  fun bad_tilde[A: (HasH trn | HasH ref)](x: A): String =>\n"
      "    let fn = (consume x)~h()\n"
      "    Spec.check(fn())\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TearDown();
    SetUp();
    TEST_ERROR(kept_guard_bad_src, "function body isn't the result type");

    const char* alias_guard_src =
      "class C\n"
      "  let _s: String ref = String\n"
      "  fun box str(): this->String ref => _s\n"
      "class D\n"
      "  let _s: String ref = String\n"
      "  new val create() => None\n"
      "  fun box str(): this->String ref => _s\n"
      "type AliasRecv[T: C #read] is (T->C ref | D val)\n"
      "primitive Spec\n"
      "  fun check[T: Any #any](x: T): (String | U8) => 0\n"
      "  fun check[T: Any #any](x: T): String\n"
      "    iftype T <: (String val | String box)\n"
      "  =>\n"
      "    \"ok\"\n"
      "primitive Caller\n"
      "  fun ok[T: C #read](r: AliasRecv[T]): String =>\n"
      "    Spec.check(r.str())\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TearDown();
    SetUp();
    TEST_COMPILE(alias_guard_src);
  }
}

// A tuple condition needs the tuple of the alias on its right side, with its
// defaults, before the flatten pass finishes the narrowing of X.
TEST_F(IftypeTest, AliasDefaultInTupleConditionUnderModifiedSubject)
{
  const char* outer[] = {
    "iftype X <: String val then BODY end",
    "iftype X! <: String val then BODY end",
    "iftype X^ <: String val then BODY end",
    "iftype X! <: S then BODY end",
    "iftype (X!, W) <: (String val, U8) then BODY end",
    "iftype X! <: String val then iftype W <: U8 then BODY end end",
    "iftype X! <: String val then iftype X^ <: String val then BODY end end",
    "iftype X! <: U8 then None elseif X! <: String val then BODY end",
    // The right side only gives the capability.
    "iftype X! <: Any val then BODY end",
    // This alias is recursive, but it's legal.
    "iftype X <: J then BODY end",
    "iftype X! <: J then BODY end",
    // The narrowing of X depends on the one of V.
    "iftype V! <: String val then iftype X! <: V then BODY end end",
    "iftype V! <: String val then iftype X^ <: V! then BODY end end",
    "iftype V! <: String val then iftype X! <: Id[V] then BODY end end",
    "iftype X! <: V then iftype V! <: String val then BODY end end",
    "iftype (X!, V!) <: (V, String val) then BODY end"};

  // The viewpoint in the default of B only simplifies if the capability of X is
  // known.
  const char* aliases[] = {
    "type Pair[A: String #read, B: A = B->String ref] is (U8, U8)\n",
    "type Pair[A: String #read, B: A = B->String ref] is (Array[B], U8)\n"};

  for(const char* alias : aliases)
  {
    for(const char* o : outer)
    {
      std::string iftype = o;
      iftype.replace(iftype.find("BODY"), 4,
        "iftype (Y, Z) <: Pair[X] then None end");
      std::string src = std::string(alias) +
        "primitive P\n"
        "  fun f[X: String #any, V: String #any, Y: Any #any, Z: Any #any,\n"
        "    W: Any #any]()\n"
        "  =>\n"
        "    " + iftype + "\n"
        "type S is String val\n"
        "type J is (String val | Array[J] val)\n"
        "type Id[Q: Any #any] is Q\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      DO(test_compile(src.c_str(), "verify"));
    }
  }

  // With this condition, X can be a ref too, so the viewpoint stays.
  const char* src =
    "type Pair[A: String #read, B: A = B->String ref] is (U8, U8)\n"
    "primitive P\n"
    "  fun f[X: String #any, Y: Any #any, Z: Any #any]() =>\n"
    "    iftype X! <: String box then\n"
    "      iftype (Y, Z) <: Pair[X] then None end\n"
    "    end";
  TearDown();
  SetUp();
  TEST_ERROR(src, "not enough type arguments");
}

TEST_F(IftypeTest, AliasDefaultInTupleConditionUnderModifiedGuard)
{
  const char* src =
    "type Pair[A: String #read, B: A = B->String ref] is (U8, U8)\n"
    "primitive P\n"
    "  fun f[X: String #any, Y: Any #any, Z: Any #any]() => None\n"
    "  fun f[X: String #any, Y: Any #any, Z: Any #any]()\n"
    "    iftype X! <: String val\n"
    "  =>\n"
    "    iftype (Y, Z) <: Pair[X] then None end";

  DO(test_compile(src, "verify"));
}

// Finding the default needs the finished narrowing of X. The flatten pass still
// has to get the unfinished one, because it checks the condition on that.
TEST_F(IftypeTest, AliasDefaultInTupleConditionKeepsConditionChecks)
{
  const char* rights[] = {"X val", "(String val & X)"};

  for(const char* right : rights)
  {
    std::string src =
      "type Pair[A: String #read, B: A = B->String ref] is (U8, U8)\n"
      "primitive P\n"
      "  fun f[X: String #any, Y: Any #any, Z: Any #any]() =>\n"
      "    iftype X! <: " + std::string(right) + " then\n"
      "      iftype (Y, Z) <: Pair[X] then None end\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_2(src.c_str(),
      "type parameter 'X' can't appear directly in its own constraint",
      "not enough type arguments");
  }
}

// The default needs the capability of X. Finding it from an alias that's
// infinitely recursive might not end.
TEST_F(IftypeTest, AliasDefaultInTupleConditionUnderInfinitelyRecursiveAlias)
{
  const char* aliases[] = {
    "type Bad[Q: Any #any] is (Q | Bad[Q])\n",
    "type Bad[Q: Any #any] is (Q | Bad[Array[Q] val])\n",
    "type Bad[Q: Any #any] is Bad[Array[Q] val]\n",
    "type Bad[Q: Any #any] is (Q | (U8, Bad[Q]))\n"};
  const char* methods[] = {
    "  fun f[X: String #any, Y: Any #any, Z: Any #any]() =>\n"
    "    iftype X <: Bad[String val] then BODY end\n",
    "  fun f[X: String #any, Y: Any #any, Z: Any #any]() =>\n"
    "    iftype X! <: Bad[String val] then BODY end\n",
    "  fun f[X: String #any, V: Bad[String val], Y: Any #any,\n"
    "    Z: Any #any]()\n"
    "  =>\n"
    "    iftype X! <: V then BODY end\n",
    "  fun f[X: Bad[String val], Y: Any #any, Z: Any #any]() =>\n"
    "    BODY\n"};

  for(const char* alias : aliases)
  {
    for(const char* m : methods)
    {
      std::string method = m;
      method.replace(method.find("BODY"), 4,
        "iftype (Y, Z) <: Pair[X] then None end");
      std::string src = std::string(alias) +
        "type Pair[A: String #read, B: A = B->String ref] is (U8, U8)\n"
        "primitive P\n" + method;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERROR(src.c_str(), "the supertype in an iftype condition can't use "
        "a type alias that is infinitely recursive");
      DO(check_frame_contains(0,
        "a type parameter of the supertype has the alias in its constraint"));
      DO(check_frame_contains(0, "type alias 'Bad' is declared here"));
    }
  }
}
