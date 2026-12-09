#include <gtest/gtest.h>
#include <platform.h>

#include <ast/error.h>

#include <string.h>

#include <vector>

#include "util.h"

// An error in code a trait provides is reported once, where the code is
// written, with no note. An error found in a provided method because of the
// type that provides it carries the note "in method 'm' inherited by C from
// T". An error in a type's own code carries no such note.
class ProvidedMethodTest : public PassTest
{
protected:
  virtual void SetUp()
  {
    PassTest::SetUp();
    set_builtin(NULL);
  }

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
    "    object val fun k(): U8 => v.string() end\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("", notes[0]);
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
  // S takes T0 under two sets of type arguments. g has no body that could
  // mean two different things, so S compiles.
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

TEST_F(ProvidedMethodTest, AbstractMethodNotCountedUnderTwoSetsOfTypeArguments)
{
  // S takes T0 under two sets of type arguments. f's body could mean two
  // different things, so S needs its own f. g is abstract, so S needs no g,
  // and the error doesn't count it.
  const char* src =
    "trait T0[A]\n"
    "  fun f(): U8 => 1\n"
    "  fun g(x: U8 = 1): U8\n"

    "trait S is (T0[U8] & T0[U16])\n";

  const char* errs[] = {
    "S can't take T0's method 'f' under two sets of type arguments", NULL};
  const char* frame0[] = {
    "T0[U8 val] comes from here",
    "T0[U16 val] comes from here",
    "the method is here; giving S its own 'f' resolves this",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "verify", errs, frames));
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

TEST_F(ProvidedMethodTest, InheritedLoneSpecializationNamesProvider)
{
  // A trait can declare a specialization alone. A class that gets it with no
  // default is rejected, and the error names where the class got it.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"

    "class C[A: Any val] is T[A]\n";

  const char* errs[] = {
    "'f' has an iftype specialization but no default method", NULL};
  DO(test_expected_errors(src, "verify", errs));

  std::vector<std::string> notes = provided_notes();
  ASSERT_EQ(1U, notes.size());
  ASSERT_EQ("in method 'f' inherited by C from T", notes[0]);
}

TEST_F(ProvidedMethodTest, InheritedSpecializationsWithSameGuardClash)
{
  // Two traits give a class different bodies for the same specialization.
  // The class keeps inherited specializations next to its own default, so it
  // has to choose between them.
  const char* src =
    "trait T1[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"

    "trait T2[A: Any val]\n"
    "  fun f(): U8 iftype A <: U8 => 2\n"

    "class C[A: Any val] is (T1[A] & T2[A])\n"
    "  fun f(): U8 => 0\n";

  const char* errs[] = {
    "multiple possible bodies for method f, local disambiguation required",
    NULL};
  DO(test_expected_errors(src, "traits", errs));
}
