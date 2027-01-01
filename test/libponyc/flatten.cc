#include <gtest/gtest.h>
#include <platform.h>

#include <string>
#include <vector>

#include <ast/ast.h>
#include <ast/error.h>
#include <pass/names.h>
#include <type/cap.h>
#include <type/typealias.h>

#include "util.h"

#define TEST_ERROR(src) DO(test_error(src, "flatten"))
#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class FlattenTest: public PassTest
{
protected:
  // No type argument meets `T <: Any ref` with a T that is a val, but the branch
  // or the method is still valid. A condition that no type at all meets is an
  // error. `src` has a `$` for the right side of the condition.
  void viewpoint_through_impossible(const char* src)
  {
    std::string text(src);
    size_t at = text.find('$');
    ASSERT_NE(std::string::npos, at);

    DO(test_compile(text.replace(at, 1, "Any ref").c_str(), "expr"));

    text = src;
    const char* errs[] = {"type parameter constraint has no valid capability",
      NULL};
    DO(test_expected_errors(
      text.replace(at, 1, "(Any ref & Any box)").c_str(), "expr", errs));
  }

  // Check that `src` fails at `pass` with exactly `count` errors, each
  // `msg` at `line`:`column`.
  void expect_errors_at(const char* src, const char* msg, size_t count,
    size_t line, size_t column, const char* pass = "flatten")
  {
    std::vector<const char*> errs(count, msg);
    errs.push_back(NULL);
    DO(test_expected_errors(src, pass, errs.data()));

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      ASSERT_EQ(line, e->line);
      ASSERT_EQ(column, e->pos);
    }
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
  // Concrete capability on a type parameter excluding bare types is valid.
  const char* ok_src =
    "class C\n"
    "  fun foo[A: Any #any](a: A ref) => None";

  TEST_COMPILE(ok_src);

  // Capability set on an open type parameter is rejected in flatten.
  TearDown();
  SetUp();
  const char* set_src =
    "class C\n"
    "  fun foo[A: Any #any, B: A #read]() => None";

  TEST_ERRORS_1(set_src, "can't apply a capability set to type parameter 'A'");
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

TEST_F(FlattenTest, ReducibleArrowConstraintInAlias)
{
  // regression for #8055: unfolding the alias reduces this viewpoint.
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A: W](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintInAliasChain)
{
  const char* src =
    "type W is box->String ref\n"
    "type V is W\n"
    "primitive P\n"
    "  fun f[A: V](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 4, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintInAliasWithAliasModifier)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A: W!](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintInAliasWithCap)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A: W val](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintInUnionInAlias)
{
  const char* src =
    "type U is (box->String ref | None)\n"
    "primitive P\n"
    "  fun f[A: U](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintInIsectInAlias)
{
  const char* src =
    "type I is (box->String ref & Any box)\n"
    "primitive P\n"
    "  fun f[A: I](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintInRecursiveAlias)
{
  const char* src =
    "type R is (None | Array[R] | box->String ref)\n"
    "primitive P\n"
    "  fun f[A: R]() => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ReducibleArrowConstraintOnUnusedParameter)
{
  const char* src =
    "type W is box->String ref\n"
    "trait T[A: W]";

  DO(expect_errors_at(src, arrow_error, 1, 2, 12));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInConstraint)
{
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A: Id[box->String ref]](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ArrowInNestedAliasTypeArgInConstraint)
{
  const char* src =
    "type Id[X] is X\n"
    "type M[X] is (None | Id[X])\n"
    "primitive P\n"
    "  fun f[A: M[Id[box->String ref]]](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 4, 12));
}

TEST_F(FlattenTest, ThisArrowInAliasTypeArgWithCapInConstraint)
{
  const char* src =
    "type Id[X] is X\n"
    "class C\n"
    "  fun f[A: Id[this->String ref] val](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ArrowInAliasDefaultTypeArgInConstraint)
{
  const char* src =
    "type D[X = box->String ref] is X\n"
    "primitive P\n"
    "  fun f[A: D](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ArrowInAliasDefaultTypeArgUsedByDefaultInConstraint)
{
  const char* src =
    "type D[X = box->String ref, Y = X] is (None | Y)\n"
    "primitive P\n"
    "  fun f[A: D](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

// The compiler records the second `!` or `^` on an alias as a viewpoint.
static const char* const recorded_step_decls =
  "class C\n"
  "type Id[X: Any #any*] is X\n"
  "type Pair[X: Any #any] is (X, X)\n"
  "type Rec[X: Any #any] is (X | Array[Rec[X]])\n"
  "type Aliased[X: Any #any*, Y: Any #any* = X!] is Y\n"
  "type Consumed[X: Any #any*, Y: Any #any* = X^] is Y\n"
  "type Twice[X: Any #any, Y: Any #any = X!, Z: Any #any = Y!] is Z\n"
  "type Mixed[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = Y^] is Z\n"
  "type Nested[X: Any #any, Y: Any #any = Aliased[Id[X]!]] is Y\n"
  "type RecAliased[X: Any #any] is Aliased[Rec[X]!]\n"
  "type RecStripped[X: Any #any] is Aliased[Rec[X]^]\n"
  "type RecConsumed[X: Any #any] is Consumed[Rec[X] iso]\n"
  "type RecPair[X: Any #any] is Aliased[Pair[Rec[X]]!]\n";

TEST_F(FlattenTest, RecordedStepInConstraintIsNotAnArrow)
{
  // Each constraint, and a type argument that meets it if B is C val.
  const char* constraints[][2] =
  {
    {"Aliased[Id[B]!]", "C val"},
    {"Aliased[Id[Id[B]]!]", "C val"},
    {"Twice[Id[B]]", "C val"},
    {"(Aliased[Id[B]!] | None)", "None"},
    {"Nested[B]", "C val"},
    {"Twice[Aliased[Id[B]!]]", "C val"},
    {"Aliased[Id[Aliased[Id[B]!]]!]", "C val"},
    {"Aliased[Rec[B]!]", "C val"},
    {"RecAliased[B]", "C val"},
    {"RecStripped[C iso]", "C iso"}
  };

  for(const auto& c : constraints)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();
    std::string src = std::string(recorded_step_decls) +
      "primitive P\n"
      "  fun f[B: C #any, A: " + c[0] + "]() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[C val, " + c[1] + "]()\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(FlattenTest, RecordedStepInConstraintKeepsErrors)
{
  // `val->C ref` reduces to `C val`, so the error comes from the viewpoint as
  // it's written.
  const char* const tuple_error = "constraint contains a tuple; tuple types "
    "can't be used as type constraints";
  const char* const ephemeral_error = "can't use an ephemeral (^) type in a "
    "type parameter constraint, including through a type alias";
  const char* constraints[][2] =
  {
    {"Aliased[Id[val->C ref]!]", arrow_error},
    {"Aliased[val->Id[C ref]]", arrow_error},
    {"Nested[val->C ref]", arrow_error},
    {"Nested[val->Id[C ref]]", arrow_error},
    {"Aliased[Id[(C, C)]!]", tuple_error},
    {"RecPair[C]", tuple_error},
    {"Consumed[Id[C iso]^]", ephemeral_error},
    {"Consumed[Id[C iso]!]", ephemeral_error},
    {"Mixed[Id[C iso]!]", ephemeral_error},
    {"RecConsumed[C]", ephemeral_error}
  };

  for(const auto& c : constraints)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();
    std::string src = std::string(recorded_step_decls) +
      "primitive P\n"
      "  fun f[A: " + c[0] + "](a: A) => None";
    DO(expect_errors_at(src.c_str(), c[1], 1, 15, 12));
  }
}

TEST_F(FlattenTest, RecordedStepInViewpointOrigin)
{
  for(const char* origin : {"Aliased[Id[A]!]", "Twice[Id[A]]", "Mixed[Id[A]]"})
  {
    SCOPED_TRACE(origin);
    TearDown();
    SetUp();
    std::string src = std::string(recorded_step_decls) +
      "primitive P\n"
      "  fun f[A: C val](a: " + origin + "->C ref): C val => a\n"
      "actor Main\n"
      "  new create(env: Env) => P.f[C val](C)\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(FlattenTest, RecordedStepOnInvalidViewpointOrigin)
{
  std::string src = std::string(recorded_step_decls) +
    "primitive P\n"
    "  fun f[A: C val](a: Aliased[Id[val->A]!]->C) => None";
  DO(expect_errors_at(src.c_str(),
    "only 'this', refcaps, and type parameters can be viewpoints", 1, 15, 22));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInIftype)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A](a: A) =>\n"
    "    iftype A <: W then None end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 17));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInIftype)
{
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A](a: A) =>\n"
    "    iftype A <: Id[box->String ref] then None end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 17));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInIftypeTuple)
{
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A, B](a: A) =>\n"
    "    iftype (A, B) <: (U8, Id[box->String ref]) then None end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 27));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInIftypeGuard)
{
  const char* src =
    "type W is box->String ref\n"
    "class C[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: W => 1";

  DO(expect_errors_at(src, arrow_error, 1, 4, 27));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInIftypeGuard)
{
  const char* src =
    "type Id[X] is X\n"
    "class C[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Id[box->String ref] => 1";

  DO(expect_errors_at(src, arrow_error, 1, 4, 27));
}

TEST_F(FlattenTest, ConstraintNeedsItsOwnCapabilityToUnfold)
{
  // The `!` of Al goes on a viewpoint with a type parameter on the left. That
  // needs the capability of the type parameter, whose constraint is this alias.
  static const char* const own = "type parameter 'A' can't appear directly in "
    "its own constraint";

  static const struct
  {
    const char* right;
    const char* errors[3];
  } conditions[] =
  {
    {"Al[A->T]", {arrow_error, NULL}},
    {"Al[A->A]", {arrow_error, own, NULL}},
    {"(T | Al[A->T])", {arrow_error, NULL}},
    {"(T & Al[A->Z])", {arrow_error, NULL}},
    {"Al[Z->T]", {arrow_error, NULL}},
    {"OrNone[A->T]", {arrow_error, NULL}},
    {"Eph[A->T]", {arrow_error, NULL}},
    {"((U8, T) | Al[A->T])", {arrow_error, NULL}},
    {"(U8, Al[A->T])", {arrow_error, NULL}}
  };

  const char* decls = "type Al[X] is X!\n"
    "type OrNone[X] is (X! | None)\n"
    "type Eph[X] is X^\n"
    "trait T\n"
    "class C is T\n";

  for(const auto& c : conditions)
  {
    std::string right(c.right);
    std::string methods[] =
    {
      "  fun f() => iftype A <: " + right + " then None end",
      "  fun f() => None\n"
      "  fun f() iftype A <: " + right + " => None",
      "  fun f() => None\n"
      "  fun f() iftype A <: T or A <: " + right + " => None"
    };

    for(const std::string& method : methods)
    {
      SCOPED_TRACE(method);
      TearDown();
      SetUp();
      std::string src = decls + ("class W[A: C val, Z: A]\n" + method);
      const char* errors[] = {c.errors[0], c.errors[1], c.errors[2]};
      DO(test_expected_errors(src.c_str(), "flatten", errors));
    }
  }

  // The viewpoint comes from an outer iftype, another clause, a declared
  // constraint, or another type parameter.
  for(const char* cls :
    {
      "class W[A: Any #read]\n"
      "  fun f() =>\n"
      "    iftype A <: Al[A->T] then iftype A! <: T then None end end",
      "class W[A: Any #read]\n"
      "  fun f() => None\n"
      "  fun f() iftype A <: Al[A->T] and A! <: T => None",
      "class W[A: Al[A->T]]\n"
      "  fun f() => iftype A! <: T then None end",
      "class W[A: Any #read]\n"
      "  fun f[Q: Al[A->T]]() => iftype A <: Q then None end"
    })
  {
    SCOPED_TRACE(cls);
    TearDown();
    SetUp();
    std::string src = std::string(decls) + cls;
    TEST_ERROR(src.c_str());
    ASSERT_STREQ(arrow_error, errors_get_first(opt.check.errors)->msg);
  }
}

TEST_F(FlattenTest, ReducibleArrowInAliasDeclaredAfterConstraint)
{
  const char* src =
    "class C\n"
    "  fun f[A: W](a: A) => None\n"
    "type W is Id[box->String ref]\n"
    "type Id[X] is X";

  DO(expect_errors_at(src, arrow_error, 1, 2, 12));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgUsedByDefaultInConstraint)
{
  // The alias uses the first type argument only through the defaults.
  const char* src =
    "type D[X, Y = X, Z = Y] is Z\n"
    "primitive P\n"
    "  fun f[A: D[box->String ref]](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgUsedByNestedDefaultInConstraint)
{
  const char* src =
    "type E[P, Q = P] is Q\n"
    "type D[X, Y = E[X]] is Y\n"
    "primitive P1\n"
    "  fun f[A: D[box->String ref]](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 4, 12));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgUsedByUnionInDefaultInConstraint)
{
  const char* src =
    "type Id[X] is X\n"
    "type D[X, Y = (None | Id[Id[X]])] is Y\n"
    "primitive P\n"
    "  fun f[A: D[box->String ref]](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 4, 12));
}

TEST_F(FlattenTest, ArrowInUnionInAliasDefaultTypeArgInConstraint)
{
  const char* src =
    "type D[X = (box->String ref | None)] is X\n"
    "primitive P\n"
    "  fun f[A: D](a: A) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 12));
}

TEST_F(FlattenTest, ArrowInAliasDefaultTypeArgDeclaredAfterConstraint)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: D](a: A) => None\n"
    "type D[X = box->String ref] is X";

  DO(expect_errors_at(src, arrow_error, 1, 2, 12));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInAndGuard)
{
  const char* src =
    "type Id[X] is X\n"
    "class C[A, B]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: U8 and B <: Id[box->String ref] => 1";

  DO(expect_errors_at(src, arrow_error, 1, 4, 39));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInOrGuard)
{
  const char* src =
    "type Id[X] is X\n"
    "class C[A]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A <: Id[box->String ref] or A <: U8 => 1";

  DO(expect_errors_at(src, arrow_error, 1, 4, 27));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInLambdaTypeConstraint)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f(x: {[A: W](A)} val) => None";

  DO(expect_errors_at(src, arrow_error, 1, 3, 17));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInLambdaConstraint)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f(): Any => {[A: W](a: A) => None}";

  DO(expect_errors_at(src, arrow_error, 1, 3, 24, "expr"));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInIftypeInLambda)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A](): Any => {(a: A): U8 => iftype A <: W then 1 else 0 end}";

  DO(expect_errors_at(src, arrow_error, 1, 3, 49, "expr"));
}

TEST_F(FlattenTest, ReducibleArrowInAliasTypeParamConstraint)
{
  const char* src =
    "type W is box->String ref\n"
    "type G[X: W] is Array[X]";

  DO(expect_errors_at(src, arrow_error, 1, 2, 11));
}

TEST_F(FlattenTest, ArrowInAliasDefaultTypeArgInUnionWithWrittenTypeArg)
{
  // The default `box->String val` reduces to the written `String val`.
  const char* unions[] = {
    "(D | D[String val])",
    "(D[String val] | D)",
    "(Id[D[String val]] | Id[D])"
  };

  for(const char* u : unions)
  {
    SCOPED_TRACE(u);
    std::string src = std::string(
      "type D[X = box->String val] is X\n"
      "type Id[X] is X\n"
      "type U is ") + u + "\n"
      "primitive P\n"
      "  fun f[A: U](a: A) => None";

    TearDown();
    SetUp();
    DO(expect_errors_at(src.c_str(), arrow_error, 1, 5, 12));
  }
}

TEST_F(FlattenTest, ReducibleArrowInAliasInIftypeOnAliasedSubject)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A: Any #any*](a: A): Bool =>\n"
    "    iftype A! <: W then true else false end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 18));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInIftypeOnEphemeralSubject)
{
  const char* src =
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[A: Any #send*](a: A): Bool =>\n"
    "    iftype A^ <: Id[box->String ref] then true else false end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 18));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInIftypeTupleOnAliasedSubject)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A: Any #any*, B: Any #any](a: A, b: B): Bool =>\n"
    "    iftype (A!, B) <: (W, U8) then true else false end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 24));
}

TEST_F(FlattenTest, ReducibleArrowInAliasInNestedIftypeOnAliasedSubject)
{
  const char* src =
    "type W is box->String ref\n"
    "primitive P\n"
    "  fun f[A: Any #any*, B: Any #any](a: A, b: B): Bool =>\n"
    "    iftype A! <: W then\n"
    "      iftype A <: U8 then true else false end\n"
    "    else\n"
    "      false\n"
    "    end";

  DO(expect_errors_at(src, arrow_error, 1, 4, 18));
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInIftypeGuardOnEphemeralSubject)
{
  const char* src =
    "type Id[X] is X\n"
    "class C[A: Any #send*]\n"
    "  fun f(): U8 => 0\n"
    "  fun f(): U8 iftype A^ <: Id[box->String ref] => 1";

  DO(expect_errors_at(src, arrow_error, 1, 4, 28));
}

TEST_F(FlattenTest, TupleInAliasInIftypeOnAliasedSubject)
{
  const char* src =
    "type T is (U8, U8)\n"
    "primitive P\n"
    "  fun f[A: Any #any*](a: A): Bool =>\n"
    "    iftype A! <: T then true else false end";

  DO(test_compile(src, "flatten"));
}

TEST_F(FlattenTest, ArrowInNominalTypeArgThroughAliasInIftypeOnAliasedSubjectAllowed)
{
  const char* src =
    "type Ar[X] is Array[X]\n"
    "primitive P\n"
    "  fun f[A: Any #any*, B: Con #read](a: A, b: B): Any =>\n"
    "    iftype A! <: Ar[B->String ref] box then\n"
    "      {(x: B): None => None}\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ArrowInNominalTypeArgThroughAliasInConstraintReduces)
{
  const char* src =
    "type Ar[X] is Array[X]\n"
    "primitive P\n"
    "  fun f[A: Ar[box->String ref] ref](a: A) => None";

  TEST_COMPILE(src);

  ast_t* f = ast_get(lookup_type("P"), stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, f);
  ast_t* constraint = ast_childidx(ast_child(ast_childidx(f, 2)), 1);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(constraint));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(ast_childidx(constraint, 1))));
}

TEST_F(FlattenTest, ArrowInUnusedAliasTypeArgInConstraintAllowed)
{
  // The alias doesn't use the argument, so the expanded constraint has no
  // viewpoint.
  const char* src =
    "type Un[X] is String\n"
    "primitive P\n"
    "  fun f[A: Un[box->String ref]](a: A) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, WrittenTypeArgInPlaceOfArrowDefaultAllowed)
{
  const char* src =
    "type D[X = box->String ref] is X\n"
    "type E[X, Y = X] is Y\n"
    "primitive P\n"
    "  fun f[A: D[String box]](a: A) => None\n"
    "  fun g[A: E[box->String ref, U8]](a: A) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ReducibleArrowInConstraintTypeArgAllowed)
{
  const char* src =
    "type W is box->String ref\n"
    "type Id[X] is X\n"
    "type Arr is Array[W]\n"
    "primitive P\n"
    "  fun f[A: Array[box->String ref] ref](a: A) => None\n"
    "  fun g[A: Array[Id[W]] ref](a: A) => None\n"
    "  fun h[A: Id[Array[box->String ref]] ref](a: A) => None\n"
    "  fun i[A: Arr ref](a: A) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ArrowInAliasDefaultTypeArgOutsideConstraintAllowed)
{
  const char* src =
    "type D[X = box->String ref] is X\n"
    "type E[Y, X = Y->String ref] is (X, Y)\n"
    "class C\n"
    "  let x: D\n"
    "  let z: Array[D] = Array[D]\n"
    "  new create(y: D) => x = y\n"
    "  fun f(a: D): String box => a\n"
    "  fun g(a: this->D): box->D => a\n"
    "  fun h(a: E[String box]): String box => a._1";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ArrowAliasInstantiatesConstraintAllowed)
{
  // A constraint can name a type parameter whose type argument is a viewpoint.
  const char* src =
    "type W is box->String ref\n"
    "type Id[X] is X\n"
    "class T[X, A: Id[X]]\n"
    "primitive P\n"
    "  fun f[X, A: X](a: A) => None\n"
    "class C\n"
    "  fun g(x: T[W, String box], s: String box) =>\n"
    "    P.f[W, String box](s)";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ArrowAliasInInheritedConstraintAllowed)
{
  const char* src =
    "type W is box->String ref\n"
    "type Id[X] is X\n"
    "trait T[X: Any #read, B]\n"
    "  fun f[A: X](a: A) => None\n"
    "  fun g[A: Id[X]](): Any => {(a: A) => None}\n"
    "  fun h[A](a: A): U8 => iftype A <: Id[X] then 1 else 0 end\n"
    "  fun i(): U8 => 0\n"
    "  fun i(): U8 iftype B <: X => 1\n"
    "class C[Z] is T[W, Z]";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ArrowInNominalTypeArgThroughAliasInIftypeAllowed)
{
  const char* src =
    "class Boxed\n"
    "type Ar[X] is Array[X]\n"
    "type Dd[Y, X = Y->String ref] is Array[X]\n"
    "class C\n"
    "  fun f[A: Boxed #read, B: Any #read](a: A, b: B): Any =>\n"
    "    iftype (A, B) <: (Boxed val, Ar[A->String ref] box) then\n"
    "      {()(a, b) => None}\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun g[A: Boxed #read, B: Any #read](a: A, b: B): Any =>\n"
    "    iftype (A, B) <: (Boxed val, Dd[A] box) then\n"
    "      {()(a, b) => None}\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ArrowInAliasTypeArgInNominalInDefaultAllowed)
{
  const char* src =
    "class Boxed\n"
    "type Ar[X] is Array[X]\n"
    "type D[X, Y = Ar[X]] is Y\n"
    "class C\n"
    "  fun f[A: Boxed #read, B: Any #read](a: A, b: B): Any =>\n"
    "    iftype (A, B) <: (Boxed val, D[A->String ref] box) then\n"
    "      {()(a, b) => None}\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, SubstitutedUnionOriginInAliasDefaultTypeArgAllowed)
{
  // The type argument for `Y` makes the viewpoint's left side a union. Its
  // members are the same type.
  const char* src =
    "class Boxed\n"
    "type D[Y: Any #read, X = Y->String ref] is X\n"
    "class C\n"
    "  fun f(a: D[(Boxed val | Boxed val)]): String val => a";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, InvalidOriginInAliasDefaultTypeArgIsReportedOnce)
{
  const char* src =
    "type D[X = String->Array[U8]] is X\n"
    "class C\n"
    "  fun f(a: D) => None\n"
    "  fun g(a: D) => None";

  DO(expect_errors_at(src,
    "only 'this', refcaps, and type parameters can be viewpoints", 1, 1, 12));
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

    "class C[A: Any #any]\n"
    "  fun f(x: Id[A] tag) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInUnionAllowed)
{
  const char* src =
    "type U[X] is (X | None)\n"

    "class C[A: Any #any]\n"
    "  fun f(x: U[A] tag) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamInNestedAliasAllowed)
{
  const char* src =
    "type Inner[X] is (X | U8)\n"
    "type Outer[X] is (Inner[X] | None)\n"

    "class C[A: Any #any]\n"
    "  fun f(x: Outer[A] ref) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnTypeParamBehindArrowAllowed)
{
  const char* src =
    "type Arr[X] is box->X\n"

    "class C[A: Any #any]\n"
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
    "  fun f(x: Any val) =>\n"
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

TEST_F(FlattenTest, AliasCapOnTypeParamInConstraintAllowed)
{
  const char* src =
    "type Id[X] is X\n"

    "class C[A, B: Id[A] val]";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasCapOnArrowWithTypeParamOnLeftIsAllowed)
{
  const char* src =
    "type V[X] is X->Foo\n"

    "class Foo\n"

    "class C[A: Con #read]\n"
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

TEST_F(FlattenTest, CapabilityOnFanOutAliasInConstraintChecksInBoundedTime)
{
  // The bottom aliases put X where the capability applies; concrete `val` in a
  // constraint is valid and checks in bounded time, while a capability set
  // (`#read`) is rejected in bounded time.
  std::string ok_src = alias_fan_out(40, "(X | None)",
    "class C[T, U: A40[T] val]\n");

  DO(test_compile(ok_src.c_str(), "flatten"));

  TearDown();
  SetUp();

  std::string bad_src = alias_fan_out(40, "(X | None)",
    "class C[T, U: A40[T] #read]\n");

  const char* errs[] = {"can't apply a capability set to an alias to a type "
    "parameter", NULL};
  DO(test_expected_errors(bad_src.c_str(), "flatten", errs));
}

TEST_F(FlattenTest, CapabilitySetThroughNestedAliasToTypeParameter)
{
  // Q[T] #read applies #read to W[T], which applies it to T.
  const char* src =
    "type W[X] is (X | U8)\n"
    "type Q[X] is (W[X] | None)\n"
    "class C[T, V: Q[T] #read]";

  TEST_ERRORS_1(src,
    "can't apply a capability set to an alias to a type parameter");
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

TEST_F(FlattenTest, AliasViewpointRightAliasChecksConstraints)
{
  const char* src =
    "type Id[X: Any #any] is X\n"
    "type C[T: Any val] is (T | None)\n"
    "primitive P\n"
    "  fun f[T: Con #read](x: Id[T]->C[String ref]) => None";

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

TEST_F(FlattenTest, CapabilityOnEphemeralAliasConstraint)
{
  // `V val` is `String val`: the capability replaces the body's `^` too.
  const char* src =
    "type V is String iso^\n"
    "class C[A: V val]";

  TEST_COMPILE(src);

  TearDown();
  SetUp();
  const char* eph =
    "type V is String iso^\n"
    "type W is V iso^\n"
    "class C[A: W]";

  TEST_ERRORS_1(eph, EPH_ALIAS_ERR);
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
    "interface Producer[X: #any*]\n"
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
    "class C[A: Con #read, B: Any #any]\n"
    "  fun f(x: (A->B)->Foo ref) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 3, 13));
}

// The names pass copies an iftype's supertype into a narrowed type
// parameter's constraint. Flatten checks both, and the error at the written
// position is reported once.
TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "primitive P\n"
    "  fun test[A: Any #any, B: Con #read, C: Any #any]() =>\n"
    "    iftype A <: Box2[(B->C)->Foo ref] then\n"
    "      None\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 23));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInMethodGuardTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "class G[A: Any #any, B: Con #read, C: Any #any]\n"
    "  fun f(): U8 iftype A <: Box2[(B->C)->Foo ref] => 1\n"
    "  fun f(): U8 => 0";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 33));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInOrGuardTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "class G[A: Any #any, B: Con #read, C: Any #any]\n"
    "  fun f(): U8 iftype A <: Box2[(B->C)->Foo ref] or A <: Foo ref => 1\n"
    "  fun f(): U8 => 0";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 33));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInTupleIftypeRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "primitive P\n"
    "  fun test[A: Any #any, B: Con #read, C: Any #any]() =>\n"
    "    iftype (A, C) <: (Box2[(B->C)->Foo ref], Foo ref) then\n"
    "      None\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 29));
}

// A value read through a readable non-ephemeral class or interface type (such
// as `Seq[T] box`) adapts to a bare capability viewpoint (`box->T`). A lambda,
// an object literal or a partial application that captures the value, or takes
// a parameter or result of that type, places that type in its class, which the
// flatten pass then processes.
TEST_F(FlattenTest, ClassOriginViewpointCapturedByObjectLiteral)
{
  const char* src =
    "interface A[T]\n"
    "primitive P\n"
    "  fun a[T](xs: Seq[T] box): A[T] ? =>\n"
    "    let x = xs(0)?\n"
    "    object\n"
    "      fun apply(): box->T => x\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointCapturedByLambda)
{
  const char* src =
    "interface A[T]\n"
    "primitive P\n"
    "  fun a[T](xs: Seq[T] box): A[T] ? =>\n"
    "    let x = xs(0)?\n"
    "    {()(x): box->T => x}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointCapturedByValue)
{
  const char* src =
    "interface Foo\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[T: Foo #read](xs: Seq[T] box) ? =>\n"
    "    let x = xs(0)?\n"
    "    let l = {()(y = x) => y.foo()}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointPartialApplicationReceiver)
{
  const char* src =
    "interface Foo\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[T: Foo #read](xs: Seq[T] box) ? =>\n"
    "    let x = xs(0)?\n"
    "    let g = x~foo()";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointPartialApplicationParameter)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun same(x: this->A): None => None\n"
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] box) =>\n"
    "    let g = c~same()";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointPartialApplicationResult)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun get(): this->A => item\n"
    "primitive P\n"
    "  fun f[A: Any ref](c: Cell[A] box) =>\n"
    "    let g = c~get()";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointConsumedIntoActorLiteral)
{
  const char* src =
    "interface Foo\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[T: Foo val](xs: Seq[T] box) ? =>\n"
    "    var x = xs(0)?\n"
    "    let o = object tag\n"
    "      let y: T = consume x\n"
    "      be go() => y.foo()\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointThroughAliasReceiver)
{
  const char* src =
    "type S[T] is Seq[T] box\n"
    "interface Foo\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[T: Foo #read](xs: S[T]) ? =>\n"
    "    let x = xs(0)?\n"
    "    let l = {()(x) => x.foo()}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointThroughUnionReceiverCaptured)
{
  const char* src =
    "interface Foo\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[T: Foo #read](xs: (Seq[T] box | Array[T] box)) ? =>\n"
    "    let x = xs(0)?\n"
    "    let l = {()(x) => x.foo()}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointCapturedInIftype)
{
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "primitive P\n"
    "  fun f[T: Any #read](xs: Seq[T] box) ? =>\n"
    "    iftype T <: Named #read then\n"
    "      let x = xs(0)?\n"
    "      let l = {()(x) => None}\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointChainCaptured)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "primitive P\n"
    "  fun f[U: Any #read, T: Cell[U] #read](xs: Seq[T] box) ? =>\n"
    "    let x = xs(0)?.item\n"
    "    let l = {()(x) => None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointPartialApplicationOfResult)
{
  const char* src =
    "class A\n"
    "  fun get(): U64 => 0\n"
    "\n"
    "class W[X: A #read]\n"
    "  var f: X\n"
    "  new create(x: X) => f = consume x\n"
    "  fun box get(): this->X => f\n"
    "\n"
    "primitive P\n"
    "  fun f[T: A #read](h: W[T] box): U64 =>\n"
    "    let a = h.get()\n"
    "    let pa = a~get()\n"
    "    pa()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[A ref](W[A ref](A))";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ClassOriginViewpointPartialApplicationThroughAliasReceiver)
{
  const char* src =
    "type CB[A] is Cell[A] box\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun same(x: this->A): None => None\n"
    "primitive P\n"
    "  fun f[A: Any ref](c: CB[A]) =>\n"
    "    let g = c~same()";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest,
  ClassOriginViewpointPartialApplicationResultThroughAliasReceiver)
{
  const char* src =
    "type CB[A] is Cell[A] box\n"
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "  fun get(): this->A => item\n"
    "primitive P\n"
    "  fun f[A: Any ref](c: CB[A]) =>\n"
    "    let g = c~get()";

  TEST_COMPILE(src);
}

// An ephemeral class-type origin keeps its `^`, so `x` is `val` and can call
// a `box` method; a capability token in its place would make it `tag`.
TEST_F(FlattenTest, EphemeralClassOriginCapturedByLambda)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "interface NonTupleX\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[A: NonTupleX box](h: Cell[A] iso) =>\n"
    "    let x = (consume h).item\n"
    "    let l = {()(x) => x.foo()}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, EphemeralClassOriginCapturedByValue)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "interface NonTupleX\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[A: NonTupleX ref](h: Cell[A] iso) =>\n"
    "    let x = (consume h).item\n"
    "    let l = {()(y = x) => None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, EphemeralClassOriginPartialApplication)
{
  const char* src =
    "class Cell[A]\n"
    "  var item: A\n"
    "  new create(a: A) => item = consume a\n"
    "interface NonTupleX\n"
    "  fun foo(): None\n"
    "primitive P\n"
    "  fun f[A: NonTupleX box](h: Cell[A] iso) =>\n"
    "    let x = (consume h).item\n"
    "    let g = x~foo()";

  TEST_COMPILE(src);
}

// The names pass puts the type argument in place of the X in a default before
// it looks up the type that the argument names. The result type says which type
// the default has to become.
TEST_F(FlattenTest, DefaultTypeArgOfTypeArgWithoutADefinitionYet)
{
  struct
  {
    const char* typedefs;
    const char* arg;
    const char* default_type;
    const char* expected;
  } const rows[] = {
    {"type W is U8\n", "W val", "X!", "U8 val"},
    {"type W is U8\n", "W val", "box->X", "U8 val"},
    {"type W is U8\n", "W val", "(X! | None)", "(U8 val | None)"},
    {"class K\ntype W is K\n", "W ref", "X!", "K ref"},
    {"class K\ntype W is K\n", "W ref", "box->X", "K box"},
    {"class K\ntype W is K\n", "W iso", "X!", "K tag"},
    {"class K\ntype W is K\n", "W", "box->X", "K box"},
    {"class K\ntype W is K val\n", "W", "box->X", "K val"},
    {"class K\ntype W is (K ref | None)\n", "W", "box->X", "(K box | None)"},
    {"class K\ntype V is K\ntype W is V\n", "W ref", "X!", "K ref"},
    {"class K\ntype V is K\ntype W is V\n", "W iso", "X!", "K tag"},
    {"class K\ntype V is K\ntype W is V\n", "W", "box->X", "K box"},
    {"class W\n", "W ref", "box->X", "W box"},
    {"class W\n", "W iso^", "X!", "W iso"}
  };

  for(const auto& row : rows)
  {
    std::string arg = row.arg;
    std::string expected = row.expected;
    SCOPED_TRACE(arg + " with the default " + row.default_type);
    TearDown();
    SetUp();

    std::string src = "primitive P\n"
      "  fun f(x: T1[" + arg + "]): T1[" + arg + ", " + expected + "] => x\n"
      "class T1[X: Any #any*, Z: Any #any = " + row.default_type + "]\n" +
      row.typedefs;
    DO(test_compile(src.c_str(), "expr"));
  }
}

// The names pass substitutes the type arguments into a default type argument
// such as `B = T->A`. A class type or a viewpoint for `T` becomes the left
// side of that viewpoint.
TEST_F(FlattenTest, DefaultTypeArgViewpointOfClassDefault)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any ref, T: Con #read = Foo box, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfViewpointDefault)
{
  const char* src =
    "class C[X: Con #read, A: Con ref, T: Con #read = X->A, U = T->A]\n"
    "primitive P\n"
    "  fun f[X: Con #read, A: Con ref](x: C[X, A]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfWrittenClassTypeArg)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, Foo box]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfWrittenViewpointTypeArg)
{
  const char* src =
    "class C[X: Con #read, A: Con ref, T: Con #read, U = T->A]\n"
    "primitive P\n"
    "  fun f[X: Con #read, A: Con ref](x: C[X, A, X->A]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, AliasTypeArgViewpointOfWrittenEphemeralClass)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any ref, B: #any*]\n"
    "  new create() => None\n"
    "type View[A: Any ref, T: #any*] is C[A, T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref]() =>\n"
    "    let c: View[A, Foo iso^] = View[A, Foo iso^]";

  TEST_COMPILE(src);
}

// In the lambda's `box` apply, reading the captured value gives a `box->`
// viewpoint, not `T`.
TEST_F(FlattenTest, ClassOriginViewpointCaptureKeepsViewpointRejected)
{
  const char* src =
    "primitive P\n"
    "  fun a[T](xs: Seq[T] box): {(): T} ? =>\n"
    "    let x = xs(0)?\n"
    "    {()(x): T => x}";

  DO(expect_errors_at(src, "function body isn't the result type", 1, 4, 18,
    "expr"));
}

// In a `ref` apply, reading the captured field gives the field's type. That
// type is still `box->T`, not `T`.
TEST_F(FlattenTest,
  ClassOriginViewpointCaptureInRefLambdaKeepsViewpointRejected)
{
  const char* src =
    "primitive P\n"
    "  fun a[T](xs: Seq[T] box): {ref(): T} ? =>\n"
    "    let x = xs(0)?\n"
    "    {ref()(x): T => x}";

  DO(expect_errors_at(src, "function body isn't the result type", 1, 4, 21,
    "expr"));
}

// A class type that the program writes as a viewpoint is rejected where it
// is written, wherever the compiler later copies it.
TEST_F(FlattenTest, WrittenClassOriginViewpointRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: Foo ref->A) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 3, 24));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInLocalRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref](a: A) =>\n"
    "    let x: Foo box->A = a";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 12));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInLambdaParameterRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref]() =>\n"
    "    let l = {(x: Foo box->A) => None}";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 18, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInLambdaCaptureTypeRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref](a: A) =>\n"
    "    let l = {()(x: Foo box->A = a) => None}";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 20));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInObjectLiteralFieldRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any ref](a: A) =>\n"
    "    let o = object let x: Foo box->A = a end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 27, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeCaptureTypeRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {()(x: Foo box->A = a) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 22));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInAliasBodyRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[A] is (Foo box->A)\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: Al[A]) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 2, 16));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInDefaultTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any ref, B = Foo box->A]";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 2, 25));
}

// A literal's class is defined outside the iftype, and flatten checks the types
// in the literal's text there.
TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeLambdaParameterRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Foo box->A) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 20, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeObjectFieldRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let o = object let x: Foo box->A = a end\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 29, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeLambdaResultRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {()(a): Foo box->A => a}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 23, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeLambdaBodyRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {() => let z: (Foo box->A | None) = None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 30, "expr"));
}

TEST_F(FlattenTest,
  WrittenClassOriginViewpointInIftypeObjectMethodParameterRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let o = object fun g(x: Foo box->A) => None end\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 31, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeUnionRightRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Foo box->(A | None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 20, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeLambdaParameterRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: (B->C)->A) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 21, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeLambdaBodyRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {() => let z: ((B->C)->A | None) = None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 31, "expr"));
}

TEST_F(FlattenTest,
  WrittenLeftNestedViewpointInIftypeObjectMethodParameterRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let o = object fun g(x: (B->C)->A) => None end\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 32, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeLambdaResultRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {()(a): (B->C)->A => a}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 24, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeObjectFieldRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read](a: A) =>\n"
    "    iftype A <: Foo ref then\n"
    "      let o = object let x: (B->C)->A = a end\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 30, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeTupleRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: ((B->C)->A, None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 22, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeNestedLambdaRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {() => {(x: (B->C)->A) => None}}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 28, "expr"));
}

// The right side of these arrows is a union or an intersection. Flatten checks
// each member in the literal's class before it applies the arrow to the
// members.
TEST_F(FlattenTest, WrittenLeftNestedViewpointInIftypeUnionRightRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: (B->C)->(A | None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 21, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointNestedInIftypeUnionRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, D: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: D->((Foo box->A) | None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 25, "expr"));
}

TEST_F(FlattenTest, WrittenLeftNestedViewpointNestedInIftypeUnionRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read, D: Con #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: D->(((B->C)->A) | None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 26, "expr"));
}

TEST_F(FlattenTest,
  WrittenLeftNestedViewpointNestedInIftypeUnionUnderCapRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read, B: Con #read, C: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: box->(((B->C)->A) | None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 28, "expr"));
}

TEST_F(FlattenTest,
  WrittenClassOriginViewpointNestedInIftypeUnionUnderCapRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: box->((Foo box->A) | None)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 27, "expr"));
}

TEST_F(FlattenTest,
  WrittenClassOriginViewpointNestedInIftypeTypeArgUnionRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X: Any #read]\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: Box2[box->((Foo box->A) | None)]) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 32, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointUnderUnionConditionRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: (Foo ref | None) then\n"
    "      let l = {(x: Foo box->A) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 20, "expr"));
}

TEST_F(FlattenTest,
  WrittenClassOriginViewpointNestedInIftypeIntersectionUnderCapRejected)
{
  const char* src =
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(x: box->((Foo box->A) & Any box)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 27, "expr"));
}

// The names pass substitutes a copy of the type argument, reduced to
// `Bar box`, into `B = T->A`. The written argument stays `Foo box->Bar ref`,
// so its forbidden viewpoint is reported once.
TEST_F(FlattenTest, WrittenForbiddenTypeArgInDefaultReportedOnce)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](c: C[A, Foo box->Bar ref]) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 29));
}

// The names pass copies a written supertype, in an iftype condition or a
// method guard, into a narrowed constraint. Flatten checks the original and
// the copy, and the error at the written position is reported once.
TEST_F(FlattenTest, WrittenClassOriginViewpointInIftypeTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "primitive P\n"
    "  fun test[A: Any #any, C: Any #any]() =>\n"
    "    iftype A <: Box2[Foo box->C] then\n"
    "      None\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 22));
}

TEST_F(FlattenTest,
  WrittenClassOriginViewpointInMethodGuardTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "class G[A: Any #any, C: Any #any]\n"
    "  fun f(): U8 iftype A <: Box2[Foo box->C] => 1\n"
    "  fun f(): U8 => 0";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 32));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInOrGuardTypeArgRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "class G[A: Any #any, C: Any #any]\n"
    "  fun f(): U8 iftype A <: Box2[Foo box->C] or A <: Foo ref => 1\n"
    "  fun f(): U8 => 0";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 32));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInTupleIftypeRejected)
{
  const char* src =
    "class Foo\n"
    "class Box2[X]\n"
    "primitive P\n"
    "  fun test[A: Any #any, C: Any #any]() =>\n"
    "    iftype (A, C) <: (Box2[Foo box->C], Foo ref) then\n"
    "      None\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 28));
}

// The flatten pass reports a viewpoint that it rejects in a type argument of an
// alias in a trait default's literal, as it does for a class method's literal.
TEST_F(FlattenTest, WrittenClassOriginViewpointInTraitLiteralAliasArgRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[Q, R] is (Q | R)\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(y: (Al[Foo box->Foo ref, A] | U8)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 24, "expr"));
}

TEST_F(FlattenTest, WrittenViewpointUnderArrowInTraitLiteralAliasArgRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[Q, R] is (Q | R)\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(y: (Al[box->(Foo box->Foo ref), A] | U8)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 30, "expr"));
}

TEST_F(FlattenTest, WrittenViewpointInUnionInTraitLiteralAliasArgRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[Q, R] is (Q | R)\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(y: (Al[(Foo box->Foo ref | None), A] | U8)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 25, "expr"));
}

TEST_F(FlattenTest, WrittenViewpointInTraitLiteralSecondAliasArgRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[Q, R] is (Q | R)\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(y: (Al[A, Foo box->Foo ref] | U8)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 27, "expr"));
}

TEST_F(FlattenTest, WrittenAliasViewpointInTraitLiteralAliasArgRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[Q, R] is (Q | R)\n"
    "type FA is Foo box\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(y: (Al[FA->Foo ref, A] | U8)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 7, 24, "expr"));
}

TEST_F(FlattenTest, WrittenClassOriginViewpointInLiteralAliasArgRejected)
{
  const char* src =
    "class Foo\n"
    "type Al[Q, R] is (Q | R)\n"
    "class C1\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Foo ref then\n"
    "      let l = {(y: (Al[Foo box->Foo ref, A] | U8)) => None}\n"
    "    end";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 24, "expr"));
}

// A literal's class is made during the expr pass, when the definitions it
// names can already be past the flatten pass. A default type argument copied
// from such a definition goes through the literal class's flatten pass like
// the rest of its text, so the type parameter substituted into it gets its
// capability.
TEST_F(FlattenTest, DefaultTypeArgViewpointInLambdaParameter)
{
  const char* src =
    "class C2[A: Any #read, B = box->A]\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    let l = {(x: C2[A]) => None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, SecondDefaultTypeArgViewpointInLambdaParameter)
{
  const char* src =
    "class C2[A: Any #read, B = U8, D = box->A]\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    let l = {(x: C2[A]) => None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointInObjectLiteralField)
{
  const char* src =
    "class C2[A: Any #read, B = box->A]\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    let o = object let x: (C2[A] | None) = None end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointInObjectLiteralMethod)
{
  const char* src =
    "class C2[A: Any #read, B = box->A]\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    let o = object fun g(x: C2[A]) => None end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointInLambdaBodyLocal)
{
  const char* src =
    "class C2[A: Any #read, B = box->A]\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    let l = {() => let y: (C2[A] | None) = None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointInLambdaParameterMeetsConstraint)
{
  const char* src =
    "class C2[A: Any #any, B: Any #any = box->A]\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    let l = {(x: C2[A]) => None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfWrittenClassTypeArgInLambda)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref]() =>\n"
    "    let l = {(c: C[A, Foo box]) => None}";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointInTraitLambdaParameter)
{
  const char* src =
    "class C2[A: Any #read, B = box->A]\n"
    "trait T1\n"
    "  fun f[A: Any #read]() =>\n"
    "    let l = {(x: C2[A]) => None}\n"
    "class U1 is T1";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointInInterfaceLambdaParameter)
{
  const char* src =
    "class C2[A: Any #read, B = box->A]\n"
    "interface I1\n"
    "  fun f[A: Any #read]() =>\n"
    "    let l = {(x: C2[A]) => None}\n"
    "class U1 is I1";

  TEST_COMPILE(src);
}

// The default of a provided trait's type parameter is resolved in the
// literal's class, like any other type in its text.
TEST_F(FlattenTest, DefaultTypeArgViewpointInObjectLiteralProvides)
{
  const char* src =
    "trait Tr[A: Any #read, B: Any #any = box->A]\n"
    "  fun m(x: B) => None\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    let o = object is Tr[A] end";

  TEST_COMPILE(src);
}

// An alias substituted into a default viewpoint's left side is accepted when
// its body would be.
TEST_F(FlattenTest, DefaultTypeArgViewpointOfWrittenAliasTypeArg)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, FA]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasDefault)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read = FA, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasOfViewpoint)
{
  const char* src =
    "type V[X, Y] is X->Y\n"
    "class C[A: Con ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[X: Con #read, A: Con ref](x: C[A, V[X, A]]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasOfCapabilityViewpoint)
{
  const char* src =
    "type AR[Z: Any #any] is box->Z\n"
    "class C[A: Con ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Con ref](x: C[A, AR[A]]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfGenericAlias)
{
  const char* src =
    "class Foo\n"
    "type W[Z] is Z\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, W[Foo box]]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasInAliasBody)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "type AL[A: Any ref] is C[A, FA]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: AL[A]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasInNominalDefault)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class Box2[X: Any #any]\n"
    "class D[A: Any ref, T: Con #read, B: Any #any = Box2[T->A]]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: D[A, FA]) => None";

  TEST_COMPILE(src);
}

// Substitution changes the type argument of the alias on the default's left
// side in place, so the alias then stands for a class type.
TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasLeftChangedInPlace)
{
  const char* src =
    "class Foo\n"
    "type E[Z] is Z\n"
    "class C[A: Any ref, T: Con #read, B = E[T]->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, Foo box]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfEphemeralAliasLeftChangedInPlace)
{
  const char* src =
    "class Foo\n"
    "type E[Z] is Z^\n"
    "class C[A: Any ref, T: Con #read, B = E[T]->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, Foo box]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasInTrait)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "trait T1\n"
    "  fun f[A: Any ref](x: C[A, FA]) => None\n"
    "class U1 is T1";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasInInterface)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "interface I1\n"
    "  fun f[A: Any ref](x: C[A, FA]) => None\n"
    "class U1 is I1";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasInClass)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "class U1\n"
    "  fun f[A: Any ref](x: C[A, FA]) => None";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasInLambda)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref]() =>\n"
    "    let l = {(c: C[A, FA]) => None}";

  TEST_COMPILE(src);
}

// An alias the program writes as a viewpoint is a viewpoint only when its
// body is a type parameter.
TEST_F(FlattenTest, WrittenAliasOfClassTypeViewpointRejected)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: FA->A) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 24));
}

TEST_F(FlattenTest, WrittenAliasOfClassTypeViewpointInLambdaRejected)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "primitive P\n"
    "  fun f[A: Any ref](a: A) =>\n"
    "    let l = {(x: FA->A) => None}";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 5, 18, "expr"));
}

TEST_F(FlattenTest, WrittenAliasOfClassTypeViewpointInDefaultRejected)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, B = FA->A]";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 3, 25));
}

// An alias of a union, a tuple or an intersection is rejected when it is
// substituted into a default viewpoint's left side.
TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasOfUnionRejected)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type FU is (Foo box | Bar val)\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, FU]) => None";

  const char* errs[] = {"a constructable constraint can only be fulfilled by a "
    "concrete type argument", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasOfTupleRejected)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type FT is (Foo box, Bar box)\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, FT]) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 29));
}

TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasOfIntersectionRejected)
{
  const char* src =
    "trait Tr\n"
    "trait Tr2\n"
    "type FI is (Tr box & Tr2 box)\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, FI]) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 6, 29));
}

// The default `B = T->A` normalizes `Foo box->A` to `box->A`, so a field of
// type `B` read through `x` is not an `A`.
TEST_F(FlattenTest, DefaultTypeArgViewpointOfWrittenClassTypeArgKeepsViewpoint)
{
  const char* src =
    "class Foo\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "  let b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, Foo box]): A => x.b";

  DO(expect_errors_at(src, "function body isn't the result type", 1, 6, 46,
    "expr"));
}

TEST_F(FlattenTest,
  DefaultTypeArgViewpointOfWrittenViewpointTypeArgKeepsViewpoint)
{
  const char* src =
    "class C[X: Con #read, A: Con ref, T: Con #read, B = T->A]\n"
    "  let b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "primitive P\n"
    "  fun f[X: Con #read, A: Con ref](x: C[X, A, X->A]): A => x.b";

  DO(expect_errors_at(src, "function body isn't the result type", 1, 5, 60,
    "expr"));
}

// The default `B = T->A` normalizes `FA->A` (`Foo box->A`) to `box->A`, so a
// field of type `B` read through `x` is not an `A`.
TEST_F(FlattenTest, DefaultTypeArgViewpointOfAliasTypeArgKeepsViewpoint)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo box\n"
    "class C[A: Any ref, T: Con #read, B = T->A]\n"
    "  let b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, FA]): A => x.b";

  DO(expect_errors_at(src, "function body isn't the result type", 1, 7, 41,
    "expr"));
}

TEST_F(FlattenTest,
  DefaultTypeArgViewpointOfViewpointAliasTypeArgKeepsViewpoint)
{
  const char* src =
    "type V[X, Y] is X->Y\n"
    "class C[A: Con ref, T: Con #read, B = T->A]\n"
    "  let b: B\n"
    "  new create(b': B) => b = consume b'\n"
    "primitive P\n"
    "  fun f[X: Con #read, A: Con ref](x: C[A, V[X, A]]): A => x.b";

  DO(expect_errors_at(src, "function body isn't the result type", 1, 6, 60,
    "expr"));
}

// Substitution changes the alias's type argument in the names pass's copy of
// the default, so the copy is the compiler's. The written default is still
// rejected where it is written, once.
TEST_F(FlattenTest, WrittenAliasOfClassTypeViewpointInDefaultReportedOnce)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type E2[Z] is Foo box\n"
    "class C[A: Any ref, T, B = E2[T]->A]\n"
    "primitive P\n"
    "  fun f[A: Any ref](x: C[A, Bar box]) => None";

  DO(expect_errors_at(src, left_nested_viewpoint_error, 1, 4, 28));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_Iftype)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: T->T1 ref = C\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_Constraint)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: (String val & String ref)](x: T) =>\n"
    "    let g: T->T1 ref = C";

  TEST_ERRORS_1(src, "type parameter constraint has no valid capability");
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_MethodGuard)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T->T1 ref) iftype T <: $ => None\n"
    "  fun f[T: Con val](x: T->T1 ref) => None";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_Behaviour)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "actor X\n"
    "  be f[T: (String val & String ref)](x: T->T1 ref) => None";

  // The flatten pass fails, so the check of the parameter doesn't run.
  TEST_ERRORS_1(src, "type parameter constraint has no valid capability");
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_LambdaBody)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    let k = {(z: String) =>\n"
    "      iftype T <: $ then\n"
    "        let g: T->T1 ref = C\n"
    "      end }";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_Aliased)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: T!->T1 ref = C\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_AliasOfTypeParam)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "type V[T: Any #any] is T\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: V[T]->T1 ref = C\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_NestedArrow)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: ref->(T->T1 ref) = C\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_NestedArrowInUnion)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: this->(T->T1 ref | None) = None\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_NestedArrowInAlias)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "type V[T: Any #any] is T->T1 ref\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: ref->V[T] = C\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_Tuple)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: T->(T1 ref, T1 val) = (C, C)\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_TypeArgument)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class G[A]\n"
    "class X\n"
    "  fun f[T: Con val](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: ref->G[T->T1 ref] = G[T->T1 ref]\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughImpossibleTypeParam_NestedArrowUnderAlias)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "type W[E: Any #any] is E\n"
    "class X\n"
    "  fun f[T: Con val, Y: Con ref](x: T) =>\n"
    "    iftype T <: $ then\n"
    "      let g: W[Y]->(T->T1 ref) = C\n"
    "    end";

  DO(viewpoint_through_impossible(src));
}

TEST_F(FlattenTest, ViewpointThroughTypeParamWithTupleAliasConstraint)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "type Tup is (U8, U8)\n"
    "class X\n"
    "  fun f[T: Tup](x: T->T1 ref) => None";

  TEST_ERRORS_1(src,
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");
}

TEST_F(FlattenTest, ViewpointThroughTypeParamWithArrowAliasConstraint)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "type Bx[E: Any #any] is box->E\n"
    "class X\n"
    "  fun f[U: T1 val, T: Bx[U]](x: T->T1 ref) => None";

  TEST_ERRORS_1(src,
    "constraint contains an arrow type; arrow types can't be used as "
    "type constraints");
}

TEST_F(FlattenTest, ViewpointThroughTypeParamNarrowedToTuple)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: Any #any](x: T) =>\n"
    "    iftype T <: (U8, U8) then\n"
    "      let g: T->T1 ref = C\n"
    "    end";

  TEST_ERRORS_1(src,
    "type parameter 'T' can't be a viewpoint, because it isn't always one "
    "concrete type");
}

TEST_F(FlattenTest, ViewpointThroughTypeParamThatCannotBeTheTuple)
{
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "class X\n"
    "  fun f[T: String val](x: T) =>\n"
    "    iftype T <: (U8, U8) then\n"
    "      let g: T->T1 ref = C\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(FlattenTest, ViewpointThroughLaterTypeParamWithTupleAliasConstraint)
{
  // Flatten visits the arrow before it reports the error at B.
  const char* src =
    "trait T1\n"
    "class C is T1\n"
    "type Tup is (U8, U8)\n"
    "class G[A]\n"
    "class X\n"
    "  fun f[A: G[B->T1 ref] ref, B: Tup](x: A) => None";

  TEST_ERRORS_1(src,
    "constraint contains a tuple; tuple types can't be used as type "
    "constraints");
}

namespace
{
  const char* const none_aliases =
    "type Unit is None\n"
    "type Unit2 is Unit\n"
    "type Id[X] is X\n";
}

TEST_F(FlattenTest, FunReturningAliasOfNoneEndsAsWithNone)
{
  const char* const results[] = {"None", "Unit", "Unit2", "Unit val",
    "Unit box", "Unit tag", "Id[None]", "Id[Unit]", "this->None",
    "None iso!", "None trn!", "Unit iso!", "Unit trn!", "Id[None iso]!"};

  // No body has the type None. Its value isn't used.
  const char* const bodies[] = {
    "\"string\"",
    "U8(1)",
    "let x: U8 = 1",
    "b = 1",
    "if a then U8(1) else \"string\" end",
    "if a then return end\n    U8(1)",
    "while a do U8(1) end",
    "s"
  };

  for(const char* result : results)
  {
    for(const char* body : bodies)
    {
      std::string src(none_aliases);
      src += "primitive P\n  fun f(a: Bool, s: String iso): ";
      src += result;
      src += " =>\n    var b: U8 = 0\n    ";
      src += body;
      src += "\n";

      SCOPED_TRACE(src);
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(FlattenTest, LiteralReturningAliasOfNoneEndsAsWithNone)
{
  const char* src =
    "type Unit is None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    {(): Unit => U8(1)}()\n"
    "    @{(): Unit => U8(1)}()\n"
    "    object fun g(): Unit => U8(1) end.g()";

  DO(test_compile(src, "verify"));
}

TEST_F(FlattenTest, InheritedFunReturningAliasOfNoneEndsAsWithNone)
{
  const char* src =
    "type Unit is None\n"
    "trait T\n"
    "  fun f(): Unit => U8(1)\n"
    "class C is T\n"
    "primitive P\n"
    "  fun g(c: C): None => c.f()";

  DO(test_compile(src, "verify"));
}

TEST_F(FlattenTest, FunReturningOtherCapOfNoneReturnsItsValue)
{
  // A None val isn't a subtype of any of these, so no None is appended.
  const char* const results[] = {"None ref", "None iso", "None trn", "Unit ref",
    "Unit iso", "NoneRef", "NoneIso", "Id[None ref]", "ref->None ref"};

  for(const char* result : results)
  {
    std::string src(none_aliases);
    src += "type NoneRef is None ref\ntype NoneIso is None iso\n";
    src += "primitive P\n  fun f(x: ";
    src += result;
    src += "): ";
    src += result;
    src += " => consume x\n";

    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(FlattenTest, FunReturningAliasOfNoneHasDocstring)
{
  // A string that is all of the body, and one with more after it.
  const char* src =
    "type Unit is None\n"
    "primitive P\n"
    "  fun only(): Unit => \"docs\"\n"
    "  fun first(): Unit =>\n"
    "    \"docs\"\n"
    "    \"value\"\n"
    "  fun view(): this->None => \"docs\"\n"
    "  fun same(): None => \"docs\"";

  DO(test_compile(src, "flatten"));

  const struct { const char* name; size_t count; } methods[] =
    {{"only", 1}, {"first", 2}, {"view", 1}, {"same", 1}};

  for(const auto& m : methods)
  {
    SCOPED_TRACE(m.name);
    ast_t* fun = lookup_member("P", m.name);
    ASSERT_NE((void*)NULL, fun);
    AST_GET_CHILDREN(fun, cap, id, typeparams, params, result, guard, error,
      body, docstring);

    ASSERT_ID(TK_STRING, docstring);
    ASSERT_STREQ("docs", ast_name(docstring));
    ASSERT_EQ(m.count, ast_childcount(body));
    ASSERT_ID(TK_REFERENCE, ast_childlast(body));
  }
}

TEST_F(FlattenTest, FunReturningOtherAliasKeepsItsValue)
{
  const char* src =
    "type NoneOrU8 is (None | U8)\n"
    "primitive P\n"
    "  fun f(): NoneOrU8 => U8(1)\n"
    "  fun g(): NoneOrU8 => \"string\"";

  DO(test_compile(src, "flatten"));

  const char* const names[] = {"f", "g"};

  for(const char* name : names)
  {
    ast_t* fun = lookup_member("P", name);
    ASSERT_NE((void*)NULL, fun);
    ASSERT_EQ(1U, ast_childcount(ast_childidx(fun, 7)));
  }

  // Only g has an error.
  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(FlattenTest, ExplicitCapSetRejectedOnOpenTypeParam)
{
  const struct { const char* src; const char* err; } bad_cases[] = {
    {"class C[T: Any #any, U: T #read]\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class C[T: Any #any, U: T #any]\n",
      "can't apply a capability set to type parameter 'T'"},
    {"type Id[X] is X\nclass C[T: Any #any, U: Id[T] #read]\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"type Opt[X] is (X | None)\n"
      "class C[T: Any #any, U: Opt[(T | U8)] #read]\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"type RecWrap[X] is (X | Array[RecWrap[X]])\n"
      "type WrapRec[X] is RecWrap[X]\n"
      "class C[T: Any #any, U: WrapRec[T] #read]\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"type RecWrap[X] is (X | Array[RecWrap[X]])\n"
      "class C[T: Any #any, U: RecWrap[T] #read]\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"class C[T: Any #any]\n  fun f(x: T #read) => None\n",
      "a capability set can only appear in a type parameter's constraint"},
    {"type BadCon[X, Y: X #read] is Y\n",
      "can't apply a capability set to type parameter 'X'"},
    {"type BadLam is {[A, B: A #read](A, B): None}\n",
      "can't apply a capability set to type parameter 'A'"},
    {"type Bad[X, Y: {[A: X #read](A): None}] is Y\n",
      "can't apply a capability set to type parameter 'X'"},
    {"type BadNested[X] is {[B](B): {[A: B #read](A): None}}\n",
      "can't apply a capability set to type parameter 'B'"},
    {"type Opt[X] is (X | None)\n"
      "type MakeReadBad[X] is {[B, A: Opt[(X | B)] #read](A, B): None}\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"class C[T: Any #any, U: Any #any]\n"
      "  fun f() => iftype U <: T #read then None end\n",
      "can't apply a capability set to type parameter 'T'"},
  };

  for(const auto& c : bad_cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }

  // A capability set on an alias's type parameter in a lambda constraint
  // compiles where the alias is declared. A use of the alias can have a
  // concrete type argument, but not an open type parameter, a tuple or a
  // viewpoint, also if the viewpoint reduces to a concrete type.
  const char* alias_decls =
    "type Id[X] is X\n"
    "type AliasView[L, R] is L->R\n"
    "type MakeRead[X] is {[A: X #read](A): None}\n"
    "type MakeReadWrap[X] is {[A: Id[X] #read](A): None}\n"
    "type WrapMakeRead[Y] is MakeRead[Y]\n"
    "type WrapMakeReadWrap[Y] is MakeReadWrap[Y]\n"
    "type MakeRead2[X: Any #read] is {[A: X #read](A): None}\n"
    "type MakeRead3[X: String tag] is {[A: X #read](A): None}\n"
    "type MakeRead5[X: String val] is {[A: X #read](A val): None}\n"
    "type MakeAnyStar[X] is {[A: X #any*](A!): None}\n"
    "type Outer[X] is {(): {[A: X #read](A): None}}\n"
    "type MakeSend[X] is {[A: X #send](A): None}\n"
    "type MakeSendWrap[X] is {[A: Id[X] #send](A): None}\n"
    "type MakeReadViaId[X] is {[A: Id[Id[X]] #read](A): None}\n"
    "type WrapViaId[Y] is MakeReadViaId[Y]\n"
    "type NestedLamAlias[T] is {[V: {[U: T #read](U): U}](V): None}\n";

  std::string ok_src = std::string(alias_decls) +
    "class Good\n"
    "  fun f(\n"
    "    a: MakeRead[String],\n"
    "    b: MakeReadWrap[String],\n"
    "    c: WrapMakeRead[String],\n"
    "    d: WrapMakeReadWrap[String],\n"
    "    e: MakeRead2[String val],\n"
    "    f1: MakeRead3[String tag],\n"
    "    g: MakeRead5[String val],\n"
    "    h: MakeAnyStar[String],\n"
    "    i: Outer[String],\n"
    "    m: MakeSend[Array[this->String ref]],\n"
    "    n: WrapViaId[String],\n"
    "    o: NestedLamAlias[String]) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(ok_src.c_str(), "verify"));

  // MakeRead5[String val] has `A: String #read` (3 permitted caps), so `A val`
  // keeps its explicit conversion rather than canonicalizing away.
  ast_t* g_type = type_of("g");
  ASSERT_NE((void*)NULL, g_type);
  ast_t* g_unfolded = typealias_unfold(g_type);
  ASSERT_NE((void*)NULL, g_unfolded);
  ASSERT_EQ(TK_NOMINAL, ast_id(g_unfolded));
  ast_t* g_def = (ast_t*)ast_data(g_unfolded);
  ASSERT_NE((void*)NULL, g_def);
  ast_t* g_apply = ast_get(g_def, stringtab(opt.strtab, "apply"));
  ASSERT_NE((void*)NULL, g_apply);
  ast_t* g_p0_type = ast_childidx(ast_childidx(ast_childidx(g_apply, 3), 0), 1);
  EXPECT_TRUE(cap_series_has_conversion(g_p0_type));
  ast_free_unattached(g_unfolded);

  const struct { const char* inst; const char* err; } bad_insts[] = {
    {"class B[T: Any #any]\n  fun f(x: MakeRead[T]) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class B[T: Any #any]\n  fun f(x: MakeRead[T ref]) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class B[T: Any #any]\n  fun f(x: MakeRead[Id[T]]) => None\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"class B[T: Any #any]\n  fun f(x: MakeRead[(T | String)]) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class B[T: Any #any]\n  fun f(x: WrapMakeRead[T]) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class B[T: Any #any]\n  fun f(x: WrapMakeReadWrap[T]) => None\n",
      "can't apply a capability set to an alias to a type parameter"},
    {"class B\n  fun f(x: MakeSend[this->String ref]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSend[Id[this->String ref]]) => None\n",
      "constraint contains an arrow type"},
    {"class VCon\nclass B[T: VCon #read]\n"
      "  fun f(x: MakeSend[AliasView[T, String ref]]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSend[box->String ref]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSend[Id[box->String ref]]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSendWrap[Id[box->String ref]]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSend[(this->String ref, U8)]) => None\n",
      "constraint contains a tuple"},
    {"class B\n  fun f(x: MakeSend[((this->String ref, U8) | None)]) => None\n",
      "constraint contains a tuple"},
    {"class B\n  fun f(x: MakeSend[Id[(this->String ref, U8)]]) => None\n",
      "constraint contains a tuple"},
    {"class B\n  fun f(x: MakeReadViaId[this->String ref]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSendWrap[this->String ref]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSendWrap[Id[this->String ref]]) => None\n",
      "constraint contains an arrow type"},
    {"class VCon\nclass B[T: VCon #read]\n"
      "  fun f(x: MakeSendWrap[AliasView[T, String ref]]) => None\n",
      "constraint contains an arrow type"},
    {"class B\n  fun f(x: MakeSendWrap[(this->String ref, U8)]) => None\n",
      "constraint contains a tuple"},
    {"class B\n"
      "  fun f(x: MakeSendWrap[((this->String ref, U8) | None)]) => None\n",
      "constraint contains a tuple"},
    {"class B[T: Any #any]\n  fun f(x: MakeRead[T] val) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"type MakeSendLam[X] is {[A: X #send](A): None}\n"
      "class B[T: Any #any]\n  fun f(x: MakeSendLam[T] val) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"type MakeReadLam[A] is {[T: A #read](): None}\n"
      "class B\n  fun f(x: MakeReadLam[(String, U8)]) => None\n",
      "constraint contains a tuple"},
    {"class B[T: Any #any]\n  fun f(x: Outer[T]) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class B\n  fun f(x: Outer[this->String ref]) => None\n",
      "constraint contains an arrow type"},
    {"class B[T: Any #any]\n  fun f(x: NestedLamAlias[T]) => None\n",
      "can't apply a capability set to type parameter 'T'"},
    {"class B\n  fun f(x: NestedLamAlias[this->String ref]) => None\n",
      "constraint contains an arrow type"},
  };

  for(const auto& c : bad_insts)
  {
    std::string src = std::string(alias_decls) + c.inst;
    SCOPED_TRACE(c.inst);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.err);
  }

  // Tuples inside nominal type arguments in a lambda constraint remain valid,
  // and aliased capability sets resolve as expected (`#send!` -> `#share`,
  // `#any!` -> `#alias`, `#send*!` -> `#send`, `#any*!` -> `#any`).
  const char* alias_capset_valid =
    "class Foo\n"
    "type MakeReadLam[A] is {[T: A #read](): None}\n"
    "type MakeSendBang[X] is {[A: X #send!](A): None}\n"
    "type MakeAnyBang[X] is {[A: X #any!](A): None}\n"
    "type MakeSendStarBang[X] is {[A: X #send*!](A): None}\n"
    "type MakeAnyStarBang[X] is {[A: X #any*!](A): None}\n"
    "primitive OkInst\n"
    "  fun f(y: MakeReadLam[Array[(String, U8)]]) => None\n"
    "  fun g(a: MakeSendBang[String], b: MakeAnyBang[String],\n"
    "    c: MakeSendStarBang[String], d: MakeAnyStarBang[String]) =>\n"
    "    a.apply[String val](\"ok\")\n"
    "    a.apply[String tag](\"ok\")\n"
    "    b.apply[String ref](recover ref String end)\n"
    "    c.apply[String iso](recover iso String end)\n"
    "    d.apply[String trn](recover trn String end)\n"
    "  fun h(r: MakeReadLam[Foo]) =>\n"
    "    r.apply[Foo ref]()\n"
    "    r.apply[Foo val]()\n"
    "    r.apply[Foo box]()\n";

  TearDown();
  SetUp();
  DO(test_compile(alias_capset_valid, "verify"));

  // A viewpoint through an alias (`AliasArrow` is `iso->Foo ref`) is rejected
  // under `#read`.
  const char* alias_arrow_capset_bad =
    "class Foo\n"
    "type AliasArrow is iso->Foo ref\n"
    "type MakeReadLam[A] is {[T: A #read](): None}\n"
    "primitive P\n"
    "  fun f(f1: MakeReadLam[AliasArrow]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(alias_arrow_capset_bad,
    "constraint contains an arrow type");

  const char* alias_bang_bad[] = {
    "class Foo\n"
    "type MakeReadLam[A] is {[T: A #read](): None}\n"
    "primitive P\n"
    "  fun f(r: MakeReadLam[Foo]) =>\n"
    "    r.apply[Foo tag]()\n",
    "type MakeSendBang[X] is {[A: X #send!](A): None}\n"
    "primitive P\n"
    "  fun f(a: MakeSendBang[String]) =>\n"
    "    a.apply[String iso](recover iso String end)\n",
    "type MakeAnyBang[X] is {[A: X #any!](A): None}\n"
    "primitive P\n"
    "  fun f(b: MakeAnyBang[String]) =>\n"
    "    b.apply[String iso](recover iso String end)\n",
    "type MakeSendStarBang[X] is {[A: X #send*!](A): None}\n"
    "primitive P\n"
    "  fun f(c: MakeSendStarBang[String]) =>\n"
    "    c.apply[String ref](recover ref String end)\n",
    "type MakeAnyStarBang[X] is {[A: X #any*!](A): None}\n"
    "primitive P\n"
    "  fun f(d: MakeAnyStarBang[String]) =>\n"
    "    d.apply[String iso^](recover iso String end)\n",
  };

  for(const char* bad : alias_bang_bad)
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad, "type argument is outside its constraint");
  }
}

TEST_F(FlattenTest, ExplicitCapBareAliasDefaultsAndConstraints)
{
  // Overriding an alias's default type argument must not reject the unused
  // default during flatten or verify, and instantiating with a non-bare type
  // accepts the default, while using the default with a bare or bare-admitting
  // argument rejects it.
  const char* with_def_ok =
    "type Fn is @{(U8): U8}\n"
    "type WithDef[X, Y = X ref] is (X, Y)\n"
    "type DefLam[X, Y = {[A: X #read](A): None}] is Y\n"
    "primitive OkDef\n"
    "  fun f(y: WithDef[String], z: DefLam[String]) => None\n";

  DO(test_compile(with_def_ok, "verify"));

  // Overriding the unused bare default also passes flatten (bare type args
  // are rejected later in expr).
  const char* with_def_override_flatten_ok =
    "type Fn is @{(U8): U8}\n"
    "type WithDef[X, Y = X ref] is (X, Y)\n"
    "primitive OkDefOverride\n"
    "  fun f(x: WithDef[Fn, U8]) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(with_def_override_flatten_ok, "flatten"));

  const char* with_def_bad =
    "type Fn is @{(U8): U8}\n"
    "type WithDef[X, Y = X ref] is (X, Y)\n"
    "primitive BadDef\n"
    "  fun f(x: WithDef[Fn]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(with_def_bad, "bare types always have 'val' capability");

  const char* with_def_iso_bang_bad =
    "type Fn is @{(U8): U8}\n"
    "type WithDefIsoBang[X, Y = X iso!] is (X, Y)\n"
    "primitive BadDefIsoBang\n"
    "  fun f(x: WithDefIsoBang[Fn]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(with_def_iso_bang_bad,
    "bare types always have 'val' capability");

  // Forwarding or chaining a `TK_TYPE` default containing `iso!`/`trn!`
  // through another type alias must preserve the pre-alias capability for
  // bare-type rejection while still folding to `tag`/`box` on concrete types.
  const char* wrap_iso_trn_ok =
    "type DefIso[X, Y = X iso!] is Y\n"
    "type DefTrn[X, Y = X trn!] is Y\n"
    "type WrapIso[Z] is DefIso[Z]\n"
    "type WrapTrn[Z] is DefTrn[Z]\n"
    "type OuterIso[Z, W = DefIso[Z]] is W\n"
    "type WrapOptIso[Z] is DefIso[((Z, U8) | None)]\n"
    "type LamIso[Z] is {(Z): DefIso[Z]}\n"
    "type LamTrn[Z] is {(Z): DefTrn[Z]}\n"
    "type LamCon[Z] is {[M: DefIso[Z]](M): None}\n"
    "type DefLamIso[Z, W = {(Z): DefIso[Z]}] is W\n"
    "primitive OkWrapIsoTrn\n"
    "  fun f(a: WrapIso[String], b: WrapTrn[String],\n"
    "    c: OuterIso[String], d: WrapOptIso[String],\n"
    "    e: LamIso[String], g: LamTrn[String],\n"
    "    h: LamCon[String], k: DefLamIso[String]):\n"
    "    (String tag, String box, String tag,\n"
    "      ((String tag, U8 tag) | None tag)) =>\n"
    "    let r1: String tag = e(\"\")\n"
    "    let r2: String box = g(\"\")\n"
    "    h[String tag](\"\")\n"
    "    let r3: String tag = k(\"\")\n"
    "    (a, b, c, d)\n";

  TearDown();
  SetUp();
  DO(test_compile(wrap_iso_trn_ok, "verify"));

  const char* wrap_iso_trn_bad[] = {
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type WrapIso[Z] is DefIso[Z]\n"
    "primitive BadWrapIso\n"
    "  fun f(x: WrapIso[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefTrn[X, Y = X trn!] is Y\n"
    "type WrapTrn[Z] is DefTrn[Z]\n"
    "primitive BadWrapTrn\n"
    "  fun f(x: WrapTrn[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type OuterIso[Z, W = DefIso[Z]] is W\n"
    "primitive BadOuterIso\n"
    "  fun f(x: OuterIso[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type WrapOptIso[Z] is DefIso[((Z, U8) | None)]\n"
    "primitive BadWrapOptIso\n"
    "  fun f(x: WrapOptIso[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type LamIso[Z] is {(Z): DefIso[Z]}\n"
    "primitive BadLamIso\n"
    "  fun f(x: LamIso[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefTrn[X, Y = X trn!] is Y\n"
    "type LamTrn[Z] is {(Z): DefTrn[Z]}\n"
    "primitive BadLamTrn\n"
    "  fun f(x: LamTrn[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type LamCon[Z] is {[M: DefIso[Z]](M): None}\n"
    "primitive BadLamCon\n"
    "  fun f(x: LamCon[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type DefLamIso[Z, W = {(Z): DefIso[Z]}] is W\n"
    "primitive BadDefLamIso\n"
    "  fun f(x: DefLamIso[Fn]) => None\n",
    "type Fn is @{()}\n"
    "type DefIso[X, Y = X iso!] is Y\n"
    "type LamOpt[Z] is {(): DefIso[((Z, U8) | None)]}\n"
    "primitive BadLamOpt\n"
    "  fun f(x: LamOpt[Fn]) => None\n",
  };

  for(const char* bad : wrap_iso_trn_bad)
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();
    TEST_ERRORS_1(bad, "bare types always have 'val' capability");
  }

  const char* with_def_open_bad =
    "type WithDef[X, Y = X ref] is (X, Y)\n"
    "primitive BadDefOpen\n"
    "  fun f[T](x: WithDef[T]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(with_def_open_bad,
    "allows bare types; only 'val' is allowed here");

  const char* def_lam_open_bad =
    "type DefLam[X, Y = {[A: X #read](A): None}] is Y\n"
    "primitive BadDefLamOpen\n"
    "  fun f[T](x: DefLam[T]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(def_lam_open_bad,
    "can't apply a capability set to type parameter 'T'");

  // The constraint of the alias's type parameter Y can apply a capability to X.
  // A bare type argument breaks the constraint of X itself, because no bare
  // type is a subtype of Any.
  const char* con_only_decls =
    "type Fn is @{(U8): U8}\n"
    "type ConOnlyRef[X: Any #any, Y: X ref = String ref] is X\n";

  {
    std::string con_only_ok = std::string(con_only_decls) +
      "primitive OkConOnly\n"
      "  fun f(x: ConOnlyRef[String]) => None\n";

    TearDown();
    SetUp();
    DO(test_compile(con_only_ok.c_str(), "verify"));

    std::string con_only_bare_bad = std::string(con_only_decls) +
      "primitive BadConOnlyBare\n"
      "  fun f(x: ConOnlyRef[Fn]) => None\n";

    const char* errs[] = {"type argument is outside its constraint", NULL};
    TearDown();
    SetUp();
    DO(test_expected_errors(con_only_bare_bad.c_str(), "expr", errs));
  }
}

TEST_F(FlattenTest, ExplicitCapCyclicCapOrModifierConstraintRejected)
{
  const char* decls =
    "type RecIsoOnly[X] is (X iso | Array[RecIsoOnly[X]])\n"
    "type RecBang[X] is (X! | Array[RecBang[X]])\n"
    "type RecWrap[X] is (X | Array[RecWrap[X]])\n"
    "type EphemId[X] is X^\n"
    "type EphemBang[X] is EphemId[X]!\n"
    "type Both[X, Y] is (X | Y)\n";

  const struct { const char* src; size_t own_count; size_t cycle_count; }
    bad_cycles[] = {
    {"class C[A: A val]\n", 1, 1},
    {"class C[A: (A iso & Any #any)]\n", 1, 1},
    {"class C[A: (B val & Any #read), B: A]\n", 1, 2},
    {"class C[A: B val, B: A ref]\n", 2, 2},
    {"class C[A: (RecIsoOnly[A] & Any #any)]\n", 1, 1},
    {"class C[A: A!]\n", 0, 1},
    {"class C[A: (A! & Any #any)]\n", 1, 1},
    {"class C[A: (B! & Any #any), B: A]\n", 1, 2},
    {"class C[A: (RecBang[A] & Any #any)]\n", 1, 1},
    {"class C[A: (RecWrap[A]! & Any #any)]\n", 1, 1},
    {"class C[A: (EphemId[A]! & Any #any*)]\n", 1, 1},
    {"class C[A: (EphemBang[A] & Any #any*)]\n", 1, 1},
    {"class C[A: (Both[String, A!] & Any #any)]\n", 1, 1},
    {"class C[A: (B & C2), B: D, C2: D val, D: A]\n", 2, 4},
  };

  for(const auto& c : bad_cycles)
  {
    std::string src = std::string(decls) + c.src;
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "flatten"));
    EXPECT_EQ(c.cycle_count + c.own_count, errors_get_count(opt.check.errors));

    size_t got_cycle = 0;
    size_t got_own = 0;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      if(strstr(e->msg, "has a cyclic capability or modifier constraint") !=
        NULL)
        got_cycle++;
      else if(strstr(e->msg, "can't appear directly in its own constraint") !=
        NULL)
        got_own++;
    }

    EXPECT_EQ(c.cycle_count, got_cycle);
    EXPECT_EQ(c.own_count, got_own);
  }

  // The error note distinguishes whether the closing reference itself
  // applies a capability/modifier or is a plain reference.
  const char* asym_cycle =
    "class C[A: (B val & Any #read), B: A]\n";

  TearDown();
  SetUp();
  DO(test_error(asym_cycle, "flatten"));
  EXPECT_EQ((size_t)3, errors_get_count(opt.check.errors));
  errormsg_t* e1 = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e1);
  ASSERT_NE((void*)NULL, e1->frame);
  ASSERT_NE((void*)NULL, strstr(e1->frame->msg,
    "reference to 'A' here closes the cycle"));
  ASSERT_NE((void*)NULL, e1->next);
  ASSERT_NE((void*)NULL, e1->next->frame);
  ASSERT_NE((void*)NULL, strstr(e1->next->frame->msg,
    "capability or modifier applied to 'B' here closes the cycle"));

  // An alias-wrapped arrow with a capability in a cyclic constraint is
  // rejected for both the cyclic capability and the forbidden arrow rather
  // than looping.
  const char* alias_arrow_cycle =
    "type BoxOf[X] is box->X\n"
    "class C[A: BoxOf[A] val]\n";

  TearDown();
  SetUp();
  const char* alias_arrow_errs[] = {
    "has a cyclic capability or modifier constraint",
    "constraint contains an arrow type",
    NULL
  };
  DO(test_expected_errors(alias_arrow_cycle, "flatten", alias_arrow_errs));

  // F-bounded and unmodified cycles remain valid.
  const char* valid_src =
    "interface Cmp[T]\n"
    "  fun box lt(other: T): Bool\n"
    "class F1[A: Cmp[A val] val]\n"
    "class F2[A: Cmp[A!]]\n"
    "class Unmod[A: B, B: A]\n";

  TearDown();
  SetUp();
  DO(test_compile(valid_src, "verify"));
}

TEST_F(FlattenTest, AliasNominalTypeArgViewpointsAndGuardCapsetHint)
{
  // Nominal type-argument arrows inside a type alias (including with written
  // caps, nested RHS arrows, and default type arguments) compile and check
  // bare types at use sites.
  const char* valid_views =
    "class Foo\n"
    "class C[A: Any ref, B: #any*]\n"
    "  new create() => None\n"
    "type ViewRhs[A: Any ref, T: #any*] is C[A, T->A ref]\n"
    "type ViewDef[A: Any ref, T: #any*, U = C[A, T->A]] is U\n"
    "type ViewLhs[A: Any ref, T: #any*] is C[A, T iso^->A]\n"
    "type RefNested[A: Any ref, T: #any*] is C[A, ref->(T->A ref)]\n"
    "type ViewDefLhs[A: Any ref, T: #any*, U = C[A, T iso^->A]] is U\n"
    "type Fn is @{()}\n"
    "primitive P\n"
    "  fun f[A: Any ref, B: #any*](x: ViewDefLhs[Foo, B, Foo]) =>\n"
    "    let a: ViewRhs[A, Foo iso^] = ViewRhs[A, Foo iso^]\n"
    "    let b: ViewDef[A, Foo iso^] = ViewDef[A, Foo iso^]\n"
    "    let c: ViewLhs[A, Foo] = ViewLhs[A, Foo]\n"
    "    let d: RefNested[A, Foo iso^] = RefNested[A, Foo iso^]\n";

  DO(test_compile(valid_views, "verify"));

  const char* override_bare_default =
    "class Foo\n"
    "class C[A: Any ref, B: #any*]\n"
    "type ViewDefLhs[A: Any ref, T: #any*, U = C[A, T iso^->A]] is U\n"
    "type Fn is @{()}\n"
    "primitive P\n"
    "  fun f(x: ViewDefLhs[Foo, Fn, Foo]) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(override_bare_default, "flatten"));

  // Nominal type-argument arrows with written caps (in alias bodies, default
  // type arguments, and lifted lambda interfaces) reject bare types at use
  // sites.
  const char* bare_rhs_err =
    "class Foo\n"
    "class C[A: Any #any, B: #any*]\n"
    "type ViewRhs[A: Any #any, T: #any*] is C[A, T->A ref]\n"
    "type Fn is @{()}\n"
    "primitive P\n"
    "  fun f(x: ViewRhs[Fn, Foo iso^]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bare_rhs_err,
    "can't apply capability 'ref' to a bare type; bare types always have "
    "'val' capability");

  const char* bare_typeparam_err =
    "class Foo\n"
    "class C[A: #any, B: #any*]\n"
    "type ViewRhs[A: #any, T: #any*] is C[A, T->A ref]\n"
    "primitive P\n"
    "  fun f[B: #any](x: ViewRhs[B, Foo iso^]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bare_typeparam_err,
    "can't apply capability 'ref' to type parameter 'B' because its "
    "constraint allows bare types; only 'val' is allowed here");

  // No bare type is a pointer, so a type parameter with a pointer constraint
  // takes the written capability.
  const char* pointer_lhs =
    "class Foo\n"
    "class C[A: Any #any, B: #any*]\n"
    "type ViewLhs[A: Any #any, T: Pointer[None] #any] is C[A, T iso^->A]\n"
    "type ViewDefLhs[A: Any ref, T: Pointer[None] #any,\n"
    "  U = C[A, T iso^->A]] is U\n"
    "type LamViewLhs[A: Any #any, T: Pointer[None] #any] is\n"
    "  {(C[A, T iso^->A])}\n"
    "primitive P\n"
    "  fun f[B: Pointer[None] #any](\n"
    "    x: ViewLhs[Foo, B], y: ViewDefLhs[Foo, B],\n"
    "    z: LamViewLhs[Foo, B]) => None\n";

  TearDown();
  SetUp();
  DO(test_compile(pointer_lhs, "verify"));

  const char* lam_bare_fn_err =
    "class Foo\n"
    "class C[A: #any, B: #any*]\n"
    "type LamViewRhs[A: #any, T: Foo iso] is\n"
    "  {(C[T->A ref, T])}\n"
    "type Fn is @{()}\n"
    "primitive P\n"
    "  fun f(x: LamViewRhs[Fn, Foo iso]) => None\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(lam_bare_fn_err,
    "can't apply capability 'ref' to a bare type; bare types always have "
    "'val' capability");

  // A capability set on a type-parameter alias in a modified-subject iftype
  // expression uses the constraint-position hint, not the declaration hint.
  const char* guard_hint_src =
    "type Id[X] is X\n"
    "class G[A: Any #any, B: Any #any]\n"
    "  fun f() =>\n"
    "    iftype A! <: Id[B] #read then None end\n";

  TearDown();
  SetUp();
  DO(test_error(guard_hint_src, "flatten"));
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, err);
  ASSERT_NE((void*)NULL, strstr(err->msg,
    "can't apply a capability set to an alias to a type parameter"));
  bool found_hint = false;

  for(errormsg_t* f = err->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "write 'B', or '(B & #read)'") != NULL)
      found_hint = true;
  }

  EXPECT_TRUE(found_hint);
}
