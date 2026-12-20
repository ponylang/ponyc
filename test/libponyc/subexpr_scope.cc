#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

// A local declared in a sub-expression is visible only in that sub-expression
// (design/PONY_LANGUAGE_DESIGN.md).

// Compile to verify: the completeness pass, which runs after the expr pass,
// checks assignments and consumes.
#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

#define NO_DECL(name) "can't find declaration of '" name "'"

#define PRELUDE \
  "class D\n" \
  "  new create() => None\n" \
  "  fun dispose() => None\n" \
  "  fun ref update(i: U8, value: U8) => None\n" \
  "  fun pairs(): D => D\n" \
  "  fun has_next(): Bool => false\n" \
  "  fun next(): (U8, U8) => (0, 0)\n" \
  "class K\n" \
  "primitive P\n" \
  "  fun f(a: U8, b: U8 = 0): U8 => a + b\n" \
  "  fun k(a: K iso): U8 => 0\n"

#define IN_METHOD(body) \
  PRELUDE \
  "class T\n" \
  "  fun t(c: Bool, n: U8, arr: Array[U8]): U8 =>\n" \
  body


class SubExprScopeTest : public PassTest
{};


// Each form: `x` is declared in the sub-expression and used after it.
#define LEAK_TEST(name, body) \
  TEST_F(SubExprScopeTest, LocalEndsWith##name) \
  { \
    const char* src = IN_METHOD(body); \
    TEST_ERRORS_1(src, NO_DECL("x")); \
  }

LEAK_TEST(ParenthesizedSequence,
  "    let y: U8 = (let x: U8 = 1; x)\n"
  "    x")

LEAK_TEST(ParenthesizedStatement,
  "    (let x: U8 = 1; x)\n"
  "    x")

LEAK_TEST(CallArgument,
  "    P.f((let x: U8 = 1; x))\n"
  "    x")

LEAK_TEST(UnparenthesizedCallArgument,
  "    P.f(let x: U8 = 1; x)\n"
  "    x")

LEAK_TEST(NamedArgument,
  "    P.f(1 where b = (let x: U8 = 1; x))\n"
  "    x")

LEAK_TEST(UnparenthesizedNamedArgument,
  "    P.f(1 where b = let x: U8 = 1; x)\n"
  "    x")

LEAK_TEST(TupleElement,
  "    let p = ((let x: U8 = 1; x), U8(2))\n"
  "    x")

LEAK_TEST(Operand,
  "    let y = U8(1) + (let x: U8 = 1; x)\n"
  "    x")

LEAK_TEST(Receiver,
  "    let y = (let x: U8 = 1; x).u16()\n"
  "    x")

LEAK_TEST(PartialApplicationArgument,
  "    let g = P~f((let x: U8 = 1; x))\n"
  "    x")

LEAK_TEST(ArrayElement,
  "    let a = [(let x: U8 = 1; x); U8(2)]\n"
  "    x")

LEAK_TEST(ParenthesizedIfCondition,
  "    if (let x: U8 = 1; c) then x else 2 end")

LEAK_TEST(ParenthesizedElseIfCondition,
  "    if c then 1 elseif (let x: U8 = 1; c) then x else 2 end")

LEAK_TEST(ParenthesizedWhileConditionInBody,
  "    while (let x: U8 = 1; c) do x else 0 end")

LEAK_TEST(ParenthesizedWhileConditionInElse,
  "    while (let x: U8 = 1; c) do 0 else x end")

LEAK_TEST(PartiallyParenthesizedIfCondition,
  "    if (let x: U8 = 1); c then x else 2 end")

LEAK_TEST(ParenthesizedClauseInIfCondition,
  "    if (let x: U8 = 1; x == 1) and c then x else 2 end")

LEAK_TEST(RepeatCondition,
  "    repeat None until (let x: U8 = 1; c) end\n"
  "    x")

LEAK_TEST(UnparenthesizedMatchOperand,
  "    match let x: U8 = 1; n\n"
  "    | 1 => x\n"
  "    else 0 end")

LEAK_TEST(UpdateArgument,
  "    D(0) = (let x: U8 = 1; x)\n"
  "    x")

LEAK_TEST(DestructuringInASequence,
  "    let y: U8 = ((let x: U8, let z: U8) = (1, 2); x + z)\n"
  "    x")

LEAK_TEST(MatchOperand,
  "    match (let x: U8 = 1; n)\n"
  "    | 1 => x\n"
  "    else 0 end")

LEAK_TEST(ParenthesizedMatchGuard,
  "    match n\n"
  "    | let v: U8 if (let x: U8 = 1; v > x) => x\n"
  "    else 0 end")

LEAK_TEST(ValuePattern,
  "    match n\n"
  "    | (let x: U8 = 1; x) => x\n"
  "    else 0 end")

LEAK_TEST(ValuePatternInGuard,
  "    match n\n"
  "    | (let x: U8 = 1; x) if x == 1 => 1\n"
  "    else 0 end")

LEAK_TEST(ForIterator,
  "    for v in (let x: U8 = 1; D.pairs()) do x end\n"
  "    0")

LEAK_TEST(UnparenthesizedForIterator,
  "    for v in let x: U8 = 1; D.pairs() do x end\n"
  "    0")

LEAK_TEST(FirstOfTwoForIterators,
  "    for (v, w) in (let x: U8 = 1; D.pairs(), D.pairs()) do x end")

LEAK_TEST(SecondOfTwoForIteratorsInBody,
  "    for (v, w) in (D.pairs(), let x: U8 = 1; D.pairs()) do x end")

LEAK_TEST(SecondOfTwoForIteratorsAfterLoop,
  "    for (v, w) in (D.pairs(), let x: U8 = 1; D.pairs()) do 0 end\n"
  "    x")

LEAK_TEST(SecondWithInitialiser,
  "    with d = D, e = let x: D = D; x do x.dispose() end")

LEAK_TEST(PartialApplicationReceiver,
  "    let g = (let x: P = P; x)~f(1)\n"
  "    x.f(1)")

LEAK_TEST(WithInitialiser,
  "    with d = (let x: U8 = 1; D) do x end")

LEAK_TEST(UnparenthesizedWithInitialiser,
  "    with d = let x: U8 = 1; D do x end")

LEAK_TEST(NestedSequence,
  "    let y: U8 = (let z: U8 = (let x: U8 = 1; x); x)\n"
  "    y")


TEST_F(SubExprScopeTest, LocalEndsWithUnparenthesizedUpdateArgument)
{
  const char* src = IN_METHOD(
    "    D(0) = let x: U8 = 1\n"
    "    x");

  TEST_ERRORS_1(src, NO_DECL("x"));
}

TEST_F(SubExprScopeTest, DeclarationValueAsUpdateArgumentRejected)
{
  // The value of the declaration is the local's old value.
  const char* src = IN_METHOD(
    "    D(0) = let x: U8 = 1\n"
    "    0");

  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

TEST_F(SubExprScopeTest, SiblingSequencesReuseAName)
{
  const char* src = IN_METHOD(
    "    let y: U8 = (let x: U8 = 1; x)\n"
    "    let z: U8 = (let x: U8 = 2; x)\n"
    "    y + z");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, SiblingArgumentsReuseAName)
{
  const char* src = IN_METHOD(
    "    P.f((let x: U8 = 1; x), (let x: U8 = 2; x))");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, SiblingTupleElementsReuseAName)
{
  const char* src = IN_METHOD(
    "    let p = ((let x: U8 = 1; x), (let x: U8 = 2; x))\n"
    "    p._1");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, NameIsFreeAfterTheSubExpression)
{
  const char* src = IN_METHOD(
    "    let y: U8 = (let x: U8 = 1; x)\n"
    "    let x: U8 = 2\n"
    "    x + y");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ParenthesizedConditionAndBodyReuseAName)
{
  const char* src = IN_METHOD(
    "    if (let x: U8 = 1; c) then (let x: U8 = 2; x) else 0 end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, CantShadowAnEnclosingLocal)
{
  const char* src = IN_METHOD(
    "    let x: U8 = 0\n"
    "    let y: U8 = (let x: U8 = 1; x)\n"
    "    y");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(SubExprScopeTest, CantShadowAParameter)
{
  const char* src = IN_METHOD(
    "    (let n: U8 = 1; n)");

  TEST_ERRORS_1(src, "can't reuse name 'n'");
}

TEST_F(SubExprScopeTest, CantShadowALocalOfAnEnclosingSubExpression)
{
  const char* src = IN_METHOD(
    "    (let x: U8 = 1; (let x: U8 = 2; x))");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}


TEST_F(SubExprScopeTest, ConsumeInASequenceIsSeenAfterIt)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    let y: U8 = (let x: U8 = 1; P.k(consume a); x)\n"
    "    P.k(consume a)");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, ConsumeInAnArgumentIsSeenAfterIt)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    P.f((let x: U8 = 1; P.k(consume a); x))\n"
    "    P.k(consume a)");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, ConsumeInAnIfConditionIsSeenInTheBody)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    if (let x: U8 = 1; P.k(consume a); c) then P.k(consume a) else 0 end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, ReassignmentInAWhileConditionIsSeenAfterTheLoop)
{
  const char* src = IN_METHOD(
    "    var a: K iso = K\n"
    "    while (let x: U8 = P.k(consume a); a = K; c) do None end\n"
    "    P.k(consume a)");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ConsumeInAMatchOperandIsSeenInACase)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    match (let x: U8 = 1; P.k(consume a); n)\n"
    "    | 1 => P.k(consume a)\n"
    "    else 0 end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, AssignmentInASequenceDefinesTheVariableAfterIt)
{
  const char* src = IN_METHOD(
    "    var a: U8\n"
    "    let y: U8 = (let x: U8 = 1; a = x; 2)\n"
    "    a + y");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, AssignmentInAnArgumentDefinesTheVariableAfterIt)
{
  const char* src = IN_METHOD(
    "    var a: U8\n"
    "    P.f((let x: U8 = 1; a = x; 2))\n"
    "    a");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, AssignmentInAnIfConditionDefinesTheVariableInTheBody)
{
  const char* src = IN_METHOD(
    "    var a: U8\n"
    "    if (let x: U8 = 1; a = x; c) then a else a end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ExhaustiveMatchInASequenceDefinesAField)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "class T\n"
    "  var a: U8\n"
    "  new create(p: (P1 | P2)) =>\n"
    "    let y: U8 =\n"
    "      (let x: U8 = 1; match p | P1 => a = x | P2 => a = 2 end; 3)";

  TEST_COMPILE(src);
}


TEST_F(SubExprScopeTest, TupleDestructuringBindsInTheEnclosingBlock)
{
  const char* src = IN_METHOD(
    "    (let a, let b) = (U8(1), U8(2))\n"
    "    a + b");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, NestedTupleDestructuringBindsInTheEnclosingBlock)
{
  const char* src = IN_METHOD(
    "    (let a, (let b, _)) = (U8(1), (U8(2), U8(3)))\n"
    "    a + b");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, SubExpressionOnTheRightOfADestructuringAssignment)
{
  const char* src = IN_METHOD(
    "    var a: U8 = 0\n"
    "    var b: U8 = 0\n"
    "    (a, b) = ((let x: U8 = b; x), a)\n"
    "    a + b");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, PatternCaptureBindsInTheCase)
{
  const char* src = IN_METHOD(
    "    match (n, c)\n"
    "    | (let a: U8, let b: Bool) if b => a\n"
    "    | (let a: U8, _) => a\n"
    "    end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ForVariablesBindInTheBody)
{
  const char* src = IN_METHOD(
    "    var s: U8 = 0\n"
    "    for (i, v) in D.pairs() do s = s + v end\n"
    "    s");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, WithVariableBindsInTheBody)
{
  const char* src = IN_METHOD(
    "    with d = D do d.dispose() end\n"
    "    0");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, TupleOfDeclarationsWithNoAssignmentEndsThere)
{
  const char* src = IN_METHOD(
    "    (var a: U8, var b: U8)\n"
    "    a");

  TEST_ERRORS_1(src, NO_DECL("a"));
}

TEST_F(SubExprScopeTest, ParenthesizedDeclarationWithNoValueEndsThere)
{
  const char* src = IN_METHOD(
    "    (var a: U8)\n"
    "    a");

  TEST_ERRORS_1(src, NO_DECL("a"));
}

TEST_F(SubExprScopeTest, TupleDestructuringWithTypesBindsInTheEnclosingBlock)
{
  const char* src = IN_METHOD(
    "    (var a: U8, var b: U8) = (1, 2)\n"
    "    a + b");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, SubExpressionOnTheRightOfADestructuringIntoFields)
{
  const char* src =
    "class T\n"
    "  var a: U8\n"
    "  var b: U8\n"
    "  new create(t: (U8, U8)) =>\n"
    "    (this.a, this.b) = ((let x: U8 = t._1; x), t._2)";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, TuplePatternWithACaptureAndAValue)
{
  const char* src = IN_METHOD(
    "    match (n, n)\n"
    "    | (let a: U8, 3) => a\n"
    "    | (let a: U8, n) => a\n"
    "    else 0 end");

  TEST_COMPILE(src);
}

// A nested scope inside a local's initialiser ends before the local enters the
// enclosing scope and may reuse the local's name. Same-scope declarations and
// names already declared in enclosing scopes still clash.
#define EXPECT_PREVIOUS_USE(src, name) \
  { const char* errs[] = {"can't reuse name '" name "'", NULL}; \
    const char* frame1[] = {"previous use of '" name "'", NULL}; \
    const char** frames[] = {frame1, NULL}; \
    DO(test_expected_error_frames(src, "verify", errs, frames)); }

#define INITIALISER_REUSE_TEST(name, body) \
  TEST_F(SubExprScopeTest, InitialiserNestedScopeCanReuseLocalNameIn##name) \
  { \
    const char* src = IN_METHOD(body); \
    TEST_COMPILE(src); \
  }

INITIALISER_REUSE_TEST(AParenthesizedSequence,
  "    let x: U8 = (let x: U8 = 1; x)\n"
  "    x")

INITIALISER_REUSE_TEST(AnArgument,
  "    let x: U8 = P.f(let x: U8 = 1; x)\n"
  "    x")

INITIALISER_REUSE_TEST(AnIfBlock,
  "    let x: U8 = if c then let x: U8 = 1; x else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(ATryBlock,
  "    let x: U8 = try let x: U8 = 1; if c then error end; x else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(ARecoverBlock,
  "    let x: U8 = recover let x: U8 = 1; x end\n"
  "    x")

INITIALISER_REUSE_TEST(AMatchCapture,
  "    let x: U8 =\n"
  "      match n\n"
  "      | let x: U8 => x\n"
  "      end\n"
  "    x")

INITIALISER_REUSE_TEST(ADestructuringAssignment,
  "    (let x: U8, let y: U8) = (let x: U8 = 1; (x, x))\n"
  "    x + y")

INITIALISER_REUSE_TEST(AVarDeclaration,
  "    var x: U8 = (let x: U8 = 1; x)\n"
  "    x")

INITIALISER_REUSE_TEST(AnElseBranch,
  "    let x: U8 = if c then 1 else let x: U8 = 2; x end\n"
  "    x")

INITIALISER_REUSE_TEST(ATryElseBlock,
  "    let x: U8 = try if c then error end; 1 else let x: U8 = 2; x end\n"
  "    x")

INITIALISER_REUSE_TEST(ARepeatBody,
  "    let x: U8 = repeat let x: U8 = 1; x until c else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(ATuplePatternCapture,
  "    let x: U8 =\n"
  "      match (n, n)\n"
  "      | (let x: U8, 1) => x\n"
  "      else 0 end\n"
  "    x")

INITIALISER_REUSE_TEST(AMatchGuard,
  "    let x: U8 =\n"
  "      match n\n"
  "      | let v: U8 if (let x: U8 = 1; v == x) => v\n"
  "      else 0 end\n"
  "    x")

INITIALISER_REUSE_TEST(AMatchCaseBody,
  "    let x: U8 =\n"
  "      match n\n"
  "      | 1 => let x: U8 = 2; x\n"
  "      else 0 end\n"
  "    x")

INITIALISER_REUSE_TEST(ALocalOfALambdaBody,
  "    let l = {(c': Bool): U8 =>\n"
  "      let x: U8 = if c' then let x: U8 = 1; x else 2 end\n"
  "      x}\n"
  "    l(c)")

TEST_F(SubExprScopeTest,
  InitialiserNestedScopeCanReuseLocalNameInAnIftypeBranch)
{
  const char* src =
    PRELUDE
    "class T\n"
    "  fun t[A: Any val](a: A): U8 =>\n"
    "    let x: U8 = iftype A <: U8 then let x: U8 = a; x else 2 end\n"
    "    x";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, InitialiserReuseIsAllowedInsideAFieldInitialiser)
{
  const char* src =
    "class T\n"
    "  let f: U8 = (let x: U8 = if true then let x: U8 = 1; x else 2 end; x)\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, InitialiserReuseIsAllowedInsideALiteralInitialiser)
{
  const char* src = IN_METHOD(
    "    let o = object\n"
    "      let f: U8 = (let x: U8 = (let x: U8 = 1; x); x)\n"
    "    end\n"
    "    o.f");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, InitialiserReuseIsAllowedInsideACaptureValue)
{
  const char* src = IN_METHOD(
    "    let l = {()(a: U8 = (let x: U8 = (let x: U8 = 1; x); x)): U8 => a}\n"
    "    l()");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, InitialiserReuseIsAllowedInsideADefaultArgument)
{
  const char* src =
    PRELUDE
    "class T\n"
    "  fun t(a: U8 = (let x: U8 = (let x: U8 = 1; x); x)): U8 => a";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest,
  InitialiserReuseInAFieldInitialiserThatDiffersOnlyByCase)
{
  const char* src =
    "class T\n"
    "  let f: U8 =\n"
    "    (let xY: U8 = if true then let xy: U8 = 1; xy else 2 end; xY)\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, FieldInitialiserCantReuseTheFieldsOwnName)
{
  const char* src =
    "class T\n"
    "  let f: U8 = (let f: U8 = 1; f)\n"
    "  new create() => None";

  EXPECT_PREVIOUS_USE(src, "f");
}

TEST_F(SubExprScopeTest, SameScopeReuseInInitialiserWithoutNestedScope)
{
  const char* src = IN_METHOD(
    "    let x: U8 = let x: U8 = 1\n"
    "    x");

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, ChainedSameScopeReuseInInitialiser)
{
  const char* src = IN_METHOD(
    "    let x: U8 = let y: U8 = let x: U8 = 1\n"
    "    x + y");

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, ArrayLiteralInitialiserCantReuseDeclaredLocalName)
{
  const char* src =
    "class T\n"
    "  fun t(): U8 ? =>\n"
    "    let x: U8 = [let x: U8 = 1; x](0)?\n"
    "    x";

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, InitialiserCantShadowEnclosingLocal)
{
  const char* src = IN_METHOD(
    "    let x: U8 = 1\n"
    "    let y: U8 = (let x: U8 = 2; x)\n"
    "    x + y");

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, InitialiserCantShadowParameter)
{
  const char* src = IN_METHOD(
    "    let y: U8 = (let n: U8 = 1; n)\n"
    "    y");

  EXPECT_PREVIOUS_USE(src, "n");
}

TEST_F(SubExprScopeTest, InitialiserCantShadowClassField)
{
  const char* src =
    "class T\n"
    "  let f: U8 = 1\n"
    "  fun t(): U8 =>\n"
    "    let y: U8 = (let f: U8 = 2; f)\n"
    "    y";

  EXPECT_PREVIOUS_USE(src, "f");
}

TEST_F(SubExprScopeTest, InitialiserCantShadowUseAlias)
{
  const char* src =
    "use b = \"builtin\"\n"
    "class T\n"
    "  fun t(): U8 =>\n"
    "    let y: U8 = (let b: U8 = 2; b)\n"
    "    y";

  EXPECT_PREVIOUS_USE(src, "b");
}

TEST_F(SubExprScopeTest, ClashWithAnEarlierLocalOfAFieldInitialiser)
{
  const char* src =
    "class T\n"
    "  let f: U8 = (let x: U8 = 1; let y: U8 = (let x: U8 = 2; x); x + y)\n"
    "  new create() => None";

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, ClashWithAnEarlierLocalInTheSameValue)
{
  const char* src = IN_METHOD(
    "    let y: U8 = (let x: U8 = 1; let z: U8 = (let x: U8 = 2; x); x + z)\n"
    "    y");

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, ClashOfTwoDeclarationsOnTheLeftOfAnAssignment)
{
  const char* src = IN_METHOD(
    "    (let x: U8, let x: U8) = (1, 2)\n"
    "    0");

  EXPECT_PREVIOUS_USE(src, "x");
}

// A local declared in an element of an array literal is in the scope around
// the literal, so a receiver can declare one. These programs have a second
// error after the scope pass: the value of the declaration is used.

TEST_F(SubExprScopeTest, ReceiverLocalCantBeShadowedInAnArgument)
{
  const char* src = IN_METHOD(
    "    [let x: U8 = 1; x].push(if c then let x: U8 = 2; x else 3 end)\n"
    "    0");

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, ReceiverLocalCantBeShadowedInANamedArgument)
{
  const char* src = IN_METHOD(
    "    [let x: U8 = 1; x].push(\n"
    "      where value = if c then let x: U8 = 2; x else 3 end)\n"
    "    0");

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest, ClashWithALocalOnALeftSideThatIsNotADeclaration)
{
  // Without a nested scope on the right, both declarations enter the enclosing
  // scope and clash.
  const char* src =
    "class F\n"
    "  var f: U8 = 0\n"
    "class T\n"
    "  fun t() ? =>\n"
    "    [let x: F = F; x](0)?.f = let x: U8 = 2";

  EXPECT_PREVIOUS_USE(src, "x");
}

TEST_F(SubExprScopeTest,
  NestedRightSideEndsBeforeLeftSideArrayLiteralDeclaresName)
{
  // PASS_COMPLETENESS rejects using the declaration's value as an array
  // element, so check PASS_SCOPE directly.
  const char* src =
    "class F\n"
    "  var f: U8 = 0\n"
    "class T\n"
    "  fun t() ? =>\n"
    "    [let x: F = F; x](0)?.f = (let x: U8 = 2; x)";

  DO(test_compile(src, "scope"));
  TEST_ERRORS_1(src, "the left side is undefined but its value is used");
}

INITIALISER_REUSE_TEST(AnIfCondition,
  "    let x: U8 = if (let x: Bool = c; x) then 1 else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(AMatchOperand,
  "    let x: U8 = match (let x: U8 = n; x) | 1 => 1 else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(AWhileBody,
  "    let x: U8 = while c do let x: U8 = 1; x else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(AForVariable,
  "    let x: U8 = for x in D.pairs() do x._1 else 0 end\n"
  "    x")

INITIALISER_REUSE_TEST(AWithVariable,
  "    let x: U8 = with x = D do x.next()._1 end\n"
  "    x")

INITIALISER_REUSE_TEST(ANestedValue,
  "    let x: U8 = (let y: U8 = (let x: U8 = 1; x); y)\n"
  "    x")

INITIALISER_REUSE_TEST(AChainedAssignment,
  "    var y: U8 = 0\n"
  "    let x: U8 = y = (let x: U8 = 1; x)\n"
  "    x")

INITIALISER_REUSE_TEST(ANestedTupleOnTheLeft,
  "    (let y: U8, (let z: U8, let x: U8)) = (1, (let x: U8 = 2; (x, x)))\n"
  "    x + y + z")

// A lambda or an object literal in the value follows the rules that it follows
// after an earlier declaration of the name.
#define LITERAL_NAME_TEST(name, literal) \
  TEST_F(SubExprScopeTest, LiteralAfterTheLocalCanUseItsNameFor##name) \
  { \
    const char* src = IN_METHOD( \
      "    let x: U8 = 1\n" \
      "    let w: Any = " literal "\n" \
      "    0"); \
    TEST_COMPILE(src); \
  } \
  TEST_F(SubExprScopeTest, LiteralInTheValueCanUseTheLocalsNameFor##name) \
  { \
    const char* src = IN_METHOD( \
      "    let x: Any = " literal "\n" \
      "    0"); \
    TEST_COMPILE(src); \
  }

LITERAL_NAME_TEST(LambdaParameter, "{(x: U8): U8 => x}")
LITERAL_NAME_TEST(LambdaBodyLocal, "{(): U8 => let x: U8 = 2; x}")
LITERAL_NAME_TEST(CaptureWithAValue, "{()(x: U8 = 2): U8 => x}")
LITERAL_NAME_TEST(ObjectField, "object let x: U8 = 2 end")
LITERAL_NAME_TEST(ObjectFieldInitialiserLocal,
  "object let f: U8 = (let x: U8 = 2; x) end")
LITERAL_NAME_TEST(ObjectMethodLocal,
  "object fun m(): U8 => let x: U8 = 2; x end")

TEST_F(SubExprScopeTest, InitialiserCanDeclareANameThatDiffersOnlyByCase)
{
  const char* src = IN_METHOD(
    "    let xY: U8 = (let xy: U8 = 1; xy)\n"
    "    xY");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ValueCantUseTheDeclaredLocal)
{
  const char* src = IN_METHOD(
    "    let x: U8 = x + 1\n"
    "    x");

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, NestedInitialiserCantUseTheDeclaredLocal)
{
  const char* src = IN_METHOD(
    "    let x: U8 = (let y: U8 = 1; x + y)\n"
    "    x");

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, ForIteratorAndLoopVariableShareAName)
{
  const char* src = IN_METHOD(
    "    for x in (let x: D = D; x.pairs()) do None end\n"
    "    0");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, WithInitialiserAndVariableShareAName)
{
  const char* src = IN_METHOD(
    "    with x = (let x: D = D; x) do None end\n"
    "    0");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ExhaustiveMatchAsAMatchOperandDefinesAField)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "class T\n"
    "  var a: U8\n"
    "  new create(p: (P1 | P2)) =>\n"
    "    match (let v: U8 = 0; match p | P1 => a = 1 | P2 => a = 2 end; v)\n"
    "    | 0 => None\n"
    "    else None end";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ExhaustiveMatchAsAnArgumentDefinesAField)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive Q\n"
    "  fun f(a: U8): U8 => a\n"
    "class T\n"
    "  var a: U8\n"
    "  new create(p: (P1 | P2)) =>\n"
    "    Q.f((let v: U8 = 0; match p | P1 => a = 1 | P2 => a = 2 end; v))";

  TEST_COMPILE(src);
}


TEST_F(SubExprScopeTest, LocalEndsWithArgumentInADefaultArgument)
{
  const char* src =
    PRELUDE
    "class T\n"
    "  fun t(a: U8 = P.f((let x: U8 = 1; x), x)): U8 => a";

  TEST_ERRORS_1(src, NO_DECL("x"));
}

TEST_F(SubExprScopeTest, LocalEndsWithArgumentInACaptureValue)
{
  const char* src = IN_METHOD(
    "    let l = {()(v: U8 = P.f((let x: U8 = 1; x), x)): U8 => v}\n"
    "    l()");

  TEST_ERRORS_1(src, NO_DECL("x"));
}

TEST_F(SubExprScopeTest, LocalEndsWithArgumentInALiteralFieldInitialiser)
{
  const char* src = IN_METHOD(
    "    let o = object\n"
    "      let a: U8 = P.f((let x: U8 = 1; x), x)\n"
    "    end\n"
    "    o.a");

  TEST_ERRORS_1(src, NO_DECL("x"));
}

TEST_F(SubExprScopeTest, SiblingSequencesInALiteralFieldInitialiserReuseAName)
{
  const char* src = IN_METHOD(
    "    let o = object\n"
    "      let a: U8 = (let x: U8 = 1; x) + (let x: U8 = 2; x)\n"
    "    end\n"
    "    o.a");

  TEST_COMPILE(src);
}


// ponylang/ponyc#7033
#define ARRAY_TEST(name, type, element) \
  TEST_F(SubExprScopeTest, LocalEndsWithArrayElement##name) \
  { \
    const char* src = IN_METHOD( \
      "    let a: " type " = [" element "]\n" \
      "    x"); \
    TEST_ERRORS_1(src, NO_DECL("x")); \
  }

ARRAY_TEST(RefParenthesized, "Array[U8] ref", "(let x: U8 = 1; x)")
ARRAY_TEST(IsoParenthesized, "Array[U8] iso", "(let x: U8 = 1; x)")
ARRAY_TEST(ValParenthesized, "Array[U8] val", "(let x: U8 = 1; x)")
ARRAY_TEST(IsoArgument, "Array[U8] iso", "P.f(let x: U8 = 1; x)")
ARRAY_TEST(IsoTupleElement, "Array[(U8, U8)] iso",
  "(let x: U8 = 1; x, U8(2))")


// ponylang/ponyc#7052
#define FIELD_INIT_TEST(name, kind, rest, err) \
  TEST_F(SubExprScopeTest, FieldInitialiser##name) \
  { \
    const char* src = \
      kind " T\n" \
      "  let y: U64 = (let x: U64 = 1; x)\n" \
      rest; \
    err; \
  }

FIELD_INIT_TEST(LocalEndsBeforeALaterInitialiser, "class",
  "  let z: U64 = x\n"
  "  new create() => None",
  TEST_ERRORS_1(src, NO_DECL("x")))

FIELD_INIT_TEST(LocalEndsBeforeTheConstructor, "class",
  "  var z: U64 = 0\n"
  "  new create() => z = x + 1",
  TEST_ERRORS_1(src, NO_DECL("x")))

FIELD_INIT_TEST(LocalEndsBeforeTheConstructorOfAnActor, "actor",
  "  var z: U64 = 0\n"
  "  new create() => z = x + 1",
  TEST_ERRORS_1(src, NO_DECL("x")))

FIELD_INIT_TEST(LocalEndsBeforeTheConstructorOfAStruct, "struct",
  "  var z: U64 = 0\n"
  "  new create() => z = x + 1",
  TEST_ERRORS_1(src, NO_DECL("x")))

FIELD_INIT_TEST(ConstructorParameterReusesTheName, "class",
  "  new create(x: U64) => None",
  TEST_COMPILE(src))

FIELD_INIT_TEST(ConstructorLocalReusesTheName, "class",
  "  new create() => let x: U64 = 2",
  TEST_COMPILE(src))

FIELD_INIT_TEST(EveryConstructorReusesTheName, "class",
  "  new create(x: U64) => None\n"
  "  new other() => let x: U64 = 2",
  TEST_COMPILE(src))

FIELD_INIT_TEST(LaterInitialiserReusesTheName, "class",
  "  let z: U64 = (let x: U64 = 2; x)\n"
  "  new create() => None",
  TEST_COMPILE(src))

FIELD_INIT_TEST(DefaultConstructor, "class",
  "  let z: U64 = (let x: U64 = 2; x)",
  TEST_COMPILE(src))

FIELD_INIT_TEST(LocalCantReuseAFieldName, "class",
  "  let x: U64 = 0\n"
  "  new create() => None",
  TEST_ERRORS_1(src, "can't reuse name 'x'"))

TEST_F(SubExprScopeTest, FieldInitialiserReadsAnEarlierField)
{
  const char* src =
    "class T\n"
    "  let a: U64 = 1\n"
    "  let b: U64 = (let x: U64 = a; x + a)\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, FieldInitialiserWithALocalDefinesAnotherField)
{
  const char* src =
    "class T\n"
    "  var a: U64\n"
    "  let z: U64 = (let w: U64 = 1; a = w; w)\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest,
  FieldInitialiserWithALocalDefinesAnotherFieldInAnExhaustiveMatch)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "class T\n"
    "  var a: U64\n"
    "  let p: (P1 | P2) = P1\n"
    "  let b: U64 =\n"
    "    (let q: U64 = 1; match p | P1 => a = q; 2 | P2 => a = 2; 3 end)\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

#define FIELD_INIT_CLASH_TEST(name, local, rest) \
  TEST_F(SubExprScopeTest, FieldInitialiserLocalCantReuse##name) \
  { \
    const char* src = \
      "trait Tr\n" \
      "  fun inherited(): U8 => 0\n" \
      "class T is Tr\n" \
      "  let y: U64 = (let " local ": U64 = 1; " local ")\n" \
      rest; \
    TEST_ERRORS_1(src, "can't reuse name '" local "'"); \
  }

FIELD_INIT_CLASH_TEST(TheNameOfAMethodAfterTheConstructor, "m",
  "  new create() => None\n"
  "  fun m() => None")

FIELD_INIT_CLASH_TEST(TheNameOfAMethodBeforeTheConstructor, "m",
  "  fun m() => None\n"
  "  new create() => None")

FIELD_INIT_CLASH_TEST(TheNameOfAnInheritedMethod, "inherited",
  "  new create() => None")


TEST_F(SubExprScopeTest, FieldInitialiserLocalCantReuseTheNameOfAConstructor)
{
  // Each constructor gets a copy of the initialiser, and each copy is an
  // error.
  const char* src =
    "class T\n"
    "  let y: U64 = (let other: U64 = 1; other)\n"
    "  new create() => None\n"
    "  new other() => None";

  TEST_ERRORS_2(src, "can't reuse name 'other'", "can't reuse name 'other'");
}

TEST_F(SubExprScopeTest, FieldInitialiserLocalAndParameterDifferOnlyByCase)
{
  const char* src =
    "class T\n"
    "  let y: U64 = (let xX: U64 = 1; xX)\n"
    "  new create(xx: U64) => None\n"
    "  new other() => let xx: U64 = 2";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnusedDeclarationWithNoValueIsNeverAssigned)
{
  const char* src = IN_METHOD(
    "    (var a: U8)\n"
    "    0");

  TEST_ERRORS_1(src,
    "Local variable a is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, ConsumeBeforeABreakInAnArgumentIsSeenAtTheLoopExit)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    while c do\n"
    "      P.f((let x: U8 = P.k(consume a); if c then break end; x))\n"
    "    end\n"
    "    0");

  // One error for the `break`, and one for the end of the loop body.
  TEST_ERRORS_2(src, "identifier 'a' is consumed when the loop exits",
    "identifier 'a' is consumed when the loop exits");
}

TEST_F(SubExprScopeTest, ConsumeBeforeABreakInAWhileConditionIsSeen)
{
  const char* src = IN_METHOD(
    "    var a: K iso = K\n"
    "    while\n"
    "      (let x: U8 = P.k(consume a); if c then break end; a = K; x == 0)\n"
    "    do None end\n"
    "    0");

  TEST_ERRORS_1(src, "identifier 'a' is consumed when the loop exits");
}

TEST_F(SubExprScopeTest, ConsumeBeforeAnErrorInAnArgumentIsSeenInTheElse)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    try\n"
    "      P.f((let x: U8 = P.k(consume a); if c then error end; x))\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, ConsumeInANestedSubExpressionIsSeenAfterBoth)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    P.f((let x: U8 = 1; P.f((let y: U8 = P.k(consume a); y), x)))\n"
    "    P.k(consume a)");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, FieldInitialiserBlockLocalAndParameterShareAName)
{
  const char* src =
    "class T\n"
    "  let y: U64 = if true then let x: U64 = 1; x else 2 end\n"
    "  let z: U64 = U64(1) + (let x: U64 = 2; x)\n"
    "  new create(x: U64) => None";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, FieldInitialiserNestedLocalCantReuseAFieldName)
{
  const char* src =
    "class T\n"
    "  let x: U64 = 0\n"
    "  let y: U64 = U64(1) + (let x: U64 = 2; x)\n"
    "  new create() => None";

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

#define INFO_TEST(name, src, error, ...) \
  TEST_F(SubExprScopeTest, name) \
  { \
    const char* errs[] = {error, NULL}; \
    const char* frame1[] = {__VA_ARGS__ NULL}; \
    const char** frames[] = {frame1, NULL}; \
    DO(test_expected_error_frames(src, "verify", errs, frames)); \
  }

#define ONLY_IN(what) \
  "'x' is declared here, and it is visible only in this " what,

INFO_TEST(FieldInitialiserLocalCantDifferFromAMethodOnlyByCase,
  "class T\n"
  "  let y: U64 = (let mM: U64 = 1; mM)\n"
  "  new create() => None\n"
  "  fun mm() => None",
  "can't reuse name 'mM'", "previous use of 'mm' differs only by case",)

INFO_TEST(FieldInitialiserLocalCantDifferFromAFieldOnlyByCase,
  "class T\n"
  "  let xy: U64 = 0\n"
  "  let y: U64 = (let xY: U64 = 2; xY)\n"
  "  new create() => None",
  "can't reuse name 'xY'", "previous use of 'xy' differs only by case",)

INFO_TEST(ErrorPointsAtALiteralInitialiserWrittenAfterASubExpression,
  IN_METHOD(
    "    P.f(let x: U8 = 3; x)\n"
    "    let o = object let a: U8 = (let x: U8 = 1; x) end\n"
    "    x"),
  NO_DECL("x"), ONLY_IN("field initialiser"))

INFO_TEST(ErrorPointsAtALiteralInitialiserInsideASubExpression,
  IN_METHOD(
    "    P.f((let y: U8 = 1\n"
    "      object let a: U8 = (let x: U8 = 1; x) end; y))\n"
    "    x"),
  NO_DECL("x"), ONLY_IN("field initialiser"))

INFO_TEST(LiteralMethodErrorPointsAtASubExpressionOfItsOwnInitialiser,
  IN_METHOD(
    "    let o = object\n"
    "      let a: U8 = P.f((let x: U8 = 1; x))\n"
    "      fun m(): U8 => x\n"
    "    end\n"
    "    0"),
  "cannot capture \"x\", variable not defined", ONLY_IN("sub-expression"))

INFO_TEST(ErrorPointsAtASubExpressionInACaptureValue,
  IN_METHOD(
    "    let l = {()(v: U8 = P.f((let x: U8 = 1; x))): U8 => v}\n"
    "    x"),
  NO_DECL("x"), ONLY_IN("sub-expression"))

INFO_TEST(ExplicitCaptureErrorPointsAtTheDeclarationInTheSubExpression,
  IN_METHOD(
    "    let y: U8 = (let x: U8 = 1; x)\n"
    "    let l = {()(x): U8 => x}\n"
    "    l()"),
  "cannot capture \"x\", variable not defined", ONLY_IN("sub-expression"))

INFO_TEST(ErrorPointsAtACaptureValueWrittenAfterASubExpression,
  IN_METHOD(
    "    P.f(let x: U8 = 3; x)\n"
    "    let l = {()(v: U8 = (let x: U8 = 1; x)): U8 => v}\n"
    "    x"),
  NO_DECL("x"), ONLY_IN("capture value"))

INFO_TEST(ErrorPointsAtTheDeclarationAtTheInnermostLevel,
  IN_METHOD(
    "    let o = object let a: U8 = (let x: U8 = 1; x) end\n"
    "    if c then P.f(let x: U8 = 4; x); x else 0 end"),
  NO_DECL("x"), ONLY_IN("sub-expression"))

INFO_TEST(LiteralMethodErrorPointsAtItsOwnInitialiserBeforeEarlierCode,
  IN_METHOD(
    "    P.f(let x: U8 = 3; x)\n"
    "    let o = object\n"
    "      let a: U8 = (let x: U8 = 1; x)\n"
    "      fun m(): U8 => x\n"
    "    end\n"
    "    0"),
  "cannot capture \"x\", variable not defined", ONLY_IN("field initialiser"))

INFO_TEST(ErrorPointsAtTheScopeAndNotAtAScopeNestedInIt,
  "primitive P\n"
  "  fun f(a: U64): U64 => a\n"
  "class T\n"
  "  let y: U64 = (P.f((let x: U64 = 1; x)); let x: U64 = 2; x)\n"
  "  new create() => x",
  NO_DECL("x"), ONLY_IN("field initialiser"))

INFO_TEST(ErrorDoesNotPointAtADeclarationInAnEarlierBlock,
  IN_METHOD(
    "    if c then P.f((let x: U8 = 1; x)) else 0 end\n"
    "    x"),
  NO_DECL("x"))

INFO_TEST(CaptureErrorDoesNotPointAtADefaultArgumentOfACalledMethod,
  PRELUDE
  "primitive Q\n"
  "  fun q(a: U8 = (let x: U8 = 1; x)): U8 => a\n"
  "class T\n"
  "  fun t(): U8 =>\n"
  "    Q.q()\n"
  "    let l = {(): U8 => x}\n"
  "    l()",
  "cannot capture \"x\", variable not defined")

INFO_TEST(ErrorDoesNotPointAtADeclarationInALiteralMethod,
  IN_METHOD(
    "    let o = object fun m(): U8 => (let x: U8 = 1; x) end\n"
    "    x"),
  NO_DECL("x"))

INFO_TEST(ErrorDoesNotPointAtADeclarationInABareLambda,
  IN_METHOD(
    "    let l = @{(): U8 => (let x: U8 = 1; x)}\n"
    "    x"),
  NO_DECL("x"))

INFO_TEST(NestedLambdaCaptureErrorHasNoDeclarationLine,
  IN_METHOD(
    "    let y: U8 = (let x: U8 = 1; x)\n"
    "    let l = {(): U8 => {(): U8 => x}()}\n"
    "    l()"),
  "cannot capture \"x\", variable not defined")

INFO_TEST(ErrorPointsAtTheLastOfTwoDeclarations,
  IN_METHOD(
    "    let o = object let a: U8 = (let x: U8 = 1; x) end\n"
    "    P.f(let x: U8 = 3; x)\n"
    "    x"),
  NO_DECL("x"), ONLY_IN("sub-expression"))

INFO_TEST(ErrorPointsAtADeclarationInALiteralFieldInitialiserArgument,
  IN_METHOD(
    "    let o = object let a: U8 = P.f((let x: U8 = 1; x)) end\n"
    "    x"),
  NO_DECL("x"), ONLY_IN("sub-expression"))

INFO_TEST(CaptureErrorPointsAtTheDeclarationInTheSubExpression,
  IN_METHOD(
    "    let y: U8 = (let x: U8 = 1; x)\n"
    "    let l = {(): U8 => x}\n"
    "    l()"),
  "cannot capture \"x\", variable not defined", ONLY_IN("sub-expression"))

INFO_TEST(ErrorDoesNotPointAtADeclarationInALambda,
  IN_METHOD(
    "    let l = {(): U8 => (let x: U8 = 1; x)}\n"
    "    x"),
  NO_DECL("x"))

INFO_TEST(ErrorDoesNotPointAtADeclarationInAnotherMethod,
  PRELUDE
  "class T\n"
  "  fun a(): U8 => (let x: U8 = 1; x)\n"
  "  fun b(): U8 => x",
  NO_DECL("x"))

TEST_F(SubExprScopeTest, ParenthesizedDeclarationOnTheLeftOfAnAssignmentBinds)
{
  const char* src = IN_METHOD(
    "    (let a: U8) = 1\n"
    "    ((let b: U8, let d: U8)) = (2, 3)\n"
    "    a + b + d");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, ErrorPointsAtTheDeclarationInTheSubExpression)
{
  const char* src = IN_METHOD(
    "    if (let x: U8 = 1; c) then x else 2 end");

  const char* errs[] = {"can't find declaration of 'x'", NULL};
  const char* frame1[] = {
    "'x' is declared here, and it is visible only in this sub-expression",
    NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(SubExprScopeTest, ErrorPointsAtTheDeclarationInTheFieldInitialiser)
{
  const char* src =
    "class T\n"
    "  let y: U64 = (let x: U64 = 1; x)\n"
    "  new create() => x";

  const char* errs[] = {"can't find declaration of 'x'", NULL};
  const char* frame1[] = {
    "'x' is declared here, and it is visible only in this field initialiser",
    NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(src, "verify", errs, frames));
}

TEST_F(SubExprScopeTest, ArrayLiteralInEachKindOfSubExpression)
{
  // When the compiler lowers an array literal, it declares a local in the
  // sub-expression that holds the literal, after the scope pass ran for the
  // method. The program must still reach IR.
  const char* src =
    "primitive Q\n"
    "  fun f(a: Array[U8], b: Array[U8] = []): Bool => true\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Q.f([1; 2] where b = [3])\n"
    "    let t = ([as U8: 1], [as U8: 2; 3])\n"
    "    if Q.f([1]) then None end\n"
    "    while not Q.f([1]) do None end\n"
    "    match Q.f([1])\n"
    "    | let m: Bool if Q.f([1]) => None\n"
    "    end\n"
    "    let p = (let x: Bool = true; Q.f([1]) and x)";

  DO(test_compile(src, "ir"));
}

// ponylang/ponyc#7771

TEST_F(SubExprScopeTest, UnparenthesizedIfConditionLocalVisibleInConstruct)
{
  const char* src = IN_METHOD(
    "    if let x: U8 = 1; c then\n"
    "      x\n"
    "    elseif let y: U8 = x + 1; c then\n"
    "      x + y\n"
    "    else\n"
    "      x + y\n"
    "    end");

  TEST_COMPILE(src);
}

INFO_TEST(UnparenthesizedIfConditionLocalEndsAtEnd,
  IN_METHOD(
    "    if let x: U8 = 1; c then x else 2 end\n"
    "    x"),
  NO_DECL("x"))

TEST_F(SubExprScopeTest, UnparenthesizedIfConditionNameReusableAfterEnd)
{
  const char* src = IN_METHOD(
    "    let a: U8 = if let x: U8 = 1; c then x else x + 1 end\n"
    "    let x: U8 = 2\n"
    "    a + x");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedElseIfConditionLocalNotInEarlierThen)
{
  const char* src = IN_METHOD(
    "    if c then x elseif let x: U8 = 1; c then x else x end");

  TEST_ERRORS_1(src, NO_DECL("x"));
}

INFO_TEST(UnparenthesizedElseIfConditionLocalEndsAtEnd,
  IN_METHOD(
    "    if c then 1 elseif let x: U8 = 1; c then x else x end\n"
    "    x"),
  NO_DECL("x"))

TEST_F(SubExprScopeTest, UnparenthesizedElseIfCantShadowOuterIfCondition)
{
  const char* src = IN_METHOD(
    "    if let x: U8 = 1; c then\n"
    "      x\n"
    "    elseif let x: U8 = 2; c then\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionLocalVisibleInDoAndElse)
{
  const char* src = IN_METHOD(
    "    while let x: U8 = 1; c do x else x end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionPartialCallInTry)
{
  const char* src =
    "class Lexer\n"
    "  var _pos: U8 = 0\n"
    "  fun _peek(): U8 ? =>\n"
    "    if _pos == 0 then U8(1) else error end\n"
    "  fun ref scan(): U8 =>\n"
    "    var last: U8 = 0\n"
    "    try\n"
    "      while let c = _peek()?; c == 1 do\n"
    "        last = c\n"
    "        _pos = _pos + 1\n"
    "      end\n"
    "    end\n"
    "    last";

  TEST_COMPILE(src);
}

INFO_TEST(UnparenthesizedWhileConditionLocalEndsAtEnd,
  IN_METHOD(
    "    while let x: U8 = 1; c do x else x end\n"
    "    x"),
  NO_DECL("x"))

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionNameReusableAfterEnd)
{
  const char* src = IN_METHOD(
    "    let a: U8 = while let x: U8 = 1; c do x else x end\n"
    "    let x: U8 = 2\n"
    "    a + x");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedMatchGuardLocalVisibleInCaseBody)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let x: U8 = v + 1; x == 2 => x\n"
    "    | let v: U8 if let x: U8 = v + 2; x == 3 => x\n"
    "    else 0 end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, GroupedMatchCasesWithUnparenthesizedGuards)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | 1 if let x: U8 = 1; x == 1\n"
    "    | 2 if let x: U8 = 2; x == 2 => x\n"
    "    else 0 end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, GroupedMatchCaseMissingUnparenthesizedGuardLocal)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | 1 if let x: U8 = 1; x == 1\n"
    "    | 2 => x\n"
    "    else 0 end");

  TEST_ERRORS_1(src, NO_DECL("x"));
}

INFO_TEST(UnparenthesizedMatchGuardLocalEndsBeforeNextCase,
  IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let x: U8 = 1; v == x => x\n"
    "    | let v: U8 => x\n"
    "    else 0 end"),
  NO_DECL("x"))

INFO_TEST(UnparenthesizedMatchGuardLocalEndsBeforeElse,
  IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let x: U8 = 1; v == x => x\n"
    "    else x end"),
  NO_DECL("x"))

TEST_F(SubExprScopeTest, UnparenthesizedMatchGuardCantShadowPatternCapture)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let v: U8 = 1; v == 1 => v\n"
    "    else 0 end");

  TEST_ERRORS_1(src, "can't reuse name 'v'");
}

TEST_F(SubExprScopeTest, MatchCaseBodyCantShadowUnparenthesizedGuardLocal)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let x: U8 = 1; v == x => let x: U8 = 2; x\n"
    "    else 0 end");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(SubExprScopeTest, DestructuringInUnparenthesizedConditionsAndGuards)
{
  const char* src = IN_METHOD(
    "    let r1: U8 =\n"
    "      if (let a: U8, let b: U8) = (1, 2); a == b then a + b else b end\n"
    "    let r2: U8 =\n"
    "      while (let a: U8, let b: U8) = (1, 2); c do a + b else a end\n"
    "    let r3: U8 =\n"
    "      match n\n"
    "      | let v: U8 if (let a: U8, let b: U8) = (1, 2); v == a => a + b\n"
    "      else 0 end\n"
    "    r1 + r2 + r3");

  TEST_COMPILE(src);
}

LEAK_TEST(ParenthesizedDestructuringInIfCondition,
  "    if ((let x: U8, let z: U8) = (1, 2); x == z) then x else 0 end")

TEST_F(SubExprScopeTest, UnparenthesizedIfBodyCantShadowConditionLocal)
{
  const char* src = IN_METHOD(
    "    if let x: U8 = 1; c then let x: U8 = 2; x else 0 end");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileBodyCantShadowConditionLocal)
{
  const char* src = IN_METHOD(
    "    while let x: U8 = 1; c do let x: U8 = 2; x else 0 end");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(SubExprScopeTest, UnparenthesizedConditionCantShadowOuterLocal)
{
  const char* src = IN_METHOD(
    "    let x: U8 = 0\n"
    "    if let x: U8 = 1; c then x else 2 end");

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

INITIALISER_REUSE_TEST(AnUnparenthesizedIfCondition,
  "    let x: U8 = if let x: Bool = c; x then 1 else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(AnUnparenthesizedWhileCondition,
  "    let x: U8 = while let x: Bool = c; x do 1 else 2 end\n"
  "    x")

INITIALISER_REUSE_TEST(AnUnparenthesizedMatchGuard,
  "    let x: U8 =\n"
  "      match n\n"
  "      | let v: U8 if let x: U8 = 1; v == x => x\n"
  "      else 0 end\n"
  "    x")

TEST_F(SubExprScopeTest,
  UninitializedVarInUnparenthesizedConditionAssignedAllPaths)
{
  const char* src = IN_METHOD(
    "    let r1: U8 = if var x: U8; c then x = 1; x else x = 2; x end\n"
    "    let r2: U8 = while var x: U8; c do x = 1; x else x = 2; x end\n"
    "    let r3: U8 =\n"
    "      if var x: U8; c then x = 1; x\n"
    "      elseif c then x = 2; x\n"
    "      else x = 3; x end\n"
    "    let r4: U8 =\n"
    "      match n\n"
    "      | let v: U8 if var x: U8; x = 1; v == 0 => x\n"
    "      else 0 end\n"
    "    r1 + r2 + r3 + r4");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UninitializedVarInElseIfMissingThenAssignment)
{
  const char* src = IN_METHOD(
    "    if var x: U8; c then\n"
    "      0\n"
    "    elseif c then\n"
    "      x = 2\n"
    "      x\n"
    "    else\n"
    "      x = 3\n"
    "      x\n"
    "    end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, UninitializedVarInElseIfConditionWithJumpingBranches)
{
  const char* src = IN_METHOD(
    "    if var x: U8; c then\n"
    "      0\n"
    "    elseif x = 2; c then\n"
    "      return 0\n"
    "    else\n"
    "      return 0\n"
    "    end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, UninitializedVarInFieldInitConditionAssignedAllPaths)
{
  const char* src =
    "class T\n"
    "  let a: U8 = if var x: U8; true then x = 1; x else x = 2; x end\n"
    "  let b: U8 = while var x: U8; false do x = 1; x else x = 2; x end\n"
    "  new create() => None";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest,
  UninitializedVarInLiteralFieldInitConditionAssignedAllPaths)
{
  const char* src = IN_METHOD(
    "    let o = object\n"
    "      let a: U8 = if var x: U8; c then x = 1; x else x = 2; x end\n"
    "      let b: U8 = while var x: U8; c do x = 1; x else x = 2; x end\n"
    "    end\n"
    "    o.a + o.b");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest,
  UninitializedVarInLiteralFieldInitConditionMissingPath)
{
  const char* src = IN_METHOD(
    "    let o = object\n"
    "      let a: U8 = if var x: U8; c then x = 1; x else 2 end\n"
    "    end\n"
    "    o.a");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest,
  UninitializedVarInLiteralFieldInitConditionAllBranchesJump)
{
  const char* src = IN_METHOD(
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try if var x: U8; c then error else error end else 0 end\n"
    "    end\n"
    "    o.a");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest,
  UninitializedVarInUnparenthesizedConditionBothBranchesReturn)
{
  const char* src = IN_METHOD(
    "    if var x: U8; c then return 1 else return 2 end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, UninitializedVarInUnparenthesizedConditionMissingPath)
{
  const char* src = IN_METHOD(
    "    if var x: U8; c then x = 1; x else 2 end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, UninitializedVarInUnparenthesizedWhileMissingPath)
{
  const char* src = IN_METHOD(
    "    while var x: U8; c do x = 1; x else 2 end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest,
  UninitializedVarInUnparenthesizedWhileBothBranchesReturn)
{
  const char* src = IN_METHOD(
    "    while var x: U8; c do return 1 else return 2 end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, UninitializedVarInUnparenthesizedGuardNotAssigned)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | let v: U8 if var x: U8; v == 0 => 1\n"
    "    else 0 end");

  TEST_ERRORS_1(src,
    "Local variable x is not assigned a value in all code paths");
}

TEST_F(SubExprScopeTest, UnparenthesizedIfConditionLocalConsumedInBothBranches)
{
  const char* src = IN_METHOD(
    "    if let a: K iso = K; c then\n"
    "      P.k(consume a)\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedIfConditionLocalConsumedInCondition)
{
  const char* src = IN_METHOD(
    "    if let a: K iso = K; P.k(consume a) == 0 then\n"
    "      P.k(consume a)\n"
    "    else\n"
    "      0\n"
    "    end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionLocalConsumedInBody)
{
  const char* src = IN_METHOD(
    "    while let a: K iso = K; c do\n"
    "      P.k(consume a)\n"
    "    else\n"
    "      0\n"
    "    end");

  TEST_ERRORS_1(src, "identifier 'a' is consumed when the loop exits");
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionVarReassignedInBody)
{
  const char* src = IN_METHOD(
    "    while var a: K iso = K; c do\n"
    "      let r = P.k(consume a)\n"
    "      a = K\n"
    "      r\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionLocalConsumedInElse)
{
  const char* src = IN_METHOD(
    "    while let a: K iso = K; c do\n"
    "      0\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionLocalConsumedInCondition)
{
  const char* src = IN_METHOD(
    "    while let a: K iso = K; P.k(consume a) == 0 do\n"
    "      0\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionConsumeBeforeBreakInElse)
{
  const char* src = IN_METHOD(
    "    while\n"
    "      let a: K iso = K\n"
    "      if c then P.k(consume a); break end\n"
    "      false\n"
    "    do\n"
    "      0\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, UnparenthesizedWhileConditionValueBreakConsumesLocal)
{
  const char* src = IN_METHOD(
    "    while\n"
    "      let a: K iso = K\n"
    "      if c then break P.k(consume a) end\n"
    "      false\n"
    "    do\n"
    "      0\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, OuterLocalConsumedInUnparenthesizedWhileCondition)
{
  const char* src = IN_METHOD(
    "    let a: K iso = K\n"
    "    while let x: U8 = P.k(consume a); x == 0 do 0 else 0 end");

  TEST_ERRORS_1(src, "identifier 'a' is consumed when the loop exits");
}

TEST_F(SubExprScopeTest, OuterVarReassignedInUnparenthesizedWhileCondition)
{
  const char* src = IN_METHOD(
    "    var a: K iso = K\n"
    "    while let x: U8 = P.k(consume a); a = K; c do x else x end\n"
    "    P.k(consume a)");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedMatchGuardLocalConsumedInBody)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let a: K iso = K; v == 0 => P.k(consume a)\n"
    "    else 0 end");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, UnparenthesizedMatchGuardLocalConsumedInGuard)
{
  const char* src = IN_METHOD(
    "    match n\n"
    "    | let v: U8 if let a: K iso = K; P.k(consume a) == 0 =>\n"
    "      P.k(consume a)\n"
    "    else 0 end");

  TEST_ERRORS_2(src, "can't use a consumed local or field in an expression",
    "consume must take 'this', a local, or a parameter");
}

TEST_F(SubExprScopeTest, CapturesOfUnparenthesizedConditionAndGuardLocals)
{
  const char* src = IN_METHOD(
    "    let r1: U8 =\n"
    "      if let x: U8 = 1; c then\n"
    "        let f = {(): U8 => x}\n"
    "        f()\n"
    "      else\n"
    "        let o = object fun m(): U8 => x end\n"
    "        o.m()\n"
    "      end\n"
    "    let r2: U8 =\n"
    "      while let x: U8 = 2; c do\n"
    "        let f = {(): U8 => x}\n"
    "        f()\n"
    "      else\n"
    "        let o = object fun m(): U8 => x end\n"
    "        o.m()\n"
    "      end\n"
    "    let r3: U8 =\n"
    "      match n\n"
    "      | let v: U8 if let x: U8 = v + 1; x == 1 =>\n"
    "        let f = {(): U8 => x}\n"
    "        f()\n"
    "      else 0 end\n"
    "    r1 + r2 + r3");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, FieldInitialiserUnparenthesizedConditionIsolation)
{
  const char* src =
    "class T\n"
    "  let a: U8 = if let x: U8 = 1; x == 1 then x else 0 end\n"
    "  let b: U8 = while let x: U8 = 2; false do x else x end\n"
    "  let c: U8 =\n"
    "    match U8(3)\n"
    "    | let v: U8 if let x: U8 = v; x == 3 => x\n"
    "    else 0 end\n"
    "  new create(x: U8) => None\n"
    "  new other() => let x: U8 = 4";

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest,
  FieldInitialiserUnparenthesizedConditionCantShadowField)
{
  const char* src =
    "class T\n"
    "  let x: U8 = 0\n"
    "  let a: U8 = if let x: U8 = 1; x == 1 then x else 0 end\n"
    "  new create() => None";

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(SubExprScopeTest,
  FieldInitialiserUnparenthesizedConditionCantShadowMethod)
{
  const char* src =
    "class T\n"
    "  let a: U8 = if let m: U8 = 1; m == 1 then m else 0 end\n"
    "  new create() => None\n"
    "  fun m(): U8 => 0";

  TEST_ERRORS_1(src, "can't reuse name 'm'");
}

TEST_F(SubExprScopeTest,
  DirectArrayLiteralsInUnparenthesizedConditionsAndGuards)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if [as U8: 1] is [as U8: 2] then None end\n"
    "    while [as U8: 1] is [as U8: 2] do None end\n"
    "    match U8(1)\n"
    "    | let v: U8 if [as U8: 1] is [as U8: 2] => None\n"
    "    end\n"
    "    let r1: Array[U8] =\n"
    "      if let a = [as U8: 1]; a is a then a else a end\n"
    "    let r2: Array[U8] =\n"
    "      while let a = [as U8: 1]; a isnt a do a else a end\n"
    "    let r3: Array[U8] =\n"
    "      match U8(1)\n"
    "      | let v: U8 if let a = [as U8: 1]; a is a => a\n"
    "      else [as U8: 0] end\n"
    "    (r1, r2, r3)";

  DO(test_compile(src, "ir"));
}

TEST_F(SubExprScopeTest, InitialiserNestedScopeReuseCompilesToIR)
{
  const char* src =
    PRELUDE
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U8 = (let a: Bool = true; if a then 1 else 2 end)\n"
    "    let b: U8 = if let b: Bool = true; b then 3 else 4 end\n"
    "    let c: U8 = while let c: Bool = false; c do 5 else 6 end\n"
    "    let d: U8 =\n"
    "      match a\n"
    "      | let d: U8 => d\n"
    "      end\n"
    "    let e: U8 =\n"
    "      match b\n"
    "      | let v: U8 if let e: U8 = 3; v == e => e\n"
    "      else 0 end\n"
    "    let f: U8 = for f in D.pairs() do f._1 else 7 end\n"
    "    let g: U8 = with g = D do g.next()._1 end\n"
    "    (let h: U8, let i: U8) = (let h: U8 = 8; (h, h))\n"
    "    (a, b, c, d, e, f, g, h, i)";

  DO(test_compile(src, "ir"));
}

TEST_F(SubExprScopeTest, SelfInitVarAssignDiscardedRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (x = 1; 2)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignAndReadRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (x = 1; x)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignValueNeededRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (x = 1)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitLetAssignValueNeededRejected)
{
  const char* src = IN_METHOD(
    "    let x: U8 = (x = 1)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignUsedInLetRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (let y: U8 = (x = 1); 2)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitLetAssignDiscardedRejected)
{
  const char* src = IN_METHOD(
    "    let x: U8 = (x = 1; 2)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarMultiDotAssignRejected)
{
  const char* src =
    "class F\n"
    "  var f: U8 = 0\n"
    "class T\n"
    "  fun t() =>\n"
    "    var x: F = (x.f = 1; F)";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, SelfInitVarNestedTupleLhsAssignRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = ((x, let y: U8) = (1, 2); 3)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarLiveShadowingRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (x = 1\n"
    "      let y: U8 = (let x: Bool = true; if x then 2 else 3 end)\n"
    "      x + y)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarInCtorReceiverRejected)
{
  const char* src =
    "class C\n"
    "  let n: U8\n"
    "  new create(n': U8 = 0) => n = n'\n"
    "class T\n"
    "  fun t(): U8 =>\n"
    "    var y: C = (y = C(3); C).create(4)\n"
    "    y.n";

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitTupleVarAssignRejected)
{
  const char* src =
    "class C\n"
    "  let n: U8\n"
    "  new create(n': U8 = 0) => n = n'\n"
    "class T\n"
    "  fun t(): U8 =>\n"
    "    (var a: C, var b: C) = (a = C(5); (C(6), C(7)))\n"
    "    a.n + b.n";

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitParenthesizedVarAssignRejected)
{
  const char* src =
    "class C\n"
    "  let n: U8\n"
    "  new create(n': U8 = 0) => n = n'\n"
    "class T\n"
    "  fun t(): U8 =>\n"
    "    (var z: C) = (z = C(8); C(9))\n"
    "    z.n";

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignInIfBranchRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (if c then x = 1 end; 2)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignInWhileCondRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (while (x = 1; false) do None end; 2)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignInTryRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (try x = 1 end; 2)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignInObjectFieldInitRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (let o = object let y: U8 = (x = 1; 2) end; o.y)\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitVarAssignInLambdaCaptureValueRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (let f = {()(y: U8 = (x = 1; 2)): U8 => y}; f())\n"
    "    x");

  TEST_ERRORS_1(src,
    "can't assign to a local variable inside its own initialiser");
}

TEST_F(SubExprScopeTest, SelfInitAddressOfRejected)
{
  const char* src =
    "use @f[None](p: Pointer[U8] tag)\n"
    "class T\n"
    "  fun t(): U8 =>\n"
    "    var x: U8 = (@f(addressof x); 1)\n"
    "    x";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, SelfInitConsumeRejected)
{
  const char* src = IN_METHOD(
    "    var x: U8 = (let y = consume x; 1)\n"
    "    x");

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, SelfInitLetConsumeRejected)
{
  const char* src = IN_METHOD(
    "    let x: U8 = consume x\n"
    "    0");

  TEST_ERRORS_2(src,
    "can't assign to a let or embed definition more than once",
    "left side must be something that can be assigned to");
}

TEST_F(SubExprScopeTest, SelfInitDigestOfRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (let d = digestof x; D)\n"
    "    0");

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, SelfInitLambdaCaptureRejected)
{
  const char* src = IN_METHOD(
    "    let x: U8 = (let f = {(): U8 => x}; 1)\n"
    "    x");

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, SelfInitObjectCaptureRejected)
{
  const char* src = IN_METHOD(
    "    let x: U8 = (let o = object fun f(): U8 => x end; 1)\n"
    "    x");

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclBeforeRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (let y: U8 = (let x: U8 = 1; x); x.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ(err->frame->msg, "nested declaration of 'x'");
}

TEST_F(SubExprScopeTest, SelfInitVarCtorShorthandNestedRedeclBeforeRejected)
{
  const char* src = IN_METHOD(
    "    var x: D = (let y: U8 = (let x: U8 = 1; x); x.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclAfterRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (let y: D = x.create(); (let x: U8 = 1; x); y)\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclInArgRejected)
{
  const char* src =
    "class C\n"
    "  new create(v: U8) => None\n"
    "class T\n"
    "  fun t() =>\n"
    "    let x: C = x.create((let x: U8 = 1; x))";

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclInIfBranchRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = if c then let x: U8 = 1; D else x.create() end\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclInRecoverRejected)
{
  const char* src = IN_METHOD(
    "    let x: D iso =\n"
    "      recover (let y: U8 = (let x: U8 = 1; x); x.create()) end\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest,
  SelfInitCtorShorthandNestedRedeclInUnparenIfCondRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (if let x: U8 = 1; c then None end; x.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest,
  SelfInitCtorShorthandNestedRedeclInUnparenWhileCondRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (while let x: U8 = 1; false do None end; x.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest,
  SelfInitCtorShorthandNestedRedeclInMatchCaptureRejected)
{
  const char* src = IN_METHOD(
    "    let x: D =\n"
    "      match n\n"
    "      | let x: U8 if x == 0 => D\n"
    "      else x.create() end\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclInForRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (for x in D.pairs() do None end; x.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclInWithRejected)
{
  const char* src = IN_METHOD(
    "    let x: D = (with x = D do None end; x.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandNestedRedeclInTupleInitRejected)
{
  const char* src = IN_METHOD(
    "    (let x: D, let y: U8) = (x.create(), (let x: U8 = 1; x))\n"
    "    y");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandCaseOnlyNestedRedeclRejected)
{
  const char* src = IN_METHOD(
    "    let foo: D = (let y: U8 = (let fOo: U8 = 1; fOo); foo.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'foo' to call a constructor in its own initialiser when a "
    "nested scope redeclares it");
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ(err->frame->msg,
    "nested declaration of 'fOo' differs only by case");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandCaseOnlyRootParenRedeclRejected)
{
  const char* src = IN_METHOD(
    "    let foo: D = (let fOo: U8 = 1; foo.create())\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'foo' to call a constructor in its own initialiser when a "
    "nested scope redeclares it");
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE(err, nullptr);
  ASSERT_NE(err->frame, nullptr);
  ASSERT_STREQ(err->frame->msg,
    "nested declaration of 'fOo' differs only by case");
}

TEST_F(SubExprScopeTest,
  SelfInitCtorShorthandInObjectFieldInitWithOuterRedeclRejected)
{
  const char* src = IN_METHOD(
    "    let x: D =\n"
    "      (let y: U8 = (let x: U8 = 1; x)\n"
    "       let o = object let a: D = x.create() end\n"
    "       o.a)\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest,
  SelfInitCtorShorthandInLambdaCaptureValueWithOuterRedeclRejected)
{
  const char* src = IN_METHOD(
    "    let x: D =\n"
    "      (let y: U8 = (let x: U8 = 1; x)\n"
    "       let f = {()(a: D = x.create()): D box => a}\n"
    "       D)\n"
    "    0");

  TEST_ERRORS_1(src,
    "can't use 'x' to call a constructor in its own initialiser when a nested "
    "scope redeclares it");
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandAllowed)
{
  const char* src =
    PRELUDE
    "type MyD is D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: D = a.create()\n"
    "    var b: D = b.create()\n"
    "    let c: D iso = recover c.create() end\n"
    "    (let d: D, let e: D) = (d.create(), e.create())\n"
    "    let f: Array[U8] ref = f.create(4)\n"
    "    let g: MyD = g.create()\n"
    "    var h: D\n"
    "    h = h.create()\n"
    "    (a, b, consume c, d, e, f, g, h)";

  DO(test_compile(src, "ir"));
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandDifferentNestedNameAllowed)
{
  const char* src = IN_METHOD(
    "    let x: D = (let y: U8 = (let x': U8 = 1; x'); x.create())\n"
    "    0");

  TEST_COMPILE(src);
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandInnerOwnNameAllowed)
{
  const char* src =
    PRELUDE
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: D = (let x: D = x.create(); x)\n"
    "    let y: D = (let y: D = D; y.create())\n"
    "    (x, y)";

  DO(test_compile(src, "ir"));
}

TEST_F(SubExprScopeTest, SelfInitCtorShorthandSeparateNamespaceLiteralsAllowed)
{
  const char* src =
    PRELUDE
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: D = (let o = object let a: U8 = 1 end; a.create())\n"
    "    let b: D =\n"
    "      (let o = object let y: U8 = (let b: U8 = 1; b) end; b.create())\n"
    "    let d: D = (let f = {(d: U8): U8 => d}; d.create())\n"
    "    let e: D = (let f = {()(e: U8 = 1): U8 => e}; e.create())\n"
    "    let g: D =\n"
    "      (let f = {()(y: U8 = (let g: U8 = 1; g)): U8 => y}; g.create())\n"
    "    let h: D = (let f = @{(h: U8): U8 => h}; h.create())\n"
    "    let i: D = (let f = @{(): U8 => let i: U8 = 1; i}; i.create())\n"
    "    let j: D =\n"
    "      (let o = object\n"
    "        let v: D = (let y: U8 = (let j: U8 = 1; j); j.create())\n"
    "      end; o.v)\n"
    "    let k: D =\n"
    "      (let f = {()(v: D = (let y: U8 = (let k: U8 = 1; k); k.create())):\n"
    "        D box => v}; D)\n"
    "    (a, b, d, e, g, h, i, j, k)";

  DO(test_compile(src, "ir"));
}

TEST_F(SubExprScopeTest, UninitVarAssignedInLaterAssignmentAllowed)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: U8\n"
    "    x = (x = 1; 2)\n"
    "    var a: U8\n"
    "    var b: U8\n"
    "    (a, b) = (a = 1; (2, 3))\n"
    "    (x, a, b)";

  DO(test_compile(src, "ir"));
}

TEST_F(SubExprScopeTest, SelfInitNestedVarReassignSameNameAllowed)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: U8 = (var x: U8 = 1; x = 2; x)\n"
    "    x";

  DO(test_compile(src, "ir"));
}
