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
