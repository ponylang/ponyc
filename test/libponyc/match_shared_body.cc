#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include "util.h"

// The sugar pass copies the body of a match case to the cases before it that
// don't have one. A mistake in the body is one error, however many copies there
// are, unless a captured variable has another type in each copy.

class MatchSharedBodyTest : public PassTest
{
protected:
  // `body` is for 1, 2 and 3. Each string in `frames` is part of the text of a
  // line in the Info of the one error.
  void rejects(const std::string& body, const char* error,
    std::vector<const char*> frames = {})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src =
      "class C\n"
      "  let a: U8\n"
      "  let b: U8\n"
      "  new create(n: U8, m: U8, s: String iso) =>\n"
      "    match n\n"
      "    | 1 | 2 | 3 =>\n"
      "      " + body + "\n"
      "    end\n"
      "    a = 1\n"
      "    b = 1\n";

    const char* errors[] = {error, NULL};
    frames.push_back(NULL);
    const char** all_frames[] = {frames.data(), NULL};
    DO(test_expected_error_frames(src.c_str(), "verify", errors, all_frames));
  }
};

TEST_F(MatchSharedBodyTest, ReportsAMistakeOnce)
{
  const char* mismatch = "right side must be a subtype of left side";

  DO(rejects("let x: String = m", mismatch, {"U8 val is not a subtype of"}));
  DO(rejects("foo.bar()", "can't find declaration of 'foo'"));
  DO(rejects("let x = a", "can't use an undefined variable in an expression"));
  DO(rejects("let x: Foo = 1", "can't find definition of 'Foo'"));
  DO(rejects("consume s; consume s",
    "can't use a consumed local or field in an expression",
    {"'s' is consumed here"}));
}

TEST_F(MatchSharedBodyTest, ReportsAMistakeInALambdaOrAnObjectLiteralOnce)
{
  // The compiler makes a type for the literal in each copy of the body.
  const char* partial = "function signature is not marked as partial";
  std::vector<const char*> frames = {"an error can be raised here"};

  DO(rejects("{() => error}", partial, frames));
  DO(rejects("object fun f() => error end", partial, frames));
}

TEST_F(MatchSharedBodyTest, ReportsAMistakeInANestedMatchOnce)
{
  DO(rejects(
    "match m\n"
    "      | 4 | 5 => let x: String = m\n"
    "      end",
    "right side must be a subtype of left side",
    {"U8 val is not a subtype of"}));
}

TEST_F(MatchSharedBodyTest, ShowsWhatRaisesAnErrorOnce)
{
  const char* src =
    "primitive P\n"
    "  fun apply(n: U8) =>\n"
    "    match n\n"
    "    | 1 | 2 | 3 => g()?; h()?\n"
    "    end\n"
    "  fun g() ? => error\n"
    "  fun h() ? => error\n";

  const char* errors[] = {"function signature is not marked as partial", NULL};
  const char* frames[] = {"an error can be raised here",
    "an error can be raised here", NULL};
  const char** all_frames[] = {frames, NULL};
  DO(test_expected_error_frames(src, "verify", errors, all_frames));

  errormsg_t* first = errors_get_first(opt.check.errors)->frame;
  EXPECT_EQ(4U, first->line);
  EXPECT_EQ(4U, first->frame->line);
  EXPECT_LT(first->pos, first->frame->pos);
}

TEST_F(MatchSharedBodyTest, ReportsEachMistakeInTheBody)
{
  const char* src =
    "primitive P\n"
    "  fun apply(n: U8) =>\n"
    "    match n\n"
    "    | 1 | 2 =>\n"
    "      let x: String = n\n"
    "      let y: String = n\n"
    "    end\n";

  const char* errors[] = {"right side must be a subtype of left side",
    "right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errors));
  DO(check_error_at(0, 5, 21));
  DO(check_error_at(1, 6, 21));
}

TEST_F(MatchSharedBodyTest, ReportsAnErrorForEachTypeOfACapture)
{
  // `a` has another type in each copy, so each copy can have a different error.
  const char* src =
    "primitive P\n"
    "  fun apply(x: (U8 | U16 | String)) =>\n"
    "    match x\n"
    "    | let a: U8 | let a: String =>\n"
    "      let s: None = a\n"
    "    end\n";

  const char* error = "right side must be a subtype of left side";
  const char* errors[] = {error, error, NULL};
  const char* u8[] = {"U8 val is not a subtype of None", NULL};
  const char* string[] = {"String val is not a subtype of None", NULL};
  const char** frames[] = {u8, string, NULL};
  DO(test_expected_error_frames(src, "verify", errors, frames));
}

TEST_F(MatchSharedBodyTest, ReportsAnErrorForEachMethodThatACaptureCalls)
{
  // The errors have the same text, but the result type that is wrong is in
  // another class.
  const char* src =
    "class val A\n"
    "  fun f(): U8 => 1\n"
    "class val B\n"
    "  fun f(): U8 => 2\n"
    "primitive P\n"
    "  fun apply(x: (A | B)) =>\n"
    "    match x\n"
    "    | let a: A | let a: B => let s: String = a.f()\n"
    "    end\n";

  const char* error = "right side must be a subtype of left side";
  const char* errors[] = {error, error, NULL};
  DO(test_expected_errors(src, "verify", errors));

  errormsg_t* first = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, first->frame);
  EXPECT_EQ(2U, first->frame->line);
  ASSERT_NE((void*)NULL, first->next->frame);
  EXPECT_EQ(4U, first->next->frame->line);
}

TEST_F(MatchSharedBodyTest, ReportsAnErrorForEachTypeOfACaptureInAWith)
{
  // The compiler also copies the names of the `with`, in each copy of the body.
  const char* src =
    "class val A\n"
    "  fun dispose() => None\n"
    "class val B\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun apply(x: (A | B | None)) =>\n"
    "    match x\n"
    "    | let a: A | let a: B =>\n"
    "      with (y, z) = (a, a, a) do None end\n"
    "    end\n";

  const char* error = "right side must be a subtype of left side";
  const char* errors[] = {error, error, NULL};
  const char* a[] = {"(A val, A val, A val) is not a subtype of", NULL};
  const char* b[] = {"(B val, B val, B val) is not a subtype of", NULL};
  const char** frames[] = {a, b, NULL};
  DO(test_expected_error_frames(src, "verify", errors, frames));
}

TEST_F(MatchSharedBodyTest, ReportsAnErrorForEachTypeThatInheritsTheBody)
{
  // The fix is a method in each struct, so each struct gets an error.
  const char* src =
    "trait T\n"
    "  fun f(n: U8): Any tag =>\n"
    "    match n\n"
    "    | 1 | 2 => this\n"
    "    else this\n"
    "    end\n"
    "struct S1 is T\n"
    "struct S2 is T\n";

  const char* error =
    "a struct can't inherit a method that uses 'this' as a value";
  const char* errors[] = {error, error, NULL};
  const char* s1[] = {"in method 'f' inherited by S1", "giving S1 its own 'f'",
    NULL};
  const char* s2[] = {"in method 'f' inherited by S2", "giving S2 its own 'f'",
    NULL};
  const char** frames[] = {s1, s2, NULL};
  DO(test_expected_error_frames(src, "verify", errors, frames));
}

TEST_F(MatchSharedBodyTest, ReportsAnUnsafeCaptureOnce)
{
  // A can be a G[X iso^] tag. The number of type arguments makes no difference.
  for(const char* body : {"x as G[X iso^] ref",
    "match x | let g: G[X iso^] ref => g else error end"})
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class X\n"
      "class G[A: #any*]\n"
      "primitive P\n"
      "  fun f[A](n: U8, x: (G[X iso^] ref | A)): G[X iso^] ref ? =>\n"
      "    match n\n"
      "    | 1 | 2 => ") + body + "\n"
      "    else error\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    try P.f[G[X iso^] tag](1, G[X iso^])? end\n"
      "    try P.f[(G[X iso^] tag | None)](1, G[X iso^])? end\n";

    const char* errors[] = {"this capture violates capabilities, because the "
      "match would need to differentiate by capability at runtime instead of "
      "matching on type alone", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errors));
    DO(check_error_line(0, 6));
    DO(check_frame_exact(0, "pattern type: G[X iso^] ref"));
  }
}

TEST_F(MatchSharedBodyTest, ShowsWhatSendsAMessageInAFinalizerOnce)
{
  const char* src =
    "actor A\n"
    "class C\n"
    "  fun _final() =>\n"
    "    match U8(1)\n"
    "    | 1 | 2 => A\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => C\n";

  const char* errors[] = {"_final cannot create actors or send messages", NULL};
  const char* frames[] = {"a message can be sent here", NULL};
  const char** all_frames[] = {frames, NULL};
  DO(test_expected_error_frames(src, "final", errors, all_frames));
}
