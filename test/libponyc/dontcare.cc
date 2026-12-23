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

  TEST_ERRORS_1(src, "can't declare '_' without assigning to it");
}


TEST_F(DontcareTest, CannotReadStandaloneUntypedLetDontcare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (let _)";

  TEST_ERRORS_1(src, "can't declare '_' without assigning to it");
}


TEST_F(DontcareTest, CannotReadStandaloneUntypedVarDontcare)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U32 = (var _)";

  TEST_ERRORS_1(src, "can't declare '_' without assigning to it");
}


TEST_F(DontcareTest, CannotUseStandaloneDontcare)
{
  // The value isn't needed in any of these.
  const char* places[] = {
    "    %\n    None\n",
    "    (%)\n    None\n",
    "    if true then % else None end\n    None\n",
    "    if true then None else % end\n    None\n",
    "    match U32(1) | 1 => % end\n    None\n",
    "    try error else % end\n    None\n",
    "    try error then % end\n    None\n",
    "    while true do break % end\n    None\n",
    "    let x: U32 = try error else U32(2) then % end\n",
    "    recover % end\n    None\n",
    "    %\n"};

  const char* forms[][2] = {
    {"_", "can't read from '_'"},
    {"let _", "can't declare '_' without assigning to it"},
    {"let _: U32", "can't declare '_' without assigning to it"},
    {"var _", "can't declare '_' without assigning to it"},
    {"var _: U32", "can't declare '_' without assigning to it"},
    {"var _: String iso^", "can't declare '_' without assigning to it"}};

  for(const char* place : places)
  {
    for(auto form : forms)
    {
      TearDown();
      SetUp();

      std::string src = std::string("actor Main\n"
        "  new create(env: Env) =>\n") + place;
      src.replace(src.find('%'), 1, form[0]);

      TEST_ERRORS_1(src.c_str(), form[1]);
    }
  }
}


TEST_F(DontcareTest, CannotUseTypedVarDontcareInMatchTuplePattern)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match (U32(1), U32(2))\n"
    "    | ((None; var _: U32), 2) => None\n"
    "    end";

  TEST_ERRORS_1(src, "can't declare '_' without assigning to it");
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
    "    (var _, (_, var y)) = (U32(1), (U32(2), U32(3)))\n"
    "    for _ in [as U32: 1].values() do None end\n"
    "    for (_, z) in [as (U32, U32): (1, 2)].values() do None end\n"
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

  TEST_ERRORS_1(src, "can't declare '_' without assigning to it");
}


TEST_F(DontcareTest, CanUseDontcareInTryThenInValuePosition)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U32 = try error else U32(2) then let _: U32 = U32(3) end\n"
    "    let z: U32 = try error else U32(2) then _ = U32(3) end";

  DO(test_compile(src, "ir"));
}


TEST_F(DontcareTest, CannotUseDontcareInRecoverInStatementPosition)
{
  // The body of a recover is always used, even if the recover isn't.
  for(const char* statement : {
    "recover _ = U32(1) end",
    "recover let _ = U32(1) end",
    "recover var _ = U32(1) end",
    "recover (_ = U32(1)) end",
    "recover iso _ = U32(1) end",
    "recover trn _ = U32(1) end",
    "recover ref _ = U32(1) end",
    "recover val _ = U32(1) end",
    "recover box _ = U32(1) end",
    "recover tag _ = U32(1) end",
    "recover recover _ = U32(1) end end",
    "recover None; _ = U32(1) end",
    "recover if true then U32(2) else _ = U32(1) end end",
    "recover if true then _ = U32(1) else U32(2) end end",
    "recover match U32(1) | 2 => _ = U32(1) else None end end",
    "recover match U32(1) | 2 => None else _ = U32(1) end end",
    "recover while true do _ = U32(1) else U32(2) end end",
    "recover while true do U32(1) else _ = U32(2) end end",
    "recover while true do break (_ = U32(1)) end end",
    "recover repeat _ = U32(1) until true end end",
    "recover try error else _ = U32(1) end end",
    "recover iso (let a, (_, let b)) = (U32(1), (U32(2), U32(3))) end",
    "recover (_, let a) = (U32(1), U32(2)) end",
    "recover (let a, _) = (U32(1), U32(2)) end",
    "let x: U32 = try error else U32(2) then recover _ = U32(3) end end"})
  {
    for(const char* method : {"new create(env: Env) =>\n",
      "new create(env: Env) => None\n  be action() =>\n",
      "new create(env: Env) => None\n  fun f() =>\n"})
    {
      SCOPED_TRACE(statement);
      TearDown();
      SetUp();
      std::string src = std::string("actor Main\n  ") + method + "    " +
        statement + "\n";
      TEST_ERRORS_1(src.c_str(), "can't read from '_'");
    }
  }
}


TEST_F(DontcareTest, CanUseDontcareInRecoverBeforeItsResult)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover _ = U32(1); U32(2) end\n"
    "    recover try error else U32(2) then _ = U32(3) end end\n"
    "    let x = recover val (_, let a) = (U32(1), U32(2)); a end";

  DO(test_compile(src, "ir"));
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
    "    None\n"
    "  be order_a() =>\n"
    "    if true then 1 elseif false then U32(2) else _ = U32(1) end\n"
    "  be order_b() =>\n"
    "    if true then 1 elseif false then _ = U32(1) else U32(2) end";

  DO(test_compile(src, "ir"));
}
