#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

// An earlier case of a match on an ephemeral operand can expose the operand
// and fall through to a later case. What the later case binds must be able to
// alias what the earlier case exposed. See ponylang/ponyc#7366.

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

static const char* const conflict = "these capabilities can't alias one object";

// C and D are distinct runtime types. Steal and Keep stand for guards that
// can keep their argument: the check treats every capture a guard references
// as exposed.
static const char* const prelude =
  "class C\n"
  "  new iso create() => None\n"
  "class D\n"
  "  new iso create() => None\n"
  "primitive Steal\n"
  "  fun apply(x: Any tag): Bool => false\n"
  "primitive Keep\n"
  "  fun apply(x: C ref): Bool => false\n";

class MatchFallthroughTest : public PassTest
{};

static std::string with_prelude(const char* src)
{
  return std::string(prelude) + src;
}

TEST_F(MatchFallthroughTest, GuardExposesRefThenIsoCapture)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let r: C ref if Keep(r) => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, GuardExposesBoxThenIsoCapture)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let b: C box if Steal(b) => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TrnOperandGuardExposesTrnThenTrn)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C trn) =>\n"
    "    match consume c\n"
    "    | let a: C trn if Steal(a) => None\n"
    "    | let b: C trn => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TrnOperandGuardExposesRefThenVal)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C trn) =>\n"
    "    match consume c\n"
    "    | let a: C ref if Keep(a) => None\n"
    "    | let b: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TupleElementExposureThenElementUse)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match (consume c, U8(0))\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | (let i: C iso, _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, NestedTupleElementExposure)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match ((consume c, U8(0)), true)\n"
    "    | ((let b: C box, _), _) if Steal(b) => None\n"
    "    | ((let i: C iso, _), _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, AliasedTupleCaptureAfterElementExposure)
{
  std::string src = with_prelude(
    "type Pair is (C iso, U8)\n"
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match (consume c, U8(0))\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | let p: Pair => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, AnyIsoOperandTupleExposureThenWholeCapture)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let b: C box, let n: U8) if Steal(b) => None\n"
    "    | let y: Any iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, AnyIsoOperandSiblingElements)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | (_, let i: C iso) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ValuePatternExposesBoxThenIsoCapture)
{
  std::string src = with_prelude(
    "class Probe\n"
    "  fun eq(that: C box): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | Probe => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ValueExposureDifferingOnlyAfterIt)
{
  // Elements after the value pattern aren't checked before it runs.
  std::string src = with_prelude(
    "class Probe\n"
    "  fun eq(that: C box): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C iso, b: Bool) =>\n"
    "    match (consume c, b)\n"
    "    | (Probe, true) => None\n"
    "    | (let i: C iso, false) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, GuardExposesThroughLambda)
{
  std::string src = with_prelude(
    "primitive Run\n"
    "  fun apply(f: {(): Bool} box): Bool => f()\n"
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let r: C ref if Run({()(r): Bool => Steal(r)}) => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TypeParamGuardExposesTThenT)
{
  // T can be iso, and two iso references can't share an object.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[T: Any #send](t: T) =>\n"
    "    match consume t\n"
    "    | let a: T if Steal(a) => None\n"
    "    | let b: T => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, PrimitiveValueThenIsoCapture)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: (C iso | None)) =>\n"
    "    match consume c\n"
    "    | None => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, GuardExposesTagThenIsoCapture)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let t: C tag if Steal(t) => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, BoolElementsSeparateCases)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso, b: Bool) =>\n"
    "    match (consume c, b)\n"
    "    | (let r: C box, true) if Steal(r) => None\n"
    "    | (let i: C iso, false) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, DistinctTypesSeparateCases)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: (C iso | D iso)) =>\n"
    "    match consume x\n"
    "    | let r: C box if Steal(r) => None\n"
    "    | let i: D iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, ExposureAtNonEphemeralElement)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match (consume c, U8(0))\n"
    "    | (_, let n: U8) if Steal(n) => None\n"
    "    | (let i: C iso, _) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, OperandAlternativesSeparateCases)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: ((C iso, U8) | (D iso, Bool))) =>\n"
    "    match consume x\n"
    "    | (let r: C box, _) if Steal(r) => None\n"
    "    | (let y: Any iso, let t: Bool) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, TypeParamViewpointIsCheckedPerInstantiation)
{
  // box->T is tag, val or tag when T is iso, val or tag, each of which can
  // alias T.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[T: Any #send](t: T) =>\n"
    "    match consume t\n"
    "    | let a: box->T if Steal(a) => None\n"
    "    | let b: T => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, UnionCaptureMembersComparedPerRuntimeType)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: (C iso | D iso)) =>\n"
    "    match consume x\n"
    "    | let a: (C box | D ref) if Steal(a) => None\n"
    "    | let b: (C val | D tag) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, NoGuardNoExposure)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: (C iso | D iso)) =>\n"
    "    match consume x\n"
    "    | let a: C iso => None\n"
    "    | let b: D iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, NonEphemeralOperand)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    match c\n"
    "    | let r: C ref if Keep(r) => None\n"
    "    | let b: C box => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, ValuePatternReferencesEarlierCapture)
{
  // The value pattern Probe(r) references r, so the first case exposes r as
  // ref.
  std::string src = with_prelude(
    "class Probe\n"
    "  new create(r: C ref) => None\n"
    "  fun eq(that: D box): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C iso, d: D val) =>\n"
    "    match (consume c, d)\n"
    "    | (let r: C ref, Probe(r)) => None\n"
    "    | (let i: C iso, _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ConflictWithNonAdjacentLaterCase)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: (C iso | D iso)) =>\n"
    "    match consume x\n"
    "    | let b: C box if Steal(b) => None\n"
    "    | let d: D iso => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, LaterValuePatternUsesOperand)
{
  // The later value pattern passes the operand to eq() as ref, which can't
  // alias the val that the first guard exposes.
  std::string src = with_prelude(
    "class Probe\n"
    "  fun eq(that: C ref): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C trn) =>\n"
    "    match consume c\n"
    "    | let v: C val if Steal(v) => None\n"
    "    | Probe => None\n"
    "    | let t: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, AliasedOperand)
{
  std::string src = with_prelude(
    "type Pair is (C iso, U8)\n"
    "primitive P\n"
    "  fun f(p: Pair) =>\n"
    "    match consume p\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | (let i: C iso, _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, NonEphemeralFailedCaseReportsOnlyItsOwnError)
{
  // The first case's capture is unsound on its own; that is the only error.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match c\n"
    "    | let r: C iso if Steal(r) => None\n"
    "    | let i: C tag => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), "this capture violates capabilities");
}

TEST_F(MatchFallthroughTest, PatternTypesSeparateCasesOnAnyOperand)
{
  // Only the patterns' types tell the cases apart; the operand is Any iso.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let r: C box if Steal(r) => None\n"
    "    | let i: D iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, ElementBeforeValuePatternSeparatesCases)
{
  std::string src = with_prelude(
    "class Probe\n"
    "  fun eq(that: C box): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C iso, b: Bool) =>\n"
    "    match (b, consume c)\n"
    "    | (true, Probe) => None\n"
    "    | (false, let i: C iso) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, DontCareCaptureIsNotAUse)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let b: C box if Steal(b) => None\n"
    "    | let _: C iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, AliasedUnionCaptureMembersComparedPerRuntimeType)
{
  std::string src = with_prelude(
    "type CD is (C tag | D ref)\n"
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let a: CD if Steal(a) => None\n"
    "    | let b: C iso => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, ThisViewpointIsCheckedPerReceiver)
{
  // this->C box and this->C ref are box and ref, val and val, or box and box.
  std::string src = with_prelude(
    "class H\n"
    "  fun box f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let a: this->C box if Steal(a) => None\n"
    "    | let b: this->C ref => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, FailedGuardSuppressesFallthroughCheck)
{
  // The guard is a type error, so the later conflict isn't reported on top.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let r: C ref if Steal(r, r) => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), "too many arguments");
}

TEST_F(MatchFallthroughTest, WholeTupleCaptureAfterDontCareElement)
{
  // The earlier case's tuple type holds _, which reachability once passed to
  // is_matchtype as an operand and crashed debug builds.
  std::string src = with_prelude(
    "type Pair is (C box, U8)\n"
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match (consume c, U8(0))\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | let t: Pair => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, ValueExposureThenWholeTupleCapture)
{
  // Elements after the value pattern are unchecked, so (c, 5) reaches both.
  std::string src = with_prelude(
    "type Pair is (C iso, (D val | U8))\n"
    "class Probe\n"
    "  fun eq(that: C box): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C iso, x: (D val | U8)) =>\n"
    "    match (consume c, x)\n"
    "    | (Probe, let d: D val) => None\n"
    "    | let t: Pair => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, WholeTupleExposureThenValuePattern)
{
  std::string src = with_prelude(
    "type Pair is (C ref, (D val | U8))\n"
    "class Probe\n"
    "  fun eq(that: C val): Bool => false\n"
    "primitive P\n"
    "  fun f(c: C trn, x: (D val | U8)) =>\n"
    "    match (consume c, x)\n"
    "    | let t: Pair if Steal(t) => None\n"
    "    | (Probe, let d: D val) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, NestedUnionInTupleCaptureComparedPerMember)
{
  // For a D, only the D tag member applies, and tag can alias iso.
  std::string src = with_prelude(
    "type CDPair is ((C box | D tag), U8)\n"
    "primitive P\n"
    "  fun f(x: (C iso | D iso)) =>\n"
    "    match (consume x, U8(0))\n"
    "    | let t: CDPair if Steal(t) => None\n"
    "    | (let d: D iso, _) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, NonBoolGuardSuppressesFallthroughCheck)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(c: C iso) =>\n"
    "    match consume c\n"
    "    | let r: C ref if (Steal(r); U8(0)) => None\n"
    "    | let i: C iso => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), "guard must be a boolean expression");
}

TEST_F(MatchFallthroughTest, MixedIsectOperandRejected)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: ((C iso, C iso) & Any iso)) =>\n"
    "    match consume x\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | (_, let i: C iso) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(),
    "(C iso, C iso) is a tuple type, so it can't be a member of an "
    "intersection type: only traits and interfaces can");
}

TEST_F(MatchFallthroughTest, EmptyIsectOperandSameElement)
{
  // A tuple can be an (Any iso & E iso). Both cases use element 0.
  std::string src = with_prelude(
    "interface E\n"
    "primitive P\n"
    "  fun f(x: (Any iso & E iso)) =>\n"
    "    match consume x\n"
    "    | (let b: C box, _) if Steal(b) => None\n"
    "    | (let i: C iso, _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, EmptyIsectTrnOperandSiblingElements)
{
  // The operand doesn't show that its elements are two objects.
  std::string src = with_prelude(
    "interface E\n"
    "primitive P\n"
    "  fun f(x: (Any trn & E trn)) =>\n"
    "    match consume x\n"
    "    | (let r: C ref, _) if Steal(r) => None\n"
    "    | (_, let v: C val) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TupleOperandEmptyIsectElement)
{
  // Element 1 is an (Any iso & E iso), whose own elements can be one object.
  std::string src = with_prelude(
    "interface E\n"
    "primitive P\n"
    "  fun f(x: (C iso, (Any iso & E iso))) =>\n"
    "    match consume x\n"
    "    | (_, (let b: C box, _)) if Steal(b) => None\n"
    "    | (_, (_, let i: C iso)) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, IsectInTupleOperandSiblingElements)
{
  // The tuple's elements are two objects, so the cases use different objects.
  std::string src = with_prelude(
    "trait T1\n"
    "trait T2\n"
    "primitive P\n"
    "  fun f(x: ((T1 iso & T2 iso), D iso)) =>\n"
    "    match consume x\n"
    "    | (let b: T1 box, _) if Steal(b) => None\n"
    "    | (_, let i: D iso) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, AnyCaseDisjointFromNosupertypeTupleAlternative)
{
  // A tuple containing a \nosupertype\ element cannot match Any at runtime,
  // so an earlier Any box case cannot expose an ephemeral (C iso, NoSup val)
  // alternative.
  std::string src = with_prelude(
    "class \\nosupertype\\ NoSup\n"
    "  new create() => None\n"
    "trait HasId\n"
    "class H is HasId\n"
    "  new create() => None\n"
    "type TopAlias is Any box\n"
    "primitive CheckAny\n"
    "  fun eq(that: Any box): Bool => false\n"
    "primitive Hold\n"
    "  fun apply[T](x: T!): Bool => false\n"
    "class P\n"
    "  fun eq_case(x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | CheckAny => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end\n"
    "  fun guard_case(x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: Any box if Steal(a) => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end\n"
    "  fun nested_case(x: (U32 | ((C iso, NoSup val), U32))) =>\n"
    "    match consume x\n"
    "    | CheckAny => None\n"
    "    | ((let c: C iso, let n: NoSup val), let u: U32) => None\n"
    "    end\n"
    "  fun generic_case[A: Any box](x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end\n"
    "  fun alias_param_case[A: TopAlias](x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end\n"
    "  fun union_param_case[A: (Any box | String)](\n"
    "    x: (U32 | (C iso, NoSup val)))\n"
    "  =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end\n"
    "  fun isect_case(x: (H | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: (TopAlias & HasId box) if Steal(a) => None\n"
    "    | let p: ((C iso, NoSup val) | None) => None\n"
    "    end\n"
    "  fun box arrow_case(x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: this->TopAlias if Steal(a) => None\n"
    "    | let p: ((C iso, NoSup val) | None) => None\n"
    "    end\n"
    "  fun tuple_case(x: ((U32, U32) | ((C iso, NoSup val), U32))) =>\n"
    "    match consume x\n"
    "    | let a: ((Any box, U32) | None)\n"
    "      if Hold[((Any box, U32) | None)](a) => None\n"
    "    | let p: (((C iso, NoSup val), U32) | None) => None\n"
    "    end\n"
    "  fun tuple_arity_case(x: ((U32, U32) | (C iso, NoSup val, U32))) =>\n"
    "    match consume x\n"
    "    | let a: ((Any box, U32) | None)\n"
    "      if Hold[((Any box, U32) | None)](a) => None\n"
    "    | let p: ((C iso, NoSup val, U32) | None) => None\n"
    "    end\n"
    "  fun generic_whole_tuple_case[A: Any box](\n"
    "    x: (U32 | (C iso, NoSup val)))\n"
    "  =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | let p: ((C iso, NoSup val) | None) => None\n"
    "    end\n"
    "  fun reverse_param_case[A: Any iso](x: (C iso | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let p: ((C box, NoSup val) | None)\n"
    "      if Hold[((C box, NoSup val) | None)](p) => None\n"
    "    | let a: A => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, AnyEqCaseConflictsWithCompatibleTupleAlternative)
{
  std::string src = with_prelude(
    "primitive CheckAny\n"
    "  fun eq(that: Any box): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (U32 | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | CheckAny => None\n"
    "    | (let c: C iso, let u: U32) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, AnyGuardCaseConflictsWithCompatibleTuple)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: (U32 | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: Any box if Steal(a) => None\n"
    "    | (let c: C iso, let u: U32) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, AnyEqCaseConflictsWithNestedCompatibleTuple)
{
  std::string src = with_prelude(
    "primitive CheckAny\n"
    "  fun eq(that: Any box): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (U32 | ((C iso, U32), U32))) =>\n"
    "    match consume x\n"
    "    | CheckAny => None\n"
    "    | ((let c: C iso, let u1: U32), let u2: U32) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ConstrainedTypeParamConflictsWithCompatibleTuple)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[A: Any box](x: (U32 | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | (let c: C iso, let u: U32) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, UnconstrainedTypeParamConflictsWithNosupTuple)
{
  std::string src = with_prelude(
    "class \\nosupertype\\ NoSup\n"
    "  new create() => None\n"
    "primitive Hold\n"
    "  fun apply[T](x: T!): Bool => false\n"
    "primitive P\n"
    "  fun f[A](x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: A! if Hold[A](a) => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, UnionWithOverlappingNosupertypeTupleConflicts)
{
  std::string src = with_prelude(
    "class \\nosupertype\\ NoSup\n"
    "  new create() => None\n"
    "primitive Hold\n"
    "  fun apply[T](x: T!): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (U32 | (C iso, NoSup val))) =>\n"
    "    match consume x\n"
    "    | let a: (Any box | (C box, NoSup val))\n"
    "      if Hold[(Any box | (C box, NoSup val))](a) => None\n"
    "    | (let c: C iso, let n: NoSup val) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, UnionParamConflictsWithCompatibleTuple)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[A: (Any box | String)](x: (U32 | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | (let c: C iso, let u: U32) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, WholeTuplePairConflictsWithCompatibleTuple)
{
  std::string src = with_prelude(
    "primitive Hold\n"
    "  fun apply[T](x: T!): Bool => false\n"
    "primitive P\n"
    "  fun f(x: ((U32, U32) | ((C iso, U32), U32))) =>\n"
    "    match consume x\n"
    "    | let a: ((Any box, U32) | None)\n"
    "      if Hold[((Any box, U32) | None)](a) => None\n"
    "    | let p: (((C iso, U32), U32) | None) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TwoTypeParamsConflictOnSharedRuntimeType)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[A: Any box, B: Any iso](x: C iso) =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | let b: B => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ReverseParamCaseConflictsWithCompatibleTuple)
{
  std::string src = with_prelude(
    "primitive Hold\n"
    "  fun apply[T](x: T!): Bool => false\n"
    "primitive P\n"
    "  fun f[A: Any iso](x: (C iso | (C iso, D iso))) =>\n"
    "    match consume x\n"
    "    | let p: ((C box, D box) | None)\n"
    "      if Hold[((C box, D box) | None)](p) => None\n"
    "    | let a: A => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowIsoLeftRefParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun f[A: C ref](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowTrnLeftRefParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun f[A: C ref](o: Outer[A] trn) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowIsoLeftTrnParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C trn]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "primitive P\n"
    "  fun f[A: C trn](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowIsoLeftIsoParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C iso]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "primitive P\n"
    "  fun f[A: C iso](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest,
  ArrowIsoLeftUnionParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: (C ref | None)]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun f[A: (C ref | None)](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowTrnLeftTrnParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C trn]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "primitive P\n"
    "  fun f[A: C trn](o: Outer[A] trn) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowTrnLeftIsoParamGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C iso]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "primitive P\n"
    "  fun f[A: C iso](o: Outer[A] trn) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest,
  ArrowTypeParamLeftIsoGuardExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun f[T: Outer[A] iso, A: C ref](o: T) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowUnionFieldIsoLeftRefParamRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C ref]\n"
    "  var inner: (A | None)\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun f[A: C ref](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowIsoLeftRefParamThisArrowCaptureRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "class Checker\n"
    "  fun box f[A: C ref](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: this->C ref if Steal(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowNestedIsoLeftTrnMidRefParamRejected)
{
  std::string src = with_prelude(
    "class Mid[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "class Top[M: Mid[A] trn, A: C ref]\n"
    "  var mid: M\n"
    "  new create(m: M) => mid = consume m\n"
    "primitive P\n"
    "  fun f[M: Mid[A] trn, A: C ref](t: Top[M, A] iso) =>\n"
    "    match (consume t).mid.inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowNestedTrnLeftTrnMidRefParamRejected)
{
  std::string src = with_prelude(
    "class Mid[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "class Top[M: Mid[A] trn, A: C ref]\n"
    "  var mid: M\n"
    "  new create(m: M) => mid = consume m\n"
    "primitive P\n"
    "  fun f[M: Mid[A] trn, A: C ref](t: Top[M, A] trn) =>\n"
    "    match (consume t).mid.inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowTupleFieldIsoLeftRefParamRejected)
{
  std::string src = with_prelude(
    "class Outer[A: C ref]\n"
    "  var pair: (A, U8)\n"
    "  new create(a: A) => pair = (a, 1)\n"
    "primitive P\n"
    "  fun f[A: C ref](o: Outer[A] iso) =>\n"
    "    match (consume o).pair\n"
    "    | (let x: C ref, _) if Keep(x) => None\n"
    "    | (let y: C val, _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowTypeAliasTupleFieldIsoLeftRefParamRejected)
{
  std::string src = with_prelude(
    "type Pair[A] is (A, U8)\n"
    "class Outer[A: C ref]\n"
    "  var pair: Pair[A]\n"
    "  new create(a: A) => pair = (a, 1)\n"
    "primitive P\n"
    "  fun f[A: C ref](o: Outer[A] iso) =>\n"
    "    match (consume o).pair\n"
    "    | (let x: C ref, _) if Keep(x) => None\n"
    "    | (let y: C val, _) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest,
  ArrowIsoLeftValuePatternEqExposesRefThenValRejected)
{
  std::string src = with_prelude(
    "primitive Needle\n"
    "  fun eq(that: C ref): Bool => false\n"
    "class Outer[A: C ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "primitive P\n"
    "  fun f[A: C ref](o: Outer[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | Needle => None\n"
    "    | let y: C val => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowThisLeftEphemeralIsoRightParamRejected)
{
  std::string src = with_prelude(
    "class Holder[A: C iso]\n"
    "  fun box get(a: A): this->A^ => consume a\n"
    "  fun box f(a: A) =>\n"
    "    match get(consume a)\n"
    "    | let x: this->A if Steal(x) => None\n"
    "    | let y: this->A => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ArrowNonConflictingAndNonEphemeralControlsCompile)
{
  std::string src = with_prelude(
    "class OuterRef[A: C ref]\n"
    "  var inner: A\n"
    "  var pair: (A, A)\n"
    "  new create(a: A) =>\n"
    "    inner = a\n"
    "    pair = (a, a)\n"
    "class OuterVal[A: C val]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "class OuterBox[A: C box]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "class OuterIso[A: C iso]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "primitive P\n"
    "  fun compatible_box_then_val[A: C ref](o: OuterRef[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C box if Steal(x) => None\n"
    "    | let y: C val => None\n"
    "    end\n"
    "  fun compatible_ref_then_ref[A: C ref](o: OuterRef[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if Keep(x) => None\n"
    "    | let y: C ref => None\n"
    "    end\n"
    "  fun unreferenced_guard_capture[A: C ref](o: OuterRef[A] iso,\n"
    "    cond: Bool)\n"
    "  =>\n"
    "    match (consume o).inner\n"
    "    | let x: C ref if cond => None\n"
    "    | let y: C val => None\n"
    "    end\n"
    "  fun val_param_through_iso_left[A: C val](o: OuterVal[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C box if Steal(x) => None\n"
    "    | let y: C val => None\n"
    "    end\n"
    "  fun box_param_through_iso_left[A: C box](o: OuterBox[A] iso) =>\n"
    "    match (consume o).inner\n"
    "    | let x: C box if Steal(x) => None\n"
    "    | let y: C val => None\n"
    "    end\n"
    "  fun downgraded_pair_through_iso_left[A: C ref](o: OuterRef[A] iso) =>\n"
    "    match (consume o).pair\n"
    "    | (let x: C val, _) if Steal(x) => None\n"
    "    | (let y: C val, _) => None\n"
    "    end\n"
    "  fun non_ephemeral_iso_left[A: C ref](o: OuterRef[A] iso) =>\n"
    "    match o.inner\n"
    "    | let x: C tag if Steal(x) => None\n"
    "    | let y: C tag => None\n"
    "    end\n"
    "  fun non_ephemeral_box_left[A: C iso](o: OuterIso[A] box) =>\n"
    "    match o.inner\n"
    "    | let x: C tag if Steal(x) => None\n"
    "    | let y: C tag => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, StructInTupleIsNotExposedAsAny)
{
  // A tuple with a struct in it isn't an Any, so eq never gets the C iso.
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "class C\n"
    "  new iso create() => None\n"
    "primitive CheckAny\n"
    "  fun eq(that: Any box): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (U32 | (S, C iso))) =>\n"
    "    match consume x\n"
    "    | CheckAny => None\n"
    "    | (let s: S, let c: C iso) => None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(MatchFallthroughTest, ClassInTupleIsExposedAsAny)
{
  const char* src =
    "class D\n"
    "class C\n"
    "  new iso create() => None\n"
    "primitive CheckAny\n"
    "  fun eq(that: Any box): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (U32 | (D, C iso))) =>\n"
    "    match consume x\n"
    "    | CheckAny => None\n"
    "    | (let s: D, let c: C iso) => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "this case can bind an element of the match operand as C iso, "
    "but an earlier case can expose it as Any box and fall through");
}
