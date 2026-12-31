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

static const char* const unsafe_pattern_err =
  "this pattern is unsafe in this method for some type arguments or "
  "receivers: the match would need to differentiate by capability at run time";

static const char* const unsafe_reachable_reason =
  "the pattern is unsafe for some values of the match type, but it can safely "
  "take a value that may reach it, so the compiler can't generate it or skip "
  "it";

// Cx[U8, U16, U32] is a subtype of I[U8, U16, U32, U64, String] via Z, but
// comparing Cx3 and I5 directly hits the subtype step limit.
static const char* const cx3_i5_types =
  "class Cx[A, B, C]\n"
  "  fun swap(): Cx[B, A, C] => Cx[B, A, C]\n"
  "  fun turn(): Cx[B, C, A] => Cx[B, C, A]\n"
  "interface I[A, B, C, D, E]\n"
  "  fun swap(): I[B, A, C, D, E]\n"
  "  fun turn(): I[B, C, D, E, A]\n"
  "interface Z\n"
  "  fun swap(): Z\n"
  "  fun turn(): Z\n"
  "type Cx3 is Cx[U8, U16, U32]\n"
  "type I5 is I[U8, U16, U32, U64, String]\n";

class CodegenMatchErrorsTest : public PassTest
{
protected:
  void check_unsafe_case(size_t index, size_t line, const char* match_type,
    const char* pattern_type, const char* in_frame,
    const char* reason = unsafe_reachable_reason)
  {
    DO(check_error_line(index, line));
    DO(check_frame_exact(index, match_type));
    DO(check_frame_exact(index, pattern_type));
    DO(check_frame_contains(index, reason));
    DO(check_frame_exact(index, in_frame));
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
  DO(check_error_line(0, 15));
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
  DO(check_error_line(0, 18));
  DO(check_frame_exact(0, "match type: (Cx3 ref | None val)"));
  DO(check_frame_exact(0, "pattern type: I5 ref"));
  DO(check_frame_exact(0, "in Main.f"));
}

TEST_F(CodegenMatchErrorsTest, MatchUndecidedOverlapCheckThroughTypeArg)
{
  std::string src = std::string(cx3_i5_types) +
    "primitive P\n"
    "  fun f[A](x: (A | I5 ref)): String =>\n"
    "    match x\n"
    "    | let l: I5 ref => \"I5\"\n"
    "    | let a: A! => \"A\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let z: Z = Cx3\n"
    "    P.f[Cx3 val](recover val Cx3 end)\n";

  const char* errs[] = {match_undecided_err, match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 15));
  DO(check_frame_exact(0, "pattern type: I5 ref"));
  DO(check_frame_exact(0, "in P.f[Cx3 val]"));
  DO(check_error_line(1, 16));
  DO(check_frame_exact(1, "pattern type: Cx3 val"));
  DO(check_frame_exact(1, "in P.f[Cx3 val]"));
}

TEST_F(CodegenMatchErrorsTest, UndecidedMatchOfInterfaceAgainstClass)
{
  std::string src = std::string(cx3_i5_types) +
    "primitive P\n"
    "  fun apply[A, B](x: B): String =>\n"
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
  DO(check_error_line(0, 15));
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
    "  fun apply[A, B](x: B): String =>\n"
    "    match consume x\n"
    "    | let t: A => \"match\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: Cx[U8, U16, U32] = Cx[U8, U16, U32]\n"
    "    let z: Z = c\n"
    "    P[(I[U8, U16, U32, U64, String], U8),\n"
    "      (Cx[U8, U16, U32], U8)]((c, 1))\n";

  const char* errs[] = {match_undecided_err, NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  DO(check_error_line(0, 15));
  DO(check_frame_exact(0,
    "match type: (Cx[U8 val, U16 val, U32 val] ref^, U8 val^)"));
  DO(check_frame_exact(0,
    "pattern type: (I[U8 val, U16 val, U32 val, U64 val, String val] ref, "
    "U8 val)"));
  DO(check_frame_exact(0,
    "in P.apply[(I[U8 val, U16 val, U32 val, U64 val, String val] ref, "
    "U8 val), (Cx[U8 val, U16 val, U32 val] ref, U8 val)]"));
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
    unsafe_pattern_err, unsafe_pattern_err,
    unsafe_pattern_err, unsafe_pattern_err, NULL
  };
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 18, "match type: (C tag | Tv box)",
    "pattern type: Any box", "in P.alone[C tag]"));
  DO(check_unsafe_case(1, 24, "match type: (Tv box, (D ref | D val))",
    "pattern type: (Any box, D val)", "in P.in_tuple[D ref]"));
  DO(check_unsafe_case(2, 30, "match type: (Tw tag, (D ref | D val))",
    "pattern type: ((Tv box | Tw tag), D val)",
    "in P.two_capabilities[D ref]"));
  DO(check_unsafe_case(3, 36, "match type: (Tv box, (D ref | D val))",
    "pattern type: ((Tv box & Tw box), D val)", "in P.intersection[D ref]"));
}

// Pr.eq accepts only Tr, which Pr does not implement, so the first case takes
// no Pr value and Pr reaches the second case.
TEST_F(CodegenMatchErrorsTest, PrimitiveWhoseEqDoesNotTakeItDeniesCapture)
{
  const char* src =
    "trait Tr\n"
    "primitive Pr\n"
    "  fun eq(that: Tr val): Bool => this is that\n"
    "  fun ne(that: Tr val): Bool => not eq(that)\n"
    "primitive Q is Tr\n"
    "class C\n"
    "primitive P\n"
    "  fun f[A](x: (A | Pr | Q)): String =>\n"
    "    match x\n"
    "    | Pr => \"Pr value\"\n"
    "    | let c: (C ref | Pr) => \"C ref or Pr\"\n"
    "    else \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8](Pr)\n"
    "    P.f[C val](Pr)\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 11, "match type: (C val | Pr val | Q val)",
    "pattern type: (C ref | Pr val)", "in P.f[C val]"));
}

// P[U8].eq selects the guarded specialization that returns false, so P[U8] can
// reach the second case.
TEST_F(CodegenMatchErrorsTest, PrimitiveWithSpecializedEqDeniesCapture)
{
  const char* src =
    "class C\n"
    "primitive Q\n"
    "primitive P[A: Any val]\n"
    "  fun eq(that: P[A]): Bool iftype A <: U8 => false\n"
    "  fun eq(that: P[A]): Bool => this is that\n"
    "  fun ne(that: P[A]): Bool => not eq(that)\n"
    "primitive F\n"
    "  fun f[A](x: (A | P[U8] | Q)): String =>\n"
    "    match x\n"
    "    | P[U8] => \"value\"\n"
    "    | let c: (C ref | P[U8]) => \"C ref or P\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    F.f[U8](P[U8])\n"
    "    F.f[C val](P[U8])\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 11, "match type: (C val | P[U8 val] val | Q val)",
    "pattern type: (C ref | P[U8 val] val)", "in F.f[C val]"));
}

// The receiver's capability determines this->C: with a val receiver and A as
// C ref, the operand can hold a C as a val or a ref, which runtime type checks
// cannot distinguish, emitting the receiver-specific note.
TEST_F(CodegenMatchErrorsTest, ReceiverDeniesCapture)
{
  const char* src =
    "class C\n"
    "class D[A]\n"
    "  let _c: C = C\n"
    "  fun f(own: Bool, a: A!): String =>\n"
    "    let x: (this->C | A! | None) = if own then _c else a end\n"
    "    match x\n"
    "    | let c: A! => \"a\"\n"
    "    else\n"
    "      \"other\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D[C ref] = D[C ref]\n"
    "    d.f(true, C)\n"
    "    d.f(false, C)\n";

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 7, "match type: (C box | C ref | None val)",
    "pattern type: C ref",
    "in D[C ref].f, with a receiver of type D[C ref] box"));
  DO(check_frame_exact(0,
    "the match type or the pattern type depends on the receiver, and the "
    "compiler generates a box method for each receiver capability, called or "
    "not"));
  DO(check_frame_contains(0, "To compile this, change the pattern"));
  DO(check_unsafe_case(1, 7, "match type: (C val | C ref | None val)",
    "pattern type: C ref",
    "in D[C ref].f, with a receiver of type D[C ref] val"));
  DO(check_frame_exact(1,
    "the match type or the pattern type depends on the receiver, and the "
    "compiler generates a box method for each receiver capability, called or "
    "not"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureAfterBoolLiteral)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A](x: (Bool, (A | C ref))): String =>\n"
    "    match x\n"
    "    | (true, let t: C box) => \"true\"\n"
    "    | (let b: Bool, let r: C ref) => \"ref\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C box]((false, C))\n"
    "    P.f[C box]((true, C))\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 6, "match type: (Bool val, (C box | C ref))",
    "pattern type: (Bool val, C ref)", "in P.f[C box]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureAfterCaseThatCanFail)
{
  const char* src =
    "class C\n"
    "  let n: U64\n"
    "  new create(n': U64) => n = n'\n"
    "  fun eq(that: C box): Bool => n == that.n\n"
    "primitive P\n"
    "  fun guarded[A](x: (A | C ref), b: Bool): String =>\n"
    "    match x\n"
    "    | let t: Any tag if b => \"guarded\"\n"
    "    | let r: C ref => \"ref\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun value[A](x: (A | C ref), c: C): String =>\n"
    "    match x\n"
    "    | c => \"equal\"\n"
    "    | let r: C ref => \"ref\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.guarded[C box](C(1), false)\n"
    "    P.value[C box](C(1), C(2))\n";

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 9, "match type: (C box | C ref)",
    "pattern type: C ref", "in P.guarded[C box]"));
  DO(check_unsafe_case(1, 16, "match type: (C box | C ref)",
    "pattern type: C ref", "in P.value[C box]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureAfterCaseThatLeavesTuples)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: ((C val | C ref | None), Bool) = (C, true)\n"
    "    P.f[((C val | C ref | None), Bool)]((1, u))\n"
    "primitive P\n"
    "  fun f[A](x: (U32, A)): String =>\n"
    "    match x\n"
    "    | (let a: U32, (let p: None, let y: Bool)) => \"first\"\n"
    "    | (let a: U32, (let q: C ref, let z: Bool)) => \"second\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 10,
    "match type: (U32 val, ((C val | C ref | None val), Bool val))",
    "pattern type: (U32 val, (C ref, Bool val))",
    "in P.f[((C val | C ref | None val), Bool val)]"));
}

// Eleven prior cases over 23 tuple elements exceed the combination cap, so the
// compiler reports the too-many-combinations note rather than proving
// reachability.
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

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_line(0, 32));
  DO(check_frame_exact(0,
    "match type: ((G[X ref] ref | G[X ref] val), N, N, N, N, N, N, N, N, N, "
    "N, N, N, N, N, N, N, N, N, N, N, N, N)"));
  DO(check_frame_exact(0,
    "pattern type: (G[X ref] ref, _, _, _, _, _, _, _, _, _, _, _, _, _, _, "
    "_, _, _, _, _, _, _, _)"));
  DO(check_frame_contains(0,
    "the match has too many combinations of types to check which values may "
    "reach the pattern, so the compiler can't skip it"));
  DO(check_frame_exact(0, "in P.f[G[X ref] val]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureBeforeCoveringCase)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A](x: (A | C ref)): String =>\n"
    "    match x\n"
    "    | let c: C ref => \"ref\"\n"
    "    | let t: Any tag => \"any\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[C box](C)\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5, "match type: (C box | C ref)",
    "pattern type: C ref", "in P.f[C box]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureBeforeGuardedCase)
{
  const char* src =
    "class G\n"
    "primitive P\n"
    "  fun f[A](x: (G ref | A), b: Bool): String =>\n"
    "    match x\n"
    "    | let g: G ref => \"G\"\n"
    "    | let t: Any tag if b => \"guarded\"\n"
    "    | let a: A! => \"A\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[G val](G, false)\n";

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5, "match type: (G ref | G val)",
    "pattern type: G ref", "in P.f[G val]"));
  DO(check_unsafe_case(1, 7, "match type: (G ref | G val)",
    "pattern type: G val", "in P.f[G val]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureBeforeValueCase)
{
  const char* src =
    "trait Unequal\n"
    "  fun eq(that: Any tag): Bool => false\n"
    "class G is Unequal\n"
    "primitive P\n"
    "  fun f[A](x: (G ref | A), other: Unequal box): String =>\n"
    "    match x\n"
    "    | let g: G ref => \"G\"\n"
    "    | other => \"equal\"\n"
    "    | let a: A! => \"A\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[G val](G, G)\n";

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 7, "match type: (G ref | G val)",
    "pattern type: G ref", "in P.f[G val]"));
  DO(check_unsafe_case(1, 9, "match type: (G ref | G val)",
    "pattern type: G val", "in P.f[G val]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureInAnotherPackage)
{
  add_module("p",
    "class D\n"
    "class Inner[A]\n"
    "  fun show(x: (A | None | D ref)): String =>\n"
    "    match x\n"
    "    | let d: D ref => \"D\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n");

  const char* src =
    "use \"p\"\n"
    "class Outer[A]\n"
    "  let inner: Inner[A] = Inner[A]\n"
    "  fun show(x: (A | None)): String =>\n"
    "    inner.show(consume x)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Outer[D box].show(D)\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_source(0, 5, "| let d: D ref => \"D\""));
  DO(check_unsafe_case(0, 5, "match type: (D box | None val | D ref)",
    "pattern type: D ref", "in Inner[D box].show"));
  DO(check_frame_exact(0,
    "the program uses Inner[D box].show with these type arguments, perhaps "
    "through another type"));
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

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5, "match type: (G ref | G val)",
    "pattern type: G ref", "in P.f[G val]"));
  DO(check_unsafe_case(1, 6, "match type: (G ref | G val)",
    "pattern type: G val", "in P.f[G val]"));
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

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_error_source(0, 9, "| let g: (G[X] ref | G[Y] ref)"));
  DO(check_unsafe_case(0, 9,
    "match type: (G[X ref] ref | G[Y ref] ref | G[Y ref] val)",
    "pattern type: (G[X ref] ref | G[Y ref] ref)", "in object literal.z"));
  DO(check_frame_at_line(0, 7,
    "this type inherits the method, and a type argument in a provides list "
    "can decide the match type or the pattern type",
    "let unsafe = object is Finder[G[Y] val] end"));
  DO(check_error_source(1, 9, "| let g: (G[X] ref | G[Y] ref)"));
  DO(check_unsafe_case(1, 9,
    "match type: (G[X ref] ref | G[Y ref] ref | Item)",
    "pattern type: (G[X ref] ref | G[Y ref] ref)", "in Mine[U8 val].z"));
  DO(check_frame_at_line(1, 3,
    "this type inherits the method, and a type argument in a provides list "
    "can decide the match type or the pattern type",
    "class Mine[B] is Finder[Item]"));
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

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5,
    "match type: (((C val | C ref), (C val | C ref)), U8 val)",
    "pattern type: ((C ref, C ref), U8 val)", "in P.f[C val]"));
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

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 6,
    "match type: ((G[X ref] ref | G[X ref] val), U8 val)",
    "pattern type: (G[X ref] ref, U8 val)", "in P.f[G[X ref] val]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureOfSameNameInTwoPackages)
{
  add_module("p",
    "primitive P\n"
    "  fun f[A, B: Any ref](x: (A | B)): String =>\n"
    "    match x\n"
    "    | let c: B => \"C\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n");

  add_module("a",
    "use \"p\"\n"
    "class C\n"
    "primitive CallA\n"
    "  fun apply(): String =>\n"
    "    P.f[C box, C ref](C)\n");

  add_module("b",
    "use \"p\"\n"
    "class C\n"
    "primitive CallB\n"
    "  fun apply(): String =>\n"
    "    P.f[C box, C ref](C)\n");

  const char* src =
    "use a = \"a\"\n"
    "use b = \"b\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    a.CallA()\n"
    "    b.CallB()\n";

  // Two distinct packages each define class C, so both errors are reported.
  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  for(size_t i = 0; i < 2; i++)
  {
    DO(check_error_source(i, 4, "| let c: B => \"C\""));
    DO(check_unsafe_case(i, 4, "match type: (C box | C ref)",
      "pattern type: C ref", "in P.f[C box, C ref]"));
    DO(check_frame_exact(i,
      "the program uses P.f[C box, C ref] with these type arguments, perhaps "
      "through another type"));
  }
}

// The compiler copies a field initialiser into each constructor. Each type
// argument of the class can still have an error of its own in it.
TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureInFieldInitialiser)
{
  const char* src =
    "class C\n"
    "primitive Pick\n"
    "  fun of[A](c: C): (A | C ref) => c\n"
    "class H[A]\n"
    "  let s: String =\n"
    "    match Pick.of[A](C)\n"
    "    | let r: C ref => \"ref\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    H[C box]\n"
    "    H[C tag]\n";

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_info_at(0, "match type: (C box | C ref)", 7, 7));
  DO(check_info_at(1, "match type: (C tag | C ref)", 7, 7));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureReportedForEachTypeArgument)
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
    unsafe_pattern_err, unsafe_pattern_err, unsafe_pattern_err,
    unsafe_pattern_err, unsafe_pattern_err, unsafe_pattern_err, NULL
  };
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 6, "match type: (C box | C ref)",
    "pattern type: C ref", "in Copy.f[C box]"));
  DO(check_unsafe_case(1, 6, "match type: (C tag | C ref)",
    "pattern type: C ref", "in P.f[C tag]"));
  DO(check_unsafe_case(2, 15,
    "match type: (C box | C ref | G[U8 val] ref | G[U16 val] ref)",
    "pattern type: (C ref | G[U16 val] ref)", "in Q.f[C box, U16 val]"));
  DO(check_unsafe_case(3, 15,
    "match type: (C box | C ref | G[U8 val] ref | G[U16 val] ref)",
    "pattern type: (C ref | G[U8 val] ref)", "in Q.f[C box, U8 val]"));
  DO(check_unsafe_case(4, 20, "match type: (C box | C ref)",
    "pattern type: C ref", "in Q.g[C box]"));
  DO(check_error_at(4, 20, 15));
  DO(check_unsafe_case(5, 20, "match type: (C box | C ref)",
    "pattern type: C ref", "in Q.g[C box]"));
  DO(check_error_at(5, 20, 48));
}

TEST_F(CodegenMatchErrorsTest, TypeArgThatIsTupleDeniesCaptureOutOfAnyIso)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A, T: #send](x: A): String =>\n"
    "    match consume x\n"
    "    | let y: (T | U8) => \"matched\"\n"
    "    else\n"
    "      \"no match\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Any iso, (C iso, C iso)](recover C end)\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5, "match type: Any iso^",
    "pattern type: ((C iso, C iso) | U8 val)",
    "in P.f[Any iso, (C iso, C iso)]"));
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

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 6, "match type: (G[X ref] ref | G[X ref] val)",
    "pattern type: G[X ref] ref", "in P.f[G[X ref] val]"));
}

// Big has 512 tuple alternatives (above the match split cap), but the compiler
// must still prove G[X] ref reaches the pattern rather than bailing out with
// the too-many-combinations note.
TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureWithLargeUnion)
{
  const char* src =
    "class X\n"
    "class G[A]\n"
    "type N is (U8 | U16)\n"
    "type Big is (N, N, N, N, N, N, N, N, N)\n"
    "primitive P\n"
    "  fun f[A](x: (A | G[X] ref)): String =>\n"
    "    match x\n"
    "    | let g: G[X] ref => \"G\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[(Big | G[X] val)](G[X])\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 8,
    "match type: (Big | G[X ref] val | G[X ref] ref)",
    "pattern type: G[X ref] ref", "in P.f[(Big | G[X ref] val)]"));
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

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 6,
    "match type: ((S ref, U8 val) | (S tag, U8 val))",
    "pattern type: (S ref, U8 val)", "in P.f[(S tag, U8 val)]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesUnionInTuple)
{
  const char* src =
    "class C\n"
    "class D\n"
    "primitive P\n"
    "  fun f[A](x: A): String =>\n"
    "    match consume x\n"
    "    | (let a: C ref, let b: (C val | D ref)) => \"taken\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Any iso = (recover C end, recover D end)\n"
    "    P.f[Any iso](consume t)\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 6, "match type: Any iso^",
    "pattern type: (C ref, (C val | D ref))", "in P.f[Any iso]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesUnionInTupleOutOfAnyTag)
{
  // A tuple of tags fits the pattern, but the pattern's first element also
  // takes a U8, which is a val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[A](x: A): String =>\n"
    "    match x\n"
    "    | (let a: (C tag | U8), let b: C tag) => \"pair\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Any tag]((C, C))\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5, "match type: Any tag",
    "pattern type: ((C tag | U8 val), C tag)", "in P.f[Any tag]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesUnionOfOneMachineWord)
{
  const char* src =
    "type OrBox[A] is (A | U8 box)\n"
    "primitive P\n"
    "  fun f[A](x: (A | String)): Bool =>\n"
    "    match x\n"
    "    | let n: U8 box => true\n"
    "    else\n"
    "      false\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[OrBox[U8 tag]](U8(5))\n";

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 5, "match type: (OrBox[U8 tag] | String val)",
    "pattern type: U8 box", "in P.f[OrBox[U8 tag]]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesValuePatternAfterCoveredClass)
{
  const char* src =
    "class C\n"
    "class K\n"
    "  fun eq(that: C ref): Bool => true\n"
    "primitive P\n"
    "  fun f[A](x: (A | C ref | K box), k: K): String =>\n"
    "    match x\n"
    "    | let t: K box => \"K\"\n"
    "    | k => \"equal\"\n"
    "    else\n"
    "      \"else\"\n"
    "    end\n"
    "  fun in_tuple[A](x: ((A | C ref | K box), U64), k: K): String =>\n"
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

  const char* errs[] = {unsafe_pattern_err, unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 8, "match type: (C box | C ref | K box)",
    "pattern type: C ref", "in P.f[C box]"));
  DO(check_unsafe_case(1, 15, "match type: ((C box | C ref | K box), U64 val)",
    "pattern type: (C ref, U64 val)", "in P.in_tuple[C box]"));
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

  const char* errs[] = {unsafe_pattern_err, NULL};
  DO(test_expected_errors(src, "ir", errs));
  DO(check_unsafe_case(0, 8, "match type: ((D tag | U8 val), Bool val)",
    "pattern type: ((Any box | U8 val), Bool val)", "in P.f[D tag]"));
}

TEST_F(CodegenMatchErrorsTest, TypeArgDeniesCaptureBesideEqOfTypeArg)
{
  // For U8, Q's eq doesn't take Q, so Q's case matches no value.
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

  DO(test_compile(src, "ir"));
}

TEST_F(CodegenMatchErrorsTest, EqOfConstraintTakesFewerValuesThanEqOfPrimitive)
{
  // The type of b is B, so its case takes only what the eq of the constraint
  // takes. That can leave out Q, although Q's own eq takes it.
  struct { const char* constraint; const char* cases; bool ok; } tests[] = {
    // The match never calls eq for a Q, so the second case has to run for it.
    {"(Q | R)",
      "| (_, b) => 1 | (let g: (G[X] ref | None), let q: Q) => 2 else 0",
      false},
    {"HasEq[W]",
      "| (_, b) => 1 | (let g: (G[X] ref | None), let q: Q) => 2 else 0",
      false},
    {"HasEq[W]",
      "| (_, b) => 1 | (let g: (G[X] ref | None), let q: Q) => 2"
      " | (_, let q: Q) => 3 | (_, W) => 4", false},
    // With this constraint, the match calls eq for a Q too.
    {"HasEq[(W | Q)]",
      "| (_, b) => 1 | (let g: (G[X] ref | None), let q: Q) => 2 else 0",
      true},
    {"HasEq[Any val]",
      "| (_, b) => 1 | (let g: (G[X] ref | None), let q: Q) => 2 else 0",
      true},
    // The match calls eq only for a W, and a W is never Q.
    {"HasEq[W]",
      "| (let g: (G[X] ref | None), b) => 1 | (_, Q) => 2 else 0", true}};

  for(auto& t : tests)
  {
    std::string src = std::string(
      "class X\n"
      "class G[A]\n"
      "primitive W\n"
      "interface val HasEq[T]\n"
      "  fun eq(that: T): Bool\n"
      "  fun ne(that: T): Bool\n"
      "primitive Q\n"
      "  fun eq(that: ") + ((strcmp(t.constraint, "HasEq[Any val]") == 0) ?
        "Any val" : "(W | Q)") + "): Bool => this is that\n"
      "  fun ne(that: " + ((strcmp(t.constraint, "HasEq[Any val]") == 0) ?
        "Any val" : "(W | Q)") + "): Bool => true\n"
      "primitive R\n"
      "  fun eq(that: (W | R)): Bool => this is that\n"
      "  fun ne(that: (W | R)): Bool => true\n"
      "primitive P\n"
      "  fun f[A, B: " + t.constraint + "](x: ((A | None), (Q | W)), b: B)"
      ": U8 =>\n"
      "    match x\n"
      "    " + t.cases + " end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[G[X] val, Q]((None, Q), Q)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "ir"));
    } else {
      const char* errs[] = {unsafe_pattern_err, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errs));
    }
  }
}

TEST_F(CodegenMatchErrorsTest, EqTakesPrimitiveForTheTypeArgument)
{
  // Q's eq takes Q for B = Any val, but not for every B. The type argument for
  // A denies each capture of g, and no value that is left can match it.
  struct { const char* type; const char* cases; const char* type_arg;
    const char* value; bool ok; } tests[] = {
    // The second element of the pattern can only be a Q, never a W.
    {"((A, Q[B]) | (G[X] ref, W))",
      "| (let g: G[X] ref, Q[B]) => 1", "Any val",
      "(recover val G[X] end, Q[Any val])", true},
    // An earlier case takes each Q.
    {"((A | None), (Q[B] | None))",
      "| (_, Q[B]) => 1 | (let g: (G[X] ref | None), let q: Q[B]) => 2",
      "Any val", "(None, Q[Any val])", true},
    {"((A | None), (U8, (Q[B] | None)))",
      "| (_, (_, Q[B])) => 1"
      " | (let g: (G[X] ref | None), (_, let q: Q[B])) => 2",
      "Any val", "(None, (1, Q[Any val]))", true},
    // Q[W]'s eq takes a W and not Q[W], and a W is never Q.
    {"((A, Q[B]) | (G[X] ref, W))",
      "| (let g: G[X] ref, Q[B]) => 1", "W",
      "(recover val G[X] end, Q[W])", true},
    {"((A | None), (Q[B] | None))",
      "| (let g: (G[X] ref | None), Q[B]) => 1", "None",
      "(None, Q[None])", true},
    // A capture doesn't use eq, so it takes each Q.
    {"((A | None), (Q[B] | None))",
      "| (let g: (G[X] ref | None), let q: Q[B]) => 1", "None",
      "(None, Q[None])", false},
    // For U8 the earlier case takes no Q.
    {"((A | None), (Q[B] | None))",
      "| (_, Q[B]) => 1 | (let g: (G[X] ref | None), let q: Q[B]) => 2", "U8",
      "(None, Q[U8])", false}};

  for(auto& t : tests)
  {
    std::string src = std::string(
      "class X\n"
      "class G[A]\n"
      "primitive W\n"
      "primitive Q[A: Any val]\n"
      "  fun eq(that: A): Bool => this is that\n"
      "  fun ne(that: A): Bool => true\n"
      "primitive P\n"
      "  fun f[A, B: Any val](x: ") + t.type + "): U8 =>\n"
      "    match x\n"
      "    " + t.cases + "\n"
      "    else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[G[X] val, " + t.type_arg + "](" + t.value + ")\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(t.ok)
    {
      DO(test_compile(src.c_str(), "ir"));
    } else {
      const char* errs[] = {unsafe_pattern_err, NULL};
      DO(test_expected_errors(src.c_str(), "ir", errs));
    }
  }
}
