#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include <ast/ast.h>
#include <ast/error.h>
#include <pass/names.h>

#include "util.h"

#define TEST_ERROR(src) DO(test_error(src, "flatten"))
#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class FlattenTest: public PassTest
{
protected:
  // Check that `src` fails at the flatten pass with exactly one error, `msg`,
  // on line `line`.
  void expect_one_error_at(const char* src, const char* msg, size_t line)
  {
    const char* errs[] = {msg, NULL};
    DO(test_expected_errors(src, "flatten", errs));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    ASSERT_EQ(line, e->line);
  }
};

/*
static void test(const char* before, const char* after, token_id start_id)
{
  test_good_pass(before, after, start_id, pass_flatten);
}


TEST(FlattenTest, Union)
{
  const char* before =
    "(uniontype"
    "  (nominal x (id A) x ref x)"
    "  (uniontype"
    "    (nominal x (id B) x iso x)"
    "    (nominal x (id C) x tag x))"
    "  (uniontype"
    "    (nominal x (id D) x trn x)"
    "    (nominal x (id E) x box x)))";

  const char* after =
    "(uniontype"
    "  (nominal x (id A) x ref x)"
    "  (nominal x (id B) x iso x)"
    "  (nominal x (id C) x tag x)"
    "  (nominal x (id D) x trn x)"
    "  (nominal x (id E) x box x))";

  ASSERT_NO_FATAL_FAILURE(test(before, after, TK_UNIONTYPE));
}
*/


TEST_F(FlattenTest, TypeparamCap)
{
  const char* src =
    "class C\n"
    "  fun foo[A]() =>\n"
    "    let a: A ref";

  TEST_ERROR(src);
}

TEST_F(FlattenTest, BoxViewOfAnyTypeParameterIsNotSendableAsBehaviourParam)
{
  // box->T is T box when T is ref. See ponylang/ponyc#7413.
  const char* src =
    "actor A[T: Any #any]\n"
    "  be f(x: box->T) => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, TrnViewOfAnyTypeParameterIsNotSendableAsBehaviourParam)
{
  // trn->T is T trn when T is ref.
  const char* src =
    "actor A[T: Any #any]\n"
    "  be f(x: trn->T) => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, BoxViewOfAnyTypeParameterIsNotSendableAsValConstructorParam)
{
  const char* src =
    "class C[T: Any #any]\n"
    "  new val create(x: box->T) => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, SendableParamConstructor)
{
  const char* src =
    "class X\n"
    "  fun gimme(iso_lambda: {(None): None} iso) =>\n"
    "    None\n"
    "\n"
    "class Y\n"
    "class UseX\n"
    "  fun doit() =>\n"
    "    let y: Y ref = Y\n"
    "    X.gimme({(x: None) => y.size() })";
  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
  ASSERT_EQ(1, errors_get_count(opt.check.errors));
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(9, errormsg->line);
  ASSERT_EQ(27, errormsg->pos);
}

// regression for #3655
TEST_F(FlattenTest, TupleConstraintInAlias)
{
  const char* src =
    "type Blocksize is (U8, U32)\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

// regression for #4016
TEST_F(FlattenTest, TupleConstraintInUnion)
{
  const char* src =
    "type Blocksize is (U8 | (U8, U32))\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

// regression for #4016
TEST_F(FlattenTest, MultipleTuplesConstraintInUnion)
{
  const char* src =
    "type Blocksize is (U8 | (U8, U32) | (String, U64))\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

TEST_F(FlattenTest, TupleConstraintFirstInUnion)
{
  // The tuple is the first member of the union. The constraint-tuple scan
  // must check every member, including the first; an earlier version
  // skipped the leading member, letting this compile.
  const char* src =
    "type Blocksize is ((U8, U32) | U8)\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

// regression for #5405
TEST_F(FlattenTest, TupleConstraintInIsect)
{
  // The tuple is hidden inside an intersection within an aliased constraint.
  // The constraint-tuple scan must descend intersections as well as unions;
  // an earlier version only descended unions, letting this compile.
  const char* src =
    "type Blocksize is (U8 & (U8, U32))\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

// regression for #5405
TEST_F(FlattenTest, TupleConstraintInIsectWithinUnion)
{
  // The tuple is nested inside an intersection that is itself a member of a
  // union. The scan must descend through both compound types to reach it.
  const char* src =
    "type Blocksize is (U8 | (U32 & (U8, U32)))\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

// regression for #5405
TEST_F(FlattenTest, TupleConstraintInUnionWithinIsect)
{
  // The tuple is nested inside a union that is itself a member of an
  // intersection. The scan must descend from the intersection into the union
  // to reach it — the mirror of TupleConstraintInIsectWithinUnion.
  const char* src =
    "type Blocksize is (U8 & (U8 | (U8, U32)))\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

TEST_F(FlattenTest, TupleConstraintInNestedUnion)
{
  // The tuple is nested inside a union within a union. The scan used to
  // recurse on the wrong node and loop forever on such nested unions,
  // crashing the compiler; it must terminate and report the tuple.
  const char* src =
    "type Blocksize is (U8 | (U32 | (U8, U32)))\n"
    "class Block[T: Blocksize]";

  TEST_ERRORS_1(
    src,
    "constraint contains a tuple; tuple types can't be used as type constraints"
  );
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(2, errormsg->line);
  ASSERT_EQ(16, errormsg->pos);
}

// regression for #7148: an arrow in a type alias reaches a constraint that
// the syntax pass checks only as written.
static const char* const arrow_error =
  "constraint contains an arrow type; arrow types can't be used as type "
  "constraints";

TEST_F(FlattenTest, ArrowConstraintInAlias)
{
  const char* src =
    "type Bx[X] is box->X\n"
    "class Foo\n"
    "primitive P\n"
    "  fun g[T: Foo #any, U: Bx[T]](u: U) => None";

  TEST_ERRORS_1(src, arrow_error);
  errormsg_t* errormsg = errors_get_first(opt.check.errors);

  ASSERT_EQ(4, errormsg->line);
  ASSERT_EQ(25, errormsg->pos);
}

TEST_F(FlattenTest, ArrowConstraintInUnion)
{
  const char* src =
    "type Bx[X] is (box->X | None)\n"
    "class Foo\n"
    "primitive P\n"
    "  fun g[T: Foo #any, U: Bx[T]](u: U) => None";

  TEST_ERRORS_1(src, arrow_error);
}

TEST_F(FlattenTest, ArrowConstraintInIsect)
{
  const char* src =
    "type Bx[X] is (box->X & Foo)\n"
    "class Foo\n"
    "primitive P\n"
    "  fun g[T: Foo #any, U: Bx[T]](u: U) => None";

  TEST_ERRORS_1(src, arrow_error);
}

TEST_F(FlattenTest, ArrowConstraintInIftypeCondition)
{
  const char* src =
    "type Bx[X] is box->X\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[T: Foo #any, U: Foo #any](u: U) =>\n"
    "    iftype U <: Bx[T] then None end";

  TEST_ERRORS_1(src, arrow_error);
}

TEST_F(FlattenTest, ArrowInConstraintTypeArgAllowed)
{
  // A nominal type's type arguments are types of their own, so an arrow
  // there is allowed, written or through an alias.
  const char* src =
    "type Bx[X] is box->X\n"
    "class Foo\n"
    "primitive P\n"
    "  fun g[T: Foo #any, U: Array[Bx[T]] ref](u: U) => None\n"
    "  fun h[T: Foo #any, U: Array[box->T] ref](u: U) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "class C[A]\n"
    "  fun f(x: Id[A] tag) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInUnionAllowed)
{
  const char* src =
    "type U[X] is (X | None)\n"

    "class C[A]\n"
    "  fun f(x: U[A] tag) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInNestedAliasAllowed)
{
  const char* src =
    "type Inner[X] is (X | U8)\n"
    "type Outer[X] is (Inner[X] | None)\n"

    "class C[A]\n"
    "  fun f(x: Outer[A] ref) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamBehindArrowAllowed)
{
  const char* src =
    "type Arr[X] is box->X\n"

    "class C[A]\n"
    "  fun f(x: Arr[A] ref) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInViewpointAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "class Mutator[A: Any #any]\n"
    "  fun mutate(x: ref->Id[A] ref) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInProvidesAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "trait T1[P: Any tag]\n"
    "class C[A: Any #any] is T1[Id[A] tag]";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnAliasTypeParamInAliasAllowed)
{
  const char* src =
    "type Id[X] is X\n"
    "type ValView[X] is ref->Id[X] val";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInCallTypeArgAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "primitive P\n"
    "  fun g[T]() => None\n"

    "class C[A]\n"
    "  fun f() => P.g[Id[A] val]()";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInMatchPatternAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "class C[A]\n"
    "  fun f(x: Any) =>\n"
    "    match x\n"
    "    | let y: Id[A] val => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInRecursiveAliasAllowed)
{
  const char* src =
    "type K[X] is (X | Array[K[X]])\n"

    "class C[A]\n"
    "  fun f(x: K[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamAfterRecursiveMemberAllowed)
{
  const char* src =
    "type K[X] is (Array[K[X]] | X)\n"

    "class C[A]\n"
    "  fun f(x: K[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasEphemeralOrAliasedOnTypeParamIsAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "class C[A]\n"
    "  fun f(x: Id[A]^, y: Id[A]!) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapWithConcreteTypeArgIsAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "class Foo\n"

    "class C[A]\n"
    "  fun f(x: Id[Foo ref] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnNominalWithTypeParamArgIsAllowed)
{
  const char* src =
    "type Bx[X] is Box[X]\n"

    "class Box[T]\n"

    "class C[A]\n"
    "  fun f(x: Bx[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnRecursiveConcreteAliasIsAllowed)
{
  const char* src =
    "type J is (None | Array[J])\n"

    "class C\n"
    "  fun f(x: J val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInIntersectionIsOnlyAMemberError)
{
  // The capability is allowed. The type parameter can't be a member of the
  // intersection, whatever its capability is.
  const char* src =
    "interface HasName\n"
    "  fun name(): String\n"
    "type I[X] is (X & HasName)\n"

    "class C[A]\n"
    "  fun f(x: I[A] val) => None";

  TEST_ERRORS_1(src,
    "A val is a type parameter, so it can't be a member of an intersection "
    "type: only traits and interfaces can");
}

TEST_F(FlattenTest, AliasCapOnTypeParamLastInUnionAllowed)
{
  const char* src =
    "type U[X] is (None | U8 | X)\n"

    "class C[A]\n"
    "  fun f(x: U[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamLastInIntersectionIsOnlyAMemberError)
{
  // The capability is allowed. The type parameter can't be a member of the
  // intersection, whatever its capability is.
  const char* src =
    "interface HasName\n"
    "  fun name(): String\n"
    "interface HasSize\n"
    "  fun size(): USize\n"
    "type I[X] is (HasName & HasSize & X)\n"

    "class C[A]\n"
    "  fun f(x: I[A] val) => None";

  TEST_ERRORS_1(src,
    "A val is a type parameter, so it can't be a member of an intersection "
    "type: only traits and interfaces can");
}

TEST_F(FlattenTest, AliasCapOnTypeParamInConstraintIsError)
{
  const char* src =
    "type Id[X] is X\n"

    "class C[A, B: Id[A] val]";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter");
}

TEST_F(FlattenTest, AliasCapOnArrowWithTypeParamOnLeftIsAllowed)
{
  const char* src =
    "type V[X] is X->Foo\n"

    "class Foo\n"

    "class C[A]\n"
    "  fun f(x: V[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTupleInUnionIsAllowed)
{
  const char* src =
    "type U[X] is ((X, U8) | None)\n"

    "class C[A]\n"
    "  fun f(x: U[A] val) => None";

  TEST_COMPILE(src);
}

// Aliases where each one refers to two aliases of the level below, with
// `bottom` as the body of the two lowest ones: 2^depth paths from the top
// alias to the bottom ones, through 2 * (depth + 1) distinct references.
static std::string alias_fan_out(int depth, const char* bottom,
  const char* use)
{
  std::string src = std::string("type A0[X] is ") + bottom + "\n" +
    "type B0[X] is " + bottom + "\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    std::string p = std::to_string(i - 1);
    src += "type A" + n + "[X] is (A" + p + "[X] | B" + p + "[X])\n";
    src += "type B" + n + "[X] is (B" + p + "[X] | A" + p + "[X])\n";
  }

  src += use;
  return src;
}


TEST_F(FlattenTest, CapabilityOnFanOutAliasChecksInBoundedTime)
{
  // The capability applies to Array, so the program is valid.
  std::string src = alias_fan_out(40, "(Array[X] | None)",
    "class C[T]\n"
    "  fun f(x: A40[T] val) => None\n");

  DO(test_compile(src.c_str(), "flatten"));
}

TEST_F(FlattenTest, FanOutAliasConstraintChecksInBoundedTime)
{
  // None of the flatten pass's checks on U's constraint finds anything, so
  // each one walks the whole alias tree.
  std::string src = alias_fan_out(40, "(Array[X] | None)",
    "class C[T, U: A40[T]]\n"
    "  fun f(u: U): U => u\n");

  DO(test_compile(src.c_str(), "flatten"));
}

TEST_F(FlattenTest, CapabilityOnFanOutAliasInConstraintIsError)
{
  // The bottom aliases put X where the capability applies, so the
  // capability on the top alias, in a constraint, would change T's.
  std::string src = alias_fan_out(40, "(X | None)",
    "class C[T, U: A40[T] val]\n");

  const char* errs[] = {"can't specify a capability for an alias to a type "
    "parameter in a constraint", NULL};
  DO(test_expected_errors(src.c_str(), "flatten", errs));
}

TEST_F(FlattenTest, CapabilitySetThroughNestedAliasToTypeParameter)
{
  // Q[T] #read applies #read to W[T], which applies it to T.
  const char* src =
    "type W[X] is (X | U8)\n"
    "type Q[X] is (W[X] | None)\n"
    "class C[T, V: Q[T] #read]";

  TEST_ERRORS_1(src,
    "can't specify a capability for an alias to a type parameter");
}

TEST_F(FlattenTest, CapabilitySetThroughNestedAliasToClass)
{
  // Q[T] #read applies #read to Array[T], not to T.
  const char* src =
    "type W[X] is Array[X]\n"
    "type Q[X] is (W[X] | None)\n"
    "class C[T, V: Q[T] #read]";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ConstraintReachesItsTypeParameterThroughNestedAliases)
{
  // B: V[B] is B: ((B | None) | U8).
  const char* src =
    "type MyU[X] is (X | None)\n"
    "type V[X] is (MyU[X] | U8)\n"
    "class A[B: V[B]]";

  TEST_ERRORS_1(src, "type parameter 'B' can't appear directly in its own "
    "constraint");
}

TEST_F(FlattenTest, ConstraintNamesItsTypeParameterInsideAClass)
{
  // B: V[B] is B: ((Array[B] | None) | U8), an F-bounded constraint.
  const char* src =
    "type W[X] is (Array[X] | None)\n"
    "type V[X] is (W[X] | U8)\n"
    "class A[B: V[B]]";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ViewpointThroughAliasToTypeParameter)
{
  // Id[A]->Foo ref is A->Foo ref, in both directions.
  const char* src =
    "type Id[T] is T\n"
    "class Foo\n"
    "  fun f[A: Foo #read](x: Id[A]->Foo ref): A->Foo ref => x\n"
    "  fun g[A: Foo #read](x: A->Foo ref): Id[A]->Foo ref => x";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ViewpointThroughAliasToTypeParameterKeepsViewpoint)
{
  // Id[A]->Foo ref is A->Foo ref, which isn't a Foo ref.
  const char* src =
    "type Id[T] is T\n"
    "class Foo\n"
    "  fun f[A: Foo #read](x: Id[A]->Foo ref): Foo ref => x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(FlattenTest, ViewpointThroughAliasWithCapability)
{
  // Id[A] val->Foo ref is val->Foo ref, which is Foo val.
  const char* src =
    "type Id[T] is T\n"
    "class Foo\n"
    "  fun f[A: Foo #read](x: Id[A] val->Foo ref): Foo val => x";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ViewpointLeftAliasChecksConstraints)
{
  const char* src =
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f[A: Foo #read](x: C[A]->Foo ref) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointRightAliasChecksConstraints)
{
  const char* src =
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->C[Foo ref]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointRightAliasInUnionChecksConstraints)
{
  const char* src =
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f[A: Foo #read](x: A->(C[Foo ref] | None)) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointThroughAliasToUnion)
{
  // U stands for a union, which can't be a viewpoint.
  const char* src =
    "type U is (String ref | None)\n"
    "class Foo\n"
    "  fun f(x: U->Foo) => None";

  TEST_ERRORS_1(src, "only 'this', refcaps, and type parameters can be "
    "viewpoints");
}

TEST_F(FlattenTest, ViewpointLeftAliasChecksNestedConstraints)
{
  // Fst[A, ...] is A, so its second type argument leaves the tree.
  const char* src =
    "type Fst[T, U] is T\n"
    "class Bx[T: Foo val]\n"
    "class Foo\n"
    "  fun f[A: Foo #read](x: Fst[A, Bx[Foo ref]]->Foo ref) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointRightAliasChecksUnusedTypeArgument)
{
  const char* src =
    "type Fst[T, U] is T\n"
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->Fst[Foo ref, C[Foo ref]]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointRightAliasChecksTypeArgumentAtTop)
{
  // U[C[Foo ref]] is (C[Foo ref] | None), so C[Foo ref] is adapted too.
  const char* src =
    "type U[T] is (T | None)\n"
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->U[C[Foo ref]]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointRightAliasTypeArgumentInNominalCheckedOnce)
{
  // W[C[Foo ref]] is Array[C[Foo ref]], which stays in the tree.
  const char* src =
    "type W[T] is Array[T]\n"
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->W[C[Foo ref]]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointAliasWithinConstraintsCompiles)
{
  const char* src =
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->C[Foo val]) => None\n"
    "  fun g[A: Foo val](x: C[A]->Foo ref) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ViewpointAliasConstraintErrorKeepsLaterErrors)
{
  const char* src =
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->C[Foo ref]) => None\n"
    "  fun g(): U8 => \"x\"";

  TEST_ERRORS_2(src,
    "type argument is outside its constraint",
    "function body isn't the result type");
}

TEST_F(FlattenTest, ViewpointRightAliasTypeArgumentAtTopAndInNominal)
{
  // M[C[Foo ref]] is (C[Foo ref] | Array[C[Foo ref]]). The second C[Foo ref]
  // stays in the tree, so the error is reported there and not for the first.
  const char* src =
    "type M[T] is (T | Array[T])\n"
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f(x: box->M[C[Foo ref]]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, ViewpointAliasInObjectLiteralChecksConstraints)
{
  const char* src =
    "type C[T: Foo val] is T\n"
    "class Foo\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: box->C[Foo ref]) => None\n"
    "    end";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(FlattenTest, StructValConstructorNonSendableRefParam)
{
  const char* src =
    "struct S\n"
    "  let arr: Array[U8] ref\n"
    "  new val create(a: Array[U8] ref) => arr = a\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, errormsg);
  ASSERT_EQ(3, errormsg->line);
  ASSERT_EQ(18, errormsg->pos);
}

TEST_F(FlattenTest, StructIsoConstructorNonSendableRefParam)
{
  const char* src =
    "struct S\n"
    "  let arr: Array[U8] ref\n"
    "  new iso create(a: Array[U8] ref) => arr = a\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructTrnConstructorNonSendableRefParam)
{
  const char* src =
    "struct S\n"
    "  let arr: Array[U8] ref\n"
    "  new trn create(a: Array[U8] ref) => arr = a\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructValConstructorNonSendableBoxAndTrnParams)
{
  const char* src =
    "struct S\n"
    "  new val from_box(a: Array[U8] box) => None\n"
    "  new val from_trn(a: Array[U8] trn) => None\n";

  TEST_ERRORS_2(src,
    "this parameter must be sendable (iso, val or tag)",
    "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructIsoConstructorNonSendableBoxAndTrnParams)
{
  const char* src =
    "struct S\n"
    "  new iso from_box(a: Array[U8] box) => None\n"
    "  new iso from_trn(a: Array[U8] trn) => None\n";

  TEST_ERRORS_2(src,
    "this parameter must be sendable (iso, val or tag)",
    "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructTrnConstructorNonSendableBoxAndTrnParams)
{
  const char* src =
    "struct S\n"
    "  new trn from_box(a: Array[U8] box) => None\n"
    "  new trn from_trn(a: Array[U8] trn) => None\n";

  TEST_ERRORS_2(src,
    "this parameter must be sendable (iso, val or tag)",
    "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructValConstructorNonSendableTypeParam)
{
  const char* src =
    "struct S[T: Any #any]\n"
    "  new val create(x: T) => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructValConstructorNonSendableViewpointParam)
{
  const char* src =
    "struct S[T: Any #any]\n"
    "  new val from_box(x: box->T) => None\n"
    "  new val from_trn(x: trn->T) => None\n";

  TEST_ERRORS_2(src,
    "this parameter must be sendable (iso, val or tag)",
    "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructValConstructorNonSendableTypeAliasParam)
{
  const char* src =
    "type RefArr is Array[U8] ref\n"
    "struct S\n"
    "  new val create(a: RefArr) => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructIsoConstructorNonSendableTupleParam)
{
  const char* src =
    "struct S\n"
    "  new iso create(p: (U8, Array[U8] ref)) => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(FlattenTest, StructValConstructorMultipleNonSendableParams)
{
  const char* src =
    "struct S\n"
    "  new val create(ok: U8, bad1: Array[U8] ref, bad2: Array[U8] box) =>\n"
    "    None\n";

  TEST_ERRORS_2(src,
    "this parameter must be sendable (iso, val or tag)",
    "this parameter must be sendable (iso, val or tag)");
  errormsg_t* first = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, first);
  ASSERT_EQ(2, first->line);
  ASSERT_EQ(26, first->pos);

  errormsg_t* second = first->next;
  ASSERT_NE(nullptr, second);
  ASSERT_EQ(2, second->line);
  ASSERT_EQ(47, second->pos);
}

TEST_F(FlattenTest, StructValConstructorGroupRejectsNonSendableSpec)
{
  const char* src =
    "struct S[A: Any #any]\n"
    "  new val create(x: A) => None\n"
    "  new val create(x: A) iftype A <: Any ref => None\n";

  TEST_ERRORS_2(src,
    "this parameter must be sendable (iso, val or tag)",
    "this parameter must be sendable (iso, val or tag)");
  errormsg_t* first = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, first);
  ASSERT_EQ(2, first->line);

  errormsg_t* second = first->next;
  ASSERT_NE(nullptr, second);
  ASSERT_EQ(3, second->line);
}

TEST_F(FlattenTest, StructValConstructorGroupAcceptsNarrowedSendable)
{
  const char* src =
    "struct S[A: Any #any]\n"
    "  new val create(x: A) => None\n"
    "  new val create(x: A) iftype A <: Any val => None\n";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
  errormsg_t* first = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, first);
  ASSERT_EQ(2, first->line);
}

TEST_F(FlattenTest, StructIsoTrnValConstructorsAcceptSendableParams)
{
  const char* src =
    "type ValArr is Array[U8] val\n"
    "struct S[A: Any #send, B: Any #share, C: Any #any]\n"
    "  new iso from_iso(a: Array[U8] iso, b: Array[U8] val, c: Array[U8] tag,\n"
    "    d: A, e: B, f: val->C, g: (U8, Array[U8] val), h: ValArr) => None\n"
    "  new trn from_trn(a: Array[U8] iso, b: Array[U8] val, c: Array[U8] tag,\n"
    "    d: A, e: B, f: val->C, g: (U8, Array[U8] val), h: ValArr) => None\n"
    "  new val from_val(a: Array[U8] iso, b: Array[U8] val, c: Array[U8] tag,\n"
    "    d: A, e: B, f: val->C, g: (U8, Array[U8] val), h: ValArr) => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(FlattenTest, StructIsoTrnValConstructorMethodGroupSendableCompiles)
{
  const char* src =
    "struct S[A: Any #send]\n"
    "  new iso from_iso(x: A) => None\n"
    "  new iso from_iso(x: A) iftype A <: Any val => None\n"
    "  new trn from_trn(x: A) => None\n"
    "  new trn from_trn(x: A) iftype A <: Any val => None\n"
    "  new val from_val(x: A) => None\n"
    "  new val from_val(x: A) iftype A <: Any val => None\n";

  DO(test_compile(src, "verify"));
}

TEST_F(FlattenTest, StructUnrestrictedConstructorsAcceptNonSendableParams)
{
  const char* src =
    "struct S\n"
    "  new create(a: Array[U8] ref) => None\n"
    "  new ref from_ref(a: Array[U8] ref, b: Array[U8] box,\n"
    "    c: Array[U8] trn) => None\n"
    "  new box from_box(a: Array[U8] ref, b: Array[U8] box,\n"
    "    c: Array[U8] trn) => None\n"
    "  new tag from_tag(a: Array[U8] ref, b: Array[U8] box,\n"
    "    c: Array[U8] trn) => None\n"
    "struct val SVal\n"
    "  new create(a: Array[U8] ref) => None\n";

  DO(test_compile(src, "verify"));
}

#define EPH_ALIAS_ERR \
  "can't use an ephemeral (^) type in a type parameter constraint, " \
  "including through a type alias"
#define EPH_DIRECT_ERR \
  "can't specify ephemeral (^) in a type parameter constraint"

#define ASSERT_FIRST_ERROR_AT(l, p) \
  { errormsg_t* errormsg = errors_get_first(opt.check.errors); \
    ASSERT_EQ((size_t)(l), errormsg->line); \
    ASSERT_EQ((size_t)(p), errormsg->pos); }

TEST_F(FlattenTest, EphemeralAliasConstraintIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "class C[A: Ephem]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(2, 12);
}

TEST_F(FlattenTest, GenericEphemeralAliasConstraintIsError)
{
  const char* src =
    "type Eph[X] is X^\n"
    "primitive P\n"
    "  fun f[A: Eph[String iso]]() => None";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(3, 12);
}

TEST_F(FlattenTest, EphemeralTypeArgumentToIdentityAliasConstraintIsError)
{
  // The `^` is in the type argument, but the constraint the alias expands to
  // is `String iso^`.
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A: Id[String iso^]]() => None";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasOfTypeParameterConstraintIsError)
{
  const char* src =
    "type Eph[X] is X^\n"
    "primitive P\n"
    "  fun f[B: Any #send, A: Eph[B]]() => None";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, NestedEphemeralAliasConstraintReportsOutermostAlias)
{
  const char* src =
    "type Inner is String iso^\n"
    "type Outer is Inner\n"
    "class C[A: Outer]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(3, 12);
}

TEST_F(FlattenTest, EphemeralAliasInConstraintUnionReportsMember)
{
  const char* src =
    "type Ephem is String iso^\n"
    "class C[A: (String val | Ephem)]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(2, 26);
}

TEST_F(FlattenTest, EphemeralAliasInConstraintIntersectionIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "interface Show\n"
    "  fun show(): U8\n"
    "class C[A: (Show iso & Ephem)]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(4, 24);
}

TEST_F(FlattenTest, EphemeralInAliasBodyUnionIsError)
{
  const char* src =
    "type EU is (String val | String iso^)\n"
    "class C[A: EU]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(2, 12);
}

TEST_F(FlattenTest, EphemeralInAliasBodyIntersectionIsError)
{
  const char* src =
    "interface Show\n"
    "  fun show(): U8\n"
    "type EI is (Show iso & String iso^)\n"
    "class C[A: EI]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(4, 12);
}

TEST_F(FlattenTest, EphemeralAliasBesideItsAliasedFormIsError)
{
  // `V!` is `String iso`, but the second member is `String iso^`.
  const char* src =
    "type V is String iso^\n"
    "class C[A: (V! | V)]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
  ASSERT_FIRST_ERROR_AT(2, 18);
}

TEST_F(FlattenTest, CapabilityOnEphemeralAliasConstraintIsError)
{
  // `V val` keeps the body's `^`: it expands to `String val^`.
  const char* src =
    "type V is String iso^\n"
    "class C[A: V val]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasDefaultTypeArgumentConstraintIsError)
{
  const char* src =
    "type Eph[X = String iso] is X^\n"
    "class C[A: Eph]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralLambdaTypeConstraintIsError)
{
  const char* src =
    "class C[A: {()} iso^]";

  TEST_ERRORS_1(src, EPH_DIRECT_ERR);
  ASSERT_FIRST_ERROR_AT(1, 12);
}

TEST_F(FlattenTest, EphemeralLambdaTypeInConstraintUnionIsError)
{
  const char* src =
    "class C[A: (String val | {()} iso^)]";

  TEST_ERRORS_1(src, EPH_DIRECT_ERR);
  ASSERT_FIRST_ERROR_AT(1, 26);
}

TEST_F(FlattenTest, EphemeralValLambdaTypeConstraintIsError)
{
  const char* src =
    "class C[A: {()} val^]";

  TEST_ERRORS_1(src, EPH_DIRECT_ERR);
}

TEST_F(FlattenTest, EphemeralBareLambdaTypeConstraintIsError)
{
  const char* src =
    "class C[A: @{()}^]";

  TEST_ERRORS_1(src, EPH_DIRECT_ERR);
}

TEST_F(FlattenTest, EphemeralLambdaTypeInAliasConstraintIsError)
{
  const char* src =
    "type F is {()} val^\n"
    "class C[A: F]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasConstraintOnTypeAliasTypeParameterIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "type T[A: Ephem] is Array[A]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasConstraintOnLambdaTypeTypeParameterIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "type F is {[A: Ephem]()} val";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasConstraintOnLambdaTypeParameterIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "primitive P\n"
    "  fun f() => {[A: Ephem]() => None }";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasConstraintOnObjectLiteralMethodTypeParameterIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g[A: Ephem]() => None\n"
    "    end";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, EphemeralAliasConstraintOnTraitTypeParameterIsError)
{
  const char* src =
    "type Ephem is String iso^\n"
    "trait T[A: Ephem]";

  TEST_ERRORS_1(src, EPH_ALIAS_ERR);
}

TEST_F(FlattenTest, TupleWithEphemeralMemberInAliasReportsTupleOnce)
{
  const char* src =
    "type TT is (String iso^, U8)\n"
    "class C[A: TT]";

  TEST_ERRORS_1(src,
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");
}

TEST_F(FlattenTest, TupleAliasConstraintOnUnusedParameterIsError)
{
  const char* src =
    "type TT is (U8, U8)\n"
    "primitive P\n"
    "  fun f[A: TT]() => None";

  TEST_ERRORS_1(src,
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");
}

TEST_F(FlattenTest, ArrowAliasConstraintOnUnusedParameterIsError)
{
  const char* src =
    "type V[X] is X->String\n"
    "primitive P\n"
    "  fun f[B, A: V[B]]() => None";

  TEST_ERRORS_1(src,
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints");
}

TEST_F(FlattenTest, TupleAliasConstraintUseReportsOnlyTheDefinition)
{
  // The compiler reports the tuple once, at the definition.
  const char* src =
    "type TT is (U8, U8)\n"
    "primitive P\n"
    "  fun f[A: TT](a: A iso) => None";

  TEST_ERRORS_1(src,
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");
  ASSERT_FIRST_ERROR_AT(3, 12);
}

TEST_F(FlattenTest, ConstraintsWithoutEphemeralAfterExpansionCompile)
{
  // `V!` expands to `String iso`. A `^` or a tuple inside a type argument or a
  // lambda type's signature isn't part of the constraint.
  const char* src =
    "type V is String iso^\n"
    "interface Producer[X]\n"
    "  fun ref next(): X ?\n"
    "primitive P\n"
    "  fun a[A: V!]() => None\n"
    "  fun b[A: Producer[String iso^] ref]() => None\n"
    "  fun c[A: Array[(U8, U8)] ref]() => None\n"
    "  fun d[A: {(U8, U8): String iso^} val]() => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, EphemeralOnIftypeRightSideCompiles)
{
  // The constraint the compiler builds from an iftype's right side can hold
  // `^`. A written constraint can't.
  const char* src =
    "type Ephem is String iso^\n"
    "primitive P\n"
    "  fun a[A: String #any](): Bool =>\n"
    "    iftype A <: Ephem then true else false end\n"
    "  fun b[A: String #any](): Bool =>\n"
    "    iftype A <: String iso^ then\n"
    "      let f = {(): Bool => true }\n"
    "      let o = object fun g(): Bool => true end\n"
    "      let t: {(): Bool} val = {(): Bool => true } val\n"
    "      f() and o.g() and t()\n"
    "    else\n"
    "      false\n"
    "    end\n"
    "  fun c[A: (String iso | String val)](): U8 => 0\n"
    "  fun c[A: (String iso | String val)](): U8\n"
    "    iftype A <: Ephem => 1";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, EphemeralOnIftypeRightSideForUnconstrainedTypeParamCompiles)
{
  const char* src =
    "type Ephem is String iso^\n"
    "type Eph[X] is X^\n"
    "primitive P\n"
    "  fun a[A](): Bool =>\n"
    "    iftype A <: Ephem then true else false end\n"
    "  fun b[A](): Bool =>\n"
    "    iftype A <: Eph[String iso] then true else false end\n"
    "  fun d[B: String #any, A](): Bool =>\n"
    "    iftype A <: B^ then true else false end\n"
    "  fun e[A](): Bool =>\n"
    "    iftype A <: {()} iso^ then true else false end\n"
    "  fun g[A](): Bool =>\n"
    "    iftype A <: @{()}^ then true else false end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, EphemeralInIftypeGuardForUnconstrainedTypeParamCompiles)
{
  // The verify pass rejects an iftype guard on an unconstrained type parameter
  // for a reason unrelated to `^`, so this test keeps to the expr pass like the
  // rest of this file.
  const char* src =
    "type Ephem is String iso^\n"
    "primitive P\n"
    "  fun c[A](): U8 => 0\n"
    "  fun c[A](): U8\n"
    "    iftype A <: Ephem => 1";

  TEST_COMPILE(src);
}

static const char* left_nested_viewpoint_error =
  "only 'this', refcaps, and type parameters can be viewpoints";

TEST_F(FlattenTest, WrittenLeftNestedViewpointRejected)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any #any, B: Any #any]\n"
    "  fun f(x: (A->B)->Foo ref) => None";

  DO(expect_one_error_at(src, left_nested_viewpoint_error, 3));
}

// The scope pass copies an iftype's supertype into a narrowed type
// parameter's constraint and marks the copy compiler-written. Flatten reports
// the left-nested viewpoint where the program wrote it, once.
TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeTypeArgReportedOnce)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "primitive P\n"
    "  fun test[A: Any #any, B: Any #any, C: Any #any]() =>\n"
    "    iftype A <: Box2[(B->C)->Foo ref] then\n"
    "      None\n"
    "    end";

  DO(expect_one_error_at(src, left_nested_viewpoint_error, 5));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInMethodGuardTypeArgReportedOnce)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "class G[A: Any #any, B: Any #any, C: Any #any]\n"
    "  fun f(): U8 iftype A <: Box2[(B->C)->Foo ref] => 1\n"
    "  fun f(): U8 => 0";

  DO(expect_one_error_at(src, left_nested_viewpoint_error, 4));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInOrGuardTypeArgReportedOnce)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "class G[A: Any #any, B: Any #any, C: Any #any]\n"
    "  fun f(): U8 iftype A <: Box2[(B->C)->Foo ref] or A <: Foo ref => 1\n"
    "  fun f(): U8 => 0";

  DO(expect_one_error_at(src, left_nested_viewpoint_error, 4));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInTupleIftypeReportedOnce)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "primitive P\n"
    "  fun test[A: Any #any, B: Any #any, C: Any #any]() =>\n"
    "    iftype (A, C) <: (Box2[(B->C)->Foo ref], Foo ref) then\n"
    "      None\n"
    "    end";

  DO(expect_one_error_at(src, left_nested_viewpoint_error, 5));
}
