#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }


class DontcareTest : public PassTest
{};


TEST_F(DontcareTest, TypeCantBeDontcare)
{
  const char* src =
    "class C\n"
    "  let x: _";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(DontcareTest, ComplexTypeCantBeDontcare)
{
  const char* src =
    "class C\n"
    "  let x: (_ | None)";

  TEST_ERRORS_1(src, "can't use '_' as a type name");
}


TEST_F(DontcareTest, CanAssignToDontcare)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    _ = None";

  TEST_COMPILE(src);
}


TEST_F(DontcareTest, CanAssignToDontcareDeclInfer)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let _ = None";

  TEST_COMPILE(src);
}


TEST_F(DontcareTest, CanAssignToDontcareDeclWithType)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let _: None = None";

  TEST_COMPILE(src);
}


TEST_F(DontcareTest, CannotAssignFromDontcare)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let x = _";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotChainAssignDontcare)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    _ = _ = None";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotCallMethodOnDontcare)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    _.foo()";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CanUseDontcareNamedCapture)
{
  const char* src =
    "class C\n"
    "  fun f(x: None) =>\n"
    "    match x\n"
    "    | let _: None => None\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(DontcareTest, CannotUseDontcareNamedCaptureNoType)
{
  const char* src =
    "class C\n"
    "  fun f(x: None) =>\n"
    "    match x\n"
    "    | let _ => None\n"
    "    end";

  TEST_ERRORS_1(src, "capture types cannot be inferred");
}


TEST_F(DontcareTest, CanUseDontcareInTupleLHS)
{
  const char* src =
    "class C\n"
    "  fun f(x: None) =>\n"
    "    (let a, _) = (None, None)";

  TEST_COMPILE(src);
}


TEST_F(DontcareTest, CannotUseDontcareInTupleRHS)
{
  const char* src =
    "class C\n"
    "  fun f(x: None) =>\n"
    "    (let a, let b) = (None, _)";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotUseDontcareAsArgumentInCaseExpression)
{
  // From issue #1922
  const char* src =
    "class C\n"
    "  new create(i: U32) => None\n"
    "  fun eq(that: C): Bool => false\n"

    "primitive Foo\n"
    "  fun apply(c: (C | None)) =>\n"
    "    match c\n"
    "    | C(_) => None\n"
    "    end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotUseDontcareAsFunctionArgument)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8) =>\n"
    "    f(_)";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(DontcareTest, CannotUseDontcareInCaseExpression)
{
  const char* src =
    "class C\n"
    "  fun c_ase(x: (I32 | None)): I32 =>\n"
    "    match x\n"
    "      | let x1: I32 => x1\n"
    "      | _ => 42\n"
    "    end";
  TEST_ERRORS_1(src, "can't have a case with `_` only, use an else clause");
}


TEST_F(DontcareTest, CannotReadTypedLetDontcareAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: (U32 | None) = (let _: (U32 | None) = U32(1))";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadUntypedLetDontcareAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (let _ = U32(1))";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadTypedVarDontcareAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (var _: U32 = U32(1))";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReturnTypedLetDontcareAssign)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    let _: U32 = U32(1)";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadTypedLetDontcareInTupleAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: U32 = 0\n"
    "    let p: (U32, U32) = ((let _: U32, x) = (U32(1), U32(2)))";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadStandaloneTypedVarDontcare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (var _: String)";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadStandaloneUntypedLetDontcare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (let _)";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadStandaloneUntypedVarDontcare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (var _)";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotUseTypedVarDontcareInMatchTuplePattern)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match (U32(1), U32(2))\n"
    "    | ((None; var _: U32), 2) => None\n"
    "    end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotUseDontcareTupleInMultiStatementMatchPattern)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match ((U32(1), U32(2)), U32(3))\n"
    "    | ((None; (_, U32(2))), 3) => None\n"
    "    end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotUseParenthesizedDontcareAsCasePattern)
{
  const char* src =
    "class C\n"
    "  fun f(x: (I32 | None)) =>\n"
    "    match x\n"
    "    | (_) => None\n"
    "    end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CanUseDontcareInStatementAndParenthesizedPositions)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let _: (U32 | None) = U32(1)\n"
    "    var _: U32 = U32(2)\n"
    "    (let _: U32) = U32(1)\n"
    "    ((let _: U32)) = U32(1)\n"
    "    (_) = U32(1)\n"
    "    (let _: U32, let x: U32) = (U32(1), U32(2))\n"
    "    var _: U32\n"
    "    match (U32(1), U32(2))\n"
    "    | ((_), 2) => None\n"
    "    end\n"
    "    let t: ((U32, U32) | None) = (U32(1), U32(2))\n"
    "    match t\n"
    "    | ((_), 2) => None\n"
    "    end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, TypedDontcareStillChecksSubtypeOnAssign)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let _: None = U32(1)";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(DontcareTest, CannotUseDontcareRefInMultiStatementMatchTuplePattern)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match (U32(1), U32(2))\n"
    "    | ((None; _), 2) => None\n"
    "    end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadTypedLetDontcareInArrayNonFinalElement)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = [let _: (U32 | None) = U32(1); U32(2)]";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadStandaloneTypedVarDontcareInArrayNonFinalElement)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = [var _: U32; U32(2)]";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CanUseDontcareInTryThenInValuePosition)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U32 = try error else U32(2) then let _: U32 = U32(3) end\n"
    "    let y: U32 = try error else U32(2) then var _: U32 end\n"
    "    let z: U32 = try error else U32(2) then _ = U32(3) end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, CanUseDontcareInRecoverInStatementPosition)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover _ = U32(1) end\n"
    "    recover let _ = U32(1) end\n"
    "    recover var _ = U32(1) end\n"
    "    recover var _ end\n"
    "    recover _ end\n"
    "    recover (_ = U32(1)) end\n"
    "    recover iso _ = U32(1) end\n"
    "    recover trn _ = U32(1) end\n"
    "    recover ref _ = U32(1) end\n"
    "    recover val _ = U32(1) end\n"
    "    recover box _ = U32(1) end\n"
    "    recover tag _ = U32(1) end\n"
    "    recover recover _ = U32(1) end end\n"
    "    recover iso recover val _ = U32(1) end end\n"
    "    recover if true then _ = U32(1) else _ = U32(2) end end\n"
    "    recover if true then U32(2) else _ = U32(1) end end\n"
    "    recover\n"
    "      if true then (_, let a) = (U32(1), U32(2)) else U32(3) end\n"
    "    end\n"
    "    let x: U32 = try error else U32(2) then recover _ = U32(3) end end\n"
    "    recover _ = U32(1) end\n"
    "  be action() =>\n"
    "    recover _ = U32(1) end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, CanUseDontcareInTupleDestructureInRecover)
{
  const char* src =
    "class C\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover (_, let a) = (U32(1), U32(2)) end\n"
    "    recover val (_, let b) = (U32(1), U32(2)) end\n"
    "    recover iso (_, let c) = (U32(1), C) end\n"
    "    recover iso (let e, _) = (C, U32(1)) end\n"
    "    recover iso (_, _) = (U32(1), U32(2)) end\n"
    "    recover (_, (_, let d)) = (U32(1), (U32(2), U32(3))) end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, CantRecoverInvalidCapSiblingWithDontcareInTuple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso (_, let a) = (U32(1), U32(2)) end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverInvalidCapUnionWithDontcareTuple)
{
  const char* src =
    "class C\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      if true then (_, let a) = (U32(1), C) else U32(3) end\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverMultipleMutableSiblingsWithDontcareInTuple)
{
  const char* src =
    "class C\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      let y: C = C\n"
    "      (_, let a, let b) = (U32(1), y, y)\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverMultipleMutableSiblingsSeparatedByDontcare)
{
  const char* src =
    "class C\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      let y: C = C\n"
    "      (let a, _, let b) = (y, U32(1), y)\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverMultipleMutableSiblingsInNestedDontcareTuple)
{
  const char* src =
    "class C\n"
    "  new ref create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      let y: C = C\n"
    "      (_, (_, let a, let b)) = (U32(1), (U32(2), y, y))\n"
    "    end";

  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CannotReadDontcareAssignFromRecoverInValuePosition)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = recover _ = U32(1) end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadBareDontcareFromRecoverInValuePosition)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = recover _ end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, CannotReadDontcareTupleFromRecoverInValuePosition)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = recover var a: U32 = 0; (_, a) = (U32(1), U32(2)) end";

  TEST_ERRORS_1(src, "can't read from '_'");
}


TEST_F(DontcareTest, LiteralInferenceWithDontcareBranchOrderIndependent)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if true then 1 elseif false then U32(2) else _ = U32(1) end\n"
    "    if true then 1 elseif false then _ = U32(1) else U32(2) end\n"
    "    if true then\n"
    "      if true then _ = U32(1) else U32(2) end\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "    if true then\n"
    "      if true then U32(2) else _ = U32(1) end\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "    if true then\n"
    "      1\n"
    "    elseif false then\n"
    "      \"a\"\n"
    "    elseif false then\n"
    "      _ = U32(1)\n"
    "    else\n"
    "      U32(2)\n"
    "    end\n"
    "    if true then\n"
    "      1\n"
    "    elseif false then\n"
    "      \"a\"\n"
    "    elseif false then\n"
    "      U32(2)\n"
    "    else\n"
    "      _ = U32(1)\n"
    "    end\n"
    "    if true then\n"
    "      (1, U32(2))\n"
    "    elseif false then\n"
    "      (let a: U32, _) = (U32(1), U32(2))\n"
    "    else\n"
    "      (_, let b: U32) = (U32(1), U32(2))\n"
    "    end\n"
    "    if true then\n"
    "      (1, U32(2))\n"
    "    elseif false then\n"
    "      (_, let b: U32) = (U32(1), U32(2))\n"
    "    else\n"
    "      (let a: U32, _) = (U32(1), U32(2))\n"
    "    end\n"
    "    None\n"
    "  be order_a() =>\n"
    "    if true then 1 elseif false then U32(2) else _ = U32(1) end\n"
    "  be order_b() =>\n"
    "    if true then 1 elseif false then _ = U32(1) else U32(2) end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, RecoverDefaultCapWithDontcareBothOrders)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover if true then U32(2) else _ = U32(1) end end\n"
    "    recover if true then _ = U32(1) else U32(2) end end\n"
    "    recover if true then _ = U32(1) else _ = U32(2) end end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, CantRecoverIsoIfDontcareOrderA)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso if true then U32(2) else _ = U32(1) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoIfDontcareOrderB)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso if true then _ = U32(1) else U32(2) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoIftypeDontcareOrderA)
{
  // From issue #6970.
  const char* src =
    "class C[A]\n"
    "  fun f() =>\n"
    "    recover iso iftype A <: U32 then U32(2) else _ = U32(1) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoIftypeDontcareOrderB)
{
  // From issue #6970.
  const char* src =
    "class C[A]\n"
    "  fun f() =>\n"
    "    recover iso iftype A <: U32 then _ = U32(1) else U32(2) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoMatchDontcareOrderA)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso match U32(1) | 1 => U32(2) else _ = U32(1) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoMatchDontcareOrderB)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso match U32(1) | 1 => _ = U32(1) else U32(2) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoWhileDontcareOrderA)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      while true do U32(2) else _ = U32(1) end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoWhileDontcareOrderB)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      while true do _ = U32(1) else U32(2) end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoWhileBreakDontcare)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      while true do break U32(2) else _ = U32(1) end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoRepeatDontcareOrderA)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      repeat if true then break end; U32(2) until true\n"
    "      else _ = U32(1) end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoRepeatDontcareOrderB)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      repeat if true then break end; _ = U32(1) until true\n"
    "      else U32(2) end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoTryDontcareOrderA)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso try U32(2) else _ = U32(1) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverIsoTryDontcareOrderB)
{
  // From issue #6970.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso try _ = U32(1) else U32(2) end end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverComplementaryDontcareTuplesRefOrderA)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C tag = C\n"
    "    recover ref\n"
    "      if true then\n"
    "        (_, let a: C tag) = (C, t)\n"
    "      else\n"
    "        (let b: C ref, _) = (C, t)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverComplementaryDontcareTuplesRefOrderB)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C tag = C\n"
    "    recover ref\n"
    "      if true then\n"
    "        (let b: C ref, _) = (C, t)\n"
    "      else\n"
    "        (_, let a: C tag) = (C, t)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverComplementaryDontcareTuplesIso3OrderA)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      if true then\n"
    "        (let a: C ref, let b: C ref, _) = (C, C, C)\n"
    "      else\n"
    "        (_, _, let c: C ref) = (C, C, C)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverComplementaryDontcareTuplesIso3OrderB)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      if true then\n"
    "        (_, _, let c: C ref) = (C, C, C)\n"
    "      else\n"
    "        (let a: C ref, let b: C ref, _) = (C, C, C)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverConcreteAndDontcareTupleOrderA)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C tag = C\n"
    "    recover iso\n"
    "      if true then\n"
    "        (let a: C tag, let b: C ref) = (t, C)\n"
    "      else\n"
    "        (_, let c: C ref) = (U32(1), C)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverConcreteAndDontcareTupleOrderB)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C tag = C\n"
    "    recover iso\n"
    "      if true then\n"
    "        (_, let c: C ref) = (U32(1), C)\n"
    "      else\n"
    "        (let a: C tag, let b: C ref) = (t, C)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverNestedUnionDontcareTuplesOrderA)
{
  // From issue #6970.
  const char* src =
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C3 tag = C3\n"
    "    recover ref\n"
    "      if true then\n"
    "        if true then\n"
    "          (let a: C1 ref, let b: C2 ref) = (C1, C2)\n"
    "        else\n"
    "          (_, let c: C3 tag) = (C1, t)\n"
    "        end\n"
    "      else\n"
    "        if true then\n"
    "          (let d: C2 ref, let e: C1 ref) = (C2, C1)\n"
    "        else\n"
    "          (let f: C3 ref, _) = (C3, t)\n"
    "        end\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverNestedUnionDontcareTuplesOrderB)
{
  // From issue #6970.
  const char* src =
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C3 tag = C3\n"
    "    recover ref\n"
    "      if true then\n"
    "        if true then\n"
    "          (let d: C2 ref, let e: C1 ref) = (C2, C1)\n"
    "        else\n"
    "          (let f: C3 ref, _) = (C3, t)\n"
    "        end\n"
    "      else\n"
    "        if true then\n"
    "          (let a: C1 ref, let b: C2 ref) = (C1, C2)\n"
    "        else\n"
    "          (_, let c: C3 tag) = (C1, t)\n"
    "        end\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverDontcareTupleUnionedWithAnyRefOrderA)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      if true then\n"
    "        (_, let a: U32) = (U32(1), U32(2))\n"
    "      else\n"
    "        let x: Any ref = C\n"
    "        x\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverDontcareTupleUnionedWithAnyRefOrderB)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover iso\n"
    "      if true then\n"
    "        let x: Any ref = C\n"
    "        x\n"
    "      else\n"
    "        (_, let a: U32) = (U32(1), U32(2))\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverDontcareTupleUnionedWithAnyBoxOrderA)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C tag = C\n"
    "    recover val\n"
    "      if true then\n"
    "        (_, let a: C tag) = (C, t)\n"
    "      else\n"
    "        let x: Any box = C\n"
    "        x\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}


TEST_F(DontcareTest, CantRecoverDontcareTupleUnionedWithAnyBoxOrderB)
{
  // From issue #6970.
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: C tag = C\n"
    "    recover val\n"
    "      if true then\n"
    "        let x: Any box = C\n"
    "        x\n"
    "      else\n"
    "        (_, let a: C tag) = (C, t)\n"
    "      end\n"
    "    end";
  TEST_ERRORS_1(src, "can't recover to this capability");
}
