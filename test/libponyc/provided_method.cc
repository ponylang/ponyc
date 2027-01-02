#include <gtest/gtest.h>
#include <platform.h>

#include <ast/error.h>
#include <ast/frame.h>
#include <ast/treecheck.h>
#include <codegen/genopt.h>
#include <pass/traits.h>
#include <pkg/package.h>

#include <string.h>

#include <filesystem>
#include <fstream>
#include <vector>

#include "util.h"

// An error in code a trait provides is reported once, where the code is
// written, with no note. An error found in a provided method because of the
// type that provides it carries the note "in method 'm' inherited by C from
// T". An error in a type's own code carries no such note.
class ProvidedMethodTest : public PassTest
{
protected:
  // For each error reported, the provider note it carries, or "" for none.
  std::vector<std::string> provided_notes()
  {
    std::vector<std::string> notes;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      std::string note;

      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      {
        if((strncmp(f->msg, PROVIDED_NOTE_START,
          strlen(PROVIDED_NOTE_START)) == 0) &&
          (strstr(f->msg, PROVIDED_NOTE_INHERITED) != NULL))
          note = f->msg;
      }

      notes.push_back(note);
    }

    return notes;
  }
};

TEST_F(ProvidedMethodTest, ErrorInProvidedBodyReportedOnce)
{
  // f's body is checked in T, and the error is reported once, at T, with no
  // note.
  const char* src =
    "trait T\n"
    "  fun f(): U8 => \"x\"\n"

    "class C is T\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
}

TEST_F(ProvidedMethodTest, ErrorInGuardedSpecializationReportedOnce)
{
  // The specialization of f whose guard holds for C's U8 is checked in T, and
  // the error in its body is reported once, at T, with no note.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8 val => \"x\"\n"

    "class C is T[U8]\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
}

TEST_F(ProvidedMethodTest, ErrorInProvidedDefaultArgumentReportedOnce)
{
  // The default is checked in T, which declares it, and reported once, with
  // no note; the call that uses it reports nothing.
  const char* src =
    "trait T\n"
    "  fun f(x: U8 = \"s\"): U8 => x\n"

    "class C is T\n"

    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
}

TEST_F(ProvidedMethodTest, ErrorInTraitLiteralReportedOnce)
{
  // C is declared before T. The class made from the literal in T's m is
  // checked with T, and its error is reported once, with no note.
  const char* src =
    "class C is T\n"

    "trait T\n"
    "  fun m(): Any val =>\n"
    "    let v: U8 = 1\n"
    "    object val fun k(): String => v.add(1) end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
}

TEST_F(ProvidedMethodTest, ProviderErrorsPrintTheSameInImmediateMode)
{
  // One program for each check that depends on the type providing the method:
  // the first has two errors in one method, and the second an error that
  // continues after the note.
  const char* cases[][2] = {
    {
      "trait T\n"
      "  fun ref _init() ? => error\n"

      "primitive P is T\n",

      "in method '_init' inherited by P from T"
    },
    {
      "trait T\n"
      "  fun f(): Any tag => this\n"

      "struct S is T\n",

      "in method 'f' inherited by S from T"
    }
  };

  for(auto& test_case : cases)
  {
    SCOPED_TRACE(test_case[0]);
    std::string printed[2];

    for(int immediate = 0; immediate < 2; immediate++)
    {
      TearDown();
      SetUp();
      errors_set_immediate(opt.check.errors, immediate == 1);

      testing::internal::CaptureStderr();
      test_error(test_case[0], "final");
      errors_print(opt.check.errors);
      printed[immediate] = testing::internal::GetCapturedStderr();
      ASSERT_FALSE(HasFatalFailure());
    }

    ASSERT_NE(std::string::npos, printed[0].find(test_case[1]));
    ASSERT_EQ(printed[0], printed[1]);
  }
}

TEST_F(ProvidedMethodTest, ProviderErrorHasNote)
{
  // A ref _init is fine in T, but not in the primitive P that provides T.
  // The error is P's, so it names the method and where P got it.
  const char* src =
    "trait T\n"
    "  fun ref _init() => None\n"

    "primitive P is T\n";

  const char* errs[] = {
    "a primitive _init method must use box as the receiver capability", NULL};
  DO(test_expected_errors(src, "verify", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("in method '_init' inherited by P from T", notes[0]);
}

TEST_F(ProvidedMethodTest, OwnCodeHasNoNote)
{
  // The same error in a class's own method, beside a method it inherits.
  const char* src =
    "trait T\n"
    "  fun g(): U8 => 0\n"

    "class C is T\n"
    "  fun f(): U8 => \"x\"\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
}

TEST_F(ProvidedMethodTest, ErrorInAbstractDefaultReportedOnceThroughTraitChain)
{
  // g is abstract. S1 and S2 take its signature from T0, so its default is
  // checked once, in T0, where it is written.
  const char* src =
    "trait T0\n"
    "  fun g(x: U8 = \"bad\"): U8\n"

    "trait S1 is T0\n"
    "trait S2 is S1\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
  ASSERT_EQ(2U, errors_get_first(opt.check.errors)->line);
}

TEST_F(ProvidedMethodTest,
  ErrorInAbstractDefaultReportedOnceThroughInterfaceChain)
{
  const char* src =
    "interface I0\n"
    "  fun g(x: U8 = \"bad\"): U8\n"

    "interface I1 is I0\n"
    "trait S2 is I1\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
  ASSERT_EQ(2U, errors_get_first(opt.check.errors)->line);
}

TEST_F(ProvidedMethodTest, ErrorInAbstractDefaultReportedOnceThroughDiamond)
{
  // S takes g from T0 along two paths, through A and through B.
  const char* src =
    "trait T0\n"
    "  fun g(x: U8 = \"bad\"): U8\n"

    "trait A is T0\n"
    "trait B is T0\n"
    "trait S is (A & B)\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
  ASSERT_EQ(2U, errors_get_first(opt.check.errors)->line);
}

TEST_F(ProvidedMethodTest, ErrorInRedeclaredAbstractDefaultReportedWhereWritten)
{
  // S1 writes g again with its own default. That default is S1's, and S2
  // takes it from S1.
  const char* src =
    "trait T0\n"
    "  fun g(x: U8 = 1): U8\n"

    "trait S1 is T0\n"
    "  fun g(x: U8 = \"bad\"): U8\n"

    "trait S2 is S1\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
  ASSERT_EQ(4U, errors_get_first(opt.check.errors)->line);
}

TEST_F(ProvidedMethodTest, ErrorInAbstractDefaultInOtherPackageReportedOnce)
{
  add_module("lib",
    "trait T0\n"
    "  fun g(x: U8 = \"bad\"): U8");

  const char* src =
    "use l = \"lib\"\n"

    "trait S1 is l.T0\n"
    "trait S2 is S1\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
  errormsg_t* e = errors_get_first(opt.check.errors);
  // lib's line 2, column 17, is the default. The main source's line 2 is
  // shorter than that.
  ASSERT_EQ(2U, e->line);
  ASSERT_EQ(17U, e->pos);
}

TEST_F(ProvidedMethodTest, PrivateNameInAbstractDefaultFromOtherPackage)
{
  // _Priv is visible where g's default is written, in lib.
  add_module("lib",
    "primitive _Priv\n"
    "  fun v(): U8 => 1\n"

    "trait T0\n"
    "  fun g(x: U8 = _Priv.v()): U8");

  const char* src =
    "use l = \"lib\"\n"

    "trait S1 is l.T0\n"
    "trait S2 is S1\n";

  DO(test_compile(src, "expr"));
}

TEST_F(ProvidedMethodTest, AbstractMethodUnderTwoSetsOfTypeArgumentsInTrait)
{
  // S takes T0 under two sets of type arguments, and takes only g's signature.
  const char* src =
    "trait T0[A]\n"
    "  fun g(x: U8 = 1): U8\n"

    "trait S is (T0[U8] & T0[U16])\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ProvidedMethodTest,
  ErrorInAbstractMethodGroupDefaultReportedOnceThroughTraitChain)
{
  const char* src =
    "trait T0[A]\n"
    "  fun g(x: U8 = 1): U8\n"
    "  fun g(x: U8 = \"bad\"): U8 iftype A <: U8\n"

    "trait S1[A] is T0[A]\n"
    "trait S2[A] is S1[A]\n";

  const char* errs[] = {
    "default argument is not a subtype of the parameter type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(ProvidedMethodTest, OtherMethodsCountedUnderTwoSetsOfTypeArguments)
{
  // C gets T0's methods under two sets of type arguments, through S. It defines
  // g and h, and neither f nor i. h is abstract in T0.
  const char* src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"
    "  fun g(): U8 => 1\n"
    "  fun h(x: U8 = 1): U8\n"
    "  fun i(): U8 => 1\n"

    "trait S is (T0[U8] & T0[U16])\n"

    "class C is S\n"
    "  fun g(): U8 => 2\n"
    "  fun h(x: U8 = 1): U8 => x\n";

  const char* errs[] = {
    "C can't take T0's method 'f', because S provides it under two sets of "
      "type arguments, T0[U8 val] and T0[U16 val]", NULL};
  const char* frame0[] = {
    "T0[U8 val] comes from here",
    "T0[U16 val] comes from here",
    "the method is here; giving C its own 'f' resolves this",
    "C takes 1 more of T0's methods this way",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(ProvidedMethodTest, MethodUnderTwoSetsOfTypeArgumentsInTrait)
{
  // S and I have no body for f, and C defines it.
  const char* src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"

    "trait S is (T0[U8] & T0[U16])\n"
    "interface I is S\n"

    "class C is (I & S)\n"
    "  new create() => None\n"
    "  fun f(): U8 => 2\n"

    "primitive P\n"
    "  fun f(s: S, i: I): U8 => s.f() + i.f()\n"

    "actor Main\n"
    "  new create(env: Env) => P.f(C, C)\n";

  DO(test_compile(src, "reach"));
}

TEST_F(ProvidedMethodTest, TraitHasNoBodyForMethodUnderTwoSets)
{
  const char* src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"

    "trait S is (T0[U8] & T0[U16])\n"
    "interface I is S\n"
    "trait One is T0[U8]\n";

  DO(test_compile(src, "flow"));

  auto body = [this](const char* name)
  {
    ast_t* f = ast_get(lookup_type(name), stringtab(opt.strtab, "f"));
    return ast_id(ast_childidx(f, 7));
  };

  EXPECT_EQ(TK_NONE, body("S"));
  EXPECT_EQ(TK_NONE, body("I"));
  EXPECT_NE(TK_NONE, body("One"));
}

TEST_F(ProvidedMethodTest, EachTypeGetsTheErrorForTwoSetsInItsTrait)
{
  const char* src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"

    "trait S is (T0[U8] & T0[U16])\n"

    "class C is S\n"
    "primitive P is (S & T0[U8])\n"
    "primitive Q is (T0[U32] & S)\n"
    "struct R is S\n"
    "actor Act is S\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object is S end\n";

  const char* errs[] = {
    "C can't take T0's method 'f', because S provides it under two sets of "
      "type arguments",
    "P can't take T0's method 'f', because S provides it under two sets of "
      "type arguments",
    "Q can't take T0's method 'f', because S provides it under two sets of "
      "type arguments",
    "R can't take T0's method 'f', because S provides it under two sets of "
      "type arguments",
    "Act can't take T0's method 'f', because S provides it under two sets of "
      "type arguments",
    "an object literal can't take T0's method 'f', because S provides it under "
      "two sets of type arguments", NULL};

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(ProvidedMethodTest, TraitThatDeclaresMethodEndsTwoSetsBelowIt)
{
  // M declares f again, so C doesn't get the f that has two sets in S.
  const char* src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"

    "trait S is (T0[U8] & T0[U16])\n"
    "trait M is S\n"
    "  fun f(): U8 => 2\n"

    "class C is M\n";

  DO(test_compile(src, "verify"));

  // Without a body in M, C's only conflict is between T0's body and M's
  // declaration.
  const char* abstract_src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"

    "trait S is (T0[U8] & T0[U16])\n"
    "trait M is S\n"
    "  fun f(): U8\n"

    "class C is (M & T0[U8])\n";

  const char* errs[] = {
    "method 'f' is provided both with and without a body, local "
      "disambiguation required", NULL};
  DO(test_expected_errors(abstract_src, "verify", errs));
}

TEST_F(ProvidedMethodTest, TwoSetsInTraitWithGuardThatProviderDecides)
{
  // C's type arguments decide T0's guard. The body in T0 depends on A, and S
  // gets it for A and for U8.
  for(const char* provides :
    {"(T0[A, B] & T0[U8, B])", "(T0[U8, B] & T0[A, B])"})
  {
    std::string src =
      "trait T0[A: Any val, B: Any val]\n"
      "  fun f(): U8 => 1\n"
      "  fun f(): U8 iftype B <: U8 => iftype A <: U8 then 2 else 3 end\n"

      "trait S[A: Any val, B: Any val] is " + std::string(provides) + "\n"

      "class C is S[U16, U8]\n"
      "class D is S[U8, U8]\n";

    const char* errs[] = {
      "C can't take T0's method 'f', because S provides it under two sets of "
        "type arguments",
      "D can't take T0's method 'f', because S provides it under two sets of "
        "type arguments", NULL};

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(ProvidedMethodTest, TwoSetsInTraitForGuardedMethodAlone)
{
  // C defines the unguarded f. The guarded f is under two sets in S, and C's
  // type arguments make its guard `T <: U8`.
  for(const char* provides : {"(T0[X, Y] & T0[X, Z])", "(T0[X, Z] & T0[X, Y])"})
  {
    std::string src =
      "trait T0[A: Any val, B: Any val]\n"
      "  fun f[T: Any val](): U8 => 1\n"
      "  fun f[T: Any val](): U8 iftype T <: A =>\n"
      "    iftype B <: U16 then 2 else 3 end\n"

      "trait S[X: Any val, Y: Any val, Z: Any val] is " +
        std::string(provides) + "\n"

      "class C is S[U8, U16, U32]\n"
      "  fun f[T: Any val](): U8 => 4\n";

    const char* errs[] = {
      "C can't take T0's method 'f', because S provides it under two sets of "
        "type arguments", NULL};
    const char* frame0[] = {
      "comes from here",
      "comes from here",
      "the method is here; giving C its own 'f' with this guard resolves this",
      NULL
    };
    const char** frames[] = {frame0, NULL};

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    DO(test_expected_error_frames(src.c_str(), "verify", errs, frames));
  }
}

TEST_F(ProvidedMethodTest, TwoSetsInTraitForOneOfTwoGuardsMadeEqual)
{
  // One T0 gives S an f guarded by `X <: U8 and T <: U8`, and another gives it
  // one guarded by `T <: U8`. C's type arguments make those the same, but the
  // types S lists must have the same guards in S's own terms.
  for(const char* provides : {
    "(T0[X, U16] & T0[U8, U16] & T0[U8, Y])",
    "(T0[U8, U16] & T0[U8, Y] & T0[X, U16])",
    "(T0[U8, U16] & T0[X, U16] & T0[X, Y])",
    "(T0[X, U16] & T0[X, Y] & T0[U8, U16])"})
  {
    SCOPED_TRACE(provides);
    std::string src =
      "trait T0[A: Any val, B: Any val]\n"
      "  fun f[T: Any val](): U8 => 1\n"
      "  fun f[T: Any val](): U8 iftype A <: U8 and T <: U8 =>\n"
      "    iftype B <: U16 then 2 else 3 end\n"

      "trait S[X: Any val, Y: Any val] is " + std::string(provides) + "\n"

      "class C is S[U8, U16]\n"
      "  fun f[T: Any val](): U8 => 4\n";

    const char* errs[] = {
      "provided types have different iftype specializations of method 'f', "
        "local unguarded method and specialization required", NULL};

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(ProvidedMethodTest, TwoSetsInTraitForOneOfTwoGuardsInTheSameOrder)
{
  // Both types S lists have the same guards in the same order, but the bodies
  // are under two sets of type arguments.
  for(const char* provides : {
    "(T0[X, U16, U8] & T0[X, Y, U8])",
    "(T0[X, Y, U8] & T0[X, U16, U8])"})
  {
    SCOPED_TRACE(provides);
    std::string src =
      "trait T0[A: Any val, B: Any val, D: Any val]\n"
      "  fun f[T: Any val](): U8 => 1\n"
      "  fun f[T: Any val](): U8 iftype A <: U8 and T <: U8 =>\n"
      "    iftype B <: U16 then 2 else 3 end\n"
      "  fun f[T: Any val](): U8 iftype D <: U8 and T <: U8 =>\n"
      "    iftype B <: U16 then 5 else 6 end\n"

      "trait S[X: Any val, Y: Any val] is " + std::string(provides) + "\n"

      "class C is S[U8, U32]\n"
      "  fun f[T: Any val](): U8 => 4\n";

    const char* errs[] = {
      "C can't take T0's method 'f', because S provides it under two sets of "
        "type arguments", NULL};

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(ProvidedMethodTest, TwoSetsFromTwoMethodsOfTraitThatProviderMakesOne)
{
  // S gets T0's guarded f once for X and once for Y. With C's type arguments
  // both guards hold, so the order of the list would decide which f runs.
  // That's an error in S.
  for(const char* provides : {"(T0[X] & T0[Y])", "(T0[Y] & T0[X])"})
  {
    std::string src =
      "trait T0[A: Any val]\n"
      "  fun f(): U8 => 1\n"
      "  fun f(): U8 iftype A <: (U8 | U16) =>\n"
      "    iftype A <: U8 then 2 else 3 end\n"

      "trait S[X: Any val, Y: Any val] is " + std::string(provides) + "\n"
      "  fun f(): U8 => 4\n"

      "class C is S[U8, U16]\n";

    const char* errs[] = {
      "provided types have different iftype specializations of method 'f', "
        "local unguarded method and specialization required", NULL};

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(ProvidedMethodTest, TwoSetsInTraitBesideAbstractMethod)
{
  for(const char* provides : {"(S & Abstract)", "(Abstract & S)"})
  {
    std::string src =
      "trait T0[A]\n"
      "  fun f(): U8 => 1\n"

      "trait S is (T0[U8] & T0[U16])\n"
      "trait Abstract\n"
      "  fun f(): U8\n"

      "class C is " + std::string(provides) + "\n";

    const char* errs[] = {
      "method 'f' is provided both with and without a body, local "
        "disambiguation required", NULL};

    errors_free(opt.check.errors);
    opt.check.errors = errors_alloc();
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(ProvidedMethodTest, SuppliedArgumentForAbstractDefaultThroughSubtrait)
{
  // The call supplies the argument, so it doesn't take g's default, but the
  // method type it gets through S2 holds the parameter and its default.
  const char* src =
    "trait T0\n"
    "  fun g(a: (String | None) = None): String\n"

    "trait S2 is T0\n"

    "class C is S2\n"
    "  fun g(a: (String | None) = None): String => \"c\"\n"

    "primitive P\n"
    "  fun f(s2: S2): String => s2.g(\"x\")\n"

    "actor Main\n"
    "  new create(env: Env) => P.f(C)\n";

  DO(test_compile(src, "reach"));
}

TEST_F(ProvidedMethodTest, SuppliedArgumentForProvidedDefaultThroughSubtrait)
{
  // As above, for a method with a body.
  const char* src =
    "trait T0\n"
    "  fun g(a: (String | None) = None): String => \"t\"\n"

    "trait S2 is T0\n"

    "class C is S2\n"

    "primitive P\n"
    "  fun f(s2: S2): String => s2.g(\"x\")\n"

    "actor Main\n"
    "  new create(env: Env) => P.f(C)\n";

  DO(test_compile(src, "reach"));
}

TEST_F(ProvidedMethodTest,
  SuppliedArgumentForAbstractMethodGroupDefaultThroughSubtrait)
{
  // As SuppliedArgumentForAbstractDefaultThroughSubtrait, for an abstract
  // method group.
  const char* src =
    "trait T0[A]\n"
    "  fun g(a: (String | None) = None): String\n"
    "  fun g(a: (String | None) = None): String iftype A <: U8\n"

    "trait S2[A] is T0[A]\n"

    "class C[A] is S2[A]\n"
    "  fun g(a: (String | None) = None): String => \"c\"\n"
    "  fun g(a: (String | None) = None): String iftype A <: U8 => \"u\"\n"

    "primitive P\n"
    "  fun f(s2: S2[U8]): String => s2.g(\"x\")\n"

    "actor Main\n"
    "  new create(env: Env) => P.f(C[U8])\n";

  DO(test_compile(src, "reach"));
}

TEST_F(ProvidedMethodTest,
  SuppliedArgumentForProvidedMethodGroupDefaultThroughSubtrait)
{
  // As above, for a method group with bodies.
  const char* src =
    "trait T0[A]\n"
    "  fun g(a: (String | None) = None): String => \"t\"\n"
    "  fun g(a: (String | None) = None): String iftype A <: U8 => \"u\"\n"

    "trait S2[A] is T0[A]\n"

    "class C[A] is S2[A]\n"

    "primitive P\n"
    "  fun f(s2: S2[U8]): String => s2.g(\"x\")\n"

    "actor Main\n"
    "  new create(env: Env) => P.f(C[U8])\n";

  DO(test_compile(src, "reach"));
}

TEST_F(ProvidedMethodTest, LoneSpecializationReportedWhereWritten)
{
  // T has no unguarded `f`. The error is at T, where `f` is written, and C,
  // which takes no method from T, gets no error of its own.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"

    "class C[A: Any val] is T[A]\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method", NULL};
  DO(test_expected_errors(src, "traits", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  ASSERT_EQ((size_t)2, e->line);
}

TEST_F(ProvidedMethodTest, NoteShowsTypeThatGivesMethodWhenGuardDiffers)
{
  // The guard of f isn't the same in S as in T after it is simplified. The note
  // still points to T in S's provides list, and not to U.
  const char* src =
    "trait U\n"

    "trait T[P: Any val]\n"
    "  fun f[X: P](): Any tag => None\n"
    "  fun f[X: P](): Any tag iftype P <: U8 and X <: U8 => this\n"

    "struct S[P: Any val] is\n"
    "  (U &\n"
    "  T[P])\n";

  const char* errs[] = {
    "a struct can't inherit a method that uses 'this' as a value", NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e->frame);
  ASSERT_STREQ("in method 'f' inherited by S from T", e->frame->msg);
  ASSERT_EQ((size_t)7, e->frame->line);
}

TEST_F(ProvidedMethodTest, StructThisAsValueOfSequence)
{
  // The value of a sequence is that of its last expression. So `this` there is
  // used in the way that the sequence is.
  struct
  {
    const char* body;
    bool accepted;
  } const cases[] = {
    {"(noop(); this).m()", true},
    {"((noop(); (noop(); this))).m()", true},
    {"(noop(); this).>noop().m()", true},
    {"(noop(); this).>m(); 1", true},
    {"if (noop(); this) is None then 1 else 2 end", true},
    {"let x = (noop(); this); 1", false},
    {"let x = (noop(); this).>m(); 1", false},
    {"Eat((noop(); this))", false},
    {"(noop(); this)~m(); 1", false},
    {"match (noop(); this) | let x: T box => 1 end", false},
    {"(if true then noop(); this else this end).m()", false}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.body);
    std::string src = std::string(
      "primitive Eat\n"
      "  fun apply(x: Any tag): U8 => 1\n"
      "trait T\n"
      "  fun box noop(): U8 => 1\n"
      "  fun box m(): U8 => 2\n"
      "  fun box f(): U8 => ") + c.body + "\n"
      "struct S is T\n";

    TearDown();
    SetUp();

    if(c.accepted)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {
        "a struct can't inherit a method that uses 'this' as a value", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(ProvidedMethodTest, StructCantInheritAddressofMethodOfThis)
{
  // The function that C gets with `addressof this.m` takes the trait's type, and
  // a struct isn't a subtype of the trait. A class is, so it can inherit the
  // method.
  const char* args[] = {
    "addressof this.m",
    "addressof m",
    "addressof this.g[U8]",
    "addressof g[U8]",
    "addressof this.bare",
    "addressof this.go",
    "addressof (noop(); this).m",
    "addressof (noop(); this).g[U8]",
    "addressof (this.>noop()).m",
    "addressof (this.>noop()).g[U8]"};

  const std::string trait =
    "use @reg[None](...)\n"
    "trait T\n"
    "  fun box noop(): U8 => 1\n"
    "  fun box m(): U8 => 2\n"
    "  fun box g[A: Any val](): U8 => 3\n"
    "  fun @bare(): U8 => 4\n"
    "  fun tag go(): None => None\n"
    "  fun box f(): None => ";
  std::string all = trait + "None\n";

  for(const char* arg : args)
  {
    SCOPED_TRACE(arg);
    all += std::string("    @reg(") + arg + ")\n";

    TearDown();
    SetUp();
    std::string src = trait + "@reg(" + arg + ")\nstruct S is T\n";
    const char* errs[] = {
      "a struct can't inherit a method that uses 'this' as a value", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }

  TearDown();
  SetUp();
  DO(test_compile((all + "class C is T\n").c_str(), "verify"));
}

TEST_F(ProvidedMethodTest, StructInheritsFFICallThatDoesNotTakeThis)
{
  // The value that a method of `this` returns isn't `this`.
  const char* src =
    "use @reg[None](...)\n"
    "primitive P\n"
    "  fun p(): U8 => 1\n"
    "trait T\n"
    "  fun box m(): U8 => 2\n"
    "  fun box f(): None => @reg(m(), addressof P.p)\n"
    "struct S is T\n";

  DO(test_compile(src, "verify"));
}

// The bodies of a method that C gets from T. In all but the last one, has_next
// and next are called on `this`, so they can only be those of C.
static const struct
{
  const char* body;
  bool on_this;
} loops_over_this[] = {
  {"for x in this do None end", true},
  {"for x in (noop(); this) do None end", true},
  {"for x in this.>noop() do None end", true},
  {"for (x, y) in (this, this) do None end", true},
  {"for (x, y) in (this.>noop(), (noop(); this)) do None end", true},
  {"for x in this do for y in this do None end end", true},
  {"let i = this; while i.has_next() do try i.next()? end end", false}};

#define ITERATOR_TRAIT(body) \
  "trait T\n" \
  "  fun ref has_next(): Bool => false\n" \
  "  fun ref next(): U8 ? => error\n" \
  "  fun ref noop(): None => None\n" \
  "  fun ref drain(): None => " + (body) + "\n"

TEST_F(ProvidedMethodTest, ForLoopOverThisInFinal)
{
  for(auto& loop : loops_over_this)
  {
    SCOPED_TRACE(loop.body);
    std::string src = std::string(ITERATOR_TRAIT(std::string(loop.body))
      "class C is T\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun _final() => C.drain()\n");

    TearDown();
    SetUp();

    if(loop.on_this)
    {
      DO(test_compile(src.c_str(), "final"));
    } else {
      const char* errs[] = {
        "_final cannot create actors or send messages", NULL};
      DO(test_expected_errors(src.c_str(), "final", errs));
    }
  }
}

TEST_F(ProvidedMethodTest, ForLoopOverThisWhileFieldIsConsumed)
{
  for(auto& loop : loops_over_this)
  {
    SCOPED_TRACE(loop.body);
    std::string src = std::string(ITERATOR_TRAIT(std::string(loop.body))
      "class Boxed\n"
      "primitive Sink\n"
      "  fun apply(b: Boxed iso) => None\n"
      "class C is T\n"
      "  var b: Boxed iso = recover Boxed end\n"
      "  fun ref f() =>\n"
      "    b = (Sink(consume b); drain(); recover Boxed end)\n");

    TearDown();
    SetUp();

    if(loop.on_this)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {"can't call 'drain' while 'b' is consumed", NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

// C has its own next, which does what the caller doesn't allow. The errors show
// that a loop over `this` is checked with that next.
TEST_F(ProvidedMethodTest, ForLoopOverThisChecksOverridingNext)
{
  for(auto& loop : loops_over_this)
  {
    SCOPED_TRACE(loop.body);
    std::string t = ITERATOR_TRAIT(std::string(loop.body));

    TearDown();
    SetUp();

    std::string sends = t +
      "actor A\n"
      "class C is T\n"
      "  fun ref next(): U8 ? => A; error\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun _final() => C.drain()\n";
    const char* final_errs[] = {
      "_final cannot create actors or send messages", NULL};
    DO(test_expected_errors(sends.c_str(), "final", final_errs));

    TearDown();
    SetUp();

    std::string uses_b = t +
      "class Boxed\n"
      "  fun size(): U8 => 0\n"
      "primitive Sink\n"
      "  fun apply(b: Boxed iso) => None\n"
      "class C is T\n"
      "  var b: Boxed iso = recover Boxed end\n"
      "  fun ref next(): U8 ? => b.size(); error\n"
      "  fun ref f() =>\n"
      "    b = (Sink(consume b); drain(); recover Boxed end)\n";
    const char* field_errs[] = {
      "can't call 'drain' while 'b' is consumed", NULL};
    DO(test_expected_errors(uses_b.c_str(), "verify", field_errs));
  }
}

TEST_F(ProvidedMethodTest, StructCantInheritForLoopOverThis)
{
  for(auto& loop : loops_over_this)
  {
    SCOPED_TRACE(loop.body);
    std::string src = std::string(ITERATOR_TRAIT(std::string(loop.body))
      "struct S is T\n");

    TearDown();
    SetUp();
    const char* errs[] = {
      "a struct can't inherit a method that uses 'this' as a value", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(ProvidedMethodTest, DefaultArgumentFromTraitWhenGuardDiffers)
{
  // T's specialization always holds in T[String, String], so a type that
  // provides that directly doesn't get the unguarded f. Through N, C gets both.
  // The default argument has to be checked in T, because only T's package has
  // _Default.
  const char* pkg =
    "primitive _Default\n"
    "  fun apply(): U8 => 7\n"

    "trait T[P: Any #any, S: Any #any]\n"
    "  fun f[X: P, Y: X](n: U8 = _Default()): U8 => n\n"
    "  fun f[X: P, Y: X](n: U8 = _Default()): U8\n"
    "    iftype X <: P and S <: X => 1\n"

    "trait N[A: Any #any] is T[A, A]\n";

  const char* src =
    "use \"pkg\"\n"

    "class C is N[String]\n"

    "actor Main\n"
    "  new create(env: Env) => C.f[String, String]()\n";

  module_add_magic_src("pkg", pkg, &opt);
  DO(test_compile(src, "verify"));
}

TEST_F(ProvidedMethodTest, NoteShowsProvidedTypeThatGivesMethodWhenGuardDiffers)
{
  // S's guard isn't the one in T, because Z <: U8 always holds in T[P, U8].
  const char* src =
    "trait T[P: Any val, Z: Any val]\n"
    "  fun f[X: P](): Any tag => None\n"
    "  fun f[X: P](): Any tag iftype Z <: U8 and P <: U8 and X <: U8 => this\n"

    "trait O\n"
    "  fun g() => None\n"

    "struct S[P: Any val] is\n"
    "  (O &\n"
    "  T[P, U8])\n"
    "  fun f[X: P](): Any tag => None\n";

  const char* errs[] = {
    "a struct can't inherit a method that uses 'this' as a value", NULL};
  DO(test_expected_errors(src, "verify", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e->frame);
  ASSERT_STREQ("in method 'f' inherited by S from T", e->frame->msg);
  ASSERT_EQ((size_t)8, e->frame->line);
}

TEST_F(ProvidedMethodTest, InheritedExhaustiveMatchWhenSubtypeNarrowsReturn)
{
  // Regression for #4612: class B narrows union() from (Prim | None) to Prim;
  // the inherited exhaustive match in A.match_it must not be re-checked against
  // the narrowed return type.
  const char* src =
    "primitive Prim\n"
    "  fun ignore() => None\n"

    "trait A\n"
    "  fun union(): (Prim | None)\n"
    "  fun match_it(): Bool =>\n"
    "    match \\exhaustive\\ union()\n"
    "    | let p: Prim =>\n"
    "      p.ignore()\n"
    "      true\n"
    "    | None =>\n"
    "      false\n"
    "    end\n"

    "class B is A\n"
    "  fun union(): Prim =>\n"
    "    Prim\n";

  DO(test_compile(src, "verify"));
}

TEST_F(ProvidedMethodTest, InheritedDefaultCallsPrivateMethodsInDefiningPackage)
{
  // Regression for #4613: inherited default bodies from another package may
  // call package-private methods of that package.
  const char* pkg =
    "trait T\n"
    "  fun _override(): (T | None)\n"
    "  fun _with_default() =>\n"
    "    match \\exhaustive\\ _override()\n"
    "    | let t: T =>\n"
    "      t._with_default()\n"
    "    | None =>\n"
    "      None\n"
    "    end\n"
    "  fun _get_opc(): OPC\n"
    "  fun _calling_private_on_other_type() =>\n"
    "    _get_opc()._private()\n"

    "class OPC\n"
    "  new create() => None\n"
    "  fun _private() => None\n";

  const char* src =
    "use \"pkg\"\n"

    "class C is T\n"
    "  fun _override(): (T | None) => None\n"
    "  fun _get_opc(): OPC => OPC\n";

  add_module("pkg", pkg);
  DO(test_compile(src, "verify"));
}

TEST_F(ProvidedMethodTest, InheritedDefaultResolvesNamesThroughAliasedUse)
{
  // Regression for #3737: names inside a trait's default body resolve in the
  // trait's defining package even when imported via an aliased `use`.
  const char* lib =
    "primitive LibPrimitive\n"

    "trait LibTrait\n"
    "  fun foo(): LibPrimitive => LibPrimitive\n";

  const char* src =
    "use l = \"lib\"\n"

    "actor Main is l.LibTrait\n"
    "  new create(env: Env) => None\n";

  add_module("lib", lib);
  DO(test_compile(src, "verify"));
}

TEST_F(ProvidedMethodTest, MatchWithoutElseInInheritedDefaultCompilesToIR)
{
  const char* src =
    "trait T\n"
    "  fun v(): (U8 | String)\n"
    "  fun f(): None =>\n"
    "    match v()\n"
    "    | let u: U8 => None\n"
    "    end\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()\n";

  DO(test_compile(src, "ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(ProvidedMethodTest, MatchWithoutElseInTraitLiteralOneFileCompilesToIR)
{
  const char* src =
    "interface Runner\n"
    "  fun apply(): None\n"
    "trait T\n"
    "  fun v(): (U8 | String)\n"
    "  fun mk(): Runner val =>\n"
    "    let x = v()\n"
    "    object val is Runner\n"
    "      fun apply(): None =>\n"
    "        match x\n"
    "        | let u: U8 => None\n"
    "        end\n"
    "    end\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => C.mk()()\n";

  DO(test_compile(src, "ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(ProvidedMethodTest, MatchWithoutElseInTraitLiteralTwoFilesCompilesToIR)
{
  // test_compile puts a package in one file; write a two-file package on disk.
  std::string dir = make_test_dir(
    testing::TempDir() + "ponyc_provided_method");

  struct DirGuard
  {
    std::string path;
    ~DirGuard()
    {
      std::error_code ec;
      std::filesystem::remove_all(path, ec);
      EXPECT_FALSE(ec) << ec.message();
    }
  } guard{dir};

  const char* main_src =
    "class C is T\n"
    "  new create() => None\n"
    "  fun v(): U8 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => C.mk()()\n";

  const char* t_src =
    "interface Runner\n"
    "  fun apply(): None\n"
    "trait T\n"
    "  fun v(): (U8 | String)\n"
    "  fun mk(): Runner val =>\n"
    "    let x = v()\n"
    "    object val is Runner\n"
    "      fun apply(): None =>\n"
    "        match x\n"
    "        | let u: U8 => None\n"
    "        end\n"
    "    end\n";

  {
    std::ofstream main_file(dir + "/main.pony", std::ios::binary);
    main_file << main_src;
    main_file.close();
    ASSERT_TRUE(main_file.good());

    std::ofstream t_file(dir + "/t.pony", std::ios::binary);
    t_file << t_src;
    t_file.close();
    ASSERT_TRUE(t_file.good());
  }

  add_module("builtin", default_builtin());
  ASSERT_TRUE(limit_passes(&opt, "final"));
  program = program_load(stringtab(opt.strtab, dir.c_str()), &opt);
  if(program == NULL)
    errors_print(opt.check.errors);
  ASSERT_NE((ast_t*)NULL, program);

  DO(test_compile_resume("ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(ProvidedMethodTest, UnprovidedTraitBodiesAndOverloadsCompile)
{
  struct Case
  {
    const char* name;
    const char* src;
  } const cases[] = {
    {"trait_as_cast_without_inheritor",
      "trait T\n"
      "  fun mk(): (U8 | None)\n"
      "  fun f(): U8 => try mk() as U8 else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"local_inferred_from_abstract_result_unprovided_trait",
      "trait T\n"
      "  fun get(): (U64 | None)\n"
      "  fun f(): String =>\n"
      "    var x = get()\n"
      "    x = None\n"
      "    \"ok\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"},
    {"overlapping_guarded_overloads_without_inheritor",
      "trait T[A: Any val, B: Any val]\n"
      "  fun d(a: A): String => \"default\"\n"
      "  fun d(a: A): String iftype A <: Array[B] val => \"arrB\"\n"
      "  fun d(a: A): String iftype A <: Array[U8] val => \"arrU8\"\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_compile(c.src, "reach"));
  }
}

TEST_F(ProvidedMethodTest, PrivateTypeArgumentFromOtherPackageTraitOrAlias)
{
  const char* l_src =
    "interface val HasName\n"
    "  fun name(): String\n"
    "trait T[A: HasName val]\n"
    "  fun say(x: A): String => x.name()\n";

  const char* q_decls[] = {
    "trait Fooable is l.T[_Mine]\n",
    "type Fooable is l.T[_Mine]\n"
  };

  for(const char* decl : q_decls)
  {
    SCOPED_TRACE(decl);
    TearDown();
    SetUp();

    add_module("l", l_src);
    std::string q_src =
      "use l = \"l\"\n"
      "primitive _Mine\n"
      "  fun name(): String => \"q's private Mine\"\n" +
      std::string(decl) +
      "primitive Make\n"
      "  fun mine(): HasMine => _Mine\n"
      "type HasMine is l.HasName val\n";
    add_module("q", q_src.c_str());

    const char* src =
      "use q = \"q\"\n"
      "class C is q.Fooable\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    DO(test_compile(src, "reach"));
  }
}

TEST_F(ProvidedMethodTest, ProvidedMethodsOmitBodiesUntilAttach)
{
  const char* src =
    "trait Base\n"
    "  fun f(): U8 =>\n"
    "    let local_val: U8 = 1\n"
    "    local_val\n"
    "  fun abs(): U8\n"
    "  fun mk(): Base val =>\n"
    "    object is Base\n"
    "      fun abs(): U8 => 0\n"
    "    end\n"
    "trait Sub is Base\n"
    "interface Iface is Base\n"
    "class Concrete is Sub\n"
    "  fun abs(): U8 => 0\n"
    "trait TagBase\n"
    "  be notify() =>\n"
    "    let be_local: U8 = 5\n"
    "trait TagSub is TagBase\n"
    "actor Receiver is TagSub\n"
    "trait Other\n"
    "  fun f(): U8 =>\n"
    "    let other_val: U8 = 2\n"
    "    other_val\n"
    "trait Ambig is (Base & Other)\n"
    "trait Gen[A]\n"
    "  fun g(): U8 =>\n"
    "    let gen_val: U8 = 3\n"
    "    gen_val\n"
    "trait TwoSets is (Gen[U8] & Gen[U16])\n";

  auto find_anon_trait_entity = [this]() -> ast_t*
  {
    for(ast_t* mod = ast_child(program); mod != NULL; mod = ast_sibling(mod))
    {
      for(ast_t* file = ast_child(mod); file != NULL; file = ast_sibling(file))
      {
        for(ast_t* entity = ast_child(file); entity != NULL;
          entity = ast_sibling(entity))
        {
          if(((ast_id(entity) == TK_CLASS) ||
              (ast_id(entity) == TK_PRIMITIVE)) &&
            ast_has_annotation(entity, ANON_TRAIT_ANNOTATION, opt.strtab))
            return entity;
        }
      }
    }

    return NULL;
  };

  for(const char* pass : {"traits", "refer", "expr"})
  {
    SCOPED_TRACE(pass);
    TearDown();
    SetUp();
    opt.check_tree = true;
    DO(test_compile(src, pass));

    const char* local_val = stringtab(opt.strtab, "local_val");
    const char* other_val = stringtab(opt.strtab, "other_val");
    const char* be_local = stringtab(opt.strtab, "be_local");
    const char* gen_val = stringtab(opt.strtab, "gen_val");

    ast_t* base_f = lookup_member("Base", "f");
    ASSERT_NE((void*)NULL, base_f);
    EXPECT_EQ(TK_SEQ, ast_id(ast_childidx(base_f, 7)));
    EXPECT_FALSE(ast_checkflag(base_f, AST_FLAG_PROVIDED_BODY));
    EXPECT_NE((void*)NULL, symtab_find(ast_get_symtab(base_f), local_val, NULL));

    for(const char* type : {"Sub", "Iface", "Concrete"})
    {
      SCOPED_TRACE(type);
      ast_t* f = lookup_member(type, "f");
      ASSERT_NE((void*)NULL, f);
      EXPECT_EQ(TK_NONE, ast_id(ast_childidx(f, 7)));
      EXPECT_TRUE(ast_checkflag(f, AST_FLAG_PROVIDED_BODY));
      EXPECT_EQ(NULL, symtab_find(ast_get_symtab(f), local_val, NULL));
    }

    for(const char* type : {"TagSub", "Receiver"})
    {
      SCOPED_TRACE(type);
      ast_t* notify = lookup_member(type, "notify");
      ASSERT_NE((void*)NULL, notify);
      EXPECT_EQ(TK_BE, ast_id(notify));
      EXPECT_EQ(TK_NONE, ast_id(ast_childidx(notify, 7)));
      EXPECT_TRUE(ast_checkflag(notify, AST_FLAG_PROVIDED_BODY));
      EXPECT_EQ(NULL, symtab_find(ast_get_symtab(notify), be_local, NULL));
    }

    for(const char* type : {"Sub", "Iface"})
    {
      ast_t* abs = lookup_member(type, "abs");
      ASSERT_NE((void*)NULL, abs);
      EXPECT_EQ(TK_NONE, ast_id(ast_childidx(abs, 7)));
      EXPECT_FALSE(ast_checkflag(abs, AST_FLAG_PROVIDED_BODY));
    }

    ast_t* ambig_f = lookup_member("Ambig", "f");
    ASSERT_NE((void*)NULL, ambig_f);
    EXPECT_EQ(TK_NONE, ast_id(ast_childidx(ambig_f, 7)));
    EXPECT_FALSE(ast_checkflag(ambig_f, AST_FLAG_PROVIDED_BODY));
    EXPECT_EQ(NULL, symtab_find(ast_get_symtab(ambig_f), local_val, NULL));
    EXPECT_EQ(NULL, symtab_find(ast_get_symtab(ambig_f), other_val, NULL));

    ast_t* two_g = lookup_member("TwoSets", "g");
    ASSERT_NE((void*)NULL, two_g);
    EXPECT_EQ(TK_NONE, ast_id(ast_childidx(two_g, 7)));
    EXPECT_TRUE(ast_checkflag(two_g, AST_FLAG_PROVIDED_BODY));
    EXPECT_EQ(NULL, symtab_find(ast_get_symtab(two_g), gen_val, NULL));

    // Base.mk's object literal creates an anonymous type during expr.
    if(strcmp(pass, "expr") == 0)
    {
      ast_t* anon_cls = find_anon_trait_entity();
      ASSERT_NE((void*)NULL, anon_cls);
      ast_t* anon_f = ast_get(anon_cls, stringtab(opt.strtab, "f"));
      ASSERT_NE((void*)NULL, anon_f);
      EXPECT_EQ(TK_NONE, ast_id(ast_childidx(anon_f, 7)));
      EXPECT_TRUE(ast_checkflag(anon_f, AST_FLAG_PROVIDED_BODY));
      EXPECT_EQ(NULL, symtab_find(ast_get_symtab(anon_f), local_val, NULL));
    }
  }

  TearDown();
  SetUp();
  opt.check_tree = true;
  DO(test_compile(src, "flow"));

  const char* local_val = stringtab(opt.strtab, "local_val");
  const char* other_val = stringtab(opt.strtab, "other_val");
  const char* be_local = stringtab(opt.strtab, "be_local");
  const char* gen_val = stringtab(opt.strtab, "gen_val");

  for(const char* type : {"Sub", "Iface", "Concrete"})
  {
    SCOPED_TRACE(type);
    ast_t* f = lookup_member(type, "f");
    ASSERT_NE((void*)NULL, f);
    EXPECT_EQ(TK_SEQ, ast_id(ast_childidx(f, 7)));
    EXPECT_FALSE(ast_checkflag(f, AST_FLAG_PROVIDED_BODY));
    EXPECT_NE((void*)NULL, symtab_find(ast_get_symtab(f), local_val, NULL));
  }

  for(const char* type : {"TagSub", "Receiver"})
  {
    SCOPED_TRACE(type);
    ast_t* notify = lookup_member(type, "notify");
    ASSERT_NE((void*)NULL, notify);
    EXPECT_EQ(TK_SEQ, ast_id(ast_childidx(notify, 7)));
    EXPECT_FALSE(ast_checkflag(notify, AST_FLAG_PROVIDED_BODY));
    EXPECT_NE((void*)NULL, symtab_find(ast_get_symtab(notify), be_local, NULL));
  }

  ast_t* anon_cls = find_anon_trait_entity();
  ASSERT_NE((void*)NULL, anon_cls);
  ast_t* anon_f = ast_get(anon_cls, stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, anon_f);
  EXPECT_EQ(TK_SEQ, ast_id(ast_childidx(anon_f, 7)));
  EXPECT_FALSE(ast_checkflag(anon_f, AST_FLAG_PROVIDED_BODY));
  EXPECT_NE((void*)NULL, symtab_find(ast_get_symtab(anon_f), local_val, NULL));

  for(const char* type : {"Sub", "Iface"})
  {
    ast_t* abs = lookup_member(type, "abs");
    ASSERT_NE((void*)NULL, abs);
    EXPECT_EQ(TK_NONE, ast_id(ast_childidx(abs, 7)));
    EXPECT_FALSE(ast_checkflag(abs, AST_FLAG_PROVIDED_BODY));
  }

  ast_t* ambig_f = lookup_member("Ambig", "f");
  ASSERT_NE((void*)NULL, ambig_f);
  EXPECT_EQ(TK_NONE, ast_id(ast_childidx(ambig_f, 7)));
  EXPECT_FALSE(ast_checkflag(ambig_f, AST_FLAG_PROVIDED_BODY));
  EXPECT_EQ(NULL, symtab_find(ast_get_symtab(ambig_f), local_val, NULL));
  EXPECT_EQ(NULL, symtab_find(ast_get_symtab(ambig_f), other_val, NULL));

  ast_t* two_g = lookup_member("TwoSets", "g");
  ASSERT_NE((void*)NULL, two_g);
  EXPECT_EQ(TK_NONE, ast_id(ast_childidx(two_g, 7)));
  EXPECT_FALSE(ast_checkflag(two_g, AST_FLAG_PROVIDED_BODY));
  EXPECT_EQ(NULL, symtab_find(ast_get_symtab(two_g), gen_val, NULL));
}

TEST_F(ProvidedMethodTest, DeferredNoneReturnInheritedThroughSubtrait)
{
  const char* src =
    "trait TB\n"
    "class A is TB\n"
    "type ViewNone[X: A #read] is X->None\n"
    "trait TDirect[X: (A val & TB val)]\n"
    "  fun direct(): X->None =>\n"
    "    let y: U32 = 1\n"
    "  fun aliased(): ViewNone[X] =>\n"
    "    let z: U32 = 2\n"
    "trait Sub[X: (A val & TB val)] is TDirect[X]\n"
    "class Concrete is Sub[A val]\n";

  for(const char* pass : {"traits", "expr"})
  {
    SCOPED_TRACE(pass);
    TearDown();
    SetUp();
    opt.check_tree = true;
    DO(test_compile(src, pass));

    for(const char* type : {"Sub", "Concrete"})
    {
      for(const char* name : {"direct", "aliased"})
      {
        ast_t* m = lookup_member(type, name);
        ASSERT_NE((void*)NULL, m);
        EXPECT_EQ(TK_NONE, ast_id(ast_childidx(m, 7)));
      }
    }
  }

  TearDown();
  SetUp();
  opt.check_tree = true;
  DO(test_compile(src, "verify"));

  for(const char* type : {"Sub", "Concrete"})
  {
    for(const char* name : {"direct", "aliased"})
    {
      ast_t* m = lookup_member(type, name);
      ASSERT_NE((void*)NULL, m);
      ast_t* body = ast_childidx(m, 7);
      ASSERT_EQ(TK_SEQ, ast_id(body));
      ASSERT_EQ(2u, ast_childcount(body));
      ast_t* last = ast_childlast(body);
      ASSERT_NE((void*)NULL, last);
      ASSERT_NE((void*)NULL, ast_type(last));
      EXPECT_TRUE(is_none(ast_type(last)));
      EXPECT_FALSE(ast_checkflag(m, AST_FLAG_PROVIDED_BODY));
    }
  }
}

TEST_F(ProvidedMethodTest,
  OverriddenDefaultAndCanonicalizedTemplatePreserveProvidedBody)
{
  // Mid's f gets AST_FLAG_OVERRIDDEN_DEFAULT while keeping
  // AST_FLAG_PROVIDED_BODY so K restores Base's default body.
  const char* overridden_src =
    "class C\n"
    "trait Base[Z: Any #any, W: Any #any, A: Any #any]\n"
    "  fun box f[X: (Z & W)](): (U8 | String) =>\n"
    "    let base_local: U8 = 0\n"
    "    base_local\n"
    "  fun box f[X: (Z & W)](): String iftype A <: U16 => \"\"\n"
    "  fun box f[X: (Z & W)](): U8 iftype Z <: W => 1\n"
    "  fun box f[X: (Z & W)](): U8 iftype X <: Z\n"
    "trait Mid[Z: Any #any, W: Any #any, A: Any #any] is Base[Z, W, A]\n"
    "class K[Z: C #read, W: C #read, A: Any #any] is Mid[Z, W, A]\n";

  opt.check_tree = true;
  DO(test_compile(overridden_src, "expr"));

  const char* base_local = stringtab(opt.strtab, "base_local");
  ast_t* mid_group = lookup_member("Mid", "f");
  ASSERT_NE((void*)NULL, mid_group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(mid_group));
  ast_t* mid_default = ast_child(mid_group);
  EXPECT_TRUE(ast_checkflag(mid_default, AST_FLAG_OVERRIDDEN_DEFAULT));
  EXPECT_EQ(TK_NONE, ast_id(ast_childidx(mid_default, 7)));
  EXPECT_TRUE(ast_checkflag(mid_default, AST_FLAG_PROVIDED_BODY));
  EXPECT_EQ(NULL, symtab_find(ast_get_symtab(mid_default), base_local, NULL));

  for(size_t i = 1; i <= 2; i++)
  {
    ast_t* spec = ast_childidx(mid_group, i);
    ASSERT_NE((void*)NULL, spec);
    EXPECT_EQ(TK_NONE, ast_id(ast_childidx(spec, 7)));
    EXPECT_TRUE(ast_checkflag(spec, AST_FLAG_PROVIDED_BODY));
  }

  TearDown();
  SetUp();
  opt.check_tree = true;
  DO(test_compile(overridden_src, "verify"));

  base_local = stringtab(opt.strtab, "base_local");
  mid_group = lookup_member("Mid", "f");
  ASSERT_NE((void*)NULL, mid_group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(mid_group));
  mid_default = ast_child(mid_group);
  EXPECT_EQ(TK_NONE, ast_id(ast_childidx(mid_default, 7)));
  EXPECT_FALSE(ast_checkflag(mid_default, AST_FLAG_PROVIDED_BODY));
  EXPECT_EQ(NULL, symtab_find(ast_get_symtab(mid_default), base_local, NULL));

  ast_t* k_group = lookup_member("K", "f");
  ASSERT_NE((void*)NULL, k_group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(k_group));
  ast_t* k_default = ast_child(k_group);
  EXPECT_EQ(TK_SEQ, ast_id(ast_childidx(k_default, 7)));
  EXPECT_FALSE(ast_checkflag(k_default, AST_FLAG_PROVIDED_BODY));
  EXPECT_NE((void*)NULL,
    symtab_find(ast_get_symtab(k_default), base_local, NULL));

  // Canonicalizing Base.f (A box -> A! under A: Any trn) refreshes Base's
  // template, triggers update_provided_method_in_place on Mid.f, and refreshes
  // Mid's template without copying a body; attach_provided_bodies still
  // attaches Base.f to Leaf.
  const char* canon_src =
    "class Boxed\n"
    "trait Base[A: Any trn]\n"
    "  fun f(x: A box): U8 =>\n"
    "    let canon_local: U8 = 4\n"
    "    canon_local\n"
    "trait Mid[B: Any trn] is Base[B]\n"
    "class Leaf is Mid[Boxed trn]\n";

  TearDown();
  SetUp();
  opt.check_tree = true;
  DO(test_compile(canon_src, "traits"));

  const char* canon_local = stringtab(opt.strtab, "canon_local");
  ast_t* base_f = lookup_member("Base", "f");
  ASSERT_NE((void*)NULL, base_f);
  ast_t* base_param_type = ast_childidx(ast_child(ast_childidx(base_f, 3)), 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(base_param_type));
  EXPECT_EQ(TK_TRN, ast_id(ast_childidx(base_param_type, 1)));
  EXPECT_EQ(TK_ALIASED, ast_id(ast_childidx(base_param_type, 2)));

  ast_t* mid_f = lookup_member("Mid", "f");
  ASSERT_NE((void*)NULL, mid_f);
  ast_t* mid_param_type = ast_childidx(ast_child(ast_childidx(mid_f, 3)), 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(mid_param_type));
  EXPECT_EQ(TK_TRN, ast_id(ast_childidx(mid_param_type, 1)));
  EXPECT_EQ(TK_ALIASED, ast_id(ast_childidx(mid_param_type, 2)));

  ast_t* mid_tpl = trait_template(lookup_type("Mid"), mid_f);
  ASSERT_NE((void*)NULL, mid_tpl);
  ast_t* mid_tpl_param_type =
    ast_childidx(ast_child(ast_childidx(mid_tpl, 3)), 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(mid_tpl_param_type));
  EXPECT_EQ(TK_TRN, ast_id(ast_childidx(mid_tpl_param_type, 1)));
  EXPECT_EQ(TK_ALIASED, ast_id(ast_childidx(mid_tpl_param_type, 2)));
  EXPECT_EQ(TK_NONE, ast_id(ast_childidx(mid_tpl, 7)));
  EXPECT_TRUE(ast_checkflag(mid_tpl, AST_FLAG_PROVIDED_BODY));
  EXPECT_EQ(NULL, symtab_find(ast_get_symtab(mid_tpl), canon_local, NULL));

  for(const char* type : {"Mid", "Leaf"})
  {
    ast_t* f = lookup_member(type, "f");
    ASSERT_NE((void*)NULL, f);
    EXPECT_EQ(TK_NONE, ast_id(ast_childidx(f, 7)));
    EXPECT_TRUE(ast_checkflag(f, AST_FLAG_PROVIDED_BODY));
    EXPECT_EQ(NULL, symtab_find(ast_get_symtab(f), canon_local, NULL));
  }

  TearDown();
  SetUp();
  opt.check_tree = true;
  DO(test_compile(canon_src, "verify"));

  canon_local = stringtab(opt.strtab, "canon_local");
  ast_t* leaf_f = lookup_member("Leaf", "f");
  ASSERT_NE((void*)NULL, leaf_f);
  EXPECT_EQ(TK_SEQ, ast_id(ast_childidx(leaf_f, 7)));
  EXPECT_FALSE(ast_checkflag(leaf_f, AST_FLAG_PROVIDED_BODY));
  EXPECT_NE((void*)NULL, symtab_find(ast_get_symtab(leaf_f), canon_local, NULL));
}


TEST_F(ProvidedMethodTest, TypecheckWalkStateResetsAcrossPrograms)
{
  // First compile hits AST_FATAL inside a trait's default argument after an
  // earlier object literal in that same default queued a deferred class,
  // leaving trait_checks, default_checks, deferred, and expr_fatal live when
  // the expr walk aborts. ast_passes_program must reset them before returning.
  const char* fatal_src =
    "trait T\n"
    "  fun f(a: U8 =\n"
    "    (let o = object is T end\n"
    "     let bad = object\n"
    "       fun g(x: NoSuchType) => None\n"
    "     end\n"
    "     0)): U8 => a\n";

  const char* ok_src =
    "trait T\n"
    "  fun f(x: T val = object is T end): U8 => 1\n"
    "class C is T\n";

  const char* expected_errs[] = {
    "can't find definition of 'NoSuchType'",
    NULL
  };
  DO(test_expected_errors(fatal_src, "expr", expected_errs));
  ASSERT_EQ((void*)NULL, program);
  EXPECT_EQ((void*)NULL, opt.check.trait_checks);
  EXPECT_EQ((void*)NULL, opt.check.default_checks);
  EXPECT_EQ((void*)NULL, opt.check.deferred);
  EXPECT_FALSE(opt.check.draining);
  EXPECT_FALSE(opt.check.expr_fatal);

  // Reuse the same pass_opt_t without TearDown/SetUp to compile a valid
  // program that exercises trait_checks, default_checks, and deferred classes.
  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();
  module_clear_magic(&opt);
  DO(test_compile(ok_src, "verify"));
  ASSERT_NE((void*)NULL, program);
  EXPECT_EQ((void*)NULL, opt.check.trait_checks);
  EXPECT_EQ((void*)NULL, opt.check.default_checks);
  EXPECT_EQ((void*)NULL, opt.check.deferred);
  EXPECT_FALSE(opt.check.draining);
  EXPECT_FALSE(opt.check.expr_fatal);

  // Isolate program_load's reset (before ast_passes_program runs) by failing
  // in module_load with all five walk-state fields pre-populated.
  ast_t* dummy = ast_blank(TK_NONE);
  typecheck_trait_check_begin(&opt.check, dummy);
  typecheck_default_check_begin(&opt.check, dummy);
  typecheck_defer_class(&opt.check, dummy);
  typecheck_set_draining(&opt.check, true);
  opt.check.expr_fatal = true;

  ast_free(program);
  program = NULL;
  module = NULL;
  file = NULL;
  module_clear_magic(&opt);
  ast_t* failed = program_load(
    stringtab(opt.strtab, "nonexistent_package_for_reset_test"), &opt);
  EXPECT_EQ((void*)NULL, failed);
  EXPECT_EQ((void*)NULL, opt.check.trait_checks);
  EXPECT_EQ((void*)NULL, opt.check.default_checks);
  EXPECT_EQ((void*)NULL, opt.check.deferred);
  EXPECT_FALSE(opt.check.draining);
  EXPECT_FALSE(opt.check.expr_fatal);

  // Verify pass_opt_done frees and resets any walk state left by direct walks.
  pass_opt_t local_opt;
  pass_opt_init(&local_opt);
  typecheck_trait_check_begin(&local_opt.check, dummy);
  typecheck_default_check_begin(&local_opt.check, dummy);
  typecheck_defer_class(&local_opt.check, dummy);
  typecheck_set_draining(&local_opt.check, true);
  local_opt.check.expr_fatal = true;
  pass_opt_done(&local_opt);
  EXPECT_EQ((void*)NULL, local_opt.check.trait_checks);
  EXPECT_EQ((void*)NULL, local_opt.check.default_checks);
  EXPECT_EQ((void*)NULL, local_opt.check.deferred);
  EXPECT_FALSE(local_opt.check.draining);
  EXPECT_FALSE(local_opt.check.expr_fatal);

  ast_free(dummy);
}


TEST_F(ProvidedMethodTest, TraitTemplatesDuplicateWithoutAliasing)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8 => 1\n"
    "interface I\n"
    "  fun g(): U8 => 2\n"
    "class C is (T & I)\n";

  DO(test_compile(src, "traits"));
  check_tree(program, &opt);

  struct Case
  {
    const char* entity_name;
    const char* method_name;
    const char* other_entity;
    const char* other_method;
  };
  const Case cases[] = {
    {"T", "f", "I", "g"},
    {"I", "g", "T", "f"}
  };

  for(const Case& c : cases)
  {
    ast_t* entity = lookup_type(c.entity_name);
    ast_t* method = lookup_member(c.entity_name, c.method_name);
    ast_t* other_method = lookup_member(c.other_entity, c.other_method);
    ASSERT_NE((void*)NULL, entity);
    ASSERT_NE((void*)NULL, method);
    ASSERT_NE((void*)NULL, other_method);
    ASSERT_NE((void*)NULL, ast_data(entity));
    ASSERT_NE((void*)NULL, trait_template(entity, method));
    EXPECT_EQ((void*)NULL, trait_template(entity, other_method));

    ast_t* dup = ast_dup(entity);
    ASSERT_NE((void*)NULL, dup);
    EXPECT_EQ((void*)NULL, ast_data(dup));
    EXPECT_EQ((void*)NULL, trait_template(dup, method));

    ast_t* dup_closed = ast_dup_closed(entity);
    ASSERT_NE((void*)NULL, dup_closed);
    EXPECT_EQ((void*)NULL, ast_data(dup_closed));
    EXPECT_EQ((void*)NULL, trait_template(dup_closed, method));

    ast_t* dup_without = ast_dup_closed_without_child(entity, 6);
    ASSERT_NE((void*)NULL, dup_without);
    EXPECT_EQ((void*)NULL, ast_data(dup_without));
    EXPECT_EQ((void*)NULL, trait_template(dup_without, method));

    bool dup_child[7] = {true, false, false, false, false, false, false};
    ast_t* dup_partial = ast_dup_partial(entity, dup_child, false, false,
      false);
    ASSERT_NE((void*)NULL, dup_partial);
    EXPECT_EQ((void*)NULL, ast_data(dup_partial));
    EXPECT_EQ((void*)NULL, trait_template(dup_partial, method));

    ast_free(dup);
    ast_free(dup_closed);
    ast_free(dup_without);
    ast_free(dup_partial);

    EXPECT_NE((void*)NULL, trait_template(entity, method));
  }

#if !defined(PONY_NDEBUG) && defined(GTEST_HAS_DEATH_TEST)
  ast_t* cls = lookup_type("C");
  ASSERT_NE((void*)NULL, cls);
  EXPECT_DEATH(
    {
      ast_setdata(cls, cls);
      check_tree(program, &opt);
    },
    "unexpected data");
#endif
}
