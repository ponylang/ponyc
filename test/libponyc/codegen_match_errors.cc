#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <string>

static const char* const struct_undecided_err =
  "the compiler can't decide whether two struct types are the same type, so "
  "it can't generate a test that tells them apart";

static const char* const match_undecided_err =
  "the compiler can't decide whether this pattern can match a value that "
  "reaches it: a check of its types stopped before it decided";

static const char* const capture_err =
  "this capture violates capabilities, because the match would need to "
  "differentiate by capability at runtime instead of matching on type alone";

// Cx[U8, U16, U32] is a subtype of I[U8, U16, U32, U64, String] via Z, but
// comparing Cx3 and I5 directly hits the subtype step limit.
static const char* const cx3_i5_types =
  TWO_GUARD_TYPE
  "class Cx[A, B, C]\n"
  "  fun swap(): Cx[B, A, C] => Cx[B, A, C]\n"
  "  fun turn(): Cx[B, C, A] => Cx[B, C, A]\n"
  TWO_GUARD_IN_CLASS
  "interface I[A, B, C, D, E]\n"
  "  fun swap(): I[B, A, C, D, E]\n"
  "  fun turn(): I[B, C, D, E, A]\n"
  TWO_GUARD_IN_INTERFACE
  "interface Z\n"
  "  fun swap(): Z\n"
  "  fun turn(): Z\n"
  TWO_GUARD_IN_INTERFACE
  "type Cx3 is Cx[U8, U16, U32]\n"
  "type I5 is I[U8, U16, U32, U64, String]\n";

class CodegenMatchErrorsTest : public PassTest
{
protected:
  // `denied` is the Info line that says which part of the match type the
  // pattern can't safely take.
  void check_denied_case(size_t index, size_t line,
    const std::string& match_type, const std::string& pattern_type,
    const char* denied)
  {
    DO(check_error_line(index, line));
    DO(check_frame_exact(index, ("the match type allows for more than one "
      "possibility with the same type as pattern type, but different "
      "capabilities. match type: " + match_type).c_str()));
    DO(check_frame_exact(index, ("pattern type: " + pattern_type).c_str()));
    DO(check_frame_exact(index, denied));
  }
};

// HasTwo is used only as a type argument of Array so S[Two] is reached without
// triggering the earlier reachability error; the failure occurs when generating
// the struct descriptor test in match codegen.
TEST_F(CodegenMatchErrorsTest, StructTypeArgUndecidedPastDivergenceGuard)
{
  const char* src =
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is GrowTwo[U8]\n"
    "type Three is GrowThree[U8]\n"
    "struct S[T]\n"
    "  var n: U8 = 7\n"
    "class HasTwo\n"
    "  let s: S[Two] = S[Two]\n"
    "primitive P\n"
    "  fun f(x: ((S[Three] ref, U8) | None)): String =>\n"
    "    match x\n"
    "    | (let s: S[Three] ref, let n: U8) => \"S\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f((S[Three], 1))\n"
    "    Array[HasTwo]\n";

  const char* errs[] = {struct_undecided_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_line(0, 15));
  DO(check_frame_at_line(0, 15, "one type: S[Three] ref"));
  DO(check_frame_at_line(0, 11, "the other type: S[Two] ref"));
}

// S[X iso^, Three] and S[X iso^, Two] cannot be distinguished regardless of
// whether the ephemeral field appears before or after S[X iso, Three].
TEST_F(CodegenMatchErrorsTest, StructUndecidedBesideEphemeralTypeArg)
{
  for(bool first : {true, false})
  {
    SCOPED_TRACE(first ? "first" : "last");
    TearDown();
    SetUp();
    std::string fields = first
      ? "  let s: S[X iso^, Three] = S[X iso^, Three]\n"
        "  let s': S[X iso, Three] = S[X iso, Three]\n"
      : "  let s: S[X iso, Three] = S[X iso, Three]\n"
        "  let s': S[X iso^, Three] = S[X iso^, Three]\n";

    std::string src =
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "type Two is GrowTwo[U8]\n"
      "type Three is GrowThree[U8]\n"
      "class X\n"
      "struct S[T: #any*, U]\n"
      "  var n: U8 = 7\n"
      "class HasThree\n" +
      fields +
      "primitive P\n"
      "  fun f(x: ((S[X iso^, Two] ref, U8) | None)): String =>\n"
      "    match x\n"
      "    | (let s: S[X iso^, Two] ref, let n: U8) => \"S\"\n"
      "    else\n"
      "      \"else\"\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Array[HasThree]\n"
      "    P.f((S[X iso^, Two], 1))\n";

    const char* errs[] = {struct_undecided_err, NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));
    DO(check_error_line(0, 17));
    DO(check_frame_at_line(0, first ? 12u : 13u,
      "one type: S[X iso^, Three] ref"));
    DO(check_frame_at_line(0, 17, "the other type: S[X iso^, Two] ref"));
  }
}

TEST_F(CodegenMatchErrorsTest, StructUndecidedTypeArgsOfSameNameInTwoPackages)
{
  add_module("p",
    "class W[A]\n"
    "struct S[T]\n"
    "  var n: U8 = 7\n");

  add_module("a",
    "use \"p\"\n"
    "interface Grow[A]\n"
    "  fun f(): Grow[W[A]]\n"
    "type Two is Grow[U8]\n"
    "primitive CallA\n"
    "  fun apply(): String =>\n"
    "    f((S[Two], 1))\n"
    "  fun f(x: ((S[Two] ref, U8) | None)): String =>\n"
    "    match x\n"
    "    | (let s: S[Two] ref, let n: U8) => \"S\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n");

  add_module("b",
    "use \"p\"\n"
    "interface Grow[A]\n"
    "  fun f(): Grow[W[A]]\n"
    "type Two is Grow[U8]\n"
    "class HasTwo\n"
    "  let s: S[Two] = S[Two]\n"
    "primitive CallB\n"
    "  fun apply() => Array[HasTwo]\n");

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    a.CallA()\n"
    "    b.CallB()\n";

  const char* errs[] = {struct_undecided_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_source(0, 10, "| (let s: S[Two] ref, let n: U8)"));
  DO(check_frame_at_line(0, 10, "one type: S[Two] ref",
    "| (let s: S[Two] ref, let n: U8)"));
  DO(check_frame_at_line(0, 6, "the other type: S[Two] ref",
    "let s: S[Two] = S[Two]"));
}

// Two methods testing for S[Three] share the same undecided pair against
// S[Two], so the error is reported once.
TEST_F(CodegenMatchErrorsTest, StructUndecidedTypeArgsReportedOnce)
{
  const char* src =
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is GrowTwo[U8]\n"
    "type Three is GrowThree[U8]\n"
    "struct S[T]\n"
    "  var n: U8 = 7\n"
    "class HasTwo\n"
    "  let s: S[Two] = S[Two]\n"
    "primitive P\n"
    "  fun f(x: ((S[Three] ref, U8) | None)): String =>\n"
    "    match x\n"
    "    | (let s: S[Three] ref, let n: U8) => \"S\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun g(x: ((S[Three] ref, U8) | None)): String =>\n"
    "    match x\n"
    "    | (let s: S[Three] ref, let n: U8) => \"S\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Array[HasTwo]\n"
    "    P.f((S[Three], 1))\n"
    "    P.g((S[Three], 1))\n";

  const char* errs[] = {struct_undecided_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_line(0, 15));
  DO(check_frame_at_line(0, 15, "one type: S[Three] ref"));
  DO(check_frame_at_line(0, 11, "the other type: S[Two] ref"));
}

TEST_F(CodegenMatchErrorsTest, MatchGuardStoppedSubtypeCheck)
{
  std::string src = std::string(cx3_i5_types) +
    "primitive P\n"
    "  fun f(x: (I5 | None)): String =>\n"
    "    match x\n"
    "    | let y: Cx3 => \"matched\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z: Z = Cx3\n"
    "    let i: I5 = z\n"
    "    P.f(i)\n";

  const char* errs[] = {match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 21));
  DO(check_frame_exact(0, "match type: (I5 | None val)"));
  DO(check_frame_exact(0, "pattern type: Cx3"));
  DO(check_frame_exact(0, "in P.f"));
}

TEST_F(CodegenMatchErrorsTest, MatchUndecidedOverlapCheckInInheritedMethod)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "trait T\n"
    "  fun g(x: (GrowBare[P1] ref | None)): String =>\n"
    "    match x\n"
    "    | let l: LoopI ref => \"LoopI\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C1.g(None)\n"
    "    C2.g(None)\n";

  const char* errs[] = {match_undecided_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_line(0, 10));
  DO(check_frame_exact(0, "match type: (GrowBare[P1 val] ref | None val)"));
  DO(check_frame_exact(0, "pattern type: LoopI ref"));
  DO(check_frame_exact(0, "in C1.g"));
}

TEST_F(CodegenMatchErrorsTest, MatchUndecidedOverlapCheckInterfacePattern)
{
  std::string src = std::string(cx3_i5_types) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z: Z = Cx3\n"
    "    f(Cx3)\n"
    "  fun f(x: (Cx3 ref | None)): String =>\n"
    "    match x\n"
    "    | let l: I5 ref => \"I5\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n";

  const char* errs[] = {match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 24));
  DO(check_frame_exact(0, "match type: (Cx3 ref | None val)"));
  DO(check_frame_exact(0, "pattern type: I5 ref"));
  DO(check_frame_exact(0, "in Main.f"));
}

TEST_F(CodegenMatchErrorsTest, MatchUndecidedOverlapCheckThroughTypeArg)
{
  std::string src = std::string(cx3_i5_types) +
    "primitive P\n"
    "  fun f[A: Any ref](x: (A | I5 ref)): String =>\n"
    "    match x\n"
    "    | let l: I5 ref => \"I5\"\n"
    "    | let a: A => \"A\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z: Z = Cx3\n"
    "    P.f[Cx3 ref](Cx3)\n";

  const char* errs[] = {match_undecided_err, match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 21));
  DO(check_frame_exact(0, "pattern type: I5 ref"));
  DO(check_frame_exact(0, "in P.f[Cx3 ref]"));
  DO(check_error_line(1, 22));
  DO(check_frame_exact(1, "pattern type: Cx3 ref"));
  DO(check_frame_exact(1, "in P.f[Cx3 ref]"));
}

// The types of cx3_i5_types without the iftype guard take many steps to
// compare, but there's an answer. The assignment needs it to be yes.
TEST_F(CodegenMatchErrorsTest, MatchOfTypesThatTakeManyStepsToCompare)
{
  const char* src =
    "class Cx[A, B, C]\n"
    "  fun swap(): Cx[B, A, C] => Cx[B, A, C]\n"
    "  fun turn(): Cx[B, C, A] => Cx[B, C, A]\n"
    "interface I[A, B, C, D, E]\n"
    "  fun swap(): I[B, A, C, D, E]\n"
    "  fun turn(): I[B, C, D, E, A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: (A | None)): String =>\n"
    "    match x\n"
    "    | let l: I[U8, U16, U32, U64, String] => \"I5\"\n"
    "    else \"None\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Cx[U8, U16, U32]](Cx[U8, U16, U32])\n"
    "    let i: I[U8, U16, U32, U64, String] = Cx[U8, U16, U32]\n";

  DO(test_compile(src, "ir"));
}

TEST_F(CodegenMatchErrorsTest, UndecidedMatchOfInterfaceAgainstClass)
{
  std::string src = std::string(cx3_i5_types) +
    "primitive P\n"
    "  fun apply[A: Any ref, B: Any ref](x: B): String =>\n"
    "    match consume x\n"
    "    | let c: A => \"match\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z: Z = Cx[U8, U16, U32]\n"
    "    let i: I[U8, U16, U32, U64, String] = z\n"
    "    P[Cx[U8, U16, U32], I[U8, U16, U32, U64, String]](i)\n";

  const char* errs[] = {match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 21));
  DO(check_frame_exact(0,
    "match type: I[U8 val, U16 val, U32 val, U64 val, String val] ref^"));
  DO(check_frame_exact(0,
    "pattern type: Cx[U8 val, U16 val, U32 val] ref"));
  DO(check_frame_exact(0,
    "in P.apply[Cx[U8 val, U16 val, U32 val] ref, "
    "I[U8 val, U16 val, U32 val, U64 val, String val] ref]"));
}

TEST_F(CodegenMatchErrorsTest, UndecidedMatchOfTupleAgainstInterface)
{
  std::string src = std::string(cx3_i5_types) +
    "primitive P\n"
    "  fun apply[A: Any ref, B: Any ref](x: (B, U8)): String =>\n"
    "    match consume x\n"
    "    | (let i: A, let n: U8) => \"match\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: Cx[U8, U16, U32] = Cx[U8, U16, U32]\n"
    "    let z: Z = c\n"
    "    P[I[U8, U16, U32, U64, String], Cx[U8, U16, U32]]((c, 1))\n";

  const char* errs[] = {match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 21));
  DO(check_frame_exact(0,
    "match type: (Cx[U8 val, U16 val, U32 val] ref^, U8 val^)"));
  DO(check_frame_exact(0,
    "pattern type: (I[U8 val, U16 val, U32 val, U64 val, String val] ref, "
    "U8 val)"));
  DO(check_frame_exact(0,
    "in P.apply[I[U8 val, U16 val, U32 val, U64 val, String val] ref, "
    "Cx[U8 val, U16 val, U32 val] ref]"));
}

TEST_F(CodegenMatchErrorsTest, PrimitiveBehindTraitDeniesValue)
{
  const char* src =
    "trait Tv\n"
    "trait val Same\n"
    "  fun eq(that: Any box): Bool => this is that\n"
    "  fun ne(that: Any box): Bool => not eq(that)\n"
    "primitive K is (Same & Tv)\n"
    "class C\n"
    "class D\n"
    "trait Tw\n"
    "primitive L is (Tv & Tw)\n"
    "  fun eq(that: (Tv box | Tw tag)): Bool => this is that\n"
    "  fun ne(that: (Tv box | Tw tag)): Bool => not eq(that)\n"
    "primitive M is (Tv & Tw)\n"
    "  fun eq(that: (Tv box & Tw box)): Bool => this is that\n"
    "  fun ne(that: (Tv box & Tw box)): Bool => not eq(that)\n"
    "primitive P\n"
    "  fun alone[A](x: (A | Tv box)): String =>\n"
    "    match x\n"
    "    | K => \"K\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun in_tuple[A](x: (Tv box, (A | D val))): String =>\n"
    "    match x\n"
    "    | (K, let d: D val) => \"K, D val\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun two_capabilities[A](x: (Tw tag, (A | D val))): String =>\n"
    "    match x\n"
    "    | (L, let d: D val) => \"L, D val\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun intersection[A](x: (Tv box, (A | D val))): String =>\n"
    "    match x\n"
    "    | (M, let d: D val) => \"M, D val\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.alone[None](K)\n"
    "    P.alone[C tag](K)\n"
    "    P.in_tuple[None]((K, recover val D end))\n"
    "    P.in_tuple[D ref]((K, recover val D end))\n"
    "    P.two_capabilities[None]((L, recover val D end))\n"
    "    P.two_capabilities[D ref]((L, recover val D end))\n"
    "    P.intersection[None]((M, recover val D end))\n"
    "    P.intersection[D ref]((M, recover val D end))\n";

  const char* errs[] = {
    capture_err, capture_err, capture_err, capture_err, NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 18, "(A #any | Tv box)", "Any box",
    "matching #any with Any box^ could violate capabilities: #any isn't a "
    "subcap of box^"));
  DO(check_denied_case(1, 24, "(Tv box, (A #any | D val))", "(Any box, D val)",
    "matching #any with D val^ could violate capabilities: #any isn't a "
    "subcap of val^"));
  DO(check_denied_case(2, 30, "(Tw tag, (A #any | D val))",
    "((Tv box | Tw tag), D val)",
    "matching #any with D val^ could violate capabilities: #any isn't a "
    "subcap of val^"));
  DO(check_denied_case(3, 36, "(Tv box, (A #any | D val))",
    "((Tv box & Tw box), D val)",
    "matching #any with D val^ could violate capabilities: #any isn't a "
    "subcap of val^"));
}

// The receiver's capability determines this->C. With a val receiver and A as
// C ref, the operand can hold a C as a val or a ref, which a runtime type check
// can't tell apart.
TEST_F(CodegenMatchErrorsTest, ReceiverDeniesCapture)
{
  const char* src =
    "class C\n"
    "class D[A: C ref]\n"
    "  let _c: C = C\n"
    "  fun f(own: Bool, a: A): String =>\n"
    "    let x: (this->C | A | None) = if own then _c else a end\n"
    "    match x\n"
    "    | let c: A => \"a\"\n"
    "    else\n"
    "      \"other\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D[C ref] = D[C ref]\n"
    "    d.f(true, C)\n"
    "    d.f(false, C)\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 7, "(this->C ref | A ref | None val)", "A ref",
    "matching C val with C ref could violate capabilities: val isn't a "
    "subcap of ref"));
}

// The check of the last case doesn't depend on the eleven cases before it,
// which take values with 2^22 combinations of types in 22 of the tuple's
// elements.
TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureAfterTooManyCombinations)
{
  const char* src =
    "class X\n"
    "class G[A]\n"
    "type N is (U8 | U16)\n"
    "primitive P\n"
    "  fun f[A](\n"
    "    x: ((G[X] ref | A), N, N, N, N, N, N, N, N, N, N, N, N, N, N, N,\n"
    "      N, N, N, N, N, N, N)): String\n"
    "  =>\n"
    "    match x\n"
    "    | (_, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _, _, _, _, _,\n"
    "      _, _, _, _, _, _, _) => \"0\"\n"
    "    | (_, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _, _, _,\n"
    "      _, _, _, _, _, _, _) => \"1\"\n"
    "    | (_, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _,\n"
    "      _, _, _, _, _, _, _) => \"2\"\n"
    "    | (_, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _,\n"
    "      _, _, _, _, _, _, _) => \"3\"\n"
    "    | (_, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _,\n"
    "      _, _, _, _, _, _, _) => \"4\"\n"
    "    | (_, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _,\n"
    "      _, _, _, _, _, _, _) => \"5\"\n"
    "    | (_, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _,\n"
    "      _, _, _, _, _, _, _) => \"6\"\n"
    "    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8,\n"
    "      let b: U8, _, _, _, _, _, _) => \"7\"\n"
    "    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8,\n"
    "      let b: U8, _, _, _, _) => \"8\"\n"
    "    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,\n"
    "      let a: U8, let b: U8, _, _) => \"9\"\n"
    "    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,\n"
    "      let a: U8, let b: U8) => \"10\"\n"
    "    | (let g: G[X] ref, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,\n"
    "      _, _, _, _, _, _) => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U16 = 1\n"
    "    P.f[G[X] val]((G[X], n, n, n, n, n, n, n, n, n, n, n, n, n, n, n,\n"
    "      n, n, n, n, n, n, n))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 32));
  DO(check_frame_exact(0,
    "pattern type: (G[X ref] ref, _, _, _, _, _, _, _, _, _, _, _, _, _, _, "
    "_, _, _, _, _, _, _, _)"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureInExhaustiveMatch)
{
  const char* src =
    "class G\n"
    "primitive P\n"
    "  fun f[A](x: (G ref | A)): String =>\n"
    "    match x\n"
    "    | let g: G ref => \"G\"\n"
    "    | let a: A! => \"A\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[G val](G)\n";

  const char* errs[] = {capture_err, capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 5, "(G ref | A #any)", "G ref",
    "matching #any with G ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
  DO(check_denied_case(1, 6, "(G ref | A #any)", "A #any !",
    "matching G ref with #any! could violate capabilities: ref isn't a "
    "subcap of #any!"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureInInheritedMethod)
{
  add_module("lib",
    "class X\n"
    "class Y\n"
    "class G[A]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "trait Finder[A]\n"
    "  fun z(x: (G[X] ref | G[Y] ref | A)): String =>\n"
    "    match x\n"
    "    | let g: (G[X] ref | G[Y] ref) => \"g\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n");

  const char* src =
    "use \"lib\"\n"
    "type Item is G[X] val\n"
    "class Mine[B] is Finder[Item]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let safe = object is Finder[String] end\n"
    "    let unsafe = object is Finder[G[Y] val] end\n"
    "    safe.z(\"s\")\n"
    "    unsafe.z(recover val G[Y](Y) end)\n"
    "    Mine[U8].z(recover val G[X](X) end)\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_source(0, 9, "| let g: (G[X] ref | G[Y] ref)"));
  DO(check_denied_case(0, 9, "(G[X ref] ref | G[Y ref] ref | A #any)",
    "(G[X ref] ref | G[Y ref] ref)",
    "matching #any with G[Y ref] ref^ could violate capabilities: #any "
    "isn't a subcap of ref^"));
  DO(check_no_frame_contains(0, "inherit"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureInNestedTupleElement)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A](x: (((A | C ref), (A | C ref)), U8)): String =>\n"
    "    match x\n"
    "    | ((let a: C ref, let b: C ref), let n: U8) => \"matched\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C val](((C, C), 1))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 5, "(((A #any | C ref), (A #any | C ref)), U8 val)",
    "((C ref, C ref), U8 val)",
    "matching #any with C ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureInTupleElement)
{
  const char* src =
    "class X\n"
    "class G[A]\n"
    "primitive P\n"
    "  fun f[A](x: ((G[X] ref | A), U8)): String =>\n"
    "    match x\n"
    "    | (let g: G[X] ref, let n: U8) => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[G[X] val]((G[X], 1))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 6, "((G[X ref] ref | A #any), U8 val)",
    "(G[X ref] ref, U8 val)",
    "matching #any with G[X ref] ref^ could violate capabilities: #any "
    "isn't a subcap of ref^"));
}

// The compiler copies a field initialiser into each constructor. Each type
// argument of the class can still have an error of its own in it.
TEST_F(CodegenMatchErrorsTest, UndecidedMatchInFieldInitialiser)
{
  const char* src =
    "primitive W[X]\n"
    "primitive P1\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "class C\n"
    "primitive Pick\n"
    "  fun of[A: Any #read](): (GrowBare[P1] box | A | None) => None\n"
    "class H[A: Any #read]\n"
    "  let s: String =\n"
    "    match Pick.of[A]()\n"
    "    | let l: (LoopI box | GrowBare[P1] box) => \"l\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  new create() => None\n"
    "  new other() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    H[C box]\n"
    "    H[C box].other()\n"
    "    H[C val]\n";

  const char* errs[] = {match_undecided_err, match_undecided_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_info_at(0, "match type: (GrowBare[P1 val] box | C box | None val)",
    13, 7));
  DO(check_info_at(1, "match type: (GrowBare[P1 val] box | C val | None val)",
    13, 7));
}

// The error is for the definition, so the number of type arguments and of types
// that inherit the method makes no difference.
TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureReportedOnce)
{
  const char* src =
    "class C\n"
    "class G[A]\n"
    "trait T\n"
    "  fun f[A](x: (A | C ref)): String =>\n"
    "    match x\n"
    "    | let r: C ref => \"ref\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "primitive P is T\n"
    "primitive Copy is T\n"
    "primitive Q\n"
    "  fun f[A, B](x: (A | C ref | G[U8] ref | G[U16] ref)): String =>\n"
    "    match x\n"
    "    | let r: (C ref | G[B] ref) => \"ref\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun g[A](x: (A | C ref), y: (A | C ref)): (U8 | None) =>\n"
    "    match x | let r: C ref => 1 else match y | let r: C ref => 2 end end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C box](C)\n"
    "    P.f[C tag](C)\n"
    "    P.f[U8](C)\n"
    "    Copy.f[C box](C)\n"
    "    Q.f[C box, U8](C)\n"
    "    Q.f[C box, U16](C)\n"
    "    Q.g[C box](C, C)\n";

  const char* errs[] = {
    capture_err, capture_err, capture_err, capture_err, NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 6, "(A #any | C ref)", "C ref",
    "matching #any with C ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
  DO(check_denied_case(1, 15,
    "(A #any | C ref | G[U8 val] ref | G[U16 val] ref)",
    "(C ref | G[B #any] ref)",
    "matching #any with C ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
  DO(check_denied_case(2, 20, "(A #any | C ref)", "C ref",
    "matching #any with C ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
  DO(check_error_at(2, 20, 15));
  DO(check_denied_case(3, 20, "(A #any | C ref)", "C ref",
    "matching #any with C ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
  DO(check_error_at(3, 20, 48));
}

TEST_F(CodegenMatchErrorsTest, TypeArgThatIsTupleDeniesCaptureOutOfAnyIso)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: Any iso, T: #send](x: A): String =>\n"
    "    match consume x\n"
    "    | let y: (T | U8) => \"matched\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Any iso, (C iso, C iso)](recover C end)\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 5, "A iso ^", "(T #send | U8 val)",
    "T #send ^ can be a tuple of two elements that each fit #send^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureWithElse)
{
  const char* src =
    "class X\n"
    "class G[A]\n"
    "primitive P\n"
    "  fun f[A](x: (G[X] ref | A)): String =>\n"
    "    match x\n"
    "    | let g: G[X] ref => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[G[X] val](G[X])\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 6, "(G[X ref] ref | A #any)", "G[X ref] ref",
    "matching #any with G[X ref] ref^ could violate capabilities: #any "
    "isn't a subcap of ref^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesStructCapture)
{
  const char* src =
    "struct S\n"
    "  var x: U64 = 7\n"
    "primitive P\n"
    "  fun f[A](x: ((S ref, U8) | A)): String =>\n"
    "    match x\n"
    "    | (let s: S ref, let n: U8) => \"S\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[(S tag, U8)]((S, 1))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 6, "((S ref, U8 val) | A #any)", "(S ref, U8 val)",
    "matching #any with S ref^ could violate capabilities: #any isn't a "
    "subcap of ref^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesUnionInTuple)
{
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun f[A: Any iso](x: A): String =>\n"
    "    match consume x\n"
    "    | (let a: C ref, let b: (C val | D ref)) => \"taken\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Any iso = (recover C end, recover D end)\n"
    "    P.f[Any iso](consume t)\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 6, "A iso ^", "(C ref, (C val | D ref))",
    "Any iso^ can't be matched against (C ref^, (C val^ | D ref^)): two "
    "elements of a tuple held as Any iso^ can be the same object, so every "
    "C ref^ must be able to refer to the same object as every C val^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesUnionInTupleOutOfAnyTag)
{
  // A tuple of tags fits the pattern, but the pattern's first element also
  // takes a U8, which is a val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A: Any tag](x: A): String =>\n"
    "    match x\n"
    "    | (let a: (C tag | U8), let b: C tag) => \"pair\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Any tag]((C, C))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 5, "A tag", "((C tag | U8 val), C tag)",
    "matching Any tag with U8 val^ could violate capabilities: tag isn't a "
    "subcap of val^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesUnionOfOneMachineWord)
{
  const char* src =
    "type OrBox[A] is (A | U8 box)\n"
    "primitive P\n"
    "  fun f[A: OrBox[U8 tag]](x: (A | String)): Bool =>\n"
    "    match x\n"
    "    | let n: U8 box => true\n"
    "    else\n"
    "      false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[OrBox[U8 tag]](U8(5))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 5, "(A #alias | String val)", "U8 box",
    "matching U8 tag with U8 box^ could violate capabilities: tag isn't a "
    "subcap of box^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesValuePatternAfterCoveredClass)
{
  const char* src =
    "class C\n"
    "class K\n"
    "  fun eq(that: C ref): Bool => true\n"
    "primitive P\n"
    "  fun f[A: Any #read](x: (A | C ref | K box), k: K): String =>\n"
    "    match x\n"
    "    | let t: K box => \"K\"\n"
    "    | k => \"equal\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun in_tuple[A: Any #read](x: ((A | C ref | K box), U64), k: K)\n"
    "    : String\n"
    "  =>\n"
    "    match x\n"
    "    | (let t: K box, let n: U64) => \"K\"\n"
    "    | (k, 1) => \"equal\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8](C, K)\n"
    "    P.in_tuple[U8]((C, 1), K)\n"
    "    P.f[C box](C, K)\n"
    "    P.in_tuple[C box]((C, 1), K)\n";

  const char* errs[] = {capture_err, capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 8, "(A #read | C ref | K box)", "C ref",
    "matching Any #read with C ref^ could violate capabilities: #read "
    "isn't a subcap of ref^"));
  DO(check_denied_case(1, 17, "((A #read | C ref | K box), U64 val)",
    "(C ref, U64 val)",
    "matching Any #read with C ref^ could violate capabilities: #read "
    "isn't a subcap of ref^"));
}

TEST_F(CodegenMatchErrorsTest, ValuePatternWithWiderEqTypeArgDeniesCapture)
{
  const char* src =
    "class C\n"
    "class Loose\n"
    "  fun eq(that: (Any box | U8)): Bool => true\n"
    "primitive P\n"
    "  fun f[A](x: ((A | U8), Bool)): String =>\n"
    "    match x\n"
    "    | (let a: C tag, true) => \"tag\"\n"
    "    | (Loose, true) => \"loose\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[D tag]((U8(1), true))\n"
    "class D\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 8, "((A #any | U8 val), Bool val)",
    "((Any box | U8 val), Bool val)",
    "matching #any with Any box^ could violate capabilities: #any isn't a "
    "subcap of box^"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureBesideEqOfTypeArg)
{
  // For B = U8, Q's eq doesn't take Q, so the case matches no value. For
  // B = Any val it does, and the case can then take a G[X] val as a ref.
  const char* src =
    "class X\n"
    "class G[A]\n"
    "primitive Q[A: Any val]\n"
    "  fun eq(that: A): Bool => this is that\n"
    "  fun ne(that: A): Bool => true\n"
    "primitive P\n"
    "  fun f[A, B: Any val](x: ((A | None), Q[B])): String =>\n"
    "    match x\n"
    "    | (let g: G[X] ref, Q[B]) => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[G[X] val, U8]((G[X], Q[U8]))\n";

  const char* errs[] = {capture_err, NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_denied_case(0, 9, "((A #any | None val), Q[B val] val)",
    "(G[X ref] ref, B val)",
    "matching #any with G[X ref] ref^ could violate capabilities: #any "
    "isn't a subcap of ref^"));
}

// The definition shows that the first tuple in the pattern covers the second
// one without opening T. For the type argument U, the same check opens an
// alias for each element and reaches its limit. So each case is safe, and code
// generation can't show it.
TEST_F(CodegenMatchErrorsTest, CaseThatReachesLimitForTypeArgumentIsError)
{
  auto pattern = [](const char* element, const char* first = "")
  {
    std::string elements = first;

    for(int i = 0; i < 300; i++)
      elements += std::string(", ") + element;

    return "((C val, Any val" + elements + ") | (C ref, AN" + elements + "))";
  };

  struct
  {
    std::string src;
    size_t line;
    std::vector<const char*> frames;
  } const cases[] =
  {
    {"primitive P\n"
      "  fun f[T: Any val](x: Any val): String =>\n"
      "    match x\n"
      "    | let y: " + pattern("T") + " => \"A\"\n"
      "    else\n"
      "      \"else\"\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[U](U8(1))\n", 8,
      {"in P.f[U]"}},

    {"primitive P\n"
      "  fun f[T: Any val](x: Any val): Bool =>\n"
      "    try x as " + pattern("T") + "; true else false end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[U](U8(1))\n", 7,
      {"in P.f[U]"}},

    {"class Q[T: Any val]\n"
      "  fun f(x: Any val): String =>\n"
      "    match x\n"
      "    | let y: " + pattern("T", ", this->C box") + " => \"A\"\n"
      "    else\n"
      "      \"else\"\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q[U].f(U8(1))\n", 8,
      {"the match type or the pattern type depends on the receiver, and the "
        "compiler generates a box method for each receiver capability, called "
        "or not", "in Q[U].f, with a receiver of type Q[U]"}},

    {"trait T1[T: Any val]\n"
      "  fun f(x: Any val): String =>\n"
      "    match x\n"
      "    | let y: " + pattern("T") + " => \"A\"\n"
      "    else\n"
      "      \"else\"\n"
      "    end\n"
      "primitive Q is T1[U]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q.f(U8(1))\n", 8,
      {"in Q.f", "this type inherits the method, and a type argument in a "
        "provides list can decide the match type or the pattern type"}},
  };

  for(auto& c : cases)
  {
    std::string src = std::string(
      "class C\n"
      "class \\nosupertype\\ N\n"
      "type AN is (N | U8)\n"
      "type U is U8\n") + c.src;
    SCOPED_TRACE(c.frames[0]);

    DO(test_compile(src.c_str(), "expr"));
    TearDown();
    SetUp();

    DO(test_error(src.c_str(), "ir"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE(nullptr, strstr(e->msg, "this pattern is unsafe in this method "
      "for some type arguments or receivers: the match would need to "
      "differentiate by capability at run time"));
    DO(check_error_line(0, c.line));
    DO(check_frame_exact(0, "match type: Any val"));
    DO(check_frame_exact(0, "to compile this, change the pattern, or use other "
      "type arguments"));

    for(auto frame : c.frames)
      DO(check_frame_contains(0, frame));

    TearDown();
    SetUp();
  }
}

// The error names the type arguments and the receiver, which the source of the
// case doesn't show. It is reported for each capability of the receiver.
TEST_F(CodegenMatchErrorsTest, UndecidedMatchNamesReceiverAndTypeArguments)
{
  const char* p_src =
    "primitive W[X]\n"
    "primitive P1\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "class D[A: Any #read]\n"
    "  fun f(x: (GrowBare[P1] box | this->A | None)): U32 =>\n"
    "    match x\n"
    "    | let l: (LoopI box | GrowBare[P1] box) => 1\n"
    "    else\n"
    "      2\n"
    "    end\n";
  const char* src =
    "use \"p\"\n"
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    D[C ref].f(GrowBare[P1])\n";

  add_module("p", p_src);
  const char* errs[] = {match_undecided_err, match_undecided_err,
    match_undecided_err, NULL};
  DO(test_expected_errors(src, "ir", errs));

  for(size_t i = 0; i < 3; i++)
  {
    DO(check_frame_contains(i,
      "in D[C ref].f, with a receiver of type D[C ref] "));
    DO(check_frame_contains(i,
      "the program uses D[C ref].f with these type arguments"));
  }
}
