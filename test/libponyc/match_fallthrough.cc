#include <gtest/gtest.h>
#include <platform.h>

#include <ast/stringtab.h>
#include <expr/matchfallthrough.h>
#include <pkg/package.h>
#include <type/overlap.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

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
{
protected:
  virtual void TearDown()
  {
    overlap_set_work_limit(0);
    PassTest::TearDown();
  }

  // Whether `src` compiles to the expr pass in a new compile, under the work
  // limit set now. Puts the text of each error and its frames in `errors`.
  bool compiles(const std::string& src, std::vector<std::string>* errors)
  {
    PassTest::TearDown();
    PassTest::SetUp();
    module_add_magic_src("builtin", default_builtin(), &opt);
    module_add_magic_src("prog", src.c_str(), &opt);
    limit_passes(&opt, "expr");
    program = program_load(stringtab(opt.strtab, "prog"), &opt);
    errors->clear();

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      errors->push_back(e->msg);

      for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
        errors->push_back(std::string("  ") + f->msg);
    }

    return (program != NULL) && errors->empty();
  }
};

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

TEST_F(MatchFallthroughTest, BareLambdaInTypeArgumentExposesRefThenVal)
{
  // The type argument can be (F, U8). Then both cases can match.
  for(const char* first : {"_", "let q: A"})
  {
    std::string src = with_prelude(
      "type F is @{(U8): U8}\n"
      "class G[A: #share]\n"
      "  fun f(a: A, c: C iso) =>\n"
      "    match (a, consume c)\n"
      "    | (") + first + ", let r: C ref) if Keep(r) => None\n"
      "    | ((let f': F, let n: Any tag), let v: C val) => None\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    TEST_ERRORS_1(src.c_str(), conflict);
  }

  std::string reversed = with_prelude(
    "type F is @{(U8): U8}\n"
    "class G[A: #share]\n"
    "  fun f(a: A, c: C iso) =>\n"
    "    match (a, consume c)\n"
    "    | ((let f': F, let n: Any tag), let r: C ref) if Keep(r) => None\n"
    "    | (let q: A, let v: C val) => None\n"
    "    end");
  TearDown();
  SetUp();

  TEST_ERRORS_1(reversed.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, BareLambdaInOperandExposesRefThenTypeParameter)
{
  // The type argument can be (F, C val). Then both cases can match.
  std::string src = with_prelude(
    "type F is @{(U8): U8}\n"
    "class G[A: #share]\n"
    "  fun f(v: ((F, C iso) | None)): (A | None) =>\n"
    "    match consume v\n"
    "    | (let f': F, let r: C ref) if Keep(r) => None\n"
    "    | let q: A => consume q\n"
    "    else None end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, BareLambdaIsNotTypeArgumentByItself)
{
  // The type argument can't be F, so no value matches both cases.
  std::string src = with_prelude(
    "type F is @{(U8): U8}\n"
    "class G[A: #share]\n"
    "  fun f(v: ((A, C iso) | (F, C iso))) =>\n"
    "    match consume v\n"
    "    | (let q: A, let r: C ref) if Keep(r) => None\n"
    "    | (let f': F, let c: C val) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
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

// A specialization of eq can take a value of another type, so the first case
// can match a W and fall through to the second.
TEST_F(MatchFallthroughTest, PrimitiveWithSpecializedEqTakesOtherType)
{
  std::string src = with_prelude(
    "primitive W\n"
    "primitive Q[A: Any val]\n"
    "  fun eq(that: (Q[A] | W)): Bool iftype A <: U8 => true\n"
    "  fun eq(that: (Q[A] | W)): Bool => this is that\n"
    "primitive P\n"
    "  fun f(c: C iso, w: (Q[U8] | W)) =>\n"
    "    match (consume c, w)\n"
    "    | (let r: C box, Q[U8]) if Steal(r) => None\n"
    "    | (let i: C iso, W) => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(), conflict);
}

// The eq of Q takes a W but not Q, and a W is never the same value as Q. So the
// first case never runs its guard.
TEST_F(MatchFallthroughTest, PrimitiveWhoseEqDoesNotTakeIt)
{
  std::string src = with_prelude(
    "trait val T\n"
    "primitive W is T\n"
    "primitive Q\n"
    "  fun eq(that: T): Bool => this is that\n"
    "  fun ne(that: T): Bool => true\n"
    "primitive P\n"
    "  fun f(c: C iso, w: (Q | W)) =>\n"
    "    match (consume c, w)\n"
    "    | (let r: C box, Q) if Steal(r) => None\n"
    "    | (let i: C iso, W) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// No A is a Q[A], so the first case never runs its guard.
TEST_F(MatchFallthroughTest, PrimitiveWhoseEqTakesItForNoTypeArgument)
{
  std::string src = with_prelude(
    "primitive Q[A: (U8 | U16)]\n"
    "  fun eq(that: A): Bool => this is that\n"
    "  fun ne(that: A): Bool => true\n"
    "primitive P\n"
    "  fun f[A: (U8 | U16)](c: C iso, w: (Q[A] | A)) =>\n"
    "    match (consume c, w)\n"
    "    | (let r: C box, Q[A]) if Steal(r) => None\n"
    "    | (let i: C iso, let q: Q[A]) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// For some A, the eq of Q[A] takes a W, but it's false for a W. So the first
// case never runs its guard for a W.
TEST_F(MatchFallthroughTest, PrimitiveWhoseEqTakesATypeParameter)
{
  std::string src = with_prelude(
    "primitive W\n"
    "primitive Q[A: Any val]\n"
    "  fun eq(that: A): Bool => this is that\n"
    "primitive P\n"
    "  fun f[A: Any val](c: C iso, w: (Q[A] | W)) =>\n"
    "    match (consume c, w)\n"
    "    | (let r: C box, Q[A]) if Steal(r) => None\n"
    "    | (let i: C iso, W) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// The first case matches only a Q, although its eq also takes a W.
TEST_F(MatchFallthroughTest, PrimitiveWithDefaultEqTakesOnlyItself)
{
  std::string src = with_prelude(
    "primitive W\n"
    "primitive Q\n"
    "  fun eq(that: (Q | W)): Bool => this is that\n"
    "primitive P\n"
    "  fun f(c: C iso, w: (Q | W)) =>\n"
    "    match (consume c, w)\n"
    "    | (let r: C box, Q) if Steal(r) => None\n"
    "    | (let i: C iso, W) => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, PrimitiveValueOnAnyOperandNeverFallsThrough)
{
  // A value that the eq of Q takes is Q, so it never gets to the next case. A
  // pattern that can still fail after that is different.
  struct { const char* operand; const char* pattern; const char* later;
    bool ok; } cases[] = {
    {"a", "Q", "let i: Any iso", true},
    {"a", "(Q)", "let i: Any iso", true},
    {"a", "G[U8]", "let i: Any iso", true},
    {"(a, b)", "(Q, _)", "(let i: Any iso, let j: Any iso)", true},
    {"(a, b)", "(_, Q)", "(let i: Any iso, let j: Any iso)", true},
    {"(a, (b, U8(1)))", "(_, (Q, _))", "(_, (let i: Any iso, _))", true},
    {"a", "Q if true", "let i: Any iso", false},
    {"a", "Wide", "let i: Any iso", false},
    {"a", "Custom", "let i: Any iso", false},
    {"a", "true", "let i: Any iso", false},
    {"(a, b)", "(Q, Q)", "(_, let j: Any iso)", true},
    {"(a, b)", "(Q, Q)", "(let i: Any iso, _)", false},
    {"(a, b)", "(Q, let x: C box)", "(let i: Any iso, _)", false},
    {"(a, (b, U8(1)))", "(_, (Q, 1))", "(_, (let i: Any iso, _))", false},
    // Pick(x) and PickWide(x) give a capture to a call that makes the pattern.
    {"(a, q)", "(let x: Any box, Pick(x))", "(let i: Any iso, _)", true},
    {"(a, w)", "(let x: Any box, PickWide(x))", "(let i: Any iso, _)", false},
    {"(a, q)", "(let x: Any box, Pick(x)) if true", "(let i: Any iso, _)",
      false}};

  for(auto& c : cases)
  {
    std::string src = with_prelude(
      "primitive Q\n"
      "primitive G[A]\n"
      "primitive Wide\n"
      "  fun eq(that: (Wide | C box)): Bool => this is that\n"
      "primitive Custom\n"
      "  fun eq(that: Custom): Bool => false\n"
      "primitive R\n"
      "primitive QR\n"
      "  fun eq(that: (QR | R)): Bool => this is that\n"
      "primitive Pick\n"
      "  fun apply(x: Any box): Q => Q\n"
      "primitive PickWide\n"
      "  fun apply(x: Any box): QR => QR\n"
      "primitive P\n"
      "  fun f(a': Any iso, b': Any iso, q: (Q | R), w: (QR | R)) =>\n"
      "    var a: Any iso = consume a'\n"
      "    var b: Any iso = consume b'\n"
      "    match OPERAND\n"
      "    | PATTERN => None\n"
      "    | LATER => None\n"
      "    end");
    std::string operand = c.operand;

    for(const char* name : {"a", "b"})
    {
      size_t at = operand.find(name);

      if(at != std::string::npos)
        operand.insert(at, "consume ");
    }

    src.replace(src.find("OPERAND"), 7, operand);
    src.replace(src.find("PATTERN"), 7, c.pattern);
    src.replace(src.find("LATER"), 5, c.later);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), conflict);
    }
  }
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
  // box->T is tag, val or tag when T is C iso, C val or C tag. Each of those
  // can alias T.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[T: C #send](t: T) =>\n"
    "    match consume t\n"
    "    | let a: box->T if Steal(a) => None\n"
    "    | let b: T => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, TypeParamThatCanBeUnionHasDifferentCapsInTwoCases)
{
  // T can be (C iso | C val). The first case can bind a C val then, and the
  // second one the same object as a C iso.
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[T: Any #send](t: T) =>\n"
    "    match consume t\n"
    "    | let a: box->T if Steal(a) => None\n"
    "    | let b: T => None\n"
    "    end");

  TEST_ERRORS_1(src.c_str(),
    "this case can bind the match operand as T #send, but an earlier case can "
    "expose it as box->T #send and fall through");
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

TEST_F(MatchFallthroughTest, CapSetTypeParamConflictsWithNosupTuple)
{
  std::string src = with_prelude(
    "class \\nosupertype\\ NoSup\n"
    "  new create() => None\n"
    "primitive Hold\n"
    "  fun apply[T](x: T!): Bool => false\n"
    "primitive P\n"
    "  fun f[A: #share](x: (U32 | (C iso, NoSup val))) =>\n"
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

// Box[A] and Box[B] are the same runtime type when A and B are both Wrap[U8],
// so the guard can keep a ref to the object the iso case then binds. See
// #7974.
TEST_F(MatchFallthroughTest, SameClassConstraintsGuardExposesRefThenIsoCapture)
{
  const char* src =
    "class Wrap[W]\n"
    "class Box[T]\n"
    "primitive Steal\n"
    "  fun apply(x: Any tag): Bool => false\n"
    "primitive P\n"
    "  fun f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]]\n"
    "    (x: (Box[A] iso | Box[B] iso))\n"
    "  =>\n"
    "    match consume x\n"
    "    | let y: Box[B] ref if Steal(y) => None\n"
    "    | let z: Box[A] iso => None\n"
    "    end";

  TEST_ERRORS_1(src, conflict);
}

// A conflict on a pair of cases whose reachability check stopped before it
// decided may not happen, so its error says so. GrowBare[P1] against LoopI
// stops at the subtype check's guard for expansive cycles.
static const char* const stop_prelude =
  "primitive P1\n"
  "class W[X]\n"
  "interface LoopI\n"
  "  fun f(): LoopI\n"
  "class GrowBare[X]\n"
  "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
  "class E\n"
  "  fun f(): LoopI => E\n"
  "primitive Steal\n"
  "  fun apply(x: Any tag): Bool => false\n";

static const char* const may_conflict =
  "this case may bind the match operand as GrowBare[P1 val] iso while an "
  "earlier case exposes it as LoopI ref and falls through";
static const char* const reach_stopped =
  "the check of whether a value can fall through from the earlier case to this "
  "one stopped before it decided";

TEST_F(MatchFallthroughTest, StoppedReachabilityConflictMayHappen)
{
  std::string src = std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: (GrowBare[P1] iso | LoopI iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI ref if Steal(a) => None\n"
    "    | let b: GrowBare[P1] iso => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr", may_conflict,
    reach_stopped));

  // The operand is already consumed, so the advice is not to consume it.
  bool advice = false;

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
  {
    if(strstr(e->msg, "simplify the types, or, if they should never match, "
      "add a method to the trait or interface that the other type doesn't "
      "have") != NULL)
      advice = true;

    EXPECT_EQ((const char*)NULL, strstr(e->msg, "consume")) << e->msg;

    // With `is`, the types can match, and the conflict is definite.
    EXPECT_EQ((const char*)NULL, strstr(e->msg, "with `is`")) << e->msg;
  }

  EXPECT_TRUE(advice);
}

// The operand can always reach the earlier case, and only the check of whether
// it can reach the later one stops.
TEST_F(MatchFallthroughTest, StoppedReachOfLaterCaseMayConflict)
{
  std::string src = std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: GrowBare[P1] iso) =>\n"
    "    match consume x\n"
    "    | let a: Any ref if Steal(a) => None\n"
    "    | let b: LoopI iso => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind the match operand as LoopI iso while an earlier case "
    "exposes it as Any ref and falls through", reach_stopped));
}

// The check stops the same way when a case's type is a viewpoint.
TEST_F(MatchFallthroughTest, StoppedReachThroughViewpointMayConflict)
{
  std::string src = std::string(stop_prelude) +
    "class H[Z: Con #read]\n"
    "  fun f(x: (GrowBare[P1] iso | LoopI iso)) =>\n"
    "    match consume x\n"
    "    | let a: Z->LoopI ref if Steal(a) => None\n"
    "    | let b: GrowBare[P1] iso => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr", "this case may bind",
    reach_stopped));
}

// And when a type argument depends on the receiver, for each receiver.
TEST_F(MatchFallthroughTest, StoppedReachWithThisTypeArgMayConflict)
{
  std::string src = std::string(stop_prelude) +
    "class D\n"
    "class H\n"
    "  fun box f(x: (GrowBare[this->D ref] iso | LoopI iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI ref if Steal(a) => None\n"
    "    | let b: GrowBare[this->D ref] iso => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr", "this case may bind",
    reach_stopped));
}

// The check compares the elements of a tuple operand with each case. One that
// stops leaves the conflict undecided, and one that proves that the cases
// can't share a value decides it, wherever the other stops.
static std::string stopped_element_src(const char* second, const char* m1,
  const char* m2)
{
  return std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: ((GrowBare[P1] iso, " + second + ") | (LoopI iso, " + second +
    "))) =>\n"
    "    match consume x\n"
    "    | (let a: LoopI ref, let n: " + m1 + ") if Steal(a) => None\n"
    "    | (let b: GrowBare[P1] iso, let m: " + m2 + ") => None\n"
    "    end";
}

TEST_F(MatchFallthroughTest, StoppedElementReachabilityConflictMayHappen)
{
  std::string src = stopped_element_src("U8", "U8", "U8");
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind an element of the match operand as GrowBare[P1 val] "
    "iso while an earlier case exposes it as LoopI ref and falls through",
    reach_stopped));
}

TEST_F(MatchFallthroughTest, DisjointElementDecidesStoppedReachability)
{
  std::string src = stopped_element_src("(U8 | U16)", "U8", "U16");
  TEST_COMPILE(src.c_str());
}

// Each member of a union that a case binds, or that an earlier case exposes, is
// compared on its own: C ref conflicts with C iso, and not with D iso. The
// order of the members doesn't change that.
TEST_F(MatchFallthroughTest, UnionMembersComparedSeparately)
{
  for(const char* pair : {"C ref|(C iso | D iso)", "C ref|(D iso | C iso)",
    "(C ref | D val)|C iso", "(D val | C ref)|C iso"})
  {
    std::string p = pair;
    size_t at = p.find('|', p.find(p[0] == '(' ? ')' : 'f'));
    std::string src = with_prelude((
      "primitive P\n"
      "  fun f(x: (C iso | D iso | None)) =>\n"
      "    match consume x\n"
      "    | let a: " + p.substr(0, at) + " if Steal(a) => None\n"
      "    | let b: " + p.substr(at + 1) + " => None\n"
      "    end").c_str());

    TEST_ERRORS_1(src.c_str(),
      "this case can bind the match operand as C iso, but an earlier case can "
      "expose it as C ref and fall through");
    TearDown();
    SetUp();
  }
}

// The other uses of the operand in a later case, each with an error of its own.
TEST_F(MatchFallthroughTest, StoppedReachabilityOfValuePatternMayHappen)
{
  std::string classes = std::string(stop_prelude) +
    "class V\n"
    "  fun eq(that: GrowBare[P1] val): Bool => false\n"
    "primitive Q\n";

  std::string whole = classes +
    "  fun f(x: (GrowBare[P1] iso | LoopI iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI ref if Steal(a) => None\n"
    "    | V => None\n"
    "    end";
  DO(test_expected_error_with_frame(whole.c_str(), "expr",
    "this case may pass the match operand to eq() as GrowBare[P1 val] val "
    "while an earlier case exposes it as LoopI ref and falls through",
    reach_stopped));
  TearDown();
  SetUp();

  std::string element = classes +
    "  fun f(x: ((GrowBare[P1] iso, U8) | (LoopI iso, U8))) =>\n"
    "    match consume x\n"
    "    | (let a: LoopI ref, let n: U8) if Steal(a) => None\n"
    "    | (V, let m: U8) => None\n"
    "    end";
  DO(test_expected_error_with_frame(element.c_str(), "expr",
    "this case may pass an element of the match operand to eq() as "
    "GrowBare[P1 val] val while an earlier case exposes it as LoopI ref and "
    "falls through", reach_stopped));
}

// Of two conflicts that may not happen, the error is for the first.
TEST_F(MatchFallthroughTest, FirstStoppedConflictIsReported)
{
  std::string src = std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: (GrowBare[P1] iso | GrowBare[U8] iso | LoopI iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI ref if Steal(a) => None\n"
    "    | let b: GrowBare[P1] iso => None\n"
    "    | let c: GrowBare[U8] iso => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), may_conflict);
}

// No Box[R] is an I, because Box doesn't have the method. That's so whatever R
// is, also for a recursive alias that holds a `^`.
TEST_F(MatchFallthroughTest, MissingMethodDecidesForRecursiveAlias)
{
  for(const char* arg : {"String iso^", "String val"})
  {
    std::string src = std::string(
      "class W[X: #any*]\n"
      "class Box[X: #any*]\n"
      "type R is W[(R | ") + arg + ")]\n"
      "interface I\n"
      "  fun z(): None\n"
      "primitive Steal\n"
      "  fun apply(x: Any tag): Bool => false\n"
      "primitive Q\n"
      "  fun f(x: (Box[R] iso | I iso)) =>\n"
      "    match consume x\n"
      "    | let r: I ref if Steal(r) => None\n"
      "    | let i: Box[R] iso => None\n"
      "    end";

    std::vector<std::string> errors;
    EXPECT_TRUE(compiles(src, &errors)) << arg;
  }
}

TEST_F(MatchFallthroughTest, StoppedReachabilityWithoutConflictCompiles)
{
  std::string src = std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: (GrowBare[P1] iso | LoopI iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI box if Steal(a) => None\n"
    "    | let b: GrowBare[P1] val => None\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

// The scan reports a definite conflict on a later pair of cases over a
// conflict that may not happen on an earlier pair, and reports the latter
// only when there is no definite one.
TEST_F(MatchFallthroughTest, DefiniteConflictWinsOverStoppedConflict)
{
  std::string src = std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: (GrowBare[P1] iso | LoopI iso | E iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI ref if Steal(a) => None\n"
    "    | let b: GrowBare[P1] iso => None\n"
    "    | let c: E iso => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(),
    "this case can bind the match operand as E iso, but an earlier case can "
    "expose it as LoopI ref and fall through");
}

TEST_F(MatchFallthroughTest, StoppedConflictReportedWithoutDefiniteOne)
{
  std::string src = std::string(stop_prelude) +
    "primitive Q\n"
    "  fun f(x: (GrowBare[P1] iso | LoopI iso | E iso)) =>\n"
    "    match consume x\n"
    "    | let a: LoopI ref if Steal(a) => None\n"
    "    | let b: GrowBare[P1] iso => None\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), may_conflict);
}

// A1 reaches D iso through a chain of constraints, each an intersection with
// Any #send. With 16 links, the reachability check of A1 against C stops at
// its depth limit, so the conflict may not happen. With 15 links, the check
// proves that no C is an A1. The value is the first element of the innermost
// of `tuples` nested tuples.
static std::string chain_src(size_t links, size_t tuples = 0)
{
  std::string params;

  for(size_t i = 1; i <= links; i++)
    params += "A" + std::to_string(i) + ": (A" + std::to_string(i + 1) +
      " & Any #send), ";

  params += "A" + std::to_string(links + 1) + ": D iso";

  std::string operand = "(C iso | A1)";
  std::string first = "let r: C box";
  std::string second = "let i: A1";

  for(size_t i = 0; i < tuples; i++)
  {
    std::string element = ", let u" + std::to_string(i) + ": U8)";
    operand = "(" + operand + ", U8)";
    first = "(" + first + element;
    second = "(" + second + element;
  }

  return with_prelude((
    "primitive P\n"
    "  fun f[" + params + "](x: " + operand + ") =>\n"
    "    match consume x\n"
    "    | " + first + " if Steal(r) => None\n"
    "    | " + second + " => None\n"
    "    end").c_str());
}

TEST_F(MatchFallthroughTest, ReachabilityDepthLimitConflictMayHappen)
{
  std::string src = chain_src(16);
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind the match operand as A1 iso while an earlier case "
    "exposes it as C box and falls through", reach_stopped));
}

TEST_F(MatchFallthroughTest, ReachabilityBelowDepthLimitCompiles)
{
  std::string src = chain_src(15);
  TEST_COMPILE(src.c_str());
}

// The depth of the tuple pattern around the A1 doesn't count toward the limit.
TEST_F(MatchFallthroughTest, ReachabilityDepthLimitExcludesTuplePattern)
{
  std::string src = chain_src(15, 10);
  TEST_COMPILE(src.c_str());

  TearDown();
  SetUp();
  src = chain_src(16, 10);
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind an element of the match operand as A1 iso while an "
    "earlier case exposes it as C box and falls through", reach_stopped));
}

// Under a work limit, could_overlap stops on C against I, so a value can't
// be proved to reach only one of the cases, and the conflict may happen.
// Without the limit, C can't be an I, and the program compiles.
static const char* const forced_src =
  "interface I\n"
  "  fun z(): None\n"
  "primitive Q\n"
  "  fun f(x: (C iso | I iso)) =>\n"
  "    match consume x\n"
  "    | let r: I ref if Steal(r) => None\n"
  "    | let i: C iso => None\n"
  "    end";

TEST_F(MatchFallthroughTest, ForcedStopConflictMayHappen)
{
  std::string src = with_prelude(forced_src);
  TEST_COMPILE(src.c_str());

  overlap_set_work_limit(1);
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind the match operand as C iso while an earlier case "
    "exposes it as I ref and falls through", reach_stopped));
}

static std::string join_lines(std::vector<std::string> lines, bool reversed)
{
  if(reversed)
    std::reverse(lines.begin(), lines.end());

  std::string out;

  for(const std::string& l : lines)
    out += l;

  return out;
}

// C provides T1 and T2, and has I's methods but z, so could_overlap proves
// that no value is both a C and an I, and no value can reach both cases.
// When the work limit stops that proof, the conflict may happen.
static std::string fallthrough_order_src(int order)
{
  bool iface_first = (order & 1) != 0;
  bool methods_reversed = (order & 2) != 0;
  bool union_reversed = (order & 4) != 0;
  bool provides_reversed = (order & 8) != 0;

  std::string traits =
    "trait T1\n"
    "  fun t1(): U8\n"
    "trait T2\n"
    "  fun t2(): U8\n";
  std::string iface = "interface I\n" + join_lines({
    "  fun a(): U8\n",
    "  fun b(): U16\n",
    "  fun z(): None\n"}, methods_reversed);
  std::string cls = std::string("class C is ") +
    (provides_reversed ? "(T2 & T1)" : "(T1 & T2)") + "\n" + join_lines({
    "  new iso create() => None\n",
    "  fun a(): U8 => 0\n",
    "  fun b(): U16 => 0\n",
    "  fun t1(): U8 => 0\n",
    "  fun t2(): U8 => 0\n"}, methods_reversed);
  std::string use = std::string(
    "primitive Steal\n"
    "  fun apply(x: Any tag): Bool => false\n"
    "primitive P\n"
    "  fun f(x: ") + (union_reversed ? "(I iso | C iso)" : "(C iso | I iso)") +
    ") =>\n"
    "    match consume x\n"
    "    | let r: I ref if Steal(r) => None\n"
    "    | let i: C iso => None\n"
    "    end\n"
    "interface Test\n"
    "  fun z(c: C iso, i: I ref)\n";

  return traits + (iface_first ? (iface + cls) : (cls + iface)) + use;
}

// The fall-through check gives the same errors in every order of the
// declarations: with no work limit, at the smallest limit under which the
// program compiles, and at one below it, where a query stops in every order.
TEST_F(MatchFallthroughTest, FallthroughCheckSameInEveryDeclarationOrder)
{
  std::string first = fallthrough_order_src(0);
  std::vector<std::string> errors;
  ASSERT_TRUE(compiles(first, &errors));

  // The smallest limit under which the first order compiles.
  size_t lo = 1;
  size_t hi = 250000;

  while(lo < hi)
  {
    size_t mid = lo + ((hi - lo) / 2);
    overlap_set_work_limit(mid);

    if(compiles(first, &errors))
      hi = mid;
    else
      lo = mid + 1;
  }

  size_t flip = lo;
  ASSERT_GT(flip, (size_t)1);
  std::vector<std::string> stopped_errors;

  for(int order = 0; order < 16; order++)
  {
    std::string src = fallthrough_order_src(order);
    overlap_set_work_limit(0);
    ASSERT_TRUE(compiles(src, &errors)) << order;

    // The reachability check's query on the cases' types decides: it fits
    // the limit under which the program compiles, and stops under the one
    // below it.
    ast_t* c = type_of("c");
    ast_t* i = type_of("i");
    overlap_set_work_limit(flip);
    ASSERT_EQ(OVERLAP_NO, could_overlap(c, i, &opt)) << order;
    ASSERT_FALSE(overlap_limit_hit()) << order;

    overlap_set_work_limit(flip - 1);
    ASSERT_EQ(OVERLAP_INDETERMINATE, could_overlap(c, i, &opt)) << order;
    ASSERT_TRUE(overlap_limit_hit()) << order;

    overlap_set_work_limit(flip);
    ASSERT_TRUE(compiles(src, &errors)) << order;

    overlap_set_work_limit(flip - 1);
    ASSERT_FALSE(compiles(src, &errors)) << order;

    if(stopped_errors.empty())
      stopped_errors = errors;

    ASSERT_EQ(stopped_errors, errors) << order;
  }
}

#define OVERLAP_FIXTURE(name) PONY_TEST_FIXTURES_DIR "/overlap/" name

// The Pony string literal of a `use` for the package at the absolute path
// `path`.
static std::string package_use(const std::string& path)
{
  std::string out = "\"package:";

  for(char ch : path)
  {
    if((ch == '\\') || (ch == '"'))
      out += '\\';

    out += ch;
  }

  return out + "\"";
}

// Packages through absolute `use`s: pkga uses pkgb through a relative path,
// so which `use` loads pkgb first, and the order in which the packages load,
// depend on the order of the main package's `use`s. pkgb.Same has I's
// method, and pkga0.Same doesn't, so no value can reach both cases. The
// fall-through check gives the same errors in each order of the `use`s, at
// the limit under which the program compiles and at the one below it.
TEST_F(MatchFallthroughTest, FallthroughCheckSameInEveryUseOrder)
{
  std::string use_a = "use pa = " + package_use(OVERLAP_FIXTURE("pkga")) +
    "\n";
  std::string use_b = "use pb = " +
    package_use(OVERLAP_FIXTURE("pkga") "/../pkgb") + "\n";
  std::string use_c = "use pc = " + package_use(OVERLAP_FIXTURE("pkga0")) +
    "\n";
  std::string body =
    "interface I\n"
    "  fun f(): U8\n"
    "primitive Steal\n"
    "  fun apply(x: Any tag): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (pb.Same iso | pc.Same iso | I iso)) =>\n"
    "    match consume x\n"
    "    | let r: I ref if Steal(r) => None\n"
    "    | let s: pc.Same iso => None\n"
    "    end\n"
    "interface Test\n"
    "  fun z(s: pc.Same iso, i: I ref)\n";
  std::string srcs[3] = {use_a + use_b + use_c + body,
    use_b + use_a + use_c + body, use_c + use_b + use_a + body};

  std::vector<std::string> errors;
  ASSERT_TRUE(compiles(srcs[0], &errors));

  size_t lo = 1;
  size_t hi = 250000;

  while(lo < hi)
  {
    size_t mid = lo + ((hi - lo) / 2);
    overlap_set_work_limit(mid);

    if(compiles(srcs[0], &errors))
      hi = mid;
    else
      lo = mid + 1;
  }

  size_t flip = lo;
  ASSERT_GT(flip, (size_t)1);
  std::vector<std::string> stopped_errors;

  for(const std::string& src : srcs)
  {
    overlap_set_work_limit(0);
    ASSERT_TRUE(compiles(src, &errors));

    for(ast_t* m = ast_child(program); m != NULL; m = ast_sibling(m))
    {
      const char* key = overlap_package_key(m, &opt);
      ASSERT_EQ((const char*)NULL, strchr(key, '/')) << key;
      ASSERT_EQ((const char*)NULL, strchr(key, '\\')) << key;
    }

    ast_t* s = type_of("s");
    ast_t* i = type_of("i");
    overlap_set_work_limit(flip);
    ASSERT_EQ(OVERLAP_NO, could_overlap(s, i, &opt));
    ASSERT_FALSE(overlap_limit_hit());

    overlap_set_work_limit(flip - 1);
    ASSERT_EQ(OVERLAP_INDETERMINATE, could_overlap(s, i, &opt));
    ASSERT_TRUE(overlap_limit_hit());

    overlap_set_work_limit(flip);
    ASSERT_TRUE(compiles(src, &errors));

    overlap_set_work_limit(flip - 1);
    ASSERT_FALSE(compiles(src, &errors));

    if(stopped_errors.empty())
      stopped_errors = errors;

    ASSERT_EQ(stopped_errors, errors);
  }
}

// The type T[A^] is never a T[C iso]. But could_overlap takes a type parameter
// to have any capability, so it counts a K as an object that both cases can
// take.
TEST_F(MatchFallthroughTest, EphemeralTypeParamKeepsNoTypesApart)
{
  const char* src =
    "class C\n"
    "trait T[X: #any*]\n"
    "class K is T[C iso]\n"
    "class Other\n"
    "primitive P\n"
    "  fun fall[A](x: (T[A^] iso | Other iso)): (K box | Other box | None) =>\n"
    "    var leaked: (K box | Other box | None) = None\n"
    "    match consume x\n"
    "    | let y: (K box | Other box) if (leaked = y; false) => None\n"
    "    | let z: T[A^] iso => None\n"
    "    end\n"
    "    leaked";

  TEST_ERRORS_1(src, conflict);
}

// No type argument for A makes C[A] a T[K[B]], because a K isn't an IFoo.
TEST_F(MatchFallthroughTest, ConstraintKeepsTypeArgsApart)
{
  const char* src =
    "trait T[X]\n"
    "interface IFoo\n"
    "  fun foo(): U8\n"
    "class K[B]\n"
    "class C[A: IFoo] is T[A]\n"
    "interface Test\n"
    "  fun z[A: IFoo, B](c: C[A] ref, t: T[K[B]] ref)";

  TEST_COMPILE(src);
  ast_t* c = type_of("c");
  ast_t* t = type_of("t");

  EXPECT_EQ(OVERLAP_NO, match_types_overlap(c, t, &opt));
  EXPECT_EQ(OVERLAP_NO, match_types_overlap(t, c, &opt));
}

// Whether an object can be both a J[U8, U16, U32] and an
// I[U8, U16, U32, U64, U128] takes too many steps to decide, because the
// methods put the type arguments in every order. Without the iftype guard of
// TwoGuard, there would be an answer.
static const char* const undecided_types =
  TWO_GUARD_TYPE
  "interface J[A, B, C]\n"
  TWO_GUARD_IN_INTERFACE
  "  fun swap(): J[B, A, C]\n"
  "  fun turn(): J[B, C, A]\n"
  "interface I[A, B, C, D, E]\n"
  TWO_GUARD_IN_INTERFACE
  "  fun swap(): I[B, A, C, D, E]\n"
  "  fun turn(): I[B, C, D, E, A]\n"
  "class G[A]\n"
  "primitive Steal\n"
  "  fun apply(x: Any tag): Bool => false\n";

TEST_F(MatchFallthroughTest, TypesThatCantBeComparedAreNotDisjoint)
{
  std::string src = std::string(undecided_types) +
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let a: G[J[U8, U16, U32]] val if Steal(a) => None\n"
    "    | let b: G[I[U8, U16, U32, U64, U128]] iso => None\n"
    "    end\n";

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, TypesThatDefinitelyDifferAreDisjoint)
{
  std::string src = std::string(undecided_types) +
    "primitive P\n"
    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | let a: G[J[U8, U16, U32]] val if Steal(a) => None\n"
    "    | let b: G[U8] iso => None\n"
    "    end\n";

  TEST_COMPILE(src.c_str());
}

// A value can reach both cases only through an operand member that both cases
// can match. No member here matches both.
TEST_F(MatchFallthroughTest, NonTupleOperandMemberDoesntReachTuplePattern)
{
  const char* const matches[] = {
    "  fun f(x: (C iso | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: C val if Steal(a) => None\n"
    "    | (let c: C ref, let u: U32) => None\n"
    "    end\n",

    "  fun f(x: (C iso | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | (let c: C val, let u: U32) if Steal(c) => None\n"
    "    | let a: C ref => None\n"
    "    end\n",

    // A tuple with a NoSuper isn't an Any.
    "  fun f(x: (Any iso | (C iso, NoSuper iso))) =>\n"
    "    match consume x\n"
    "    | let a: Any val if Steal(a) => None\n"
    "    | (let c: C ref, let n: NoSuper ref) => None\n"
    "    end\n",

    "  fun f(x: ((C iso | (C iso, U32)), U8)) =>\n"
    "    match consume x\n"
    "    | (let a: C val, let n: U8) if Steal(a) => None\n"
    "    | ((let c: C ref, let u: U32), let n: U8) => None\n"
    "    end\n",

    "  fun f(x: (T iso | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: T val if Steal(a) => None\n"
    "    | (let c: C ref, let u: U32) => None\n"
    "    end\n",

    "  fun f[A: C iso](x: (A | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: C val if Steal(a) => None\n"
    "    | (let c: C ref, let u: U32) => None\n"
    "    end\n",

    "  fun f(x: ((T iso & Any iso) | (C iso, U32))) =>\n"
    "    match consume x\n"
    "    | let a: T val if Steal(a) => None\n"
    "    | (let c: C ref, let u: U32) => None\n"
    "    end\n",

    "  fun f(x: (C iso | (C iso, U32)), v: Eq) =>\n"
    "    match consume x\n"
    "    | v => None\n"
    "    | (let c: C iso, let u: U32) => None\n"
    "    end\n",

    "  fun f(x: (C iso | (C iso, U32)), v: Eq) =>\n"
    "    match consume x\n"
    "    | (v, let n: U32) => None\n"
    "    | let c: C iso => None\n"
    "    end\n",

    "  fun f(x: (C iso | (C iso, D val))) =>\n"
    "    match consume x\n"
    "    | (let r: C ref, Holder(r)) => None\n"
    "    | let c: C iso => None\n"
    "    end\n"};

  for(const char* match : matches)
  {
    SCOPED_TRACE(match);
    std::string src = with_prelude("class \\nosupertype\\ NoSuper\n"
      "class val Eq\n"
      "  fun eq(that: C box): Bool => false\n"
      "class Holder\n"
      "  new create(r: C ref) => None\n"
      "  fun eq(that: D box): Bool => false\n"
      "trait T\n"
      "primitive P\n") + match;
    TEST_COMPILE(src.c_str());
  }
}

// A type argument with a this-> isn't compared, but a Box is never a tuple,
// whatever its type argument is.
TEST_F(MatchFallthroughTest, ViewpointTypeArgumentDoesntReachTuplePattern)
{
  const char* const cases[] = {
    "    | let a: Box[this->A] val if Steal(a) => None\n"
    "    | (let c: C ref, let u: U32) => None\n",

    "    | (let c: C val, let u: U32) if Steal(c) => None\n"
    "    | let a: Box[this->A] ref => None\n"};

  for(const char* both : cases)
  {
    SCOPED_TRACE(both);
    std::string src = with_prelude(
      "class Box[T: Any #any]\n"
      "class K[A: Any ref]\n"
      "  fun f(x: (Box[this->A] iso | (C iso, U32))) =>\n"
      "    match consume x\n") + both +
      "    end\n";
    TEST_COMPILE(src.c_str());
  }
}

// The check of a single capture uses the same comparison. No value of the first
// operand member can reach the C iso capture if that member starts with a Box.
TEST_F(MatchFallthroughTest, ViewpointTypeArgumentDoesntReachTupleCapture)
{
  auto src = [](const char* first)
  {
    std::string cls = std::string(
      "class Box[T: Any #any]\n"
      "class K[A: Any ref]\n"
      "  fun f(x: ((") + first + ", C ref) | ((U8, U32), C iso))) =>\n"
      "    match consume x\n"
      "    | ((let a: U8, let b: U32), let c: C iso) => None\n"
      "    end\n";
    return with_prelude(cls.c_str());
  };

  TEST_COMPILE(src("Box[this->A] ref").c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1(src("(U8, U32)").c_str(),
    "this capture violates capabilities");
}

// The operand can be a C or a tuple, but one value can't be both.
TEST_F(MatchFallthroughTest, TupleAndClassPatternsShareNoValue)
{
  const char* const cases[] = {
    "    | (let c: C val, let u: U32) if Steal(c) => None\n"
    "    | let a: C ref => None\n",

    "    | let a: C ref if Steal(a) => None\n"
    "    | (let c: C val, let u: U32) => None\n"};

  for(const char* both : cases)
  {
    SCOPED_TRACE(both);
    std::string src = with_prelude(
      "primitive P\n"
      "  fun f(x: Any iso) =>\n"
      "    match consume x\n") + both +
      "    end\n";
    TEST_COMPILE(src.c_str());
  }
}

// The check compares an operand with this many members as a whole, not member
// by member.
TEST_F(MatchFallthroughTest, OperandWithTooManyMembersToSplit)
{
  std::string classes;
  std::string members;

  for(int i = 0; i < 70; i++)
  {
    std::string name = "K" + std::to_string(i);
    classes += "class " + name + "\n";
    members += " | " + name + " iso";
  }

  auto src = [&](const char* first)
  {
    return with_prelude(classes.c_str()) +
      "primitive P\n"
      "  fun f(x: (C iso | (C iso, U32)" + members + ")) =>\n"
      "    match consume x\n"
      "    | " + first + " if Steal(a) => None\n"
      "    | (let c: C ref, let u: U32) => None\n"
      "    end\n";
  };

  TEST_COMPILE(src("let a: C val").c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1(src("(let a: C val, let n: U32)").c_str(), conflict);
}

// A path into a pattern ends at its 16th tuple. The elements below that share
// one path, but not one type.
TEST_F(MatchFallthroughTest, ConflictBelowTheLongestPath)
{
  std::string operand = "C iso";
  std::string first = "let a: C val";
  std::string second = "let c: C ref";

  for(int i = 0; i < 17; i++)
  {
    std::string n = std::to_string(i);
    operand = "(" + operand + ", U8)";
    first = "(" + first + ", let n" + n + ": U8)";
    second = "(" + second + ", let n" + n + ": U8)";
  }

  std::string src = with_prelude(
    "primitive P\n"
    "  fun f(x: ") + operand + ") =>\n"
    "    match consume x\n"
    "    | " + first + " if Steal(a) => None\n"
    "    | " + second + " => None\n"
    "    end\n";

  TEST_ERRORS_1(src.c_str(), conflict);
}

// An Any or a type parameter can hold a tuple, so one value can reach both
// cases.
TEST_F(MatchFallthroughTest, TupleReachesTopTypePattern)
{
  const char* const matches[] = {
    "  fun f(x: (C iso, D iso)) =>\n"
    "    match consume x\n"
    "    | let a: Any val if Steal(a) => None\n"
    "    | (let c: C ref, let d: D ref) => None\n"
    "    end\n",

    "  fun f(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let c: C val, let d: D val) if Steal(c) => None\n"
    "    | let a: Any ref => None\n"
    "    end\n",

    "  fun f[A: Any iso](x: A) =>\n"
    "    match consume x\n"
    "    | (let c: C val, let d: D val) if Steal(c) => None\n"
    "    | let a: Any ref => None\n"
    "    end\n"};

  for(const char* match : matches)
  {
    SCOPED_TRACE(match);
    std::string src = with_prelude("primitive P\n") + match;
    std::vector<std::string> errors;
    EXPECT_FALSE(compiles(src, &errors));

    for(const std::string& error : errors)
    {
      if(error.compare(0, 2, "  ") != 0)
        EXPECT_NE(error.find(conflict), std::string::npos) << error;
    }
  }
}

// A match calls eq() only with a value of its parameter's type, and it tests
// each element of a tuple for that.
TEST_F(MatchFallthroughTest, ValuePatternWithTupleParameter)
{
  auto src = [](const char* parameter)
  {
    return with_prelude("class val Eq\n") +
      "  fun eq(that: " + parameter + "): Bool => false\n"
      "primitive P\n"
      "  fun f(x: ((C iso, U32) | (C iso, D iso)), v: Eq) =>\n"
      "    match consume x\n"
      "    | v => None\n"
      "    | (let c: C iso, let d: D iso) => None\n"
      "    end\n";
  };

  TEST_COMPILE(src("(C box, U32)").c_str());

  TearDown();
  SetUp();
  std::vector<std::string> errors;
  EXPECT_FALSE(compiles(src("(C box, D box)"), &errors));
  ASSERT_FALSE(errors.empty());
  EXPECT_NE(errors[0].find(conflict), std::string::npos) << errors[0];
}

// The first case passes the C to eq() before it tests the next element, so it
// exposes the C whatever that element is. No value matches both patterns.
TEST_F(MatchFallthroughTest, ElementAfterValuePatternIsNotRequired)
{
  std::string src = with_prelude(
    "class val Eq\n"
    "  fun eq(that: C box): Bool => false\n"
    "primitive P\n"
    "  fun f(x: (C iso, (U8 | U32)), v: Eq) =>\n"
    "    match consume x\n"
    "    | (v, let n: U8) => None\n"
    "    | (let c: C iso, let u: U32) => None\n"
    "    end\n");

  TEST_ERRORS_1(src.c_str(), conflict);
}

TEST_F(MatchFallthroughTest, ConstraintAndConcreteTypeArgIsoRefAlias)
{
  const char* src =
    "class Wrap[X]\n"
    "class Box[X]\n"
    "  var v: U8 = 0\n"
    "class Holder\n"
    "  var stash: (Box[Wrap[U8]] ref | None) = None\n"
    "  fun ref keep(y: Box[Wrap[U8]] ref): Bool =>\n"
    "    stash = y\n"
    "    false\n"
    "  fun ref f[X: Any val, A: Wrap[X]](x: (Box[A] iso | Box[Wrap[U8]] iso)) =>\n"
    "    match consume x\n"
    "    | let y: Box[Wrap[U8]] ref if keep(y) => None\n"
    "    | let z: Box[A] iso => None\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this case can bind the match operand as Box[A ref] iso, but an earlier "
    "case can expose it as Box[Wrap[U8 val] ref] ref and fall through; these "
    "capabilities can't alias one object");
}

TEST_F(MatchFallthroughTest, IntersectionTypeArgsIsoRefAlias)
{
  const char* src =
    "trait C1\n"
    "trait C2\n"
    "class Box[X]\n"
    "  var v: U8 = 0\n"
    "class Holder[X: C1, A: C2]\n"
    "  var stash: (Box[X] ref | None) = None\n"
    "  fun ref keep(y: Box[X] ref): Bool =>\n"
    "    stash = y\n"
    "    false\n"
    "  fun ref f(x: (Box[X] iso | Box[A] iso)) =>\n"
    "    match consume x\n"
    "    | let y: Box[X] ref if keep(y) => None\n"
    "    | let z: Box[A] iso => None\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this case can bind the match operand as Box[A ref] iso, but an earlier "
    "case can expose it as Box[X ref] ref and fall through; these capabilities "
    "can't alias one object");
}

TEST_F(MatchFallthroughTest, RecursiveAliasTypeArgIsoRefAlias)
{
  const char* src =
    "class Wrap[X]\n"
    "type R is (U8 | Wrap[R])\n"
    "class Cell[A]\n"
    "  var v: U8 = 0\n"
    "  fun get(): A ? => error\n"
    "interface Getter[B]\n"
    "  fun get(): (U8 | Wrap[B]) ?\n"
    "class Holder\n"
    "  var stash: (Cell[R] ref | None) = None\n"
    "  fun ref keep(y: Any ref): Bool =>\n"
    "    match y\n"
    "    | let c: Cell[R] ref => stash = c\n"
    "    end\n"
    "    false\n"
    "  fun ref f[A](x: (Cell[A] iso | Getter[A] iso)) =>\n"
    "    match consume x\n"
    "    | let y: Getter[A] ref if keep(y) => None\n"
    "    | let z: Cell[A] iso => None\n"
    "    end\n";

  TEST_ERRORS_1(src,
    "this case can bind the match operand as Cell[A #any] iso, but an earlier "
    "case can expose it as Getter[A #any] ref and fall through; these "
    "capabilities can't alias one object");
}

TEST_F(MatchFallthroughTest, EphemeralTypeArgInDefinition)
{
  const char* src =
    "class C\n"
    "class G[X: #any*]\n"
    "trait T[X: #any*]\n"
    "  fun ref me(): Any ref\n"
    "type Iso is C iso^\n"
    "trait T2[X: #any*] is T[X]\n"
    "class Eph is T[C iso^]\n"
    "  fun ref me(): Any ref => this\n"
    "class Plain is T[C iso]\n"
    "  fun ref me(): Any ref => this\n"
    "class Deep is T2[Iso]\n"
    "  fun ref me(): Any ref => this\n"
    "class Generic[X] is T2[(Iso | X)]\n"
    "  fun ref me(): Any ref => this\n"
    "class Bang[X: #any*] is T[X!]\n"
    "  fun ref me(): Any ref => this\n"
    "class NestedBang[X: #any*, Y] is T[(G[X!], Y)]\n"
    "  fun ref me(): Any ref => this\n"
    "interface WithEph\n"
    "  fun g(): G[C iso^]\n"
    "interface WithArg[X: #any*]\n"
    "  fun g(): G[X]\n"
    "class InInterface is T[WithEph]\n"
    "  fun ref me(): Any ref => this\n"
    "class Keep\n"
    "  var kept: (Any ref | None) = None\n"
    "  fun ref keep(a: Any ref): Bool => kept = a; false\n"
    "  fun ref in_trait(x: Eph iso) =>\n"
    "    match consume x\n"
    "    | let t: T[C iso^] ref if keep(t.me()) => None\n"
    "    | let k: Eph iso => None\n"
    "    end\n"
    "  fun ref without_ephemeral(x: Plain iso) =>\n"
    "    match consume x\n"
    "    | let t: T[C iso] ref if keep(t.me()) => None\n"
    "    | let k: Plain iso => None\n"
    "    end\n"
    "  fun ref through_a_trait(x: Deep iso) =>\n"
    "    match consume x\n"
    "    | let t: T[C iso^] ref if keep(t.me()) => None\n"
    "    | let k: Deep iso => None\n"
    "    end\n"
    "  fun ref generic_class(x: Generic[U8] iso) =>\n"
    "    match consume x\n"
    "    | let t: T[(C iso^ | U8)] ref if keep(t.me()) => None\n"
    "    | let k: Generic[U8] iso => None\n"
    "    end\n"
    "  fun ref aliased(x: Bang[C iso^] iso) =>\n"
    "    match consume x\n"
    "    | let t: T[C iso] ref if keep(t.me()) => None\n"
    "    | let k: Bang[C iso^] iso => None\n"
    "    end\n"
    "  fun ref nested_aliased(x: NestedBang[C iso^, U8] iso) =>\n"
    "    match consume x\n"
    "    | let t: T[(G[C iso], U8)] ref if keep(t.me()) => None\n"
    "    | let k: NestedBang[C iso^, U8] iso => None\n"
    "    end\n"
    "  fun ref interface_arg(x: InInterface iso) =>\n"
    "    match consume x\n"
    "    | let t: T[WithArg[C iso^]] ref if keep(t.me()) => None\n"
    "    | let k: InInterface iso => None\n"
    "    end\n"
    "  fun ref class_first(x: T[C iso^] iso) =>\n"
    "    match consume x\n"
    "    | let k: Eph ref if keep(k.me()) => None\n"
    "    | let t: T[C iso^] iso => None\n"
    "    end\n";

  const char* errs[] = {
    "this case can bind the match operand as Eph iso, but an earlier case can "
    "expose it as T[C iso^] ref and fall through; these capabilities can't "
    "alias one object",
    "this case can bind the match operand as Plain iso, but an earlier case "
    "can expose it as T[C iso] ref and fall through; these capabilities can't "
    "alias one object",
    "this case can bind the match operand as Deep iso, but an earlier case can "
    "expose it as T[C iso^] ref and fall through; these capabilities can't "
    "alias one object",
    "this case can bind the match operand as Generic[U8 val] iso, but an "
    "earlier case can expose it as T[(C iso^ | U8 val)] ref and fall through; "
    "these capabilities can't alias one object",
    "this case can bind the match operand as Bang[C iso^] iso, but an earlier "
    "case can expose it as T[C iso] ref and fall through; these capabilities "
    "can't alias one object",
    "this case can bind the match operand as NestedBang[C iso^, U8 val] iso, "
    "but an earlier case can expose it as T[(G[C iso] ref, U8 val)] ref and "
    "fall through; these capabilities can't alias one object",
    "this case can bind the match operand as InInterface iso, but an earlier "
    "case can expose it as T[WithArg[C iso^] ref] ref and fall through; these "
    "capabilities can't alias one object",
    "this case can bind the match operand as T[C iso^] iso, but an earlier "
    "case can expose it as Eph ref and fall through; these capabilities can't "
    "alias one object",
    NULL
  };
  const char* guard_note = "the earlier case binds it here, and its guard can "
    "keep it; if the guard only reads it, test it with an if in one case body "
    "and put the later case's code in the else branch";
  DO(test_expected_errors(src, "expr", errs));
  for(size_t i = 0; i < 8; i++)
  {
    size_t err_line = 31 + i * 5;
    DO(check_error_info(i, err_line, 7, guard_note, err_line - 1, 7));
  }
}

// X is only a T, Y is only an S, and Z is both. A value of a type parameter is
// a value of at least one member of its constraint. See ponylang/ponyc#9030.
static const char* const members_prelude =
  "trait T\n"
  "trait S\n"
  "class X is T\n"
  "  new iso create() => None\n"
  "class Y is S\n"
  "  new iso create() => None\n"
  "class Z is (T & S)\n"
  "  new iso create() => None\n"
  "class V\n"
  "  fun eq(that: T box): Bool => false\n"
  "type XY is (X iso | Y iso)\n"
  "type XYVal is (X val | Y val)\n"
  "type Same[A: XYVal] is A\n"
  "type TA is (T val, Any val)\n"
  "type TR is (T val, Any ref)\n"
  "type TV is (T val, T val)\n"
  "type TS is (T val, S ref)\n"
  "type Numbers is ((Number, Number) | None)\n";

static std::string members_src(const std::string& method)
{
  return with_prelude(
    (members_prelude + ("primitive P\n" + method)).c_str());
}

static std::string members_match(const std::string& signature,
  const std::string& first, const std::string& second)
{
  return members_src("  fun g" + signature + " =>\n"
    "    match consume x\n"
    "    | " + first + " if Steal(a) => None\n"
    "    | " + second + " => None\n"
    "    end");
}

// Returns a union of 70 classes, and adds the classes to `src`.
static std::string many_classes(std::string& src, const std::string& cap)
{
  std::string members;

  for(int i = 0; i < 70; i++)
  {
    std::string name = "K" + std::to_string(i);
    src += "class " + name + "\n";
    members += (i > 0 ? " | " : "") + name + " " + cap;
  }

  return members;
}

// Returns a constraint that combines nine classes with nine traits, and adds
// them to `src`. That's more combinations than the check compares. K8 is an S,
// and the other classes are a T. `extra` is in both unions of the constraint.
static std::string too_many_combinations(std::string& src,
  const std::string& cap, const std::string& extra = "")
{
  std::string classes;
  std::string traits;

  for(int i = 0; i < 9; i++)
  {
    std::string n = std::to_string(i);
    std::string sep = (i > 0) ? " | " : "";
    src += "trait R" + n + "\nclass K" + n + " is (" + ((i < 8) ? "T" : "S") +
      " & R" + n + ")\n";
    classes += sep + "K" + n + " " + cap;
    traits += sep + "R" + n + " " + cap;
  }

  return "((" + classes + extra + ") & (" + traits + extra + "))";
}

TEST_F(MatchFallthroughTest, TypeParamConstraintMembersAreCheckedSeparately)
{
  const char* const t = "let a: T val";
  const char* const s = "let b: S ref";

  const char* const srcs[][3] =
  {
    {"[A: (X iso | Y iso)](x: A)", t, s},
    {"[A: XY](x: A)", t, s},
    {"[A: (X iso | Y iso), B: A](x: B)", t, s},
    {"[A: (X iso | Y iso)](x: iso->A)", t, s},
    {"[A: (X iso | Y iso)](x: (A | None))", t, s},
    {"[A: (X iso | Y iso)](x: (A, U8))", "(let a: T val, let n: U8)",
      "(let b: S ref, let n: U8)"},
    {"[A: ((X iso | Y iso) & Any iso)](x: A)", t, s},
    // The capability of a member rules out others that the Any allows.
    {"[A: ((X val | Y ref) & Any #any)](x: (X iso | Y iso))", "let a: A",
      "let b: (X val | Y ref)"},
    {"[A: (Any #read & (X val | Y ref))](x: (X iso | Y iso))", "let a: A",
      "let b: (X val | Y ref)"},
    {"[A: (X val | Y ref)](x: (X iso | Y iso))", "let a: A",
      "let b: (X val | Y ref)"},
    {"[A: (X val | Y ref)](x: (X iso | Y iso))", "let a: (X val | Y ref)",
      "let b: A"},
    {"[A: (X val | Y ref)](x: Any iso)", "(let a: A, _)",
      "(let b: (X val | Y ref), _)"},
    // No member of Q is both a T and an S.
    {"[Q: (X val | Y val)](x: (Q, C iso))", "(let m: T val, let a: C ref)",
      "(let n: S val, let b: C val)"},
    {"[Q: (X val | Y val)](x: (C iso, Q))", "(let a: C ref, let m: T val)",
      "(let b: C val, let n: S val)"},
    // The same for a Q behind an alias or in a union, and for a union that has
    // no type parameter.
    {"[Q: XYVal](x: (T val, C iso))", "(let m: Same[Q], let a: C ref)",
      "(let n: S val, let b: C val)"},
    {"[Q: XYVal](x: (T val, C iso))", "(let m: (Q | None), let a: C ref)",
      "(let n: S val, let b: C val)"},
    {"(x: (T val, C iso))", "(let m: (X val | Y val), let a: C ref)",
      "(let n: S val, let b: C val)"},
    {"(x: (T val, C iso))", "(let m: XYVal, let a: C ref)",
      "(let n: S val, let b: C val)"},
    {"(x: (T val, C iso))", "(let n: S val, let a: C ref)",
      "(let m: XYVal, let b: C val)"},
    {"[A: (X iso | Y iso)](x: ((A, U8), U8))", "((let a: T val, _), _)",
      "((let b: S ref, _), _)"},
    {"[A: (X iso | Y iso), B: (X val | D ref)](x: (A, U8))", "let a: Any val",
      "(let b: B, _)"},
    // Only the Any tag member can hold a tuple.
    {"[A: (Any tag | X iso)](x: (X iso, X iso))", "let a: A",
      "(let b: X iso, _)"},
    // An Any iso can be a tuple with one object in both elements. The member of
    // A that conflicts shares no value with element 0 of the other case.
    {"[A: (Z ref | T val)](x: Any iso)", "(let n: X val, let a: X val)",
      "(let c: A, _)"},
    {"[A: (X ref | Y tag)](x: Any iso)", "(let a: A, _)",
      "(let k: Y tag, let b: X iso)"},
    {"[A: (X ref | Y tag)](x: (Any iso, U8))", "((let a: A, _), _)",
      "((let k: Y tag, let b: X iso), _)"},
    // The X iso and the Any iso are separate elements of the operand, so they
    // can't be one object.
    {"[B: (X val | Y ref)](x: (X iso, Any iso))", "let a: TA",
      "(let b: B, (_, _))"},
    {"[B: (X val | Y ref)](x: (X iso, Any iso))", "let a: TR",
      "(let b: B, (_, _))"},
    // M, K, L and N have too many combinations of members to check each one.
    {"[M: Number, K: Number, L: Number, N: Number, A: (X iso | Y iso)]"
      "(x: (M, K, L, N, A))",
      "(let m: Any val, let k: Any val, let l: Any val, let n: Any val, "
      "let a: T val)",
      "(let m: Any val, let k: Any val, let l: Any val, let n: Any val, "
      "let b: S ref)"}
  };

  for(auto& src : srcs)
  {
    SCOPED_TRACE(src[0]);
    std::vector<std::string> errors;
    EXPECT_TRUE(compiles(members_match(src[0], src[1], src[2]), &errors))
      << (errors.empty() ? "" : errors[0]);
  }
}

TEST_F(MatchFallthroughTest, TypeParamConstraintMemberThatReachesBothCases)
{
  const char* const t = "let a: T val";
  const char* const s = "let b: S ref";

  const char* const srcs[][3] =
  {
    {"[A: (Z iso | Y iso)](x: A)", t, s},
    {"[A: (X iso | Z iso)](x: (A | None))", t, s},
    {"[A: (X iso | Z iso)](x: iso->A)", t, s},
    {"[A: (X iso | Z iso)](x: (A, U8))", "(let a: T val, let n: U8)",
      "(let b: S ref, let n: U8)"},
    {"[A: (X val | Y ref)](x: (X iso | Y iso))", "let a: A",
      "let b: (X ref | Y ref)"},
    {"[A: (X val | Y ref)](x: (X iso | Y iso))", "let a: (X ref | Y ref)",
      "let b: A"},
    {"[A: ((X iso | Z iso) & Any iso)](x: A)", t, s},
    {"[Q: (X val | Z val)](x: (Q, C iso))", "(let m: T val, let a: C ref)",
      "(let n: S val, let b: C val)"},
    {"[Q: (X val | Z val)](x: (T val, C iso))",
      "(let m: (Q | None), let a: C ref)", "(let n: S val, let b: C val)"},
    {"(x: (T val, C iso))", "(let m: (X val | Z val), let a: C ref)",
      "(let n: S val, let b: C val)"},
    // The combinations in the tuple don't count toward a limit.
    {"(x: (Any val, C iso))", "(let m: Numbers, let a: C ref)",
      "(let n: Any val, let b: C val)"},
    // An Any iso can be a tuple with one object in both elements.
    {"[A: (X ref | Y ref)](x: Any iso)", "(let a: A, _)", "(_, let b: X iso)"},
    {"[A: (X ref | Y tag)](x: Any iso)", "(let a: A, _)",
      "(let k: X tag, let b: X iso)"},
    {"[A: (Y tag | X ref)](x: Any iso)", "(let a: A, _)",
      "(let k: X tag, let b: X iso)"},
    {"[B: (X iso | Y tag)](x: Any iso)", "(_, let a: X ref)",
      "(let b: B, _)"},
    {"[B: (Y tag | X iso)](x: Any iso)", "(_, let a: X ref)",
      "(let b: B, _)"},
    {"[A: (X iso | Z iso)](x: ((A, U8), U8))", "((let a: T val, _), _)",
      "((let b: S ref, _), _)"},
    {"[A: (X iso | D iso), B: (X val | D ref)](x: (A, U8))", "let a: Any val",
      "(let b: B, _)"},
    {"[A: (Any val | X iso)](x: (X iso, X iso))", "let a: A",
      "(let b: X iso, _)"},
    {"[B: (X val | T ref)](x: (X iso, Any iso))", "let a: TA",
      "(let b: B, (_, _))"}
  };

  for(auto& src : srcs)
  {
    SCOPED_TRACE(src[0]);
    std::vector<std::string> errors;
    EXPECT_FALSE(compiles(members_match(src[0], src[1], src[2]), &errors));
    ASSERT_FALSE(errors.empty());
    EXPECT_NE(std::string::npos, errors[0].find("this case can ")) << errors[0];
    EXPECT_NE(std::string::npos, errors[0].find(conflict)) << errors[0];
  }
}

// Both captures are whole tuples, and only their second elements conflict.
TEST_F(MatchFallthroughTest, OnlyLaterElementOfWholeTuplesConflicts)
{
  TEST_ERRORS_1(members_match("(x: (Z iso, Z iso))", "let a: TV",
    "let b: TS").c_str(), conflict);
}

// A can only be one type, a Z val or a Z ref, because Z has a constructor. The
// comparison of the whole types finds no conflict, and that must decide it: the
// Z val member conflicts with the T ref member.
TEST_F(MatchFallthroughTest, TypeParamInBothCasesIsComparedWhole)
{
  TEST_COMPILE(members_match("[A: (Z #any & (Z val | T ref))](x: Z iso)",
    "let a: A", "let b: A").c_str());
}

// A can be a (Z val | Z ref), but no Z is an X.
TEST_F(MatchFallthroughTest, TypeParamThatCanBeUnionInBothCases)
{
  TEST_ERRORS_1(members_match("[A: (Z val | T ref)](x: Z iso)", "let a: A",
    "let b: A").c_str(), conflict);

  TearDown();
  SetUp();
  TEST_COMPILE(members_match("[A: (Z val | X ref)](x: Z iso)", "let a: A",
    "let b: A").c_str());
}

// The members of A's constraint don't count toward the limit on the members of
// the operand's own union.
TEST_F(MatchFallthroughTest, LargeConstraintDoesntStopSplittingTheOperand)
{
  std::string src;
  std::string constraint = many_classes(src, "val");
  src += members_match("[A: (" + constraint + ")](x: (X iso | Y iso | A))",
    "let a: T val", "let b: S ref");
  TEST_COMPILE(src.c_str());
}

// The members of a union don't count toward the limit on combinations, also
// when it's the constraint of a type parameter in another constraint.
TEST_F(MatchFallthroughTest, LargeConstraintInsideConstraintIsSplit)
{
  std::string src;
  std::string constraint = many_classes(src, "iso");
  src += members_match("[A: (X iso | Y iso | " + constraint +
    "), B: (A | None)](x: B)", "let a: T val", "let b: S ref");
  TEST_COMPILE(src.c_str());
}

TEST_F(MatchFallthroughTest, TooManyCombinationsInConstraintMayConflict)
{
  struct Case
  {
    const char* cap;
    const char* extra;
    const char* operand;
    const char* first;
    const char* second;
    const char* err;
  } const cases[] =
  {
    // Valid: no class is both a T and an S.
    {"iso", "", "A", "let a: T val", "let b: S ref",
      "this case may bind the match operand as S ref while an earlier case "
      "exposes it as T val and falls through"},
    {"val", "", "(K0 iso | K1 iso)", "let a: A", "let b: K0 ref",
      "this case may bind the match operand as K0 ref while an earlier case "
      "exposes it as A val and falls through"},
    {"val", "", "(K0 iso | K1 iso)", "let a: K0 ref", "let b: A",
      "this case may bind the match operand as A val while an earlier case "
      "exposes it as K0 ref and falls through"},
    // The conflict is between two elements that can hold one object.
    {"val", "", "Any iso", "(let a: A, _)", "(_, let b: X iso)",
      "this case may bind an element of the match operand as X iso while an "
      "earlier case exposes it as A val and falls through"},
    {"val", "", "Any iso", "(_, let a: X iso)", "(let b: A, _)",
      "this case may bind an element of the match operand as A val while an "
      "earlier case exposes it as X iso and falls through"},
    // The tuple patterns capture elements of an operand that isn't a tuple.
    {"val", " | Any iso", "A", "(let a: C ref, _)", "(let b: C val, _)",
      "this case may bind an element of the match operand as C val while an "
      "earlier case exposes it as C ref and falls through"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.err);
    TearDown();
    SetUp();
    std::string src;
    std::string constraint = too_many_combinations(src, c.cap, c.extra);
    src += members_match("[A: " + constraint + "](x: " + c.operand + ")",
      c.first, c.second);
    DO(test_expected_error_with_frame(src.c_str(), "expr", c.err,
      reach_stopped));
  }
}

// Each constraint in the chain has all the members of the two before it. The
// program is valid: no class is both a T and an S.
TEST_F(MatchFallthroughTest, TooManyMembersInConstraintChainMayConflict)
{
  std::string params = "A0: X iso, A1: Y iso";

  for(size_t i = 2; i <= 20; i++)
    params += ", A" + std::to_string(i) + ": (A" + std::to_string(i - 1) +
      " | A" + std::to_string(i - 2) + ")";

  std::string src = members_match("[" + params + "](x: A20)", "let a: T val",
    "let b: S ref");

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind the match operand as S ref while an earlier case "
    "exposes it as T val and falls through", reach_stopped));
}

// A value pattern exposes the operand to its eq(), here as a T box.
TEST_F(MatchFallthroughTest, TypeParamOperandExposedByValuePattern)
{
  const std::string body = " iso | Y iso)](x: A, v: V) =>\n"
    "    match consume x\n"
    "    | v => None\n"
    "    | let b: S iso => None\n"
    "    end";

  TEST_COMPILE(members_src("  fun g[A: (X" + body).c_str());

  TearDown();
  SetUp();
  TEST_ERRORS_1(members_src("  fun g[A: (Z" + body).c_str(), conflict);
}

// For the whole types, a value can reach both cases. For the GrowBare member,
// the check stops before it decides, and no other member conflicts.
TEST_F(MatchFallthroughTest, StoppedReachabilityOfConstraintMemberMayConflict)
{
  std::string src = std::string(stop_prelude) +
    "trait T\n"
    "trait S\n"
    "class OnlyT is T\n"
    "class OnlyS is S\n"
    "primitive P\n"
    "  fun f[A: (OnlyT iso | OnlyS iso | GrowBare[P1] iso),\n"
    "    B: (T val | LoopI val), C: (S ref | GrowBare[P1] ref)](x: A)\n"
    "  =>\n"
    "    match consume x\n"
    "    | let a: B if Steal(a) => None\n"
    "    | let b: C => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind the match operand as C ref while an earlier case "
    "exposes it as B val and falls through", reach_stopped));
}

// As above, but the conflict is in the element after the one that decides
// whether a value reaches both cases.
TEST_F(MatchFallthroughTest, StoppedReachabilityOfOtherElementMayConflict)
{
  std::string src = std::string(stop_prelude) +
    "trait T\n"
    "trait S\n"
    "class OnlyT is T\n"
    "class OnlyS is S\n"
    "class D\n"
    "primitive P\n"
    "  fun f[A: (OnlyT val | OnlyS val | GrowBare[P1] val),\n"
    "    B: (T val | LoopI val), C: (S val | GrowBare[P1] val)]\n"
    "    (x: (A, D iso))\n"
    "  =>\n"
    "    match consume x\n"
    "    | (let a: B, let d: D ref) if Steal(d) => None\n"
    "    | (let b: C, let d: D val) => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind an element of the match operand as D val while an "
    "earlier case exposes it as D ref and falls through", reach_stopped));
}

// For the whole types, the check stops before it decides. For each member of A
// it either decides that no value reaches both cases or finds no conflict.
TEST_F(MatchFallthroughTest, StoppedReachabilityIsDecidedByConstraintMembers)
{
  std::string src = std::string(stop_prelude) +
    "class D\n"
    "primitive P\n"
    "  fun f[A: (D iso | LoopI val)](x: (D iso | GrowBare[P1] iso)) =>\n"
    "    match consume x\n"
    "    | let a: A if Steal(a) => None\n"
    "    | let b: GrowBare[P1] val => None\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

// An Any iso can be a tuple with one object in both elements. The check of the
// element with the exposure, or of the one with the use, stops before it
// decides.
TEST_F(MatchFallthroughTest, StoppedReachabilityAcrossElementsMayConflict)
{
  const char* const cases[][3] =
  {
    {"(let a: LoopI ref, _)", "(let c: GrowBare[P1] tag, let b: E iso)",
      "this case may bind an element of the match operand as E iso while an "
      "earlier case exposes it as LoopI ref and falls through"},
    {"(let a: E ref, let c: LoopI tag)", "(_, let b: GrowBare[P1] iso)",
      "this case may bind an element of the match operand as GrowBare[P1 val] "
      "iso while an earlier case exposes it as E ref and falls through"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();
    std::string src = std::string(stop_prelude) +
      "primitive P\n"
      "  fun f(x: Any iso) =>\n"
      "    match consume x\n"
      "    | " + c[0] + " if Steal(a) => None\n"
      "    | " + c[1] + " => None\n"
      "    end";
    DO(test_expected_error_with_frame(src.c_str(), "expr", c[2],
      reach_stopped));
  }
}

// With 16 links, the comparison of the Any iso with the first tuple pattern
// stops at the depth limit before it decides.
TEST_F(MatchFallthroughTest, StoppedReachabilityOfAnyWithTupleMayConflict)
{
  for(const char* operand : {"Any iso", "A"})
  {
    for(size_t links = 15; links <= 16; links++)
    {
      SCOPED_TRACE(operand + std::to_string(links));
      TearDown();
      SetUp();
      std::string params;

      for(size_t i = 1; i <= links; i++)
        params += "A" + std::to_string(i) + ": (A" + std::to_string(i + 1) +
          " & Any #send), ";

      std::string src = members_match("[" + params + "A" +
        std::to_string(links + 1) + ": D val, A: (Any iso | X val)](x: " +
        operand + ")", "(let a: C val, let k: A1)", "(let b: C ref, _)");

      if(links == 15)
      {
        TEST_ERRORS_1(src.c_str(), conflict);
      } else {
        DO(test_expected_error_with_frame(src.c_str(), "expr",
          "this case may bind an element of the match operand as C ref while "
          "an earlier case exposes it as C val and falls through",
          reach_stopped));
      }
    }
  }
}

// Neither case tests element 0, so its type doesn't make the conflict
// undecided, even though its constraint has too many combinations to split.
TEST_F(MatchFallthroughTest, ConstraintOfIgnoredElementDoesntMatter)
{
  std::string src;
  std::string constraint = too_many_combinations(src, "val");
  src += members_match("[B: " + constraint + "](x: (B, C iso))",
    "(_, let a: C ref)", "(_, let b: C val)");

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case can bind an element of the match operand as C val, but an "
    "earlier case can expose it as C ref and fall through",
    "the earlier case binds it here"));
}

// The captures are tuples that go on below the longest path that the check
// follows.
TEST_F(MatchFallthroughTest, ConflictBelowTheLongestPathInWholeTuples)
{
  std::string operand = "C iso";
  std::string a = "C val";
  std::string b = "C ref";

  for(int i = 0; i < 17; i++)
  {
    operand = "(" + operand + ", U8)";
    a = "(" + a + ", U8)";
    b = "(" + b + ", U8)";
  }

  std::string src = with_prelude(("type DA is " + a + "\ntype DB is " + b +
    "\nprimitive P\n"
    "  fun f(x: " + operand + ") =>\n"
    "    match consume x\n"
    "    | let a: DA if Steal(a) => None\n"
    "    | let b: DB => None\n"
    "    end").c_str());

  TEST_ERRORS_1(src.c_str(), conflict);
}

// The operand has too many alternatives to compare one at a time, so its whole
// type is compared with each tuple pattern. That check stops before it decides.
TEST_F(MatchFallthroughTest, StoppedReachabilityOfWholeOperandMayConflict)
{
  std::string src = stop_prelude;
  std::string classes = many_classes(src, "iso");
  src +=
    "primitive P\n"
    "  fun f(x: ((GrowBare[P1] iso, E iso) | " + classes + ")) =>\n"
    "    match consume x\n"
    "    | (let l: LoopI ref, let a: E val) if Steal(a) => None\n"
    "    | (_, let b: E ref) => None\n"
    "    end";

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "this case may bind an element of the match operand as E ref while an "
    "earlier case exposes it as E val and falls through", reach_stopped));
}

// If another member of a union is a supertype of its ephemeral member, a
// capture or a parameter never holds the ephemeral one. So the check gives the
// same result for `(C iso^ | C val)` as for `C val`.
TEST_F(MatchFallthroughTest, UnionWithEphemeralMemberIsTheTypeThatItHolds)
{
  struct
  {
    const char* earlier;
    const char* later;

    // A part of the error, or NULL if the match is valid.
    const char* error;
  } cases[] =
  {
    {"C val", "C val", NULL},
    {"(C iso^ | C val)", "C val", NULL},
    {"C val", "(C iso^ | C val)", NULL},
    {"(C val | C iso^)", "(C iso^ | C val)", NULL},
    {"Held", "C val", NULL},
    {"(C iso^ | I val)", "C val", NULL},
    {"(C iso^ | C box)", "C ref", NULL},
    {"(C trn^ | C box)", "C ref", NULL},

    {"C val", "C iso", "can expose it as C val and fall through"},
    {"(C iso^ | C val)", "C iso", "can expose it as C val and fall through"},
    {"(C iso^ | C val)", "C ref", "can expose it as C val and fall through"},
    {"C ref", "(C iso^ | C val)",
      "as C val, but an earlier case can expose it as C ref"}
  };

  // EARLIER and LATER are the types of the captures. EqEarlier takes an
  // EARLIER, EqLater takes a LATER, and EqTuple takes an EARLIER in a tuple.
  const char* matches[] =
  {
    "    match consume x\n"
    "    | EqEarlier => None\n"
    "    | let b: LATER => None\n"
    "    end\n",

    "    match (consume x, U8(1))\n"
    "    | (EqEarlier, _) => None\n"
    "    | (let b: LATER, _) => None\n"
    "    end\n",

    "    match consume x\n"
    "    | let a: EARLIER if Steal(a) => None\n"
    "    | let b: LATER => None\n"
    "    end\n",

    "    match (consume x, U8(1))\n"
    "    | EqTuple => None\n"
    "    | (let b: LATER, _) => None\n"
    "    end\n",

    "    match (consume x, U8(1))\n"
    "    | (let a: EARLIER, Probe(a)) => None\n"
    "    | (let b: LATER, _) => None\n"
    "    end\n",

    "    match (consume x, U8(1))\n"
    "    | (let a: EARLIER, _) if Steal(a) => None\n"
    "    | (let b: LATER, _) => None\n"
    "    end\n",

    "    match consume x\n"
    "    | let a: EARLIER if Steal(a) => None\n"
    "    | EqLater => None\n"
    "    end\n"
  };

  for(const auto& c : cases)
  {
    for(const char* match : matches)
    {
      std::string src = with_prelude((std::string("interface I\n"
        "type Held is (C iso^ | C val)\n"
        "primitive EqEarlier\n"
        "  fun eq(that: EARLIER): Bool => false\n"
        "  fun ne(that: EARLIER): Bool => true\n"
        "primitive EqLater\n"
        "  fun eq(that: LATER): Bool => false\n"
        "  fun ne(that: LATER): Bool => true\n"
        "primitive EqTuple\n"
        "  fun eq(that: (EARLIER, U8)): Bool => false\n"
        "  fun ne(that: (EARLIER, U8)): Bool => true\n"
        "primitive Probe\n"
        "  fun apply(x: Any tag): U8 => 0\n"
        "primitive P\n"
        "  fun f(x: C iso) =>\n") + match).c_str());

      for(size_t at; (at = src.find("EARLIER")) != std::string::npos;)
        src.replace(at, 7, c.earlier);

      for(size_t at; (at = src.find("LATER")) != std::string::npos;)
        src.replace(at, 5, c.later);

      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}

TEST_F(MatchFallthroughTest, UnionWithEphemeralTypeParameterIsTheTypeThatItHolds)
{
  std::string src = with_prelude(
    "primitive P\n"
    "  fun f[T: C iso](x: T) =>\n"
    "    match consume x\n"
    "    | let a: (T^ | C val) if Steal(a) => None\n"
    "    | let b: C val => None\n"
    "    end");

  TEST_COMPILE(src.c_str());
}

// Without the ephemeral members, the tuples have the same type at C, and join.
TEST_F(MatchFallthroughTest, UnionOfTuplesWithEphemeralMemberIsTheTypeThatItHolds)
{
  for(const char* later : {"C val", "C iso"})
  {
    std::string src = with_prelude((std::string(
      "class A\n"
      "class B\n"
      "type Pair is ((A, (C iso^ | C val)) | (B, C val))\n"
      "primitive Eq\n"
      "  fun eq(that: Pair): Bool => false\n"
      "  fun ne(that: Pair): Bool => true\n"
      "primitive P\n"
      "  fun f(x: ((A, C iso) | (B, C iso))) =>\n"
      "    match consume x\n"
      "    | Eq => None\n"
      "    | (let a: A, let c: ") + later + ") => None\n"
      "    | (let b: B, let c: " + later + ") => None\n"
      "    end").c_str());
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(strcmp(later, "C val") == 0)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), conflict);
    }
  }
}

// The first case keeps an alias of the C in a value pattern. If each value that
// can get to the second case from there matches all of the first one, the first
// case doesn't fall through for it.
TEST_F(MatchFallthroughTest, CaseThatTakesEachSharedValueDoesntFallThrough)
{
  // `$` in the first case stands for the call that keeps the alias.
  struct
  {
    const char* operand;
    const char* first;
    const char* second;
    bool conflict;
  } const cases[] = {
    // What comes after the value pattern.
    {"(Q | None), U8", "($; Q), _", "Q, _", false},
    {"(Q | None), U8", "($; Q), let y: U8", "Q, _", false},
    {"(Q | None), U8", "($; Q), let _: U8", "Q, _", false},
    {"(Q | None), U8", "($; Q), U8(1)", "Q, _", true},
    {"(Q | None), (U8 | None)", "($; Q), let y: U8", "Q, _", true},
    {"(Q | None), (U8 | None)", "($; Q), let y: U8", "Q, let z: U8", false},
    {"(Q | None), (U8 | None)", "($; Q), let y: U8", "Q, None", true},
    {"(Q | None), (U8 | None)", "($; Q), let y: (U8 | None)", "_, _", false},
    {"(Q | None), (U8, U8)", "($; Q), (let y: U8, _)", "Q, _", false},
    {"(Q | None), (U8, (U8 | None))", "($; Q), (_, let y: U8)", "Q, _", true},
    {"(Q | None), (U8, (U8 | None))", "($; Q), (_, let y: U8)",
      "Q, (_, let z: U8)", false},
    {"(Q | None), (Q | R)", "($; Q), R", "Q, _", true},
    {"(Q | None), (Q | R)", "($; Q), R", "Q, R", false},
    // A tuple takes only tuples of its size, even if it ignores the elements.
    {"(Q | None), (U8 | (U8, U8))", "($; Q), (_, _)", "Q, _", true},
    {"(Q | None), (U8 | (U8, U8))", "($; Q), (_, _)", "Q, let z: U8", true},
    {"(Q | None), (U8 | (U8, U8))", "($; Q), (_, _)", "Q, (_, _)", false},
    {"(Q | None), ((U8, U8) | (U8, U8, U8))", "($; Q), (_, _)", "Q, _", true},
    {"(Q | None), ((U8, U8) | (U8, U8, U8))", "($; Q), (_, _)", "Q, (_, _, _)",
      true},
    {"(Q | None), Any val", "($; Q), (_, _)", "Q, _", true},
    {"(Q | None), Any val", "($; Q), (_, _)", "Q, (_, _)", false},
    {"(Q | None), Any val", "($; Q), (_, (_, _))", "Q, (let z: U8, _)", true},
    {"(Q | None), Any val", "($; Q), (_, (_, _))", "Q, (_, (_, let z: U8))",
      false},
    {"(Q | None), (U8, U8)", "($; Q), (_, _)", "Q, _", false},
    // What comes before it has matched.
    {"(U8 | None), (Q | None)", "let y: U8, ($; Q)", "_, Q", false},
    {"(U8 | None), (Q | None)", "U8(1), ($; Q)", "_, Q", false},
    // The value pattern itself.
    {"(Q | R)", "($; Q)", "_", false},
    {"(Q | R)", "($; Wide)", "_", true},
    {"(Q | Wide)", "($; Wide)", "Wide", false},
    {"(Q | Wide)", "($; Wide)", "Q", true},
    {"Wrong", "($; Wrong)", "_", true},
    {"U8", "($; U8(1))", "_", true},
    {"(OfTag | None)", "($; OfTag)", "_", false},
    // A Bool. The second case must test it before it takes the C.
    {"Bool", "($; true)", "true", false},
    {"Bool", "($; true)", "false", true},
    {"Bool", "($; true)", "_", true},
    {"Bool", "($; true)", "let z: Bool", true},
    {"Bool", "($; true)", "(Take(consume c); true)", true},
    {"Bool, Bool", "($; true), _", "true, false", false},
    {"Bool, Bool", "($; true), false", "true, false", false},
    {"Bool, Bool", "($; true), false", "true, true", true},
    {"Bool, Bool", "($; true), false", "true, (Take(consume c); false)", true},
    {"Bool, Bool", "($; true), _", "true, (Take(consume c); false)", false},
    // A type parameter can be less than its constraint.
    {"(Q | None), A", "($; Q), let y: A", "Q, _", false},
    {"(Q | None), (U8 | None)", "($; Q), let y: A", "Q, let z: U8", true},
    {"(Q | None), A", "($; Q), let y: (U8 | None)", "Q, _", false},
    {"(Q | None), (U8 | None)", "($; Q), let y: Id[A]", "Q, let z: U8", true},
    {"(Q | None), (U8 | None | R)", "($; Q), let y: (A | R)", "Q, let z: U8",
      true},
    {"(Q | None), (U8 | None)", "($; Q), let y: box->A", "Q, let z: U8", true},
    {"(Q | None), ((U8 | None), U8)", "($; Q), let y: ((A, U8) | R)",
      "Q, (let z: U8, _)", true},
    // A type argument makes no difference, because both cases have the same.
    {"(Q | None), Any iso", "($; Q), let y: G[B] val", "Q, let z: G[B] iso",
      false},
    // The same type parameter, and a match ignores the capability.
    {"(Q | None), Any val", "($; Q), let y: D2 val", "Q, let z: D2 box", false},
    {"(Q | None), Any val", "($; Q), let y: Id[D2 val]", "Q, let z: D2 box",
      false},
    {"(Q | None), Any val", "($; Q), (let y: D2 val, _)",
      "Q, (let z: D2 box, _)", false},
    {"(Q | None), Any val", "($; Q), let y: D2 val", "Q, let z: (D2 box | U8)",
      true},
    {"(Q | None), Any val", "($; Q), let y: D2 val", "Q, let z: D3 box", true},
    // A type argument can take fewer values than its constraint.
    {"(Q | None), Any val", "($; Q), let y: D2 val", "Q, let z: Any box", true},
    // A match ignores capabilities.
    {"(Q | None), Any iso", "($; Q), let y: D val", "Q, let z: D iso", false},
    // Only the second case shows the type of the value.
    {"(Q | None), Any val", "($; Q), let y: U8", "Q, let z: U8", false},
    {"(Q | None), Any val", "($; Q), (let y: U8, _)", "Q, let z: Pair", false},
    {"(Q | None), Any val", "($; Q), (_, _)", "Q, let z: Pair", false},
    {"(Q | None), Any val", "($; Q), (_, _, _)", "Q, let z: Pair", true},
    {"(Q | None), Any val", "($; Q), (_, _)", "Q, let z: (Pair | (U8, Q))",
      false},
    {"(Q | None), Any val", "($; Q), (_, _)", "Q, let z: (Pair | U8)", true},
    {"(Q | None), Any val", "($; Q), (_, _)", "Q, let z: (Pair | (U8, Q, Q))",
      true},
    // Each element of a tuple that is an Any is an Any too. The operand can
    // show that, or the second case.
    {"(Q | None), (E val, U8)", "($; Q), (let y: Any val, _)",
      "Q, let z: Any val", false},
    {"(Q | None), (E val, U8)", "($; Q), (let y: Any val, _)", "Q, (_, _)",
      true},
    {"(Q | None), Any val", "($; Q), (let y: Any val, _)", "Q, (_, _)", false},
    {"(Q | None), Any val", "($; Q), (_, (let y: Any val, _))",
      "Q, (_, (_, _))", false},
    {"(Q | None), Any val", "($; Q), ((_, let y: Any val), _)", "Q, (_, _)",
      true},
    {"(Q | None), Any val", "($; Q), (let y: U8, _)", "Q, (_, _)", true},
    {"(Q | None), Any val", "($; Q), (let y: B, _)", "Q, (_, _)", true},
    {"(Q | None), Any val", "($; Q), (let y: Any val, _)", "Q, _", true},
    {"(Q | None), Any val", "($; Q), (let y: Any val, _)", "Q, (_, _, _)",
      true},
    {"(Q | None), ((NoSup | U8), U8)", "($; Q), (let y: Any val, _)",
      "Q, (_, _)", true},
    {"(Q | None), (Any val | ((NoSup | U8), U8))",
      "($; Q), (let y: Any val, _)", "Q, (_, _)", true},
    {"(Q | None), Any val", "($; Q), (let y: HasM val, _)", "Q, (_, _)", true},
    // The second case doesn't test an element that the first one does.
    {"(Q | None), Any val", "($; Q), let y: Pair", "Q, (let z: U8, _)", true},
    {"(Q | None), Any val", "($; Q), let y: ((U8, U8) | U8)",
      "Q, (let z: U8, _)", true},
    {"(Q | None), Any val", "($; Q), (let y: (Pair | None), _)",
      "Q, ((_, let z: U8), _)", true},
    // The type of a tuple isn't the type of its elements.
    {"(Q | None), B", "($; Q), (let y: B, _)", "Q, (_, _)", true},
    // This eq is false for its own primitive.
    {"(Q | None), (NotOwn | Q)", "($; Q), NotOwn", "Q, let z: NotOwn", true},
    // B can be a type that doesn't take the primitive.
    {"(Q | None), (OfArg[B] | Q)", "($; Q), OfArg[B]", "Q, let z: OfArg[B]",
      true},
    {"(Q | None), (Bool, U8)", "($; Q), (true, _)", "Q, ((true, _))", false}
  };

  for(auto& c : cases)
  for(bool guard : {false, true})
  {
    std::string first = c.first;
    first.replace(first.find("$"), 1, "Keep(r)");
    std::string src = with_prelude((
      "primitive Q\n"
      "primitive R\n"
      "primitive Wide\n"
      "  fun eq(that: (Wide | Q | R)): Bool => this is that\n"
      "primitive Wrong\n"
      "  fun eq(that: Wrong): Bool => false\n"
      "primitive OfTag\n"
      "  fun eq(that: OfTag tag): Bool => this is that\n"
      "primitive NotOwn\n"
      "  fun eq(that: Q): Bool => this is that\n"
      "primitive Take\n"
      "  fun apply(c: C iso) => None\n"
      "primitive OfArg[X]\n"
      "  fun eq(that: X): Bool => this is that\n"
      "class \\nosupertype\\ val NoSup\n"
      "interface HasM\n"
      "  fun m(): U8\n"
      "class G[X]\n"
      "type Id[X] is X\n"
      "type Pair is (U8, U8)\n"
      "class P\n"
      "  fun f[A: (U8 | None), B: Any val, D2: Any #any, D3: Any #any,\n"
      "    E](\n"
      "    x: (C iso, " +
      std::string(c.operand) + "), b: Bool) =>\n"
      "    match consume x\n"
      "    | (let r: C ref, " + first + ")" + (guard ? " if b" : "") +
      " => None\n"
      "    | (let c: C iso, " + c.second + ") => None\n"
      "    end").c_str());
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    // With a guard, the first case can always fall through.
    if(c.conflict || guard)
    {
      TEST_ERRORS_1(src.c_str(), conflict);
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}

// A subtype check that stops before it decides can't show that the first case
// takes the value.
TEST_F(MatchFallthroughTest, UndecidedWhetherCaseTakesValueMayConflict)
{
  struct
  {
    const char* operand;
    const char* first;
    const char* second;
  } const cases[] = {
    {"Any val", "let y: LoopI val", "let z: GrowBare[P1] val"},
    // A later element that the first case takes doesn't decide it.
    {"Any val, U8", "let y: LoopI val, _", "let z: GrowBare[P1] val, _"}
  };

  for(auto& c : cases)
  {
    std::string src = std::string(stop_prelude) +
      "class C\n"
      "primitive Q\n"
      "  fun f(x: (C iso, (Q | None), " + c.operand + ")) =>\n"
      "    match consume x\n"
      "    | (let r: C ref, (Steal(r); Q), " + c.first + ") => None\n"
      "    | (let c: C iso, Q, " + c.second + ") => None\n"
      "    end";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "this case may bind an element of the match operand as C iso while an "
      "earlier case exposes it as C ref and falls through", reach_stopped));
  }
}

// The first case takes each value, although the check of whether a value can
// reach both cases stops.
TEST_F(MatchFallthroughTest, CaseThatTakesValueOfUndecidedReachIsAccepted)
{
  std::string src = std::string(stop_prelude) +
    "class C\n"
    "primitive Q\n"
    "  fun f(x: (C iso, (Q | None), LoopI val)) =>\n"
    "    match consume x\n"
    "    | (let r: C ref, (Steal(r); Q), let y: LoopI val) => None\n"
    "    | (let c: C iso, Q, let z: GrowBare[P1] val) => None\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

// The check doesn't look inside a pattern that is 16 or more tuples deep,
// except for a `_` at exactly 16. So it assumes that the case can fall through
// there.
TEST_F(MatchFallthroughTest, ElementsBelowTheDepthLimitCanFallThrough)
{
  for(size_t depth : {3, 14, 15, 16, 17})
  for(bool ignored : {false, true})
  {
    std::string operand = "(U8 | None)", first = ignored ? "_" : "let y: U8";
    std::string second = "None";

    for(size_t i = 0; i < depth; i++)
    {
      operand = "(" + operand + ", U8)";
      first = "(" + first + ", _)";
      second = "(" + second + ", _)";
    }

    // The second case takes a None, and the first case takes that only if it
    // ignores the element.
    std::string src = with_prelude((
      "primitive Q\n"
      "primitive P\n"
      "  fun f(x: (C iso, (Q | None), " + operand + ")) =>\n"
      "    match consume x\n"
      "    | (let r: C ref, (Keep(r); Q), " + first + ") => None\n"
      "    | (let c: C iso, Q, " + second + ") => None\n"
      "    end").c_str());
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(ignored && (depth < 16))
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), conflict);
    }
  }
}
