#include <gtest/gtest.h>
#include <platform.h>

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
    "      let l = {(): A => x}\n"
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
  // The literal's class writes the narrowed A as the supertype, S val.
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
    "  fun f[A: Any ref, B: Any #read](x: A) =>\n"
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
    "      let lambda = {(): A => x}\n"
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
    "    let x = repeat s until c else None end\n"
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
  // A union of a struct and a bare type is rejected, not accepted as a union
  // of bare types alone.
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
    "class C1\n"
    "class C2\n"
    "primitive P\n"
    "  fun f(c: Bool, i: (C1 & C2)) =>\n"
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


TEST_F(UnionMemberTest, ControlFlowValueOfBareTypesIsValid)
{
  // A union of bare types alone is accepted until control flow combines bare
  // lambdas into a bare lambda type (#7219).
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U32 =>\n"
    "    let g: @{(U32): U32} =\n"
    "      if c then @{(x: U32): U32 => x} else @{(y: U32): U32 => y} end\n"
    "    g(5)\n"
    MAIN;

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
