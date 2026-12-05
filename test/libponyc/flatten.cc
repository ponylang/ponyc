#include <gtest/gtest.h>
#include <platform.h>

#include <ast/ast.h>
#include <ast/error.h>
#include <pass/names.h>

#include "util.h"

#define TEST_ERROR(src) DO(test_error(src, "flatten"))
#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class FlattenTest: public PassTest
{};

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

TEST_F(FlattenTest, AliasCapOnTypeParamInIntersectionAllowed)
{
  const char* src =
    "interface HasName\n"
    "  fun name(): String\n"
    "type I[X] is (X & HasName)\n"

    "class C[A]\n"
    "  fun f(x: I[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamLastInUnionAllowed)
{
  const char* src =
    "type U[X] is (None | U8 | X)\n"

    "class C[A]\n"
    "  fun f(x: U[A] val) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamLastInIntersectionAllowed)
{
  const char* src =
    "interface HasName\n"
    "  fun name(): String\n"
    "interface HasSize\n"
    "  fun size(): USize\n"
    "type I[X] is (HasName & HasSize & X)\n"

    "class C[A]\n"
    "  fun f(x: I[A] val) => None";

  TEST_COMPILE(src);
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
