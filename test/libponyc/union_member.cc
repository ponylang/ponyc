#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"


// A struct or a bare type can't be a member of a union or intersection type,
// wherever a program writes one or the compiler forms one.

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define MAIN \
  "actor Main\n" \
  "  new create(env: Env) => None\n"

#define STRUCT_IN_UNION \
  "S ref is a struct, so it can't be a member of a union type"
#define STRUCT_VAL_IN_UNION \
  "S val is a struct, so it can't be a member of a union type"
#define BARE_IN_UNION \
  "@{(U32): U32} val is a bare type, so it can't be a member of a union type"
#define BARE_IN_ISECT \
  "@{(U32): U32} val is a bare type, so it can't be a member of an " \
  "intersection type"
#define VALUE_STRUCT_IN_UNION \
  "and a struct can't be a member of a union type"
#define VALUE_BARE_IN_UNION \
  "and a bare type can't be a member of a union type"
#define BARE_LAMBDAS_DIFFER \
  "the branches of this expression have different bare lambda types"

// One error with the text `err`, and one info line under it for each text in
// `infos`, which ends with NULL.
#define TEST_ERROR_WITH_INFOS(src, err, ...) \
  { const char* errs[] = {err, NULL}; \
    const char* infos[] = {__VA_ARGS__}; \
    const char** frames[] = {infos, NULL}; \
    DO(test_expected_error_frames(src, "ir", errs, frames)); }

#define EXPECTED_TYPE_INFO(type) \
  "the branches don't all fit " type ", the type that the expression's value"

#define IFTYPE_INFO "names the type parameter of the iftype's condition"

// A bare lambda with the signature @{(Bool): U32}.
#define LB "@{(b: Bool): U32 => 0}"

// Bare lambdas with the signature @{(U32): U32}.
#define L1 "@{(x: U32): U32 => x}"
#define L2 "@{(y: U32): U32 => y}"
#define L3 "@{(z: U32): U32 => z}"

// FIT_VALUE is an iftype whose branches have different bare lambda types. Both
// fit FIT_TYPE, because T is a U32 in the then branch, but they don't combine
// on their own. A program that uses them has a type parameter `T: Any val`.
#define FIT_TYPE "@{(T): U32}"
#define FIT_VALUE \
  "(iftype T <: U32 then @{(x: U32): U32 => x} else @{(x: T): U32 => 0} end)"

#define GROWING_INTERFACES \
  "class W[A]\n" \
  "interface val Grow1[A]\n" \
  "  fun f(): Grow1[W[A]]\n" \
  "interface val Grow2[A]\n" \
  "  fun f(): Grow2[W[A]]\n"

#define MAIN_CALLS_F \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    P.f(true)\n"


class UnionMemberTest : public PassTest
{};


TEST_F(UnionMemberTest, StructInWrittenUnion)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(x: (S | None)) => None\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, StructInWrittenIntersection)
{
  const char* src =
    "struct S\n"
    "class C\n"
    "primitive P\n"
    "  fun f(x: (C & S)) => None\n"
    MAIN;

  TEST_ERRORS_1(src,
    "S ref is a struct, so it can't be a member of an intersection type");
}


TEST_F(UnionMemberTest, BareInWrittenUnion)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (@{(U32): U32} | None)) => None\n"
    MAIN;

  TEST_ERRORS_1(src, BARE_IN_UNION);
}


TEST_F(UnionMemberTest, BareInWrittenIntersection)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: (@{(U32): U32} & @{(U32): U32})) => None\n"
    MAIN;

  TEST_ERRORS_2(src, BARE_IN_ISECT, BARE_IN_ISECT);
}


TEST_F(UnionMemberTest, NullablePointerInWrittenUnion)
{
  // NullablePointer is a struct, so it is an optional value by itself.
  const char* src =
    "primitive P\n"
    "  fun f(x: (NullablePointer[U8] | None)) => None\n"
    MAIN;

  TEST_ERRORS_1(src,
    "NullablePointer[U8 val] ref is a struct, so it can't be a member of a "
    "union type");
}


TEST_F(UnionMemberTest, StructThroughAliasInWrittenUnion)
{
  const char* src =
    "struct S\n"
    "type W is S\n"
    "type B is @{(U32): U32}\n"
    "primitive P\n"
    "  fun f(x: (W | None)) => None\n"
    "  fun g(x: (B | None)) => None\n"
    MAIN;

  TEST_ERRORS_2(src,
    "W is a struct, so it can't be a member of a union type",
    "B is a bare type, so it can't be a member of a union type");
}


TEST_F(UnionMemberTest, StructOnRightOfArrowInWrittenUnion)
{
  const char* src =
    "struct S\n"
    "class C\n"
    "  fun f(x: (this->S | None)) => None\n"
    MAIN;

  TEST_ERRORS_1(src,
    "this->S ref is a struct, so it can't be a member of a union type");
}


TEST_F(UnionMemberTest, StructInNestedUnionReportedOnce)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(x: (S | None | U8)) => None\n"
    "  fun g(x: (U8 | (S | None))) => None\n"
    MAIN;

  TEST_ERRORS_2(src, STRUCT_IN_UNION, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, StructInAliasedUnionReportedWhereWritten)
{
  // The alias's union is checked where the alias writes it, not where a
  // program uses the alias.
  const char* src =
    "struct S\n"
    "type U is (S | None)\n"
    "primitive P\n"
    "  fun f(x: U) => None\n"
    "  fun g(x: (U | U8)) => None\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, StructInWrittenConstraint)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: (S | None)]() => None\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, StructInIftypeSupertypeReportedOnce)
{
  // The supertype is also copied into the narrowed type parameter's bound.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: (S val | None) then None end\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_VAL_IN_UNION);
}


TEST_F(UnionMemberTest, StructInMethodGuardSupertypeReportedOnce)
{
  const char* src =
    "struct S\n"
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: (S val | None) => 1\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_VAL_IN_UNION);
}


TEST_F(UnionMemberTest, StructInIftypeSupertypeTypeArgumentReportedOnce)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: Array[(S val | None)] val then None end\n"
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Array[(S val | None)] val => 1\n"
    MAIN;

  TEST_ERRORS_2(src, STRUCT_VAL_IN_UNION, STRUCT_VAL_IN_UNION);
}


TEST_F(UnionMemberTest, LambdaInMethodGuardedToStructIsValid)
{
  // The lambda's class gets the guard's narrowed bound for A, such as
  // (Any val & S val).
  const char* src =
    "struct S\n"
    "class C[A: Any val]\n"
    "  fun f(x: A): U8 => 0\n"
    "  fun f(x: A): U8 iftype A <: S val =>\n"
    "    let l = {(): A => x}\n"
    "    1\n"
    "  fun h(x: A): U8 => 0\n"
    "  fun h(x: A): U8 iftype A <: S val =>\n"
    "    iftype A <: S val then\n"
    "      let l = {(): S val => x}\n"
    "    end\n"
    "    1\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, LambdaTypeInLambdaInMethodGuardedToStructIsValid)
{
  // The lambda type's interface gets a copy of the guard's narrowed bound.
  const char* src =
    "struct S\n"
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: S val =>\n"
    "    let l = {(g: {(A)}) => None}\n"
    "    1\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, NarrowedTypeParamInLiteralUnionIsValid)
{
  // The literal's class keeps A, and A can't be a struct.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any val](x: A) =>\n"
    "    iftype A <: S val then\n"
    "      let l = {(y: (A | None)) => None}\n"
    "    end\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, NarrowedTypeParamThroughArrowInLiteralUnionIsValid)
{
  const char* src =
    "struct S\n"
    "type SR is S ref\n"
    "primitive P\n"
    "  fun f[A: Any ref, B: Con #read](x: A) =>\n"
    "    iftype A <: S ref then\n"
    "      let l = {(y: (B->A | None)) => None}\n"
    "    end\n"
    "  fun g[A: Any ref](x: A) =>\n"
    "    iftype A <: SR then\n"
    "      let l = {(y: (box->A | None)) => None}\n"
    "    end\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, StructBesideNarrowedTypeParamInLiteralUnion)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any val](x: A) =>\n"
    "    iftype A <: U8 then\n"
    "      let l = {(y: (A | S)) => None}\n"
    "    end\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, StructInConstraintCopiedByLiteralsReportedOnce)
{
  // The lambda's class and the lambda type's interface copy the constraint.
  const char* src =
    "struct S\n"
    "class C[A: (S | None)]\n"
    "  fun f(x: A) =>\n"
    "    let l = {(g: {(A)}) => x}\n"
    MAIN;

  TEST_ERRORS_1(src, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, StructInObjectLiteralMemberIsReported)
{
  // The literal's members are written in the program.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      fun g(x: (S | None)) => None\n"
    "      fun h[B: (S | None)]() => None\n"
    "    end\n"
    MAIN;

  TEST_ERRORS_2(src, STRUCT_IN_UNION, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, IftypeNarrowingToStructOrBareIsValid)
{
  // A narrowed bound such as (Any val & S val) is not a value's type.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any val](x: A): U8 =>\n"
    "    iftype A <: S val then\n"
    "      let y: S val = x\n"
    "      let lambda = {(): S val => x}\n"
    "      let z: S val = lambda()\n"
    "      U8(1)\n"
    "    else\n"
    "      U8(0)\n"
    "    end\n"
    "  fun g[A: Any val](x: A) =>\n"
    "    iftype A <: @{(U32): U32} then\n"
    "      let y: @{(U32): U32} = x\n"
    "    end\n"
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: S val => 1\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, MethodGuardOrWithStructIsValid)
{
  // The guard narrows A's bound to (Any val & (S val | U8)), which is not a
  // value's type.
  const char* src =
    "struct S\n"
    "class C[A: Any val]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: S val or A <: U8 => 1\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, TypeParameterConstrainedToStructInUnionIsValid)
{
  // A is a type parameter, not a struct, even though its constraint is a
  // struct.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: S val](x: (A | None)) => None\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, StructOnRightOfArrowAsTypeArgument)
{
  // A type parameter can be a member of a union, such as (A | U64) here, so
  // its type argument can't be a struct.
  const char* src =
    "struct S\n"
    "class Cell[A]\n"
    "  var v: (A | U64)\n"
    "  new create(a: A) => v = consume a\n"
    "class Holder\n"
    "  fun make(s: this->S) =>\n"
    "    Cell[this->S](s)\n"
    MAIN;

  TEST_ERRORS_1(src, "a struct cannot be used as a type argument");
}


TEST_F(UnionMemberTest, StructOnRightOfArrowAsInferredTypeArgument)
{
  const char* src =
    "struct S\n"
    "class Cell[A]\n"
    "  var v: (A | U64)\n"
    "  new create(a: A) => v = consume a\n"
    "class Holder\n"
    "  fun make(s: this->S) =>\n"
    "    Cell(s)\n"
    MAIN;

  TEST_ERRORS_1(src, "a struct cannot be used as a type argument");
}


TEST_F(UnionMemberTest, TupleWithStructInUnionIsValid)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(x: ((S, U8) | None)) => None\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, UsedIfValue)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S) =>\n"
    "    let x = if c then s else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedMatchValue)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(n: U8, s: S) =>\n"
    "    let x = match n | 0 => s else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedWhileValue)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S) =>\n"
    "    let x = while c do s else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedRepeatValue)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S) =>\n"
    "    let x = repeat if c then break end; s until c else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedTryValue)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S) =>\n"
    "    let x = try (if c then error end; s) else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedIfdefValue)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S) =>\n"
    "    let x = ifdef linux then s else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedIfValueWithImplicitElse)
{
  // The missing else branch gives None.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S) =>\n"
    "    let x = if c then s end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedIftypeValue)
{
  const char* src =
    "primitive P\n"
    "  fun g[A: Any val](a: A): Any =>\n"
    "    let x = iftype A <: U32 then\n"
    "      @{(x: U32): U32 => x}\n"
    "    else\n"
    "      a\n"
    "    end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_BARE_IN_UNION);
}


TEST_F(UnionMemberTest, UsedValueOfStructAndBareType)
{
  // A struct and a bare lambda don't combine. The value is reported for its
  // struct member.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S): Any =>\n"
    "    let x = if c then @{(x: U32): U32 => x} else s end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedControlFlowValueInExpression)
{
  // `is` uses the value without a local.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S): Bool =>\n"
    "    s is (if c then s else None end)\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, NestedControlFlowValueReportedOnce)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool, s: S): Any =>\n"
    "    let x = if c then (if d then s else None end) else None end\n"
    "    None\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, ControlFlowValueWithLiteralBranch)
{
  // The literal branch's type joins the others when the literal is coerced.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S): U8 =>\n"
    "    let x: U8 = if c then s else 1 end\n"
    "    x\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, ControlFlowValueWithLiteralBranchAndUnion)
{
  // The non-literal branches already form a union.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, d: Bool, s: S) =>\n"
    "    let x = if c then s elseif d then None else 1 end\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, UsedValueOfBareTypeAndIntersection)
{
  // The intersection is a member that isn't bare.
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "primitive P\n"
    "  fun f(c: Bool, i: (T1 & T2)) =>\n"
    "    let x = if c then @{(x: U32): U32 => x} else i end\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_BARE_IN_UNION);
}


TEST_F(UnionMemberTest, DiscardedControlFlowValueIsValid)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, s: S, n: U8) =>\n"
    "    if c then s else None end\n"
    "    match n | 0 => s else None end\n"
    "    None\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithDeclaredType)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let g: @{(U32): U32} =\n"
    "      if c then @{(x: U32): U32 => x} else @{(y: U32): U32 => y} end\n"
    "    g(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesCalledDirectly)
{
  // The call is to the method of the value's bare lambda type.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    (if c then @{(x: U32): U32 => x} else @{(y: U32): U32 => y} end)(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesCombineIntoBareLambdaType)
{
  // The local has no declared type, so its type is the value's type.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let g = if c then @{(x: U32): U32 => x} else @{(y: U32): U32 => y} "
    "end\n"
    "    let h: @{(U32): U32} = g\n"
    "    h(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesOfEachControlFlowExpression)
{
  // The local has no declared type, so its type is the value's type.
  const char* exprs[] = {
    "if c then " L1 " else " L2 " end",
    "ifdef linux then " L1 " else " L2 " end",
    "match c | true => " L1 " else " L2 " end",
    "match c | true => " L1 " | false => " L2 " end",
    "while c do " L1 " else " L2 " end",
    "repeat if d then break end; " L1 " until c else " L2 " end",
    "for i in [as U8: 1].values() do " L1 " else " L2 " end",
    "try if c then error end; " L1 " else " L2 " end",
    "try if c then error end; " L1 " else " L2 " then None end",
    "while c do if d then break " L3 " end; " L1 " else " L2 " end",
    "iftype A <: U8 then " L1 " else " L2 " end",
    "if c then " L1 " elseif d then " L2 " else " L3 " end",
    "if c then (match d | true => " L1 " else " L2 " end) else " L3 " end",
    "recover if c then " L1 " else " L2 " end end",
    NULL
  };

  for(size_t i = 0; exprs[i] != NULL; i++)
  {
    SCOPED_TRACE(exprs[i]);
    char src[1024];
    snprintf(src, sizeof(src),
      "primitive P\n"
      "  fun f[A: Any val](c: Bool, d: Bool): U32 =>\n"
      "    let g = %s\n"
      "    g(5)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[U8](true, false)\n",
      exprs[i]);

    DO(test_compile(src, "ir"));
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesHeldInLocals)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let a = " L1 "\n"
    "    let b = " L2 "\n"
    "    let g = if c then a else b end\n"
    "    g(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithBareLambdaTypeBranch)
{
  // A bare lambda type is a supertype of the bare lambdas with its signature.
  // The branch with that type is tried in each position.
  const char* exprs[] = {
    "if c then t elseif d then " L1 " else " L2 " end",
    "if c then " L1 " elseif d then t else " L2 " end",
    "if c then " L1 " elseif d then " L2 " else t end",
    "if c then t else u end",
    "if c then " L1 " elseif d then u else t end",
    NULL
  };

  for(size_t i = 0; exprs[i] != NULL; i++)
  {
    SCOPED_TRACE(exprs[i]);
    char src[1024];
    snprintf(src, sizeof(src),
      "type T is @{(U32): U32}\n"
      "primitive P\n"
      "  fun f(c: Bool, d: Bool, t: @{(U32): U32}, u: T): U32 =>\n"
      "    let g = %s\n"
      "    g(5)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let t = " L1 "\n"
      "    P.f(true, false, t, t)\n",
      exprs[i]);

    DO(test_compile(src, "ir"));
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithEquivalentSignatures)
{
  // U is U32, so the signatures are the same.
  const char* src =
    "type U is U32\n"
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let g = if c then @{(x: U): U32 => x} else @{(y: U32): U => y} end\n"
    "    g(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithEquivalentIntersection)
{
  // T2 provides T1, so T2 val and (T1 val & T2 val) are equivalent. A value of
  // each of them is a pointer to an object. The value has the type of the first
  // branch, so both orders count.
  const char* exprs[] =
  {
    "if c then @{(x: T2 val): (T1 val & T2 val) => x} else "
      "@{(x: T2 val): T2 val => x} end",
    "if c then @{(x: T2 val): T2 val => x} else "
      "@{(x: T2 val): (T1 val & T2 val) => x} end",
    "if c then @{(x: (T1 val & T2 val)): U32 => 0} else "
      "@{(x: T2 val): U32 => 0} end",
    "if c then @{(x: T2 val): U32 => 0} else "
      "@{(x: (T1 val & T2 val)): U32 => 0} end",
    "if c then @{(x: (U32, (T1 val & T2 val))): U32 => 0} else "
      "@{(x: (U32, T2 val)): U32 => 0} end",
    "if c then @{(x: Array[T2 val]): U32 => 0} else "
      "@{(x: Array[(T1 val & T2 val)]): U32 => 0} end",

    // The branches are variables.
    "if c then p else q end",

    // The value is an argument of a call without type arguments.
    "take(t2, if c then p else q end)"
  };

  for(const char* expr : exprs)
  {
    SCOPED_TRACE(expr);
    std::string src = std::string(
      "trait T1\n"
      "trait T2 is T1\n"
      "primitive K is T2\n"
      "primitive P\n"
      "  fun take[A: Any val](x: A, y: @{(A): U32}): U32 => 0\n"
      "  fun f(c: Bool, t2: T2 val, p: @{(T2 val): U32},\n"
      "    q: @{((T1 val & T2 val)): U32})\n"
      "  =>\n"
      "    let g = ") + expr + "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(true, K, @{(x: T2 val): U32 => 0},\n"
      "      @{(x: (T1 val & T2 val)): U32 => 0})\n";

    DO(test_compile(src.c_str(), "ir"));
    TearDown();
    SetUp();
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithStaticallyEquivalentTypes)
{
  // A parameter of each of the two types, in both orders.
  struct { const char* a; const char* b; } const types[] =
  {
    // An interface and a union of two interfaces with the same method.
    {"I1 val", "(I1 val | I2 val)"},
    {"I1 val", "I2 val"},
    // No method of IG has its type parameter in its signature.
    {"IG[U32] val", "IG[(U32 | None)] val"}
  };

  for(const auto& t : types)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string a = order ? t.b : t.a;
      std::string b = order ? t.a : t.b;
      SCOPED_TRACE(a + " and " + b);
      std::string src =
        "interface I1\n"
        "  fun n(): U32\n"
        "interface I2\n"
        "  fun n(): U32\n"
        "interface IG[A]\n"
        "  fun n(): U32\n"
        "primitive P\n"
        "  fun f(c: Bool) =>\n"
        "    let g = if c then @{(x: " + a + "): U32 => 0} else "
        "@{(x: " + b + "): U32 => 0} end\n"
        MAIN_CALLS_F;

      DO(test_compile(src.c_str(), "ir"));
      TearDown();
      SetUp();
    }
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithTypeParameterThatIsAMachineWord)
{
  // A is a U32 in each of these places, so both types are machine words.
  for(const char* branches : {
    "if c then @{(x: A): U32 => 1} else @{(x: U32): U32 => 2} end",
    "if c then @{(x: U32): U32 => 1} else @{(x: A): U32 => 2} end"})
  {
    for(const char* method : {
      "  fun f[A: U32](c: Bool): U32 => let g = $; g(1)\n",
      "  fun f[A: Any val](c: Bool): U32 =>\n"
      "    iftype A <: U32 then let g = $; g(1) else 0 end\n"})
    {
      std::string src = std::string("primitive P\n") + method +
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f[U32](true)\n";
      src.replace(src.find('$'), 1, branches);
      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "ir"));
      TearDown();
      SetUp();
    }
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesTakeTheTypeOfTheFirstBranch)
{
  // I1 and I2 have the same method, so the signatures are equivalent.
  struct { const char* first; const char* second; } const orders[] =
    {{"I1", "I2"}, {"I2", "I1"}};

  for(const auto& o : orders)
  {
    std::string first = o.first;
    std::string src = "interface val I1\n"
      "  fun n(): U32\n"
      "interface val I2\n"
      "  fun n(): U32\n"
      "primitive P\n"
      "  fun f(c: Bool) =>\n"
      "    let g = if c then @{(x: " + first + "): U32 => 0} else @{(x: " +
      o.second + "): U32 => 0} end\n"
      "    let n: U8 = g\n"
      MAIN;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
    DO(check_frame_contains(0, ("@{(" + first + " val): U32 val}").c_str()));
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithIllegalParameterType)
{
  // The branches have one signature, and the verify pass reports its type: once
  // for each branch and once for the combined type.
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then @{(x: C iso^): U32 => 0} else "
    "@{(x: C iso^): U32 => 0} end\n"
    MAIN_CALLS_F;

  const char* error = "illegal type for parameter";
  const char* errs[] = {error, error, error, NULL};
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithTypeParametersInSignature)
{
  // The combined type takes the type parameters of the class and the method
  // that the signature names, also when the control-flow expression is inside
  // a lambda.
  const char* src =
    "class C[B: Any val]\n"
    "  fun f[A: Any val](c: Bool, a: Array[A] val, b: B): USize =>\n"
    "    let g = if c then\n"
    "      @{(a: Array[A] val, b: B): USize => 0}\n"
    "    else\n"
    "      @{(a: Array[A] val, b: B): USize => 1}\n"
    "    end\n"
    "    let h = {(x: Array[A] val): USize =>\n"
    "      (if c then\n"
    "        @{(a: Array[A] val): USize => 0}\n"
    "      else\n"
    "        @{(a: Array[A] val): USize => 1}\n"
    "      end)(x) }\n"
    "    g(a, b)\n"
    "    h(a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[U8].f[U16](true, [1], 1)\n"
    "    C[String].f[Bool](false, [true], \"\")\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithNarrowedTypeParameterInSignature)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](c: Bool, a: A): USize =>\n"
    "    iftype A <: U32 then\n"
    "      let g = if c then @{(a: A): USize => 1} else "
    "@{(a: A): USize => 0} end\n"
    "      g(a)\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](true, 1)\n"
    "    P.f[String](true, \"\")\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesInTraitDefaultMethod)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun f(c: Bool, a: A): A =>\n"
    "    let g = if c then @{(x: A): A => x} else @{(y: A): A => y} end\n"
    "    g(a)\n"
    "class C is T[U32]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f(true, 1)\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesInDefaultArgument)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](c: Bool, a: A,\n"
    "    g: @{(A): A} = ifdef linux then @{(x: A): A => x} else "
    "@{(y: A): A => y} end): A\n"
    "  =>\n"
    "    g(a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](true, 1)\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithBareLambdaTypeInSignature)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](c: Bool, a: A): A =>\n"
    "    let g = if c then\n"
    "      @{(h: @{(A): A}, x: A): A => h(x)}\n"
    "    else\n"
    "      @{(h: @{(A): A}, y: A): A => y}\n"
    "    end\n"
    "    g(@{(z: A): A => z}, a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](true, 1)\n"
    "    P.f[Bool](true, true)\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesFromPartialApplication)
{
  const char* src =
    "primitive P\n"
    "  fun @g(x: U32): U32 => x\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let h = if c then this~g() else " L1 " end\n"
    "    h(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesCapturedByLambda)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let a = " L1 "\n"
    "    let b = " L2 "\n"
    "    {(): U32 =>\n"
    "      let g = if c then a else b end\n"
    "      g(5) }()\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesValueInExpressions)
{
  // The combined value as a tuple element, and as an operand of `is` and
  // `digestof`.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let a = " L1 "\n"
    "    let t = (if c then a else " L2 " end, c)\n"
    "    let same = a is (if c then a else " L2 " end)\n"
    "    let v = if c then a else " L2 " end\n"
    "    let d = digestof v\n"
    "    t._1(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithNamedMethod)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let g = if c then @{foo(x: U32): U32 => x} else "
    "@{foo(y: U32): U32 => y} end\n"
    "    g.foo(5)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


// A used control-flow value whose branches have different bare lambda types.
#define BARE_LAMBDAS_DIFFER_TEST(name, expr) \
  TEST_F(UnionMemberTest, BareLambdaBranchesWith##name) \
  { \
    const char* src = \
      "trait T1\n" \
      "type BX is (T1 val | T1 box)\n" \
      "type RX is (T1 ref | T1 box)\n" \
      "type HX[A] is (A | T1 box | None)\n" \
      "primitive P\n" \
      "  fun f(c: Bool, d: Bool, t: @{(U32): U32}, u: @{(Bool): U32}) =>\n" \
      "    let g = " expr "\n" \
      MAIN; \
    \
    TEST_ERRORS_1(src, BARE_LAMBDAS_DIFFER); \
  }

BARE_LAMBDAS_DIFFER_TEST(DifferentParameterType,
  "if c then " L1 " else @{(x: Bool): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(DifferentResultType,
  "if c then " L1 " else @{(x: U32): None => None} end")

BARE_LAMBDAS_DIFFER_TEST(DifferentParameterCount,
  "if c then " L1 " else @{(x: U32, y: U32): U32 => x} end")

// The same signature under another method name.
BARE_LAMBDAS_DIFFER_TEST(DifferentMethodName,
  "if c then " L1 " else @{foo(x: U32): U32 => x} end")

// The first two branches have one signature, and the third differs.
BARE_LAMBDAS_DIFFER_TEST(OneDifferentSignatureOfThree,
  "match (c, d) | (true, true) => " L1 " | (true, false) => " L2
  " else @{(x: Bool): U32 => 0} end")

// The inner value's branches combine, and the outer branch differs.
BARE_LAMBDAS_DIFFER_TEST(DifferentSignatureAfterNestedCombine,
  "if c then (if d then " L1 " else " L2 " end) else "
  "@{(x: Bool): U32 => 0} end")

// Both branches have bare lambda types, and neither is a bare lambda.
BARE_LAMBDAS_DIFFER_TEST(DifferentBareLambdaTypes,
  "if c then t else u end")

// A branch with a bare lambda type of another signature, in each position.
BARE_LAMBDAS_DIFFER_TEST(BareLambdaTypeOfAnotherSignatureLast,
  "if c then " L1 " else u end")

BARE_LAMBDAS_DIFFER_TEST(BareLambdaTypeOfAnotherSignatureFirst,
  "if c then u else " L1 " end")

// Each of these signatures is a subtype of the other branch's as an ordinary
// method. A bare lambda is called through a C function pointer, so the
// signatures have to be the same.
BARE_LAMBDAS_DIFFER_TEST(WiderParameterType,
  "if c then " L1 " else @{(x: (U32 | None)): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(WiderParameterTypeFirst,
  "if c then @{(x: (U32 | None)): U32 => 0} else " L1 " end")

BARE_LAMBDAS_DIFFER_TEST(NarrowerResultType,
  "if c then @{(x: U32): (U32 | None) => x} else " L1 " end")

BARE_LAMBDAS_DIFFER_TEST(NarrowerResultTypeFirst,
  "if c then " L1 " else @{(x: U32): (U32 | None) => x} end")

// The types of the next pairs fit each other, but they don't admit the same
// capabilities, so they aren't statically equivalent.
BARE_LAMBDAS_DIFFER_TEST(ExtraCapabilityInAUnion,
  "if c then @{(x: BX): U32 => 0} else @{(x: T1 box): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(UnionsWithDifferentCapabilities,
  "if c then @{(x: BX): U32 => 0} else @{(x: RX): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(ExtraCapabilityInAGenericAlias,
  "if c then @{(x: HX[T1 val]): U32 => 0} else "
  "@{(x: (T1 box | None)): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(ExtraCapabilityInATupleElement,
  "if c then @{(x: (BX, U8)): U32 => 0} else "
  "@{(x: (T1 box, U8)): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(ExtraCapabilityInTheResult,
  "if c then @{(x: T1 val): BX => x} else @{(x: T1 val): T1 box => x} end")

// A union of tuples is a pointer to an object, and a tuple is stored in place.
BARE_LAMBDAS_DIFFER_TEST(UnionOfTuplesAndTupleWithAUnion,
  "if c then @{(x: ((U32, T1 val) | (U32, Env val))): U32 => 0} else "
  "@{(x: (U32, (T1 val | Env val))): U32 => 0} end")

BARE_LAMBDAS_DIFFER_TEST(DifferentParameterCapability,
  "if c then @{(x: P ref): U32 => 0} else @{(x: P box): U32 => 0} end")


TEST_F(UnionMemberTest, BareLambdaBranchesWithDifferentSignaturesOfEachForm)
{
  const char* exprs[] = {
    "ifdef linux then " L1 " else " LB " end",
    "match c | true => " L1 " else " LB " end",
    "while c do " L1 " else " LB " end",
    "while c do if d then break " LB " end; " L1 " else " L2 " end",
    "repeat if d then break end; " L1 " until c else " LB " end",
    "for i in [as U8: 1].values() do " L1 " else " LB " end",
    "try if c then error end; " L1 " else " LB " end",
    "try if c then error end; " L1 " else " LB " then None end",
    "if c then " L1 " elseif d then " L2 " else " LB " end",
    "match c | true => " L1 " | false => " LB " end",
    "recover if c then " L1 " else " LB " end end",
    NULL
  };

  for(size_t i = 0; exprs[i] != NULL; i++)
  {
    SCOPED_TRACE(exprs[i]);
    // The expected error count is the total for the fixture, so each
    // iteration starts a new one.
    TearDown();
    SetUp();
    char src[1024];
    snprintf(src, sizeof(src),
      "primitive P\n"
      "  fun f(c: Bool, d: Bool) =>\n"
      "    let g = %s\n"
      MAIN,
      exprs[i]);

    const char* errs[] = {BARE_LAMBDAS_DIFFER, NULL};
    DO(test_expected_errors(src, "ir", errs));
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesThatFitDeclaredType)
{
  const char* src =
    "primitive P\n"
    "  fun f[T: Any val](k: T): U32 =>\n"
    "    let g: " FIT_TYPE " = " FIT_VALUE "\n"
    "    g(k)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](1)\n"
    "    P.f[U8](1)\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesThatFitEachOtherButNotTheSameType)
{
  // A T1 box and a (T1 val | T1 box) are subtypes of each other, but they don't
  // admit the same capabilities. So only one branch fits the declared type.
  for(const char* type : {"T1 box", "(T1 val | T1 box)"})
  {
    for(const char* value : {
      "if c then p else q end",
      "match c | true => p else q end",
      "while c do p else q end",
      "while c do if c then break q end; p else p end",
      "repeat if c then break q end; p until true end",
      "try if c then error end; p else q end"})
    {
      std::string src = std::string(
        "trait val T1\n"
        "primitive P\n"
        "  fun f(c: Bool, p: @{(T1 box): U32},\n"
        "    q: @{((T1 val | T1 box)): U32})\n"
        "  =>\n"
        "    let g: @{(") + type + "): U32} =\n"
        "      " + value + "\n"
        MAIN;
      std::string expected = std::string("the branches don't all fit @{(") +
        type + "): U32} val, the type that the expression's value goes to";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), BARE_LAMBDAS_DIFFER);
      EXPECT_TRUE(has_info(expected.c_str()));
    }
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesThatDontFitDeclaredType)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g: @{(U32): U32} = if c then " L1 " else " LB " end\n"
    MAIN;

  TEST_ERROR_WITH_INFOS(src, BARE_LAMBDAS_DIFFER,
    EXPECTED_TYPE_INFO("@{(U32): U32} val"), NULL);
}


TEST_F(UnionMemberTest, BareLambdaBranchThatWouldNeedConversion)
{
  // The declared result type is a pointer. The first branch returns a machine
  // word.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g: @{(U32): (U32 | None)} =\n"
    "      if c then " L1 " else @{(x: U32): (U32 | None) => x} end\n"
    MAIN;

  TEST_ERROR_WITH_INFOS(src, BARE_LAMBDAS_DIFFER,
    EXPECTED_TYPE_INFO("@{(U32): (U32 | None)} val"), NULL);
}


TEST_F(UnionMemberTest, BareLambdaTypeBranchesThatWouldNeedConversion)
{
  // Neither branch's type is a subtype of the other, so no branch's type stands
  // for both.
  const char* exprs[] = {
    "if c then t else u end",
    "if c then u else t end",
    "if c then " L1 " else u end",
    NULL
  };

  for(size_t i = 0; exprs[i] != NULL; i++)
  {
    SCOPED_TRACE(exprs[i]);
    TearDown();
    SetUp();
    std::string src = std::string(
      "primitive P\n"
      "  fun f(c: Bool, t: @{(U32): U32}, u: @{(U32): (U32 | None)}) =>\n"
      "    let g = ") + exprs[i] + "\n"
      MAIN;

    TEST_ERRORS_1(src.c_str(), BARE_LAMBDAS_DIFFER);
  }
}


// Each of these FIT_VALUEs doesn't go to the FIT_TYPE that the enclosing
// expression's value goes to. So it has no expected type, although each branch
// fits FIT_TYPE.
#define NO_EXPECTED_TYPE_TEST(name, expr) \
  TEST_F(UnionMemberTest, BareLambdaBranchesDontTakeTheTypeAround##name) \
  { \
    const char* src = \
      "primitive P\n" \
      "  fun f[T: Any val](c: Bool, p: " FIT_TYPE ", k: T) =>\n" \
      "    let g: " FIT_TYPE " = " expr "\n" \
      MAIN; \
    TEST_ERRORS_1(src, BARE_LAMBDAS_DIFFER); \
  }

NO_EXPECTED_TYPE_TEST(ACall, FIT_VALUE "(k)")

NO_EXPECTED_TYPE_TEST(ACallOnAnEnclosingExpression,
  "(if c then " FIT_VALUE " else p end)(k)")

TEST_F(UnionMemberTest,
  BareLambdaBranchesDontTakeTheTypeAroundACallOnALoopItBreaksFrom)
{
  // The loop's type is the one of p, so the call has an error of its own.
  const char* src =
    "primitive P\n"
    "  fun f[T: Any val](c: Bool, p: " FIT_TYPE ", k: T) =>\n"
    "    let g: " FIT_TYPE " =\n"
    "      (while c do break " FIT_VALUE "\n"
    "        else p end)(k)\n"
    MAIN;

  TEST_ERRORS_2(src, BARE_LAMBDAS_DIFFER,
    "right side must be a subtype of left side");
}

NO_EXPECTED_TYPE_TEST(AMatchItIsTheOperandOf,
  "match " FIT_VALUE " | let q: " FIT_TYPE " => q else p end")

NO_EXPECTED_TYPE_TEST(AMatchItIsAPatternOf,
  "match k | " FIT_VALUE " => p else p end")

NO_EXPECTED_TYPE_TEST(AnIfItIsTheConditionOf,
  "if " FIT_VALUE " then p else p end")

NO_EXPECTED_TYPE_TEST(AWhileItIsTheConditionOf,
  "while " FIT_VALUE " do p else p end")

NO_EXPECTED_TYPE_TEST(ARepeatItIsTheConditionOf,
  "repeat p until " FIT_VALUE " end")

NO_EXPECTED_TYPE_TEST(AMatchItIsAGuardOf,
  "match k | let q: T if " FIT_VALUE " => p else p end")


TEST_F(UnionMemberTest, BreakValueThatFailsToCombineIsOneError)
{
  // The loop doesn't report the break value's error type as a member of its
  // own type.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    let t = " L1 "\n"
    "    let g = while c do break (if d then " L1 " else " LB " end) "
    "else t end\n"
    MAIN;

  TEST_ERRORS_1(src, BARE_LAMBDAS_DIFFER);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithPrivateMethodThatDontFit)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g: @{(U32): U32} = if c then @{_m(x: U32): U32 => x} else "
    "@{_m(y: U32): U32 => y} end\n"
    MAIN;

  TEST_ERRORS_1(src, "bare lambdas with a private method");

  // No bare lambda type fits them, so the declared type isn't the reason.
  DO(check_no_frame_contains(0, "don't all fit"));
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithStructuralTypesInSignature)
{
  // A union, a tuple and a viewpoint type in the one signature of the
  // branches.
  const char* src =
    "class C[A: Any #read]\n"
    "  fun f(c: Bool, a: box->A): (U32 | None) =>\n"
    "    let g = if c then\n"
    "      @{(x: (U32 | None), y: (U32, (Bool | None)), z: box->A)\n"
    "        : (U32 | None) => x}\n"
    "    else\n"
    "      @{(x: (None | U32), y: (U32, (None | Bool)), z: box->A)\n"
    "        : (None | U32) => None}\n"
    "    end\n"
    "    g(None, (1, true), a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[U32].f(true, 1)\n"
    "    C[C[U32] ref].f(true, C[U32])\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest,
  BareLambdaBranchesWithEquivalentViewpoint)
{
  // T2 provides T1, so A->T2 ref and A->(T1 ref & T2 ref) are equivalent.
  const char* src =
    "trait T1\n"
    "trait T2 is T1\n"
    "class C[A: Con #read]\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then @{(x: A->T2 ref): U32 => 0} else "
    "@{(y: A->(T1 ref & T2 ref)): U32 => 0} end\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesDifferMessageListsTheTypes)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then " L1 " else " LB " end\n"
    MAIN;

  // No context expects a type, so the error has no info line.
  TEST_ERROR_WITH_INFOS(src,
    BARE_LAMBDAS_DIFFER ", (@{(U32): U32} val^ | @{(Bool): U32} val^), so",
    NULL);
}


// The context of each FIT_VALUE expects a FIT_TYPE.
TEST_F(UnionMemberTest, BareLambdaBranchesThatFitTheExpectedTypeOfEachContext)
{
  const char* bodies[] = {
    "var g: " FIT_TYPE " = _g; g = " FIT_VALUE,
    "_g = " FIT_VALUE,
    "take(where h = " FIT_VALUE ")",
    "let g: " FIT_TYPE " = (None; " FIT_VALUE ")",
    "let g: " FIT_TYPE " = iftype T <: U8 then _g else " FIT_VALUE " end",
    "[as " FIT_TYPE ": " FIT_VALUE "]",
    "result(c)",
    "early(c)",
    "default()",
    "let k = {(): " FIT_TYPE " => " FIT_VALUE "}",
    NULL
  };

  // Each program holds all of the helper methods. A body that only calls one
  // makes code generation reach it.
  for(size_t i = 0; bodies[i] != NULL; i++)
  {
    SCOPED_TRACE(bodies[i]);
    char src[2048];
    snprintf(src, sizeof(src),
      "class D[T: Any val]\n"
      "  var _g: " FIT_TYPE " = @{(x: T): U32 => 1}\n"
      "  fun ref take(h: " FIT_TYPE ") => None\n"
      "  fun ref result(c: Bool): " FIT_TYPE " => " FIT_VALUE "\n"
      "  fun ref early(c: Bool): " FIT_TYPE " =>\n"
      "    if c then return " FIT_VALUE " end\n"
      "    _g\n"
      "  fun ref default(h: " FIT_TYPE " =\n"
      "    " FIT_VALUE ") =>\n"
      "    None\n"
      "  fun ref f(c: Bool) =>\n"
      "    %s\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    D[U32].f(true)\n"
      "    D[U8].f(true)\n",
      bodies[i]);

    TEST_COMPILE(src);
  }
}


// The branches of an iftype only get the expected type if the iftype is
// directly the value with that type.
TEST_F(UnionMemberTest, BareLambdaBranchesOfAnIftypeInAnotherExpression)
{
  for(const char* value : {
    "(c, " FIT_VALUE ")",
    "recover " FIT_VALUE " end",
    "if c then " FIT_VALUE " else g end",
    "ifdef debug then " FIT_VALUE " else g end",
    "match c | true => " FIT_VALUE " else g end",
    "try if c then error end; " FIT_VALUE " else g end",
    "while c do " FIT_VALUE " else g end",
    "while c do break " FIT_VALUE " else g end"})
  {
    std::string type = (value[0] == '(') ? "(Bool, " FIT_TYPE ")" : FIT_TYPE;
    std::string src =
      "primitive P\n"
      "  fun f[T: Any val](c: Bool, g: " FIT_TYPE ") =>\n"
      "    let h: " + type + " = " + value + "\n"
      MAIN;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), BARE_LAMBDAS_DIFFER);
    DO(check_frame_contains(0, "assign the iftype to a let"));
  }
}


// `g` has the type of one bare lambda, and the branches have other ones. They
// don't get the type of `g`, even if their signatures are equivalent to it.
TEST_F(UnionMemberTest, BareLambdaBranchesAssignedToALocalWithABareLambda)
{
  TEST_ERRORS_1(
    "interface val W\n"
    "  fun a(w: U8)\n"
    "interface val H\n"
    "  fun a(h: U8)\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    var g = @{(x: W): U8 => 1}\n"
    "    g = if c then @{(x: W): U8 => 2} else @{(x: H): U8 => 3} end\n"
    MAIN,
    "right side must be a subtype of left side");
}


// Each branch of an iftype fits the type of the parameter.
TEST_F(UnionMemberTest, BareLambdaBranchesOfAnIftypeThatIsAnArgument)
{
  for(const char* body : {
    // The call has to infer A.
    "  fun g[A: Any val](a: A, h: @{(A): U32}) => None\n"
    "  fun f[T: Any val](t: T) => g(t, " FIT_VALUE ")\n",
    "  fun g[A: Any val](h: @{(A): U32}, n: U8) => None\n"
    "  fun f[T: Any val]() => let k = this~g[T](" FIT_VALUE ")\n",
    "  fun f[T: Any val](r: (K[T] | L[T])) => r.g(" FIT_VALUE ")\n"})
  {
    std::string src = std::string(
      "class K[T: Any val]\n"
      "  fun g(h: @{(T): U32}) => None\n"
      "class L[T: Any val]\n"
      "  fun g(h: @{((T | T)): U32}) => None\n"
      "primitive P\n") + body + MAIN;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// With U16 as the type argument, the then branch doesn't fit the parameter, and
// nothing runs it.
TEST_F(UnionMemberTest, BranchesOfAnIftypeThatIsADefaultArgument)
{
  for(const char* param : {
    "h: @{(T): U32} = " FIT_VALUE,
    "h: Pointer[T] tag = iftype T <: U32 then Pointer[U32] else Pointer[T] end"
    })
  {
    std::string src = std::string(
      "class C[T: Any val]\n"
      "  new create(") + param + ") => None\n"
      "primitive P\n"
      "  fun f[T: Any val](" + param + ") => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[U16]()\n"
      "    P.f[U32]()\n"
      "    C[U16]\n"
      "    C[U32]\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));
  }

  // ponyc can't decide which branch runs. That's the same error as for an
  // iftype in the body of the method.
  for(bool in_body : {false, true})
  {
    std::string value =
      "iftype T <: K[Grow2[U8]] val\n"
      "      then @{(x: K[Grow2[U8]] val): U8 => 0}\n"
      "      else @{(x: T): U8 => 1} end";
    std::string src = std::string(
      GROWING_INTERFACES
      "class val K[A]\n"
      "primitive P\n") + (in_body ?
      "  fun f[T: K[Grow1[U8]] val]() =>\n"
      "    let h: @{(T): U8} = " + value + "\n" :
      "  fun f[T: K[Grow1[U8]] val](h: @{(T): U8} = " + value + ") => None\n") +
      "actor Main\n"
      "  new create(env: Env) => P.f[K[Grow1[U8]] val]()\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide whether K[Grow1[U8 val] val] val is",
      NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));
  }

  // An argument that the call has is checked.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f[T: Any val](h: @{(T): U32} = " FIT_VALUE ") => None\n"
    "  fun g() => f[U16](@{(x: U32): U32 => x})\n"
    MAIN,
    "argument not assignable to parameter");
}


// In the inner then branch, both type parameters have a condition.
TEST_F(UnionMemberTest, BareLambdaBranchesOfAnIftypeInABranchOfAnother)
{
  const char* src =
    "primitive P\n"
    "  fun f[T: Any val, S: Any val]() =>\n"
    "    let g: @{(T, S): U32} =\n"
    "      iftype T <: U32 then\n"
    "        iftype S <: U8 then @{(x: U32, y: U8): U32 => x}\n"
    "        else @{(x: U32, y: S): U32 => x} end\n"
    "      else @{(x: T, y: S): U32 => 0} end\n"
    MAIN;

  TEST_COMPILE(src);
}


// ponyc can't decide whether a Grow1[U8] and a Grow2[U8] are equivalent.
TEST_F(UnionMemberTest, BareLambdaBranchesThatCantBeCompared)
{
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then @{(x: Grow1[U8]): U8 => 0}\n"
    "      else @{(x: Grow2[U8]): U8 => 1} end\n"
    MAIN,
    "can't determine whether the branches of this expression have the same "
    "bare lambda type");

  // Two of the branches can't be compared, and the third one is different.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: U8) =>\n"
    "    let g = match c\n"
    "      | 0 => @{(x: Grow1[U8]): U8 => 0}\n"
    "      | 1 => @{(x: Grow2[U8]): U8 => 1}\n"
    "      else @{(x: Grow2[U8], y: U8): U8 => 1} end\n"
    MAIN,
    BARE_LAMBDAS_DIFFER);

  // The first parameters can't be compared, and the second ones are different.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then @{(x: Grow1[U8], y: U8): U8 => 0}\n"
    "      else @{(x: Grow2[U8], y: U16): U8 => 1} end\n"
    MAIN,
    BARE_LAMBDAS_DIFFER);

  // No bare lambda type has a private method, so the types don't matter.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then @{_p(x: Grow1[U8]): U8 => 0}\n"
    "      else @{_p(x: Grow2[U8]): U8 => 1} end\n"
    MAIN,
    "are bare lambdas with a private method");

  // Two types of the tuples have the signature. So neither one counts, whatever
  // the third one is.
  TearDown();
  SetUp();
  TEST_COMPILE(
    GROWING_INTERFACES
    "interface val H\n"
    "  fun a(h: U8)\n"
    "interface val X\n"
    "  fun a(x: U8)\n"
    "primitive P\n"
    "  fun f(c: Bool, n: U8) =>\n"
    "    let t: ((U8, @{(H, Grow1[U8]): U8}) |\n"
    "      (None, @{(X, Grow1[U8]): U8}) |\n"
    "      (Bool, @{(H, Grow2[U8]): U8})) =\n"
    "      (n, if c then @{(x: H, y: Grow1[U8]): U8 => 0}\n"
    "        else @{(x: X, y: Grow1[U8]): U8 => 1} end)\n"
    MAIN);

  // There's only one type that the value can go to, so the error is about that.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g: @{(Grow2[U8]): U8} =\n"
    "      if c then @{(x: Grow1[U8]): U8 => 1}\n"
    "      else @{(x: (Grow1[U8] | Grow1[U8])): U8 => 1} end\n"
    MAIN,
    "right side must be a subtype of left side");

  // The iftype isn't said to have different signatures.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f[T: Any val](n: U8) =>\n"
    "    let t: (U8, @{(Grow1[U8]): U8}) =\n"
    "      (n, iftype T <: U8 then @{(x: Grow1[U8]): U8 => 0}\n"
    "        else @{(x: Grow2[U8]): U8 => 1} end)\n"
    MAIN,
    "can't determine whether the branches of this expression have the same "
    "bare lambda type");

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
    EXPECT_EQ((void*)NULL, strstr(e->msg, "is a different signature"));

  // In the then branch, a T is a K[Grow2[U8]]. So each branch fits the type of
  // g, and the comparison doesn't matter.
  TearDown();
  SetUp();
  TEST_COMPILE(
    GROWING_INTERFACES
    "class val K[A]\n"
    "primitive P\n"
    "  fun f[T: K[Grow1[U8]] val]() =>\n"
    "    let g: @{(T): U8} =\n"
    "      iftype T <: K[Grow2[U8]] val\n"
    "      then @{(x: K[Grow2[U8]] val): U8 => 0}\n"
    "      else @{(x: T): U8 => 1} end\n"
    MAIN);

  // The same for two variables with a bare lambda type.
  TearDown();
  SetUp();
  TEST_COMPILE(
    GROWING_INTERFACES
    "class val K[A]\n"
    "primitive P\n"
    "  fun f[T: K[Grow1[U8]] val](p: @{(K[Grow2[U8]] val): U8},\n"
    "    q: @{(T): U8})\n"
    "  =>\n"
    "    let g: @{(T): U8} = iftype T <: K[Grow2[U8]] val then p else q end\n"
    MAIN);

  // For an if, it does.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "class val K[A]\n"
    "primitive P\n"
    "  fun f[T: K[Grow1[U8]] val](c: Bool) =>\n"
    "    let g: @{(T): U8} =\n"
    "      if c then @{(x: K[Grow2[U8]] val): U8 => 0}\n"
    "      else @{(x: T): U8 => 1} end\n"
    MAIN,
    "can't determine whether the branches of this expression have the same "
    "bare lambda type");

  // The branches have one signature, and ponyc can't decide which type of the
  // tuples also has it.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: Bool, n: U8) =>\n"
    "    let t: ((U8, @{(Grow1[U8]): U8}) | (None, @{(Grow2[U8]): U8})) =\n"
    "      (n, if c then @{(x: Grow1[U8]): U8 => 0}\n"
    "        else @{(x: (Grow1[U8] | Grow1[U8])): U8 => 1} end)\n"
    MAIN,
    "can't determine which bare lambda type this expression has");

  // The branches are written with the same type, so the types of the tuples
  // don't matter.
  TearDown();
  SetUp();
  TEST_COMPILE(
    GROWING_INTERFACES
    "primitive P\n"
    "  fun f(c: Bool, n: U8) =>\n"
    "    let t: ((U8, @{(Grow1[U8]): U8}) | (None, @{(Grow2[U8]): U8})) =\n"
    "      (n, if c then @{(x: Grow1[U8]): U8 => 0}\n"
    "        else @{(x: Grow1[U8]): U8 => 1} end)\n"
    MAIN);
}


TEST_F(UnionMemberTest, BareLambdaBranchesAssignedToDontCare)
{
  // `_` expects no type, so branches with different signatures have no type
  // to take.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    _ = if c then " L1 " else " LB " end\n"
    MAIN;

  TEST_ERRORS_1(src, BARE_LAMBDAS_DIFFER);
}


TEST_F(UnionMemberTest, BareLambdaBranchesAssignedToDontCareInTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    (_, let b: Bool) = (if c then " L1 " else " LB " end, c)\n"
    MAIN;

  TEST_ERRORS_1(src, BARE_LAMBDAS_DIFFER);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithOneSignatureAssignedToDontCare)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    _ = if c then " L1 " else " L2 " end\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesDontFitPointer)
{
  // A bare lambda is no Pointer[None], whatever the capability is and also if
  // its method is private.
  static const struct { const char* type; const char* a; const char* b;
    const char* error; } cases[] =
  {
    {"Pointer[None]", L1, LB, BARE_LAMBDAS_DIFFER},
    {"Pointer[None] iso", L1, LB, BARE_LAMBDAS_DIFFER},
    {"Pointer[None] tag", L1, LB, BARE_LAMBDAS_DIFFER},
    {"Pointer[None]", "@{_m(x: U32): U32 => x}", "@{_m(y: U32): U32 => y}",
      "bare lambdas with a private method"},
    {"Pointer[None]", L1, L2, "right side must be a subtype of left side"}
  };

  for(const auto& c : cases)
  {
    std::string value = std::string("if c then ") + c.a + " else " + c.b +
      " end";

    for(const std::string& src : {
      "primitive P\n"
      "  fun f(c: Bool) =>\n"
      "    let p: " + std::string(c.type) + " = " + value + "\n" MAIN,
      "use @register[None](cb: " + std::string(c.type) + ")\n"
      "primitive P\n"
      "  fun f(c: Bool) =>\n"
      "    @register(" + value + ")\n" MAIN})
    {
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      bool ffi = src.compare(0, 3, "use") == 0;
      TEST_ERRORS_1(src.c_str(), (ffi && (c.b == std::string(L2))) ?
        "argument not assignable to parameter" : c.error);
    }
  }
}


TEST_F(UnionMemberTest, BareLambdaAndPointerBranches)
{
  // Many C libraries have a NULL for "no callback", so the error says that a
  // Pointer isn't one.
  for(const char* expr : {"if c then " L1 " else Pointer[None] end",
    "if c then Pointer[U8] else " L1 " end",
    "ifdef linux then " L1 " else Pointer[None] end",
    "if c then " L1 " else _p end"})
  {
    std::string src = std::string("class P\n"
      "  let _p: Pointer[None] = Pointer[None]\n"
      "  fun f(c: Bool) =>\n"
      "    let g = ") + expr + "\n" MAIN;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "ir",
      "can't be a member of a union type", "a Pointer isn't a C function "
      "pointer, and a bare lambda type has no null value"));
  }
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithNoParameters)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let g = if c then @{(): U32 => 1} else @{(): U32 => 2} end\n"
    "    let h: @{(): U32} = g\n"
    "    h()\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithOneSignatureAsFFIArgument)
{
  const char* src =
    "use @register[None](cb: @{(U32): U32})\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    @register(if c then " L1 " else " L2 " end)\n"
    MAIN_CALLS_F;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesThatDontFitAnFFIParameterType)
{
  const char* src =
    "use @register[None](cb: @{(U32): U32})\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    @register(if c then " L1 " else " LB " end)\n"
    MAIN;

  TEST_ERROR_WITH_INFOS(src, BARE_LAMBDAS_DIFFER,
    EXPECTED_TYPE_INFO("@{(U32): U32} val"), NULL);
}


TEST_F(UnionMemberTest, BareLambdaBranchesAsVariadicFFIArgument)
{
  // A variadic argument has no parameter, so it has no expected type.
  const char* src =
    "use @register[None](n: U32, ...)\n"
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    @register(1, if c then " L1 " else " LB " end)\n"
    MAIN;

  TEST_ERRORS_1(src, BARE_LAMBDAS_DIFFER);
}


TEST_F(UnionMemberTest, IftypeBareLambdaBranchesThatDontFitDeclaredType)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](a: A) =>\n"
    "    let g: @{(A): U32} = iftype A <: U32 then\n"
    "      @{(x: A): U32 => 8}\n"
    "    else\n"
    "      @{(x: Bool): U32 => 7}\n"
    "    end\n"
    MAIN;

  TEST_ERROR_WITH_INFOS(src, BARE_LAMBDAS_DIFFER, IFTYPE_INFO,
    EXPECTED_TYPE_INFO("@{(A): U32}[A val] val"), NULL);
}


TEST_F(UnionMemberTest, IftypeBareLambdaBranchesThatFitDeclaredResultType)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](): @{(A): U32} =>\n"
    "    iftype A <: U32 then\n"
    "      @{(x: U32): U32 => x}\n"
    "    else\n"
    "      @{(x: A): U32 => 7}\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32]()\n"
    "    P.f[Bool]()\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, IftypeBareLambdaBranchesThatFitDeclaredType)
{
  // The branches have different signatures. Each one fits the declared type
  // where it is written.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](a: A): U32 =>\n"
    "    let g: @{(A): U32} = iftype A <: U32 then\n"
    "      @{(x: U32): U32 => x}\n"
    "    else\n"
    "      @{(x: A): U32 => 7}\n"
    "    end\n"
    "    g(a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](1)\n"
    "    P.f[Bool](true)\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithEphemeralTypeParameter)
{
  // The combined type keeps the ^ and the ! of a type parameter in the
  // signature.
  const char* src =
    "class C[A: Any #send]\n"
    "  fun f(c: Bool, a: A): A^ =>\n"
    "    let g = if c then @{(x: A): A^ => consume x} else "
    "@{(y: A): A^ => consume y} end\n"
    "    let h: @{(A): A^} = g\n"
    "    h(consume a)\n"
    "  fun k(c: Bool, a: A!): A! =>\n"
    "    let g = if c then @{(x: A!): A! => x} else @{(y: A!): A! => y} end\n"
    "    let h: @{(A!): A!} = g\n"
    "    h(a)\n"
    "  fun m(c: Bool, a: Array[A!]): Array[A!] =>\n"
    "    let g = if c then @{(x: Array[A!]): Array[A!] => x} else "
    "@{(y: Array[A!]): Array[A!] => y} end\n"
    "    g(a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[U32] box = C[U32]\n"
    "    c.f(true, 1)\n"
    "    c.k(true, 1)\n"
    "    c.m(true, Array[U32])\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithPrivateMethod)
{
  // No bare lambda type has a private method, so the value has no type of its
  // own.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let g = if c then @{_m(x: U32): U32 => x} else "
    "@{_m(y: U32): U32 => y} end\n"
    MAIN;

  TEST_ERRORS_1(src, "bare lambdas with a private method");
}


TEST_F(UnionMemberTest, BareLambdaBranchesThatLeaveIftypeWithDifferentTypes)
{
  // The then branch's bare lambda takes the condition's type, and the else
  // branch's takes an A, so the signatures differ.
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](c: Bool) =>\n"
    "    let g = iftype A <: U32 then\n"
    "      @{(a: U32): USize => 0}\n"
    "    else\n"
    "      @{(a: A): USize => 1}\n"
    "    end\n"
    MAIN;

  TEST_ERROR_WITH_INFOS(src, BARE_LAMBDAS_DIFFER, IFTYPE_INFO, NULL);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithAnotherKindOfType)
{
  // The bare lambdas don't combine first: the union names each branch.
  const char* src =
    "primitive P\n"
    "  fun f(n: U8) =>\n"
    "    let g = match n | 0 => " L1 " | 1 => " L2 " else None end\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_BARE_IN_UNION);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithLiteralBranch)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    let g: U32 = if c then " L1 " elseif d then " L2 " else 1 end\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_BARE_IN_UNION);
}


TEST_F(UnionMemberTest, BareLambdaBranchesWithLiteralBranchOfNoType)
{
  // Nothing gives the literal a type. The bare lambdas are reported, as they
  // are when the literal has a type.
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool, d: Bool) =>\n"
    "    let g = if c then " L1 " elseif d then " L2 " else 1 end\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_BARE_IN_UNION);
}


TEST_F(UnionMemberTest, DiscardedBareLambdaBranchesWithDifferentSignatures)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    if c then " L1 " else @{(x: Bool): U32 => 0} end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)\n";

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, ControlFlowValueOfOneStructTypeWithTwoCapabilities)
{
  // Neither capability is a subtype of the other, so the branches form a
  // union, even though each branch fits the declared type.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, r: S ref, v: S val): S box =>\n"
    "    if c then r else v end\n"
    MAIN;

  TEST_ERRORS_1(src, VALUE_STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, ControlFlowValueOfOneStructTypeIsValid)
{
  // S ref and S box combine into S box, so the branches form no union.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(c: Bool, r: S ref, b: S box): S box =>\n"
    "    if c then r else b end\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, IftypeValueThatFitsDeclaredTypeIsValid)
{
  // The narrowed A leaves the then branch as the condition's supertype, S box,
  // so both branches have the same type and form no union.
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any box](x: A, s: S box): S box =>\n"
    "    iftype A <: S box then x else s end\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, ArrayLiteralElements)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(s: S) =>\n"
    "    let a = [s; None]\n"
    MAIN;

  TEST_ERRORS_1(src,
    "the elements of this array literal would have the type (S ref | None "
    "val^), and a struct can't be a member of a union type");
}


TEST_F(UnionMemberTest, DestructuringFormsUnion)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(t: ((S, U8) | (None, U16))) =>\n"
    "    (let a, let b) = t\n"
    MAIN;

  TEST_ERRORS_1(src,
    "this local's type would be (S ref | None val), and a struct can't be a "
    "member of a union type");
}


TEST_F(UnionMemberTest, ArrayLiteralWithBareElement)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let a = [@{(x: U32): U32 => x}; None]\n"
    MAIN;

  TEST_ERRORS_1(src,
    "the elements of this array literal would have the type (@{(U32): U32} "
    "val^ | None val^), and a bare type can't be a member of a union type");
}


TEST_F(UnionMemberTest, DestructuringFormsUnionWithBareType)
{
  const char* src =
    "primitive P\n"
    "  fun f(t: ((@{(U32): U32}, U8) | (None, U16))) =>\n"
    "    (let a, let b) = t\n"
    MAIN;

  TEST_ERRORS_1(src,
    "this local's type would be (@{(U32): U32} val | None val), and a bare "
    "type can't be a member of a union type");
}


TEST_F(UnionMemberTest, DestructuringSameStructIsValid)
{
  const char* src =
    "struct S\n"
    "primitive P\n"
    "  fun f(t: ((S, U8) | (S, U16))) =>\n"
    "    (let a, let b) = t\n"
    MAIN;

  TEST_COMPILE(src);
}


TEST_F(UnionMemberTest, StructBesideClassInFieldUnion)
{
  // The GC couldn't tell the struct from the class when it traced such a
  // field, because a struct has no object header.
  const char* src =
    "struct S\n"
    "class Foo\n"
    "actor Main\n"
    "  var _element: (((S ref | Foo ref), U32) | None) = None\n"
    "  var _field: (S ref | Foo ref | String val | None) = None\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_2(src, STRUCT_IN_UNION, STRUCT_IN_UNION);
}


TEST_F(UnionMemberTest, OneTypeParameterIsOneMember)
{
  // The branches have the types `this->A` and `A`, or `A^` and `A`, or `A` and
  // what an iftype narrows it to. For these capabilities, each pair is one
  // type. A union has no field, and an array of it gives no type argument.
  const char* val =
    "class val Pt\n  let x: U32 = 7\n"
    "struct S[A: Any val]\n  let v: U8 = 0\n"
    "type E[A: Any val] is Array[A^]\n"
    "type W[A: Any #read] is Array[A->Pt ref]\n"
    "interface val K1[A: Any val]\n  fun apply(a: S[A]): U8\n"
    "interface val K2[A: Any val]\n  fun apply(b: S[A]): U8\n"
    "class C[A: Pt val]\n"
    "  let p: A\n"
    "  new create(a: A) => p = a\n"
    "  fun wrap[B: Any val](b: B): Array[B] => [b]\n"
    "  fun eph(a: A): Array[A^] => [a]\n"
    "  fun str[B: Any val](b: B): S[B] => S[B]\n"
    "  fun count[B: Any val](b: Array[B]): U8 => 0\n"
    "  fun f(b: Bool, a: A): Any val =>\n    ";
  const char* ref =
    "class Pt\n  var x: U32 = 7\n"
    "class C[A: Pt ref]\n"
    "  let ps: Array[A] = []\n"
    "  fun eph(a: A): A^ => a\n"
    "  fun ref f(b: Bool, a: A): Any val =>\n    ";
  const char* any =
    "interface G\n  fun g(): U8\n"
    "class Bx[A]\n  let v: U8 = 0\n"
    "struct S[A]\n  let v: U8 = 0\n"
    "class C[A]\n"
    "  fun count[D](b: Array[D]): U8 => 0\n"
    "  fun f[B](l: Bx[A], s: S[A], r: Array[A], m: Bx[B]): Any val =>\n    ";
  const struct { const char* prelude; const char* body; } cases[] =
  {
    {val, "(if b then p else a end).x"},
    {val, "(if b then a else p end).x"},
    {val, "(if b then consume a else p end).x"},
    {val, "count(if b then wrap(p) else wrap(a) end)"},
    {val, "count(if b then wrap(a) else eph(a) end)"},
    {val, "(if b then str(p) else str(a) end).v"},
    {val, "let k: (K1[A] | K2[A^]) = {(s) => s.v }; k"},
    {val, "let e: E[A] = eph(a); count(if b then e else eph(a) end)"},
    {val, "let w: W[A] = []; let r: Array[Pt val] = []\n"
      "    count(if b then w else r end)"},
    {val, "let l: Array[{(A): U8} val] = []\n"
      "    let r: Array[{(A^): U8} val] = []\n"
      "    count(if b then l else r end)"},
    {val, "let l: Array[{[D: Any val](D): U8} val] = []\n"
      "    let r: Array[{[D: Any val](D^): U8} val] = []\n"
      "    count(if b then l else r end)"},
    {ref, "(if b then eph(a) else a end).x"},
    {ref, "(try ps(0)? else eph(a) end).x"},
    {any, "(iftype A <: Any #share then l else l end).v"},
    {any, "(iftype A <: Any #read then l else l end).v"},
    {any, "(iftype A <: Any #send then l else l end).v"},
    {any, "(iftype A <: G #read then l else l end).v"},
    {any, "(iftype A <: Any #share then s else s end).v"},
    {any, "count(iftype A <: Any #share then r else r end)"},
    {any, "(iftype B <: Any #share then m else m end).v"}
  };

  for(auto& c : cases)
  {
    std::string src = std::string(c.prelude) + c.body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


TEST_F(UnionMemberTest, RecursiveAliasIsOneMemberWithItsUnfolding)
{
  // Calling a constructor, consuming a value and reading a field can each turn
  // `R` into what it names.
  const char* prelude =
    "type R is Bx[(None | R)]\n"
    "class Bx[A]\n  let v: U8 = 0\n"
    "type JArray is Array[JValue]\n"
    "type JValue is (String | JArray | None)\n"
    "struct S[A]\n  let v: U8 = 0\n"
    "class C\n"
    "  let p: R\n"
    "  new create(r: R) => p = r\n"
    "  fun count[A](b: Array[A]): U8 => 0\n"
    "  fun ref f(b: Bool, x: R, y: R, z: R ref, j: JValue,\n"
    "    k: Bx[JArray], l: Bx[Array[JValue]], s: S[JArray],\n"
    "    t: S[Array[JValue]]): Any =>\n    ";
  const char* cases[] =
  {
    "(if b then R else x end).v",
    "(if b then x else R end).v",
    "(if b then consume x else y end).v",
    "(if b then p else x end).v",
    "(if b then x else z end).v",
    "count(match j | let a: JArray => a else JArray end)",
    "(if b then k else l end).v",
    "(if b then l else k end).v",
    "(if b then s else t end).v"
  };

  for(auto body : cases)
  {
    std::string src = std::string(prelude) + body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


TEST_F(UnionMemberTest, EquivalentRecursiveAliasesStayInAUnion)
{
  // W and H differ in the names of their parameters, so TW and TH do too.
  const char* prelude =
    "interface val W\n  fun f(a: U8, b: U8): U8\n"
    "interface val H\n  fun f(b: U8, a: U8): U8\n"
    "type TW is (W | Array[TW] val)\n"
    "type TH is (H | Array[TH] val)\n"
    "class val Bx[A: Any val]\n  let v: U8 = 0\n"
    "class C\n"
    "  fun f(b: Bool, x: Bx[TW], y: Bx[TH]): U8 =>\n    ";

  for(auto body : {"(if b then x else y end).v", "(if b then y else x end).v"})
  {
    std::string src = std::string(prelude) + body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    ASSERT_NE((void*)NULL, strstr(e->msg, "in a union type")) << e->msg;
  }
}


TEST_F(UnionMemberTest, EquivalentTypesStayInAUnion)
{
  // I1 and I2 are subtypes of each other, and so are types made from them, and
  // so are A and U8. They aren't the same type, so a union has to have both.
  struct case_t
  {
    const char* expr;
    const char* err;
  };

  const case_t cases[] =
  {
    {"(if b then s1 else s2 end).v",
      "this expression's value would have the type (S[I1 val] ref | "
      "S[I2 val] ref), " VALUE_STRUCT_IN_UNION},
    {"[s1; s2]",
      "the elements of this array literal would have the type (S[I1 val] ref | "
      "S[I2 val] ref), " VALUE_STRUCT_IN_UNION},
    {"[l1; l2]",
      "the elements of this array literal would have the type (@{(I1): U8} val "
      "| @{(I2): U8} val), " VALUE_BARE_IN_UNION},
    {"(if b then c1 else c2 end).v",
      "can't lookup field v in C[I1 val] ref in a union type"},
    {"cs.v", "can't lookup field v in C[I1 val] ref in a union type"},
    {"match n | 0 => a | 1 => n else 7 end",
      "could not infer literal type, ambiguous union"},
    {"match n | 0 => a | 1 => n else U8(7) end", NULL},
    // Equivalent bare lambda types with one C signature combine into one of
    // them, so there's no union.
    {"(if b then l1 else l2 end)(i)", NULL},
    {"[as S[I1]: s1; s2]", NULL},
    {"[as @{(I1): U8}: l1; l2]", NULL},
    {"(if b then c1 else c2 end).get()", NULL},
    // One type, written in two ways.
    {"(if b then s3 else s4 end).v", NULL},
    {"[s3; s4]", NULL},
    {"[l3; l4]", NULL},
    {"(if b then c3 else c4 end).v", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "interface val I1\n"
      "  fun f(a: U8, b: U8): U8\n"
      "interface val I2\n"
      "  fun f(b: U8, a: U8): U8\n"
      "struct S[A]\n"
      "  var v: U8 = 1\n"
      "class C[A]\n"
      "  var v: U8 = 1\n"
      "  fun get(): U8 => v\n"
      "primitive P\n"
      "  fun apply[A: U8](b: Bool, i: I1, n: U8, a: A, cs: (C[I1] | C[I2]),\n"
      "    s1: S[I1], s2: S[I2], s3: S[(I1 | None)], s4: S[(None | I1)],\n"
      "    c1: C[I1], c2: C[I2], c3: C[(I1 | None)], c4: C[(None | I1)],\n"
      "    l1: @{(I1): U8}, l2: @{(I2): U8},\n"
      "    l3: @{((I1 | None)): U8}, l4: @{((None | I1)): U8})\n"
      "  =>\n"
      "    ") + c.expr + "\n" MAIN;

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.err == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      DO(test_error(src.c_str(), "ir"));
      errormsg_t* e = errors_get_first(opt.check.errors);
      ASSERT_NE((void*)NULL, e);
      ASSERT_NE((void*)NULL, strstr(e->msg, c.err)) << e->msg;
    }
  }
}
