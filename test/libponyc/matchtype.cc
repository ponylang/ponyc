#include <gtest/gtest.h>
#include <string>
#include <platform.h>
#include <ast/astbuild.h>
#include <type/alias.h>
#include <type/matchtype.h>
#include "util.h"
#include "ponyassert.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

class MatchTypeTest : public PassTest
{};


TEST_F(MatchTypeTest, SimpleTypes)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, i1: I1, i2: I2, t1: T1, t2: T2)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c2"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("t2"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("i1"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("i2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("i2"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("t2"), type_of("t1"), NULL, &opt));
}


// A pattern can't bind a whole tuple as a type that the tuple matches through
// its elements but isn't a subtype of (ponylang/ponyc#7775).
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) =>\n"
    "    match x\n"
    "    | let p: ((U64, Bool) | (None, Bool)) => None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, BoxedTupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool) | String)) =>\n"
    "    match x\n"
    "    | let p: ((U64, Bool) | (None, Bool)) => None\n"
    "    | let s: String => None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The capture covers one combination of the tuple. The exhaustiveness check
// counts it, so without the error the last case would run unchecked for a
// value the capture's runtime test doesn't match.
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsPartOfItsCombinations)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U8 | String), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let p: ((U8, Bool) | F32) => None\n"
    "    | (let s: String, let b: Bool) => None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, TupleOfUnionsCapturedWithNarrowerElementUnion)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U8 | String), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let p: (((U8 | I8), Bool) | F32) => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsNarrowerTuple)
{
  const char* src =
    "type Pair is (U64, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) =>\n"
    "    match x\n"
    "    | let p: Pair => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// `let _: T` tests the type as a capture does.
TEST_F(MatchTypeTest, TupleOfUnionsMatchedByTypeAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U8 | String), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let _: ((U8, Bool) | F32) => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, NestedTupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), U8)) =>\n"
    "    match x\n"
    "    | (let p: ((U64, Bool) | (None, Bool)), _) => None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// `as` with a type that isn't a tuple is a match with one capture.
TEST_F(MatchTypeTest, TupleOfUnionsAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) ? =>\n"
    "    x as ((U64, Bool) | String)";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A capture type that the tuple is a subtype of is valid.
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsItsSupertypes)
{
  const char* src =
    "type Wide is ((U64 | None | String), Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)) =>\n"
    "    match x\n"
    "    | let a: Wide => None\n"
    "    end\n"
    "    match x\n"
    "    | let b: (((U64 | None), Bool) | String) => None\n"
    "    end";

  DO(test_compile(src, "expr"));
}

// Tuple patterns that cover every combination of the element unions make the
// match exhaustive, though the tuple isn't a subtype of the union of tuples.
TEST_F(MatchTypeTest, TupleOfUnionsMatchedByElementsIsExhaustive)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)): U8 =>\n"
    "    match x\n"
    "    | (let u: U64, let b: Bool) => 1\n"
    "    | (None, let b: Bool) => 2\n"
    "    end";

  DO(test_compile(src, "expr"));
}

// A tuple of unions and the union of its combinations are different types
// with different layouts, so one can't stand in for the other as a type
// argument.
TEST_F(MatchTypeTest, GenericOfTupleOfUnionsIsNotGenericOfUnionOfTuples)
{
  const char* src =
    "class Cell[A: Any val]\n"
    "  var v: A\n"
    "  new create(v': A) => v = v'\n"
    "\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let c: Cell[((U8, Bool) | (None, Bool))] =\n"
    "      Cell[((U8 | None), Bool)]((U8(42), true))";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A value pattern binds the tuple as the parameter of its eq.
TEST_F(MatchTypeTest, TupleOfUnionsMatchedByValuePatternWithUnionOfTuplesEq)
{
  const char* src =
    "class val Probe\n"
    "  fun eq(that: ((U64, Bool) | (None, Bool))): Bool => true\n"
    "\n"
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool), k: Probe) =>\n"
    "    match x\n"
    "    | k => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, TupleWithInterfaceElementCapturedAsNarrowerTuple)
{
  const char* src =
    "type Pair is (U64, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (Any val, Bool)) =>\n"
    "    match x\n"
    "    | let p: Pair => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The type argument could be a union, so this is an error for every type
// argument.
TEST_F(MatchTypeTest, TupleWithTypeParameterElementCapturedAsNarrowerTuple)
{
  const char* src =
    "type Pair is (U64, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Any val](x: (A, Bool)) =>\n"
    "    match x\n"
    "    | let p: Pair => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, NestedTupleOfUnionsMatchedByTypeAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), U8)) =>\n"
    "    match x\n"
    "    | (let _: ((U64, Bool) | (None, Bool)), _) => None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, TupleOfUnionsAsNarrowerTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U64 | None), Bool)): (U64, Bool) ? =>\n"
    "    x as (U64, Bool)";

  DO(test_compile(src, "expr"));
}

// A tuple of concrete types matches only a type it is a subtype of, or a
// type parameter, so no layout can be wrong at definition.
TEST_F(MatchTypeTest, ConcreteTupleCapturedAsTypeParameter)
{
  const char* src =
    "class G[A: Any val]\n"
    "  fun f(x: (A | (U64, Bool))) =>\n"
    "    match x\n"
    "    | let a: A => None\n"
    "    | (let u: U64, let b: Bool) => None\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, AliasedTupleOfUnionsMatchedByElementsIsExhaustive)
{
  const char* src =
    "type T is ((U64 | None), Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (T | String)): U8 =>\n"
    "    match x\n"
    "    | (let u: U64, let b: Bool) => 1\n"
    "    | (None, let b: Bool) => 2\n"
    "    | let s: String => 3\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, TupleOfUnionsMatchedByElementsWithMissingCombination)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool) | String)): U8 =>\n"
    "    match x\n"
    "    | (let u: U64, let b: Bool) => 1\n"
    "    | let s: String => 3\n"
    "    end";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The cases split the first element into true and false, so the check needs
// the tuple's combinations. Eight Bools give 256, which is the limit for one
// tuple. The other member of the union doesn't count against it.
TEST_F(MatchTypeTest, ExhaustivenessLimitIsPerTuple)
{
  const char* src =
    "type B8 is\n"
    "  (Bool, Bool, Bool, Bool, Bool, Bool, Bool, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (B8 | None)): U8 =>\n"
    "    match x\n"
    "    | (true,\n"
    "      let b2: Bool, let b3: Bool, let b4: Bool, let b5: Bool,\n"
    "      let b6: Bool, let b7: Bool, let b8: Bool) => 1\n"
    "    | (false,\n"
    "      let b2: Bool, let b3: Bool, let b4: Bool, let b5: Bool,\n"
    "      let b6: Bool, let b7: Bool, let b8: Bool) => 2\n"
    "    | None => 3\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, ExhaustivenessOverTheLimitIsNotExhaustive)
{
  const char* src =
    "type B9 is\n"
    "  (Bool, Bool, Bool, Bool, Bool, Bool, Bool, Bool, Bool)\n"
    "\n"
    "primitive P\n"
    "  fun f(x: B9): U8 =>\n"
    "    match x\n"
    "    | (true,\n"
    "      let b2: Bool, let b3: Bool, let b4: Bool, let b5: Bool,\n"
    "      let b6: Bool, let b7: Bool, let b8: Bool, let b9: Bool) => 1\n"
    "    | (false,\n"
    "      let b2: Bool, let b3: Bool, let b4: Bool, let b5: Bool,\n"
    "      let b6: Bool, let b7: Bool, let b8: Bool, let b9: Bool) => 2\n"
    "    end";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest,
  NestedTupleOfUnionsMatchedByValuePatternWithUnionOfTuplesEq)
{
  const char* src =
    "class val Probe\n"
    "  fun eq(that: ((U64, Bool) | (None, Bool))): Bool => true\n"
    "\n"
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), U8), k: Probe) =>\n"
    "    match x\n"
    "    | (k, _) => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The subtype test accepts a type parameter in the capture type through its
// constraint. A type argument can make the layouts differ, so this is an
// error for every type argument.
TEST_F(MatchTypeTest, TupleOfUnionsCapturedAsTupleWithTypeParameterElement)
{
  const char* src =
    "type Trio[A] is (A, A, String)\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Any val](x: (((U8 | None), (U8 | None), String) | F32)) =>\n"
    "    match x\n"
    "    | let p: Trio[A] => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, IntersectionWithTupleOfUnionsCapturedAsUnionOfTuples)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool) & Any val)) =>\n"
    "    match x\n"
    "    | let p: ((U64, Bool) | (None, Bool)) => None\n"
    "    else None\n"
    "    end";

  const char* errs[] = {
    "((U64 val | None val), Bool val) is a tuple type, so it can't be a "
      "member of an intersection type: only traits and interfaces can",
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, TwoWholeTupleErrorsInOneTuplePattern)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (((U64 | None), Bool), ((U8 | None), Bool))) =>\n"
    "    match x\n"
    "    | (let p: ((U64, Bool) | (None, Bool)),\n"
    "      let q: ((U8, Bool) | (None, Bool))) => None\n"
    "    end";

  const char* errs[] = {
    "the compiler can't yet match a whole tuple against a type",
    "the compiler can't yet match a whole tuple against a type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// An alias of a concrete type is a concrete element.
TEST_F(MatchTypeTest, TupleWithAliasedConcreteElementCapturedAsTypeParameter)
{
  const char* src =
    "type Id is U64\n"
    "\n"
    "class G[A: Any val]\n"
    "  fun f(x: (A | (Id, Bool))) =>\n"
    "    match x\n"
    "    | let a: A => None\n"
    "    | (let u: U64, let b: Bool) => None\n"
    "    end";

  DO(test_compile(src, "expr"));
}

TEST_F(MatchTypeTest, Structs)
{
  const char* src =
    "struct S1\n"

    "interface Test\n"
    "  fun z(s1: S1, none: None)\n";

  TEST_COMPILE(src);

  // A program can't write a union with a struct member, but a method guard
  // with `or` can narrow a type parameter's bound to one.
  ASSERT_EQ(
    MATCHTYPE_DENY_NODESC,
    is_matchtype(typeexpr_of(TK_UNIONTYPE, {"s1", "none"}), type_of("s1"),
      NULL, &opt)
  );
}


TEST_F(MatchTypeTest, CompoundOperand)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3\n"
    "  fun h()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, i1: I1, i2: I2, t1: T1, t2: T2, t3: T3,\n"
    "    c1or2: (C1 | C2), c1ort2: (C1 | T2), t1and2: (T1 & T2))";

  TEST_COMPILE(src);

  // (C1 | C2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1or2"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1or2"), type_of("i1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1or2"), type_of("i2"), NULL, &opt));

  // (C1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1ort2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1ort2"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1ort2"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1ort2"), type_of("t2"), NULL, &opt));

  // (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t1and2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t1and2"), type_of("c2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("c3"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("t1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("t2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("t3"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("i1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1and2"), type_of("i2"), NULL, &opt));
}


TEST_F(MatchTypeTest, CompoundPattern)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3\n"
    "  fun h()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, i1: I1, i2: I2, t1: T1, t2: T2, t3: T3,\n"
    "    c1or2: (C1 | C2), c1ort2: (C1 | T2), t1and2: (T1 & T2))";

  TEST_COMPILE(src);

  // (C1 | C2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c2"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t2"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("c1or2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("i2"), type_of("c1or2"), NULL, &opt));

  // (C1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1"), type_of("c1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c2"), type_of("c1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("c1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t2"), type_of("c1ort2"), NULL, &opt));

  // (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c2"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c3"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t2"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t3"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("t1and2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i2"), type_of("t1and2"), NULL, &opt));
}


TEST_F(MatchTypeTest, BothCompound)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, i1: I1, i2: I2, t1: T1, t2: T2,\n"
    "    c1orc2: (C1 | C2), c1orc3: (C1 | C3), c3ort2: (C3 | T2),\n"
    "    t1ort2: (T1 | T2), t1andt2: (T1 & T2), i1andi2: (I1 & I2))";

  TEST_COMPILE(src);

  // (C1 | C2) vs (T1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1orc2"), type_of("t1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1ort2"), type_of("c1orc2"), NULL, &opt));

  // (C1 | C2) vs (C3 | T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1orc2"), type_of("c3ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c3ort2"), type_of("c1orc2"), NULL, &opt));

  // (C1 | C2) vs (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1orc2"), type_of("t1andt2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("t1andt2"), type_of("c1orc2"), NULL, &opt));

  // (C1 | C3) vs (T1 & T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1orc3"), type_of("t1andt2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1andt2"), type_of("c1orc3"), NULL, &opt));

  // (T1 & T2) vs (T1 | T2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1andt2"), type_of("t1ort2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("t1ort2"), type_of("t1andt2"), NULL, &opt));

  // (T1 & T2) vs (I1 & I2)
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1andt2"), type_of("i1andi2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(type_of("i1andi2"), type_of("t1andt2"), NULL, &opt));
}


TEST_F(MatchTypeTest, Tuples)
{
  const char* src =
    "interface I1\n"

    "interface I2\n"
    "  fun f()\n"

    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "class C3 is (T1 & T2)\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3, t1: T1, t2: T2,\n"
    "    c1c1: (C1, C1), c1c2: (C1, C2), c1c3: (C1, C3),\n"
    "    c2i1: (C2, I1), c3i1tag: (C3, I1 tag),\n"
    "    t1t2: (T1, T2), i1: I1, i2: I2)";

  TEST_COMPILE(src);

  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1"), type_of("c1c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1c1"), type_of("c1"), NULL, &opt));

  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c1c2"), type_of("t1t2"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("c1c3"), type_of("t1t2"), NULL, &opt));

  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("i1"), type_of("c1c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("i2"), type_of("c1c1"), NULL, &opt));

  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c2i1"), type_of("c3i1tag"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("c3i1tag"), type_of("c2i1"), NULL, &opt));

  // We can't make types with don't cares in as the type of a parameter. Modify
  // t1t2 instead.
  ast_t* t1t2 = type_of("t1t2");
  AST_GET_CHILDREN(t1t2, elem1, elem2);
  pony_assert(ast_id(elem1) == TK_NOMINAL);
  pony_assert(ast_id(elem2) == TK_NOMINAL);

  REPLACE(&elem2, NODE(TK_DONTCARETYPE));

  // (T1, _)
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), t1t2, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1c2"), t1t2, NULL, &opt));

  REPLACE(&elem1, NODE(TK_DONTCARETYPE));

  // (_, _)
  ASSERT_EQ(MATCHTYPE_REJECT, is_matchtype(type_of("c1"), t1t2, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(type_of("c1c2"), t1t2, NULL, &opt));
}


TEST_F(MatchTypeTest, Capabilities)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, t1: T1, t2: T2,\n"
    "    c1iso: C1 iso,\n"
    "    c1ref: C1 ref, c1val: C1 val, c1box: C1 box,\n"
    "    c2ref: C2 ref,\n"
    "    c1refc2ref: (C1 ref, C2 ref),\n"
    "    c1refc2val: (C1 ref, C2 val),\n"
    "    c1valc2ref: (C1 val, C2 ref),\n"
    "    c1reforc2ref: (C1 ref | C2 ref),\n"
    "    c1reforc2val: (C1 ref | C2 val),\n"
    "    c1valorc2ref: (C1 val | C2 ref),\n"
    "    t1refort2ref: (T1 ref | T2 ref),\n"
    "    t1refort2val: (T1 ref | T2 val),\n"
    "    t1valort2ref: (T1 val | T2 ref),\n"
    "    t1valort2val: (T1 val | T2 val),\n"
    "    t1refandt2ref: (T1 ref & T2 ref),\n"
    "    t1boxandt2box: (T1 box & T2 box),\n"
    "    t1valandt2val: (T1 val & T2 val))";

  TEST_COMPILE(src);

  // Classes
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1ref"), type_of("c1ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1ref"), type_of("c1val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1ref"), type_of("c1box"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1val"), type_of("c1ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1val"), type_of("c1val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1val"), type_of("c1box"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1box"), type_of("c1ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1box"), type_of("c1val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1box"), type_of("c1box"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1box"), type_of("c2ref"), NULL, &opt));

  // Tuples
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1refc2ref"), type_of("c1refc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1refc2ref"), type_of("c1valc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1refc2ref"), type_of("c1refc2val"), NULL, &opt));

  // Unions
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1reforc2ref"), type_of("c1reforc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1reforc2ref"), type_of("c1valorc2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1reforc2ref"), type_of("c1reforc2val"), NULL, &opt));

  // Intersect vs union. Every value of T1 ref & T2 ref matches both T1 ref and
  // T2 ref, so either of those members covers a val member.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1refort2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1valort2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1refort2val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1valort2val"), NULL, &opt));

  // Intersects
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1refandt2ref"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1valandt2val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t1refandt2ref"), type_of("t1boxandt2box"), NULL, &opt));

  // Ephemerality
  ast_t* c1iso_bang = alias(type_of("c1iso"), &opt);
  ast_t* c1iso_eph = consume_type(type_of("c1iso"), TK_NONE, false, NULL, &opt);
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1iso"), type_of("c1iso"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(c1iso_bang, type_of("c1iso"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("c1iso"), c1iso_eph, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(c1iso_eph, c1iso_eph, NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParams)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3[A: T3[A]]\n"
    "  fun h()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2\n"

    "interface Test\n"
    "  fun z[A1: C2 ref, A2: T1 ref, A3: T2 ref, A4: T2 box,\n"
    "    A5: (T1 ref | T2 ref), A6: (T3[A6] ref & (C1 ref | C2 ref))]\n"
    "    (c1: C1, c2: C2, t1: T1, t2: T2,\n"
    "    ac2: A1, at1: A2, at2: A3, at2box: A4, aunion: A5, aisect: A6)";

  TEST_COMPILE(src);

  // Ref constraints
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("ac2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_REJECT, is_matchtype(type_of("at2"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("at1"), type_of("c1"), NULL, &opt));
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("at2"), type_of("t1"), NULL, &opt));

  // Box constraint
  ASSERT_EQ(
    MATCHTYPE_DENY_CAP, is_matchtype(type_of("at2box"), type_of("t1"), NULL, &opt));

  // Union constraint
  ASSERT_EQ(
    MATCHTYPE_ACCEPT, is_matchtype(type_of("aunion"), type_of("c1"), NULL, &opt));;

  // Intersection of generic trait and union constraint
  ASSERT_EQ(
    MATCHTYPE_ACCEPT,
    is_matchtype(type_of("aisect"), type_of("aisect"), NULL, &opt));}


TEST_F(MatchTypeTest, GenericCap)
{
  const char* src =
    "interface tag I\n"

    "interface Test\n"
    "  fun z[Read: I #read, Send: I #send, Share: I #share, Alias: I #alias,\n"
    "        AnyT: I #any]\n"
    "    (read: Read, send: Send, share: Share, alias: Alias, any: AnyT,\n"
    "     iso': I iso, trn': I trn, ref': I ref, val': I val, box': I box,\n"
    "     tag': I tag)";

  TEST_COMPILE(src);

  // Use ephemeral types for gencaps with unique caps in order to get unaliased
  // match operand types.
  ast_t* send_base = type_of("send");
  ast_t* any_base = type_of("any");

  ast_t* read = type_of("read");
  ast_t* send = consume_type(send_base, TK_NONE, true, NULL, &opt);
  ast_t* share = type_of("share");
  ast_t* alias = type_of("alias");
  ast_t* any = consume_type(any_base, TK_NONE, true, NULL, &opt);

  ast_t* iso = type_of("iso'");
  ast_t* trn = type_of("trn'");
  ast_t* ref = type_of("ref'");
  ast_t* val = type_of("val'");
  ast_t* box = type_of("box'");
  ast_t* tag = type_of("tag'");

  // #read {ref, val, box}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(read, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(read, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(read, tag, NULL, &opt));

  // #send {iso, val, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(send, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(send, tag, NULL, &opt));

  // #share {val, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(share, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(share, tag, NULL, &opt));

  // #alias {ref, val, box, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(alias, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(alias, tag, NULL, &opt));

  // #any {iso, trn, ref, val, box, tag}
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, iso, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, trn, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, ref, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, val, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP, is_matchtype(any, box, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_matchtype(any, tag, NULL, &opt));

  if(send != send_base)
    ast_free_unattached(send);

  if(any != any_base)
    ast_free_unattached(any);
}


// Regression tests for ponylang/ponyc#723: a type parameter appearing inside
// a type argument was being rejected with "this pattern can never match"
// even though the parameter could reify to make the pair equal at runtime.
TEST_F(MatchTypeTest, TypeParamInTypeArgSameDef)
{
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val C2[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (c1_a: C1[A], c1_wrap_b: C1[Wrap[B] val], c1_u8: C1[U8],\n"
    "     c1_wrap_u8: C1[Wrap[U8] val], c1_wrap_a: C1[Wrap[A] val],\n"
    "     c1_wrap_wrap_b: C1[Wrap[Wrap[B] val] val],\n"
    "     c2_a: C2[A])";

  TEST_COMPILE(src);

  // C1[A] operand, C1[Wrap[B]] pattern — the #723 shape: A could reify to
  // Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_b"), NULL, &opt));

  // Symmetric direction.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_b"), type_of("c1_a"), NULL, &opt));

  // One-level nested with a concrete inner: C1[Wrap[A]] operand vs
  // C1[Wrap[U8]] pattern. A could reify to U8, making the pair equal.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_a"), type_of("c1_wrap_u8"), NULL, &opt));

  // Recursive nesting: C1[Wrap[A]] operand vs C1[Wrap[Wrap[B]]] pattern.
  // A could reify to Wrap[B], making Wrap[A] equal to Wrap[Wrap[B]].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_wrap_a"), type_of("c1_wrap_wrap_b"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_u8"), type_of("c1_u8"), NULL, &opt));

  // Fully concrete mismatch stays a compile-time reject — keeps the
  // "this pattern can never match" diagnostic for statically impossible
  // matches.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_u8"), type_of("c1_wrap_u8"), NULL, &opt));

  // A concrete type against a type-parameter-bearing pattern where the
  // concrete side has nothing to substitute: U8 cannot become Wrap[B]
  // under any reification of B.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_u8"), type_of("c1_wrap_b"), NULL, &opt));

  // Different definitions never match, regardless of type-parameter presence.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c2_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTypeAlias)
{
  // A type alias reference in a type-argument position must be unfolded
  // before the pair comparison.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "type WrapAlias[X: Any #share] is Wrap[X] val\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (c1_a: C1[A], c1_wrap_alias_b: C1[WrapAlias[B]])";

  TEST_COMPILE(src);

  // C1[A] operand vs C1[WrapAlias[B]] pattern. WrapAlias[B] unfolds to
  // Wrap[B] val — the same shape as TypeParamInTypeArgSameDef's accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_alias_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnconstrained)
{
  // Bare type parameters produce a NULL upper bound (typeparam_upper).
  // The "unconstrained typeparam unifies with anything" branch must accept
  // any reification-compatible partner.
  const char* src =
    "class val Cell[A]\n"

    "interface Test\n"
    "  fun z[A, B](cell_a: Cell[A], cell_b: Cell[B],\n"
    "              cell_u8: Cell[U8])";

  TEST_COMPILE(src);

  // Two unconstrained typeparams — any reification is possible.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_a"), type_of("cell_b"), NULL, &opt));

  // Unconstrained typeparam vs concrete — the concrete is a valid
  // reification.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_a"), type_of("cell_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgMultiArg)
{
  // A multi-argument generic exercises the pairwise iteration in
  // match_typeargs_pairwise. A wrong implementation that stopped at the
  // first accepting pair, or got deny/reject precedence wrong, would pass
  // the earlier single-argument tests.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "struct SPair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, U: U8, I: I32]\n"
    "    (p_a_u: Pair[A, U], p_u_i: Pair[U, I],\n"
    "     p_a_u8: Pair[A, U8], p_u_u8: Pair[U, U8],\n"
    "     sp_u8_a: SPair[U8, A], sp_u8_u8: SPair[U8, U8],\n"
    "     sp_u8_i32: SPair[U8, I32])";

  TEST_COMPILE(src);

  // First pair could unify (A could reify to U), second pair could not
  // (U ~ U8, I ~ I32 — disjoint constraints). Whole list rejects.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_u"), type_of("p_u_i"), NULL, &opt));

  // Both pairs unify (A could reify to U, U8 concrete matches U8).
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_u8"), type_of("p_u_u8"), NULL, &opt));

  // Struct pairwise: first pair is eqtype-concrete (U8 vs U8), second
  // contains a typeparam — deny_nodesc must propagate for the whole list.
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("sp_u8_u8"), type_of("sp_u8_a"), NULL, &opt));

  // Struct pairwise, both concrete: first eqtype, second concrete-unequal
  // — reject (delegated to the entity path via the concrete fallthrough).
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("sp_u8_u8"), type_of("sp_u8_i32"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTypeParamPair)
{
  // Two distinct type parameters, one on each side of the type-argument
  // pair. When both constraints admit a common concrete type, the pair
  // could unify at runtime — accept. When constraints are disjoint,
  // unification is impossible — reject.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share,\n"
    "        U: U8, I: I32]\n"
    "    (c1_a: C1[A], c1_b: C1[B],\n"
    "     c1_u: C1[U], c1_i: C1[I])";

  TEST_COMPILE(src);

  // C1[A] vs C1[B]: constraints are the same (Any #share), so a common
  // reification exists — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));

  // C1[U] vs C1[I]: U is constrained to U8, I to I32; no type is both —
  // reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_u"), type_of("c1_i"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintIncompatible)
{
  // Constraint-incompatible reification: the type parameter's constraint
  // does not admit the concrete pattern, so no reification could make the
  // pair equal — reject in either direction.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32 val]\n"
    "    (c1_a: C1[A], c1_string: C1[String val])";

  TEST_COMPILE(src);

  // A is constrained to I32; matching C1[A] against C1[String val] cannot
  // succeed under any reification — String is not a subtype of I32.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_string"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_string"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgOccurs)
{
  // Occurs check: when the same type parameter appears on one side of a
  // type-argument pair and inside the other, no reification satisfies
  // A = f(A) without an infinite type, so the pair cannot unify.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val WrapTrait[A: Any #share]\n"

    "type WrapAlias[X: Any #share] is Wrap[X] val\n"

    "primitive P\n"
    "trait val P1\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share, X: (P1 & A)]\n"
    "    (c1_a: C1[A], c1_wrap_a: C1[Wrap[A] val],\n"
    "     c1_wrap_wrap_a: C1[Wrap[Wrap[A] val] val],\n"
    "     c1_wrap_alias_a: C1[WrapAlias[A]],\n"
    "     c1_wrap_wrap_alias_a: C1[Wrap[WrapAlias[A]] val],\n"
    "     c1_union_wrap_a: C1[(P | Wrap[A] val)],\n"
    "     c1_tuple_wrap_a: C1[(P, Wrap[A] val)],\n"
    "     c1_isect_wrap_a: C1[(P1 & WrapTrait[A] val)],\n"
    "     c1_union_direct_a: C1[(A | U8)],\n"
    "     c1_isect_direct_a: C1[X],\n"
    "     c1_wrap_b: C1[Wrap[B] val])";

  TEST_COMPILE(src);

  // Direct occurs: A on one side, Wrap[A] on the other.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_a"), NULL, &opt));

  // Reversed direction.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_wrap_a"), type_of("c1_a"), NULL, &opt));

  // Nested wrapping: A appears two levels deep.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_wrap_a"), NULL, &opt));

  // Alias on the pattern side: WrapAlias[A] unfolds to Wrap[A] val.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_alias_a"), NULL, &opt));

  // Alias nested under a wrapper: Wrap[WrapAlias[A]] — the alias is inside
  // the wrapper, so the pattern-side alias is not unfolded before the
  // occurs walk starts.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_wrap_alias_a"), NULL, &opt));

  // Union arm carrying occurs through a wrapper: A appears inside Wrap in
  // one arm.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_union_wrap_a"), NULL, &opt));

  // Tuple element carrying occurs through a wrapper.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_tuple_wrap_a"), NULL, &opt));

  // Intersection arm carrying occurs through a wrapper.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_isect_wrap_a"), NULL, &opt));

  // A appears directly as a union arm — not under any generative wrapper.
  // A can reify to (U8 | I32); the pattern reifies to ((U8 | I32) | U8),
  // which equals (U8 | I32) = A. Must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_union_direct_a"), NULL, &opt));

  // A appears directly as an intersection arm of a type parameter's
  // constraint — not under a generative wrapper. Must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_isect_direct_a"), NULL, &opt));

  // Regression: distinct type parameters, one wrapped in the other. Occurs
  // keys on parameter identity, not "any typeparam present" — this pair
  // must still accept because A can reify to Wrap[B].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructDenies)
{
  // Structs have no runtime type descriptor, so type arguments cannot be
  // checked at runtime. A same-def struct pattern whose type arguments
  // include a type parameter must not accept — the runtime would treat the
  // match as unconditional. Deny with the "lacks a type descriptor"
  // diagnostic rather than the "can never match" reject.
  const char* src =
    "struct SGen[A: Any #share]\n"
    "  let value: A\n"
    "  new create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share, I: I32 val]\n"
    "    (s_a: SGen[A], s_b: SGen[B], s_u8: SGen[U8], s_i32: SGen[I32],\n"
    "     s_i: SGen[I], s_string: SGen[String val])";

  TEST_COMPILE(src);

  // Same-def struct, both type parameters — deny_nodesc.
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("s_a"), type_of("s_b"), NULL, &opt));

  // Same-def struct, one type parameter one concrete — deny_nodesc.
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("s_a"), type_of("s_u8"), NULL, &opt));

  // Same-def struct, both concrete equal — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s_u8"), type_of("s_u8"), NULL, &opt));

  // Same-def struct, both concrete unequal — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s_u8"), type_of("s_i32"), NULL, &opt));

  // Same-def struct, constraint-incompatible type parameter vs concrete —
  // pin the current behavior: still deny_nodesc, not reject. The
  // struct_pattern gate denies any type-parameter-bearing pair regardless
  // of whether the constraint could admit the pattern.
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("s_i"), type_of("s_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvides)
{
  // Class nominally provides a trait; pattern is the same trait with a
  // type parameter in its type argument. The type parameter on the
  // operand side could reify to make the pair equal at runtime — accept.
  // See #5859.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "trait val U[A: Any #share]\n"
    "  fun other(): A\n"

    "class val Cons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], t_wrap_b: T[Wrap[B] val] val,\n"
    "     t_u8: T[U8] val, cons_u8: Cons[U8],\n"
    "     u_wrap_b: U[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons[A] operand, T[Wrap[B]] pattern — Cons provides T[A]; A could
  // reify to Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_b"), NULL, &opt));

  // Cons[U8] operand, T[U8] pattern — the strict subtype check already
  // accepts this. Pin that it still accepts after the fallback runs.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_u8"), type_of("t_u8"), NULL, &opt));

  // Cons[U8] operand, T[Wrap[B]] pattern — Cons provides T[U8]; U8 is
  // concrete and cannot equal Wrap[B] under any reification of B. Reject.
  // The strict subtype check already rejects this; the assertion pins
  // that the fallback doesn't over-accept.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_u8"), type_of("t_wrap_b"), NULL, &opt));

  // Cons[A] operand, U[Wrap[B]] pattern — Cons doesn't provide U at all.
  // No reification can add a provides declaration; reject. The strict
  // subtype check already rejects this; the assertion pins that the
  // fallback doesn't over-accept (it's the issue's literal repro for
  // the trait side).
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("u_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitOccurs)
{
  // Occurs check on the trait-provides path: when the operand's provided
  // trait's type argument shares a type parameter with the pattern's type
  // argument such that the pattern's argument wraps that parameter, no
  // reification satisfies the equality.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A], t_wrap_a: T[Wrap[A] val] val,\n"
    "     t_wrap_wrap_a: T[Wrap[Wrap[A] val] val] val)";

  TEST_COMPILE(src);

  // Cons[A] provides T[A]; matched against T[Wrap[A]], the pair is
  // A vs Wrap[A] — A appears inside Wrap[A], reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_a"), NULL, &opt));

  // Nested wrapping on the trait path.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgInterfaceProvides)
{
  // Class nominally provides an interface; pattern is the same interface
  // with a type parameter in its type argument. See #5859.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface val I[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: Any #share] is I[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val,\n"
    "     cons_u8: Cons[U8], i_wrap_u8: I[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Cons[A] operand, I[Wrap[B]] pattern — Cons provides I[A]; A could
  // reify to Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));

  // Cons[U8] operand, I[Wrap[U8]] pattern — Cons provides I[U8]; U8 is
  // concrete and cannot equal Wrap[U8]. Reject. The strict subtype
  // check already rejects this; the assertion pins that the fallback
  // doesn't over-accept.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_u8"), type_of("i_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgInterfaceOccurs)
{
  // Occurs check on the interface-provides path.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface val I[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: Any #share] is I[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_a: I[Wrap[A] val] val,\n"
    "     i_wrap_wrap_a: I[Wrap[Wrap[A] val] val] val)";

  TEST_COMPILE(src);

  // Cons[A] provides I[A]; matched against I[Wrap[A]], the pair is
  // A vs Wrap[A] — A appears inside Wrap[A], reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_a"), NULL, &opt));

  // Nested wrapping on the interface path.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitTransitiveProvides)
{
  // The provides walk is transitive: Cons is Mid, Mid is Top, pattern is
  // Top with a type parameter in its type argument. The reified Mid[A]
  // yields Top[A] via Mid's own provides declaration; A could reify to
  // Wrap[B].
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val Top[A: Any #share]\n"
    "  fun top_value(): A\n"

    "trait val Mid[A: Any #share] is Top[A]\n"

    "class val Cons[A: Any #share] is Mid[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun top_value(): A => _v\n"

    "class val Other[A: Any #share] is Mid[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun top_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], top_wrap_b: Top[Wrap[B] val] val,\n"
    "     other_u8: Other[U8], top_wrap_u8: Top[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("top_wrap_b"), NULL, &opt));

  // Transitive walk with a concrete-only operand: Other[U8] provides
  // Mid[U8] provides Top[U8]; U8 can't equal Wrap[U8] at any layer.
  // The strict subtype check already rejects this; the assertion pins
  // that the fallback doesn't over-accept along the transitive walk.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("other_u8"), type_of("top_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgActorAndPrimitiveOperand)
{
  // The fallback applies to every entity operand kind is_nominal_match_trait
  // routes to is_entity_match_trait. Pin actor and primitive operands
  // separately from the class cases above.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait tag T[A: Any #share]\n"
    "  be do_thing()\n"

    "trait val P[A: Any #share]\n"
    "  fun label(): U64\n"

    "actor ActorCons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new create(v: A) => _v = v\n"
    "  be do_thing() => None\n"

    "primitive PrimCons[A: Any #share] is P[A]\n"
    "  fun label(): U64 => 0\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (actor_cons_a: ActorCons[A],\n"
    "     t_wrap_b: T[Wrap[B] val] tag,\n"
    "     prim_cons_a: PrimCons[A],\n"
    "     p_wrap_b: P[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // ActorCons[A] operand, T[Wrap[B]] pattern — A could reify to Wrap[B].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("actor_cons_a"), type_of("t_wrap_b"), NULL, &opt));

  // PrimCons[A] operand, P[Wrap[B]] pattern — same shape via primitive.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("prim_cons_a"), type_of("p_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitPatternCapDenies)
{
  // The fallback is cap-agnostic; the outer cap check in
  // is_entity_match_trait must still deny when the operand refcap can't
  // become the pattern refcap.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class ref Cons[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new ref create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A] ref, t_wrap_b: T[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons[A] ref cannot become T[Wrap[B]] val: the fallback finds the
  // same-def provides match, but the outer cap check must deny.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("cons_a"), type_of("t_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvidesTypeAlias)
{
  // A class provides via a type alias. The alias should resolve so the
  // walk finds the trait via the reified provides list.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val Base[A: Any #share]\n"
    "  fun get_value(): A\n"

    "type BaseAlias[X: Any #share] is Base[X] val\n"

    "class val Cons[A: Any #share] is BaseAlias[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], base_wrap_b: Base[Wrap[B] val] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("base_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvidesSiblings)
{
  // A class provides more than one trait via an intersection. The pass/
  // flatten step expands the intersection into sibling children in the
  // provides list; pin that the walk finds the matching sibling in
  // either position.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val Left[A: Any #share]\n"
    "  fun left_value(): A\n"

    "trait val Right[A: Any #share]\n"
    "  fun right_value(): A\n"

    "class val Cons[A: Any #share] is (Left[A] & Right[A])\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun left_value(): A => _v\n"
    "  fun right_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     left_wrap_b: Left[Wrap[B] val] val,\n"
    "     right_wrap_b: Right[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Walk finds the first sibling.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("left_wrap_b"), NULL, &opt));

  // Walk continues past the first sibling to find the second.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("right_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTraitProvidesConstraintIncompatible)
{
  // The operand's type parameter's constraint doesn't admit the pattern's
  // concrete type argument — no reification could make the pair equal.
  const char* src =
    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "class val Cons[A: I32 val] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: I32 val]\n"
    "    (cons_a: Cons[A], t_string: T[String val] val)";

  TEST_COMPILE(src);

  // A is constrained to I32; the pattern's type argument is String.
  // No reification of A makes T[A] equal T[String].
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("t_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructOperandTraitRejects)
{
  // A struct has no runtime type descriptor, so matching a struct
  // operand against a trait or interface pattern has no runtime
  // discriminator; is_struct_sub_trait denies unconditionally. The
  // provides-walk fallback must not bypass that denial — accepting here
  // would compile a match with no runtime check.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "trait val T[A: Any #share]\n"
    "  fun get_value(): A\n"

    "struct val S[A: Any #share] is T[A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get_value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (s_a: S[A], t_wrap_b: T[Wrap[B] val] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("s_a"), type_of("t_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintOverlap)
{
  // Two type parameters whose constraints only overlap through a common
  // subtype. Both admit P2, so a reification A = B = P2 makes the pair
  // equal — accept.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: (P1 | P2), B: (P2 | P3), D: (P3 | P4)]\n"
    "    (c1_a: C1[A], c1_b: C1[B], c1_d: C1[D])";

  TEST_COMPILE(src);

  // Constraints share P2 — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));

  // Symmetric direction.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_b"), type_of("c1_a"), NULL, &opt));

  // (P1 | P2) and (P3 | P4) — no common member. Reject; compile check
  // preserved.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_d"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintOverlapTrait)
{
  // Two type parameters constrained to disjoint traits: neither
  // constraint is a subtype of the other, and precise inhabitation of
  // the two-trait intersection would require walking every class in the
  // program. The check accepts unconditionally when either side is a
  // trait or interface — a common implementer, if one exists (like the
  // class `Both` here), makes runtime match legitimate; when none
  // exists, the runtime descriptor check discriminates.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val Both is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Named val, B: Aged val]\n"
    "    (c1_a: C1[A], c1_b: C1[B])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintOverlapTraitNoImplementer)
{
  // Same trait-vs-trait shape as TypeParamInTypeArgConstraintOverlapTrait
  // but with no common implementer in the program. The check still
  // accepts — the constraint-overlap helper doesn't attempt trait
  // inhabitation, so the presence or absence of a common implementer
  // isn't consulted. Runtime descriptor identity discriminates, so an
  // accepted match with no legitimate reification simply never fires.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Named val, B: Aged val]\n"
    "    (c1_a: C1[A], c1_b: C1[B])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConstraintDisjointConcrete)
{
  // Two type parameters constrained to different concrete entities cannot
  // share any inhabitant — Pony has no user-facing subclassing. Covers
  // class, primitive, and actor kinds pairwise. Struct constraints can't
  // satisfy `Any` (structs aren't subtypes of interfaces), so a struct
  // never reaches the constraint-overlap helper.
  const char* src =
    "primitive P1\n"
    "actor A1\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[Ac: String val, Bp: U8, Cp: P1, Ea: A1 tag]\n"
    "    (c1_class_str: C1[Ac], c1_prim_u8: C1[Bp],\n"
    "     c1_prim_p1: C1[Cp], c1_actor: C1[Ea])";

  TEST_COMPILE(src);

  // class vs primitive
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_class_str"), type_of("c1_prim_u8"), NULL, &opt));

  // primitive vs primitive (different defs)
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_prim_u8"), type_of("c1_prim_p1"), NULL, &opt));

  // class vs actor
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_class_str"), type_of("c1_actor"), NULL, &opt));

  // primitive vs actor
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_prim_p1"), type_of("c1_actor"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArm)
{
  // Type argument is a union containing a type parameter. Distributing
  // over arms: A can reify to U8, making the two type arguments equal
  // as sets — accept.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_a: C1[(P | A)], c1_p_u8: C1[(P | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_a"), type_of("c1_p_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_p_u8"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmDisjoint)
{
  // Union arms on both sides but no arm on the operand side can line up
  // with a pattern arm. No reification of A makes the pair equal —
  // reject.
  const char* src =
    "primitive Foo\n"
    "primitive Bar\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: U16]\n"
    "    (c1_left: C1[(Foo | A)], c1_right: C1[(Bar | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_left"), type_of("c1_right"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmConcreteMismatch)
{
  // Two unions of concrete primitives that are not eqtype: rejected
  // because both sides are typeparam-free, so no reification could
  // relate them. Companion to TypeParamInTypeArgUnionArmMismatchTyped,
  // which exercises the same rejection through the compound branch
  // when a typeparam is present.
  const char* src =
    "primitive P\n"
    "primitive Q\n"
    "primitive R\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z (c1_pq: C1[(P | Q)], c1_pqr: C1[(P | Q | R)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pq"), type_of("c1_pqr"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pqr"), type_of("c1_pq"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmMismatchTyped)
{
  // Union-vs-union in the compound branch: pattern has an arm no operand
  // arm can supply even under any reification of the operand's
  // typeparams. Neither `Ai` (constrained to (I32 | I8)) nor `Au`
  // (constrained to (U32 | U8)) can reify to `String`, so the pattern
  // arm String has no operand match.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[Ai: (I32 | I8), Au: (U32 | U8)]\n"
    "    (c1_ai_au: C1[(Ai | Au)],\n"
    "     c1_ai_au_string: C1[(Ai | Au | String val)])";

  TEST_COMPILE(src);

  // Pattern arm String has no operand-side match; neither Ai nor Au can
  // reify to String. Reject via compound branch.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_ai_au"), type_of("c1_ai_au_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmSameTypeParam)
{
  // `(P | A)` vs `(Q | A)` with the same unconstrained `A` on both
  // sides — accepted by the compound branch's mutual arm-covering rule
  // (P<->A, A<->Q both unify). A CAN reify to a union such as (P | Q),
  // making `(P | (P|Q))` and `(Q | (P|Q))` both equal to `(P | Q)`, so
  // the accept is legitimate for that reification. The check does not
  // require every arm-vs-arm choice to share a consistent reification,
  // same as the same-def nominal recursion accepts `Pair[A, A]` vs
  // `Pair[U8, U16]` without cross-position consistency.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_pa: C1[(P | A)], c1_qa: C1[(Q | A)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_pa"), type_of("c1_qa"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_qa"), type_of("c1_pa"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmOccurs)
{
  // Occurs check propagates through union arms: A vs `(P | Wrap[A])` —
  // A appears wrapped in the union arm, so no reification satisfies
  // A = (P | Wrap[A]) without an infinite type. Reject.
  const char* src =
    "primitive P\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_a: C1[A], c1_union_wrap_a: C1[(P | Wrap[A] val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_union_wrap_a"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_union_wrap_a"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTypeParamVsCompoundConstraintReject)
{
  // Bare typeparam on one side, union on the other. A's constraint (I32)
  // doesn't admit the union, so no reification of A makes the pair
  // equal — reject.
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32]\n"
    "    (c1_a: C1[A], c1_string_u8: C1[(String val | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_string_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_string_u8"), type_of("c1_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionVsNominal)
{
  // Union on one side, non-compound on the other. Every arm of the
  // union must be able to unify with the nominal — for the union to
  // equal the nominal at runtime, every arm must reify to that nominal.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, Aq: (P | Q)]\n"
    "    (c1_p_a: C1[(P | A)], c1_p: C1[P],\n"
    "     c1_q_aq: C1[(Q | Aq)], c1_q: C1[Q])";

  TEST_COMPILE(src);

  // (P | A) vs P: P arm is P, A arm can reify to P. Reification A = P
  // collapses (P | P) to P. Accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_p_a"), type_of("c1_p"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_p"), type_of("c1_p_a"), NULL, &opt));

  // (Q | Aq) vs Q: Q arm is Q, Aq arm — its constraint is (P | Q), so it
  // can reify to Q. Accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_q_aq"), type_of("c1_q"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_q"), type_of("c1_q_aq"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionVsNominalDisjoint)
{
  // Compound-vs-non-compound branch reject: even under any reification
  // of the operand's typeparam, one arm can never equal the pattern
  // nominal, so the union can never collapse to the pattern's shape.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share] (c1_qa: C1[(Q | A)], c1_p: C1[P])";

  TEST_COMPILE(src);

  // (Q | A) vs P: Q arm can never equal P. Reject even though A could
  // reify to P.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_qa"), type_of("c1_p"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmStructDenies)
{
  // Struct pattern with a typeparam inside a union arm must still
  // deny_nodesc — a struct has no runtime descriptor, so a type
  // argument containing a typeparam cannot be discriminated at
  // runtime regardless of how the compound arms line up.
  const char* src =
    "primitive P\n"

    "struct val SGen[A: Any #share]\n"
    "  let value: A\n"
    "  new create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (s_p_a: SGen[(P | A)], s_p_u8: SGen[(P | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("s_p_a"), type_of("s_p_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgMixedCompoundArms)
{
  // Mixed-kind compound arms: one type argument is a union, the other is
  // an intersection. Accepts iff any arm-vs-arm pair could unify — a
  // common subtype supplies a valid reification. See compound_types_
  // could_unify's mixed-kinds rule.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val Both is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_union: C1[(Both val | A)],\n"
    "     c1_isect: C1[(Named val & Aged val)])";

  TEST_COMPILE(src);

  // Union arm Both val is a subtype of the intersection (Named & Aged),
  // so a reification A = Both val makes the compound arms line up.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_union"), type_of("c1_isect"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_isect"), type_of("c1_union"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgMixedCompoundArmsReject)
{
  // Mixed-kind compound arms with no arm-vs-arm pair that could unify.
  // The typeparam `A` is constrained to I32, so it can't reify to
  // anything inhabiting `(Named & Aged)`, and neither primitive
  // provides those traits — no arm-vs-arm pair accepts.
  const char* src =
    "primitive P\n"
    "primitive Q\n"

    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32]\n"
    "    (c1_union: C1[(P | Q | A)],\n"
    "     c1_isect: C1[(Named val & Aged val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_union"), type_of("c1_isect"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_isect"), type_of("c1_union"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIsectVsIsect)
{
  // Same-kind intersection distribution. Every arm on each side must
  // have a matching arm on the other. `(Named & Aged & Both[A])` vs
  // `(Named & Aged & Both[U8])`: Both is a subtype of Named and of Aged, and
  // A can reify to U8. B can't, because its constraint is Named.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "trait val Both[T: Any #share] is (Named & Aged)\n"
    "  fun both(): T\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Named val]\n"
    "    (c1_left: C1[(Named val & Aged val & Both[A] val)],\n"
    "     c1_right: C1[(Named val & Aged val & Both[U8] val)],\n"
    "     c1_named: C1[(Named val & Aged val & Both[B] val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_left"), type_of("c1_right"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_right"), type_of("c1_left"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_named"), type_of("c1_right"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIsectVsNominal)
{
  // Intersection on one side, nominal on the other. Every arm of the
  // intersection must be able to unify with the nominal — an
  // over-approximation of "the meet of the arms must equal the
  // nominal." Here `(Named & Aged)`: Both[T] val is a subtype of both.
  // X, constrained to `(Named & A)` where `A: Aged val`, can reify to
  // Both[T] val too.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "class val Both[T: Any #share] is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Aged val, X: (Named val & A), T: Any #share]\n"
    "    (c1_isect: C1[(Named val & Aged val)], c1_x: C1[X],\n"
    "     c1_both: C1[Both[T] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_isect"), type_of("c1_both"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_both"), type_of("c1_isect"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_x"), type_of("c1_both"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_both"), type_of("c1_x"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIsectVsNominalReject)
{
  // Intersection-vs-non-compound reject: the nominal isn't a subtype of
  // every arm of the intersection. Both[A] val isn't a Tagged, so it isn't
  // in `(Named & Tagged)`, whatever A is.
  const char* src =
    "trait val Named\n"
    "  fun name(): String\n"
    "trait val Aged\n"
    "  fun age(): U32\n"

    "trait val Tagged\n"
    "  fun tagged(): U32\n"

    "class val Both[T: Any #share] is (Named & Aged)\n"
    "  fun name(): String => \"x\"\n"
    "  fun age(): U32 => 0\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_isect: C1[(Named val & Tagged val)],\n"
    "     c1_both: C1[Both[A] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_isect"), type_of("c1_both"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgUnionArmMissingArmReject)
{
  // The same-kind branch's second loop covers a specific case: the
  // operand side has an arm no pattern arm can supply, so even after
  // the first loop passes (every operand arm found a match), the
  // reverse check fails. Here operand arm `String val` has no pattern
  // arm to line up with (pattern's `A: I32` can't reify to String, and
  // U8 is not String).
  const char* src =
    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[Astr: String val, Ai: I32]\n"
    "    (c1_left: C1[(Astr | U8)],\n"
    "     c1_right: C1[(Ai | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_left"), type_of("c1_right"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTuple)
{
  // Tuple type argument containing a type parameter: same-arity
  // element-pair recursion. Reifying A to U8 makes the two tuple
  // arguments equal, so the two Cell descriptors coincide at runtime —
  // accept.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_pa: C1[(P, A)], c1_pu8: C1[(P, U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_pa"), type_of("c1_pu8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("c1_pu8"), type_of("c1_pa"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleDisjointElement)
{
  // Tuple element pair rejects: `A: I32` can't reify to `String`, so
  // the second element pair can never equal.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: I32]\n"
    "    (c1_pa: C1[(P, A)], c1_pstring: C1[(P, String val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pa"), type_of("c1_pstring"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleArityMismatch)
{
  // Tuples of different arities can never equal at runtime; the arity
  // is part of the tuple type's descriptor.
  const char* src =
    "primitive P\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_pair: C1[(P, A)], c1_triple: C1[(P, A, U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_pair"), type_of("c1_triple"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleOccurs)
{
  // Occurs check propagates through tuple elements: `A` vs `(P, Wrap[A])`
  // — A appears wrapped in the tuple element, so no reification
  // satisfies A = (P, Wrap[A]) without an infinite type.
  const char* src =
    "primitive P\n"

    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val C1[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (c1_a: C1[A], c1_tuple_wrap_a: C1[(P, Wrap[A] val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("c1_a"), type_of("c1_tuple_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionRepeatedParam)
{
  // The same type parameter appearing in more than one typearg position
  // must reify to the same type at every occurrence. `Pair[A, A]` vs
  // `Pair[String val, U8]` has no reification of A that is both String and
  // U8, so match_typeargs_pairwise must reject.
  //
  // The consistent-both-concrete case `Pair[A, A]` vs `Pair[String, String]`
  // must still accept — A = String satisfies both positions.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_string_u8: Pair[String val, U8],\n"
    "     p_string_string: Pair[String val, String val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_string_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_string_u8"), type_of("p_aa"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_string_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionDistinctParams)
{
  // Distinct type parameters bind independently. `Pair[A, B]` vs
  // `Pair[String val, U8]` must still accept: A can reify to String and B
  // to U8; the consistency check only fires for repeated occurrences of
  // the same def.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (p_ab: Pair[A, B],\n"
    "     p_string_u8: Pair[String val, U8])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_ab"), type_of("p_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionNested)
{
  // Substitution threads through nested nominal recursion:
  // `Cell[Pair[A, A]]` vs `Cell[Pair[String val, U8]]` recurses into the
  // outer Cell's typearg, which is itself Pair[..] vs Pair[..], and the
  // inner walk must reject the mismatched pair.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_pair_aa: Cell[Pair[A, A]],\n"
    "     cell_pair_string_u8: Cell[Pair[String val, U8]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_pair_aa"),
      type_of("cell_pair_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionMixedPosition)
{
  // Repeated typeparam on the operand paired against a mix of concrete and
  // typeparam on the pattern side. `Pair[A, A]` vs `Pair[String val, B]`:
  // position 0 binds A = String; position 1 pairs A against B (two-typeparam
  // branch, over-approximates without consulting subst). The pair still
  // accepts because a consistent reification exists — A = B = String —
  // even though the current algorithm doesn't check it.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_string_b: Pair[String val, B])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_string_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionAlias)
{
  // Type alias in a typearg position exercises typealias_unfold, which
  // returns a freshly allocated tree. The unfolded tree may contribute a
  // subtree to subst; subst_keep must hold it alive across positions or a
  // later position's lookup would dereference freed memory.
  //
  // `Pair[A, A]` vs `Pair[StringAlias, U8]` (with StringAlias = String val)
  // must reject: after unfolding StringAlias the pattern is effectively
  // Pair[String val, U8], and the reported shape's rejection applies.
  const char* src =
    "type StringAlias is String val\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_alias_u8: Pair[StringAlias, U8])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_alias_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionRepeatedCompoundArg)
{
  // Repeated typeparam paired against a repeated compound arg. `Pair[A, A]`
  // vs `Pair[(U8 | I32), (U8 | I32)]`: position 0 enters the one-typeparam
  // branch (typeparam checks come before the compound branch) and binds A
  // to the union; position 1 looks up A and recurses on the two identical
  // unions, which is_eqtype accepts. Whole pair accepts because
  // A = (U8 | I32) is a consistent reification.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_union_union: Pair[(U8 | I32), (U8 | I32)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_union_union"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionConstrainedTypeParam)
{
  // Constrained typeparam repeated across positions. A is constrained to
  // (U8 | String val); position 0 binds A = U8, position 1 recurses with
  // the bound U8 against String — is_eqtype false, nominal-nominal
  // different-def rejects. Whole pair rejects.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: (U8 | String val)]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_u8_string: Pair[U8, String val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_u8_string"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionTraitPath)
{
  // Same-shape consistency for the trait/interface path
  // (provides_could_match_pattern → match_typeargs_pairwise). Cons[A]
  // provides T[A, A]; the pattern T[String val, U8] can never be reached
  // from a Cons[A] operand because no reification of A is both String and
  // U8.
  const char* src =
    "trait val T[A: Any #share, B: Any #share]\n"
    "  fun first(): A\n"
    "  fun second(): B\n"

    "class val Cons[A: Any #share] is T[A, A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun first(): A => _v\n"
    "  fun second(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     t_string_u8: T[String val, U8] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("t_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionInterfacePath)
{
  // Interface-path parallel to the TraitPath test above. Cons[A] provides
  // an interface I that carries T[A, A]; the pattern I[String val, U8]
  // has no reification of A that is both String and U8.
  const char* src =
    "interface val I[A: Any #share, B: Any #share]\n"
    "  fun first(): A\n"
    "  fun second(): B\n"

    "class val Cons[A: Any #share] is I[A, A]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun first(): A => _v\n"
    "  fun second(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     i_string_u8: I[String val, U8] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("i_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionTupleElement)
{
  // Substitution threads through the tuple recursion path in
  // typeargs_could_unify. `Cell[(A, A)]` vs `Cell[(String val, U8)]`
  // reaches the tuple branch during the outer Cell's typearg walk, and the
  // tuple's second element rejects because A is already bound to String.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_tuple_aa: Cell[(A, A)],\n"
    "     cell_tuple_string_u8: Cell[(String val, U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_tuple_aa"),
      type_of("cell_tuple_string_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionMultipleRepeatedParams)
{
  // Multiple distinct repeated typeparams live in subst simultaneously.
  // Quad[A, A, B, B] vs Quad[String, U8, I32, I32]: A binds to String at
  // position 0 and mismatches U8 at position 1, so the whole list rejects.
  // A separate accept case swaps position 1 to String to prove B's binding
  // is looked up independently of A's.
  const char* src =
    "class val Quad[A: Any #share, B: Any #share,\n"
    "               C: Any #share, D: Any #share]\n"
    "  let a: A\n"
    "  let b: B\n"
    "  let c: C\n"
    "  let d: D\n"
    "  new val create(a': A, b': B, c': C, d': D) =>\n"
    "    a = a'; b = b'; c = c'; d = d'\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (q_aabb: Quad[A, A, B, B],\n"
    "     q_reject: Quad[String val, U8, I32, I32],\n"
    "     q_accept: Quad[String val, String val, I32, I32])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("q_aabb"), type_of("q_reject"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("q_aabb"), type_of("q_accept"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgConsistentSubstitutionWithOccurs)
{
  // Occurs and consistent-substitution interact when a typeparam appears
  // both bare in one position and inside a generative constructor in a
  // later position that also carries a concrete on the other side.
  //
  // Pair[A, Wrap[A]] vs Pair[String val, Wrap[String val]] accepts:
  // A = String satisfies both positions.
  //
  // Pair[A, Wrap[A]] vs Pair[String val, Wrap[U8]] rejects: A bound to
  // String at position 0, then position 1's nominal-nominal recursion into
  // Wrap's typearg finds A already bound to String, which does not unify
  // with U8.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let value: A\n"
    "  new val create(v: A) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_a_wrap_a: Pair[A, Wrap[A] val],\n"
    "     p_string_wrap_string: Pair[String val, Wrap[String val] val],\n"
    "     p_string_wrap_u8: Pair[String val, Wrap[U8] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_wrap_a"),
      type_of("p_string_wrap_string"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_wrap_a"),
      type_of("p_string_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArg)
{
  // Compound (union / intersection) typearg position honors outer subst.
  // `Pair[A, (A | U8)]` vs `Pair[String val, (I32 | U8)]` rejects: position
  // 0 binds A = String, position 1's arm-covering finds no b-arm that
  // matches a-arm A once A is bound (String ≠ I32, String ≠ U8).
  //
  // The intersection variant has A inside a trait's type argument.
  //
  // Legit-accept `(P | A)` vs `(Q | A)` must still accept — the per-arm
  // snapshot/restore in any_arm_could_unify keeps sibling arm attempts
  // independent so A can bind to P and Q in separate attempts without
  // conflict. That's covered by TypeParamInTypeArgUnionArmSameTypeParam.
  const char* src =
    "primitive P\n"

    "trait val Tr[T: Any #share]\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_a_union_a_u8: Pair[A, (A | U8)],\n"
    "     p_string_union_i32_u8: Pair[String val, (I32 | U8)],\n"
    "     p_string_union_string_u8: Pair[String val, (String val | U8)],\n"
    "     p_a_isect_a_any: Pair[A, (Tr[A] val & Any val)],\n"
    "     p_string_isect_i32_any: Pair[String val, (Tr[I32] val & Any val)],\n"
    "     p_string_isect_string_any:\n"
    "       Pair[String val, (Tr[String val] val & Any val)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_union_a_u8"),
      type_of("p_string_union_i32_u8"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_string_union_i32_u8"),
      type_of("p_a_union_a_u8"), NULL, &opt));

  // A = String val makes (A | U8) = (String val | U8). Both positions
  // reify consistently — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_union_a_u8"),
      type_of("p_string_union_string_u8"), NULL, &opt));

  // Intersection variant of the same shape.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_isect_a_any"),
      type_of("p_string_isect_i32_any"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_a_isect_a_any"),
      type_of("p_string_isect_string_any"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArgNested)
{
  // Nested inside another nominal — the outer Cell recursion still
  // threads subst into the inner Pair's typearg walk, so the same
  // rejection fires at any depth.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_pair_a_union_a_u8:\n"
    "       Cell[Pair[A, (A | U8)] val],\n"
    "     cell_pair_string_union_i32_u8:\n"
    "       Cell[Pair[String val, (I32 | U8)] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_pair_a_union_a_u8"),
      type_of("cell_pair_string_union_i32_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArgArmNominal)
{
  // Typeparam one nominal down inside a compound arm. Position 0 binds
  // A = String; position 1's arm-covering tries Cell[A] vs Cell[I32],
  // which recurses into the inner typearg and hits A already bound to
  // String — String ≠ I32 → reject.
  const char* src =
    "class val Cell[X: Any #share]\n"
    "  let value: X\n"
    "  new val create(v: X) => value = v\n"

    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (p_a_cell_a_u8:\n"
    "       Pair[A, (Cell[A] val | U8)],\n"
    "     p_string_cell_i32_u8:\n"
    "       Pair[String val, (Cell[I32] val | U8)])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_a_cell_a_u8"),
      type_of("p_string_cell_i32_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionCompoundArgTraitPath)
{
  // Trait/interface path exercises the same subst threading via
  // provides_could_match_pattern. Cons[A] provides T[A, (A | U8)]; the
  // pattern T[String val, (I32 | U8)] requires A both String and (I32|U8)
  // — impossible.
  const char* src =
    "trait val T[A: Any #share, B: Any #share]\n"
    "  fun first(): A\n"
    "  fun second(): B\n"

    "class val Cons[A: Any #share] is T[A, (A | U8)]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun first(): A => _v\n"
    "  fun second(): (A | U8) => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A],\n"
    "     t_string_union_i32_u8: T[String val, (I32 | U8)] val)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"),
      type_of("t_string_union_i32_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest,
  TypeParamInTypeArgConsistentSubstitutionTwoTypeParams)
{
  // Two-typeparam branch also consults subst. `Pair[A, A]` vs
  // `Pair[String val, B]` where B: I32: position 0 binds A = String,
  // position 1 pairs A (bound to String) against B (unbound); the
  // recursive check on String val vs B falls to the one-typeparam branch
  // and rejects because B's I32 constraint doesn't admit String.
  //
  // The legit-accept counterpart — `Pair[A, A]` vs `Pair[String, B]`
  // where B: Any share — must still accept, because after A binds to
  // String at position 0, position 1's B vs String recurse binds B =
  // String successfully.
  const char* src =
    "class val Pair[A: Any #share, B: Any #share]\n"
    "  let first: A\n"
    "  let second: B\n"
    "  new val create(a: A, b: B) => first = a; second = b\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: I32, C: Any #share]\n"
    "    (p_aa: Pair[A, A],\n"
    "     p_string_b: Pair[String val, B],\n"
    "     p_string_c: Pair[String val, C])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("p_aa"), type_of("p_string_b"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("p_aa"), type_of("p_string_c"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterface)
{
  // Class structurally satisfies an interface (no `is I` declaration);
  // pattern is that interface with a type parameter in its type argument.
  // The type parameter on the operand side could reify to make the
  // structural methods match at runtime — accept. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val,\n"
    "     cons_u8: Cons[U8], i_wrap_u8: I[Wrap[U8] val] val,\n"
    "     i_u8: I[U8] val)";

  TEST_COMPILE(src);

  // Cons[A] operand, I[Wrap[B]] pattern — Cons structurally satisfies
  // I[A]; A could reify to Wrap[B], so this must accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));

  // Cons[U8] operand, I[Wrap[U8]] pattern — Cons structurally satisfies
  // I[U8]; U8 is concrete and cannot equal Wrap[U8]. Reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_u8"), type_of("i_wrap_u8"), NULL, &opt));

  // Cons[A] operand, I[U8] pattern — strict subtype already accepts
  // (A's constraint is Any #share which is a supertype of U8). Pin that
  // the structural fallback doesn't break that.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceOccurs)
{
  // Occurs check on the structural-interface path: A vs Wrap[A] under a
  // generative wrapper cannot unify. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_a: I[Wrap[A] val] val)";

  TEST_COMPILE(src);

  // Cons[A] structurally satisfies I[A]; matched against I[Wrap[A]], the
  // reified method result pair is A vs Wrap[A] — A appears inside Wrap[A],
  // reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceNoMethod)
{
  // The operand class is missing a method the interface requires. No
  // reification can add a method; reject. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"
    "  fun other(): A\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons has `value()` but not `other()`. Reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceMultiMethod)
{
  // Interface with two methods exercises cross-method substitution
  // consistency: the subst state accumulated from the first method's
  // typeargs_could_unify call must remain consistent with the second
  // method's result type. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun value(): A\n"
    "  fun display(): String val\n"

    "class val Cons[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun value(): A => _v\n"
    "  fun display(): String val => \"x\"\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cons_a: Cons[A], i_wrap_b: I[Wrap[B] val] val)";

  TEST_COMPILE(src);

  // Cons has both value() and display(). Cons[A] structurally satisfies
  // I[A]; A could reify to Wrap[B] — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cons_a"), type_of("i_wrap_b"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceMethodTypeParam)
{
  // Interface method with its own type parameter exercises the
  // method-level reification branch in structural_could_match_pattern:
  // the sub method is re-reified with the super method's type params
  // before comparison. See #5863.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val I[A: Any #share]\n"
    "  fun get[X: Any #share](key: X): A\n"

    "class val Store[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun get[X: Any #share](key: X): A => _v\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (store_a: Store[A], i_wrap_b: I[Wrap[B] val] val,\n"
    "     store_u8: Store[U8], i_wrap_u8: I[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Store[A] structurally satisfies I[A]; A could reify to Wrap[B] —
  // accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("store_a"), type_of("i_wrap_b"), NULL, &opt));

  // Store[U8] structurally satisfies I[U8]; U8 is concrete and cannot
  // equal Wrap[U8] — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("store_u8"), type_of("i_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaParam)
{
  // Lambda parameters desugar into unique anonymous interfaces per source
  // position. structural_could_match_pattern compares method signatures
  // through typeargs_could_unify, which must recognise two structurally
  // identical lambda interfaces as potentially equal rather than comparing
  // by def pointer identity. See #5873.
  const char* src =
    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"
    "  fun value(): A => _value\n"

    "interface val Mapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B\n"

    "class val Box[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B => f(_v)\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (box_a: Box[A], mapper_wrap_b: Mapper[Wrap[B] val] val,\n"
    "     box_u8: Box[U8], mapper_wrap_u8: Mapper[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Box[A] structurally satisfies Mapper[A]; A could reify to Wrap[B] —
  // accept despite lambda parameter types having different def pointers.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("mapper_wrap_b"), NULL, &opt));

  // Box[U8] structurally satisfies Mapper[U8]; U8 is concrete and cannot
  // equal Wrap[U8] — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_u8"), type_of("mapper_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaNoMethodTypeParam)
{
  // Lambda interfaces without method-level type parameters exercise the path
  // where method-level reification is skipped in lambda_interfaces_could_unify.
  const char* src =
    "interface val Applier[A: Any #share]\n"
    "  fun apply_it(f: {(A): U8} val): U8\n"

    "class val Doer[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun apply_it(f: {(A): U8} val): U8 => f(_v)\n"

    "interface Test\n"
    "  fun z[X: Any #share]\n"
    "    (doer_x: Doer[X], applier_x: Applier[X] val)";

  TEST_COMPILE(src);

  // Doer[X] structurally satisfies Applier[X]; the lambda {(X): U8} has no
  // method-level type params — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("doer_x"), type_of("applier_x"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaThrowsMismatch)
{
  // A partial lambda ({(A): B ?} val) must not unify with a total lambda
  // ({(A): B} val) — throws annotations must match.
  const char* src =
    "interface val TotalMapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B\n"

    "class val PartialBox[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: {(A): B ?} val): B ? => f(_v)?\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (pbox_a: PartialBox[A],\n"
    "     total_a: TotalMapper[A] val)";

  TEST_COMPILE(src);

  // PartialBox has a partial lambda param; TotalMapper has a total lambda
  // param — throws mismatch, reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("pbox_a"), type_of("total_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceLambdaBareMismatch)
{
  // A bare lambda (@{(A): B} val) must not unify with a non-bare lambda
  // ({(A): B} val) — bareness must match.
  const char* src =
    "interface val NonBareMapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B\n"

    "class val BareBox[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: @{(A): B} val): B => f(_v)\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (bare_a: BareBox[A],\n"
    "     nonbare_a: NonBareMapper[A] val)";

  TEST_COMPILE(src);

  // BareBox has a bare lambda param; NonBareMapper has a non-bare lambda
  // param — bareness mismatch, reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_a"), type_of("nonbare_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgStructuralInterfaceUserDefinedVsLambda)
{
  // A user-defined single-method interface (MyFunc) and a lambda type
  // ({(A): B} val) are structurally equivalent but have different defs.
  // typeargs_could_unify must recognise them as potentially equal.
  const char* src =
    "interface val MyFunc[A: Any #share, B: Any #share]\n"
    "  fun apply(a: A): B\n"

    "class val Wrap[A: Any #share]\n"
    "  let _value: A\n"
    "  new val create(v: A) => _value = v\n"

    "interface val UserMapper[A: Any #share]\n"
    "  fun map_it[B: Any #share](f: MyFunc[A, B]): B\n"

    "class val Box[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun map_it[B: Any #share](f: {(A): B} val): B => f(_v)\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (box_a: Box[A], user_mapper_wrap_b: UserMapper[Wrap[B] val] val,\n"
    "     box_u8: Box[U8], user_mapper_wrap_u8: UserMapper[Wrap[U8] val] val)";

  TEST_COMPILE(src);

  // Box[A] vs UserMapper[Wrap[B] val]: Box's lambda param {(A): B} and
  // UserMapper's MyFunc[A, B] are structurally identical single-method
  // interfaces — accept.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_a"), type_of("user_mapper_wrap_b"), NULL, &opt));

  // Box[U8] vs UserMapper[Wrap[U8] val]: U8 cannot equal Wrap[U8] — reject.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_u8"), type_of("user_mapper_wrap_u8"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowThisViewpoint)
{
  // A viewpoint-adapted type argument (this->A vs this->B) where both
  // sides share the same viewpoint. The right-hand sides are type
  // parameters that could reify to the same type. See #5867.
  const char* src =
    "class val Cell[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cell_this_a: Cell[this->A], cell_this_b: Cell[this->B])";

  TEST_COMPILE(src);

  // Cell[this->A] vs Cell[this->B] — A and B could both reify to U8.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_this_b"), NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_b"), type_of("cell_this_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowSameRefcapViewpoint)
{
  // A type argument whose viewpoint is a refcap (such as ref->A vs ref->B).
  // Both sides share the viewpoint, and A and B could both reify to U8. tag
  // is left out because the compiler rejects a tag->A type argument (#1810).
  // See #7934.
  const char* src =
    "class val Cell[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share, U: U8 val, S: String val]\n"
    "    (ref_u: Cell[ref->U], ref_s: Cell[ref->S],\n"
    "     iso_a: Cell[iso->A], iso_b: Cell[iso->B],\n"
    "     trn_a: Cell[trn->A], trn_b: Cell[trn->B],\n"
    "     ref_a: Cell[ref->A], ref_b: Cell[ref->B],\n"
    "     val_a: Cell[val->A], val_b: Cell[val->B],\n"
    "     box_a: Cell[box->A], box_b: Cell[box->B])";

  TEST_COMPILE(src);

  const char* caps[] = {"iso", "trn", "ref", "val", "box"};

  for(const char* cap : caps)
  {
    std::string a = std::string(cap) + "_a";
    std::string b = std::string(cap) + "_b";
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(a.c_str()), type_of(b.c_str()), NULL, &opt))
      << cap;

    // Symmetric.
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of(b.c_str()), type_of(a.c_str()), NULL, &opt))
      << cap;
  }

  // A shared refcap viewpoint doesn't make the arguments unify: U and S
  // can't be the same type.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("ref_u"), type_of("ref_s"), NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("ref_s"), type_of("ref_u"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowSameTagViewpoint)
{
  // The compiler rejects each tag->T type argument (#1810), but it still
  // checks the match, and that check must not abort. x is not consumed, so
  // the capture is unsound. The compiler checks a capture only after the
  // match check accepts the pattern, so the capture error shows that the
  // check ran and accepted it. Once #1810 is fixed, test tag as an accepted
  // refcap viewpoint. See #7934.
  const char* src =
    "class Inner\n"
    "class Wrap[X]\n"
    "type Eph[X] is X^\n"

    "class Holder\n"
    "  fun box f[T: Inner #send](\n"
    "    x: Wrap[Eph[tag->T]] iso, v: Wrap[tag->T] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[tag->T] iso => None\n"
    "    end";

  const char* errs[] = {
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "type argument is outside its constraint",
    "this capture is unsound",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowVsConcrete)
{
  // Arrow type argument vs concrete type argument. The arrow side reduces
  // to its viewpoint bound, and the type parameter inside could reify to
  // the concrete type. See #5867.
  const char* src =
    "class val Cell[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share]\n"
    "    (cell_this_a: Cell[this->A], cell_u8: Cell[U8])";

  TEST_COMPILE(src);

  // Cell[this->A] vs Cell[U8] — A could reify to U8, and this->U8 = U8
  // for any sendable receiver.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_u8"), NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_u8"), type_of("cell_this_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowNested)
{
  // Viewpoint-adapted type argument with a nested type constructor on
  // one side.
  const char* src =
    "class val Cell[C: Any #share]\n"
    "class val Wrap[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: Any #share, B: Any #share]\n"
    "    (cell_this_a: Cell[this->A],\n"
    "     cell_this_wrap_b: Cell[this->Wrap[B] val])";

  TEST_COMPILE(src);

  // Cell[this->A] vs Cell[this->Wrap[B]] — same viewpoint, so recurse
  // on A vs Wrap[B]. A could reify to Wrap[B].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_this_wrap_b"),
      NULL, &opt));

  // Symmetric.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("cell_this_wrap_b"), type_of("cell_this_a"),
      NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgArrowConstraintReject)
{
  // Same viewpoint but the right-hand sides can never unify: A is
  // constrained to I32 so it cannot reify to Wrap[B].
  const char* src =
    "class val Cell[C: Any #share]\n"
    "class val Wrap[C: Any #share]\n"

    "interface Test\n"
    "  fun z[A: I32, B: Any #share]\n"
    "    (cell_this_a: Cell[this->A],\n"
    "     cell_this_wrap_b: Cell[this->Wrap[B] val])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("cell_this_a"), type_of("cell_this_wrap_b"),
      NULL, &opt));
}


TEST_F(MatchTypeTest, CanCaptureRefcapArrowTypeArgFromEphemeralUnion)
{
  // The match compares the type arguments Eph[ref->T] and ref->T. See #7934.
  const char* src =
    "class Inner\n"
    "class Wrap[X]\n"
    "type Eph[X] is X^\n"

    "class Holder\n"
    "  fun box f[T: Inner #send](\n"
    "    x: Wrap[Eph[ref->T]] iso, v: Wrap[ref->T] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then consume x else consume v end)\n"
    "    | let y: this->Wrap[ref->T] iso => None\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(MatchTypeTest, CanCastToTypeArgWithSameRefcapArrow)
{
  // An as expression compares box->A with box->B. See #7934.
  const char* src =
    "class Wrap[X]\n"

    "class Holder\n"
    "  fun f[A: Any val, B: Any val](x: (Wrap[box->A] | None)) ? =>\n"
    "    let y = x as Wrap[box->B]";

  TEST_COMPILE(src);
}


TEST_F(MatchTypeTest, CanMatchClassAgainstInterfaceWithRefcapArrowParam)
{
  // Matching Foo[A] against Eq[B] compares the parameter types of their eq
  // methods, box->A and box->B. Eq copies the constraint and the eq signature
  // of builtin's Equatable. See #7934.
  const char* src =
    "interface Eq[A: Eq[A] #read]\n"
    "  fun eq(that: box->A): Bool\n"

    "class val Foo[A: Eq[A] val]\n"
    "  fun eq(that: box->A): Bool => false\n"

    "class Holder\n"
    "  fun f[A: Eq[A] val, B: Eq[B] val](x: (Foo[A] | None)) =>\n"
    "    match x\n"
    "    | let y: Eq[B] val => None\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(MatchTypeTest, TupleWithNosupertypeElementRejectedFromTopType)
{
  // A tuple can come out of a top type only if each element can. A
  // \nosupertype\ type can't be a subtype of Any, so the tuple pattern can
  // never match.
  const char* src =
    "class \\nosupertype\\ N\n"
    "struct S\n"

    "interface Test\n"
    "  fun z(any: Any val, any_box: Any box, any_tag: Any tag,\n"
    "    n_u32: (N val, U32 val), s_u32: (String val, U32 val),\n"
    "    st_n: (S val, N val), n_st: (N val, S val),\n"
    "    rf_n: (String ref, N ref), n_rf: (N ref, String ref),\n"
    "    rf_n_val: (String ref, N val), n_val_rf: (N val, String ref))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("any"), type_of("n_u32"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("any"), type_of("s_u32"), NULL, &opt));

  // A descriptor or capability denial beats a rejecting element in either
  // element order, so a union pairing a top type with a \nosupertype\ tuple
  // can't bypass capability or descriptor checks on the top-type arm.
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("any"), type_of("st_n"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("any"), type_of("n_st"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_tag"), type_of("rf_n"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_tag"), type_of("n_rf"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any"), type_of("rf_n_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any"), type_of("n_val_rf"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_box"), type_of("rf_n"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_box"), type_of("n_rf"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgTupleTopType)
{
  // A tuple type argument could equal a type parameter constrained by a top
  // type only if each of its elements could be a subtype of that top type.
  const char* src =
    "class \\nosupertype\\ N\n"
    "class val Box[T]\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: (Any val | None), A]\n"
    "    (box_x: Box[X], box_y: Box[Y], box_a_u32: Box[(A, U32)],\n"
    "     box_n_a: Box[(N val, A)], box_u32_a_u32: Box[(U32, (A, U32))])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_a_u32"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_x"), type_of("box_n_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_u32_a_u32"), NULL, &opt));

  // A union constraint that holds the top type.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_y"), type_of("box_a_u32"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_y"), type_of("box_n_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgNominalWithTypeParamVsInterface)
{
  // Whether Bar[A] provides an interface can depend on how A reifies, so it
  // could equal a type parameter constrained by that interface. No
  // reification of A makes Wrap[A] a subtype of the primitive constraint U32.
  const char* src =
    "interface HasM\n"
    "  fun m(): U32 ?\n"
    "class Bar[T]\n"
    "  fun m(): T ? => error\n"
    "class Wrap[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: HasM, Y: U32, A]\n"
    "    (box_x: Box[X], box_y: Box[Y], box_bar_a: Box[Bar[A]],\n"
    "     box_wrap_a: Box[Wrap[A]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_y"), type_of("box_wrap_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgNominalWithTypeParamVsConstraint)
{
  // Bar[A] could be a subtype of a trait its class provides, of Bar with type
  // arguments A could unify with, and of an interface. A union constraint
  // needs one such member and an intersection needs every member.
  const char* src =
    "interface HasM\n"
    "  fun m(): U32 ?\n"
    "interface HasN\n"
    "  fun n(): U32 ?\n"
    "trait Tr[T]\n"
    "trait Tr2[T] is Tr[T]\n"
    "class Bar[T] is Tr2[T]\n"
    "  fun m(): T ? => error\n"
    "  fun n(): T ? => error\n"
    "class Bar2[T]\n"
    "class Swap[T, U] is Tr[U]\n"
    "class Wrap[T]\n"
    "class Box[T]\n"
    "type HM is HasM\n"
    "type WU is Wrap[U32]\n"

    "interface Test\n"
    "  fun z[Xt: Tr[U32], Xb: Bar[U32], Xi: (HasM & HasN), Xu: (HasM | HasN),\n"
    "    Xm: HasM, Xiw: (HasM & Wrap[U32]), Xuw: (Wrap[U32] | HasM),\n"
    "    Xua: (HM | U8), Xun: (Wrap[U32] | U8), Xwa: (WU | U8), Y: HasN,\n"
    "    Xy: (Y & HasM), Z, Xz: (Z | Wrap[U32]), W: Wrap[U32], Xw: (W | U8),\n"
    "    A]\n"
    "    (box_xt: Box[Xt], box_xb: Box[Xb], box_xi: Box[Xi], box_xu: Box[Xu],\n"
    "     box_xm: Box[Xm], box_xiw: Box[Xiw], box_xuw: Box[Xuw],\n"
    "     box_xun: Box[Xun], box_xwa: Box[Xwa], box_xy: Box[Xy],\n"
    "     box_xz: Box[Xz], box_xw: Box[Xw],\n"
    "     box_swap_wrap_u32: Box[Swap[Wrap[A], U32]],\n"
    "     box_swap_u32_wrap: Box[Swap[U32, Wrap[A]]],\n"
    "     box_xua: Box[Xua], box_bar_a: Box[Bar[A]],\n"
    "     box_wrap_a: Box[Wrap[A]], box_bar_wrap_a: Box[Bar[Wrap[A]]],\n"
    "     box_bar2_a: Box[Bar2[A]], box_tr_a: Box[Tr[A]],\n"
    "     box_tr_wrap_a: Box[Tr[Wrap[A]]])";

  TEST_COMPILE(src);

  // A trait the class provides through another trait, and one it doesn't.
  // Bar[Wrap[A]] provides only Tr[Wrap[A]], which can never be Tr[U32].
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xt"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_bar_wrap_a"), NULL, &opt));

  // Swap[T, U] provides Tr[U], so only its second type argument meets Tr's.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xt"), type_of("box_swap_wrap_u32"), NULL,
      &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_swap_u32_wrap"), NULL,
      &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_wrap_a"), NULL, &opt));

  // The same trait or class, with type arguments that could and couldn't
  // unify, and a different class.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xt"), type_of("box_tr_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xt"), type_of("box_tr_wrap_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xb"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xb"), type_of("box_bar_wrap_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xb"), type_of("box_wrap_a"), NULL, &opt));

  // Intersections need every member; unions need one.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xi"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xiw"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xu"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xuw"), type_of("box_bar_a"), NULL, &opt));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xun"), type_of("box_bar_a"), NULL, &opt));

  // A type alias inside a union constraint.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xua"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xwa"), type_of("box_bar_a"), NULL, &opt));

  // A type parameter inside the constraint is replaced by its own
  // constraint.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xy"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xz"), type_of("box_bar_a"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_xw"), type_of("box_bar_a"), NULL, &opt));

  // Against an interface constraint, a nominal type with a type parameter is
  // accepted without checking the interface's methods, even when no
  // reification provides them. The runtime check then never matches.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_xm"), type_of("box_bar2_a"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIntersectionConstraint)
{
  // Each type argument is a type parameter with an `&` in its constraint. It
  // admits only what every part of the constraint does.
  const char* src =
    "interface Empty\n"
    "class C\n"
    "class D\n"
    "class Box[T]\n"

    "interface HasM\n"
    "  fun m(): U32 ?\n"
    "class Bar[T]\n"
    "  fun m(): T ? => error\n"

    "interface Test\n"
    "  fun z[A, B: D, X: HasM, T, BEmpty: (B & Empty),\n"
    "    AHasM: (A & HasM), XEmpty: (X & Empty)]\n"
    "    (box_c: Box[C], box_b_empty: Box[BEmpty],\n"
    "     box_a_hasm: Box[AHasM], box_bar_t: Box[Bar[T]],\n"
    "     box_x_empty: Box[XEmpty])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_c"), type_of("box_b_empty"), NULL, &opt));

  // A could be C, but C isn't a HasM.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_c"), type_of("box_a_hasm"), NULL, &opt));

  // Bar[T] could be a subtype of HasM.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_bar_t"), type_of("box_x_empty"), NULL, &opt));
}

// ponylang/ponyc#7096: A could be C, which is an Empty, but the check treats
// the A in X's constraint as fixed.
TEST_F(MatchTypeTest, DISABLED_TypeParamInTypeArgConstraintNamesTypeParam)
{
  const char* src =
    "interface Empty\n"
    "class C\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A, X: (A & Empty)](box_c: Box[C], box_x: Box[X])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_c"), type_of("box_x"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgIntersectionArmVsTypeParamOperand)
{
  // With B = U32 and A = Bar[U32], Bar[B] satisfies X's constraint,
  // (A & Tr[U32]).
  const char* src =
    "trait Tr[T]\n"
    "class Bar[T] is Tr[T]\n"
    "class Wrap[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A, B, X: (A & Tr[U32])]\n"
    "    (box_bar_b: Box[Bar[B]], box_wrap_b: Box[Wrap[B]],\n"
    "     box_a_tr: Box[X])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_bar_b"), type_of("box_a_tr"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("box_wrap_b"), type_of("box_a_tr"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgOccursThroughBinding)
{
  // A binds to Bar[B] and then B to Bar[A], which needs an infinite type. The
  // occurs check looks through A's binding, so this rejects instead of
  // recursing without end. Looking through a binding that has no cycle still
  // accepts.
  const char* src =
    "class Bar[T]\n"
    "class Foo[P, Q, R]\n"

    "interface Test\n"
    "  fun z[A, B, C]\n"
    "    (operand: Foo[Bar[B], Bar[A], B], pattern: Foo[A, B, A],\n"
    "     ok_operand: Foo[U8, Bar[B], Bar[U8]], ok_pattern: Foo[B, A, A],\n"
    "     union_operand: Foo[(B | U8), (A | U8), Bar[A]],\n"
    "     union_pattern: Foo[A, B, C],\n"
    "     union_operand2: Foo[(B | U8), (A | U8), U16])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("operand"), type_of("pattern"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("ok_operand"), type_of("ok_pattern"), NULL, &opt));

  // A and B reach each other through union arms. typeargs_could_unify doesn't
  // bind the type parameter that would close the cycle, so both checks end.
  // With A bound to (B | U8), A can never equal U16.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("union_operand"), type_of("union_pattern"), NULL,
      &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("union_operand2"), type_of("pattern"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgSelfReferentialConstraint)
{
  // Checking Node[Y] against X's constraint unifies Y with Node[X], which
  // checks Node[X] against Y's constraint, and so on. Past a fixed depth the
  // check returns true, which leaves the decision to the runtime check.
  const char* src =
    "class Node[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Node[Node[X]], Y: Node[Node[Y]]]\n"
    "    (box_x: Box[X], box_node_y: Box[Node[Y]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_node_y"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgSelfReferentialIntersectionConstraint)
{
  // Each intersection member recurses like the single constraint above, so
  // the work grows with every level. The check stops after a fixed number of
  // calls and leaves the decision to the runtime check.
  const char* src =
    "class Node[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[\n"
    "    X: (Node[Node[X]] & Node[Node[X]] & Node[Node[X]]),\n"
    "    Y: (Node[Node[Y]] & Node[Node[Y]] & Node[Node[Y]])]\n"
    "    (box_x: Box[X], box_node_y: Box[Node[Y]])";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("box_x"), type_of("box_node_y"), NULL, &opt));
}


TEST_F(MatchTypeTest, TypeParamInTypeArgOccursThroughSharedBindings)
{
  // Each Ai binds to (A(i-1) | Bar[A(i-1), A(i-1), A(i-1)]), so the bindings
  // share their type parameters, and the walk reaches each one both inside
  // and outside a nominal. The occurs check walks each binding once. Without
  // that, the walk at position n visits about 3^n nodes and this test
  // doesn't finish.
  const size_t n = 100;
  std::string params;
  std::string pattern = "U8";

  for(size_t i = 1; i <= n; i++)
  {
    if(i > 1)
    {
      params += ", ";
      std::string prev = "A" + std::to_string(i - 1);
      pattern += ", (" + prev + " | Bar[" + prev + ", " + prev + ", " + prev +
        "])";
    }

    params += "A" + std::to_string(i);
  }

  std::string src =
    "class Bar[Q0, Q1, Q2]\n"
    "class Foo[" + params + "]\n"

    "interface Test\n"
    "  fun z[" + params + "]\n"
    "    (operand: Foo[" + params + "], pattern: Foo[" + pattern + "])";

  TEST_COMPILE(src.c_str());

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("operand"), type_of("pattern"), NULL, &opt));
}


TEST_F(MatchTypeTest, ExtractableThroughIntersectionMember)
{
  // A value of an intersection has every member's type, so code can assign
  // it to T1 iso and match on that, though T2 iso alone rejects.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is T1\n"
    "type P is (T1 iso & T2 iso)\n"

    "interface Test\n"
    "  fun z(p: P, s: C iso, x: (T1 iso & T2 iso),\n"
    "    xt: ((T1 iso & T2 iso), U8), st: (C iso, U8),\n"
    "    st3: (C iso, U8, U8), xn: ((T1 iso & T2 iso) | None),\n"
    "    u: (T1 iso | Any tag), r: C ref, b: (T1 box & T2 box))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("x"), type_of("s"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_extractable(type_of("x"), type_of("s"), &opt));

  // Under a tuple, a union and an alias.
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("xt"), type_of("st"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("xn"), type_of("s"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT, is_extractable(type_of("p"), type_of("s"), &opt));

  // A value of a union has one member's type, so a member that denies denies
  // for the union.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("u"), type_of("s"), &opt));

  // When no member accepts, a member's denial is the intersection's.
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("b"), type_of("r"), &opt));

  // A tuple of another size is rejected.
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("xt"), type_of("st3"), &opt));
}

// A tag is opaque, so a tuple's elements can't be read out of an empty
// interface whose capability can be tag. See ponylang/ponyc#7365.

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

TEST_F(MatchTypeTest, CantMatchTupleOutOfAnyTag)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag) =>\n"
    "    match x\n"
    "    | (let c: C tag, let d: C tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastTupleOutOfAnyTag)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag) ? =>\n"
    "    let t = x as (C tag, C tag)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOutOfShareTypeParam)
{
  // Any #share can be tag.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #share](x: A) =>\n"
    "    match x\n"
    "    | (let m: Any tag, let n: Any tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOutOfAliasTypeParam)
{
  // Any #alias can be tag.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #alias](x: A) =>\n"
    "    match x\n"
    "    | (let m: Any tag, let n: Any tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

// Two elements of a tuple held as iso or trn can be the same object, so every
// two references a pattern takes out of it must be able to refer to one object
// (#7068).

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoIsoAndVal)
{
  // The elements behind an iso can be one object, and iso and val can't
  // alias it.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let b: C val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (C iso, C val)",
    "Any iso^ can't be matched against (C iso^, C val^): two elements of a "
    "tuple held as Any iso^ can be the same object, and C iso^ and C val^ "
    "can't refer to the same object",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoTwoIso)
{
  // Two iso references can't alias one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let b: C iso) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantSplitAnyTrnIntoTrnAndRef)
{
  // trn and ref can't alias one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any trn) =>\n"
    "    match consume x\n"
    "    | (let a: C trn, let b: C ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoNestedIsoAndBox)
{
  // iso and tag inside the nested tuple can refer to one object, and so can
  // tag and box, but the iso inside and the box outside can't.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | ((let a: C iso, let t: C tag), let b: C box) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanSplitAnyIsoIntoNestedIsoAndTags)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | ((let a: C iso, let t: C tag), let b: C tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanSplitAnyIsoIntoIsoAndTag)
{
  // tag can alias an iso.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let b: C tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanSplitAnyTrnIntoTrnAndBox)
{
  // box can alias a trn.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any trn) =>\n"
    "    match consume x\n"
    "    | (let a: C trn, let b: C box) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanTakeIsoNextToDontCareOutOfAnyIso)
{
  // An untyped _ takes nothing out.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, _) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchTwoRefOutOfAnyRef)
{
  // ref and ref can refer to one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any ref) =>\n"
    "    match consume x\n"
    "    | (let a: C ref, let b: C ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantSplitAnyIsoIntoRefAndVal)
{
  // Neither element is iso, but ref and val still can't refer to one object.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C ref, let b: C val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (C ref, C val)",
    "Any iso^ can't be matched against (C ref^, C val^): two elements of a "
    "tuple held as Any iso^ can be the same object, and C ref^ and C val^ "
    "can't refer to the same object",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanTakeAliasOfTagsNextToIsoOutOfAnyIso)
{
  // The alias unfolds to two tags, which can refer to the iso's object.
  const char* src =
    "class C\n"
    "type TT is (C tag, C tag)\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let t: TT) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanTakeUnionWithTupleOutOfAnyIso)
{
  // One value of the union holds either the tuple or None, and every val can
  // refer to the same object as another val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C val, C val) | None), let b: C val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionOfTupleAndAnyIsoOutOfAnyIso)
{
  // Any iso^ is already a subtype of the Any iso member, so the tuple member's
  // rules don't apply: a value bound through Any iso is checked when code
  // later takes a tuple out of it.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let t: ((C iso, C iso) | Any iso) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanTakeUnionOfTupleAndAnyIsoNextToTagOutOfAnyIso)
{
  // The same exemption holds for a union in an element position.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C iso, C iso) | Any iso), let b: C tag) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantTakeUnionWithIsoTupleNextToValOutOfAnyIso)
{
  // The union's tuple can hold an iso, which can't refer to the same object
  // as the val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C iso, C tag) | None), let b: C val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantTakeAliasOfValTupleNextToIsoOutOfAnyIso)
{
  // The alias unfolds to a tuple holding a val, which can't refer to the
  // same object as the iso.
  const char* src =
    "class C\n"
    "type TV is (C val, C tag)\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: C iso, let t: TV) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanTakeUnionOfTupleAndAnyValNextToValOutOfAnyIso)
{
  // Any iso^ is a subtype of the Any val member, so the tuple member is left
  // out of the comparison with C val.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let a: ((C iso, C tag) | Any val), let b: C val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionOfOneClassWithDifferentCaps)
{
  // Every String matches String ref, which the operand can match, so String
  // ref covers the String val member.
  const char* src =
    "primitive P\n"
    "  fun f(s: String ref) =>\n"
    "    match s\n"
    "    | let x: (String ref | String val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCastToUnionOfOneClassWithDifferentCaps)
{
  const char* src =
    "primitive P\n"
    "  fun f(s: (String ref | U8)): (String ref | String val) ? =>\n"
    "    s as (String ref | String val)";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitMemberCoversClass)
{
  // Every C is a T1, and C ref can match T1 box.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenMemberCoversOverlap)
{
  // Not every Any ref is a Named, but every Foo is.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "class Foo\n"
    "  fun name(): String => \"foo\"\n"
    "primitive P\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (Foo val | Named ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitCoversClassMember)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (C val | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionCoveringEachOperandMember)
{
  // T1 box covers T2 val for C ref, and U8 can't match T2 val. Neither member
  // covers T2 val for the whole operand union.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(c: (C ref | U8)) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchElementUnionCoveredInTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f(t: (String ref, U8)) =>\n"
    "    match t\n"
    "    | (let a: (String ref | String val), let b: U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTupleMemberCoversTupleMember)
{
  // Two elements of a tuple held as iso can be the same object, so
  // (E iso, E iso) can't be taken out of Any iso, but every tuple that matches
  // it also matches (E val, E val), which can.
  const char* src =
    "class E\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let t: ((E iso, E iso) | (E val, E val)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchUnionWhenOtherMemberDoesNotCover)
{
  // Any box can match U8 box, but a String isn't a U8.
  const char* src =
    "primitive P\n"
    "  fun f(a: Any box) =>\n"
    "    match a\n"
    "    | let x: (String val | U8 box) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchUnionWhenOtherMemberIsDenied)
{
  // Each member covers the other, but String ref can match neither.
  const char* src =
    "primitive P\n"
    "  fun f(s: String ref) =>\n"
    "    match s\n"
    "    | let x: (String val | String iso) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchUnionWhenOtherMemberMissesARuntimeType)
{
  // A D is a T1 but not a T2, so T2 ref doesn't cover D val.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class D is T1\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (D val | T2 ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantTakeValOutOfCoveredUnionBinding)
{
  // x has type (Foo val | Named ref), so the inner match checks Named ref
  // against Foo val, though x holds a Foo ref.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "class Foo\n"
    "  fun name(): String => \"foo\"\n"
    "primitive P\n"
    "  fun f(s: Foo ref) =>\n"
    "    match s\n"
    "    | let x: (Foo val | Named ref) =>\n"
    "      match x\n"
    "      | let v: Foo val => None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanMatchUnionWhoseMembersCoverEachOther)
{
  // For a String ref, String ref covers String val; for a String val, String
  // val covers String ref.
  const char* src =
    "primitive P\n"
    "  fun f(x: (String ref | String val)) =>\n"
    "    match x\n"
    "    | let y: (String ref | String val) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenMembersCoverDifferentOperandMembers)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class D is T1\n"
    "primitive P\n"
    "  fun f(x: (C ref | D val)) =>\n"
    "    match x\n"
    "    | let y: (T1 val | T1 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverWithTypeParameter)
{
  // T can be Bar ref, which a Foo never matches, so T ref doesn't cover
  // Foo val, though Foo is a T1.
  const char* src =
    "trait T1\n"
    "class Foo is T1\n"
    "class Bar is T1\n"
    "primitive P\n"
    "  fun f[T: T1 ref](x: Foo ref) =>\n"
    "    match x\n"
    "    | let y: (Foo val | T ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithTypeParameterInTuple)
{
  const char* src =
    "trait T1\n"
    "class Foo is T1\n"
    "class Bar is T1\n"
    "primitive P\n"
    "  fun f[T: T1 ref](x: (Foo ref, U8)) =>\n"
    "    match x\n"
    "    | (let y: (Foo val | T ref), let n: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverTupleThatHasLeafAnyCantMatch)
{
  // A tuple held as Any box has an Any box in each element, never a NoSup, so
  // only (Foo ref, Any box) needs covering, and (Foo box, Any box) covers it.
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup) | NoSup)) ? =>\n"
    "    x as ((Foo box, Any box) | (Foo ref, NoSup))";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverTupleWithClass)
{
  // An Any box can be a (Foo ref, Any box) tuple, which isn't a Foo.
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup) | NoSup)) ? =>\n"
    "    x as (Foo box | (Foo ref, NoSup))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchElementUnionOutOfTypeParam)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref](a: A) =>\n"
    "    match a\n"
    "    | (let x: (Foo val | U8), let y: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchElementUnionOutOfThisArrow)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: this->Any ref) =>\n"
    "    match a\n"
    "    | (let x: (Foo val | U8), let y: U8) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOfManyElementUnions)
{
  // The operand's tuple stands for 2^16 tuples without unions, far past the
  // budget. The first one is denied, and the check stops there.
  std::string elems = "(String ref | U8)";
  std::string vals = "String val";

  for(int i = 1; i < 16; i++)
  {
    elems += ", (String ref | U8)";
    vals += ", String val";
  }

  std::string src =
    "primitive P\n"
    "  fun f(t: (" + elems + ")) =>\n"
    "    match t\n"
    "    | let x: ((" + vals + ") | None) => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(MatchTypeTest, UnionCoverageChecksAtMost256OperandAlternatives)
{
  // MAX_OPERAND_SPLIT_STEPS is 256. For each tuple without unions that the
  // operand stands for, the first member covers the second or can't match.
  // op256 stands for 256 such tuples, which are each checked. op257 stands for
  // one more, and the denial for the whole operand stands.
  std::string operand = "(C ref | U8)";
  std::string extra = "E2 ref";
  std::string covering = "T1 box";
  std::string covered = "T2 val";

  for(int i = 1; i < 8; i++)
  {
    operand += ", (C ref | E ref)";
    extra += ", C ref";
    covering += ", T1 box";
    covered += ", T2 val";
  }

  std::string src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is (T1 & T2)\n"
    "class E2 is (T1 & T2)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op256: (" + operand + "),\n"
    "    op257: ((" + operand + ") | (" + extra + ")),\n"
    "    pat: ((" + covering + ") | (" + covered + ")))";

  TEST_COMPILE(src.c_str());

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op256"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("op257"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanCoverWithRecursiveAliasTypeArgument)
{
  // The check must finish when a member's type argument is a recursive
  // alias.
  const char* src =
    "class Cons[A]\n"
    "type L is (None | Cons[L] ref)\n"
    "primitive P\n"
    "  fun f(a: L) =>\n"
    "    match a\n"
    "    | let x: (Cons[L] val | Cons[L] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchRecursiveAliasTypeArgumentAgainstOther)
{
  const char* src =
    "class Cons[A]\n"
    "type L is (None | Cons[L] ref)\n"
    "primitive P\n"
    "  fun f(a: Cons[L] ref) =>\n"
    "    match a\n"
    "    | let x: Cons[None] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchTypeArgumentThroughUnusedAliasParameter)
{
  // A0[T] expands to T2 val, so the operand's type argument holds no
  // type parameter, and S, a Tr, can never be (T1 val & T2 val).
  const char* src =
    "class Bar[A]\n"
    "trait Tr\n"
    "trait T1\n"
    "trait T2\n"
    "type A0[X] is T2 val\n"
    "class G[T: Any val, S: Tr val]\n"
    "  fun f(a: Bar[(T1 val & A0[T])] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[S] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchStructTypeArgumentThroughUnusedAliasParameter)
{
  const char* src =
    "struct Bar[A]\n"
    "type A0[X] is U8\n"
    "class G[T: Any val]\n"
    "  fun f(a: Bar[U16] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[A0[T]] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchGenericRecursiveAliasTypeArgumentAgainstOther)
{
  // The expansion of L[T] repeats L[T] without end and never holds T.
  const char* src =
    "class Cons[A]\n"
    "type L[X] is (None | Cons[L[X]] ref)\n"
    "class G[T: Any val]\n"
    "  fun f(a: Cons[L[T]] ref) =>\n"
    "    match a\n"
    "    | let x: Cons[None] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CanCoverWithGenericRecursiveAliasTypeArgument)
{
  const char* src =
    "class Cons[A]\n"
    "type L[X] is (None | Cons[L[X]] ref)\n"
    "class G[T: Any val]\n"
    "  fun f(a: L[T]) =>\n"
    "    match a\n"
    "    | let x: (Cons[L[T]] val | Cons[L[T]] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverWithTypeParameterReachedThroughAliasCycle)
{
  // B1[T] expands to (Cons[A1[T]] ref | Box2[T] ref), which holds T, and
  // A1[T] refers back to B1[T]. The members hold a type parameter, and a
  // member that holds one covers another only when the operand is a subtype
  // of it with capabilities, though the design would allow it here.
  const char* src =
    "class Cons[A]\n"
    "class Box2[A]\n"
    "type A1[X] is (None | Cons[B1[X]] ref)\n"
    "type B1[X] is (Cons[A1[X]] ref | Box2[X] ref)\n"
    "class G[T: Any val]\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (Cons[B1[T]] val | Cons[B1[T]] ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverWithMutuallyRecursiveAliasTypeArgument)
{
  const char* src =
    "class Cons[A]\n"
    "type A1[X] is (None | Cons[B1[X]] ref)\n"
    "type B1[X] is (Cons[A1[X]] ref | U8)\n"
    "class G[T: Any val]\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (Cons[B1[T]] val | Cons[B1[T]] ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchTypeArgumentThroughAliasArrowOnTypeParameter)
{
  // A0[T] expands to T->T2 val, which is T2 val, so the operand's type
  // argument holds no type parameter.
  const char* src =
    "class Bar[A]\n"
    "trait Tr\n"
    "trait T1\n"
    "trait T2\n"
    "type A0[X] is X->T2 val\n"
    "class G[T: Any val, S: Tr val]\n"
    "  fun f(a: Bar[(T1 val & A0[T])] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[S] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CantMatchTypeArgumentThroughAliasArrowUnderCap)
{
  // The val on A0[T] reaches the right side of the arrow, so A0[T] val
  // expands to T2 val.
  const char* src =
    "class Bar[A]\n"
    "trait Tr\n"
    "trait T1\n"
    "trait T2\n"
    "type A0[X] is X->T2 ref\n"
    "class G[T: Any box, S: Tr val]\n"
    "  fun f(a: Bar[(T1 val & A0[T] val)] ref) =>\n"
    "    match a\n"
    "    | let x: Bar[S] ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, CanMatchTupleMemberCoveredByAliasMember)
{
  // Every (C, C) that matches (C iso, C iso) also matches the alias's
  // (C val, C val) member.
  const char* src =
    "class Cons[A]\n"
    "class C\n"
    "type L is ((C val, C val) | Cons[L] val)\n"
    "primitive P\n"
    "  fun f(a: Any iso) =>\n"
    "    match consume a\n"
    "    | let x: ((C iso, C iso) | L) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantTakeIsoOutOfTupleMemberCoveredByAliasMember)
{
  const char* src =
    "class Cons[A]\n"
    "class C\n"
    "type L is ((C val, C val) | Cons[L] val)\n"
    "primitive P\n"
    "  fun f(a: Any iso) =>\n"
    "    match consume a\n"
    "    | let x: ((C iso, C iso) | L) =>\n"
    "      match consume x\n"
    "      | (let p: C iso, let q: C iso) => None\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, ExtractableThroughCoveringUnionMember)
{
  const char* src =
    "interface Test\n"
    "  fun z(s: String ref, covered: (String ref | String val),\n"
    "    uncovered: (String val | String iso))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("s"), type_of("covered"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("s"), type_of("covered"), &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("s"), type_of("uncovered"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("s"), type_of("uncovered"), &opt));
}

TEST_F(MatchTypeTest, ExtractableThroughCoverageForEachOperandMember)
{
  // T1 box covers T2 val for C ref, and U8 matches neither member.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "interface Test\n"
    "  fun z(each: (C ref | U8), pat: (T1 box | T2 val))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("each"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("each"), type_of("pat"), &opt));
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitMemberCoversTraitMember)
{
  // A T1 ref can be a C, which is a T2, and every T2 matches T2 ref.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (T2 val | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchUnionWhenTraitMemberCoversInterfaceMember)
{
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "trait T2\n"
    "primitive P\n"
    "  fun f(n: Named ref) =>\n"
    "    match n\n"
    "    | let x: (T2 val | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchUnionWhenTraitMemberMissesARuntimeType)
{
  // A T2 that isn't a T3 matches T2 val and not T3 ref.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "class C is (T1 & T2 & T3)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (T2 val | T3 ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanMatchAliasedUnionCoveringEachOperandMember)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "type AU is (C ref | U8)\n"
    "primitive P\n"
    "  fun a(c: AU) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end\n"
    "  fun b(c: (AU | String ref)) =>\n"
    "    match c\n"
    "    | let x: (T1 box | T2 val | String box) => None\n"
    "    end\n"
    "  fun d(t: (AU, U8)) =>\n"
    "    match t\n"
    "    | (let x: (T1 box | T2 val), let y: U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantExcuseStructElementWithCoveringMember)
{
  // A struct element is denied for lack of a type descriptor, not for
  // capabilities, and a covering member excuses only a capability denial.
  const char* src =
    "struct S\n"
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag) =>\n"
    "    match x\n"
    "    | let t: ((S tag, C tag) | Any tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "lacks a type descriptor");
}

TEST_F(MatchTypeTest, CantOmitTupleMemberCoveredOnlyByTupleMember)
{
  // Each tuple member covers the other, but only a member that isn't a tuple
  // lets the pairwise alias check skip a tuple member, so the check still
  // compares E val with E iso.
  const char* src =
    "class E\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let t: ((E val, E tag) | (E tag, E val)), let e: E iso) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverTupleThatHasLeafAnyCantMatchInsideUnion)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, (NoSup | U8)) | NoSup)) ? =>\n"
    "    x as ((Foo box, Any box) | (Foo ref, (NoSup | U8)))";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanCoverTupleThatHasLeafAnyCantMatchInsideTuple)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, (Foo ref, NoSup)) | NoSup)) ? =>\n"
    "    x as ((Foo box, (Foo box, Any box)) | (Foo ref, (Foo ref, NoSup)))";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CoveredMemberIsLeftOutOfErrorFrames)
{
  // String ref covers String val, so only Array[U8] val is reported.
  const char* src =
    "primitive P\n"
    "  fun f(a: Any ref) =>\n"
    "    match a\n"
    "    | let x: (String ref | String val | Array[U8] val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (String ref | String val | Array[U8 val] val)",
    "matching Any ref with Array[U8 val] val^ could violate capabilities",
    "matching Any ref with (String ref^ | String val^ | Array[U8 val] val^) "
    "could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, ErrorFramesNameTheDeniedOperandMember)
{
  // T1 box covers T2 val for C ref, so only E ref is reported.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "primitive P\n"
    "  fun f(v: (C ref | E ref)) =>\n"
    "    match v\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: (T1 box | T2 val)",
    "matching E ref with T2 val^ could violate capabilities",
    "matching (C ref | E ref) with (T1 box^ | T2 val^) could violate "
    "capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanMatchTupleMemberCoveredByTupleMemberOutOfTuple)
{
  // Every (T2, U8) matches (T2 ref, U8), which a (T1 ref, U8) can match.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "interface Test\n"
    "  fun z(t: (T1 ref, U8), pat: ((T2 val, U8) | (T2 ref, U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("t"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanCoverAliasedTupleThatHasLeafAnyCantMatch)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type TA is (Foo ref, (NoSup | U8))\n"
    "primitive P\n"
    "  fun f(x: (Any box | TA | NoSup)) ? =>\n"
    "    x as ((Foo box, Any box) | TA)";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverAliasedTupleWithClass)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type TA is (Foo ref, (NoSup | U8))\n"
    "primitive P\n"
    "  fun f(x: (Any box | TA | NoSup)) ? =>\n"
    "    x as (Foo box | TA)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverAliasedUnionThatHasLeafAnyCantMatch)
{
  // A tuple held as Any box never holds a NoSup, so the values of L that need
  // covering are (C ref, Any box) and Cons[L] ref, and M's (C box, Any box)
  // and Cons[L] box cover them.
  const char* src =
    "class C\n"
    "class Cons[A]\n"
    "class \\nosupertype\\ NoSup\n"
    "type L is ((C ref, NoSup) | Cons[L] ref)\n"
    "type M is ((C box, Any box) | Cons[L] box)\n"
    "primitive P\n"
    "  fun f(a: Any box) =>\n"
    "    match a\n"
    "    | let x: (L | M) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CoverageSplitsTupleOperandThroughAliasAndNestedTuple)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "type AU is (C ref | U8)\n"
    "type AE is (C ref | E ref)\n"
    "interface Test\n"
    "  fun z(\n"
    "    aliased: (AU, U8),\n"
    "    denied: (AE, U8),\n"
    "    pat: ((T1 box, U8) | (T2 val, U8)),\n"
    "    nested: (((C ref | U8), U8), U8),\n"
    "    nested_pat: (((T1 box, U8), U8) | ((T2 val, U8), U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("aliased"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("denied"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("nested"), type_of("nested_pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CantSplitOperandWithTypeParameter)
{
  // T can be bound to a union, which code generation would split into more
  // alternatives than the generic operand contains, and past the budget that
  // split is denied. So the operand isn't split.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class G[T: Any val]\n"
    "  fun f(x: (C ref | T)) =>\n"
    "    match x\n"
    "    | let y: (T1 box | T2 val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantSplitTupleOperandWithTypeParameterPastBudget)
{
  // With T bound to (U8 | U16), the tuple stands for 2^8 tuples, and with the
  // other members the operand has more alternatives than the check matches.
  const char* src =
    "class G[T: Any val]\n"
    "  fun f(x: (String ref | String val | None |\n"
    "    (U8, T, T, T, T, T, T, T, T))) =>\n"
    "    match x\n"
    "    | let y: (String ref | String val |\n"
    "      (U8, Any val, Any val, Any val, Any val, Any val, Any val,\n"
    "        Any val, Any val)) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleWithTupleThatMissesLeafAnyCanHold)
{
  // The check reads (Foo ref, NoSup val) as (Foo ref, Any box), since a tuple
  // held as Any box never holds a NoSup. Such a tuple can be a (Foo ref, U8),
  // which matches (Foo ref, Any box) and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: Any box) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleWithTupleThatMissesLeafAnyInUnionCanHold)
{
  // The NoSup member of the operand doesn't change what its Any box member
  // can hold.
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | NoSup)) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CoverageUnfoldsTupleElementAliasOnce)
{
  // The operand stands for 3^5 = 243 tuples. Each element alias is unfolded
  // once, so the unfolds and the alternatives together stay within the
  // budget.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is (T1 & T2)\n"
    "class F is (T1 & T2)\n"
    "type U3 is (C ref | E ref | F ref)\n"
    "primitive P\n"
    "  fun f(t: ((U3, U3, U3, U3, U3) | None)) =>\n"
    "    match t\n"
    "    | let x: ((T1 box, T1 box, T1 box, T1 box, T1 box) |\n"
    "      (T2 val, T2 val, T2 val, T2 val, T2 val) | None) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyTypeParameter)
{
  // T may be bound to Any box. A tuple held as Any box can be a
  // (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "class G[T: Any box]\n"
    "  fun f(x: T) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyArrowOnTypeParameter)
{
  // this->T may be Any box once T is bound. A tuple held as Any box can be a
  // (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "class G[T: Any box]\n"
    "  fun f(x: this->T) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyIntersectionWithTypeParameter)
{
  // X may be Any box once T is bound. A tuple held as Any box
  // can be a (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "class G[T: Any box, X: (Any box & T)]\n"
    "  fun f(x: X) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughOperandThatMayBeAnyAlias)
{
  // AA is (Any box | NoSup), which holds Any box. A tuple held as Any box
  // can be a (Foo ref, U8), which matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "type AA is (Any box | NoSup)\n"
    "primitive G\n"
    "  fun f(x: AA) ? =>\n"
    "    x as ((Foo box, (NoSup ref | Bar box)) | (Foo ref, NoSup val))";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, SplitKeepsMissingTypeDescriptorDenial)
{
  // The C ref alternative is accepted, but the tuple alternative needs a
  // type descriptor for S, so the match is still denied.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "struct S\n"
    "primitive P\n"
    "  fun f(x: (C ref | (Any tag, C tag))) =>\n"
    "    match x\n"
    "    | let y: (T2 val | T1 box | (S tag, C tag)) => None\n"
    "    end";

  TEST_ERRORS_1(src, "lacks a type descriptor");
}

TEST_F(MatchTypeTest, TupleSplitKeepsMissingTypeDescriptorDenial)
{
  // The (C ref, U8) alternative is accepted, but the other alternative needs
  // a type descriptor for S, so the match is still denied.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "struct S\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((C ref | (Any tag, C tag)), U8),\n"
    "    pat: ((T2 val, U8) | (T1 box, U8) | ((S tag, C tag), U8)))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, SplitStopsAtDeniedAlternativeBeforeAcceptedOne)
{
  // E ref is denied and comes before C ref, which is accepted.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "primitive P\n"
    "  fun f(v: (E ref | C ref)) =>\n"
    "    match v\n"
    "    | let x: (T1 box | T2 val) => None\n"
    "    end\n"
    "  fun g(v: ((E ref | C ref), U8)) =>\n"
    "    match v\n"
    "    | (let x: (T1 box | T2 val), let n: U8) => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL};

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CanCoverWithTypeParameterThatIsTheOperand)
{
  // Every value of T matches T, whatever T is bound to.
  const char* src =
    "trait T1\n"
    "class Foo is T1\n"
    "primitive P\n"
    "  fun f[T: T1 ref](x: T) =>\n"
    "    match x\n"
    "    | let y: (Foo val | T) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantOmitNonTupleMemberFromAliasCheck)
{
  // E iso and E box both come out of the same Any iso, and the pairwise alias
  // check leaves out only tuple members.
  const char* src =
    "class E\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let t: (E iso | Any box), let e: E box) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantOmitTupleElementFromAliasCheck)
{
  // The inner tuple is an element, not a union member, so Any tag beside it
  // doesn't excuse it, and C iso and C box both come out of the same Any iso.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (((let p: C iso, let q: C tag), let r: Any tag), let b: C box) =>\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithThisViewpoint)
{
  // In a val receiver, this->Foo ref is Foo val, and a Foo ref can't be
  // matched as a Foo val, so this->Foo ref doesn't cover Foo val.
  const char* src =
    "class Foo\n"
    "class Holder\n"
    "  fun box u(x: Foo ref) =>\n"
    "    match x\n"
    "    | let y: (this->Foo ref | Foo val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverTupleThroughTupleOperandThatHoldsAny)
{
  // The (Any box, U8) alternative holds Any box, which can hold a
  // (Foo ref, U8). That matches (Foo ref, NoSup val) read as
  // (Foo ref, Any box), and not (Foo box, (NoSup ref | Bar box)).
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: ((Any box, U8) | None)) =>\n"
    "    match x\n"
    "    | let y: (((Foo box, (NoSup ref | Bar box)), U8) |\n"
    "      ((Foo ref, NoSup val), U8) | None) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanCoverAliasedUnionMember)
{
  // Every C and every D is a T2, so T2 ref covers both members of CD.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class D is (T1 & T2)\n"
    "type CD is (C val | D val)\n"
    "primitive P\n"
    "  fun f(t: T1 ref) =>\n"
    "    match t\n"
    "    | let x: (CD | T2 ref) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCoverTypeParameterMemberOutOfAny)
{
  // T can be bound to an alias of (Foo ref | NoSup), which stays one member.
  // An Any val never holds a NoSup, so that member reads as
  // (Foo ref | Any val), which FN doesn't cover.
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type FN is (Foo val | NoSup)\n"
    "primitive P\n"
    "  fun f[T: (Foo ref | NoSup)](x: Any val) =>\n"
    "    match x\n"
    "    | let a: (T | FN) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithinTypeParameterConstraint)
{
  // T can be bound to String val, which a String ref can't match as. The
  // members of T's constraint are the types T can be bound to, so String ref
  // doesn't cover String val.
  const char* src =
    "primitive F[T: (String ref | String val)]\n"
    "  fun f(s: String ref) =>\n"
    "    match s\n"
    "    | let y: T => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCoverWithinViewpointOnTypeParameterConstraint)
{
  const char* src =
    "class H\n"
    "  fun f[T: (String ref | String val)](s: String ref) =>\n"
    "    match s\n"
    "    | let y: box->T => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

// Aliases O0..O<depth> and P0..P<depth>. O<i> is (O<i-1>, S), a tuple whose
// last element is the union S. P<i> is the union of (P<i-1>, String ref) and
// (P<i-1>, String val). With `generic`, P0 also holds the type parameter T,
// and the P aliases take it as a type argument.
static std::string nested_union_aliases(int depth, bool generic)
{
  std::string tp = generic ? "[T]" : "";
  std::string src = "type S is (String ref | String val)\n"
    "type O0 is S\n";
  src += "type P0" + tp + " is (String ref | String val" +
    (generic ? " | T" : "") + ")\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string prev = std::to_string(i - 1);
    std::string cur = std::to_string(i);
    src += "type O" + cur + " is (O" + prev + ", S)\n";
    src += "type P" + cur + tp + " is ((P" + prev + tp +
      ", String ref) | (P" + prev + tp + ", String val))\n";
  }

  return src;
}

// P<depth> of nested_union_aliases, written without aliases.
static std::string nested_union_pattern(int depth)
{
  std::string pattern = "(String ref | String val)";

  for(int i = 1; i <= depth; i++)
    pattern = "((" + pattern + ", String ref) | (" + pattern +
      ", String val))";

  return pattern;
}

// A match of O6 splits it into 128 alternatives, and each alternative shares
// its first element with another alternative. When those elements' results
// are reused, the count of computed matches stays within a small multiple of
// 128. Without that reuse,
// each alternative's elements are matched again against each level of the
// pattern, and the count is far above each bound.

TEST_F(MatchTypeTest, SplitReusesMatchesOfSharedElements)
{
  // The nested unions are nodes of the pattern that the match starts with.
  // The two copies of each nested union are separate nodes that don't share
  // results, so this match computes more than a match with P6.
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: " + nested_union_pattern(6) + ")";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(16 * 128));
}

TEST_F(MatchTypeTest, SplitReusesMatchesOfSharedElementsInPatternAlias)
{
  // The nested unions are unfolded from aliases during the match.
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: P6)";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(4 * 128));
}

TEST_F(MatchTypeTest, SplitReusesMatchesOfSharedElementsWithTypeParameter)
{
  // The unfolded patterns hold a type parameter, which is compared by its
  // definition.
  std::string src = nested_union_aliases(6, true) +
    "class C[T: U8 val]\n"
    "  fun z(op: O6, pat: P6[T]) => None";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(4 * 128));
}

TEST_F(MatchTypeTest, ExtractableReusesMatchesOfSharedElements)
{
  // As SplitReusesMatchesOfSharedElements, for the match that code
  // generation uses when it traces a value.
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: " + nested_union_pattern(6) + ")";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("op"), type_of("pat"), &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(16 * 128));
}

TEST_F(MatchTypeTest, ExtractableReusesMatchesOfSharedElementsInPatternAlias)
{
  std::string src = nested_union_aliases(6, false) +
    "interface Test\n"
    "  fun z(op: O6, pat: P6)";

  TEST_COMPILE(src.c_str());

  size_t before = matchtype_union_match_count();
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("op"), type_of("pat"), &opt));
  ASSERT_LE(matchtype_union_match_count() - before, (size_t)(4 * 128));
}

TEST_F(MatchTypeTest, ExtractableKeepsResultForEachUnfoldedPattern)
{
  // As UnionMatchKeepsResultForEachUnfoldedPattern, for the match that code
  // generation uses when it traces a value.
  const char* src =
    "type A1 is (String ref | String val)\n"
    "type A2 is (U8 | U16)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (String ref | String val)),\n"
    "    pat: ((A1, A2) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("op"), type_of("pat"), &opt));
}

TEST_F(MatchTypeTest, UnionMatchKeepsResultForEachNestedPattern)
{
  // Operand elements written the same way are matched against both nested
  // unions. They match the first and not the second.
  const char* src =
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (String ref | String val)),\n"
    "    pat: (((String ref | String val), (U8 | U16)) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, UnionMatchKeepsResultForEachUnfoldedPattern)
{
  const char* src =
    "type A1 is (String ref | String val)\n"
    "type A2 is (U8 | U16)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (String ref | String val)),\n"
    "    pat: ((A1, A2) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, UnionMatchKeepsResultForEachOperand)
{
  // Both operand elements are matched against Q. The first matches it and
  // the second doesn't.
  const char* src =
    "type Q is (String ref | String val)\n"
    "interface Test\n"
    "  fun z(\n"
    "    op: ((String ref | String val), (U8 | U16)),\n"
    "    pat: ((Q, Q) | U32))";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, ErrorFramesNameTheDeniedMemberOfNestedOperandUnion)
{
  // The operand holds a type parameter, so it isn't split as a whole, and the
  // error frames name the denied member, E ref, of its second element.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n"
    "class E is T2\n"
    "class G[A: U8 val]\n"
    "  fun f(v: (A, (C ref | E ref))) =>\n"
    "    match v\n"
    "    | let x: ((A, (T1 box | T2 val)) | U32) => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  const char* frame0[] = {
    "the match type allows for more than one possibility",
    "pattern type: ((A val, (T1 box | T2 val)) | U32 val)",
    "matching E ref with T2 val^ could violate capabilities",
    "matching (C ref | E ref) with (T1 box^ | T2 val^) could violate "
    "capabilities",
    "matching (A val, (C ref | E ref)) with (A val ^, (T1 box^ | T2 val^)) "
    "could violate capabilities",
    "matching (A val, (C ref | E ref)) with "
    "((A val ^, (T1 box^ | T2 val^)) | U32 val^) could violate capabilities",
    "the match expression with the inadequate capability is here",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, UnionMatchDoesNotReuseResultsOfEarlierMatch)
{
  // If results outlived a match, a later match would reuse them and compute
  // fewer matches.
  std::string src = nested_union_aliases(3, false) +
    "interface Test\n"
    "  fun z(op: O3, pat: P3)";

  TEST_COMPILE(src.c_str());

  size_t counts[3];

  for(size_t i = 0; i < 3; i++)
  {
    size_t before = matchtype_union_match_count();
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
    counts[i] = matchtype_union_match_count() - before;
  }

  ASSERT_GT(counts[0], (size_t)0);
  ASSERT_EQ(counts[0], counts[1]);
  ASSERT_EQ(counts[0], counts[2]);
}

TEST_F(MatchTypeTest, ExtractableDoesNotReuseResultsOfEarlierMatch)
{
  // As UnionMatchDoesNotReuseResultsOfEarlierMatch, for the match that code
  // generation uses when it traces a value. The nested unions are nodes of the
  // pattern, so they are the same nodes in each match.
  std::string src = nested_union_aliases(3, false) +
    "interface Test\n"
    "  fun z(op: O3, pat: " + nested_union_pattern(3) + ")";

  TEST_COMPILE(src.c_str());

  size_t counts[3];

  for(size_t i = 0; i < 3; i++)
  {
    size_t before = matchtype_union_match_count();
    ASSERT_EQ(MATCHTYPE_ACCEPT,
      is_extractable(type_of("op"), type_of("pat"), &opt));
    counts[i] = matchtype_union_match_count() - before;
  }

  ASSERT_GT(counts[0], (size_t)0);
  ASSERT_EQ(counts[0], counts[1]);
  ASSERT_EQ(counts[0], counts[2]);
}

TEST_F(MatchTypeTest, CantUnfoldNestedTupleAliasesPastBudget)
{
  // A12 unfolds to nested tuples with 2^12 U8 leaves. The check stops
  // unfolding it past the budget, and the denial for the whole operand
  // stands.
  std::string aliases = "type A0 is U8\n";

  for(int i = 1; i <= 12; i++)
  {
    aliases += "type A" + std::to_string(i) + " is (A" +
      std::to_string(i - 1) + ", A" + std::to_string(i - 1) + ")\n";
  }

  std::string src =
    "trait T1\n"
    "trait T2\n"
    "class C is (T1 & T2)\n" + aliases +
    "primitive P\n"
    "  fun f(v: ((A12, (C ref | U8)) | None)) =>\n"
    "    match v\n"
    "    | let x: ((Any val, T1 box) | (Any val, T2 val)) => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CanMatchTupleOutOfAnyVal)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: Any val) =>\n"
    "    match x\n"
    "    | (let m: U8, let n: U8) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchTupleOutOfAnyBox)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any box) =>\n"
    "    match x\n"
    "    | (let c: C box, let d: C box) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CanMatchTupleOutOfReadTypeParam)
{
  // Any #read is ref, val or box, never tag.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #read](x: A) =>\n"
    "    match x\n"
    "    | (let m: Any box, let n: Any box) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantMatchTupleOutOfAnyTagInTupleInUnion)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(x: ((Any tag, U32) | None)) =>\n"
    "    match x\n"
    "    | ((let a: C tag, let b: C tag), let n: U32) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOutOfTypeAliasOfAnyTag)
{
  const char* src =
    "class C\n"
    "type Opaque is Any tag\n"
    "primitive P\n"
    "  fun f(x: Opaque) =>\n"
    "    match x\n"
    "    | (let c: C tag, let d: C tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOutOfAliasedSendTypeParam)
{
  // A! is #share when A is #send, and #share can be tag.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any #send](x: A!) =>\n"
    "    match x\n"
    "    | (let m: Any tag, let n: Any tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchTupleOutOfAliasedIsoTypeParam)
{
  // A! is tag when A is iso.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any iso](x: A!) =>\n"
    "    match x\n"
    "    | (let m: Any tag, let n: Any tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantMatchAliasedTypeParamAsItself)
{
  // T! is tag when T is iso, and U! is box when U is trn, so neither match can
  // give a T or a U.
  const char* src =
    "interface Test\n"
    "  fun z[T: Any #send, U: Any trn](op: T!, pat: T, trn_op: U!,\n"
    "    trn_pat: U)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("op"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("trn_op"), type_of("trn_pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, MatchTypeParamAsItselfWhenAliasingKeepsItsCap)
{
  // S! is S when S is #share, and an unaliased T matches T.
  const char* src =
    "interface Test\n"
    "  fun z[T: Any #send, S: Any #share](plain: T, pat: T, share_op: S!,\n"
    "    share_pat: S)";

  TEST_COMPILE(src);

  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("plain"), type_of("pat"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("share_op"), type_of("share_pat"), NULL, &opt));
}

TEST_F(MatchTypeTest, CantUnaliasSendTypeParamWithAs)
{
  // With T = A iso, x can hold an A val, and the result would be an A iso.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun unalias[T: A #send](x: (T! | None)): T ? =>\n"
    "    consume x as T";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantUnaliasSendTypeParamWithMatch)
{
  // With T = A iso, x can hold an A val, and y would be an A iso.
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun unalias[T: A #send](x: (T! | None)): T ? =>\n"
    "    match consume x\n"
    "    | let y: T => consume y\n"
    "    else error end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StructElementOutOfAnyTagReportsMissingDescriptor)
{
  // A struct element can't match whatever the operand's capability is.
  const char* src =
    "struct S\n"
    "class C\n"
    "primitive P\n"
    "  fun f(x: Any tag) =>\n"
    "    match x\n"
    "    | (let s: S tag, let c: C tag) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxCapWithNosupertypeValuePattern)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "  var v: U32 = 0\n"
    "primitive MutEq\n"
    "  fun eq(that: Foo ref): Bool =>\n"
    "    that.v = 99\n"
    "    true\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup))) =>\n"
    "    match x\n"
    "    | (MutEq, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxCapWithNosupertypeCapture)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any box | (Foo ref, NoSup))) =>\n"
    "    match x\n"
    "    | (let foo: Foo ref, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxCapWithNosupertypeFirst)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "  var v: U32 = 0\n"
    "primitive MutEq\n"
    "  fun eq(that: Foo ref): Bool =>\n"
    "    that.v = 99\n"
    "    true\n"
    "primitive P\n"
    "  fun f(x: (Any box | (NoSup, Foo ref))) =>\n"
    "    match x\n"
    "    | (let n: NoSup, MutEq) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyTagWithNosupertypeTuple)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any tag | (U32, NoSup))) =>\n"
    "    match x\n"
    "    | (let u: U32, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyTagWithNosupertypeFirst)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any tag | (NoSup, U32))) =>\n"
    "    match x\n"
    "    | (let n: NoSup, let u: U32) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyTagWithNosupertypeAndDontCare)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any tag | (U32, NoSup))) =>\n"
    "    match x\n"
    "    | (_, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoAliasCompatWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo iso, Foo iso, NoSup))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo iso, let b: Foo iso, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoFlatRefValAliasWithNosupertypeVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo ref, Foo val, NoSup val))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo ref, let b: Foo val, let n: NoSup val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoCrossNestedAliasWithNosupertypeVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo ref, (Foo val, NoSup val)))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo ref, (let b: Foo val, let n: NoSup val)) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyIsoAliasWithNosupertypeLeaf)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo iso, NoSup ref))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo iso, let n: NoSup ref) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyTrnAliasCompatWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any trn | (Foo trn, Foo ref, NoSup))) =>\n"
    "    match consume x\n"
    "    | (let a: Foo trn, let b: Foo ref, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxStructWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: (Any box | (PairStruct, NoSup))) =>\n"
    "    match x\n"
    "    | (let s: PairStruct, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, CantBypassAnyBoxStructWithNosupertypeFirst)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: (Any box | (NoSup, PairStruct))) =>\n"
    "    match x\n"
    "    | (let n: NoSup, let s: PairStruct) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, CantBypassAnyTagStructWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: (Any tag | (PairStruct, NoSup))) =>\n"
    "    match x\n"
    "    | (let s: PairStruct, let n: NoSup) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, CantBypassAnyTagStructWithNosupertypeFirst)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: (Any tag | (NoSup, PairStruct))) =>\n"
    "    match x\n"
    "    | (let n: NoSup, let s: PairStruct) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, CantCastAnyTagWithNosupertypeTuple)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any tag | (Foo tag, NoSup))) ? =>\n"
    "    x as (Foo tag, NoSup)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastAnyIsoEphemeralTupleWithNosupertype)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo iso, Foo iso, NoSup))) ? =>\n"
    "    (consume x) as (Foo iso^, Foo iso^, NoSup)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastAnyIsoRefValTupleWithNosupertypeVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Any iso | (Foo ref, Foo val, NoSup val))) ? =>\n"
    "    (consume x) as (Foo ref, Foo val, NoSup val)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StandaloneAnyValNosupertypeTupleReportsRejectFrame)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: Any val) =>\n"
    "    match x\n"
    "    | (let u: U32, let n: NoSup val) => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame0[] = {
    "match type: Any val",
    "pattern type: (U32 val, NoSup val)",
    "Any val cannot match (U32 val^, NoSup val^): the element NoSup val^ is "
    "not a subtype of Any val",
    "Any val cannot match NoSup val^: NoSup isn't a subtype of Any",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, CanMatchCompatibleNosupertypeTupleFromAnyUnion)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f1(x: (Any val | (U32, NoSup val))) =>\n"
    "    match x\n"
    "    | (let u: U32, let n: NoSup val) => None\n"
    "    end\n"
    "  fun f2(x: (Any box | (Foo box, NoSup))) =>\n"
    "    match x\n"
    "    | (let f: Foo box, let n: NoSup) => None\n"
    "    end\n"
    "  fun f3(x: (Any iso | (Foo val, NoSup val))) =>\n"
    "    match consume x\n"
    "    | (let f: Foo val, let n: NoSup val) => None\n"
    "    end\n"
    "  fun f4(x: (Any iso | (Foo iso, NoSup tag))) =>\n"
    "    match consume x\n"
    "    | (let f: Foo iso, let n: NoSup tag) => None\n"
    "    end\n"
    "  fun f5(x: (Any box | (Foo ref, NoSup))) =>\n"
    "    match x\n"
    "    | (_, let n: NoSup) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantSplitAliasedAnyTrnIntoRefAndValInterfaces)
{
  const char* src =
    "primitive P\n"
    "  fun f(a: Any trn) =>\n"
    "    let y = a\n"
    "    match y\n"
    "    | (let r: Any ref, let v: Any val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StructDenialWinsOverCapDenialInAnyTag)
{
  const char* src =
    "struct PairStruct\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any tag) =>\n"
    "    match x\n"
    "    | (let foo: Foo ref, let s: PairStruct) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, StructDenialWinsOverCapDenialInPatternUnionCapFirst)
{
  const char* src =
    "struct PairStruct\n"
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | NoSup)) =>\n"
    "    match x\n"
    "    | let y: (Any box | (Foo ref, PairStruct)) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, StructDenialWinsOverCapDenialInPatternUnionStructFirst)
{
  const char* src =
    "struct PairStruct\n"
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(x: (Any box | NoSup)) =>\n"
    "    match x\n"
    "    | let y: (Any box | (PairStruct, Foo ref)) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture cannot match, since the type");
}

TEST_F(MatchTypeTest, ExtractablePreservesDiscriminatedNosupertypeTracing)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "struct S\n"
    "interface Test\n"
    "  fun z(\n"
    "    any_tag: Any tag,\n"
    "    any_box: Any box,\n"
    "    any_iso: Any iso,\n"
    "    disc_u: ((U32, Any tag) | (String, (U32, NoSup iso))),\n"
    "    val_u: (Any val | (Foo iso, NoSup val)),\n"
    "    iso_u: (Any iso | (Foo iso, NoSup val)),\n"
    "    dc_nosup: (U32, NoSup val),\n"
    "    dc_foo_tag: (U32, Foo tag),\n"
    "    nested_dc_nosup: (U32, (U32, NoSup val)),\n"
    "    nested_dc_nosup_iso: (U32, (U32, NoSup iso)),\n"
    "    st_nosup: (S val, NoSup val),\n"
    "    rf_nosup: (Foo ref, NoSup val),\n"
    "    foo_dc: (Foo iso, U32),\n"
    "    foo_foo: (Foo iso, Foo iso),\n"
    "    foo_nosup: (Foo iso, NoSup ref))";

  TEST_COMPILE(src);

  ast_t* dc_nosup = type_of("dc_nosup");
  ast_t* dc_nosup_0 = ast_child(dc_nosup);
  REPLACE(&dc_nosup_0, NODE(TK_DONTCARETYPE));

  ast_t* dc_foo_tag = type_of("dc_foo_tag");
  ast_t* dc_foo_tag_0 = ast_child(dc_foo_tag);
  REPLACE(&dc_foo_tag_0, NODE(TK_DONTCARETYPE));

  ast_t* nested_dc_nosup = type_of("nested_dc_nosup");
  ast_t* nested_0 = ast_child(nested_dc_nosup);
  ast_t* nested_1_0 = ast_child(ast_sibling(nested_0));
  REPLACE(&nested_0, NODE(TK_DONTCARETYPE));
  REPLACE(&nested_1_0, NODE(TK_DONTCARETYPE));

  ast_t* nested_dc_nosup_iso = type_of("nested_dc_nosup_iso");
  ast_t* nested_iso_0 = ast_child(nested_dc_nosup_iso);
  ast_t* nested_iso_1_0 = ast_child(ast_sibling(nested_iso_0));
  REPLACE(&nested_iso_0, NODE(TK_DONTCARETYPE));
  REPLACE(&nested_iso_1_0, NODE(TK_DONTCARETYPE));

  ast_t* foo_dc = type_of("foo_dc");
  ast_t* foo_dc_1 = ast_childidx(foo_dc, 1);
  REPLACE(&foo_dc_1, NODE(TK_DONTCARETYPE));

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_tag"), dc_nosup, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_tag"), nested_dc_nosup, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("any_tag"), dc_foo_tag, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("any_iso"), foo_dc, &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_iso"), type_of("foo_foo"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("any_iso"), type_of("foo_foo"), &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("any_iso"), type_of("foo_nosup"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_extractable(type_of("any_iso"), type_of("foo_nosup"), &opt));
  ASSERT_EQ(MATCHTYPE_DENY_NODESC,
    is_extractable(type_of("any_tag"), type_of("st_nosup"), &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_extractable(type_of("any_box"), type_of("rf_nosup"), &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("disc_u"), nested_dc_nosup_iso, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("val_u"), dc_nosup, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("iso_u"), foo_dc, &opt));
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "  var n: U64 = 1\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)): Any val ? =>\n"
    "    x as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantValueMatchRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive CheckAnyVal\n"
    "  fun eq(that: Any val): Bool => true\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | CheckAnyVal => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureBoxTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo box, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureBoxTupleInUnionAsAnyRef)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo box, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureTagTupleInUnionAsAnyBox)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo tag, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any box => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureValTupleInUnionAsAnyRef)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: ((Foo val, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any ref => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNestedRefTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (((Foo ref, U32), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureTupleOfUnionWithRefInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (((U32 | Foo ref), Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsEmptyInterface)
{
  const char* src =
    "class Foo\n"
    "interface Empty\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: Empty val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsEmptyInterfaceIsect)
{
  const char* src =
    "class Foo\n"
    "interface EmptyA\n"
    "interface EmptyB\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: (EmptyA val & EmptyB val) => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsTopAlias)
{
  const char* src =
    "class Foo\n"
    "type TopVal is Any val\n"
    "primitive P\n"
    "  fun f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: TopVal => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsThisArrowAnyVal)
{
  const char* src =
    "class Foo\n"
    "class P\n"
    "  fun box f(x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: this->Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureRefTupleInUnionAsAnyValTypeParam)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any val](x: ((Foo ref, Bool) | F32)) =>\n"
    "    match x\n"
    "    | let a: A => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StandaloneRefTupleVsAnyValReportsCapDenial)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: (Foo ref, Bool)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureTupleIsectWithAnyBoxAsAnyVal)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: ((U8, Bool) & Any box)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {
    "(U8 val, Bool val) is a tuple type, so it can't be a member of an "
      "intersection type: only traits and interfaces can",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, DirectTupleVsNonEmptyInterfaceReportsRejectHint)
{
  const char* src =
    "interface HasX\n"
    "  fun x(): U8\n"
    "primitive P\n"
    "  fun f(t: (U8, Bool)) =>\n"
    "    match t\n"
    "    | let a: HasX val => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_tuple_msg = false;
  bool saw_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "the match type is a tuple") != NULL)
      saw_tuple_msg = true;
    if(strstr(f->msg, "pattern type were an empty interface") != NULL)
      saw_hint = true;
  }

  ASSERT_TRUE(saw_tuple_msg);
  ASSERT_TRUE(saw_hint);
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralIsoTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo iso, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastNonEphemeralIsoTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo iso, Bool) | F32)): Any val ? =>\n"
    "    u as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralTrnTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo trn, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCastNonEphemeralTrnTupleInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(u: ((Foo trn, Bool) | F32)): Any val ? =>\n"
    "    u as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureAliasedIsoTupleDirectlyAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match (a, true)\n"
    "    | let x: Any val => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_eph_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "subcap were more ephemeral") != NULL)
      saw_eph_hint = true;
  }

  ASSERT_TRUE(saw_eph_hint);
}

TEST_F(MatchTypeTest, CantCastAliasedIsoTupleDirectlyAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso): Any val ? =>\n"
    "    (a, true) as Any val";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantValueMatchAliasedIsoTupleDirectlyAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive CheckAnyVal\n"
    "  fun eq(that: Any val): Bool => true\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match (a, true)\n"
    "    | CheckAnyVal => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralIsoTupleAsAnyIso)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f(a: Foo iso, b: Bar iso) =>\n"
    "    match (a, consume b)\n"
    "    | let x: Any iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralTrnTupleAsAnyTrn)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f(a: Foo trn, b: Bar trn) =>\n"
    "    match (a, consume b)\n"
    "    | let x: Any trn => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralIsoTupleInUnionAsAnyIso)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "primitive P\n"
    "  fun f(cond: Bool, a: Foo iso, b: Bar iso, c: Foo iso) =>\n"
    "    match if cond then (a, consume b) else consume c end\n"
    "    | let x: Any iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAnyIsoToPairwiseIncompatibleTuple)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any iso): (Foo iso^, Foo iso^) ? =>\n"
    "    (consume x) as (Foo iso, Foo iso)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAnyIsoToRefValTuple)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any iso): (Foo ref, Foo val) ? =>\n"
    "    (consume x) as (Foo ref, Foo val)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAnyTrnToTwoTrnTuple)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(x: Any trn): (Foo trn^, Foo trn^) ? =>\n"
    "    (consume x) as (Foo trn, Foo trn)";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, BareLambdaRejectedAgainstAnyValInMatchType)
{
  const char* src =
    "class Foo\n"
    "interface Test\n"
    "  fun z(\n"
    "    bare_fn: @{(): None},\n"
    "    bare_tup: (@{(): None}, Bool),\n"
    "    bare_ref_tup: (Foo ref, @{(): None}),\n"
    "    bare_union: ((@{(): None}, Bool) | F32),\n"
    "    bare_ref_union: ((Foo ref, @{(): None}) | F32),\n"
    "    any_val: Any val)";

  TEST_COMPILE(src);

  errorframe_t errf = NULL;
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_fn"), type_of("any_val"), &errf, &opt));
  ASSERT_NE(errf, nullptr);
  errorframe_discard(&errf);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("any_val"), type_of("bare_fn"), NULL, &opt));

  errf = NULL;
  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_tup"), type_of("any_val"), &errf, &opt));
  ASSERT_NE(errf, nullptr);
  errorframe_discard(&errf);

  ASSERT_EQ(MATCHTYPE_REJECT,
    is_matchtype(type_of("bare_ref_tup"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("bare_union"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_matchtype(type_of("bare_ref_union"), type_of("any_val"), NULL, &opt));
}

TEST_F(MatchTypeTest, CanMatchCapabilitySafeTuplesAgainstEmptyInterfaces)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class \\nosupertype\\ NoSup\n"
    "struct PairStruct\n"
    "trait EmptyTrait\n"
    "class ImplEmptyTrait is EmptyTrait\n"
    "trait SomeTrait\n"
    "  fun m()\n"
    "interface SomeInterface\n"
    "  fun m()\n"
    "interface Empty\n"
    "interface EmptyA\n"
    "interface EmptyB\n"
    "type MyAnyRef is Any ref\n"
    "type MyAnyIsoAliased is MyAnyRef iso!\n"
    "type AliasedT[T] is T!\n"
    "type PairMixed[T] is (T!, Foo iso^)\n"
    "type NestedPairMixed[T] is PairMixed[T]\n"
    "primitive CheckAnyVal\n"
    "  fun eq(that: Any val): Bool => true\n"
    "trait OtherTrait\n"
    "  fun other()\n"
    "class SendGenericHolder[T: SomeTrait iso, X: (T & OtherTrait iso)]\n"
    "  fun as_aliased_tp_isect(x: (X! | NoSup)): X! ? =>\n"
    "    x as X!\n"
    "  fun as_aliased_isect(\n"
    "    x: ((SomeTrait iso! & OtherTrait iso!) | NoSup))\n"
    "    : (SomeTrait tag & OtherTrait tag) ?\n"
    "  =>\n"
    "    x as (SomeTrait iso! & OtherTrait iso!)\n"
    "class SelfAliasGenericHolder[T: SomeTrait ref]\n"
    "  fun as_self_aliased_tp(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "class DualGenericHolder[T: SomeTrait iso, U: OtherTrait tag]\n"
    "  fun as_mixed_tp_eph(x: (T! | U | NoSup)): (T! | U^) ? =>\n"
    "    (consume x) as (T! | U^)\n"
    "class GenericHolder[T: SomeTrait #any]\n"
    "  fun as_aliased_tp(x: (T! | NoSup)): T! ? =>\n"
    "    x as T!\n"
    "  fun as_aliased_tp_alias(x: (T! | NoSup)): T! ? =>\n"
    "    x as AliasedT[T]\n"
    "  fun as_aliased_tp_union(x: (T! | U32 | NoSup)): (T! | U32) ? =>\n"
    "    x as (T! | U32)\n"
    "  fun box as_this_aliased_tp(x: (this->T! | NoSup)): this->T! ? =>\n"
    "    x as this->T!\n"
    "  fun as_mixed_union_iso(x: (T! | Foo iso | NoSup)): (T! | Foo iso) ? =>\n"
    "    (consume x) as (T! | Foo iso)\n"
    "  fun as_mixed_union_iso_eph(x: (T! | Foo iso | NoSup))\n"
    "    : (T! | Foo iso^) ?\n"
    "  =>\n"
    "    (consume x) as (T! | Foo iso^)\n"
    "  fun as_mixed_pair_alias(x: ((T!, Foo iso) | NoSup))\n"
    "    : (T!, Foo iso^) ?\n"
    "  =>\n"
    "    (consume x) as NestedPairMixed[T]\n"
    "class ValGenericHolder[T: Any val]\n"
    "  fun match_val_tp_tuple(u: ((T, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class IsoGenericHolder[T: Any iso]\n"
    "  fun match_eph_tp_tuple(t: T) =>\n"
    "    match (consume t, true)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class BoxView\n"
    "  fun box consumed_tuple_this_iso(a: Foo iso, b: Bar iso)\n"
    "    : (this->Any iso^ | None)\n"
    "  =>\n"
    "    match (consume a, consume b)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box consumed_tuple_this_trn(a: Foo trn, b: Bar trn)\n"
    "    : (this->Any trn^ | None)\n"
    "  =>\n"
    "    match (consume a, consume b)\n"
    "    | let x: this->Any trn => consume x\n"
    "    end\n"
    "  fun box cast_this_aliased_any_iso(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : this->Any tag ?\n"
    "  =>\n"
    "    x as this->Any iso!\n"
    "primitive P\n"
    "  fun direct_val(t: (U8, Bool)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun direct_bool(b: Bool): Any val =>\n"
    "    match \\exhaustive\\ b\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun direct_bool_isect(b: Bool): (EmptyA val & EmptyB val) =>\n"
    "    match \\exhaustive\\ b\n"
    "    | let a: (EmptyA val & EmptyB val) => a\n"
    "    end\n"
    "  fun direct_tuple_bool_isect(t: (U8, Bool))\n"
    "    : (EmptyA val & EmptyB val)\n"
    "  =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: (EmptyA val & EmptyB val) => a\n"
    "    end\n"
    "  fun direct_empty(t: (U8, Bool)): Empty val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Empty val => a\n"
    "    end\n"
    "  fun direct_box(t: (Foo ref, Bar val)): Any box =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any box => a\n"
    "    end\n"
    "  fun direct_tag(t: (Foo ref, Bar val)): Any tag =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any tag => a\n"
    "    end\n"
    "  fun consumed_iso_as_val(a: Foo iso) =>\n"
    "    match (consume a, true)\n"
    "    | let x: Any val => None\n"
    "    end\n"
    "  fun consumed_trait_iso_as_val(a: SomeTrait iso) =>\n"
    "    match (consume a, true)\n"
    "    | let x: Any val => None\n"
    "    end\n"
    "  fun trait_val_tuple_as_val(t: (SomeTrait val, Bool)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let x: Any val => x\n"
    "    end\n"
    "  fun consumed_iface_trn_as_val(a: SomeInterface trn) =>\n"
    "    match (consume a, true)\n"
    "    | let x: Any val => None\n"
    "    end\n"
    "  fun aliased_trn_as_box(a: Foo trn) =>\n"
    "    match (a, true)\n"
    "    | let x: Any box => None\n"
    "    end\n"
    "  fun aliased_iso_as_tag(a: Foo iso) =>\n"
    "    match (a, true)\n"
    "    | let x: Any tag => None\n"
    "    end\n"
    "  fun consumed_iso_tuple(a: Foo iso, b: Bar iso): Any iso^ =>\n"
    "    match \\exhaustive\\ (consume a, consume b)\n"
    "    | let x: Any iso => consume x\n"
    "    end\n"
    "  fun consumed_trn_tuple(a: Foo trn, b: Bar trn): Any trn^ =>\n"
    "    match \\exhaustive\\ (consume a, consume b)\n"
    "    | let x: Any trn => consume x\n"
    "    end\n"
    "  fun nested_val(t: ((U8, Bool), String)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun tuple_of_union(t: ((U8 | String), Bool)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun empty_isect(t: (Empty val & Any val)): Any val =>\n"
    "    match \\exhaustive\\ t\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun union_with_nosup(x: ((U8, Bool) | NoSup val)): (Any val | None) =>\n"
    "    match x\n"
    "    | let a: Any val => a\n"
    "    end\n"
    "  fun cast_union_with_nosup(x: ((U8, Bool) | NoSup val)): Any val ? =>\n"
    "    x as Any val\n"
    "  fun cast_aliased_any_iso(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : Any tag ?\n"
    "  =>\n"
    "    x as Any iso!\n"
    "  fun cast_aliased_any_trn(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : Any box ?\n"
    "  =>\n"
    "    x as Any trn!\n"
    "  fun cast_cap_override_alias(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : Any tag ?\n"
    "  =>\n"
    "    x as MyAnyIsoAliased\n"
    "  fun cast_union_backfill(x: ((Foo ref, Bool) | F32 | NoSup val))\n"
    "    : (F32 | Any tag) ?\n"
    "  =>\n"
    "    x as (F32 | Any iso!)\n"
    "  fun cast_union_trailing(x: ((Foo ref, Bool) | F32 | NoSup val))\n"
    "    : (Any tag | F32) ?\n"
    "  =>\n"
    "    x as (Any iso! | F32)\n"
    "  fun cast_isect_aliased(x: ((Foo ref, Bool) | NoSup val))\n"
    "    : (EmptyA tag & EmptyB tag) ?\n"
    "  =>\n"
    "    x as (EmptyA tag & EmptyB iso!)\n"
    "  fun cast_tuple_in_union_aliased(x: ((Foo trn, Foo val) | NoSup val))\n"
    "    : ((Foo box, Foo val) | None) ?\n"
    "  =>\n"
    "    x as ((Foo trn!, Foo val) | None)\n"
    "  fun empty_trait_rejects_ref_tuple(\n"
    "    x: ((Foo ref, Bool) | ImplEmptyTrait val))\n"
    "  =>\n"
    "    match x\n"
    "    | let a: EmptyTrait val => None\n"
    "    end\n"
    "  fun value_pat_direct(t: (U8, Bool)) =>\n"
    "    match t\n"
    "    | CheckAnyVal => None\n"
    "    end\n"
    "  fun nosup_tuple_in_union(x: ((Foo ref, NoSup ref) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun struct_tuple_in_union(x: ((Foo ref, PairStruct ref) | F32)) =>\n"
    "    match x\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun as_tuple_with_any(x: ((Foo ref, Any val) | None))\n"
    "    : (Foo ref, Any val) ?\n"
    "  =>\n"
    "    x as (Foo ref, Any val)\n"
    "  fun as_tuple_widening_to_any(x: ((Foo ref, U8) | None))\n"
    "    : (Foo ref, Any val) ?\n"
    "  =>\n"
    "    x as (Foo ref, Any val)\n"
    "  fun as_any_iso_compat_iso_tag(x: Any iso): (Foo iso^, Bar tag) ? =>\n"
    "    (consume x) as (Foo iso^, Bar tag)\n"
    "  fun as_any_iso_compat_val_val(x: Any iso): (Foo val, Bar val) ? =>\n"
    "    (consume x) as (Foo val, Bar val)\n"
    "  fun as_any_iso_compat_dontcare(x: Any iso): Foo iso^ ? =>\n"
    "    (consume x) as (Foo iso^, _)\n"
    "  fun as_any_trn_compat_ref_ref(x: Any trn): (Foo ref, Bar ref) ? =>\n"
    "    (consume x) as (Foo ref, Bar ref)\n"
    "  fun non_ephemeral_val_and_consumed_iso(u: U8, a: Foo iso) =>\n"
    "    match (u, consume a)\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralTraitTupleAsAnyVal)
{
  const char* src =
    "trait SomeTrait\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(a: SomeTrait iso) =>\n"
    "    match (a, true)\n"
    "    | let x: Any val => None\n"
    "    end";

  const char* errs[] = {"this capture violates capabilities", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_eph_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "subcap were more ephemeral") != NULL)
      saw_eph_hint = true;
  }

  ASSERT_TRUE(saw_eph_hint);
}

TEST_F(MatchTypeTest, CantCaptureNonEphemeralInterfaceTrnTupleAsAnyVal)
{
  const char* src =
    "interface SomeInterface\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(u: ((SomeInterface trn, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureInterfaceRefTupleInUnionAsAnyVal)
{
  const char* src =
    "interface SomeInterface\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(u: ((SomeInterface ref, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureMixedEphemeralTraitIsoTupleAsAnyIso)
{
  const char* src =
    "trait SomeTrait\n"
    "  fun m()\n"
    "primitive P\n"
    "  fun f(a: SomeTrait iso, b: SomeTrait iso) =>\n"
    "    match (a, consume b)\n"
    "    | let x: Any iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNestedTupleFollowedByNonEphemeralIsoAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f(a: Foo iso) =>\n"
    "    match ((U8(1), true), a)\n"
    "    | let x: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, StandaloneNosupTupleVsAnyValReportsElementRejectFrame)
{
  const char* src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(t: (Foo ref, NoSup ref)) =>\n"
    "    match t\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_elem_reject = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "the element NoSup ref cannot match Any val") != NULL)
      saw_elem_reject = true;
  }

  ASSERT_TRUE(saw_elem_reject);
}

TEST_F(MatchTypeTest, CantAsCastAnyTagToTupleWithStruct)
{
  const char* src =
    "class Foo\n"
    "struct PairStruct\n"
    "primitive P\n"
    "  fun f(x: Any tag): (Foo ref, PairStruct ref) ? =>\n"
    "    x as (Foo ref, PairStruct ref)";

  TEST_ERRORS_1(src, "since a struct lacks a type descriptor");
}

TEST_F(MatchTypeTest, AsErrorsNameTheTypesTheWayMatchDoes)
{
  // The match type is the type of the expression, and the pattern type is the
  // type that it's cast to.
  const char* cap_src =
    "class A\n"
    "primitive P\n"
    "  fun f(x: (A ref | None)): A val ? =>\n"
    "    x as A val\n";

  const char* cap_errs[] = {"this capture violates capabilities", NULL};
  const char* cap_frame[] = {
    "match type: (A ref | None val)",
    "pattern type: A val",
    "matching A ref with A val could violate capabilities",
    "matching (A ref | None val) with A val could violate capabilities",
    NULL
  };
  const char** cap_frames[] = {cap_frame, NULL};
  DO(test_expected_error_frames(cap_src, "expr", cap_errs, cap_frames));

  TearDown();
  SetUp();

  const char* struct_src =
    "struct S\n"
    "primitive P\n"
    "  fun f(x: Any ref): S ref ? =>\n"
    "    x as S ref\n";

  const char* struct_errs[] = {"since a struct lacks a type descriptor", NULL};
  const char* struct_frame[] = {
    "a struct cannot be part of a union type. match type: Any ref",
    "pattern type: S ref",
    "Any ref cannot match S ref: the pattern type is a struct",
    "since a struct has no type descriptor",
    NULL
  };
  const char** struct_frames[] = {struct_frame, NULL};
  DO(test_expected_error_frames(struct_src, "expr", struct_errs,
    struct_frames));
}

TEST_F(MatchTypeTest, CantCapturePartiallyEphemeralTupleAsThisArrowAnyIso)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Box\n"
    "  fun box steal_ref(a: Foo ref, b: Bar iso): (this->Any iso^ | None) =>\n"
    "    match (a, consume b)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box steal_iso(a: Foo iso, b: Bar iso): (this->Any iso^ | None) =>\n"
    "    match (a, consume b)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box steal_slot1(a: Foo iso, b: Bar iso)\n"
    "    : (this->Any iso^ | None)\n"
    "  =>\n"
    "    match (consume a, b)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end\n"
    "  fun box steal_nested(a: Foo iso, b: Bar iso, c: Bar iso)\n"
    "    : (this->Any iso^ | None)\n"
    "  =>\n"
    "    match ((a, consume b), consume c)\n"
    "    | let x: this->Any iso => consume x\n"
    "    end";

  const char* errs[] = {
    "this capture is unsound",
    "this capture is unsound",
    "this capture is unsound",
    "this capture is unsound",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantCapturePartiallyEphemeralTupleAsThisArrowAnyTrn)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Box\n"
    "  fun box steal(a: Foo trn, b: Bar trn): (this->Any trn^ | None) =>\n"
    "    match (a, consume b)\n"
    "    | let x: this->Any trn => consume x\n"
    "    end";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(MatchTypeTest, CantAsCastAliasedAnyIsoToForgeAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "primitive P\n"
    "  fun via_iso(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as Any iso!\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_trn(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as Any trn!\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantAsCastAliasedTupleToForgeIncompatibleRefs)
{
  const char* src =
    "trait Mut\n"
    "  fun ref m()\n"
    "class Foo is Mut\n"
    "  fun ref m() => None\n"
    "primitive P\n"
    "  fun via_trn(a: Any iso) ? =>\n"
    "    match (consume a) as (Foo trn!, Foo val)\n"
    "    | (let m: Mut ref, let v: Foo val) => None\n"
    "    end\n"
    "  fun via_iso(a: Any iso) ? =>\n"
    "    match (consume a) as (Foo iso!, Foo iso!)\n"
    "    | (let m: Mut ref, let v: Foo val) => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantAsCastTypeAliasOfAnyIsoAliasedToForgeAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "type AliasedAnyIso is Any iso!\n"
    "primitive P\n"
    "  fun f(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as AliasedAnyIso\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantAsCastAliasedTypeParamToUnaliased)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "trait SomeTrait\n"
    "  fun m()\n"
    "trait OtherTrait\n"
    "  fun other()\n"
    "type AliasedT[T] is T!\n"
    "class SendC[T: SomeTrait iso, X: (T & OtherTrait iso)]\n"
    "  fun forge_isect(x: (X! | NoSup)): X ? =>\n"
    "    x as X!\n"
    "class TrnC[T: SomeTrait trn]\n"
    "  fun forge_trn(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "class SendCapC[T: SomeTrait #send]\n"
    "  fun forge_send(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "class C[T: SomeTrait #any]\n"
    "  fun forge(x: (T! | NoSup)): T ? =>\n"
    "    x as T!\n"
    "  fun forge_alias(x: (T! | NoSup)): T ? =>\n"
    "    x as AliasedT[T]\n"
    "  fun forge_union(x: (T! | U32 | NoSup)): (T | U32) ? =>\n"
    "    x as (T! | U32)\n"
    "  fun box forge_arrow(x: (this->T! | NoSup)): this->T ? =>\n"
    "    x as this->T!";

  const char* errs[] = {
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    "function body isn't the result type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantAsCastCompoundAliasedNominalsToForgeAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "class Foo\n"
    "interface EmptyA\n"
    "interface EmptyB\n"
    "type MyAnyRef is Any ref\n"
    "type MyAnyIsoAliased is MyAnyRef iso!\n"
    "class Box\n"
    "  fun box via_arrow(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as this->Any iso!\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "primitive P\n"
    "  fun via_union_backfill(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as (F32 | Any iso!)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_union_trailing(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as (Any iso! | F32)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_isect(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as (EmptyA tag & EmptyB iso!)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_cap_override_alias(u: ((Foo ref, Bool) | NoSup val)) ? =>\n"
    "    match u as MyAnyIsoAliased\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_tuple_in_union(u: ((Foo trn, Foo val) | NoSup val)) ? =>\n"
    "    match u as ((Foo trn!, Foo val) | None)\n"
    "    | (let m: Foo ref, let v: Foo val) => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, CantCaptureUnconstrainedGenericUnionWithTupleAsT)
{
  const char* src =
    "class Container[T: Any #any]\n"
    "  fun pick(): (T^ | (T^, U32)) ? => error\n"
    "  fun take() ? =>\n"
    "    match pick()?\n"
    "    | let v: T => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(MatchTypeTest, CantCaptureNonNominalTupleElementsInUnionAsAnyVal)
{
  const char* src =
    "class Foo\n"
    "trait Tr\n"
    "type RefFoo is Foo ref\n"
    "class ReadHolder[T: Any #read]\n"
    "  fun f(u: ((T, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class IsoHolder[T: Any iso]\n"
    "  fun f(t: T) =>\n"
    "    match (t, true)\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "class BoxHolder\n"
    "  fun box f(u: ((this->Foo, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "primitive P\n"
    "  fun via_alias(u: ((RefFoo, Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end\n"
    "  fun via_isect(u: (((Tr ref & Any ref), Bool) | F32)) =>\n"
    "    match u\n"
    "    | let a: Any val => None\n"
    "    end";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, ExhaustiveBoolAgainstNonSupertypeFails)
{
  const char* src =
    "interface EmptyA\n"
    "interface HasX\n"
    "  fun x(): U8\n"
    "class Foo is HasX\n"
    "  fun x(): U8 => 0\n"
    "primitive P\n"
    "  fun against_iface(x: (Bool | Foo val)) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | let a: HasX val => None\n"
    "    end\n"
    "  fun against_isect(x: (Bool | Foo val)) =>\n"
    "    match \\exhaustive\\ x\n"
    "    | let a: (EmptyA val & HasX val) => None\n"
    "    end";

  const char* errs[] = {
    "match marked \\exhaustive\\ is not exhaustive",
    "match marked \\exhaustive\\ is not exhaustive",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(MatchTypeTest, DirectTupleVsEmptyTraitReportsRejectHint)
{
  const char* src =
    "trait EmptyTrait\n"
    "primitive P\n"
    "  fun f(t: (U8, Bool)) =>\n"
    "    match t\n"
    "    | let a: EmptyTrait val => None\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(e, nullptr);
  bool saw_hint = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "pattern type were an empty interface") != NULL)
      saw_hint = true;
  }

  ASSERT_TRUE(saw_hint);
}

TEST_F(MatchTypeTest, TupleOfUnionWithNosupRejectedByLayoutCheckAgainstAnyVal)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "primitive P\n"
    "  fun f(t: ((U8 | NoSup val), Bool)) =>\n"
    "    match t\n"
    "    | let a: Any val => None\n"
    "    end";

  TEST_ERRORS_1(src,
    "the compiler can't yet match a whole tuple against a type");
}

TEST_F(MatchTypeTest, ExtractableIgnoresWeakerTupleNextToAnyUnionMember)
{
  const char* src =
    "class Foo\n"
    "interface Test\n"
    "  fun z(\n"
    "    top_u: ((Foo tag, Bool) | Any val),\n"
    "    any_val: Any val,\n"
    "    nested_u: (((Foo tag, Bool), U8) | (Any val, U8)),\n"
    "    any_val_dc: (Any val, U8))";

  TEST_COMPILE(src);

  ast_t* any_val_dc = type_of("any_val_dc");
  ast_t* dc_slot = ast_childidx(any_val_dc, 1);
  REPLACE(&dc_slot, NODE(TK_DONTCARETYPE));

  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("top_u"), type_of("any_val"), NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("top_u"), type_of("any_val"), &opt));
  ASSERT_EQ(MATCHTYPE_DENY_CAP,
    is_matchtype(type_of("nested_u"), any_val_dc, NULL, &opt));
  ASSERT_EQ(MATCHTYPE_ACCEPT,
    is_extractable(type_of("nested_u"), any_val_dc, &opt));
}

// A pattern type that is iso^ or trn^ for some type arguments is rejected, as
// the reified iso^ or trn^ pattern type is.
TEST_F(MatchTypeTest, EphemeralCaptureOfSendTypeParam)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame[] = {
    "match type: T #send ^",
    "pattern type: T #send ^",
    "the pattern type, or an element of it, is iso^ or trn^ for some type "
    "arguments or receiver, and a pattern can't have such a type",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// A pattern type that is iso^ or trn^ itself gets no note about type
// arguments.
TEST_F(MatchTypeTest, EphemeralCaptureOfIsoHasNoTypeParamNote)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f(x: Inner iso): String =>\n"
    "    match consume x\n"
    "    | let y: Inner iso^ => \"matched\"\n"
    "    end";

  const char* errs[] = {"this pattern can never match", NULL};
  const char* frame[] = {
    "match type: Inner iso^",
    "pattern type: Inner iso^",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(MatchTypeTest, EphemeralCaptureMaybeUniqueForms)
{
  const char* src =
    "class Inner\n"
    "type Eph[X] is X^\n"
    "class C[A: Inner #send]\n"
    "  fun box this_arrow(x: A): String =>\n"
    "    match consume x\n"
    "    | let y: this->A^ => \"matched\"\n"
    "    end\n"
    "primitive P\n"
    "  fun any[T: Inner #any](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun tuple[T: Inner #send](x: (T, U8)): String =>\n"
    "    match consume x\n"
    "    | (let y: T^, let z: U8) => \"matched\"\n"
    "    end\n"
    "  fun union[T: Inner #send](x: (T | None)): String =>\n"
    "    match consume x\n"
    "    | let y: (T^ | None) => \"matched\"\n"
    "    end\n"
    "  fun alias[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: Eph[T] => \"matched\"\n"
    "    end\n"
    "  fun dontcare[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let _: T^ => \"matched\"\n"
    "    end\n"
    "  fun bound[A: Inner #send, T: A](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: ref->T^ => \"matched\"\n"
    "    end\n"
    "  fun iso_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: iso->T^ => \"matched\"\n"
    "    end\n"
    "  fun trn_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: trn->T^ => \"matched\"\n"
    "    end\n"
    "  fun alias_left[B: Any #alias, T: Inner #send](x: (T | None))\n"
    "  : String =>\n"
    "    match consume x\n"
    "    | let y: (B->T^ | None) => \"matched\"\n"
    "    else\n"
    "      \"no\"\n"
    "    end\n"
    "  fun narrowed[T: Inner #any](x: T): String =>\n"
    "    iftype T <: Inner #send then\n"
    "      match consume x\n"
    "      | let y: T^ => \"matched\"\n"
    "      end\n"
    "    else \"no\" end";

  const char* msg = "this pattern can never match";
  const char* errs[] =
    {msg, msg, msg, msg, msg, msg, msg, msg, msg, msg, msg, msg, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A value pattern's type is the type of its eq() parameter.
TEST_F(MatchTypeTest, EphemeralValuePatternOfSendTypeParam)
{
  const char* src =
    "class Inner\n"
    "class Matcher[A: Inner #send]\n"
    "  fun eq(that: A^): Bool => true\n"
    "primitive P\n"
    "  fun f[A: Inner #send](m: Matcher[A] box, x: A): String =>\n"
    "    match consume x\n"
    "    | m => \"matched\"\n"
    "    else\n"
    "      \"no\"\n"
    "    end";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(MatchTypeTest, EphemeralCaptureNeverUniqueCompiles)
{
  const char* src =
    "class Inner\n"
    "type Eph[X] is X^\n"
    "class C[A: Inner #read]\n"
    "  fun box this_arrow(x: A): String =>\n"
    "    match x\n"
    "    | let y: this->A^ => \"matched\"\n"
    "    else\n"
    "      \"no\"\n"
    "    end\n"
    "primitive P\n"
    "  fun read[T: Inner #read](x: T): String =>\n"
    "    match x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun share[T: Inner #share](x: T): String =>\n"
    "    match x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun alias_cap[T: Inner #alias](x: T): String =>\n"
    "    match x\n"
    "    | let y: T^ => \"matched\"\n"
    "    end\n"
    "  fun box_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: box->T^ => \"matched\"\n"
    "    end\n"
    "  fun val_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: val->T^ => \"matched\"\n"
    "    end\n"
    "  fun this_arrow[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: this->T^ => \"matched\"\n"
    "    end\n"
    "  fun ref_share[T: Inner #share](x: T): String =>\n"
    "    match x\n"
    "    | let y: ref->T^ => \"matched\"\n"
    "    end\n"
    "  fun ref_read[T: Inner #read](x: T): String =>\n"
    "    match x\n"
    "    | let y: ref->T^ => \"matched\"\n"
    "    end\n"
    "  fun alias_left[B: Any #alias, T: Inner #share](x: (Inner val | None))\n"
    "  : String =>\n"
    "    match x\n"
    "    | let y: (B->T^ | None) => \"matched\"\n"
    "    else\n"
    "      \"no\"\n"
    "    end\n"
    "  fun share_left[B: Any #share, T: Inner #send](x: (Inner val | None))\n"
    "  : String =>\n"
    "    match x\n"
    "    | let y: (B->T^ | None) => \"matched\"\n"
    "    else\n"
    "      \"no\"\n"
    "    end\n"
    "  fun aliased[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: Eph[T!] => \"matched\"\n"
    "    end\n"
    "  fun plain[T: Inner #send](x: T): String =>\n"
    "    match consume x\n"
    "    | let y: T => \"matched\"\n"
    "    end\n"
    "  fun cast[T: Inner #send](x: (T | None)): T^ ? =>\n"
    "    (consume x) as T^";

  TEST_COMPILE(src);
}
