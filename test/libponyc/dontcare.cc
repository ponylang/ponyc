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

  TEST_ERRORS_1(src, "left side must be something that can be assigned to");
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
