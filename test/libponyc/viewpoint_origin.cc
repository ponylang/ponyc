#include <gtest/gtest.h>
#include <platform.h>
#include <ast/error.h>
#include <codegen/genname.h>
#include <pass/flatten.h>
#include <pkg/program.h>
#include <type/alias.h>
#include <type/assemble.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/lookup.h>
#include <type/reify.h>
#include <type/subtype.h>
#include <type/typealias.h>
#include <type/union_fold.h>
#include <type/viewpoint.h>

#include "util.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))
#define TEST_ERRORS_1(src, err) \
  do { \
    const char* _errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "verify", _errs)); \
  } while(0)

#define TAG_VIEW "a tag can't be a viewpoint"
#define NOT_A_VIEWPOINT \
  "only 'this', refcaps, and type parameters can be viewpoints"
#define NOT_CONCRETE \
  "can't be a viewpoint, because it isn't always one concrete type"
#define CAN_BE_TAG "can't be a viewpoint, because it can be a tag"

// Which types can be on the left side of a viewpoint. The left side has to be
// one concrete type, or only a capability, and something has to be readable
// through it.
class ViewpointOriginTest : public PassTest
{
protected:
  // The kind of type that a value of the type of `name` has once redundant
  // members are left out.
  token_id folded_id(const char* name)
  {
    ast_t* type = type_of(name);
    ast_t* folded = fold_as_value(type, NULL, &opt);
    token_id id = ast_id(folded);

    if(folded != type)
      ast_free_unattached(folded);

    return id;
  }

  // Check that `src` fails with exactly these errors, in this order, each on
  // the given line.
  void expect_errors_at(const char* src,
    std::vector<std::pair<size_t, const char*>> expected)
  {
    std::vector<const char*> messages;

    for(auto& e : expected)
      messages.push_back(e.second);

    messages.push_back(NULL);
    DO(test_expected_errors(src, "expr", messages.data()));

    errormsg_t* e = errors_get_first(opt.check.errors);

    for(auto& x : expected)
    {
      ASSERT_NE((void*)NULL, e);
      EXPECT_EQ(x.first, e->line) << x.second;
      e = e->next;
    }
  }

  static ast_t* make_arrow(ast_t* pos, ast_t* l, ast_t* r)
  {
    ast_t* a = ast_from(pos, TK_ARROW);
    ast_append(a, l);
    ast_append(a, r);
    return a;
  }
};

TEST_F(ViewpointOriginTest, WrittenTagRejected)
{
  // Nothing can be read through a tag, so a written `tag->` is rejected
  // wherever a type can be.
  const char* src =
    "use @send[None](x: tag->Inner)\n"
    "class Inner\n"
    "class Box[A: #any*]\n"
    "type InAlias is Box[tag->Inner]\n"
    "type OfParam[X: Any #any] is Box[tag->X]\n"
    "primitive P\n"
    "  fun param(x: tag->Inner val) => None\n"
    "  fun result(): (tag->Inner | None) => None\n"
    "  fun g[A: #any*]() => None\n"
    "  fun argument() =>\n"
    "    g[tag->Inner]()\n"
    "  fun local() =>\n"
    "    let x: (tag->Inner | None) = None\n"
    "  fun lambda(f: {(tag->Inner)}) => None\n"
    "  fun bare(f: @{(tag->Inner)}) => None";

  DO(expect_errors_at(src, {
    {1, TAG_VIEW},
    {4, TAG_VIEW},
    {5, TAG_VIEW},
    {7, TAG_VIEW},
    {8, TAG_VIEW},
    {11, TAG_VIEW},
    {13, TAG_VIEW},
    {14, TAG_VIEW},
    {15, TAG_VIEW}}));
}

TEST_F(ViewpointOriginTest, WrittenTagInObjectLiteralRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun g(x: tag->Inner) => None\n"
    "    end";

  DO(expect_errors_at(src, {
    {5, TAG_VIEW}}));
}

TEST_F(ViewpointOriginTest, TypeParamWithoutConcreteTypeRejected)
{
  // A type parameter is always one concrete type only if its declared
  // constraint has a constructor or names a concrete type.
  const char* src =
    "trait Named\n"
    "  fun name(): U8\n"
    "class Inner\n"
    "class Other\n"
    "class All[A]\n"
    "  fun f(x: A->Inner) => None\n"
    "class AnyRead[A: Any #read]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfTrait[A: Named #read]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfUnion[A: (Inner ref | Other val)]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfOneClass[A: (Inner ref | Inner val)]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfParam[A: Any #read, B: A]\n"
    "  fun f(x: B->Inner) => None\n"
    "class InField[A: Any #read]\n"
    "  var x: (A->Inner | None) = None\n"
    "class InDefault[A: Any #read, B: Any #any = A->Inner]\n"
    "interface NoBody[A: Any #read]\n"
    "  fun f(x: A->Inner)";

  DO(expect_errors_at(src, {
    {6, "'A' " NOT_CONCRETE},
    {8, "'A' " NOT_CONCRETE},
    {10, "'A' " NOT_CONCRETE},
    {12, "'A' " NOT_CONCRETE},
    {14, "'A' " NOT_CONCRETE},
    {16, "'B' " NOT_CONCRETE},
    {18, "'A' " NOT_CONCRETE},
    {19, "'A' " NOT_CONCRETE},
    {21, "'A' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, TypeParamWithConcreteTypeCompiles)
{
  const char* src =
    "trait Named\n"
    "  fun name(): U8\n"
    "trait Makeable\n"
    "  new create()\n"
    "class Inner\n"
    "class OfClass[A: Inner #read]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfIso[A: Inner iso]\n"
    "  fun f(x: A->Inner) => None\n"
    "  fun g(x: A^->Inner) => None\n"
    "class OfTrait[A: Makeable #read]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfBoth[A: (Named #read & Makeable #read)]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfParam[A: Inner #read, B: A]\n"
    "  fun f(x: B->Inner) => None\n"
    "  fun g(x: A->B->Inner) => None\n"
    "class RightSide[A]\n"
    "  fun f(x: this->A) => None\n"
    "  fun g(x: box->A) => None";

  TEST_COMPILE(src);
}

TEST_F(ViewpointOriginTest, TypeParamThatCanBeTagRejected)
{
  const char* src =
    "class Inner\n"
    "class OfAny[A: Inner #any]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfSend[A: Inner #send]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfAlias[A: Inner #alias]\n"
    "  fun f(x: A->Inner) => None\n"
    "class OfTag[A: Inner tag]\n"
    "  fun f(x: A->Inner) => None";

  DO(expect_errors_at(src, {
    {3, CAN_BE_TAG},
    {5, CAN_BE_TAG},
    {7, CAN_BE_TAG},
    {9, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, TypeArgumentInAliasBodyRejected)
{
  // The bad type argument is in the body of the recursive alias. It gets to the
  // viewpoint after the recursion has passed it on.
  for(const char* bad : {"S tag", "(U8, U8)", "(S ref | S val)"})
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class S\n"
      "type Two[A: Any #any, B: Any #any] is\n"
      "  (None | (A->S ref, Array[Two[B, ") + bad + "]]))\n"
      "type Three[A: Any #any, B: Any #any, C: Any #any] is\n"
      "  (None | (A->S ref, Array[Three[B, C, " + bad + "]]))\n"
      "type Good[A: Any #any, B: Any #any, C: Any #any] is\n"
      "  (None | (A->S ref, Array[Good[B, C, S val]]))\n"
      "primitive P\n"
      "  fun good(x: Good[S, S, S]) => None\n"
      "  fun two(x: Two[S, S]) => None\n"
      "  fun three(x: Three[S, S, S]) => None";

    DO(expect_errors_at(src.c_str(), {
      {10, "can't be a viewpoint"},
      {11, "can't be a viewpoint"}}));
  }
}

TEST_F(ViewpointOriginTest, TypeArgumentsRotatedByAliasRejected)
{
  // The recursion swaps A and B, and rotates the others. The box and the iso
  // are together in the viewpoint, which makes it a tag, only after more steps
  // than the alias has type parameters.
  const char* src =
    "class S\n"
    "type View[X: Any #any] is X->S ref\n"
    "type Turn[A: S #read, B: S #read, P: Any #any, Q: Any #any,\n"
    "  R: Any #any, T: Any #any, U: Any #any] is\n"
    "  (None | (View[A->P], Array[Turn[B, A, Q, R, T, U, P]]))\n"
    "primitive Uses\n"
    "  fun good(x: Turn[S, S box, S, S, S, S, S]) => None\n"
    "  fun bad(x: Turn[S, S box, S, S, S, S, S iso]) => None";

  DO(expect_errors_at(src, {
    {8, "S tag " CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, TypeArgumentsRotatedByConstraintRejected)
{
  // The constraint of Z rotates five type parameters and the other six. The box
  // and the iso are together in the viewpoint only after 29 steps.
  const char* src =
    "class S\n"
    "interface Q[X: Any #any]\n"
    "type View[X: Any #any] is X->S ref\n"
    "type Turn[A: S #read, B: S #read, C: S #read, D: S #read, E: S #read,\n"
    "  F: Any #any, G: Any #any, H: Any #any, I: Any #any, J: Any #any,\n"
    "  K: Any #any,\n"
    "  Z: Q[Turn[B, C, D, E, A, G, H, I, J, K, F]] #any = None]\n"
    "  is View[A->F]\n"
    "primitive P\n"
    "  fun good(x: Turn[S, S, S, S, S box, S, S, S, S, S, S]) => None\n"
    "  fun bad(x: Turn[S, S, S, S, S box, S, S, S, S, S, S iso]) => None";

  DO(expect_errors_at(src, {
    {11, "S tag " CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, UnionInRecursiveAliasRejected)
{
  // `(A | S)` is one type when A is S. The recursion gives A another class in
  // Constraint, and another type argument of the same class in Body.
  const char* src =
    "class S\n"
    "class T\n"
    "class L[X: Any #any]\n"
    "interface Q[X: Any #any]\n"
    "type View[X: Any #any] is X->S ref\n"
    "type Constraint[A: Any #any, B: Any #any,\n"
    "  Z: Q[Constraint[B, T]] #any = None] is View[(A | S)]\n"
    "type Body[A: Any #any, B: Any #any] is\n"
    "  (None | (View[(A | L[U8])], Array[Body[B, L[U16]]]))\n"
    "type Good[A: Any #any, B: Any #any] is\n"
    "  (None | (View[(A | L[U8])], Array[Good[B, L[U8]]]))\n"
    "primitive P\n"
    "  fun good(x: Good[L[U8], L[U8]]) => None\n"
    "  fun constraint(x: Constraint[S, S]) => None\n"
    "  fun body(x: Body[L[U8], L[U8]]) => None";

  DO(expect_errors_at(src, {
    {14, "(T ref | S ref) " NOT_CONCRETE},
    {15, "(L[U16 val] ref | L[U8 val] ref) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasRejectedBeforeAndAfterItsDefinition)
{
  // `val->S ref` is an `S val`, but the viewpoint still has to be valid.
  const char* use =
    "primitive P\n"
    "  fun good(x: Snapshot[U8]) => None\n"
    "  fun bad(x: Snapshot[(U8 | String)]) => None\n";
  const char* definition =
    "class S\n"
    "type Snapshot[T: Any val] is Array[T->S ref]\n";

  DO(expect_errors_at((std::string(use) + definition).c_str(), {
    {3, "(U8 val | String val) " NOT_CONCRETE}}));
  TearDown();
  SetUp();
  DO(expect_errors_at((std::string(definition) + use).c_str(), {
    {5, "(U8 val | String val) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, UnusedViewpointInAliasRejected)
{
  // Drop doesn't use its second type argument. The viewpoint there is checked,
  // whether or not View has another one.
  const char* src =
    "class S\n"
    "class T\n"
    "class Box[X: Any #any]\n"
    "type Drop[X: Any #any, Z: Any #any] is X\n"
    "type One[Y: Any #read] is Drop[Y, Box[Y->S ref]]\n"
    "type Two[Y: Any #read] is (One[Y] | Box[Y->S ref])\n"
    "primitive P\n"
    "  fun good(x: One[S]) => None\n"
    "  fun one(x: One[(S | T)]) => None\n"
    "  fun two(x: Two[(S | T)]) => None";

  DO(expect_errors_at(src, {
    {9, "(S ref | T ref) " NOT_CONCRETE},
    {10, "(S ref | T ref) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasedUnionInConstraintRejected)
{
  // A `trn!` is a box, so `(T trn | T box)!` is one type and `(T trn | U box)!`
  // is two. The constraint uses View with each of them.
  for(const char* views : {"(View[Y], View[Z])", "(View[Z], View[Y])"})
  {
    SCOPED_TRACE(views);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class S\n"
      "class T\n"
      "class U\n"
      "class Box[X: Any #any]\n"
      "type View[X: Any #any] is Box[X!->S ref]\n"
      "type V[Y: Any #any, Z: Any #any,\n"
      "  P: Box[") + views + "] #any] is Box[P]\n"
      "type Views is (Box[S box], Box[S box])\n"
      "primitive Uses\n"
      "  fun f(x: V[(T trn | T box), (T trn | U box), Box[Views]]) => None";

    DO(expect_errors_at(src.c_str(), {
      {10, "(T trn! | U box) " NOT_CONCRETE}}));
  }
}

TEST_F(ViewpointOriginTest, AliasWithTwoGrowingConstraintsCompiles)
{
  // Each step through the constraint gives two references with larger type
  // arguments. The check must not follow all of them.
  std::string params;
  std::string same;
  std::string args;

  for(int i = 0; i < 24; i++)
  {
    std::string name = "P" + std::to_string(i);
    params += name + ": Any #any, ";
    same += (i > 0) ? (", " + name) : "";
    args += (i > 0) ? ", String" : "String";
  }

  std::string src =
    "class L[A: Any #any]\n"
    "class M[A: Any #any]\n"
    "interface Q[A: Any #any, B: Any #any]\n"
    "type R[" + params + "\n"
    "  Z: Q[R[L[P0]" + same + "], R[M[P0]" + same + "]] #any = None] is\n"
    "  P0->String ref\n"
    "primitive P\n"
    "  fun f(x: R[" + args + "]) => None";

  TEST_COMPILE(src.c_str());
}

TEST_F(ViewpointOriginTest, TypeArgumentChangedByAliasRejected)
{
  // The alias changes its type argument to one that can't be a viewpoint: an
  // `iso!` is a tag.
  const char* src =
    "class S\n"
    "interface Q[X: Any #any]\n"
    "type Alias[A: Any #any] is (None | (A->S ref, Array[Alias[A!]]))\n"
    "type Tuple[A: Any #any, Z: Q[Tuple[(A, U8)]] #any = None] is A->S ref\n"
    "type Union[A: Any #any, Z: Q[Union[(A | None)]] #any = None] is A->S ref\n"
    "primitive P\n"
    "  fun good(x: Alias[S]) => None\n"
    "  fun alias(x: Alias[S iso]) => None\n"
    "  fun tuple(x: Tuple[S]) => None\n"
    "  fun union(x: Union[S]) => None";

  DO(expect_errors_at(src, {
    {8, CAN_BE_TAG},
    {9, "(S ref, U8 val) " NOT_CONCRETE},
    {10, "(S ref | None val) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, InvalidConstraintReportedOnce)
{
  // The constraint is the only error. The viewpoint isn't reported too.
  const char* src =
    "class Inner\n"
    "class C[A: (Inner, Inner)]\n"
    "  fun f(x: A->Inner) => None";

  DO(expect_errors_at(src, {
    {2, "tuple types can't be used as type constraints"}}));

  TearDown();
  SetUp();

  const char* alias_src =
    "interface Other\n"
    "class Inner\n"
    "type View[X: Any #any] is X->Inner\n"
    "primitive P\n"
    "  fun f[A: (Other ref & Inner val)](x: View[A]) => None";

  DO(expect_errors_at(alias_src, {
    {5, "type parameter constraint has no valid capability"}}));
}

TEST_F(ViewpointOriginTest, NarrowedToReadableCompiles)
{
  // An iftype can rule out `tag`.
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[A: Inner #any]() =>\n"
    "    iftype A <: Inner #read then\n"
    "      let x: (A->Inner | None) = None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointOriginTest, NarrowedToConcreteRejected)
{
  // An iftype can't make a type parameter one concrete type: only the declared
  // constraint does.
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[A: Any #read]() =>\n"
    "    iftype A <: Inner #read then\n"
    "      let x: (A->Inner | None) = None\n"
    "    end";

  DO(expect_errors_at(src, {
    {5, "'A' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, TagOutsideNarrowingRejected)
{
  // The narrowing ends with the branch.
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[A: Inner #any]() =>\n"
    "    iftype A <: Inner #read then\n"
    "      let x: (A->Inner | None) = None\n"
    "    else\n"
    "      let y: (A->Inner | None) = None\n"
    "    end";

  DO(expect_errors_at(src, {
    {7, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, WrittenViewpointOnLeftRejected)
{
  // The left side is checked as written. With `B` a `ref`, `B->A` is only `A`,
  // and that is still two viewpoints.
  const char* src =
    "class Inner\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun direct[A: Inner #read, B: Inner ref](x: ((B->A)->A)) => None\n"
    "  fun alias[A: Inner #read, B: Inner ref](x: Id[B->A]->A) => None\n"
    "  fun narrowed[A: Inner #read, B: Inner #read]() =>\n"
    "    iftype B <: Inner ref then\n"
    "      let x: ((B->A)->(A | None)) = None\n"
    "    end";

  DO(expect_errors_at(src, {
    {4, NOT_A_VIEWPOINT},
    {5, NOT_A_VIEWPOINT},
    {8, NOT_A_VIEWPOINT}}));
}

TEST_F(ViewpointOriginTest, AliasOfTypeParamOnLeftRejected)
{
  const char* src =
    "class Inner\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun good[A: Inner #read](x: Id[A]->Inner) => None\n"
    "  fun bad[A: Any #read](x: Id[A]->Inner) => None";

  DO(expect_errors_at(src, {
    {5, "Id[A #read] " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasArgumentsRejected)
{
  // A viewpoint in an alias is checked with the type arguments of each use.
  const char* src =
    "trait Named\n"
    "trait Aged\n"
    "class Inner\n"
    "class Other\n"
    "type View[X: Any #any] is X->Inner\n"
    "primitive P\n"
    "  fun tag_arg(x: View[Inner tag]) => None\n"
    "  fun trait_arg(x: View[Named]) => None\n"
    "  fun union_arg(x: View[(Inner | Other)]) => None\n"
    "  fun caps_arg(x: View[(Inner ref | Inner val)]) => None\n"
    "  fun isect_arg(x: View[(Named & Aged)]) => None\n"
    "  fun param_arg[A: Any #read](x: View[A]) => None\n"
    "  fun can_be_tag[A: Inner #any](x: View[A]) => None\n"
    "  fun view_arg[A: Inner #read](x: View[A->Named]) => None\n"
    "  fun left_of_arg[A: Any #read](x: View[A->Inner]) => None\n"
    "  fun tag_view_arg[A: Inner #read](x: View[A->Inner tag]) => None";

  DO(expect_errors_at(src, {
    {7, "Inner tag " CAN_BE_TAG},
    {8, "Named ref " NOT_CONCRETE},
    {9, "(Inner ref | Other ref) " NOT_CONCRETE},
    {10, "(Inner ref | Inner val) " NOT_CONCRETE},
    {11, "(Named ref & Aged ref) " NOT_CONCRETE},
    {12, "'A' " NOT_CONCRETE},
    {13, "A #any " CAN_BE_TAG},
    {14, "A #read->Named ref " NOT_CONCRETE},
    {15, "'A' " NOT_CONCRETE},
    {16, CAN_BE_TAG}}));
  DO(check_nth_info(0, 0, "the alias uses it as a viewpoint here", 5, 28));
  DO(check_nth_info(5, 0, "this type parameter's constraint isn't "
    "constructable: it must be one concrete type, an interface or trait with a "
    "constructor, a type parameter with such a constraint, or an intersection "
    "with one of these; a union doesn't count, and neither does narrowing",
    12, 17));
  DO(check_nth_info(5, 1, "the alias uses it as a viewpoint here", 5, 28));
}

TEST_F(ViewpointOriginTest, AliasTupleArgumentRejected)
{
  // A tuple has no capability to read through (#7869).
  const char* src =
    "class Inner\n"
    "type View[X] is X->Inner\n"
    "primitive P\n"
    "  fun f(x: View[(Inner, Inner)]) => None";

  DO(expect_errors_at(src, {
    {4, "(Inner ref, Inner ref) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasArgumentsThatCanBeViewpointsCompiles)
{
  const char* src =
    "class Inner\n"
    "type View[X: Any #any] is X->Inner\n"
    "class C\n"
    "  fun this_arg(x: View[this->Inner]) => None\n"
    "primitive P\n"
    "  fun class_arg(x: View[Inner]) => None\n"
    "  fun same_members(x: View[(Inner val | Inner val)]) => None\n"
    "  fun param_arg[A: Inner #read](x: View[A]) => None\n"
    "  fun view_arg[A: Inner #read](x: View[A->Inner]) => None\n"
    "  fun narrowed[A: Inner #any]() =>\n"
    "    iftype A <: Inner #read then\n"
    "      let x: (View[A] | None) = None\n"
    "    end\n"
    "  fun narrowed_union[A: Inner #read]() =>\n"
    "    iftype A <: Inner val then\n"
    "      let x: (View[(A | Inner val)] | None) = None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointOriginTest, AliasInAliasRejected)
{
  // The viewpoint can be anywhere in the alias's body, or in the body of an
  // alias that it names.
  const char* src =
    "class Inner\n"
    "class Box[A: #any*]\n"
    "type View[X: Any #any] is X->Inner\n"
    "type Outer[X: Any #any] is View[X]\n"
    "type Member[X: Any #any] is (View[X] | None)\n"
    "type Boxed[X: Any #any] is Box[X->Inner]\n"
    "type Loop[X: Any #any] is (None | Box[Loop[X]] | X->Inner)\n"
    "primitive P\n"
    "  fun good(a: Outer[Inner], b: Member[Inner]) => None\n"
    "  fun also_good(a: Boxed[Inner], b: Loop[Inner]) => None\n"
    "  fun outer(x: Outer[Inner tag]) => None\n"
    "  fun member(x: Member[Inner tag]) => None\n"
    "  fun boxed(x: Boxed[Inner tag]) => None\n"
    "  fun loop(x: Loop[Inner tag]) => None";

  DO(expect_errors_at(src, {
    {11, CAN_BE_TAG},
    {12, CAN_BE_TAG},
    {13, CAN_BE_TAG},
    {14, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, AliasAsReceiverRejected)
{
  // An alias named in an expression is checked too.
  const char* src =
    "trait Named\n"
    "class Inner\n"
    "  fun @bare() => None\n"
    "type View[X: Any #any] is X->Inner\n"
    "primitive P\n"
    "  fun good() => View[Inner].create()\n"
    "  fun constructor[A: Named #read]() => View[A].create()\n"
    "  fun tag_arg() => View[Inner tag].create()\n"
    "  fun bare_method[A: Named #read]() => View[A].bare()";

  DO(expect_errors_at(src, {
    {7, "'A' " NOT_CONCRETE},
    {8, "Inner tag " CAN_BE_TAG},
    {9, "'A' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasOfConstrainedViewCompiles)
{
  // With a tag for `X`, `X->Inner` gives no type to compare with the constraint
  // of `Source`. A use of `Of` with a tag is an error, so the body is valid.
  const char* src =
    "class Inner\n"
    "trait Source[Y: Any #any]\n"
    "trait Linked[A: Any #any, B: A]\n"
    "trait Boxed[Z: Box[Inner val]]\n"
    "trait BoxedParam[B: Inner val, Z: Box[B]]\n"
    "class Box[A: #any*]\n"
    "type Of[X: Any #any] is Source[X->Inner]\n"
    "type OfLinked[X: Any #share, Y: Any #share] is\n"
    "  Linked[X->Inner, Y->Inner]\n"
    "type OfBox[X: Any #any] is Boxed[Box[X->Inner val]]\n"
    "type OfParam[X: Any #any, B: Inner val] is BoxedParam[B, Box[X->B]]\n"
    "primitive P\n"
    "  fun f(x: Of[Inner], y: OfBox[Inner]) => None\n"
    "  fun g(x: OfParam[Inner, Inner val]) => None\n"
    "  fun h(x: OfLinked[Inner val, Inner val]) => None";

  TEST_COMPILE(src);
}

TEST_F(ViewpointOriginTest, FarTypeArgumentOfGrowingAliasRejected)
{
  // The constraint of `G` leads to larger type arguments each time. The tag
  // gets to the viewpoint in two steps, through the body.
  for(const char* bad : {"S tag", "(U8, U8)"})
  {
    SCOPED_TRACE(bad);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class S\n"
      "interface Z[X: Any #any]\n"
      "type R[A: Any #any, B: Any #any, C: Any #any,\n"
      "  G: Z[R[A, B, C, Array[G]]] #any] is\n"
      "  (A->S val | None | Array[R[B, C, S ref, U8]])\n"
      "primitive P\n"
      "  fun f(x: R[S ref, S ref, ") + bad + ", U8]) => None";

    DO(expect_errors_at(src.c_str(), {
      {7, "can't be a viewpoint"}}));
  }
}

TEST_F(ViewpointOriginTest, FarTypeArgumentOfRecursiveAliasRejected)
{
  // Both references lead to the tag, and one of them takes more steps.
  const char* src =
    "class S\n"
    "type R[A: Any #any, B: Any #any, C: Any #any, D: Any #any,\n"
    "  E: Any #any] is\n"
    "  (A->S val | None | Array[R[E, A, B, C, D]] | Array[R[B, C, D, E, A]])\n"
    "primitive P\n"
    "  fun good(x: R[S, S, S, S, S val]) => None\n"
    "  fun bad(x: R[S, S, S tag, S, S]) => None";

  DO(expect_errors_at(src, {
    {7, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, AliasOfViewForConstructableParameter)
{
  // `Mk` needs one concrete type. Whether `X->Inner` is one depends on the type
  // argument, so that is checked at each use.
  const char* src =
    "class Inner\n"
    "class Mk[A: Inner #read]\n"
    "type V[X: Any #read] is Mk[X->Inner]\n"
    "type W[X: Any #read, Y: Mk[X->Inner] #any] is (Y | X->Inner)\n"
    "primitive P\n"
    "  fun good(x: V[String], y: W[String, Mk[Inner val]]) => None\n"
    "  fun open[T: Any #read](x: V[T]) => None\n"
    "  fun several(x: V[(String | Inner val)]) => None";

  DO(expect_errors_at(src, {
    {7, NOT_CONCRETE},
    {8, NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasOfConstrainedViewWithTagRejected)
{
  const char* src =
    "class Inner\n"
    "trait Source[Y: Any #any]\n"
    "type Of[X: Any #any] is Source[X->Inner]\n"
    "primitive P\n"
    "  fun f(x: Of[Inner tag]) => None";

  DO(expect_errors_at(src, {
    {5, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, AliasOfViewOutsideConstraintRejected)
{
  // The type arguments that `Of` can take still have to fit.
  const char* src =
    "class Inner\n"
    "trait Source[Y: Any val]\n"
    "type Of[X: Any #any] is Source[X->Inner]\n"
    "class Other\n"
    "trait Linked[A: Any #any, B: A]\n"
    "type OfLinked[X: Any #share, Y: Any #share] is\n"
    "  Linked[X->Inner, Y->Other]";

  DO(expect_errors_at(src, {
    {3, "type argument is outside its constraint"},
    {7, "type argument is outside its constraint"}}));
}

TEST_F(ViewpointOriginTest, FieldReadRejected)
{
  // A field read is a viewpoint with the receiver on the left side.
  const char* src =
    "class Inner\n"
    "class Holder\n"
    "  let inner: Inner = Inner\n"
    "type Id[A] is A\n"
    "primitive P\n"
    "  fun good[A: Holder #read](x: A): A->Inner => x.inner\n"
    "  fun bad[A](x: A) =>\n"
    "    iftype A <: Holder #read then\n"
    "      x.inner\n"
    "    end\n"
    "  fun bad_alias[A](x: Id[A]) =>\n"
    "    iftype A <: Holder #read then\n"
    "      x.inner\n"
    "    end\n"
    "class C[A]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "  fun f() =>\n"
    "    iftype A <: Holder #read then\n"
    "      a.inner\n"
    "    end\n"
    "  fun g[B: (Holder val | Holder val)](x: B) => x.inner";

  DO(expect_errors_at(src, {
    {9, "can't read a field through type parameter 'A'"},
    {13, "can't read a field through type parameter 'A'"},
    {20, "can't read a field through type parameter 'A'"},
    {22, "can't read a field through type parameter 'B'"}}));
}

TEST_F(ViewpointOriginTest, MethodCallThroughOpenReceiverCompiles)
{
  // A `fun box` call isn't a viewpoint that the program wrote.
  const char* src =
    "trait Named\n"
    "  fun name(): U8\n"
    "class Named1 is Named\n"
    "  fun name(): U8 => 1\n"
    "class C[A: Named #read]\n"
    "  let named: A\n"
    "  new create(a: A) => named = a\n"
    "  fun f(): U8 => named.name()\n"
    "actor Main\n"
    "  new create(env: Env) => C[Named1](Named1).f()";

  DO(test_compile(src, "ir"));
}

TEST_F(ViewpointOriginTest, ThisViewInLambdaTypeCompiles)
{
  // A lambda type that names `this->` has the receiver as a type parameter.
  // That has to be a type that can be a viewpoint.
  const char* src =
    "class Inner\n"
    "class C[A: Any #any]\n"
    "  fun param(f: {(this->Inner)}) => None\n"
    "  fun result(f: {(): this->A}) => None\n"
    "  fun literal(x: this->Inner) =>\n"
    "    let f = {(y: this->Inner) => None}\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(ViewpointOriginTest, TypeParamOfLambdaLiteralRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let g = {[A: Any #read](x: (A->Inner | None)) => None}";

  DO(expect_errors_at(src, {
    {4, "'A' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, TypeParamOfLambdaTypeRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun good(f: {[A: Inner #read](A->Inner)}) => None\n"
    "  fun bad(f: {[A: Any #read](A->Inner)}) => None";

  DO(expect_errors_at(src, {
    {4, "'A' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, TagThroughInterfaceRejected)
{
  // The interface hides that C becomes the left side of a viewpoint, so the
  // check has to be at the declaration of inner (#7957).
  const char* src =
    "class Inner\n"
    "interface I\n"
    "  fun outer[C: Any #alias]()\n"
    "primitive P is I\n"
    "  fun inner[B: Any #alias](x: (B->Inner val | None)) => None\n"
    "  fun outer[C: Any #alias]() => inner[C](None)";

  DO(expect_errors_at(src, {
    {5, "'B' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AddressOfThroughUnionRejected)
{
  // With a union for `X`, the method would have a different C signature from
  // the one C calls (#8126).
  const char* src =
    "use @sink[None](...)\n"
    "class V\n"
    "  fun box get(): (V, U8) => (V, 1)\n"
    "primitive P\n"
    "  fun h[B: V #read](b: B) => @sink(addressof b.get)\n"
    "  fun k[X: (V ref | V val)](v: X->V ref) =>\n"
    "    h[X->V ref](v)";

  DO(expect_errors_at(src, {
    {6, "'X' " NOT_CONCRETE},
    {7, "'X' " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasedIsoRejected)
{
  // An `iso!` is a tag.
  const char* src =
    "class Inner\n"
    "type View[X: Any #any] is X->Inner\n"
    "type OfAliased[X: Any #any] is X!->Inner\n"
    "class C[A: Inner iso]\n"
    "  fun good(x: A->Inner) => None\n"
    "  fun direct(x: A!->Inner) => None\n"
    "  fun through_alias(x: View[A!]) => None\n"
    "  fun in_alias(x: OfAliased[A]) => None\n"
    "  fun of_class(x: OfAliased[Inner iso]) => None";

  DO(expect_errors_at(src, {
    {6, CAN_BE_TAG},
    {7, CAN_BE_TAG},
    {8, CAN_BE_TAG},
    {9, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, NarrowedToIsoOrRefCompiles)
{
  // No capability set is only `iso` and `ref`.
  const char* src =
    "class Inner\n"
    "type Id[X] is X\n"
    "type View[X: Any #any] is X->Inner\n"
    "primitive P\n"
    "  fun f[A: Inner #any]() =>\n"
    "    iftype A <: (Inner iso | Inner ref) then\n"
    "      let v: (A->Inner | None) = None\n"
    "      let w: (View[A] | None) = None\n"
    "      let x: (Id[A]->Inner | None) = None\n"
    "      let y: (View[Id[A]] | None) = None\n"
    "      let z: (View[ref->A] | None) = None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(ViewpointOriginTest, NarrowedToIsoOrTagRejected)
{
  const char* src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[A: Inner #any]() =>\n"
    "    iftype A <: (Inner iso | Inner tag) then\n"
    "      let x: (A->Inner | None) = None\n"
    "    end";

  DO(expect_errors_at(src, {
    {5, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, AliasDefaultRejected)
{
  // A default is part of what an alias stands for when a use leaves out that
  // type argument.
  const char* src =
    "class Inner\n"
    "class Box[A]\n"
    "type View[X: Any #any, Y: Any #any = Box[X->Inner]] is (Y | None)\n"
    "primitive P\n"
    "  fun good(x: View[Inner]) => None\n"
    "  fun written(x: View[Inner tag, U8]) => None\n"
    "  fun tag_arg(x: View[Inner tag]) => None\n"
    "  fun union_arg(x: View[(Inner ref | Inner val)]) => None";

  DO(expect_errors_at(src, {
    {7, CAN_BE_TAG},
    {8, "(Inner ref | Inner val) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasDefaultTupleRejected)
{
  const char* src =
    "class Inner\n"
    "type View[X: Any #any, Y: Any #any = X->Inner] is (Y | None)\n"
    "primitive P\n"
    "  fun f(x: View[(U8, U8)]) => None";

  DO(expect_errors_at(src, {
    {4, "(U8 val, U8 val) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasConstraintRejected)
{
  // A viewpoint can be in the constraint of an alias's type parameter.
  const char* src =
    "class Inner\n"
    "class Box[A]\n"
    "type View[X: Any #any, Y: Box[X->Inner]] is Y\n"
    "primitive P\n"
    "  fun good(x: View[Inner, Box[Inner]]) => None\n"
    "  fun tuple(x: View[(U8, U8), Box[Inner]]) => None\n"
    "  fun caps(\n"
    "    x: View[(Inner ref | Inner val), Box[(Inner ref | Inner val)]])\n"
    "  =>\n"
    "    None";

  DO(expect_errors_at(src, {
    {6, "(U8 val, U8 val) " NOT_CONCRETE},
    {8, "(Inner ref | Inner val) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, AliasInConstraintRejected)
{
  // A viewpoint inside a constraint is checked like any other.
  const char* src =
    "class Inner\n"
    "class Box[A]\n"
    "type View[X: Any #any] is Box[X->Inner]\n"
    "primitive P\n"
    "  fun good[A: View[Inner]](x: A) => None\n"
    "  fun tuple[A: View[(U8, U8)]](x: A) => None\n"
    "  fun tag_arg[A: View[Inner tag]](x: A) => None\n"
    "  fun param[A: Any #any, B: View[A]](x: B) => None\n"
    "  fun condition[A: Any #any](x: A!) =>\n"
    "    iftype A <: View[Inner tag] then None end";

  DO(expect_errors_at(src, {
    {6, "(U8 val, U8 val) " NOT_CONCRETE},
    {7, CAN_BE_TAG},
    {8, "'A' " NOT_CONCRETE},
    {10, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, AliasInProvidesListRejected)
{
  const char* src =
    "class Inner\n"
    "trait Source[A]\n"
    "type View[X: Any #any] is Source[X->Inner]\n"
    "class Good is View[Inner]\n"
    "class OfTuple is View[(U8, U8)]\n"
    "class OfTag is View[Inner tag]";

  DO(expect_errors_at(src, {
    {5, "(U8 val, U8 val) " NOT_CONCRETE},
    {6, CAN_BE_TAG}}));
}

TEST_F(ViewpointOriginTest, ViewpointThroughAliasInProvidesList)
{
  const char* prelude =
    "trait TB\n"
    "class A is TB\n"
    "class Foo\n"
    "trait Base\n"
    "  fun get(): Foo val\n"
    "  fun one(): U8 => 1\n"
    "trait Other\n"
    "trait Gen[X] is Base\n"
    "  fun gen(x: X): X^ => consume x\n"
    "type View[L: A #read] is L->Base ref\n"
    "type ViewVal[L: A #read] is L->Base val\n"
    "type ViewIso[L: A #read] is L->Base iso^\n"
    "type ViewOf[L: A #read, X: Any #any] is L->X\n"
    "type ViewBoth[L: A #read] is L->(Base & Other)\n"
    "type ViewInIsect[L: A #read] is (L->Base & Other)\n"
    "type ViewTwice[L: A #read, M: A #read] is L->M->Base\n"
    "type ViewBox is box->Base\n"
    "type ViewThenBox[L: A #read] is L->box->Base\n"
    "type ViewBothBox[L: A #read] is L->(Other & box->Base)\n"
    "type ViewGen[L: A #read] is L->Gen[L->Foo]\n"
    "type ViewEither[L: A #read] is L->(Base | Other)\n"
    "type Id[X: Any #any] is X\n";

  const char* constraints[] = {
    "A ref", "A val", "A box", "A #read", "(A ref & TB ref)",
    "(A #read & TB #read)"};

  const char* as_other = "  fun as_other(): Other box => this\n";
  const char* as_gen =
    "  fun as_gen(): Gen[T->Foo] box => this\n"
    "  fun give(x: T->Foo): T->Foo^ => gen(consume x)\n";

  struct
  {
    const char* provides;
    const char* member;
  } valid[] = {
    {"View[T]", ""}, {"ViewVal[T]", ""}, {"ViewIso[T]", ""},
    {"ViewOf[T, Base]", ""}, {"ViewTwice[T, T]", ""}, {"ViewBox", ""},
    {"ViewThenBox[T]", ""}, {"Id[View[T]]", ""}, {"Id[T->Base]", ""},
    {"(View[T] & Other)", as_other}, {"ViewBoth[T]", as_other},
    {"ViewInIsect[T]", as_other}, {"ViewBothBox[T]", as_other},
    {"ViewGen[T]", as_gen}};

  const char* invalid[] = {
    "ViewOf[T, Foo]", "ViewOf[T, T]", "ViewEither[T]", "T->Base",
    "T->View[T]", "(T->Base & Other)"};

  for(const char* constraint : constraints)
  {
    for(const auto& v : valid)
    {
      std::string src = std::string(prelude) +
        "class Sub[T: " + constraint + "] is " + v.provides + "\n"
        "  fun get(): Foo val => Foo\n"
        "  fun as_base(): Base box => this\n"
        "  fun inherited(): U8 => one()\n" + v.member +
        "primitive P\n"
        "  fun f[T: " + constraint + "](): Base val =>\n"
        "    object is " + v.provides + "\n"
        "      fun get(): Foo val => Foo\n"
        "    end\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      DO(test_compile(src.c_str(), "verify"));
    }

    for(const char* provides : invalid)
    {
      std::string src = std::string(prelude) +
        "class Sub[T: " + constraint + "] is " + provides + "\n"
        "  fun get(): Foo val => Foo\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      TEST_ERRORS_1(src.c_str(), "invalid provides type");
    }
  }
}

TEST_F(ViewpointOriginTest, GrowingAliasConstraintRejected)
{
  // The constraint names the alias again, with larger type arguments in Grows
  // and with swapped ones in Swaps. The check has to end.
  const char* src =
    "class Inner\n"
    "class Box[A]\n"
    "type Grows[X: Any #any, Y: (None | Box[Grows[Box[X], None]])] is\n"
    "  (Y | X->Inner)\n"
    "type Swaps[X: Any #any, Y: Any #any, Z: (None | Box[Swaps[Y, X, None]])]\n"
    "  is (Z | X->Inner)\n"
    "primitive P\n"
    "  fun good(x: Grows[Inner, None]) => None\n"
    "  fun also_good(x: Swaps[Inner, Box[Inner], None]) => None\n"
    "  fun second(x: Swaps[Inner, (U8, U8), None]) => None";

  DO(expect_errors_at(src, {
    {10, "(U8 val, U8 val) " NOT_CONCRETE}}));
}

TEST_F(ViewpointOriginTest, InferredFromOpenReceiverCompiles)
{
  // `a.get()` can be a `ref`, a `val` or a `box`. `B` has to be one type, so it
  // is an `Inner box`.
  const char* src =
    "class Inner\n"
    "class Cell\n"
    "  let inner: Inner = Inner\n"
    "  fun box get(): this->Inner => inner\n"
    "interface Getter\n"
    "  fun box get(): this->Inner\n"
    "primitive P\n"
    "  fun h[B: Inner #read](b: B, x: (B->Inner | None) = None) => B.create()\n"
    "  fun f[A: Getter #read](a: A) => h(a.get())\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[(Cell ref | Cell val)](Cell)";

  DO(test_compile(src, "ir"));
}

// With `(M ref & Any ref)` for `T`, `T->S ref` reduces to `S ref`. Code
// generation needs one `S`, also when an alias has the viewpoint in it.
TEST_F(ViewpointOriginTest, IntersectionReceiverWithViewpointInAnAlias)
{
  const char* decls =
    "class S\n"
    "  let v: U8 = 1\n"
    "  new create() => None\n"
    "class G[A: Any val]\n"
    "  let v: U8 = 2\n"
    "  new create(x: A) => None\n"
    "type V[X: Any #any] is X!\n"
    "type VV[X: Any #any] is V[X]\n"
    "type ToS[X: Any #any] is X->S ref\n"
    "type Opt[X: Any #any] is (X! | None)\n"
    "type Rec[X: Any #any] is (X! | Array[Rec[X]])\n"
    "type MA is (M ref & Any ref)\n"
    "class C\n"
    "  let _s: S = S\n"
    "  let _g: G[U8] = G[U8](0)\n"
    "  fun box v(): V[this->S ref] => _s\n"
    "  fun box vv(): VV[this->S ref] => _s\n"
    "  fun box to_s(): ToS[this->S ref] => _s\n"
    "  fun box opt(): Opt[this->S ref] => _s\n"
    "  fun box nest(): V[V[this->S ref]] => _s\n"
    "  fun box rec(): Rec[this->S ref] => _s\n"
    "  fun box g(): V[this->G[U8] ref] => _g\n"
    "interface M\n"
    "  fun box v(): V[this->S ref]\n"
    "  fun box vv(): VV[this->S ref]\n"
    "  fun box to_s(): ToS[this->S ref]\n"
    "  fun box opt(): Opt[this->S ref]\n"
    "  fun box nest(): V[V[this->S ref]]\n"
    "  fun box rec(): Rec[this->S ref]\n"
    "  fun box g(): V[this->G[U8] ref]\n";

  const char* targs[] = {
    "(M ref & Any ref)",
    "MA",
    "((M ref & Any ref) | M val)",
    "(M val | (M ref & Any ref))"};

  // The two that match already worked: the capture has the type `S box`.
  const char* bodies[] = {
    "x.v().v",
    "x.nest().v",
    "x.vv().v",
    "x.to_s().v",
    "x.g().v",
    "try [x.v()](0)?.v end",
    "match x.opt() | let s: S box => s.v end",
    "match x.rec() | let s: S box => s.v end"};

  for(const char* targ : targs)
  {
    for(const char* body : bodies)
    {
      SCOPED_TRACE(targ);
      SCOPED_TRACE(body);
      TearDown();
      SetUp();

      // `K` gets its type argument when the inherited body is attached, before
      // reach. `P.f` gets its type argument in reach.
      std::string src = std::string(decls) +
        "primitive P\n"
        "  fun f[T: M #read](x: T) =>\n"
        "    " + body + "\n"
        "trait Tr[T: M #read]\n"
        "  fun f(x: T) =>\n"
        "    " + body + "\n"
        "primitive K is Tr[" + targ + "]\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f[" + targ + "](C)\n"
        "    K.f(C)\n";
      DO(test_compile(src.c_str(), "ir"));
    }
  }
}

TEST_F(ViewpointOriginTest, ConstructorCallOnAnIntersectionInAnAlias)
{
  const char* src =
    "class S\n"
    "  new create() => None\n"
    "type V[X: Any #any] is X!\n"
    "interface M\n"
    "  fun box s(): V[this->S ref]\n"
    "class C\n"
    "  let _s: S = S\n"
    "  fun box s(): V[this->S ref] => _s\n"
    "primitive P\n"
    "  fun f[T: M #read](x: T) => x.s().create()\n"
    "trait Tr[T: M #read]\n"
    "  fun f(x: T) => x.s().create()\n"
    "primitive K is Tr[(M ref & Any ref)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[(M ref & Any ref)](C)\n"
    "    K.f(C)\n";

  DO(test_compile(src, "ir"));
}

// A viewpoint through a union, on an intersection of traits, puts a union in
// each member. The value still has the methods of each trait.
TEST_F(ViewpointOriginTest, ViewpointOnAnIntersectionOfTraitsKeepsEachMember)
{
  const char* results[] = {
    "this->(T1 ref & T2 ref)",
    "this->(T1 ref & T2 ref & T3 ref)",
    "this->(T1 ref & T2 ref & T4[this->Each ref] ref)",
    "V[this->(T4[this->Each ref] ref & T1 ref & T2 ref)]",
    "(V[this->T1 ref] & V[this->T2 ref])",
    "(this->T1 ref & V[this->T2 ref])",
    "W[this->Each ref]",
    "VB[this->Each ref]",
    "(this->(T1 ref & T2 ref) | None)",
    "V[this->(T1 ref & T2 ref)]"};

  const char* targs[] = {
    "(M ref | M val)",
    "(M ref | M val | M box)",
    "(M ref & Any ref)",
    "((M ref & Any ref) | M val)",
    "(M val | (M ref & Any ref))",
    "(C ref | C val)",
    "(C ref | D val)",
    "(CU | D val)",
    "(D box | CU)",
    "M val"};

  for(const char* result : results)
  {
    for(const char* targ : targs)
    {
      SCOPED_TRACE(result);
      SCOPED_TRACE(targ);
      TearDown();
      SetUp();

      std::string r(result);
      std::string body = (r.find("None") == std::string::npos) ?
        "x.r().a() + x.r().b()" :
        "match x.r() | let y: (T1 box & T2 box) => y.a() + y.b() else 0 end";

      std::string src =
        "trait T1\n"
        "  fun a(): U8 => 1\n"
        "trait T2\n"
        "  fun b(): U8 => 2\n"
        "trait T3\n"
        "interface T4[A: Any #any]\n"
        "  fun put(x: A): U8\n"
        "class Each is (T1 & T2 & T3)\n"
        "  fun put(x: Any tag): U8 => 4\n"
        "type V[X: Any #any] is X!\n"
        "type W[X: Any #any] is X->(T1 ref & T2 ref)\n"
        "type VB[X: Any #any] is (X->T1 ref & X->T2 ref)\n"
        "type CU is (C ref | C val)\n"
        "interface M\n"
        "  fun box r(): " + r + "\n"
        "class C\n"
        "  let _e: Each = Each\n"
        "  fun box r(): " + r + " => _e\n"
        "class D\n"
        "  let _e: Each = Each\n"
        "  fun box r(): " + r + " => _e\n"
        "primitive P\n"
        "  fun f[T: M #read](x: T): U8 => " + body + "\n"
        "trait Tr[T: M #read]\n"
        "  fun f(x: T): U8 => " + body + "\n"
        "primitive K is Tr[" + targ + "]\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f[" + targ + "](C)\n"
        "    K.f(C)\n";
      DO(test_compile(src.c_str(), "ir"));
    }
  }
}

TEST_F(ViewpointOriginTest, StructConstructorThroughUnionRejected)
{
  // Code generation can't make an object of a union (#8126).
  const char* src =
    "struct Inner\n"
    "  new create() => None\n"
    "type View[X: Any #read] is X->Inner ref\n"
    "class C[A: Any #read]\n"
    "  fun f() => View[A].create()";

  DO(expect_errors_at(src, {
    {5, "'A' " NOT_CONCRETE}}));
}


// A constructor call on a value of type `L->A` makes an `A`. With a union for
// `T`, the type of `x.s()` can be a union of one type with different
// capabilities.
TEST_F(ViewpointOriginTest, ConstructorCallOnAMethodResultOfAUnionReceiver)
{
  const char* decls =
    "class S\n"
    "  new create(x: U8 = 0) => None\n"
    "  new val make() => None\n"
    "struct R\n"
    "  new create() => None\n"
    "class G[A: Any val]\n"
    "  new create(x: A) => None\n"
    "actor Act\n"
    "  new create() => None\n"
    "type Alias is S ref\n"
    "type Id[X: Any #any] is X\n"
    "type Cs is (C ref | C val)\n"
    "type V[X: Any #any] is X!\n"
    "class W[X: Any #any]\n"
    "  new create() => None\n"
    "class C\n"
    "  let _s: S = S\n"
    "  let _r: R = R\n"
    "  let _g: G[U8] = G[U8](0)\n"
    "  let _a: Act = Act\n"
    "  fun box s(): this->S ref => _s\n"
    "  fun box r(): this->R ref => _r\n"
    "  fun box g(): this->G[U8] ref => _g\n"
    "  fun box a(): this->Act => _a\n"
    "  fun box b(): this->Act ref ? => error\n"
    "  fun box i(): Id[this->S ref] => _s\n"
    "  fun box v(): V[this->S ref] => _s\n"
    "  fun box w(): this->W[this->S ref] ref ? => error\n"
    "  fun box l(): this->Alias => _s\n"
    "class C2\n"
    "  let _c: C = C\n"
    "  fun box c(): this->C ref => _c\n"
    "  fun box s(): this->S ref => _c.s()\n"
    "interface HasS\n"
    "  fun box s(): this->S ref\n"
    "interface HasR\n"
    "  fun box r(): this->R ref\n"
    "interface HasG\n"
    "  fun box g(): this->G[U8] ref\n"
    "interface HasA\n"
    "  fun box a(): this->Act\n"
    "  fun box b(): this->Act ref ?\n"
    "interface HasI\n"
    "  fun box i(): Id[this->S ref]\n"
    "interface HasV\n"
    "  fun box v(): V[this->S ref]\n"
    "interface HasW\n"
    "  fun box w(): this->W[this->S ref] ref ?\n"
    "interface HasL\n"
    "  fun box l(): this->Alias\n"
    "interface HasC\n"
    "  fun box c(): this->C ref\n";

  // The constraint of `T`, its type argument, the argument for `x`, and the
  // body. With `C val`, the receiver isn't a union, and `this->Act` is an
  // `Act tag` for each member.
  const char* cases[][4] = {
    {"HasS", "(C ref | C val)", "C", "x.s().create()"},
    {"HasS", "(C ref | C val | C box)", "C", "x.s().make()"},
    {"HasS", "(C ref | C2 val)", "C", "x.s().create()"},
    {"HasS", "(C ref | C val)", "C", "let s: S ref = x.s().create(1)"},
    {"HasS", "(C ref | C val)", "C", "let s = x.s(); s.create()"},
    {"HasS", "(C ref | C val)", "C", "let g = x.s()~create(2); g()"},
    {"HasR", "(C ref | C val)", "C", "x.r().create()"},
    {"HasG", "(C ref | C val)", "C", "x.g().create(3)"},
    {"HasA", "(C ref | C val)", "C", "x.a().create()"},
    {"HasA", "(C ref | C val)", "C", "try x.b()?.create() end"},
    {"HasI", "(C ref | C val)", "C", "x.i().create()"},
    {"HasV", "(C ref | C val)", "C", "x.v().create()"},
    {"HasW", "(C ref | C val)", "C", "try x.w()?.create() end"},
    {"HasS", "Cs", "C", "x.s().create()"},
    {"HasS", "(Cs | C2 box)", "C", "x.s().create()"},
    {"HasS", "(C2 box | Cs)", "C", "x.s().create()"},
    {"HasL", "(C ref | C val)", "C", "x.l().create()"},
    {"HasC", "(C2 ref | C2 val)", "C2", "x.c().s().create()"},
    {"HasS", "C val", "C", "x.s().create()"}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c[1]);
    SCOPED_TRACE(c[3]);
    TearDown();
    SetUp();

    // `K` gets its type argument when the inherited body is attached, before
    // reach. `P.f` gets its type argument in reach.
    std::string src = std::string(decls) +
      "primitive P\n"
      "  fun f[T: " + c[0] + " #read](x: T) =>\n"
      "    " + c[3] + "\n"
      "trait Tr[T: " + c[0] + " #read]\n"
      "  fun f(x: T) =>\n"
      "    " + c[3] + "\n"
      "primitive K is Tr[" + c[1] + "]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[" + c[1] + "](" + c[2] + ")\n"
      "    K.f(" + c[2] + ")\n";
    DO(test_compile(src.c_str(), "ir"));
  }
}


TEST_F(ViewpointOriginTest, ConstructorCallOnAViewpointOfATypeParameter)
{
  const char* src =
    "class S\n"
    "  new create() => None\n"
    "interface HasV[V: S #read]\n"
    "  fun box v(): this->V\n"
    "class D\n"
    "  let _s: S = S\n"
    "  fun box v(): this->S ref => _s\n"
    "primitive P\n"
    "  fun f[V: S #read, T: HasV[V] #read](x: T) => x.v().create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[S ref, (D ref | D val)](D)\n";

  DO(test_compile(src, "ir"));
}


TEST_F(ViewpointOriginTest, EmbedMadeFromAMethodResultOfAUnionReceiver)
{
  const char* src =
    "class S\n"
    "  new create() => None\n"
    "interface HasS\n"
    "  fun box s(): this->S ref\n"
    "class C\n"
    "  let _s: S = S\n"
    "  fun box s(): this->S ref => _s\n"
    "class Holder[T: HasS #read]\n"
    "  embed e: S\n"
    "  new create(x: T) => e = x.s().create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder[(C ref | C val)](C)\n";

  DO(test_compile(src, "ir"));
}


TEST_F(ViewpointOriginTest, ConstructorCallOnAUnionRejected)
{
  const char* src =
    "class S\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(x: (S ref | S val)) =>\n"
    "    x.create()\n";

  DO(expect_errors_at(src, {
    {5, "can't call a constructor on a type union: (S ref | S val)"}}));
}


TEST_F(ViewpointOriginTest, SingleCapStarOriginCompactsViewpoint)
{
  // Single-(cap, eph) capability-set origin compacts N->C ref (#9432).
  static const struct
  {
    const char* capset;
    const char* bound;
    const char* expected;
  } cases[] =
  {
    {"#any*", "C iso^", "C iso^"},
    {"#send*", "C iso^", "C iso^"},
    {"#any*", "C trn^", "C trn^"},
    {"#any*", "C val", "C val"},
    {"#read", "C val", "C val"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class C\n"
      "class Box[X: Any #any*]\n"
      "trait L[B: C " + std::string(c.capset) + ", A: Any #any*]\n"
      "  fun k[N: (B & C " + std::string(c.capset) + ")](): U8\n"
      "  fun k[N: (B & C " + std::string(c.capset) + ")](): U8\n"
      "    iftype B <: " + std::string(c.bound) +
      " and A <: Box[N->C ref] val\n"
      "trait R[B: C " + std::string(c.capset) + ", A: Any #any*]\n"
      "  fun k[N: (B & C " + std::string(c.capset) + ")](): U8\n"
      "  fun k[N: (B & C " + std::string(c.capset) + ")](): U8\n"
      "    iftype B <: " + std::string(c.bound) +
      " and A <: Box[" + std::string(c.expected) + "] val\n"
      "trait Both[A: Any #any*] is (L[" + std::string(c.bound) + ", A] & R[" +
      std::string(c.bound) + ", A])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }

  // A capability-set origin narrowed to {ref} simplifies N->T to T.
  {
    const char* src =
      "class C\n"
      "class Box[X: Any #any*]\n"
      "trait L[B: C #any*, T: Any #any*, A: Any #any*]\n"
      "  fun k[N: (B & C #any*)](): U8\n"
      "  fun k[N: (B & C #any*)](): U8\n"
      "    iftype B <: C ref and A <: Box[N->T] val\n"
      "trait R[B: C #any*, T: Any #any*, A: Any #any*]\n"
      "  fun k[N: (B & C #any*)](): U8\n"
      "  fun k[N: (B & C #any*)](): U8\n"
      "    iftype B <: C ref and A <: Box[T] val\n"
      "trait Both[T: Any #any*, A: Any #any*] is\n"
      "  (L[C ref, T, A] & R[C ref, T, A])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "verify"));
  }

  // Negative: when a capability-set origin admits more than one (cap, eph)
  // pair, N->C ref does not compact and N->T does not simplify to T.
  static const char* non_compacting[] =
  {
    // Both C iso and C iso^ remain possible.
    "class C\n"
    "class Box[X: Any #any*]\n"
    "trait L[B: C #any*, A: Any #any*]\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "    iftype B <: (C iso | C iso^) and A <: Box[N->C ref] val\n"
    "trait R[B: C #any*, A: Any #any*]\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "    iftype B <: (C iso | C iso^) and A <: Box[C iso^] val\n"
    "trait Both[A: Any #any*] is\n"
    "  (L[(C iso | C iso^), A] & R[(C iso | C iso^), A])\n",
    // Both C iso^ and C val remain possible.
    "class C\n"
    "class Box[X: Any #any*]\n"
    "trait L[B: C #send*, A: Any #any*]\n"
    "  fun k[N: (B & C #send*)](): U8\n"
    "  fun k[N: (B & C #send*)](): U8\n"
    "    iftype B <: (C iso^ | C val) and A <: Box[N->C ref] val\n"
    "trait R[B: C #send*, A: Any #any*]\n"
    "  fun k[N: (B & C #send*)](): U8\n"
    "  fun k[N: (B & C #send*)](): U8\n"
    "    iftype B <: (C iso^ | C val) and A <: Box[C iso^] val\n"
    "trait Both[A: Any #any*] is\n"
    "  (L[(C iso^ | C val), A] & R[(C iso^ | C val), A])\n",
    // Both C ref and C val remain possible, so N->T does not simplify to T.
    "class C\n"
    "class Box[X: Any #any*]\n"
    "trait L[B: C #any*, T: Any #any*, A: Any #any*]\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "    iftype B <: (C ref | C val) and A <: Box[N->T] val\n"
    "trait R[B: C #any*, T: Any #any*, A: Any #any*]\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "  fun k[N: (B & C #any*)](): U8\n"
    "    iftype B <: (C ref | C val) and A <: Box[T] val\n"
    "trait Both[T: Any #any*, A: Any #any*] is\n"
    "  (L[(C ref | C val), T, A] & R[(C ref | C val), T, A])\n"
  };

  for(const char* src : non_compacting)
  {
    const char* errs[] = {
      "provided types have different iftype specializations of method 'k'",
      NULL
    };
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_errors(src, "verify", errs));
  }
}


TEST_F(ViewpointOriginTest, IftypeConcreteNominalOriginInGenericArgCompiles)
{
  // Readable non-ephemeral nominal receivers inside an `iftype` normalize to
  // bare caps (with `ref` stripped), so wrapped values can be captured or
  // returned (#6990).
  const char* src =
    "trait Named\n"
    "class GoodNamed is Named\n"
    "  new create() => None\n"
    "type Id[X: Any #any] is X\n"
    "class Cell[T: Named #read, U: Any #send]\n"
    "  var item: U\n"
    "  new create(u: U) => item = consume u\n"
    "  fun box peek(): this->U => item\n"
    "interface NamedSeq[T: Named #read, U: Any #send]\n"
    "  fun box peek(): this->U\n"
    "class Wrap[X: Any #any]\n"
    "  let v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "primitive P\n"
    "  fun box_cap[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[box->U] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Cell[T, U] box = Cell[T, U](consume u)\n"
    "      let w = Wrap(h.item)\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun val_cap[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[val->U] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Cell[T, U] val = recover val Cell[T, U](consume u) end\n"
    "      let w = Wrap(h.item)\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun iso_cap[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[Id[iso->U]!] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Cell[T, U] iso = recover iso Cell[T, U](consume u) end\n"
    "      let w = Wrap(h.item)\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun trn_cap[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[Id[trn->U]!] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Cell[T, U] trn = recover trn Cell[T, U](consume u) end\n"
    "      let w = Wrap(h.item)\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun trn_aliased[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[box->U] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Cell[T, U] trn = recover trn Cell[T, U](consume u) end\n"
    "      let h2: Cell[T, U] trn! = h\n"
    "      let w = Wrap(h2.item)\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun ref_cap[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[U!] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Cell[T, U] ref = Cell[T, U](consume u)\n"
    "      let w = Wrap(h.item)\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun iface_cap[T: Any #any, U: Any #send](x: T, u: U):\n"
    "    (Wrap[box->U] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let s: NamedSeq[T, U] box = Cell[T, U](consume u)\n"
    "      let w = Wrap(s.peek())\n"
    "      let f = {()(w) => None}\n"
    "      w\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n = GoodNamed\n"
    "    let u: U8 = 1\n"
    "    P.box_cap[GoodNamed, U8](n, u)\n"
    "    P.box_cap[U8, U8](u, u)\n"
    "    P.val_cap[GoodNamed, U8](n, u)\n"
    "    P.val_cap[U8, U8](u, u)\n"
    "    P.iso_cap[GoodNamed, U8](n, u)\n"
    "    P.iso_cap[U8, U8](u, u)\n"
    "    P.trn_cap[GoodNamed, U8](n, u)\n"
    "    P.trn_cap[U8, U8](u, u)\n"
    "    P.trn_aliased[GoodNamed, U8](n, u)\n"
    "    P.trn_aliased[U8, U8](u, u)\n"
    "    P.ref_cap[GoodNamed, U8](n, u)\n"
    "    P.ref_cap[U8, U8](u, u)\n"
    "    P.iface_cap[GoodNamed, U8](n, u)\n"
    "    P.iface_cap[U8, U8](u, u)\n";

  DO(test_compile(src, "ir"));
}


TEST_F(ViewpointOriginTest, ConcreteNominalOriginNormalizesToBareCap)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[V: C #read, B: Any #any](\n"
    "    c_val: C val, c_box: C box, c_iso: C iso, c_trn: C trn,\n"
    "    c_ref: C ref, c_ref_e: C ref^, c_ref_a: C ref!, c_trn_a: C trn!,\n"
    "    c_val_e: C val^, c_val_a: C val!, c_box_e: C box^, c_box_a: C box!,\n"
    "    c_tag: C tag, c_iso_a: C iso!, c_iso_e: C iso^, c_trn_e: C trn^,\n"
    "    b: B, v_b: V->B, ref_b: ref->B)\n"
    "  =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* b = type_of("b");
  ast_t* v_b = type_of("v_b");
  ast_t* ref_b = type_of("ref_b");

  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ref_b));

  const std::pair<const char*, token_id> normalized[] = {
    {"c_val", TK_VAL},
    {"c_box", TK_BOX},
    {"c_iso", TK_ISO},
    {"c_trn", TK_TRN},
    {"c_trn_a", TK_BOX},
    {"c_val_e", TK_VAL},
    {"c_val_a", TK_VAL},
    {"c_box_e", TK_BOX},
    {"c_box_a", TK_BOX},
  };

  for(auto& tc : normalized)
  {
    SCOPED_TRACE(tc.first);
    ast_t* vt = viewpoint_type(type_of(tc.first), b, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(tc.second, ast_id(ast_child(vt)));
    ASSERT_FALSE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(vt);
  }

  for(const char* name : {"c_ref", "c_ref_e", "c_ref_a"})
  {
    SCOPED_TRACE(name);
    ast_t* vt_ref = viewpoint_type(type_of(name), b, &opt);
    ASSERT_NE((void*)NULL, vt_ref);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(vt_ref));
    ast_free_unattached(vt_ref);
  }

  const std::pair<const char*, token_id> eph_cases[] = {
    {"c_iso_e", TK_ISO},
    {"c_trn_e", TK_TRN},
  };

  for(const auto& tc : eph_cases)
  {
    SCOPED_TRACE(tc.first);
    ast_t* vt = viewpoint_type(type_of(tc.first), b, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(tc.second, ast_id(ast_child(vt)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(vt)));
    ASSERT_FALSE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(vt);
  }

  const char* kept_nominal[] = {"c_tag", "c_iso_a"};

  for(const char* name : kept_nominal)
  {
    SCOPED_TRACE(name);
    ast_t* vt = viewpoint_type(type_of(name), b, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(vt)));
    ASSERT_TRUE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(vt);
  }

  ast_t* v_def = (ast_t*)ast_data(ast_child(v_b));
  ast_t* c_read = ast_childidx(v_def, 1);
  ASSERT_EQ(TK_NOMINAL, ast_id(c_read));
  ASSERT_EQ(TK_CAP_READ, type_cap(c_read));
  ast_t* vt_read = viewpoint_type(c_read, b, &opt);
  ASSERT_NE((void*)NULL, vt_read);
  ASSERT_EQ(TK_ARROW, ast_id(vt_read));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(vt_read)));
  ASSERT_TRUE(ast_checkflag(vt_read, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(vt_read);

  ast_t* vt_nested = viewpoint_type(type_of("c_box"), v_b, &opt);
  ASSERT_NE((void*)NULL, vt_nested);
  ASSERT_EQ(TK_ARROW, ast_id(vt_nested));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(vt_nested)));
  ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(vt_nested, 1)));
  ASSERT_FALSE(ast_checkflag(vt_nested, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(vt_nested);
}


TEST_F(ViewpointOriginTest, MixedUnionOriginNormalizesConcreteMembers)
{
  const char* src =
    "class Pair\n"
    "class Foo\n"
    "class Bar\n"
    "class Box[X]\n"
    "interface I1\n"
    "interface I2\n"
    "type RecBox is Box[(None | box->RecBox)] box\n"
    "primitive P\n"
    "  fun f[U: Any #any](\n"
    "    u_mix: (Pair iso^ | Pair val), u_nom: (Pair iso! | Pair val),\n"
    "    p_iso_e: Pair iso^, u: U,\n"
    "    u_box: (Foo box | Bar box), i_box: (I1 box & I2 box),\n"
    "    u_ref: (Foo ref | Bar ref), rb: RecBox)\n"
    "  =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* u_mix = type_of("u_mix");
  ast_t* u_nom = type_of("u_nom");
  ast_t* p_iso_e = type_of("p_iso_e");
  ast_t* u = type_of("u");

  ast_t* top_nom = viewpoint_type(u_nom, u, &opt);
  ASSERT_NE((void*)NULL, top_nom);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(top_nom));
  ASSERT_EQ((size_t)2, ast_childcount(top_nom));

  bool nom_val = false;
  bool nom_kept = false;

  for(ast_t* m = ast_child(top_nom); m != NULL; m = ast_sibling(m))
  {
    ASSERT_EQ(TK_ARROW, ast_id(m));
    token_id lid = ast_id(ast_child(m));

    if(lid == TK_VAL)
    {
      ASSERT_FALSE(ast_checkflag(m, AST_FLAG_ARROW_BUILT));
      nom_val = true;
    } else if(lid == TK_NOMINAL) {
      ASSERT_TRUE(ast_checkflag(m, AST_FLAG_ARROW_BUILT));
      nom_kept = true;
    }
  }

  ASSERT_TRUE(nom_val);
  ASSERT_TRUE(nom_kept);
  ast_free_unattached(top_nom);

  ast_t* top = viewpoint_type(u_mix, u, &opt);
  ASSERT_NE((void*)NULL, top);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(top));
  ASSERT_EQ((size_t)2, ast_childcount(top));

  bool saw_val = false;
  bool saw_iso_e = false;

  for(ast_t* m = ast_child(top); m != NULL; m = ast_sibling(m))
  {
    ASSERT_EQ(TK_ARROW, ast_id(m));
    ast_t* l = ast_child(m);
    token_id lid = ast_id(l);

    if(lid == TK_VAL)
    {
      ASSERT_FALSE(ast_checkflag(m, AST_FLAG_ARROW_BUILT));
      saw_val = true;
    } else if(lid == TK_ISO) {
      ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(l));
      ASSERT_FALSE(ast_checkflag(m, AST_FLAG_ARROW_BUILT));
      saw_iso_e = true;
    }
  }

  ASSERT_TRUE(saw_val);
  ASSERT_TRUE(saw_iso_e);
  ast_free_unattached(top);

  ast_t* inner = ast_from(u_mix, TK_ARROW);
  ast_append(inner, ast_dup(u_mix));
  ast_append(inner, ast_dup(u));
  ast_t* nested = viewpoint_type(p_iso_e, inner, &opt);
  ASSERT_NE((void*)NULL, nested);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(nested));
  ASSERT_EQ((size_t)2, ast_childcount(nested));

  bool nested_val = false;
  bool nested_iso_e = false;

  for(ast_t* m = ast_child(nested); m != NULL; m = ast_sibling(m))
  {
    ASSERT_EQ(TK_ARROW, ast_id(m));
    ast_t* r = ast_childidx(m, 1);

    if((ast_id(r) == TK_ARROW) && (ast_id(ast_child(r)) == TK_VAL))
    {
      ASSERT_EQ(TK_VAL, ast_id(ast_child(m)));
      ASSERT_FALSE(ast_checkflag(m, AST_FLAG_ARROW_BUILT));
      ASSERT_FALSE(ast_checkflag(r, AST_FLAG_ARROW_BUILT));
      nested_val = true;
    } else if((ast_id(r) == TK_ARROW) && (ast_id(ast_child(r)) == TK_ISO)) {
      ASSERT_EQ(TK_ISO, ast_id(ast_child(m)));
      ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(m)));
      ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(r)));
      ASSERT_FALSE(ast_checkflag(m, AST_FLAG_ARROW_BUILT));
      ASSERT_FALSE(ast_checkflag(r, AST_FLAG_ARROW_BUILT));
      nested_iso_e = true;
    }
  }

  ASSERT_TRUE(nested_val);
  ASSERT_TRUE(nested_iso_e);
  ast_free_unattached(nested);
  ast_free_unattached(inner);

  for(const char* name : {"u_box", "i_box"})
  {
    SCOPED_TRACE(name);
    ast_t* left = type_of(name);
    ast_t* in_arr = ast_from(left, TK_ARROW);
    ast_append(in_arr, ast_dup(left));
    ast_append(in_arr, ast_dup(u));
    ast_t* res = viewpoint_type(p_iso_e, in_arr, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(res)));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ast_t* rhs = ast_childidx(res, 1);
    ASSERT_EQ(TK_ARROW, ast_id(rhs));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(rhs)));
    ASSERT_FALSE(ast_checkflag(rhs, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res);
    ast_free_unattached(in_arr);
  }

  {
    ast_t* left = type_of("u_ref");
    ast_t* in_arr = ast_from(left, TK_ARROW);
    ast_append(in_arr, ast_dup(left));
    ast_append(in_arr, ast_dup(u));
    ast_t* res = viewpoint_type(p_iso_e, in_arr, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(res, 1)));
    ast_free_unattached(res);
    ast_free_unattached(in_arr);
  }

  // An openable deferred TK_ARROW origin adapts an inner arrow by opening the
  // outer origin first.
  {
    ast_t* rb = type_of("rb");
    ast_t* def_arr = ast_from(rb, TK_ARROW);
    ast_append(def_arr, ast_from(rb, TK_BOX));
    ast_append(def_arr, ast_dup(rb));
    ast_t* in_arr = ast_from(rb, TK_ARROW);
    ast_append(in_arr, def_arr);
    ast_append(in_arr, ast_dup(u));
    ast_t* res = viewpoint_type(p_iso_e, in_arr, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(res)));
    ast_t* rhs = ast_childidx(res, 1);
    ASSERT_EQ(TK_ARROW, ast_id(rhs));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(rhs)));
    ASSERT_FALSE(ast_checkflag(rhs, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res);
    ast_free_unattached(in_arr);
  }
}


TEST_F(ViewpointOriginTest, RecursiveAliasInTypeArgsNormalizesOrigins)
{
  const char* src =
    "class Foo\n"
    "class C\n"
    "class Box[A]\n"
    "class BoxStar[A: Any #any*]\n"
    "type AliasBox is Foo box\n"
    "type AliasRef is Foo ref\n"
    "type Rec is (None | Box[box->Rec])\n"
    "class G[U: Foo #read]\n"
    "  fun f(x: Box[U->Rec]) => None\n"
    "class G2[X: Foo #read, Y: Foo #read]\n"
    "  fun f(x: Box[X->(Y->Rec)]) => None\n"
    "class G3[V: Foo #read, X: Foo #read]\n"
    "  fun f(x: Box[V->(X->Rec)]) => None\n"
    "class G4[X: Foo iso, Y: Foo iso]\n"
    "  fun f(x: BoxStar[X^->(Y->(C ref, C ref) | Rec)]) => None\n"
    "primitive P\n"
    "  fun f[V: Foo #read](\n"
    "    a_ref: Box[ref->Rec],\n"
    "    a_ref2: Box[ref->(ref->Rec)],\n"
    "    a_box_ref: Box[box->(ref->Rec)],\n"
    "    a_box_union: Box[box->(ref->(C box | U8) | Rec)],\n"
    "    g_box: G[Foo box],\n"
    "    g_ref: G[Foo ref],\n"
    "    g_abox: G[AliasBox],\n"
    "    g_aref: G[AliasRef],\n"
    "    g2_rb: G2[Foo ref, Foo box],\n"
    "    g2_rab: G2[Foo ref, AliasBox],\n"
    "    g2_rr: G2[Foo ref, Foo ref],\n"
    "    g2_rar: G2[Foo ref, AliasRef],\n"
    "    g2_bb: G2[Foo box, Foo box],\n"
    "    g2_br: G2[Foo box, Foo ref],\n"
    "    g2_bab: G2[Foo box, AliasBox],\n"
    "    g2_bar: G2[Foo box, AliasRef],\n"
    "    g3_vb: G3[V, Foo box],\n"
    "    g4_ie: G4[Foo iso, Foo iso],\n"
    "    box_r: Box[box->Rec],\n"
    "    box_plain: Box[Rec])\n"
    "  =>\n"
    "    let t1: Box[Rec] = a_ref\n"
    "    let t2: Box[Rec] = a_ref2\n"
    "    let t3: Box[box->Rec] = a_box_ref\n"
    "    g_box.f(box_r)\n"
    "    g_abox.f(box_r)\n"
    "    g_ref.f(box_plain)\n"
    "    g_aref.f(box_plain)\n"
    "    g2_rb.f(box_r)\n"
    "    g2_rab.f(box_r)\n"
    "    g2_rr.f(box_plain)\n"
    "    g2_rar.f(box_plain)\n"
    "    g2_br.f(box_r)\n"
    "    g2_bar.f(box_r)\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* arg_ref = ast_child(ast_childidx(type_of("a_ref"), 2));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(arg_ref));
  ast_t* arg_ref2 = ast_child(ast_childidx(type_of("a_ref2"), 2));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(arg_ref2));

  ast_t* arg_box_ref = ast_child(ast_childidx(type_of("a_box_ref"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(arg_box_ref));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(arg_box_ref)));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(arg_box_ref, 1)));

  ast_t* arg_bu = ast_child(ast_childidx(type_of("a_box_union"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(arg_bu));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(arg_bu)));
  ast_t* bu_rhs = ast_childidx(arg_bu, 1);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(bu_rhs));
  ASSERT_EQ((size_t)3, ast_childcount(bu_rhs));
  for(ast_t* m = ast_child(bu_rhs); m != NULL; m = ast_sibling(m))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(m));
    ASSERT_NE(TK_ARROW, ast_id(m));
  }

  auto param_x_arg = [&](const char* var) -> ast_t* {
    ast_t* recv = type_of(var);
    deferred_reification_t* find = lookup(&opt, recv, recv,
      stringtab(opt.strtab, "f"));
    if(find == NULL)
      return NULL;
    ast_t* fun = deferred_reify_method_def(find, find->ast, &opt);
    deferred_reify_free(find);
    if(fun == NULL)
      return NULL;
    ast_t* params = ast_childidx(fun, 3);
    ast_t* x_type = ast_childidx(ast_child(params), 1);
    ast_t* arg = ast_dup(ast_child(ast_childidx(x_type, 2)));
    ast_free_unattached(fun);
    return arg;
  };

  for(const char* name : {"g_box", "g_abox"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = param_x_arg(name);
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ASSERT_FALSE(ast_checkflag(arg, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(arg);
  }

  for(const char* name : {"g_ref", "g_aref"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = param_x_arg(name);
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(arg));
    ast_free_unattached(arg);
  }

  for(const char* name : {"g2_rb", "g2_rab"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = param_x_arg(name);
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ASSERT_FALSE(ast_checkflag(arg, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(arg);
  }

  for(const char* name : {"g2_rr", "g2_rar"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = param_x_arg(name);
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(arg));
    ast_free_unattached(arg);
  }

  for(const char* name : {"g2_bb", "g2_bab"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = param_x_arg(name);
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ast_t* inner = ast_childidx(arg, 1);
    ASSERT_EQ(TK_ARROW, ast_id(inner));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(inner)));
    ASSERT_FALSE(ast_checkflag(inner, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(arg);
  }

  for(const char* name : {"g2_br", "g2_bar"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = param_x_arg(name);
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(arg, 1)));
    ast_free_unattached(arg);
  }

  {
    ast_t* arg = param_x_arg("g3_vb");
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(arg)));
    ast_t* inner = ast_childidx(arg, 1);
    ASSERT_EQ(TK_ARROW, ast_id(inner));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(inner)));
    ASSERT_FALSE(ast_checkflag(inner, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(arg);
  }

  {
    ast_t* arg = param_x_arg("g4_ie");
    ASSERT_NE((void*)NULL, arg);
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(arg)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(arg)));
    ASSERT_FALSE(ast_checkflag(arg, AST_FLAG_ARROW_BUILT));
    ast_t* rhs = ast_childidx(arg, 1);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(rhs));
    ast_t* inner_arrow = ast_child(rhs);
    ASSERT_EQ(TK_ARROW, ast_id(inner_arrow));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(inner_arrow)));
    ASSERT_FALSE(ast_checkflag(inner_arrow, AST_FLAG_ARROW_BUILT));
    ast_t* tup = ast_childidx(inner_arrow, 1);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(tup));
    ASSERT_EQ(TK_REF, type_cap(ast_child(tup)));
    ast_free_unattached(arg);
  }
}


TEST_F(ViewpointOriginTest, RecursiveAliasViewpointReduceModifiedAndViewCtx)
{
  const char* src =
    "class Foo\n"
    "class C\n"
    "class Box[A]\n"
    "type Mix is (Foo box | Foo val)\n"
    "type ConstFoo[X] is Foo box\n"
    "type Id[X: Any #any] is X\n"
    "type Rec is (None | Box[box->Rec])\n"
    "type RecP[X] is (None | Box[box->RecP[X]])\n"
    "primitive P\n"
    "  fun f[B: Any #any](\n"
    "    foo_ref: Foo ref,\n"
    "    foo_box: Foo box,\n"
    "    foo_iso_e: Foo iso^,\n"
    "    mix_v: Mix,\n"
    "    mix_u: (Foo box | Foo val),\n"
    "    b_tp: B,\n"
    "    rec_v: Rec,\n"
    "    recp_v: RecP[Foo box],\n"
    "    cf_left: ConstFoo[Rec],\n"
    "    id_hold: Box[box->(Id[B] | Rec)],\n"
    "    c_ref: C ref)\n"
    "  =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* foo_ref = type_of("foo_ref");
  ast_t* foo_box = type_of("foo_box");
  ast_t* foo_iso_e = type_of("foo_iso_e");
  ast_t* mix_v = type_of("mix_v");
  ast_t* mix_u = type_of("mix_u");
  ast_t* b_tp = type_of("b_tp");
  ast_t* rec_v = type_of("rec_v");
  ast_t* recp_v = type_of("recp_v");
  ast_t* cf_left = type_of("cf_left");
  ast_t* c_ref = type_of("c_ref");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(mix_v));
  auto make_recp_with = [&](ast_t* arg) -> ast_t* {
    ast_t* copy = ast_dup(recp_v);
    ast_t* targs = ast_childidx(copy, 1);
    ast_t* old = ast_child(targs);
    ast_replace(&old, arg);
    return copy;
  };

  // Recursive alias only on the left of an inner arrow does not defer
  // viewpoint_reduce when in_typeargs is true.
  {
    ast_t* inner = make_arrow(cf_left, ast_dup(cf_left), ast_dup(c_ref));
    ast_t* outer = make_arrow(cf_left, ast_from(cf_left, TK_BOX), inner);
    ast_t* reduced = viewpoint_reduce(outer, ast_child(outer), true, &opt);
    ASSERT_NE((void*)NULL, reduced);
    ASSERT_EQ(TK_NOMINAL, ast_id(reduced));
    ASSERT_EQ(TK_BOX, type_cap(reduced));
    ast_free_unattached(reduced);
    ast_free_unattached(outer);
  }

  // Compiler-built deferred arrows with an alias-to-mixed-union left side
  // preserve the alias (avoiding AST blowup) while staying equivalent to the
  // direct union under box->, outer, and ref->.
  {
    ast_t* a1 = make_arrow(mix_v, ast_from(mix_v, TK_BOX),
      make_arrow(mix_v, ast_dup(mix_v), ast_dup(rec_v)));
    ast_t* a2 = make_arrow(mix_u, ast_from(mix_u, TK_BOX),
      make_arrow(mix_u, ast_dup(mix_u), ast_dup(rec_v)));
    ast_t* r1 = viewpoint_reduce(a1, ast_child(a1), true, &opt);
    ast_t* r2 = viewpoint_reduce(a2, ast_child(a2), true, &opt);
    ASSERT_NE((void*)NULL, r1);
    ASSERT_NE((void*)NULL, r2);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(ast_childidx(r1, 1))));
    ASSERT_TRUE(is_eqtype(r1, r2, NULL, &opt));
    ast_free_unattached(r1);
    ast_free_unattached(r2);
    ast_free_unattached(a1);
    ast_free_unattached(a2);

    ast_t* o1 = make_arrow(mix_v, ast_dup(mix_v), ast_dup(rec_v));
    ast_t* o2 = make_arrow(mix_u, ast_dup(mix_u), ast_dup(rec_v));
    ast_t* rm = make_arrow(mix_v, ast_from(mix_v, TK_REF),
      make_arrow(mix_v, ast_dup(mix_v), ast_dup(rec_v)));
    ast_t* ro1 = viewpoint_reduce(o1, ast_child(o1), true, &opt);
    ast_t* ro2 = viewpoint_reduce(o2, ast_child(o2), true, &opt);
    ast_t* rrm = viewpoint_reduce(rm, ast_child(rm), true, &opt);
    ASSERT_NE((void*)NULL, ro1);
    ASSERT_NE((void*)NULL, ro2);
    ASSERT_NE((void*)NULL, rrm);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(ro1)));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(rrm)));
    ASSERT_TRUE(is_eqtype(ro1, ro2, NULL, &opt));
    ASSERT_TRUE(is_eqtype(rrm, ro2, NULL, &opt));
    ast_t* op1 = viewpoint_open(ro1, &opt);
    ast_t* op2 = viewpoint_open(ro2, &opt);
    ASSERT_NE((void*)NULL, op1);
    ASSERT_NE((void*)NULL, op2);
    ASSERT_TRUE(type_same_tree(op1, op2));
    ast_free_unattached(op1);
    ast_free_unattached(op2);
    ast_free_unattached(ro1);
    ast_free_unattached(ro2);
    ast_free_unattached(rrm);
    ast_free_unattached(o1);
    ast_free_unattached(o2);
    ast_free_unattached(rm);
  }

  {
    SCOPED_TRACE("ref-> over mixed-union left reduces inner arrow");
    ast_t* inner_c = make_arrow(c_ref, ast_from(c_ref, TK_BOX), ast_dup(c_ref));
    ast_t* u_left = ast_from(c_ref, TK_UNIONTYPE);
    ast_append(u_left, inner_c);
    ast_append(u_left, ast_dup(ast_childidx(mix_u, 1)));
    ast_t* inner = make_arrow(c_ref, u_left, ast_dup(rec_v));
    ast_t* outer = make_arrow(c_ref, ast_from(c_ref, TK_REF), inner);
    ast_t* res = viewpoint_reduce(outer, ast_child(outer), true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ast_t* res_left = ast_child(res);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(res_left));
    ast_t* first_m = ast_child(res_left);
    ASSERT_EQ(TK_NOMINAL, ast_id(first_m));
    ASSERT_EQ(TK_BOX, type_cap(first_m));
    ast_free_unattached(res);
    ast_free_unattached(outer);
  }

  {
    SCOPED_TRACE("explicit_left override and opened typeparam leaf");
    ast_t* arr = make_arrow(foo_box, ast_dup(foo_box), ast_dup(rec_v));
    ast_t* res = viewpoint_reduce(arr, foo_iso_e, true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ast_t* res_left = ast_child(res);
    ASSERT_EQ(TK_ISO, ast_id(res_left));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(res_left));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res);

    ast_t* res_mix = viewpoint_reduce(arr, mix_u, true, &opt);
    ASSERT_NE((void*)NULL, res_mix);
    ASSERT_EQ(TK_ARROW, ast_id(res_mix));
    ASSERT_EQ(TK_UNIONTYPE, ast_id(ast_child(res_mix)));
    ASSERT_TRUE(ast_checkflag(res_mix, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res_mix);
    ast_free_unattached(arr);

    ast_t* id_b = ast_child(ast_childidx(
      ast_child(ast_childidx(type_of("id_hold"), 2)), 1));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(id_b));
    ast_t* leaf_arr = make_arrow(rec_v, ast_dup(id_b), ast_dup(rec_v));
    ast_t* leaf_res = viewpoint_reduce(leaf_arr, ast_child(leaf_arr), true,
      &opt);
    ASSERT_NE((void*)NULL, leaf_res);
    ASSERT_EQ(TK_ARROW, ast_id(leaf_res));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(leaf_res)));
    ast_free_unattached(leaf_res);
    ast_free_unattached(leaf_arr);
  }

  {
    SCOPED_TRACE("outer modified ref arrow");
    ast_t* arr = make_arrow(foo_ref, ast_dup(foo_ref), ast_dup(rec_v));
    ast_arrow_mark_provenance(arr);
    arrow_mods_append(arr, CAP_EPH_ALIAS, arr);
    ast_t* res = viewpoint_reduce(arr, foo_ref, true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_REF, ast_id(ast_child(res)));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ASSERT_FALSE(arrow_mods_empty(res));
    ast_free_unattached(res);
    ast_free_unattached(arr);
  }

  {
    SCOPED_TRACE("outer modified ref arrow with inner concrete arrow");
    ast_t* inner = make_arrow(foo_box, ast_dup(foo_box), ast_dup(rec_v));
    ast_arrow_mark_provenance(inner);
    ast_t* arr = make_arrow(foo_ref, ast_dup(foo_ref), inner);
    ast_arrow_mark_provenance(arr);
    arrow_mods_append(arr, CAP_EPH_ALIAS, arr);
    ast_t* res = viewpoint_reduce(arr, foo_ref, true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_REF, ast_id(ast_child(res)));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ast_t* res_inner = ast_childidx(res, 1);
    ASSERT_EQ(TK_ARROW, ast_id(res_inner));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_inner)));
    ASSERT_FALSE(ast_checkflag(res_inner, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res);
    ast_free_unattached(arr);
  }

  {
    SCOPED_TRACE("unmodified ref arrow over modified ref arrow");
    ast_t* inner = make_arrow(foo_ref, ast_dup(foo_ref), ast_dup(rec_v));
    ast_arrow_mark_provenance(inner);
    arrow_mods_append(inner, CAP_EPH_ALIAS, inner);
    ast_t* arr = make_arrow(foo_ref, ast_dup(foo_ref), inner);
    ast_arrow_mark_provenance(arr);
    ast_t* res = viewpoint_reduce(arr, foo_ref, true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_REF, ast_id(ast_child(res)));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ASSERT_FALSE(arrow_mods_empty(res));
    ast_free_unattached(res);
    ast_free_unattached(arr);
  }

  {
    SCOPED_TRACE("inner modified ref, inner dead view_ctx, left-nested arrow");
    ast_t* inner_mod = make_arrow(foo_ref, ast_dup(foo_ref), ast_dup(rec_v));
    ast_arrow_mark_provenance(inner_mod);
    arrow_mods_append(inner_mod, CAP_EPH_ALIAS, inner_mod);
    ast_t* outer_mod = make_arrow(foo_box, ast_dup(foo_box), inner_mod);
    ast_t* res_mod = viewpoint_reduce(outer_mod, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_mod);
    ASSERT_EQ(TK_ARROW, ast_id(res_mod));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_mod)));
    ast_t* r_in = ast_childidx(res_mod, 1);
    ASSERT_EQ(TK_ARROW, ast_id(r_in));
    ASSERT_EQ(TK_REF, ast_id(ast_child(r_in)));
    ASSERT_FALSE(ast_checkflag(r_in, AST_FLAG_ARROW_BUILT));
    ASSERT_FALSE(arrow_mods_empty(r_in));
    ast_free_unattached(res_mod);
    ast_free_unattached(outer_mod);

    ast_t* inner_ctx = make_arrow(foo_box, ast_dup(foo_box), ast_dup(rec_v));
    ast_t* ictx = ast_from(inner_ctx, TK_VIEWCTX);
    ast_append(ictx, ast_dup(rec_v));
    ast_arrow_set_view_ctx(inner_ctx, ictx);
    ast_t* outer_ctx = make_arrow(foo_box, ast_dup(foo_box), inner_ctx);
    ast_t* res_ctx = viewpoint_reduce(outer_ctx, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_ctx);
    ast_t* r_ctx_in = ast_childidx(res_ctx, 1);
    ASSERT_EQ(TK_ARROW, ast_id(r_ctx_in));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(r_ctx_in)));
    ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(r_ctx_in));
    ast_free_unattached(res_ctx);
    ast_free_unattached(outer_ctx);

    ast_t* left_arr = make_arrow(foo_ref, ast_dup(foo_ref), ast_dup(foo_box));
    ast_t* inner_la = make_arrow(foo_box, left_arr, ast_dup(rec_v));
    ast_t* outer_la = make_arrow(foo_box, ast_dup(foo_box), inner_la);
    ast_t* res_la = viewpoint_reduce(outer_la, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_la);
    ast_t* r_la_in = ast_childidx(res_la, 1);
    ASSERT_EQ(TK_ARROW, ast_id(r_la_in));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(r_la_in)));
    ast_free_unattached(res_la);
    ast_free_unattached(outer_la);

    ast_t* left_arr2 = make_arrow(foo_ref, ast_dup(foo_ref), ast_dup(foo_box));
    ast_t* inner_la2 = make_arrow(foo_box, left_arr2, ast_dup(rec_v));
    ast_t* outer_la2 = make_arrow(foo_ref, ast_dup(foo_ref), inner_la2);
    ast_t* res_la2 = viewpoint_reduce(outer_la2, foo_ref, true, &opt);
    ASSERT_NE((void*)NULL, res_la2);
    ASSERT_EQ(TK_ARROW, ast_id(res_la2));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_la2)));
    ast_free_unattached(res_la2);
    ast_free_unattached(outer_la2);

    ast_t* left_box = make_arrow(foo_box, ast_dup(foo_box), ast_dup(foo_ref));
    ast_t* inner_lb = make_arrow(foo_box, left_box, ast_dup(rec_v));
    ast_t* outer_lb = make_arrow(foo_box, ast_dup(foo_box), inner_lb);
    ast_t* res_lb = viewpoint_reduce(outer_lb, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_lb);
    ast_t* r_lb_in = ast_childidx(res_lb, 1);
    ASSERT_EQ(TK_ARROW, ast_id(r_lb_in));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(r_lb_in)));
    ast_free_unattached(res_lb);
    ast_free_unattached(outer_lb);
  }

  {
    SCOPED_TRACE("outer and inner view_ctx drop and normalize");
    ast_t* arr_box = make_arrow(foo_box, ast_dup(foo_box), ast_dup(rec_v));
    ast_t* ctx = ast_from(arr_box, TK_VIEWCTX);
    ast_append(ctx, ast_dup(rec_v));
    ast_arrow_set_view_ctx(arr_box, ctx);
    ast_t* res_box = viewpoint_reduce(arr_box, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_box);
    ASSERT_EQ(TK_ARROW, ast_id(res_box));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_box)));
    ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(res_box));
    ast_free_unattached(res_box);
    ast_free_unattached(arr_box);

    ast_t* bare_box = make_arrow(foo_box, ast_from(foo_box, TK_BOX),
      ast_dup(rec_v));
    ast_setflag(bare_box, AST_FLAG_ARROW_BUILT);
    ast_t* bctx = ast_from(bare_box, TK_VIEWCTX);
    ast_append(bctx, ast_dup(rec_v));
    ast_arrow_set_view_ctx(bare_box, bctx);
    ast_t* res_bbox = viewpoint_reduce(bare_box, ast_child(bare_box), true,
      &opt);
    ASSERT_NE((void*)NULL, res_bbox);
    ASSERT_EQ(TK_ARROW, ast_id(res_bbox));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_bbox)));
    ASSERT_FALSE(ast_checkflag(res_bbox, AST_FLAG_ARROW_BUILT));
    ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(res_bbox));
    ast_free_unattached(res_bbox);
    ast_free_unattached(bare_box);

    ast_t* bare_mref = make_arrow(foo_ref, ast_from(foo_ref, TK_REF),
      ast_dup(rec_v));
    ast_setflag(bare_mref, AST_FLAG_ARROW_BUILT);
    arrow_mods_append(bare_mref, CAP_EPH_ALIAS, bare_mref);
    ast_t* rctx = ast_from(bare_mref, TK_VIEWCTX);
    ast_append(rctx, ast_dup(rec_v));
    ast_arrow_set_view_ctx(bare_mref, rctx);
    ast_t* res_bmref = viewpoint_reduce(bare_mref, ast_child(bare_mref), true,
      &opt);
    ASSERT_NE((void*)NULL, res_bmref);
    ASSERT_EQ(TK_ARROW, ast_id(res_bmref));
    ASSERT_EQ(TK_REF, ast_id(ast_child(res_bmref)));
    ASSERT_FALSE(ast_checkflag(res_bmref, AST_FLAG_ARROW_BUILT));
    ASSERT_FALSE(arrow_mods_empty(res_bmref));
    ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(res_bmref));
    ast_free_unattached(res_bmref);
    ast_free_unattached(bare_mref);

    ast_t* arr_ref = make_arrow(foo_ref, ast_dup(foo_ref), ast_dup(rec_v));
    ast_t* ctx2 = ast_from(arr_ref, TK_VIEWCTX);
    ast_append(ctx2, ast_dup(rec_v));
    ast_arrow_set_view_ctx(arr_ref, ctx2);
    ast_t* res_ref = viewpoint_reduce(arr_ref, foo_ref, true, &opt);
    ASSERT_NE((void*)NULL, res_ref);
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(res_ref));
    ast_free_unattached(res_ref);
    ast_free_unattached(arr_ref);

    ast_t* arr_eph = make_arrow(foo_iso_e, ast_dup(foo_iso_e), ast_dup(rec_v));
    ast_t* ctx3 = ast_from(arr_eph, TK_VIEWCTX);
    ast_append(ctx3, make_arrow(foo_box, ast_dup(foo_box), ast_dup(b_tp)));
    ast_arrow_set_view_ctx(arr_eph, ctx3);
    ast_t* res_eph = viewpoint_reduce(arr_eph, foo_iso_e, true, &opt);
    ASSERT_NE((void*)NULL, res_eph);
    ASSERT_EQ(TK_ARROW, ast_id(res_eph));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(res_eph)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(res_eph)));
    ASSERT_FALSE(ast_checkflag(res_eph, AST_FLAG_ARROW_BUILT));
    ast_t* kept_ctx = ast_arrow_view_ctx(res_eph);
    ASSERT_NE((void*)NULL, kept_ctx);
    ast_t* ctx_leaf = ast_child(kept_ctx);
    ASSERT_EQ(TK_ARROW, ast_id(ctx_leaf));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(ctx_leaf)));
    ast_free_unattached(res_eph);

    ast_t* outer_eph = make_arrow(foo_box, ast_dup(foo_box), arr_eph);
    ast_t* res_oeph = viewpoint_reduce(outer_eph, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_oeph);
    ast_t* inner_eph = ast_childidx(res_oeph, 1);
    ASSERT_EQ(TK_ARROW, ast_id(inner_eph));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(inner_eph)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(inner_eph)));
    ASSERT_FALSE(ast_checkflag(inner_eph, AST_FLAG_ARROW_BUILT));
    ast_t* inner_ctx = ast_arrow_view_ctx(inner_eph);
    ASSERT_NE((void*)NULL, inner_ctx);
    ast_t* inner_ctx_leaf = ast_child(inner_ctx);
    ASSERT_EQ(TK_ARROW, ast_id(inner_ctx_leaf));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(inner_ctx_leaf)));
    ast_free_unattached(res_oeph);
    ast_free_unattached(outer_eph);
  }

  {
    SCOPED_TRACE("outer and inner recorded-steps arrows");
    ast_t* inner_arg = make_arrow(foo_box, ast_dup(foo_box), ast_dup(rec_v));
    ast_t* recp = make_recp_with(inner_arg);
    ast_t* rec_arr = make_arrow(recp, ast_from(recp, TK_REF), recp);
    ast_setflag(rec_arr, AST_FLAG_RECORDED_STEPS);
    arrow_mods_append(rec_arr, CAP_EPH_ALIAS, rec_arr);
    ast_t* res = viewpoint_reduce(rec_arr, ast_child(rec_arr), true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_TRUE(ast_checkflag(res, AST_FLAG_RECORDED_STEPS));
    ASSERT_EQ(TK_REF, ast_id(ast_child(res)));
    ast_t* res_arg = ast_child(ast_childidx(ast_childidx(res, 1), 1));
    ASSERT_EQ(TK_ARROW, ast_id(res_arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_arg)));
    ast_free_unattached(res);

    ast_t* outer_rec = make_arrow(foo_box, ast_dup(foo_box), rec_arr);
    ast_t* res_outer = viewpoint_reduce(outer_rec, foo_box, true, &opt);
    ASSERT_NE((void*)NULL, res_outer);
    ASSERT_EQ(TK_ARROW, ast_id(res_outer));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_outer)));
    ast_t* inner_res = ast_childidx(res_outer, 1);
    ASSERT_EQ(TK_ARROW, ast_id(inner_res));
    ASSERT_TRUE(ast_checkflag(inner_res, AST_FLAG_RECORDED_STEPS));
    ast_t* inner_res_arg =
      ast_child(ast_childidx(ast_childidx(inner_res, 1), 1));
    ASSERT_EQ(TK_ARROW, ast_id(inner_res_arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(inner_res_arg)));
    ast_free_unattached(res_outer);
    ast_free_unattached(outer_rec);
  }
}


TEST_F(ViewpointOriginTest, RecursiveAliasViewpointReduceUniformCompoundOrigins)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "interface I1\n"
    "interface I2\n"
    "class Box[A]\n"
    "type AliasBox is Foo box\n"
    "type AliasRef is Foo ref\n"
    "type Rec is (None | Box[box->Rec])\n"
    "primitive P\n"
    "  fun f[B: Any #any](\n"
    "    foo_ref: Foo ref,\n"
    "    foo_box: Foo box,\n"
    "    foo_val: Foo val,\n"
    "    foo_iso: Foo iso,\n"
    "    foo_trn: Foo trn,\n"
    "    foo_iso_e: Foo iso^,\n"
    "    bar_box: Bar box,\n"
    "    bar_ref: Bar ref,\n"
    "    bar_val: Bar val,\n"
    "    bar_iso: Bar iso,\n"
    "    bar_trn: Bar trn,\n"
    "    bar_trn_a: Bar trn!,\n"
    "    alias_box: AliasBox,\n"
    "    alias_ref: AliasRef,\n"
    "    isect_box: (I1 box & I2 box),\n"
    "    i1_box: I1 box,\n"
    "    i2_val: I2 val,\n"
    "    b_tp: B,\n"
    "    rec_v: Rec)\n"
    "  =>\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* foo_ref = type_of("foo_ref");
  ast_t* foo_box = type_of("foo_box");
  ast_t* foo_val = type_of("foo_val");
  ast_t* foo_iso = type_of("foo_iso");
  ast_t* foo_trn = type_of("foo_trn");
  ast_t* foo_iso_e = type_of("foo_iso_e");
  ast_t* bar_box = type_of("bar_box");
  ast_t* bar_ref = type_of("bar_ref");
  ast_t* bar_val = type_of("bar_val");
  ast_t* bar_iso = type_of("bar_iso");
  ast_t* bar_trn = type_of("bar_trn");
  ast_t* bar_trn_a = type_of("bar_trn_a");
  ast_t* alias_box = type_of("alias_box");
  ast_t* alias_ref = type_of("alias_ref");
  ast_t* isect_box = type_of("isect_box");
  ast_t* isect_mix = ast_from(isect_box, TK_ISECTTYPE);
  ast_append(isect_mix, ast_dup(type_of("i1_box")));
  ast_append(isect_mix, ast_dup(type_of("i2_val")));
  ast_t* b_tp = type_of("b_tp");
  ast_t* rec_v = type_of("rec_v");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(alias_box));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(alias_ref));

  struct compound_case_t
  {
    const char* name;
    ast_t* left_a;
    ast_t* left_b;
    token_id expect_result;
    token_id expect_left;
  };

  const compound_case_t cases[] = {
    {"union_box", foo_box, bar_box, TK_ARROW, TK_BOX},
    {"union_box_trn_a", foo_box, bar_trn_a, TK_ARROW, TK_BOX},
    {"union_val", foo_val, bar_val, TK_ARROW, TK_VAL},
    {"union_iso", foo_iso, bar_iso, TK_ARROW, TK_ISO},
    {"union_trn", foo_trn, bar_trn, TK_ARROW, TK_TRN},
    {"union_ref", foo_ref, bar_ref, TK_TYPEALIASREF, TK_NONE},
    {"union_alias_box", alias_box, bar_box, TK_ARROW, TK_BOX},
    {"union_alias_ref", alias_ref, bar_ref, TK_TYPEALIASREF, TK_NONE},
    {"isect_box", isect_box, NULL, TK_ARROW, TK_BOX},
    {"union_mix", foo_box, bar_val, TK_ARROW, TK_UNIONTYPE},
    {"union_eph", foo_box, foo_iso_e, TK_ARROW, TK_UNIONTYPE},
    {"union_tp", foo_box, b_tp, TK_ARROW, TK_UNIONTYPE},
    {"isect_mix", isect_mix, NULL, TK_ARROW, TK_ISECTTYPE},
  };

  for(const auto& tc : cases)
  {
    SCOPED_TRACE(tc.name);
    ast_t* origin = NULL;

    if(tc.left_b != NULL)
    {
      origin = ast_from(tc.left_a, TK_UNIONTYPE);
      ast_append(origin, ast_dup(tc.left_a));
      ast_append(origin, ast_dup(tc.left_b));
    } else {
      origin = ast_dup(tc.left_a);
    }

    ast_t* arr = make_arrow(origin, ast_dup(origin), ast_dup(rec_v));
    ast_t* res = viewpoint_reduce(arr, origin, true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(tc.expect_result, ast_id(res));

    if(tc.expect_result == TK_ARROW)
      ASSERT_EQ(tc.expect_left, ast_id(ast_child(res)));

    ast_free_unattached(res);
    ast_free_unattached(arr);
    ast_free_unattached(origin);
  }

  ast_free_unattached(isect_mix);
}


TEST_F(ViewpointOriginTest, RecursiveAliasDeferredContainerExposureCompilesIR)
{
  const char* src =
    "class Foo\n"
    "class C\n"
    "interface A\n"
    "interface B\n"
    "interface D\n"
    "class Box[X: Any #any*]\n"
    "class BoxStep[X: Any #any*, Y: Any #any* = X!, Z: Any #any* = ref->Y]\n"
    "class BoxStepU[X: Any #any*, Y: Any #any* = X!,\n"
    "  Z: Any #any* = ref->(Y | U8), W: Any #any* = (Y | U8)]\n"
    "class BoxNested[\n"
    "  X: Any #any* = RecIso^,\n"
    "  Y: Any #any* = X!,\n"
    "  P1: Any #any* = RecP[Y]^,\n"
    "  D1: Any #any* = P1!,\n"
    "  E1: Any #any* = ref->D1]\n"
    "type Rec is (None | Box[box->Rec])\n"
    "type RecIso is (None | Foo iso | Box[box->RecIso])\n"
    "type RecP[X: Any #any*] is (None | Box[box->RecP[X]])\n"
    "class G[U: Foo #read]\n"
    "  fun f(x: Box[U->(box->C ref | Rec)]) => None\n"
    "primitive P\n"
    "  fun f(\n"
    "    x1: Box[ref->(box->C ref | Rec)],\n"
    "    x2: Box[ref->RecP[box->C ref]],\n"
    "    x3: Box[ref->(ref->(ref->(C box | None) | U8) | Rec)],\n"
    "    x4: Box[ref->(ref->(ref->(C box | None) | U8), Rec)],\n"
    "    x5: Box[ref->(ref->((ref->(C box | None) | U8), I8), Rec)],\n"
    "    x6: Box[ref->(ref->((ref->(A box & B box) & D box) | U8), Rec)],\n"
    "    x7: BoxStep[RecIso^],\n"
    "    x8: BoxStep[RecP[box->C ref]^],\n"
    "    x9: BoxStepU[RecIso^],\n"
    "    x10: BoxNested,\n"
    "    g: G[Foo ref])\n"
    "  =>\n"
    "    g.f(Box[(C box | Rec)])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(\n"
    "      Box[(C box | Rec)],\n"
    "      Box[RecP[C box]],\n"
    "      Box[(C box | None | U8 | Rec)],\n"
    "      Box[((C box | None | U8), Rec)],\n"
    "      Box[(((C box | None | U8), I8), Rec)],\n"
    "      Box[(((A box & B box & D box) | U8), Rec)],\n"
    "      BoxStep[RecIso^],\n"
    "      BoxStep[RecP[box->C ref]^],\n"
    "      BoxStepU[RecIso^],\n"
    "      BoxNested,\n"
    "      G[Foo ref])\n";

  DO(test_compile(src, "ir"));

  auto assert_flat_no_arrow = [](ast_t* node, auto& self) -> void {
    token_id id = ast_id(node);
    ASSERT_NE(TK_ARROW, id);
    for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    {
      if((id == TK_UNIONTYPE) || (id == TK_ISECTTYPE))
        ASSERT_NE(id, ast_id(c));
      self(c, self);
    }
  };

  for(const char* name : {"x1", "x2", "x3", "x4", "x5", "x6"})
  {
    SCOPED_TRACE(name);
    ast_t* arg = ast_child(ast_childidx(type_of(name), 2));
    assert_flat_no_arrow(arg, assert_flat_no_arrow);
  }

  ast_t* x7_args = ast_childidx(type_of("x7"), 2);
  ast_t* y7_arg = ast_childidx(x7_args, 1);
  ast_t* z7_arg = ast_childidx(x7_args, 2);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(z7_arg));
  ASSERT_EQ((size_t)3, ast_childcount(z7_arg));
  ASSERT_TRUE(type_same_tree(z7_arg, y7_arg));

  ast_t* x8_args = ast_childidx(type_of("x8"), 2);
  ast_t* y8_arg = ast_childidx(x8_args, 1);
  ast_t* z8_arg = ast_childidx(x8_args, 2);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(z8_arg));
  ASSERT_TRUE(type_same_tree(z8_arg, y8_arg));

  ast_t* x9_args = ast_childidx(type_of("x9"), 2);
  ast_t* z9_arg = ast_childidx(x9_args, 2);
  ast_t* w9_arg = ast_childidx(x9_args, 3);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(z9_arg));
  ASSERT_EQ((size_t)4, ast_childcount(z9_arg));
  for(ast_t* c = ast_child(z9_arg); c != NULL; c = ast_sibling(c))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(c));
    ASSERT_NE(TK_ARROW, ast_id(c));
  }
  ASSERT_TRUE(type_same_tree(z9_arg, w9_arg));

  ast_t* x10_args = ast_childidx(type_of("x10"), 2);
  ast_t* e10_arg = ast_childidx(x10_args, 4);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(e10_arg));
  ast_t* e10_box = NULL;
  for(ast_t* m = ast_child(e10_arg); m != NULL; m = ast_sibling(m))
  {
    if((ast_id(m) == TK_NOMINAL) &&
      (strcmp(ast_name(ast_childidx(m, 1)), "Box") == 0))
      e10_box = m;
  }
  ASSERT_NE((void*)NULL, e10_box);
  ast_t* e10_recp = ast_childidx(ast_child(ast_childidx(e10_box, 2)), 1);
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(e10_recp));
  ast_t* e10_inner = ast_child(ast_childidx(e10_recp, 1));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(e10_inner));
  ASSERT_EQ((size_t)3, ast_childcount(e10_inner));
  for(ast_t* c = ast_child(e10_inner); c != NULL; c = ast_sibling(c))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(c));
    ASSERT_NE(TK_ARROW, ast_id(c));
  }

  ast_t* recv = type_of("g");
  deferred_reification_t* find = lookup(&opt, recv, recv,
    stringtab(opt.strtab, "f"));
  ASSERT_NE((void*)NULL, find);
  ast_t* fun = deferred_reify_method_def(find, find->ast, &opt);
  deferred_reify_free(find);
  ASSERT_NE((void*)NULL, fun);
  ast_t* gx_type = ast_childidx(ast_child(ast_childidx(fun, 3)), 1);
  ast_t* gx_arg = ast_child(ast_childidx(gx_type, 2));
  assert_flat_no_arrow(gx_arg, assert_flat_no_arrow);
  ast_free_unattached(fun);
}


TEST_F(ViewpointOriginTest, NonRecordedModifiedRefArrowCapturedCompilesIR)
{
  // Reifying a modified recursive-alias viewpoint to a `ref` receiver produces
  // a non-recorded `(ref->...)!` arrow whose inner deferred arrows must not be
  // prematurely exposed by lambda capture flattening.
  const char* src =
    "class Foo\n"
    "class Box[A]\n"
    "  let x: (A | None) = None\n"
    "  new create() => None\n"
    "type Rec is (String iso | Box[box->Rec])\n"
    "type Wrap[X: Any #any] is Box[X!]\n"
    "class G[U: Foo #read]\n"
    "  fun box make(): box->Wrap[U->(Rec | box->String ref)] ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let g: G[Foo ref] = G[Foo ref]\n"
    "      let b = g.make()?\n"
    "      let cap = {()(b) => None}\n"
    "      cap()\n"
    "    end\n";

  DO(test_compile(src, "ir"));

  ast_t* b_type = type_of("b");
  ASSERT_NE((void*)NULL, b_type);
  ASSERT_EQ(TK_NOMINAL, ast_id(b_type));
  ast_t* b_arg = ast_child(ast_childidx(b_type, 2));
  ASSERT_EQ(TK_ARROW, ast_id(b_arg));
  ASSERT_EQ(TK_REF, ast_id(ast_child(b_arg)));
  ASSERT_FALSE(ast_checkflag(b_arg, AST_FLAG_RECORDED_STEPS));
  ASSERT_FALSE(arrow_mods_empty(b_arg));
}


TEST_F(ViewpointOriginTest, ReplaceThisAndTraitRefStripHoistsFlatUnion)
{
  const char* src =
    "class C\n"
    "class Box[X]\n"
    "type Rec is (None | Box[box->Rec])\n"
    "trait Tr[U: C #read]\n"
    "  fun box m(x: Box[(U->(C ref | Rec) | U8)]) => None\n"
    "class Impl is Tr[C ref]\n"
    "class Holder\n"
    "  fun box make(): Box[(this->(C ref | Rec) | U8)] =>\n"
    "    Box[(this->(C ref | Rec) | U8)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    let b: Box[(C ref | Rec | U8)] = h.make()\n"
    "    let b2 = h.make()\n"
    "    let impl: Impl box = Impl\n"
    "    impl.m(b)\n";

  DO(test_compile(src, "ir"));

  ast_t* b2_arg = ast_child(ast_childidx(type_of("b2"), 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(b2_arg));
  ASSERT_EQ((size_t)3, ast_childcount(b2_arg));
  for(ast_t* c = ast_child(b2_arg); c != NULL; c = ast_sibling(c))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(c));
    ASSERT_NE(TK_ARROW, ast_id(c));
  }

  ast_t* recv = type_of("impl");
  deferred_reification_t* find = lookup(&opt, recv, recv,
    stringtab(opt.strtab, "m"));
  ASSERT_NE((void*)NULL, find);
  ast_t* fun = deferred_reify_method_def(find, find->ast, &opt);
  deferred_reify_free(find);
  ASSERT_NE((void*)NULL, fun);
  ast_t* x_type = ast_childidx(ast_child(ast_childidx(fun, 3)), 1);
  ast_t* m_arg = ast_child(ast_childidx(x_type, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(m_arg));
  ASSERT_EQ((size_t)3, ast_childcount(m_arg));
  for(ast_t* c = ast_child(m_arg); c != NULL; c = ast_sibling(c))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(c));
    ASSERT_NE(TK_ARROW, ast_id(c));
  }
  ast_free_unattached(fun);
}


TEST_F(ViewpointOriginTest, TraitReduceViewpointsHoistsAndReducesLeft)
{
  const char* src =
    "class C\n"
    "class Foo\n"
    "class Bar\n"
    "class Box[X]\n"
    "class BoxStar[X: Any #any*]\n"
    "type BoxBar is Bar box\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "trait TrHoist1[U: C #read]\n"
    "  fun m[V: U](x: Box[(V->(C ref | U16) | U8)])\n"
    "trait TrHoist2\n"
    "  fun m[V: C ref](x: Box[(C ref | U16 | U8)])\n"
    "trait ImplHoist is (TrHoist1[C ref] & TrHoist2)\n"
    "trait TrLeft[U: Foo #read, B: Any #any]\n"
    "  fun m[V: U](x: Box[V->View[V->Bar box, B]])\n"
    "  fun n[V: U](x: Box[V->View[V->Bar ref, B]])\n"
    "trait TrBox2[B: Any #any]\n"
    "  fun m[V: Foo box](x: Box[V->(box->B)])\n"
    "  fun n[V: Foo box](x: Box[V->(V->B)])\n"
    "trait ImplBox[B: Any #any] is (TrLeft[Foo box, B] & TrBox2[B])\n"
    "trait TrRef2[B: Any #any]\n"
    "  fun m[V: Foo ref](x: Box[box->B])\n"
    "  fun n[V: Foo ref](x: Box[B])\n"
    "trait ImplRef[B: Any #any] is (TrLeft[Foo ref, B] & TrRef2[B])\n"
    "trait TrOpenArrow[U: Foo #read, B: Any #any]\n"
    "  fun m[V: U](x: Box[V->View[V->BoxBar, B]])\n"
    "trait TrOpenArrow2[B: Any #any]\n"
    "  fun m[V: Foo box](x: Box[V->(box->B)])\n"
    "trait ImplOpenArrow[B: Any #any] is\n"
    "  (TrOpenArrow[Foo box, B] & TrOpenArrow2[B])\n"
    "trait TrExpLeft1[U: Foo #read, B: Any #any]\n"
    "  fun m[V: U](x: BoxStar[V->View[Box[V->Bar ref] iso^, B]])\n"
    "trait TrExpLeft2[B: Any #any]\n"
    "  fun m[V: Foo ref](x: BoxStar[V->View[Box[Bar ref] iso^, B]])\n"
    "trait ImplExpLeft[B: Any #any] is\n"
    "  (TrExpLeft1[Foo ref, B] & TrExpLeft2[B])\n"
    "type RecIso is (None | C iso | BoxStar[box->RecIso])\n"
    "type RecArg[A: Any #any] is\n"
    "  (None | C iso | BoxStar[A] | BoxStar[box->RecArg[A]])\n"
    "type Step[X: Any #any*, Y: Any #any* = X!] is Y\n"
    "trait TrStepBase[U: C #read, X: Any #any* = RecIso^,\n"
    "  Y: Any #any* = X!]\n"
    "  fun m[V: U](x: BoxStar[V->Y])\n"
    "  fun n[V: U](x: BoxStar[V->(Y | U8)])\n"
    "trait TrStep1[U: C #read] is TrStepBase[U]\n"
    "trait TrStep2\n"
    "  fun m[V: C ref](x: BoxStar[(None | C iso | BoxStar[box->RecIso])])\n"
    "  fun n[V: C ref](\n"
    "    x: BoxStar[(None | C iso | BoxStar[box->RecIso] | U8)])\n"
    "trait ImplStep is (TrStep1[C ref] & TrStep2)\n"
    "trait TrStepInner1[U: Foo #read]\n"
    "  fun m[V: U](x: BoxStar[V->Step[RecArg[V->Bar ref]^]])\n"
    "  fun n[V: U](x: BoxStar[V->(Step[RecArg[V->Bar ref]^] | U8)])\n"
    "trait TrStepInner2\n"
    "  fun m[V: Foo ref](x: BoxStar[V->Step[RecArg[Bar ref]^]])\n"
    "  fun n[V: Foo ref](x: BoxStar[V->(Step[RecArg[Bar ref]^] | U8)])\n"
    "trait ImplStepInner is (TrStepInner1[Foo ref] & TrStepInner2)\n"
    "class BoxLeftStep[L: Bar #read, X: Any #any* = RecArg[L]^,\n"
    "  Y: Any #any* = X!, Z: Any #any* = L->Y]\n"
    "trait TrLeftStep1[U: Foo #read]\n"
    "  fun m[V: U](x: BoxLeftStep[V->Bar ref])\n"
    "trait TrLeftStep2\n"
    "  fun m[V: Foo ref](x: BoxLeftStep[Bar ref])\n"
    "trait ImplLeftStep is (TrLeftStep1[Foo ref] & TrLeftStep2)\n"
    "type StepArr[L: Any #any, A: Any #any] is L->RecArg[A]\n"
    "class BoxLeftStepArrow[L: Bar #read, X: Any #any* = StepArr[L, L]^,\n"
    "  Y: Any #any* = X!]\n"
    "trait TrLeftStepArrow1[U: Foo #read]\n"
    "  fun m[V: U](x: BoxLeftStepArrow[V->Bar ref])\n"
    "trait TrLeftStepArrow2\n"
    "  fun m[V: Foo ref](x: BoxLeftStepArrow[Bar ref])\n"
    "trait ImplLeftStepArrow is\n"
    "  (TrLeftStepArrow1[Foo ref] & TrLeftStepArrow2)\n";

  TEST_COMPILE(src);
}


TEST_F(ViewpointOriginTest, UniformCompoundNominalOriginNonRecursiveCompiles)
{
  const char* src =
    "class Box[A]\n"
    "interface I1\n"
    "  fun box make[B: Any #any](x: Box[this->B]): Box[this->B]\n"
    "interface I2\n"
    "  fun box make[B: Any #any](x: Box[this->B]): Box[this->B]\n"
    "class Foo is (I1 & I2)\n"
    "  fun box make[B: Any #any](x: Box[this->B]): Box[this->B] => x\n"
    "class Bar is (I1 & I2)\n"
    "  fun box make[B: Any #any](x: Box[this->B]): Box[this->B] => x\n"
    "primitive P\n"
    "  fun f[B: Any #any](\n"
    "    ib: (I1 box & I2 box),\n"
    "    ir: (I1 ref & I2 ref),\n"
    "    ub: (Foo box | Bar box),\n"
    "    b_box: Box[box->B],\n"
    "    b_plain: Box[B])\n"
    "  =>\n"
    "    let r_ib = ib.make[B](b_box)\n"
    "    let cap_ib = {()(r_ib) => None}\n"
    "    let r_ir = ir.make[B](b_plain)\n"
    "    let cap_ir = {()(r_ir) => None}\n"
    "    let r_ub = ub.make[B](b_box)\n"
    "    let cap_ub = {()(r_ub) => None}\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* b_box = type_of("b_box");
  ASSERT_TRUE(type_same_tree(type_of("r_ib"), b_box));
  ASSERT_TRUE(type_same_tree(type_of("r_ub"), b_box));
  ASSERT_TRUE(type_same_tree(type_of("r_ir"), type_of("b_plain")));
}


TEST_F(ViewpointOriginTest, AppendAdaptedHoistsNonRecursiveNestedUnionAndIsect)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "interface I3\n"
    "class Box[X]\n"
    "trait Tr1[A]\n"
    "  fun m(x: Box[ref->(ref->(A | None) | U8)])\n"
    "  fun n(x: Box[ref->(ref->(I1 box & I2 box) & I3 box)])\n"
    "trait Tr2[A]\n"
    "  fun m(x: Box[(A | None | U8)])\n"
    "  fun n(x: Box[(I1 box & I2 box & I3 box)])\n"
    "trait Impl[A] is (Tr1[A] & Tr2[A])\n"
    "primitive P\n"
    "  fun f[A](\n"
    "    u1: Box[ref->(ref->(A | None) | U8)],\n"
    "    u2: Box[(A | None | U8)],\n"
    "    i1: Box[ref->(ref->(I1 box & I2 box) & I3 box)],\n"
    "    i2: Box[(I1 box & I2 box & I3 box)])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ASSERT_TRUE(type_same_tree(type_of("u1"), type_of("u2")));
  ASSERT_TRUE(type_same_tree(type_of("i1"), type_of("i2")));
}


TEST_F(ViewpointOriginTest, HoistSameKindChildPreservesModifiedSubject)
{
  const char* src =
    "interface I1\n"
    "interface I2\n"
    "interface I3\n"
    "interface I4\n"
    "interface I5\n"
    "primitive P\n"
    "  fun f(a: I1 box, b: I2 box, c: I3 box, d: I4 box, e: I5 box) => None\n";

  TEST_COMPILE(src);

  ast_t* a = type_of("a");
  ast_t* b = type_of("b");
  ast_t* c = type_of("c");
  ast_t* d = type_of("d");
  ast_t* e = type_of("e");

  // Do not hoist an unmarked child into a marked parent TK_ISECTTYPE.
  {
    ast_t* inner = ast_from(b, TK_ISECTTYPE);
    ast_append(inner, ast_dup(b));
    ast_append(inner, ast_dup(c));
    ast_t* parent = ast_from(a, TK_ISECTTYPE);
    ast_setflag(parent, AST_FLAG_MODIFIED_SUBJECT);
    ast_append(parent, ast_dup(a));
    ast_append(parent, inner);

    ast_t* ret = typeexpr_hoist_same_kind_child(inner);
    ASSERT_EQ(inner, ret);
    ASSERT_EQ((size_t)2, ast_childcount(parent));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(parent, 1)));
    ast_free_unattached(parent);
  }

  // Marked direct child TK_ISECTTYPE must not be hoisted into unmarked parent.
  {
    ast_t* inner = ast_from(b, TK_ISECTTYPE);
    ast_setflag(inner, AST_FLAG_MODIFIED_SUBJECT);
    ast_append(inner, ast_dup(b));
    ast_t* parent = ast_from(a, TK_ISECTTYPE);
    ast_append(parent, ast_dup(a));
    ast_append(parent, inner);

    ast_t* ret = typeexpr_hoist_same_kind_child(inner);
    ASSERT_EQ(inner, ret);
    ASSERT_EQ((size_t)2, ast_childcount(parent));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(parent, 1)));
    ASSERT_TRUE(ast_checkflag(ast_childidx(parent, 1),
      AST_FLAG_MODIFIED_SUBJECT));
    ast_free_unattached(parent);
  }

  // Marked grandchild inside an unmarked child must stay intact when the child
  // is hoisted into an unmarked parent.
  {
    ast_t* grand = ast_from(c, TK_ISECTTYPE);
    ast_setflag(grand, AST_FLAG_MODIFIED_SUBJECT);
    ast_append(grand, ast_dup(c));
    ast_t* inner = ast_from(b, TK_ISECTTYPE);
    ast_append(inner, ast_dup(b));
    ast_append(inner, grand);
    ast_t* parent = ast_from(a, TK_ISECTTYPE);
    ast_append(parent, ast_dup(a));
    ast_append(parent, inner);

    ast_t* ret = typeexpr_hoist_same_kind_child(inner);
    ASSERT_EQ(grand, ret);
    ASSERT_EQ((size_t)3, ast_childcount(parent));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(parent, 2)));
    ASSERT_TRUE(ast_checkflag(ast_childidx(parent, 2),
      AST_FLAG_MODIFIED_SUBJECT));
    ast_free_unattached(parent);
  }

  // Splicing an unmarked multi-level union child preserves order before a
  // trailing sibling and returns the last spliced sibling.
  {
    ast_t* a_copy = ast_dup(a);
    ast_t* b_copy = ast_dup(b);
    ast_t* c_copy = ast_dup(c);
    ast_t* d_copy = ast_dup(d);
    ast_t* e_copy = ast_dup(e);
    ast_t* grand = ast_from(b, TK_UNIONTYPE);
    ast_append(grand, b_copy);
    ast_append(grand, c_copy);
    ast_t* inner = ast_from(b, TK_UNIONTYPE);
    ast_append(inner, grand);
    ast_append(inner, d_copy);
    ast_t* parent = ast_from(a, TK_UNIONTYPE);
    ast_append(parent, a_copy);
    ast_append(parent, inner);
    ast_append(parent, e_copy);

    ast_t* ret = typeexpr_hoist_same_kind_child(inner);
    ASSERT_EQ(d_copy, ret);
    ASSERT_EQ(e_copy, ast_sibling(ret));
    ASSERT_EQ((size_t)5, ast_childcount(parent));
    ASSERT_EQ(a_copy, ast_childidx(parent, 0));
    ASSERT_EQ(b_copy, ast_childidx(parent, 1));
    ASSERT_EQ(c_copy, ast_childidx(parent, 2));
    ASSERT_EQ(d_copy, ast_childidx(parent, 3));
    ASSERT_EQ(e_copy, ast_childidx(parent, 4));
    ast_free_unattached(parent);
  }
}


TEST_F(ViewpointOriginTest, ReifyDeferredArrowsHoistsFlatUnion)
{
  const char* src =
    "class C\n"
    "class Box[X]\n"
    "type Rec is (None | Box[box->Rec])\n"
    "type SMix is (C val | Box[box->SMix] ref)\n"
    "class Outer[Y]\n"
    "  fun f(x: Box[Y], c_ref: C ref, c_box: C box, rec_v: Rec,\n"
    "    smix_v: SMix, u8_v: U8)\n"
    "  =>\n"
    "    None\n"
    "primitive P\n"
    "  fun p(o: Outer[U8]) => None\n";

  TEST_COMPILE(src);

  ast_t* o_type = type_of("o");
  ast_t* outer_def = (ast_t*)ast_data(o_type);
  ast_t* typeparams = ast_childidx(outer_def, 1);
  ast_t* c_ref = type_of("c_ref");
  ast_t* c_box = type_of("c_box");
  ast_t* rec_v = type_of("rec_v");
  ast_t* smix_v = type_of("smix_v");
  ast_t* u8_v = type_of("u8_v");

  ast_t* inner_u = ast_from(c_ref, TK_UNIONTYPE);
  ast_append(inner_u, ast_dup(c_ref));
  ast_append(inner_u, ast_dup(rec_v));

  ast_t* arrow = ast_from(c_ref, TK_ARROW);
  ast_append(arrow, ast_dup(c_ref));
  ast_append(arrow, inner_u);

  ast_t* arg = ast_from(c_ref, TK_UNIONTYPE);
  ast_setflag(arg, AST_FLAG_DEFAULT_TYPEARG);
  ast_append(arg, arrow);
  ast_append(arg, ast_dup(u8_v));

  ast_t* targs = ast_from(c_ref, TK_TYPEARGS);
  ast_append(targs, arg);

  ast_t* reified = reify(type_of("x"), typeparams, targs, &opt, true);
  ASSERT_NE((void*)NULL, reified);
  ASSERT_EQ(TK_NOMINAL, ast_id(reified));
  ast_t* res_arg = ast_child(ast_childidx(reified, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(res_arg));
  ASSERT_TRUE(ast_checkflag(res_arg, AST_FLAG_DEFAULT_TYPEARG));
  ASSERT_EQ((size_t)3, ast_childcount(res_arg));
  for(ast_t* c = ast_child(res_arg); c != NULL; c = ast_sibling(c))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(c));
    ASSERT_NE(TK_ARROW, ast_id(c));
  }

  ast_free_unattached(reified);
  ast_free_unattached(targs);

  // Reifying Box[Y] with Y = (C box->SMix)->SMix keeps in_typeargs == true
  // when walking the nested left arrow, normalizing C box -> box without
  // unfolding SMix into a union.
  {
    ast_t* left_arr = ast_from(c_box, TK_ARROW);
    ast_append(left_arr, ast_dup(c_box));
    ast_append(left_arr, ast_dup(smix_v));
    ast_t* nested_arr = ast_from(c_box, TK_ARROW);
    ast_append(nested_arr, left_arr);
    ast_append(nested_arr, ast_dup(smix_v));
    ast_t* targs2 = ast_from(c_box, TK_TYPEARGS);
    ast_append(targs2, nested_arr);

    ast_t* reified2 = reify(type_of("x"), typeparams, targs2, &opt, true);
    ASSERT_NE((void*)NULL, reified2);
    ASSERT_EQ(TK_NOMINAL, ast_id(reified2));
    ast_t* arg2 = ast_child(ast_childidx(reified2, 2));
    ASSERT_EQ(TK_ARROW, ast_id(arg2));
    ast_t* arg2_left = ast_child(arg2);
    ASSERT_EQ(TK_ARROW, ast_id(arg2_left));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg2_left)));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(arg2_left, 1)));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(arg2, 1)));
    ast_free_unattached(reified2);
    ast_free_unattached(targs2);
  }
}


TEST_F(ViewpointOriginTest, ReplaceThisPreservesBuiltIsectConstraint)
{
  const char* src =
    "interface I[X]\n"
    "  fun f(x: X)\n"
    "class C[X]\n"
    "  fun f(x: X) => None\n"
    "class Box[A]\n"
    "class Owner\n"
    "  fun box test[A: Any #any, T: Box[this->A] trn](c: C[T]) =>\n"
    "    iftype T <: (Box[this->A] box & Box[this->A] #read) then\n"
    "      let i: I[T] = c\n"
    "    end\n"
    "  fun box sample[A: Any #any](a: Box[this->A] trn,\n"
    "    b: Box[this->A] box, o: Owner ref)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  auto make_isect_with_arrow = [&](bool synthesized) -> ast_t* {
    ast_t* r = ast_dup(type_of("b"));
    ast_setid(ast_childidx(r, 3), TK_CAP_READ);
    ast_t* inner = ast_from(type_of("b"), TK_ISECTTYPE);
    ast_append(inner, ast_dup(type_of("b")));
    ast_append(inner, r);

    ast_t* arr = ast_from(type_of("b"), TK_ARROW);
    ast_append(arr, ast_from(type_of("b"), TK_THISTYPE));
    ast_append(arr, inner);

    ast_t* outer = ast_from(type_of("a"), TK_ISECTTYPE);
    if(synthesized)
      ast_setflag(outer, AST_FLAG_SYNTHESIZED);
    ast_append(outer, ast_dup(type_of("a")));
    ast_append(outer, arr);
    return outer;
  };

  // Built constraint under TK_TYPEPARAM preserves nested TK_ISECTTYPE even
  // when a TK_ARROW child reduces to TK_ISECTTYPE in viewpoint_replacethis.
  {
    ast_t* outer = make_isect_with_arrow(true);
    ast_t* tp = ast_from(outer, TK_TYPEPARAM);
    ast_append(tp, ast_from(outer, TK_ID));
    ast_append(tp, outer);
    ast_append(tp, ast_from(outer, TK_NONE));

    ast_t* replaced = viewpoint_replacethis(tp, type_of("o"), true, &opt);
    ASSERT_NE((void*)NULL, replaced);
    ast_t* constraint = ast_childidx(replaced, 1);
    ASSERT_EQ(TK_ISECTTYPE, ast_id(constraint));
    ASSERT_TRUE(ast_checkflag(constraint, AST_FLAG_SYNTHESIZED));
    ASSERT_EQ((size_t)2, ast_childcount(constraint));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(constraint, 1)));
    ast_t* first_arg = ast_child(ast_childidx(ast_child(constraint), 2));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(first_arg));
    ast_free_unattached(replaced);
    ast_free_unattached(tp);
  }

  // Positive control: a non-constraint intersection hoists the reduced
  // TK_ISECTTYPE child flat to 3 members.
  {
    ast_t* outer = make_isect_with_arrow(false);
    ast_t* replaced = viewpoint_replacethis(outer, type_of("o"), true, &opt);
    ASSERT_NE((void*)NULL, replaced);
    ASSERT_EQ(TK_ISECTTYPE, ast_id(replaced));
    ASSERT_EQ((size_t)3, ast_childcount(replaced));
    for(ast_t* m = ast_child(replaced); m != NULL; m = ast_sibling(m))
      ASSERT_NE(TK_ISECTTYPE, ast_id(m));
    ast_free_unattached(replaced);
    ast_free_unattached(outer);
  }
}


TEST_F(ViewpointOriginTest, IftypeNestedLeftArrowOverRecursiveAliasCompiles)
{
  const char* src =
    "trait Named\n"
    "class Foo\n"
    "class Cell[T: Named #read]\n"
    "class Box[A]\n"
    "  new create() => None\n"
    "type Rec is (None | Box[box->Rec])\n"
    "trait Base[T: Named #read, U: Cell[T] #read]\n"
    "  fun run(): Box[box->(U->Rec)] => Box[box->(U->Rec)]\n"
    "class Outer[A: Foo #read, T: Named #read] is Base[T, A->Cell[T] ref]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f[T: Any #any](x: T): (Box[box->(box->Rec)] | None) =>\n"
    "    iftype T <: Named #read then\n"
    "      let r = Outer[Foo box, T].run()\n"
    "      let cap = {()(r) => None}\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(ViewpointOriginTest, CountedFormNormalizesViewCtxArrows)
{
  const char* src =
    "trait Named\n"
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "  new create() => None\n"
    "class Cell1[T: Named #read, U: Any #any]\n"
    "  fun box make[W: Foo iso](): Box[W^->(this->U, U)] =>\n"
    "    Box[W^->(this->U, U)]\n"
    "class Cell2[T: Named #read, U: Any #any]\n"
    "  fun box make[W: Foo iso](): Box[W^->(this->U, U)] =>\n"
    "    Box[W^->(this->U, U)]\n"
    "class G[V: Foo #read, U: Any #any]\n"
    "  fun box make[W: Foo iso](): Box[W^->(V->U, U)] =>\n"
    "    Box[W^->(V->U, U)]\n"
    "primitive P\n"
    "  fun f[T: Any #any, U: Any #any, W: Foo iso](\n"
    "    x: T,\n"
    "    g1: G[Foo box, U],\n"
    "    wb: Box[W^->(box->U, U)])\n"
    "  : (Box[W^->(box->U, U)] | None) =>\n"
    "    iftype T <: Named #read then\n"
    "      let c1: Cell1[T, U] box = Cell1[T, U]\n"
    "      let c2: Cell2[T, U] box = Cell2[T, U]\n"
    "      let r1 = c1.make[W]()\n"
    "      let r2 = c2.make[W]()\n"
    "      let rg = g1.make[W]()\n"
    "      let cap = {()(r1) => None}\n"
    "      r1\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);

  ast_t* wb = type_of("wb");
  ast_t* wb_arg = ast_child(ast_childidx(wb, 2));
  ASSERT_EQ(TK_TUPLETYPE, ast_id(wb_arg));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(ast_childidx(wb_arg, 1)));
  ASSERT_TRUE(type_same_tree(type_of("r1"), wb));
  ASSERT_TRUE(type_same_tree(type_of("r2"), wb));
  ASSERT_TRUE(type_same_tree(type_of("rg"), wb));
}


TEST_F(ViewpointOriginTest, RecursiveAliasOnArrowLeftOnlyCompilesIR)
{
  const char* src =
    "class Foo\n"
    "class Box[A]\n"
    "  new create() => None\n"
    "interface HasMake\n"
    "  fun box make(): Box[box->(this->Foo ref)]\n"
    "class Leaf is HasMake\n"
    "  fun box make(): Box[box->(this->Foo ref)] =>\n"
    "    Box[box->(this->Foo ref)]\n"
    "class Node[A] is HasMake\n"
    "  fun box make(): Box[box->(this->Foo ref)] =>\n"
    "    Box[box->(this->Foo ref)]\n"
    "type RecVal is (Leaf val | Node[val->RecVal] val)\n"
    "type RecRef is (Leaf ref | Node[box->RecRef] ref)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: RecVal = Leaf\n"
    "    let y: RecRef = Leaf\n"
    "    let a = x.make()\n"
    "    let b = y.make()\n"
    "    let a_check: Box[Foo val] = a\n"
    "    let b_check: Box[Foo box] = b\n"
    "    None\n";

  DO(test_compile(src, "ir"));

  ast_t* a_arg = ast_child(ast_childidx(type_of("a"), 2));
  ASSERT_EQ(TK_NOMINAL, ast_id(a_arg));
  ASSERT_EQ(TK_VAL, type_cap(a_arg));

  ast_t* b_arg = ast_child(ast_childidx(type_of("b"), 2));
  ASSERT_EQ(TK_NOMINAL, ast_id(b_arg));
  ASSERT_EQ(TK_BOX, type_cap(b_arg));
}


TEST_F(ViewpointOriginTest, CompoundLeftUpperLowerAndLambdaCaptureCompiles)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "class Box[A]\n"
    "  new create() => None\n"
    "class Holder[A]\n"
    "  new create() => None\n"
    "class Hold[X: Any #any]\n"
    "  let pair: (X, C ref)\n"
    "  new create(x: X) => pair = (consume x, C)\n"
    "type Rec is Box[(None | box->Rec)]\n"
    "interface Maker\n"
    "  fun box make(): Box[this->(box->Rec)]\n"
    "  fun box wrap(): Holder[this->Rec]\n"
    "interface T1\n"
    "  fun box make(): Box[this->(box->Rec)]\n"
    "  fun box wrap(): Holder[this->Rec]\n"
    "interface T2\n"
    "  fun box make(): Box[this->(box->Rec)]\n"
    "  fun box wrap(): Holder[this->Rec]\n"
    "class Foo is (Maker & T1 & T2)\n"
    "  fun box make(): Box[this->(box->Rec)] => Box[this->(box->Rec)]\n"
    "  fun box wrap(): Holder[this->Rec] => Holder[this->Rec]\n"
    "class Bar is Maker\n"
    "  fun box make(): Box[this->(box->Rec)] => Box[this->(box->Rec)]\n"
    "  fun box wrap(): Holder[this->Rec] => Holder[this->Rec]\n"
    "type RecUnion is (None | Box[box->RecUnion])\n"
    "type TagAlias is (C tag | Foo box)\n"
    "type Pair is (C box, C box)\n"
    "type RightWrap[X: Any #any] is (X | U8)\n"
    "primitive P\n"
    "  fun f[A: Any #any](u: (Foo box | Bar val), iv: (T1 box & T2 box),\n"
    "    t1_b: T1 box, t2_v: T2 val, r: Rec, r_u: RecUnion,\n"
    "    c_ref: C ref, c_tag: C tag, c_trn: C trn, foo_b: Foo box,\n"
    "    foo_v: Foo val, bar_r: Bar ref, tag_a: TagAlias, a_tp: A,\n"
    "    pair_l: Pair, pair_r: (C ref, C ref), u8_v: U8,\n"
    "    rw: RightWrap[U8], h: Hold[A] iso)\n"
    "  =>\n"
    "    let a = u.make()\n"
    "    let b = iv.make()\n"
    "    let w = iv.wrap()\n"
    "    let cap = {()(w) => None}\n"
    "    let both = (consume h).pair\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* b_arg = ast_child(ast_childidx(type_of("b"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(b_arg));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(b_arg)));
  ASSERT_FALSE(ast_checkflag(b_arg, AST_FLAG_ARROW_BUILT));

  ast_t* w_arg = ast_child(ast_childidx(type_of("w"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(w_arg));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(w_arg)));
  ASSERT_FALSE(ast_checkflag(w_arg, AST_FLAG_ARROW_BUILT));

  ast_t* u = type_of("u");
  ast_t* t1_b = type_of("t1_b");
  ast_t* t2_v = type_of("t2_v");
  ast_t* iv_mix = ast_from(t1_b, TK_ISECTTYPE);
  ast_append(iv_mix, ast_dup(t1_b));
  ast_append(iv_mix, ast_dup(t2_v));
  ast_t* r = type_of("r");
  ast_t* r_u = type_of("r_u");
  ast_t* c_ref = type_of("c_ref");
  ast_t* c_tag = type_of("c_tag");
  ast_t* c_trn = type_of("c_trn");
  ast_t* foo_b = type_of("foo_b");
  ast_t* foo_v = type_of("foo_v");
  ast_t* bar_r = type_of("bar_r");
  ast_t* tag_a = type_of("tag_a");
  ast_t* a_tp = type_of("a_tp");
  ast_t* pair_l = type_of("pair_l");
  ast_t* pair_r = type_of("pair_r");
  ast_t* u8_v = type_of("u8_v");
  ast_t* rw = type_of("rw");
  ast_t* both = type_of("both");

  struct
  {
    const char* name;
    ast_t* left;
  } lefts[] = {
    {"union", u},
    {"isect", iv_mix},
  };

  struct
  {
    const char* name;
    ast_t* target;
  } targets[] = {
    {"recursive_alias", r},
    {"nominal", c_ref},
  };

  for(const auto& l : lefts)
  {
    for(const auto& t : targets)
    {
      SCOPED_TRACE(std::string(l.name) + "/" + t.name);
      ast_t* inner = ast_from(t.target, TK_ARROW);
      ast_append(inner, ast_from(t.target, TK_BOX));
      ast_append(inner, ast_dup(t.target));
      ast_t* mid = ast_from(l.left, TK_ARROW);
      ast_append(mid, ast_dup(l.left));
      ast_append(mid, inner);

      ast_t* up = viewpoint_upper(mid, &opt);
      ASSERT_NE((void*)NULL, up);
      ASSERT_EQ(ast_id(l.left), ast_id(up));
      ASSERT_EQ((size_t)2, ast_childcount(up));
      ASSERT_EQ(TK_BOX, type_cap(ast_childidx(up, 0)));
      ASSERT_EQ(TK_VAL, type_cap(ast_childidx(up, 1)));
      ast_free_unattached(up);

      ast_t* lo = viewpoint_lower(mid, &opt);
      ASSERT_NE((void*)NULL, lo);
      ASSERT_EQ(ast_id(l.left), ast_id(lo));
      ASSERT_EQ((size_t)2, ast_childcount(lo));
      ASSERT_EQ(TK_BOX, type_cap(ast_childidx(lo, 0)));
      ASSERT_EQ(TK_VAL, type_cap(ast_childidx(lo, 1)));
      ast_free_unattached(lo);

      ast_free_unattached(mid);
    }
  }

  // Compound left with a union recursive alias right arrow stays readable with
  // non-NULL bounds, while an unreadable tag inner arrow still gives NULL
  // bounds and viewpoint_can_be_read == false.
  for(const auto& l : lefts)
  {
    SCOPED_TRACE(l.name);

    ast_t* inner_ru = ast_from(r_u, TK_ARROW);
    ast_append(inner_ru, ast_from(r_u, TK_BOX));
    ast_append(inner_ru, ast_dup(r_u));
    ast_t* mid_ru = ast_from(l.left, TK_ARROW);
    ast_append(mid_ru, ast_dup(l.left));
    ast_append(mid_ru, inner_ru);

    ASSERT_TRUE(viewpoint_can_be_read(mid_ru, &opt));
    ast_t* up_ru = viewpoint_upper(mid_ru, &opt);
    ASSERT_NE((void*)NULL, up_ru);
    ast_free_unattached(up_ru);
    ast_t* lo_ru = viewpoint_lower(mid_ru, &opt);
    ASSERT_NE((void*)NULL, lo_ru);
    ast_free_unattached(lo_ru);
    ast_free_unattached(mid_ru);

    ast_t* inner_tag = ast_from(c_tag, TK_ARROW);
    ast_append(inner_tag, ast_dup(c_tag));
    ast_append(inner_tag, ast_dup(c_ref));
    ast_t* mid_tag = ast_from(l.left, TK_ARROW);
    ast_append(mid_tag, ast_dup(l.left));
    ast_append(mid_tag, inner_tag);

    ASSERT_FALSE(viewpoint_can_be_read(mid_tag, &opt));
    ast_t* up_tag = viewpoint_upper(mid_tag, &opt);
    ASSERT_EQ((void*)NULL, up_tag);
    ast_t* lo_tag = viewpoint_lower(mid_tag, &opt);
    ASSERT_EQ((void*)NULL, lo_tag);
    ast_free_unattached(mid_tag);
  }

  // Compound, alias, or tuple left containing an unreadable member — and bare
  // cap left over unreadable compound/alias RHS — return NULL bounds and
  // viewpoint_can_be_read == false without crashing or looping.
  {
    ast_t* u_tag_box = ast_from(c_tag, TK_UNIONTYPE);
    ast_append(u_tag_box, ast_dup(c_tag));
    ast_append(u_tag_box, ast_dup(foo_b));
    ast_t* i_tag_box = ast_from(c_tag, TK_ISECTTYPE);
    ast_append(i_tag_box, ast_dup(c_tag));
    ast_append(i_tag_box, ast_dup(foo_b));
    ast_t* u_tag_tag = ast_from(c_tag, TK_UNIONTYPE);
    ast_append(u_tag_tag, ast_dup(c_tag));
    ast_append(u_tag_tag, ast_dup(c_tag));
    ast_t* tup_l = typealias_unfold(pair_l);
    ASSERT_NE((void*)NULL, tup_l);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(tup_l));
    ast_t* u_rhs = ast_from(c_ref, TK_UNIONTYPE);
    ast_append(u_rhs, ast_dup(c_ref));
    ast_append(u_rhs, ast_dup(u8_v));
    ast_t* bad_inner = ast_from(c_tag, TK_ARROW);
    ast_append(bad_inner, ast_dup(c_tag));
    ast_append(bad_inner, ast_dup(c_ref));
    ast_t* bad_u_rhs = ast_from(c_tag, TK_UNIONTYPE);
    ast_append(bad_u_rhs, ast_dup(bad_inner));
    ast_append(bad_u_rhs, ast_dup(u8_v));
    ast_t* bad_i_rhs = ast_from(c_tag, TK_ISECTTYPE);
    ast_append(bad_i_rhs, ast_dup(bad_inner));
    ast_append(bad_i_rhs, ast_dup(u8_v));
    ast_t* bad_t_rhs = ast_from(c_tag, TK_TUPLETYPE);
    ast_append(bad_t_rhs, ast_dup(bad_inner));
    ast_append(bad_t_rhs, ast_dup(u8_v));
    ast_t* bad_rw = ast_dup(rw);
    ast_t* rw_arg = ast_child(ast_childidx(bad_rw, 1));
    ast_replace(&rw_arg, bad_inner);
    ast_t* bare_box = ast_from(c_ref, TK_BOX);

    struct
    {
      const char* name;
      ast_t* left;
      ast_t* right;
    } unreadable[] = {
      {"union_tag_box", u_tag_box, a_tp},
      {"isect_tag_box", i_tag_box, a_tp},
      {"union_tag_tag", u_tag_tag, c_ref},
      {"alias_tag_box", tag_a, a_tp},
      {"tuple_direct_nom", tup_l, c_ref},
      {"tuple_direct_union", tup_l, u_rhs},
      {"tuple_alias_nom", pair_l, c_ref},
      {"tuple_alias_union", pair_l, u_rhs},
      {"box_bad_union_rhs", bare_box, bad_u_rhs},
      {"box_bad_isect_rhs", bare_box, bad_i_rhs},
      {"box_bad_tuple_rhs", bare_box, bad_t_rhs},
      {"box_bad_alias_rhs", bare_box, bad_rw},
    };

    for(const auto& tc : unreadable)
    {
      SCOPED_TRACE(tc.name);
      ast_t* arr = ast_from(tc.left, TK_ARROW);
      ast_append(arr, ast_dup(tc.left));
      ast_append(arr, ast_dup(tc.right));

      ASSERT_FALSE(viewpoint_can_be_read(arr, &opt));
      ASSERT_EQ((void*)NULL, viewpoint_upper(arr, &opt));
      ASSERT_EQ((void*)NULL, viewpoint_lower(arr, &opt));
      ast_t* cons = consume_type(arr, TK_TAG, false, arr, &opt);
      ASSERT_EQ((void*)NULL, cons);
      ast_free_unattached(arr);
    }

    ast_free_unattached(u_tag_box);
    ast_free_unattached(i_tag_box);
    ast_free_unattached(u_tag_tag);
    ast_free_unattached(tup_l);
    ast_free_unattached(u_rhs);
    ast_free_unattached(bad_u_rhs);
    ast_free_unattached(bad_i_rhs);
    ast_free_unattached(bad_t_rhs);
    ast_free_unattached(bad_rw);
    ast_free_unattached(bare_box);
  }

  // Compound left over readable this->C trn (whose own viewpoint_lower is
  // NULL) distributes instead of aborting early.
  {
    ast_t* u_vr = ast_from(foo_v, TK_UNIONTYPE);
    ast_append(u_vr, ast_dup(foo_v));
    ast_append(u_vr, ast_dup(bar_r));

    for(ast_t* left : {u_vr, iv_mix})
    {
      ast_t* inner = ast_from(c_trn, TK_ARROW);
      ast_append(inner, ast_from(c_trn, TK_THISTYPE));
      ast_append(inner, ast_dup(c_trn));
      ast_t* arr = ast_from(left, TK_ARROW);
      ast_append(arr, ast_dup(left));
      ast_append(arr, inner);

      ast_t* lo = viewpoint_lower(arr, &opt);
      ASSERT_NE((void*)NULL, lo);
      ASSERT_EQ(ast_id(left), ast_id(lo));
      ASSERT_EQ((size_t)2, ast_childcount(lo));
      ast_free_unattached(lo);

      ast_t* cons_box = consume_type(arr, TK_BOX, false, arr, &opt);
      ASSERT_NE((void*)NULL, cons_box);
      ASSERT_EQ(TK_NOMINAL, ast_id(cons_box));
      ASSERT_EQ(TK_BOX, type_cap(cons_box));
      ast_free_unattached(cons_box);
      ast_t* cons_iso = consume_type(arr, TK_ISO, false, arr, &opt);
      ASSERT_EQ((void*)NULL, cons_iso);
      ast_free_unattached(arr);
    }

    ast_free_unattached(u_vr);
  }

  // Compound left over a tuple gives viewpoint_possible_caps == false and a
  // compound upper bound; consume_type must return NULL cleanly.
  for(const auto& l : lefts)
  {
    SCOPED_TRACE(std::string("consume_compound_upper/") + l.name);
    ast_t* arr = ast_from(l.left, TK_ARROW);
    ast_append(arr, ast_dup(l.left));
    ast_append(arr, ast_dup(pair_r));

    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    ASSERT_FALSE(viewpoint_possible_caps(arr, caps, ephs, &count, &opt));

    ast_t* fup = viewpoint_full_upper(arr, &opt);
    ASSERT_NE((void*)NULL, fup);
    ASSERT_EQ(ast_id(l.left), ast_id(fup));
    ast_free_unattached(fup);

    ast_t* cons = consume_type(arr, TK_BOX, false, arr, &opt);
    ASSERT_EQ((void*)NULL, cons);
    ast_free_unattached(arr);
  }

  // Readable-bound checks preserve vcase: ((Hold[A] iso^->C ref)!!)->(C ref |
  // U8) is unreadable when Hold[A] iso^ does not downgrade (NEVER -> tag),
  // but readable with a union bound when it downgrades to val (ALWAYS).
  {
    ASSERT_EQ(TK_TUPLETYPE, ast_id(both));
    ast_t* elem = ast_childidx(both, 1);
    ASSERT_EQ(TK_ARROW, ast_id(elem));
    ASSERT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
      viewpoint_arrow_downgrade(elem, &opt));

    ast_t* a1 = alias(elem, &opt);
    ast_t* u_rhs = ast_from(c_ref, TK_UNIONTYPE);
    ast_append(u_rhs, ast_dup(c_ref));
    ast_append(u_rhs, ast_dup(u8_v));
    ast_t* arr = ast_from(elem, TK_ARROW);
    ast_append(arr, a1);
    ast_append(arr, u_rhs);

    ASSERT_EQ((void*)NULL, viewpoint_upper(arr, &opt));

    struct case_env_t
    {
      pass_opt_t* opt;
      int seen_null;
      int seen_non_null;
    } env = {&opt, 0, 0};

    auto check_case = [](ast_t* a, ast_t* b, const viewpoint_case_t* vcase,
      void* raw) -> bool {
      (void)b;
      auto* e = (case_env_t*)raw;
      ast_t* up = viewpoint_upper_in(a, vcase, e->opt);
      ast_t* lo = viewpoint_lower_in(a, vcase, e->opt);

      if(up == NULL)
      {
        EXPECT_EQ((void*)NULL, lo);
        e->seen_null++;
      } else {
        EXPECT_EQ(TK_UNIONTYPE, ast_id(up));
        EXPECT_NE((void*)NULL, lo);
        if(lo != NULL)
          EXPECT_EQ(TK_UNIONTYPE, ast_id(lo));
        ast_free_unattached(up);
        ast_free_unattached(lo);
        e->seen_non_null++;
      }

      return true;
    };

    ASSERT_TRUE(viewpoint_every_case(arr, NULL, check_case, &env, &opt));
    ASSERT_GT(env.seen_null, 0);
    ASSERT_GT(env.seen_non_null, 0);
    ast_free_unattached(arr);

    // An unmodified arrow onto a ref type (`this->C ref`) unwraps to `this`
    // when adapting a varying ephemeral arrow.
    ast_t* this_c_ref = ast_from(c_ref, TK_ARROW);
    ast_append(this_c_ref, ast_from(c_ref, TK_THISTYPE));
    ast_append(this_c_ref, ast_dup(c_ref));
    ast_t* adapted = viewpoint_type(this_c_ref, elem, &opt);
    ASSERT_NE((void*)NULL, adapted);
    ASSERT_EQ(TK_ARROW, ast_id(adapted));
    ASSERT_EQ(TK_THISTYPE, ast_id(ast_child(adapted)));
    ast_free_unattached(adapted);
    ast_free_unattached(this_c_ref);
  }

  ast_free_unattached(iv_mix);
}


TEST_F(ViewpointOriginTest, CompoundAndAliasLeftNestedArrowBoundsSound)
{
  // ((T->Cell ref)->Box[U8] ref)^ has capabilities {trn^, val} (upper val,
  // lower trn^). Viewing through (box | trn), an alias for it, or (box & trn)
  // must distribute the left side without collapsing the inner arrow to its
  // bounds first, because neither bound yields a sound outer bound.
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Cell\n"
    "interface I1\n"
    "interface I2\n"
    "class Box[A]\n"
    "type MixU is (Foo box | Bar trn)\n"
    "primitive P\n"
    "  fun f[T: (Foo trn | Foo val)](\n"
    "    u: (Foo box | Bar trn),\n"
    "    au: MixU,\n"
    "    i1_b: I1 box,\n"
    "    i2_t: I2 trn,\n"
    "    tv: T,\n"
    "    cell_ref: Cell ref,\n"
    "    bx_ref: Box[U8] ref,\n"
    "    bx_val: Box[U8] val,\n"
    "    bx_trn: Box[U8] trn)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* tv = type_of("tv");
  ast_t* cell_ref = type_of("cell_ref");
  ast_t* bx_ref = type_of("bx_ref");
  ast_t* bx_val = type_of("bx_val");
  ast_t* bx_trn = type_of("bx_trn");
  ast_t* i_mix = ast_from(type_of("i1_b"), TK_ISECTTYPE);
  ast_append(i_mix, ast_dup(type_of("i1_b")));
  ast_append(i_mix, ast_dup(type_of("i2_t")));

  auto make_inner = [&]() -> ast_t* {
    ast_t* lhs = ast_from(tv, TK_ARROW);
    ast_append(lhs, ast_dup(tv));
    ast_append(lhs, ast_dup(cell_ref));
    ast_t* raw = ast_from(tv, TK_ARROW);
    ast_append(raw, lhs);
    ast_append(raw, ast_dup(bx_ref));
    ast_t* unaliased = consume_type(raw, TK_NONE, true, raw, &opt);
    ast_free_unattached(raw);
    return unaliased;
  };

  // Guard the non-monotone precondition on the inner arrow.
  {
    ast_t* inner = make_inner();
    ASSERT_NE((void*)NULL, inner);
    ASSERT_EQ(TK_ARROW, ast_id(inner));

    ast_t* in_up = viewpoint_upper(inner, &opt);
    ASSERT_NE((void*)NULL, in_up);
    ASSERT_EQ(TK_VAL, type_cap(in_up));
    ast_free_unattached(in_up);

    ast_t* in_lo = viewpoint_lower(inner, &opt);
    ASSERT_NE((void*)NULL, in_lo);
    ASSERT_EQ(TK_TRN, type_cap(in_lo));
    ASSERT_EQ(TK_EPHEMERAL, type_eph(in_lo));
    ast_free_unattached(in_lo);

    ast_free_unattached(inner);
  }

  struct
  {
    const char* name;
    ast_t* left;
  } cases[] = {
    {"union", type_of("u")},
    {"alias_union", type_of("au")},
    {"isect", i_mix},
  };

  for(const auto& tc : cases)
  {
    SCOPED_TRACE(tc.name);
    ast_t* inner = make_inner();
    ast_t* arrow = ast_from(tc.left, TK_ARROW);
    ast_append(arrow, ast_dup(tc.left));
    ast_append(arrow, inner);

    ast_t* up = viewpoint_upper(arrow, &opt);
    ASSERT_NE((void*)NULL, up);
    ASSERT_FALSE(is_subtype(up, bx_val, NULL, &opt));
    ASSERT_FALSE(is_subtype(arrow, bx_val, NULL, &opt));
    ast_free_unattached(up);

    ast_t* lo = viewpoint_lower(arrow, &opt);
    ASSERT_NE((void*)NULL, lo);
    ASSERT_FALSE(is_subtype(bx_trn, lo, NULL, &opt));
    ASSERT_FALSE(is_subtype(bx_trn, arrow, NULL, &opt));
    ast_free_unattached(lo);

    ast_free_unattached(arrow);
  }

  ast_free_unattached(i_mix);
}


TEST_F(ViewpointOriginTest, RecursiveAliasLeftActiveCycleFallbackCompiles)
{
  const char* src =
    "class Foo\n"
    "class Box[A, Base = None]\n"
    "  new create() => None\n"
    "type Wrap2[X: Any #any, Y: Any #any, Z: Any #any] is\n"
    "  Box[X->(Y->Z), (None | Y)]\n"
    "type AliasRL[B: Any #any] is RecLeft[B]\n"
    "type RecLeft[B: Any #any] is Wrap2[Foo box, AliasRL[B], B]\n"
    "type WrapL[X: Any #any, Y: Any #any, Z: Any #any] is\n"
    "  Box[X->(Y->Z), (None | X)] box\n"
    "type AliasR[Y: Any #any] is RecL[Y]\n"
    "type RecL[Y: Any #any] is WrapL[AliasR[Y], Foo box, Y]\n"
    "type Wrap3[X: Any #any, Y: Any #any, Z: Any #any, W: Any #any] is\n"
    "  Box[X->(Y->(Z->W)), (None | Y)] box\n"
    "type RecLeftRef[B: Any #any] is\n"
    "  Wrap3[Foo ref, RecLeftRef[B], Foo box, B]\n"
    "type RecLeftBox[B: Any #any] is\n"
    "  Wrap3[Foo box, RecLeftBox[B], Foo box, B]\n"
    "type Wrap1[X: Any #any, Y: Any #any] is (None | Box[X->Y])\n"
    "type RecBox is Wrap1[Foo box, RecBox]\n"
    "type RecRef is Wrap1[Foo ref, RecRef]\n"
    "type RecDirect[B: Any #any] is Wrap2[Foo box, RecDirect[B], B]\n"
    "type RecLDirect[Y: Any #any] is WrapL[RecLDirect[Y], Foo box, Y]\n"
    "primitive P\n"
    "  fun f[B: Any #any](r1: RecLeft[B], r3: RecL[B],\n"
    "    rr: RecLeftRef[B], rb: RecLeftBox[B],\n"
    "    rbox: RecBox, wbox: Wrap1[Foo box, RecBox],\n"
    "    rref: RecRef, wref: Wrap1[Foo ref, RecRef],\n"
    "    rdir: RecDirect[B], rldir: RecLDirect[B])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* u1 = typealias_unfold(type_of("r1"));
  ASSERT_NE((void*)NULL, u1);
  ast_t* arg1 = ast_child(ast_childidx(u1, 2));
  ASSERT_EQ(TK_ARROW, ast_id(arg1));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(arg1)));
  ASSERT_FALSE(ast_checkflag(arg1, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(u1);

  ast_t* u3 = typealias_unfold(type_of("r3"));
  ASSERT_NE((void*)NULL, u3);
  ast_t* outer = ast_child(ast_childidx(u3, 2));
  ASSERT_EQ(TK_ARROW, ast_id(outer));
  ast_t* inner = ast_childidx(outer, 1);
  ASSERT_EQ(TK_ARROW, ast_id(inner));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(inner)));
  ASSERT_FALSE(ast_checkflag(inner, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(u3);

  // Active-cycle inner arrows still normalize their right side after ref->
  // stripping (rr) and under a retained outer arrow (rb).
  ast_t* urr = typealias_unfold(type_of("rr"));
  ASSERT_NE((void*)NULL, urr);
  ast_t* rr_arr = ast_child(ast_childidx(urr, 2));
  ASSERT_EQ(TK_ARROW, ast_id(rr_arr));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(rr_arr)));
  ast_t* rr_in = ast_childidx(rr_arr, 1);
  ASSERT_EQ(TK_ARROW, ast_id(rr_in));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(rr_in)));
  ASSERT_FALSE(ast_checkflag(rr_in, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(urr);

  ast_t* urb = typealias_unfold(type_of("rb"));
  ASSERT_NE((void*)NULL, urb);
  ast_t* rb_out = ast_child(ast_childidx(urb, 2));
  ASSERT_EQ(TK_ARROW, ast_id(rb_out));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(rb_out)));
  ASSERT_FALSE(ast_checkflag(rb_out, AST_FLAG_ARROW_BUILT));
  ast_t* rb_arr = ast_childidx(rb_out, 1);
  ASSERT_EQ(TK_ARROW, ast_id(rb_arr));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(rb_arr)));
  ast_t* rb_in = ast_childidx(rb_arr, 1);
  ASSERT_EQ(TK_ARROW, ast_id(rb_in));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(rb_in)));
  ASSERT_FALSE(ast_checkflag(rb_in, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(urb);

  // Direct self-recursive aliases through a wrapper normalize without
  // memoizing context-dependent unfolds for the wrapper.
  {
    unfold_scope_begin();
    ast_t* urbox = typealias_unfold(type_of("rbox"));
    ast_t* uwbox = typealias_unfold(type_of("wbox"));
    unfold_scope_end();
    ASSERT_NE((void*)NULL, urbox);
    ASSERT_NE((void*)NULL, uwbox);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(urbox));
    ASSERT_TRUE(type_same_tree(urbox, uwbox));
    ast_t* box_m = ast_childidx(urbox, 1);
    ast_t* box_arg = ast_child(ast_childidx(box_m, 2));
    ASSERT_EQ(TK_ARROW, ast_id(box_arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(box_arg)));
    ASSERT_FALSE(ast_checkflag(box_arg, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(urbox);
    ast_free_unattached(uwbox);

    unfold_scope_begin();
    ast_t* urref = typealias_unfold(type_of("rref"));
    ast_t* uwref = typealias_unfold(type_of("wref"));
    unfold_scope_end();
    ASSERT_NE((void*)NULL, urref);
    ASSERT_NE((void*)NULL, uwref);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(urref));
    ASSERT_TRUE(type_same_tree(urref, uwref));
    ast_t* ref_m = ast_childidx(urref, 1);
    ast_t* ref_arg = ast_child(ast_childidx(ref_m, 2));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ref_arg));
    ast_free_unattached(urref);
    ast_free_unattached(uwref);

    ast_t* udir = typealias_unfold(type_of("rdir"));
    ASSERT_NE((void*)NULL, udir);
    ast_t* d_arg = ast_child(ast_childidx(udir, 2));
    ASSERT_EQ(TK_ARROW, ast_id(d_arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(d_arg)));
    ASSERT_FALSE(ast_checkflag(d_arg, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(udir);

    ast_t* uldir = typealias_unfold(type_of("rldir"));
    ASSERT_NE((void*)NULL, uldir);
    ast_t* ld_out = ast_child(ast_childidx(uldir, 2));
    ASSERT_EQ(TK_ARROW, ast_id(ld_out));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(ld_out)));
    ast_t* ld_in = ast_childidx(ld_out, 1);
    ASSERT_EQ(TK_ARROW, ast_id(ld_in));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(ld_in)));
    ASSERT_FALSE(ast_checkflag(ld_in, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(uldir);
  }
}


TEST_F(ViewpointOriginTest, RecursiveAliasRefStripDefersRecordedStepsInUnfold)
{
  const char* src =
    "class Foo\n"
    "class C\n"
    "class Box[A: Any #any*]\n"
    "class Box2[A: Any #any*]\n"
    "type RecIso is (None | Foo iso | Box[box->RecIso])\n"
    "type BoxStep[X: Any #any*, Y: Any #any* = X!] is Box[Y]\n"
    "type BoxRefStep[X: Any #any*, Y: Any #any* = X!] is Box[ref->Y]\n"
    "type UnionRec is (RecCycle | U8)\n"
    "type RecCycleStep[X: Any #any* = UnionRec^, Y: Any #any* = X!] is\n"
    "  (Foo iso | Box[ref->Y])\n"
    "type RecCycle is RecCycleStep\n"
    "type AliasU is (C iso | None)\n"
    "type TNonRec[X: Any #any*, Y: Any #any* = X!] is Box[ref->(Y | RecIso)]\n"
    "type AliasBox is Foo box\n"
    "type TLeftRecSteps[X: Any #any*, Y: Any #any* = X!] is\n"
    "  Box2[box->(Y->RecIso)]\n"
    "primitive P\n"
    "  fun f(\n"
    "    t1_holder: Box[box->(BoxStep[RecIso^] | RecIso)],\n"
    "    t2_holder: Box[box->(BoxRefStep[RecIso^] | RecIso)],\n"
    "    rc: RecCycle,\n"
    "    tnr_holder: Box[box->(TNonRec[AliasU^] | RecIso)],\n"
    "    tlrs_holder: Box[box->(TLeftRecSteps[AliasBox^] | RecIso)])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  // Verify default typeargs produced genuine AST_FLAG_RECORDED_STEPS arrows.
  ast_t* t1_type = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("t1_holder"), 2)), 1));
  ast_t* t2_type = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("t2_holder"), 2)), 1));
  ast_t* t1_step = ast_childidx(ast_childidx(t1_type, 1), 1);
  ASSERT_EQ(TK_ARROW, ast_id(t1_step));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(t1_step));

  ast_t* u1 = typealias_unfold(t1_type);
  ast_t* u2 = typealias_unfold(t2_type);
  ASSERT_NE((void*)NULL, u1);
  ASSERT_NE((void*)NULL, u2);
  ast_t* arg1 = ast_child(ast_childidx(u1, 2));
  ast_t* arg2 = ast_child(ast_childidx(u2, 2));
  ASSERT_EQ(TK_ARROW, ast_id(arg1));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(arg1));
  ASSERT_TRUE(type_same_tree(arg1, arg2));
  ast_free_unattached(u1);
  ast_free_unattached(u2);

  ast_t* urc = typealias_unfold(type_of("rc"));
  ASSERT_NE((void*)NULL, urc);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(urc));
  ast_t* box = NULL;
  for(ast_t* m = ast_child(urc); m != NULL; m = ast_sibling(m))
  {
    if((ast_id(m) == TK_NOMINAL) &&
      (strcmp(ast_name(ast_childidx(m, 1)), "Box") == 0))
      box = m;
  }
  ASSERT_NE((void*)NULL, box);
  ast_t* barg = ast_child(ast_childidx(box, 2));
  ASSERT_EQ(TK_ARROW, ast_id(barg));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(barg));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(barg, 1)));
  ast_free_unattached(urc);

  // Non-recursive recorded-steps arrow exposed by ref-> strip resolves and
  // hoists flat during typealias_unfold (without flatten_arrow).
  ast_t* tnr_ref = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("tnr_holder"), 2)), 1));
  ast_t* tnr_step = ast_childidx(ast_childidx(tnr_ref, 1), 1);
  ASSERT_EQ(TK_ARROW, ast_id(tnr_step));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(tnr_step));

  ast_t* unr = typealias_unfold(tnr_ref);
  ASSERT_NE((void*)NULL, unr);
  ast_t* nr_arg = ast_child(ast_childidx(unr, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(nr_arg));
  ASSERT_EQ((size_t)3, ast_childcount(nr_arg));
  for(ast_t* m = ast_child(nr_arg); m != NULL; m = ast_sibling(m))
  {
    ASSERT_NE(TK_ARROW, ast_id(m));
    ASSERT_NE(TK_UNIONTYPE, ast_id(m));
  }
  ast_free_unattached(unr);

  // Non-recursive left-side recorded-steps arrow inside a deferred recursive
  // arrow resolves and normalizes to bare TK_BOX.
  ast_t* tlrs_ref = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("tlrs_holder"), 2)), 1));
  ast_t* tlrs_step = ast_childidx(ast_childidx(tlrs_ref, 1), 1);
  ASSERT_EQ(TK_ARROW, ast_id(tlrs_step));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(tlrs_step));

  ast_t* ulrs = typealias_unfold(tlrs_ref);
  ASSERT_NE((void*)NULL, ulrs);
  ast_t* outer = ast_child(ast_childidx(ulrs, 2));
  ASSERT_EQ(TK_ARROW, ast_id(outer));
  ast_t* inner = ast_childidx(outer, 1);
  ASSERT_EQ(TK_ARROW, ast_id(inner));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(inner)));
  ASSERT_FALSE(ast_checkflag(inner, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(ulrs);
}


TEST_F(ViewpointOriginTest,
  DeferredArrowOriginInReifyReplaceThisAndCompoundNormalizes)
{
  const char* src =
    "trait Named\n"
    "class Other\n"
    "class Cell\n"
    "class Box[X]\n"
    "  new create() => None\n"
    "type RecBox[T: Named #read] is Box[(T | box->RecBox[T])] box\n"
    "type Rec1 is (Cell ref | Box[box->Rec1] ref)\n"
    "type Rec2 is (None | Box[box->Rec2])\n"
    "class ViewBox[T: Named #read, X: Box[(T | box->RecBox[T])] #read,\n"
    "  Y: Any #any]\n"
    "  new create() => None\n"
    "  fun box make(): Box[X->Y] => Box[X->Y]\n"
    "class Hold[T: Named #read, B: Any #any]\n"
    "  new create() => None\n"
    "  fun box make(): Box[this->RecBox[T]] => Box[this->RecBox[T]]\n"
    "  fun box sample_this(x: Box[this->B]) => None\n"
    "primitive P\n"
    "  fun reify_origin[T: Any #any, B: Any #any](x: T): (Box[box->B] | None)\n"
    "  =>\n"
    "    iftype T <: Named #read then\n"
    "      let a = ViewBox[T, box->RecBox[T], B].make()\n"
    "      let cap = {()(a) => None}\n"
    "      a\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun replacethis_origin[T: Any #any, B: Any #any](x: T) =>\n"
    "    iftype T <: Named #read then\n"
    "      let h: Hold[T, B] box = Hold[T, B]\n"
    "      let h_rec = h.make()\n"
    "      None\n"
    "    end\n"
    "  fun helper[B: Any #any](\n"
    "    r1: Rec1, r2: Rec2, ob: Other box, ov: Other val, b_tp: B)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  {
    SCOPED_TRACE("reify_origin");
    ast_t* t = type_of("a");
    ASSERT_EQ(TK_NOMINAL, ast_id(t));
    ast_t* arg = ast_child(ast_childidx(t, 2));
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ASSERT_FALSE(ast_checkflag(arg, AST_FLAG_ARROW_BUILT));
  }

  // viewpoint_replacethis with a deferred arrow origin (box->RecBox[T]) opens
  // the origin and normalizes Box[this->B] to Box[box->B].
  {
    SCOPED_TRACE("replacethis_origin");
    ast_t* h_rec = type_of("h_rec");
    ASSERT_EQ(TK_NOMINAL, ast_id(h_rec));
    ast_t* def_origin = ast_child(ast_childidx(h_rec, 2));
    ASSERT_EQ(TK_ARROW, ast_id(def_origin));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(def_origin)));

    ast_t* box_this_b = type_of("x");
    ast_t* rt = viewpoint_replacethis(box_this_b, def_origin, true, &opt);
    ASSERT_NE((void*)NULL, rt);
    ASSERT_EQ(TK_NOMINAL, ast_id(rt));
    ast_t* arg = ast_child(ast_childidx(rt, 2));
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ASSERT_FALSE(ast_checkflag(arg, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(rt);
  }

  // Uniform and mixed compound origins containing a deferred TK_ARROW member.
  ast_t* r1 = type_of("r1");
  ast_t* r2 = type_of("r2");
  ast_t* ob = type_of("ob");
  ast_t* ov = type_of("ov");
  ast_t* b_tp = type_of("b_tp");

  auto make_box_r1 = [&]() -> ast_t* {
    ast_t* arr = ast_from(r1, TK_ARROW);
    ast_append(arr, ast_from(r1, TK_BOX));
    ast_append(arr, ast_dup(r1));
    return arr;
  };

  {
    ast_t* u_uni = ast_from(r1, TK_UNIONTYPE);
    ast_append(u_uni, make_box_r1());
    ast_append(u_uni, ast_dup(ob));

    ast_t* arr_rec = ast_from(u_uni, TK_ARROW);
    ast_append(arr_rec, ast_dup(u_uni));
    ast_append(arr_rec, ast_dup(r2));
    ast_t* res_rec = viewpoint_reduce(arr_rec, u_uni, true, &opt);
    ASSERT_NE((void*)NULL, res_rec);
    ASSERT_EQ(TK_ARROW, ast_id(res_rec));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_rec)));
    ASSERT_FALSE(ast_checkflag(res_rec, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res_rec);
    ast_free_unattached(arr_rec);

    ast_t* res_tp = viewpoint_type(u_uni, b_tp, &opt);
    ASSERT_NE((void*)NULL, res_tp);
    ASSERT_EQ(TK_ARROW, ast_id(res_tp));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_tp)));
    ASSERT_FALSE(ast_checkflag(res_tp, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res_tp);
    ast_free_unattached(u_uni);
  }

  {
    ast_t* u_mix = ast_from(r1, TK_UNIONTYPE);
    ast_append(u_mix, make_box_r1());
    ast_append(u_mix, ast_dup(ov));

    ast_t* res_mix = viewpoint_type(u_mix, b_tp, &opt);
    ASSERT_NE((void*)NULL, res_mix);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(res_mix));
    ASSERT_EQ((size_t)2, ast_childcount(res_mix));
    ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(res_mix, 0)));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(ast_childidx(res_mix, 0))));
    ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(res_mix, 1)));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(ast_childidx(res_mix, 1))));
    ast_free_unattached(res_mix);
    ast_free_unattached(u_mix);
  }
}


TEST_F(ViewpointOriginTest,
  FlattenCompoundHoistsExpandedRecordedStepsOverTwoChildren)
{
  const char* src =
    "class Foo\n"
    "interface A\n"
    "interface B\n"
    "interface C\n"
    "interface RecI[X: Any #any]\n"
    "class Box[X: Any #any*]\n"
    "  new create() => None\n"
    "type RecIso is (None | Foo iso | Box[box->RecIso])\n"
    "type RecT is RecI[(None | box->RecT)] iso\n"
    "type RecCD is (C iso & RecT)\n"
    "type WrapU3[X: Any #any* = RecIso^, Y: Any #any* = X!] is\n"
    "  Box[(U8 | I8 | ref->Y)]\n"
    "type WrapI3[X: Any #any* = RecCD^, Y: Any #any* = X!] is\n"
    "  Box[(A iso & B iso & ref->Y)]\n"
    "primitive P\n"
    "  fun f(\n"
    "    pre_u_hold: Box[box->(WrapU3 | RecIso)],\n"
    "    pre_i_hold: Box[box->(WrapI3 | RecCD)])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  // Precondition: unfolding WrapU3/WrapI3 leaves a deferred recorded-steps
  // arrow at child 2 of a 3-child union/intersection before PASS_FLATTEN.
  ast_t* pre_u_ref = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("pre_u_hold"), 2)), 1));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(pre_u_ref));
  ast_t* pre_u = typealias_unfold(pre_u_ref);
  ASSERT_NE((void*)NULL, pre_u);
  ast_t* pre_u_arg = ast_child(ast_childidx(pre_u, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(pre_u_arg));
  ASSERT_EQ((size_t)3, ast_childcount(pre_u_arg));
  ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(pre_u_arg, 2)));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(ast_childidx(pre_u_arg, 2)));

  ast_resetpass(pre_u, PASS_NAME_RESOLUTION);
  ASSERT_EQ(AST_OK, ast_visit(&pre_u, pre_pass_flatten, pass_flatten, &opt,
    PASS_FLATTEN));
  ast_t* flat_u_arg = ast_child(ast_childidx(pre_u, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(flat_u_arg));
  ASSERT_EQ((size_t)5, ast_childcount(flat_u_arg));
  for(ast_t* m = ast_child(flat_u_arg); m != NULL; m = ast_sibling(m))
  {
    ASSERT_NE(TK_UNIONTYPE, ast_id(m));
    ASSERT_NE(TK_ARROW, ast_id(m));
  }
  ast_free_unattached(pre_u);

  ast_t* pre_i_ref = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("pre_i_hold"), 2)), 1));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(pre_i_ref));
  ast_t* pre_i = typealias_unfold(pre_i_ref);
  ASSERT_NE((void*)NULL, pre_i);
  ast_t* pre_i_arg = ast_child(ast_childidx(pre_i, 2));
  ASSERT_EQ(TK_ISECTTYPE, ast_id(pre_i_arg));
  ASSERT_EQ((size_t)3, ast_childcount(pre_i_arg));
  ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(pre_i_arg, 2)));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(ast_childidx(pre_i_arg, 2)));

  ast_resetpass(pre_i, PASS_NAME_RESOLUTION);
  ASSERT_EQ(AST_OK, ast_visit(&pre_i, pre_pass_flatten, pass_flatten, &opt,
    PASS_FLATTEN));
  ast_t* flat_i_arg = ast_child(ast_childidx(pre_i, 2));
  ASSERT_EQ(TK_ISECTTYPE, ast_id(flat_i_arg));
  ASSERT_EQ((size_t)4, ast_childcount(flat_i_arg));
  for(ast_t* m = ast_child(flat_i_arg); m != NULL; m = ast_sibling(m))
  {
    ASSERT_NE(TK_ISECTTYPE, ast_id(m));
    ASSERT_NE(TK_ARROW, ast_id(m));
  }
  ast_free_unattached(pre_i);
}


TEST_F(ViewpointOriginTest, BuiltConstraintIsectOverTwoChildrenPreservesNesting)
{
  // A synthesized TK_ISECTTYPE under a TK_TYPEPARAM (including > 2 children
  // and nested under a union) must keep nested TK_ISECTTYPE children
  // un-hoisted through both typeexpr_hoist_same_kind_child and PASS_FLATTEN.
  const char* src =
    "interface A\n"
    "interface B\n"
    "interface C\n"
    "interface D\n"
    "primitive P\n"
    "  fun f(a: A box, b: B box, c: C box, d: D box) => None\n";

  TEST_COMPILE(src);

  ast_t* a = type_of("a");
  ast_t* b = type_of("b");
  ast_t* c = type_of("c");
  ast_t* d = type_of("d");

  auto make_outer = [&](bool synthesized, ast_t** nested_out) -> ast_t* {
    ast_t* nested = ast_from(c, TK_ISECTTYPE);
    ast_append(nested, ast_dup(c));
    ast_append(nested, ast_dup(d));

    ast_t* outer = ast_from(a, TK_ISECTTYPE);
    if(synthesized)
      ast_setflag(outer, AST_FLAG_SYNTHESIZED);
    ast_append(outer, ast_dup(a));
    ast_append(outer, ast_dup(b));
    ast_append(outer, nested);
    *nested_out = nested;
    return outer;
  };

  // Directly under TK_TYPEPARAM.
  {
    ast_t* nested = NULL;
    ast_t* outer = make_outer(true, &nested);
    ast_t* tp = ast_from(a, TK_TYPEPARAM);
    ast_append(tp, ast_from(a, TK_ID));
    ast_append(tp, outer);
    ast_append(tp, ast_from(a, TK_NONE));

    ASSERT_EQ(nested, typeexpr_hoist_same_kind_child(nested));
    ASSERT_EQ((size_t)3, ast_childcount(outer));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(outer, 2)));

    ASSERT_EQ(AST_OK, pass_flatten(&outer, &opt));
    ASSERT_EQ((size_t)3, ast_childcount(outer));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(outer, 2)));
    ast_free_unattached(tp);
  }

  // Synthesized TK_ISECTTYPE child inside a non-synthesized TK_ISECTTYPE
  // under TK_TYPEPARAM must not be hoisted by typeexpr_hoist_same_kind_child.
  {
    ast_t* nested = NULL;
    ast_t* outer = make_outer(false, &nested);
    ast_setflag(nested, AST_FLAG_SYNTHESIZED);
    ast_t* tp = ast_from(a, TK_TYPEPARAM);
    ast_append(tp, ast_from(a, TK_ID));
    ast_append(tp, outer);
    ast_append(tp, ast_from(a, TK_NONE));

    ASSERT_EQ(nested, typeexpr_hoist_same_kind_child(nested));
    ASSERT_EQ((size_t)3, ast_childcount(outer));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(outer, 2)));
    ast_free_unattached(tp);
  }

  // Synthesized TK_ISECTTYPE grandchild inside an unmarked TK_ISECTTYPE child
  // inside an unmarked TK_ISECTTYPE parent under TK_TYPEPARAM: child hoists
  // while the synthesized grandchild stays nested.
  {
    ast_t* grand = ast_from(c, TK_ISECTTYPE);
    ast_setflag(grand, AST_FLAG_SYNTHESIZED);
    ast_append(grand, ast_dup(c));
    ast_append(grand, ast_dup(d));

    ast_t* mid = ast_from(b, TK_ISECTTYPE);
    ast_append(mid, ast_dup(b));
    ast_append(mid, grand);

    ast_t* outer = ast_from(a, TK_ISECTTYPE);
    ast_append(outer, ast_dup(a));
    ast_append(outer, mid);

    ast_t* tp = ast_from(a, TK_TYPEPARAM);
    ast_append(tp, ast_from(a, TK_ID));
    ast_append(tp, outer);
    ast_append(tp, ast_from(a, TK_NONE));

    ast_t* last = typeexpr_hoist_same_kind_child(mid);
    ASSERT_EQ(grand, last);
    ASSERT_EQ((size_t)3, ast_childcount(outer));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(outer, 2)));
    ast_free_unattached(tp);
  }

  // Nested inside a TK_UNIONTYPE child of TK_TYPEPARAM.
  {
    ast_t* nested = NULL;
    ast_t* outer = make_outer(true, &nested);
    ast_t* u = ast_from(a, TK_UNIONTYPE);
    ast_append(u, outer);
    ast_append(u, ast_dup(a));
    ast_t* tp = ast_from(a, TK_TYPEPARAM);
    ast_append(tp, ast_from(a, TK_ID));
    ast_append(tp, u);
    ast_append(tp, ast_from(a, TK_NONE));

    ASSERT_EQ(nested, typeexpr_hoist_same_kind_child(nested));
    ASSERT_EQ((size_t)3, ast_childcount(outer));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(outer, 2)));

    ASSERT_EQ(AST_OK, pass_flatten(&outer, &opt));
    ASSERT_EQ((size_t)3, ast_childcount(outer));
    ASSERT_EQ(TK_ISECTTYPE, ast_id(ast_childidx(outer, 2)));
    ast_free_unattached(tp);
  }

  // Positive controls: intersections not under TK_TYPEPARAM (both plain and
  // synthesized) hoist and flatten to 4 members.
  for(bool synthesized : {false, true})
  {
    ast_t* nested = NULL;
    ast_t* outer = make_outer(synthesized, &nested);
    if(synthesized)
      ast_setflag(nested, AST_FLAG_SYNTHESIZED);
    ASSERT_EQ(AST_OK, pass_flatten(&outer, &opt));
    ASSERT_EQ((size_t)4, ast_childcount(outer));
    for(ast_t* m = ast_child(outer); m != NULL; m = ast_sibling(m))
      ASSERT_NE(TK_ISECTTYPE, ast_id(m));
    ast_free_unattached(outer);
  }
}


TEST_F(ViewpointOriginTest, EphemeralOuterViewAdaptedTupleOriginErrorsCleanly)
{
  // Adapting a tuple (or arrow opening to a tuple) origin inside an ephemeral
  // outer viewpoint must report a clean compile error instead of asserting.
  const char* src =
    "class Boxed\n"
    "type BadView[L: Any #any, R: Any #any] is L->R\n"
    "primitive P\n"
    "  fun f[T: Boxed iso, R: Any #any](\n"
    "    x: T^->BadView[box->(U8, U8), R],\n"
    "    y: T^->BadView[(U8, U8), R])\n"
    "  =>\n"
    "    None\n";

  DO(expect_errors_at(src, {
    {5, NOT_CONCRETE},
    {6, NOT_CONCRETE},
  }));
}


TEST_F(ViewpointOriginTest, IftypeNarrowedAliasIsectOriginCompiles)
{
  const char* src =
    "trait Named\n"
    "class Box[A]\n"
    "type Rec is (None | Box[box->Rec])\n"
    "interface I1[T: Named #read]\n"
    "  fun box make(): Box[this->Rec]\n"
    "interface I2[T: Named #read]\n"
    "  fun box make(): Box[this->Rec]\n"
    "type AliasI1[T: Named #read] is I1[T] box\n"
    "class Impl[T: Named #read] is (I1[T] & I2[T])\n"
    "  fun box make(): Box[this->Rec] => Box[this->Rec]\n"
    "primitive P\n"
    "  fun f[T: Any #any](x: T): (Box[box->Rec] | None) =>\n"
    "    iftype T <: Named #read then\n"
    "      let v: (AliasI1[T] & I2[T] box) = Impl[T]\n"
    "      let r = v.make()\n"
    "      let cap = {()(r) => None}\n"
    "      r\n"
    "    else\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(ViewpointOriginTest, IftypeNarrowedTypeParamOriginLeavingBranchCompiles)
{
  // Narrowed type-parameter receivers stay T->A so values bound outside the
  // `iftype` (bypassing iftype_fits branch re-narrowing) still match T->A.
  const char* src =
    "class Foo[A: Any #any]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "class Cell\n"
    "class Wrap[X: Any #any]\n"
    "  let v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "class Box[X]\n"
    "  new create() => None\n"
    "type Rec is (Cell ref | Box[box->Rec])\n"
    "class Maker[U: Foo[Cell] #read]\n"
    "  new create() => None\n"
    "  fun make(): Box[U->Rec] => Box[U->Rec]\n"
    "primitive P\n"
    "  fun direct[T: Foo[A] #read, A: Any #any](h: T): (T->A | None) =>\n"
    "    let r1 = iftype T <: Foo[A] val then\n"
    "      let d_in = h.a\n"
    "      consume d_in\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    consume r1\n"
    "  fun wrapped[T: Foo[A] #read, A: Any #any](h: T):\n"
    "    (Wrap[T->A] | None)\n"
    "  =>\n"
    "    let r2 = iftype T <: Foo[A] val then\n"
    "      let w_in = Wrap(h.a)\n"
    "      w_in\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    r2\n"
    "  fun rec_ref[T: Foo[Cell] #read](x: T): (Box[T->Rec] | None) =>\n"
    "    let r3 = iftype T <: Foo[Cell] ref then\n"
    "      let y_in = Maker[T].make()\n"
    "      y_in\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "    r3\n";

  TEST_COMPILE(src);

  ast_t* d_in = type_of("d_in");
  ASSERT_EQ(TK_ARROW, ast_id(d_in));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(d_in)));

  ast_t* w_arg = ast_child(ast_childidx(type_of("w_in"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(w_arg));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(w_arg)));

  ast_t* y_arg = ast_child(ast_childidx(type_of("y_in"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(y_arg));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(y_arg)));
}


TEST_F(ViewpointOriginTest, NonConstructableAndPreAdaptationProhibitions)
{
  const char* syntax_src =
    "primitive P\n"
    "  fun bad_c1[A: Any #any, B: ref->A]() => None\n"
    "  fun bad_if1[A: Any #any, B: Any #any]() =>\n"
    "    iftype A <: ref->B then None end\n";

  DO(expect_errors_at(syntax_src, {
    {2, "arrow types can't be used as type constraints"},
    {4, "arrow types can't be used as type constraints"}}));

  TearDown();
  SetUp();

  const char* flatten_src =
    "trait Named\n"
    "class Foo\n"
    "type IdRef[X] is ref->X\n"
    "type View[X: Any #any, Y: Any #any] is X->Y\n"
    "primitive P\n"
    "  fun bad_tp[X: Any val, B: Any #any](v: (X->B | None)) => None\n"
    "  fun bad_alias_tp[X: Any val, B: Any #any](v: (View[X, B] | None)) =>\n"
    "    None\n"
    "  fun bad_narrowed_tp[X: Any val, B: Any #any]() =>\n"
    "    iftype X <: U8 then\n"
    "      let v: (X->B | None) = None\n"
    "    end\n"
    "  fun bad_non_concrete[B: Any #any](v: (View[Named val, B] | None)) =>\n"
    "    None\n"
    "  fun bad_c2[A: Any #any, B: IdRef[A]]() => None\n"
    "  fun bad_c3[A: Any #any, B: View[Foo ref, A]]() => None\n"
    "  fun bad_if2[A: Any #any, B: Any #any]() =>\n"
    "    iftype A <: View[Foo val, B] then None end\n";

  const char* constraint_arrow =
    "constraint contains an arrow type; arrow types can't be used as type "
    "constraints";

  DO(expect_errors_at(flatten_src, {
    {6, "'X' " NOT_CONCRETE},
    {7, "'X' " NOT_CONCRETE},
    {11, "'X' " NOT_CONCRETE},
    {13, "Named val " NOT_CONCRETE},
    {15, constraint_arrow},
    {16, constraint_arrow},
    {18, constraint_arrow}}));
}


TEST_F(ViewpointOriginTest, InvariantTypeArgStructuralEqualityNormalized)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Box[A]\n"
    "type View[X: Any #any, Y: Any #any] is X->Y\n"
    "type Rec is (None | Box[box->Rec])\n"
    "type AliasBox is Foo box\n"
    "type AliasRef is Foo ref\n"
    "class G[U: Foo #read]\n"
    "  fun take(x: Box[U->Rec]) => None\n"
    "primitive P\n"
    "  fun f[B: Any #any](\n"
    "    a: Box[View[Foo box, B]],\n"
    "    b: Box[box->B],\n"
    "    c: Box[View[Bar box, B]],\n"
    "    d: Box[ref->B],\n"
    "    e: Box[B],\n"
    "    r1: Box[ref->Rec],\n"
    "    r2: Box[Rec],\n"
    "    rb: Box[box->Rec],\n"
    "    g1: G[Foo box],\n"
    "    g2: G[AliasBox],\n"
    "    g3: G[Foo ref],\n"
    "    g4: G[AliasRef])\n"
    "  =>\n"
    "    let x1: Box[box->B] = a\n"
    "    let x2: Box[View[Bar box, B]] = a\n"
    "    let x3: Box[View[Foo box, B]] = b\n"
    "    let x4: Box[View[Foo box, B]] = c\n"
    "    let x5: Box[B] = d\n"
    "    let x6: Box[ref->B] = e\n"
    "    let x7: Box[Rec] = r1\n"
    "    let x8: Box[ref->Rec] = r2\n"
    "    g1.take(rb)\n"
    "    g2.take(rb)\n"
    "    g3.take(r2)\n"
    "    g4.take(r2)\n"
    "    let g_eq1: G[Foo box] = g2\n"
    "    let g_eq2: G[Foo ref] = g4\n"
    "    None";

  TEST_COMPILE(src);

  ast_t* a_arg = typealias_unfold(ast_child(ast_childidx(type_of("a"), 2)));
  ast_t* b_arg = ast_child(ast_childidx(type_of("b"), 2));
  ast_t* c_arg = typealias_unfold(ast_child(ast_childidx(type_of("c"), 2)));
  ASSERT_NE((void*)NULL, a_arg);
  ASSERT_NE((void*)NULL, c_arg);
  ASSERT_TRUE(type_same_tree(a_arg, b_arg));
  ASSERT_TRUE(type_same_tree(a_arg, c_arg));
  ast_free_unattached(a_arg);
  ast_free_unattached(c_arg);
  ASSERT_TRUE(type_same_tree(type_of("d"), type_of("e")));
  ASSERT_TRUE(type_same_tree(type_of("r1"), type_of("r2")));

  auto take_param = [&](const char* var) -> ast_t* {
    ast_t* recv = type_of(var);
    deferred_reification_t* find = lookup(&opt, recv, recv,
      stringtab(opt.strtab, "take"));
    if(find == NULL)
      return NULL;
    ast_t* fun = deferred_reify_method_def(find, find->ast, &opt);
    deferred_reify_free(find);
    if(fun == NULL)
      return NULL;
    ast_t* x_type = ast_dup(ast_childidx(ast_child(ast_childidx(fun, 3)), 1));
    ast_free_unattached(fun);
    return x_type;
  };

  ast_t* p1 = take_param("g1");
  ast_t* p2 = take_param("g2");
  ast_t* p3 = take_param("g3");
  ast_t* p4 = take_param("g4");
  ASSERT_NE((void*)NULL, p1);
  ASSERT_NE((void*)NULL, p2);
  ASSERT_NE((void*)NULL, p3);
  ASSERT_NE((void*)NULL, p4);
  ASSERT_TRUE(type_same_tree(p1, type_of("rb")));
  ASSERT_TRUE(type_same_tree(p2, type_of("rb")));
  ASSERT_TRUE(type_same_tree(p3, type_of("r2")));
  ASSERT_TRUE(type_same_tree(p4, type_of("r2")));
  ast_free_unattached(p1);
  ast_free_unattached(p2);
  ast_free_unattached(p3);
  ast_free_unattached(p4);
}


TEST_F(ViewpointOriginTest, DeferredAliasLeftNoExponentialBlowup)
{
  // On the left of a deferred recursive-alias arrow, ephemeral (`iso^`) alias
  // DAGs normalize to bare `iso^` instead of splicing into an O(2^N) AST.
  // Non-normalizing mixed-cap aliases and mutually recursive rings preserve
  // `TK_TYPEALIASREF` instead of splicing.
  std::string src =
    "class Box[X: Any #any*, Y: Any #any*]\n"
    "class Wrap[X: Any #any*]\n"
    "type S is (None | Wrap[box->S])\n"
    "type Node[L: Any #any*, R: Any #any*] is Box[L->R, L->R] iso^\n"
    "type NodeBox[L: Any #any*, R: Any #any*] is\n"
    "  Box[box->(L->R), box->(L->R)] iso^\n"
    "type NodeRing[L: Any #any*, R: Any #any*] is\n"
    "  Box[(None | L->R), (None | L->R)] iso^\n"
    "type D25 is Box[U32, U32] iso^\n"
    "type B25 is Box[U32, U32] iso^\n"
    "type EU0 is Box[U32, U32] iso^\n"
    "type EV0 is Box[U32, U32] iso^\n"
    "type MixAlias is (Box[U32, U32] box | Box[U32, U32] val)\n";

  for(int i = 24; i >= 0; i--)
  {
    src += "type D" + std::to_string(i) + " is Node[D" +
      std::to_string(i + 1) + ", S]\n";
    src += "type B" + std::to_string(i) + " is NodeBox[B" +
      std::to_string(i + 1) + ", S]\n";
  }

  for(int i = 1; i <= 25; i++)
  {
    src += "type EU" + std::to_string(i) + " is (EU" +
      std::to_string(i - 1) + " | EV" + std::to_string(i - 1) + ")\n";
    src += "type EV" + std::to_string(i) + " is (EU" +
      std::to_string(i - 1) + " | EV" + std::to_string(i - 1) + ")\n";
  }

  for(int i = 0; i < 25; i++)
  {
    src += "type A" + std::to_string(i) + " is NodeRing[A" +
      std::to_string(i + 1) + ", A" + std::to_string(i) + "]\n";
  }

  src +=
    "type A25 is NodeRing[A0, A25]\n"
    "primitive P\n"
    "  fun f(d0: D0, m0: MixAlias, eu: EU25, b0: B0, a0: A0, s: S) => None\n";

  TEST_COMPILE(src.c_str());

  ast_t* m0 = type_of("m0");
  ast_t* eu = type_of("eu");
  ast_t* s_ty = type_of("s");
  ast_t* m_arr = make_arrow(m0, ast_dup(m0), ast_dup(s_ty));
  ast_t* m_res = viewpoint_reduce(m_arr, ast_child(m_arr), true, &opt);
  ASSERT_NE((void*)NULL, m_res);
  ASSERT_EQ(TK_ARROW, ast_id(m_res));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(m_res)));
  ast_free_unattached(m_res);
  ast_free_unattached(m_arr);

  ast_t* eu_arr = make_arrow(eu, ast_dup(eu), ast_dup(s_ty));
  ast_t* eu_res = viewpoint_reduce(eu_arr, ast_child(eu_arr), true, &opt);
  ASSERT_NE((void*)NULL, eu_res);
  ASSERT_EQ(TK_ARROW, ast_id(eu_res));
  ASSERT_EQ(TK_ISO, ast_id(ast_child(eu_res)));
  ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(eu_res)));
  ASSERT_FALSE(ast_checkflag(eu_res, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(eu_res);
  ast_free_unattached(eu_arr);

  ast_t* ud0 = typealias_unfold(type_of("d0"));
  ASSERT_NE((void*)NULL, ud0);
  ASSERT_EQ(TK_NOMINAL, ast_id(ud0));
  ast_t* d0_arg = ast_child(ast_childidx(ud0, 2));
  ASSERT_EQ(TK_ARROW, ast_id(d0_arg));
  ASSERT_EQ(TK_ISO, ast_id(ast_child(d0_arg)));
  ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(d0_arg)));
  ASSERT_FALSE(ast_checkflag(d0_arg, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(ud0);

  ast_t* ub0 = typealias_unfold(type_of("b0"));
  ASSERT_NE((void*)NULL, ub0);
  ASSERT_EQ(TK_NOMINAL, ast_id(ub0));
  ast_t* b0_arg = ast_child(ast_childidx(ub0, 2));
  ASSERT_EQ(TK_ARROW, ast_id(b0_arg));
  ast_t* b0_in = ast_childidx(b0_arg, 1);
  ASSERT_EQ(TK_ARROW, ast_id(b0_in));
  ASSERT_EQ(TK_ISO, ast_id(ast_child(b0_in)));
  ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(b0_in)));
  ASSERT_FALSE(ast_checkflag(b0_in, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(ub0);

  ast_t* ua0 = typealias_unfold(type_of("a0"));
  ASSERT_NE((void*)NULL, ua0);
  ASSERT_EQ(TK_NOMINAL, ast_id(ua0));
  ast_t* a0_u = ast_child(ast_childidx(ua0, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(a0_u));
  ast_t* a0_arg = ast_childidx(a0_u, 1);
  ASSERT_EQ(TK_ARROW, ast_id(a0_arg));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(a0_arg)));
  ast_free_unattached(ua0);
}


TEST_F(ViewpointOriginTest, ActiveUnfoldingNestedLeftArrowNormalizes)
{
  const char* src =
    "class Foo\n"
    "class Box[X: Any #any]\n"
    "type Wrap[L: Any #any, R: Any #any] is Box[(None | L->R)] box\n"
    "type WrapBox[L: Any #any, R: Any #any] is Box[(None | box->(L->R))] box\n"
    "type Outer[X: Any #any, Y: Any #any] is Wrap[X->Y, Y]\n"
    "type OuterBox[X: Any #any, Y: Any #any] is WrapBox[X->Y, Y]\n"
    "type RecBox is Outer[Foo box, RecBox]\n"
    "type RecBox2 is OuterBox[Foo box, RecBox2]\n"
    "primitive P\n"
    "  fun f(rb: RecBox, rb2: RecBox2) => None\n";

  TEST_COMPILE(src);

  ast_t* urb = typealias_unfold(type_of("rb"));
  ASSERT_NE((void*)NULL, urb);
  ASSERT_EQ(TK_NOMINAL, ast_id(urb));
  ast_t* u = ast_child(ast_childidx(urb, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(u));
  ast_t* arr = ast_childidx(u, 1);
  ASSERT_EQ(TK_ARROW, ast_id(arr));
  ast_t* inner = ast_child(arr);
  ASSERT_EQ(TK_ARROW, ast_id(inner));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(inner)));
  ASSERT_FALSE(ast_checkflag(inner, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(urb);

  ast_t* urb2 = typealias_unfold(type_of("rb2"));
  ASSERT_NE((void*)NULL, urb2);
  ASSERT_EQ(TK_NOMINAL, ast_id(urb2));
  ast_t* u2 = ast_child(ast_childidx(urb2, 2));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(u2));
  ast_t* outer2 = ast_childidx(u2, 1);
  ASSERT_EQ(TK_ARROW, ast_id(outer2));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(outer2)));
  ast_t* arr2 = ast_childidx(outer2, 1);
  ASSERT_EQ(TK_ARROW, ast_id(arr2));
  ast_t* inner2 = ast_child(arr2);
  ASSERT_EQ(TK_ARROW, ast_id(inner2));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(inner2)));
  ASSERT_FALSE(ast_checkflag(inner2, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(urb2);
}


TEST_F(ViewpointOriginTest, OpenLeftArrowNegativeGuardsModifiedAndViewCtx)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "class Hold[X: Any #any]\n"
    "  let pair: (X, C ref)\n"
    "  new create(x: X) => pair = (consume x, C)\n"
    "class Box[X: Any #any]\n"
    "type Rec is (None | Box[box->Rec])\n"
    "primitive P\n"
    "  fun f[A: Any #any, B: Any #any](\n"
    "    c_trn: C trn, c_box: C box, b_tp: B, rec_v: Rec, h: Hold[A] iso)\n"
    "  =>\n"
    "    let both = (consume h).pair\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* c_trn = type_of("c_trn");
  ast_t* c_box = type_of("c_box");
  ast_t* b_tp = type_of("b_tp");
  ast_t* rec_v = type_of("rec_v");
  ast_t* both = type_of("both");
  ASSERT_EQ(TK_TUPLETYPE, ast_id(both));
  ast_t* ctx_left = ast_childidx(both, 1);
  ASSERT_EQ(TK_ARROW, ast_id(ctx_left));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(ctx_left));

  // Positive control: unmodified `trn->C trn` (a non-`ref` right side that
  // reduces to `C trn`) normalizes on the left side to bare TK_TRN.
  ast_t* unmod_left = ast_from(c_trn, TK_ARROW);
  ast_append(unmod_left, ast_from(c_trn, TK_TRN));
  ast_append(unmod_left, ast_dup(c_trn));

  {
    ast_t* vt = viewpoint_type(unmod_left, b_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_TRN, ast_id(ast_child(vt)));
    ASSERT_FALSE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(vt);

    ast_t* outer = ast_from(unmod_left, TK_ARROW);
    ast_append(outer, ast_dup(unmod_left));
    ast_append(outer, ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(outer, ast_child(outer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_TRN, ast_id(ast_child(red)));
    ASSERT_FALSE(ast_checkflag(red, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(red);
    ast_free_unattached(outer);
  }

  ast_free_unattached(unmod_left);

  // Modified compactable `(trn->C trn)!`, view-context arrows, and unreadable
  // compactable `tag->C box` (where `viewpoint_upper` returns NULL) must stay
  // opaque non-NULL TK_ARROW left sides rather than collapsing or returning
  // NULL.
  ast_t* mod_left = ast_from(c_trn, TK_ARROW);
  ast_append(mod_left, ast_from(c_trn, TK_TRN));
  ast_append(mod_left, ast_dup(c_trn));
  arrow_mods_append(mod_left, CAP_EPH_ALIAS, mod_left);

  ast_t* tag_left = ast_from(c_box, TK_ARROW);
  ast_append(tag_left, ast_from(c_box, TK_TAG));
  ast_append(tag_left, ast_dup(c_box));

  for(ast_t* left : {mod_left, ctx_left, tag_left})
  {
    ast_t* vt = viewpoint_type(left, b_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* outer = ast_from(left, TK_ARROW);
    ast_append(outer, ast_dup(left));
    ast_append(outer, ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(outer, ast_child(outer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);
    ast_free_unattached(outer);
  }

  ast_free_unattached(tag_left);
  ast_free_unattached(mod_left);
}


TEST_F(ViewpointOriginTest,
  UniformAliasDagNormalizesWithoutExponentialBlowup)
{
  std::string src =
    "class A\n"
    "interface If1\n"
    "interface If2\n"
    "class Wrap[X: Any #any*]\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "type WrapView[L: Any #any*, R: Any #any*] is Wrap[L->R]\n"
    "type S is (None | Wrap[box->S])\n"
    "type AU0 is A box\n"
    "type AV0 is A box\n"
    "type AI0 is If1 box\n"
    "type AJ0 is If2 box\n"
    "type AW0[U: A #read] is box->U ref\n"
    "type AX0[U: A #read] is box->U ref\n";

  for(int i = 1; i <= 30; i++)
  {
    src += "type AU" + std::to_string(i) + " is (AU" + std::to_string(i - 1) +
      " | AV" + std::to_string(i - 1) + ")\n";
    src += "type AV" + std::to_string(i) + " is (AU" + std::to_string(i - 1) +
      " | AV" + std::to_string(i - 1) + ")\n";
    src += "type AI" + std::to_string(i) + " is (AI" + std::to_string(i - 1) +
      " & AJ" + std::to_string(i - 1) + ")\n";
    src += "type AJ" + std::to_string(i) + " is (AI" + std::to_string(i - 1) +
      " & AJ" + std::to_string(i - 1) + ")\n";
    src += "type AW" + std::to_string(i) + "[U: A #read] is (AW" +
      std::to_string(i - 1) + "[U] | AX" + std::to_string(i - 1) + "[U])\n";
    src += "type AX" + std::to_string(i) + "[U: A #read] is (AW" +
      std::to_string(i - 1) + "[U] | AX" + std::to_string(i - 1) + "[U])\n";
  }

  src +=
    "primitive P\n"
    "  fun f[T: Any #any, U: A #read](\n"
    "    du: WrapView[AU30, S],\n"
    "    eu: View[AU30, T],\n"
    "    ai30: AI30,\n"
    "    aw30: AW30[U],\n"
    "    s_v: S,\n"
    "    t_v: T)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src.c_str());

  ast_t* du = typealias_unfold(type_of("du"));
  ASSERT_NE((void*)NULL, du);
  ast_t* du_arg = ast_child(ast_childidx(du, 2));
  ASSERT_EQ(TK_ARROW, ast_id(du_arg));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(du_arg)));
  ASSERT_FALSE(ast_checkflag(du_arg, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(du);

  ast_t* eu = typealias_unfold(type_of("eu"));
  ASSERT_NE((void*)NULL, eu);
  ASSERT_EQ(TK_ARROW, ast_id(eu));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(eu)));
  ASSERT_FALSE(ast_checkflag(eu, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(eu);

  ast_t* ai30 = type_of("ai30");
  ast_t* aw30 = type_of("aw30");
  ast_t* s_v = type_of("s_v");
  ast_t* t_v = type_of("t_v");

  for(ast_t* dag_left : {ai30, aw30})
  {
    ast_t* ei = viewpoint_type(dag_left, t_v, &opt);
    ASSERT_NE((void*)NULL, ei);
    ASSERT_EQ(TK_ARROW, ast_id(ei));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(ei)));
    ASSERT_FALSE(ast_checkflag(ei, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(ei);

    ast_t* di_arr = ast_from(dag_left, TK_ARROW);
    ast_append(di_arr, ast_dup(dag_left));
    ast_append(di_arr, ast_dup(s_v));
    ast_t* di = viewpoint_reduce(di_arr, ast_child(di_arr), true, &opt);
    ASSERT_NE((void*)NULL, di);
    ASSERT_EQ(TK_ARROW, ast_id(di));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(di)));
    ASSERT_FALSE(ast_checkflag(di, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(di);
    ast_free_unattached(di_arr);
  }
}


TEST_F(ViewpointOriginTest, CompoundAndModifiedArrowsExpandBeforeListedBound)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "class Foo\n"
    "class Bar\n"
    "class Hold[X: Any #any]\n"
    "  let pair: (X, C ref)\n"
    "  new create(x: X) => pair = (consume x, C)\n"
    "type Mix is (Foo box | Bar val)\n"
    "primitive P\n"
    "  fun f[A: Any #any, T: Any #read](\n"
    "    t_v: T,\n"
    "    c_ref: C ref,\n"
    "    foo_box: Foo box,\n"
    "    bar_val: Bar val,\n"
    "    mix_v: Mix,\n"
    "    h: Hold[A] iso)\n"
    "  =>\n"
    "    let both = (consume h).pair\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* t_v = type_of("t_v");
  ast_t* c_ref = type_of("c_ref");
  ast_t* foo_box = type_of("foo_box");
  ast_t* bar_val = type_of("bar_val");
  ast_t* mix_v = type_of("mix_v");
  ast_t* both = type_of("both");
  ASSERT_EQ(TK_TUPLETYPE, ast_id(both));
  ast_t* ctx_arr = ast_childidx(both, 1);
  ASSERT_EQ(TK_ARROW, ast_id(ctx_arr));
  ASSERT_NE((void*)NULL, ast_arrow_view_ctx(ctx_arr));

  // Compound or alias left side over a varying inner arrow.
  ast_t* u_left = ast_from(foo_box, TK_UNIONTYPE);
  ast_append(u_left, ast_dup(foo_box));
  ast_append(u_left, ast_dup(bar_val));

  for(ast_t* left : {u_left, mix_v})
  {
    ast_t* outer = ast_from(left, TK_ARROW);
    ast_append(outer, ast_dup(left));
    ast_append(outer, ast_dup(ctx_arr));

    ASSERT_TRUE(viewpoint_can_be_read(outer, &opt));
    ast_t* upper = viewpoint_upper(outer, &opt);
    ast_t* lower = viewpoint_lower(outer, &opt);
    ASSERT_NE((void*)NULL, upper);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(upper));
    ASSERT_EQ((size_t)2, ast_childcount(upper));
    ASSERT_NE((void*)NULL, lower);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(lower));
    ASSERT_EQ((size_t)2, ast_childcount(lower));
    ast_free_unattached(upper);
    ast_free_unattached(lower);
    ast_free_unattached(outer);
  }

  ast_free_unattached(u_left);

  // View left with whole-type mods over a compound right side.
  ast_t* view_left = ast_from(t_v, TK_ARROW);
  ast_append(view_left, ast_dup(t_v));
  ast_append(view_left, ast_dup(c_ref));

  ast_t* u_right = ast_from(c_ref, TK_UNIONTYPE);
  ast_append(u_right, ast_dup(c_ref));
  ast_append(u_right, ast_dup(bar_val));

  ast_t* mod_outer = ast_from(t_v, TK_ARROW);
  ast_append(mod_outer, view_left);
  ast_append(mod_outer, u_right);
  arrow_mods_append(mod_outer, CAP_EPH_ALIAS, mod_outer);

  ASSERT_TRUE(viewpoint_can_be_read(mod_outer, &opt));
  ast_t* mod_upper = viewpoint_upper(mod_outer, &opt);
  ast_t* mod_lower = viewpoint_lower(mod_outer, &opt);
  ASSERT_NE((void*)NULL, mod_upper);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(mod_upper));
  ASSERT_NE((void*)NULL, mod_lower);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(mod_lower));
  ast_free_unattached(mod_upper);
  ast_free_unattached(mod_lower);
  ast_free_unattached(mod_outer);
}


TEST_F(ViewpointOriginTest, MixedCapRecursiveAliasStaysFoldedOnArrowLeft)
{
  const char* src =
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "type SMix is (Foo val | Box[box->SMix] ref)\n"
    "type RecIso is (None | Foo iso | Box[box->RecIso])\n"
    "type BoxRecStep[X: Any #any* = RecIso^, Y: Any #any* = X!] is Box[Y]\n"
    "primitive P\n"
    "  fun f(\n"
    "    foo_ref: Foo ref,\n"
    "    foo_box: Foo box,\n"
    "    smix: SMix,\n"
    "    rec_iso: RecIso,\n"
    "    rec_step: Box[box->(BoxRecStep | RecIso)])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* foo_ref = type_of("foo_ref");
  ast_t* foo_box = type_of("foo_box");
  ast_t* smix = type_of("smix");
  ast_t* rec_iso = type_of("rec_iso");

  // Foo ref->((Foo box->SMix)->SMix) reduces the inner left arrow with
  // in_typeargs == true, normalizing to (box->SMix)->SMix without unfolding
  // SMix.
  ast_t* ref_outer = make_arrow(foo_ref, ast_dup(foo_ref),
    make_arrow(foo_box,
      make_arrow(foo_box, ast_dup(foo_box), ast_dup(smix)),
      ast_dup(smix)));
  ast_t* ref_res = viewpoint_reduce(ref_outer, ast_child(ref_outer), true,
    &opt);
  ASSERT_NE((void*)NULL, ref_res);
  ASSERT_EQ(TK_ARROW, ast_id(ref_res));
  ast_t* ref_left = ast_child(ref_res);
  ASSERT_EQ(TK_ARROW, ast_id(ref_left));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(ref_left)));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(ref_left, 1)));
  ast_free_unattached(ref_res);
  ast_free_unattached(ref_outer);

  // Foo box->((Foo box->SMix)->SMix) keeps SMix folded inside the nested left
  // arrow when normalizing deferred inner arrows.
  ast_t* box_outer = make_arrow(foo_box, ast_dup(foo_box),
    make_arrow(foo_box,
      make_arrow(foo_box, ast_dup(foo_box), ast_dup(smix)),
      ast_dup(smix)));
  ast_t* box_res = viewpoint_reduce(box_outer, ast_child(box_outer), true,
    &opt);
  ASSERT_NE((void*)NULL, box_res);
  ASSERT_EQ(TK_ARROW, ast_id(box_res));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(box_res)));
  ast_t* box_inner = ast_childidx(box_res, 1);
  ASSERT_EQ(TK_ARROW, ast_id(box_inner));
  ast_t* box_inner_left = ast_child(box_inner);
  ASSERT_EQ(TK_ARROW, ast_id(box_inner_left));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(box_inner_left)));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(box_inner_left, 1)));
  ast_free_unattached(box_res);
  ast_free_unattached(box_outer);

  // Recursive recorded-steps arrow on the left of a deferred arrow stays
  // deferred under viewpoint_reduce(..., in_typeargs == true).
  ast_t* brs_ref = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("rec_step"), 2)), 1));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(brs_ref));
  ast_t* step_y = ast_childidx(ast_childidx(brs_ref, 1), 1);
  ASSERT_EQ(TK_ARROW, ast_id(step_y));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(step_y));

  ast_t* step_outer = make_arrow(foo_box, ast_dup(foo_box),
    make_arrow(step_y, ast_dup(step_y), ast_dup(rec_iso)));
  ast_t* step_res = viewpoint_reduce(step_outer, ast_child(step_outer), true,
    &opt);
  ASSERT_NE((void*)NULL, step_res);
  ASSERT_EQ(TK_ARROW, ast_id(step_res));
  ast_t* u_inner = ast_childidx(step_res, 1);
  ASSERT_EQ(TK_ARROW, ast_id(u_inner));
  ast_t* u_left = ast_child(u_inner);
  ASSERT_EQ(TK_ARROW, ast_id(u_left));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(u_left));
  ast_free_unattached(step_res);
  ast_free_unattached(step_outer);
}


TEST_F(ViewpointOriginTest,
  TraitsAndReplaceTypeKeepRecursiveRecordedStepsDeferred)
{
  // `viewpoint_replacethis` strips `CStep ref->` from `BoxStar[this->Y]`
  // (where `Y = X!` resolved during flatten) and matches the unfolded union
  // argument.
  {
    const char* src =
      "class C\n"
      "class BoxStar[X: Any #any*]\n"
      "  new create() => None\n"
      "type RecIso is (None | C iso | BoxStar[box->RecIso])\n"
      "class CStep[X: Any #any* = RecIso^, Y: Any #any* = X!]\n"
      "  new create() => None\n"
      "  fun box foo(x: BoxStar[this->Y]): BoxStar[this->Y] => x\n"
      "primitive P\n"
      "  fun f(arg: BoxStar[(None | C iso | BoxStar[box->RecIso])]) =>\n"
      "    let c: CStep ref = CStep\n"
      "    let r = c.foo(arg)\n"
      "    None\n";

    TEST_COMPILE(src);

    ast_t* r_type = type_of("r");
    ASSERT_EQ(TK_NOMINAL, ast_id(r_type));
    ast_t* r_arg = ast_child(ast_childidx(r_type, 2));
    ASSERT_EQ(TK_UNIONTYPE, ast_id(r_arg));
    ASSERT_NE(TK_ARROW, ast_id(r_arg));
  }

  // Trait signature comparison must terminate cleanly (not stack overflow) on
  // a recursive recorded-steps viewpoint `(ref->S!)^` whose expansion produces
  // another recorded-steps viewpoint inside `Box[...]`.
  {
    TearDown();
    SetUp();
    const char* clash_src =
      "class Box[A: Any #any*]\n"
      "type R[X: Any #any*] is (Box[X^] iso | None)\n"
      "type S is R[S!]\n"
      "trait T1[X: Any #any*]\n"
      "  fun f(x: X^) => None\n"
      "trait T2\n"
      "  fun f(x: (Box[S] iso | None)) => None\n"
      "class C is (T1[S!] & T2)\n";

    const char* errs[] = { "clashing definitions for method 'f'", NULL };
    DO(test_expected_errors(clash_src, "expr", errs));
  }

  // `viewpoint_reifytypeparam` must leave a recursive recorded-steps viewpoint
  // `(ref->S!)^` deferred across unrelated substitutions rather than unfolding
  // `S!` on every pass.
  {
    TearDown();
    SetUp();
    const char* src =
      "class Box[A: Any #any*]\n"
      "type R[X: Any #any*] is (Box[X^] iso | None)\n"
      "type S is R[S!]\n"
      "primitive P\n"
      "  fun g[T: Any #read](t: T, s: S, u8_v: U8) => None\n";

    TEST_COMPILE(src);

    ast_t* s_unfolded = typealias_unfold(type_of("s"));
    ASSERT_NE((void*)NULL, s_unfolded);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(s_unfolded));
    ast_t* box_m = ast_child(s_unfolded);
    ASSERT_EQ(TK_NOMINAL, ast_id(box_m));
    ast_t* rec_step = ast_child(ast_childidx(box_m, 2));
    ASSERT_EQ(TK_ARROW, ast_id(rec_step));
    ASSERT_NE((void*)NULL, viewpoint_recorded_type(rec_step));

    ast_t* t_tp = type_of("t");
    ast_t* u8_v = type_of("u8_v");
    ast_t* t_u8 = ast_from(t_tp, TK_ARROW);
    ast_append(t_u8, ast_dup(t_tp));
    ast_append(t_u8, ast_dup(u8_v));
    ast_t* tup = ast_from(t_tp, TK_TUPLETYPE);
    ast_append(tup, t_u8);
    ast_append(tup, ast_dup(box_m));

    ast_t* split = viewpoint_reifytypeparam(tup, t_tp, &opt);
    ASSERT_NE((void*)NULL, split);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(split));
    ASSERT_EQ((size_t)3, ast_childcount(split));
    for(ast_t* elem = ast_child(split); elem != NULL; elem = ast_sibling(elem))
    {
      ASSERT_EQ(TK_TUPLETYPE, ast_id(elem));
      ast_t* split_box = ast_childidx(elem, 1);
      ASSERT_EQ(TK_NOMINAL, ast_id(split_box));
      ast_t* split_arg = ast_child(ast_childidx(split_box, 2));
      ASSERT_EQ(TK_ARROW, ast_id(split_arg));
      ASSERT_NE((void*)NULL, viewpoint_recorded_type(split_arg));
      ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(split_arg, 1)));
    }

    viewpoint_reify_free(split, NULL);
    ast_free_unattached(tup);
    ast_free_unattached(s_unfolded);
  }
}


TEST_F(ViewpointOriginTest, OpenDeferredLeftGuardsCrossModeUnfold)
{
  const char* src =
    "class Box[A: Any #any*, Base: Any #any* = None]\n"
    "type WrapL[X: Any #any, Y: Any #any] is Box[X->Y, (None | X)] ref\n"
    "type S is (None | Box[box->S])\n"
    "type AUnf is WrapL[AUnf, S]\n"
    "primitive P\n"
    "  fun f(au: AUnf) => None\n";

  TEST_COMPILE(src);

  ast_t* au = type_of("au");
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(au));
  ast_t* u_flat = typealias_unfold(au);
  ast_t* u_nested = typealias_unfold_nested(au);
  ASSERT_NE((void*)NULL, u_flat);
  ASSERT_NE((void*)NULL, u_nested);
  ASSERT_TRUE(type_same_tree(u_flat, u_nested));
  ASSERT_EQ(TK_NOMINAL, ast_id(u_flat));
  ast_t* arg0 = ast_child(ast_childidx(u_flat, 2));
  ASSERT_EQ(TK_ARROW, ast_id(arg0));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(arg0)));
  ast_free_unattached(u_flat);
  ast_free_unattached(u_nested);
}


TEST_F(ViewpointOriginTest,
  ViewsThroughRefNormalizesInCompoundAndDeferredOrigins)
{
  const char* src =
    "class Foo\n"
    "class Box[X: Any #any*]\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "type BoxOfView[L: Any #any*, R: Any #any*] is Box[L->R]\n"
    "type BoxView[R: Any #any*] is box->R\n"
    "type Rec is (None | Box[box->Rec])\n"
    "primitive P\n"
    "  fun f[U: Foo #read, A: Any #any](\n"
    "    bv: BoxView[U ref],\n"
    "    foo_box: Foo box,\n"
    "    a_tp: A,\n"
    "    c_defer: BoxOfView[BoxView[U ref], Rec],\n"
    "    c_eph_fixed: BoxOfView[View[Foo iso^, U ref], Rec],\n"
    "    c_neg: BoxOfView[View[Foo iso^, U box], Rec])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* bv = typealias_unfold(type_of("bv"));
  ast_t* foo_box = type_of("foo_box");
  ast_t* a_tp = type_of("a_tp");
  ASSERT_NE((void*)NULL, bv);
  ASSERT_EQ(TK_ARROW, ast_id(bv));

  ast_t* u_left = ast_from(bv, TK_UNIONTYPE);
  ast_append(u_left, ast_dup(bv));
  ast_append(u_left, ast_dup(foo_box));
  ast_t* c_eager = viewpoint_type(u_left, a_tp, &opt);
  ASSERT_NE((void*)NULL, c_eager);
  ASSERT_EQ(TK_ARROW, ast_id(c_eager));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(c_eager)));
  ASSERT_FALSE(ast_checkflag(c_eager, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(c_eager);
  ast_free_unattached(u_left);
  ast_free_unattached(bv);

  ast_t* c_defer = typealias_unfold(type_of("c_defer"));
  ASSERT_NE((void*)NULL, c_defer);
  ast_t* c_defer_arg = ast_child(ast_childidx(c_defer, 2));
  ASSERT_EQ(TK_ARROW, ast_id(c_defer_arg));
  ASSERT_EQ(TK_BOX, ast_id(ast_child(c_defer_arg)));
  ASSERT_FALSE(ast_checkflag(c_defer_arg, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(c_defer);

  ast_t* c_eph_fixed = typealias_unfold(type_of("c_eph_fixed"));
  ASSERT_NE((void*)NULL, c_eph_fixed);
  ast_t* c_eph_fixed_arg = ast_child(ast_childidx(c_eph_fixed, 2));
  ASSERT_EQ(TK_ARROW, ast_id(c_eph_fixed_arg));
  ASSERT_EQ(TK_ISO, ast_id(ast_child(c_eph_fixed_arg)));
  ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(c_eph_fixed_arg)));
  ASSERT_FALSE(ast_checkflag(c_eph_fixed_arg, AST_FLAG_ARROW_BUILT));
  ast_free_unattached(c_eph_fixed);

  ast_t* c_neg = typealias_unfold(type_of("c_neg"));
  ASSERT_NE((void*)NULL, c_neg);
  ast_t* c_neg_arg = ast_child(ast_childidx(c_neg, 2));
  ASSERT_EQ(TK_ARROW, ast_id(c_neg_arg));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(c_neg_arg)));
  ast_t* neg_left = typealias_unfold(ast_child(c_neg_arg));
  ASSERT_NE((void*)NULL, neg_left);
  ASSERT_EQ(TK_ARROW, ast_id(neg_left));
  ast_t* neg_arr = ast_from(neg_left, TK_ARROW);
  ast_append(neg_arr, neg_left);
  ast_append(neg_arr, ast_dup(ast_childidx(c_neg_arg, 1)));
  ast_t* neg_red = viewpoint_reduce(neg_arr, ast_child(neg_arr), true, &opt);
  ASSERT_NE((void*)NULL, neg_red);
  ASSERT_EQ(TK_ARROW, ast_id(neg_red));
  ASSERT_EQ(TK_ARROW, ast_id(ast_child(neg_red)));
  ast_free_unattached(neg_red);
  ast_free_unattached(neg_arr);
  ast_free_unattached(c_neg);
}


TEST_F(ViewpointOriginTest, TraitReduceViewpointsLeftNestedArrowSpineNoBlowup)
{
  // A deep left-nested arrow spine in an inherited trait diamond whose
  // parameter list differs syntactically (forcing signature viewpoint
  // reduction) must not hit exponential blowup, while Foo ref -> Alias
  // expanding to an arrow still visits the newly exposed left side.
  std::string src =
    "interface HasNew\n"
    "  new create()\n"
    "class Foo is HasNew\n"
    "  new create() => None\n"
    "class Bar\n"
    "class Box[X: Any #any*] is HasNew\n"
    "  new create() => None\n"
    "class BoxStar[X: Any #any*]\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "trait L0[X: HasNew #read, Y: HasNew #read, U: Foo #read]\n"
    "  fun m[V: U](x: BoxStar[X->Y], z: BoxStar[V->Bar ref])\n"
    "trait R0[X: HasNew #read, Y: HasNew #read, U: Foo #read]\n"
    "  fun m[V: U](x: BoxStar[X->Y], z: BoxStar[Bar ref])\n";

  for(int i = 1; i <= 24; i++)
  {
    src += "trait L" + std::to_string(i) +
      "[X: HasNew #read, Y: HasNew #read, U: Foo #read] is L" +
      std::to_string(i - 1) + "[X->Y, Y, U]\n";
    src += "trait R" + std::to_string(i) +
      "[X: HasNew #read, Y: HasNew #read, U: Foo #read] is R" +
      std::to_string(i - 1) + "[X->Y, Y, U]\n";
  }

  src +=
    "trait Diamond[X: Foo #read, Y: Foo #read] is\n"
    "  (L24[X, Y, Foo ref] & R24[X, Y, Foo ref])\n"
    "type AliasExp[L: Any #any*, R: Any #any*] is View[L, R]\n"
    "trait TrExp1[U: Foo #read, B: Any #any]\n"
    "  fun f[V: U](x: BoxStar[V->AliasExp[Box[V->Bar box] iso^, B]])\n"
    "trait TrExp2[B: Any #any]\n"
    "  fun f[V: Foo ref](x: BoxStar[V->View[Box[Bar box] iso^, B]])\n"
    "trait ImplExp[B: Any #any] is (TrExp1[Foo ref, B] & TrExp2[B])\n";

  TEST_COMPILE(src.c_str());
}


TEST_F(ViewpointOriginTest, DeferredArrowUnfoldMemoNoPoisoningOrReentry)
{
  const char* src =
    "class C\n"
    "class Foo\n"
    "class Box[X: Any #any*, Base: Any #any* = None]\n"
    "type Id[X: Any #any*] is X\n"
    "type Id2[X: Any #any*] is Id[X]\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "type View2[L: Any #any*, R: Any #any*] is L->R\n"
    "type Wrap[L: Any #any*, R: Any #any*] is Box[L->R, (None | L)] ref\n"
    "type R1 is Wrap[R2, R1]\n"
    "type R2 is Wrap[R1, R2]\n"
    "type GR1[X: Any #any] is Wrap[GR2[X], GR1[X]]\n"
    "type GR2[X: Any #any] is Wrap[GR1[X], GR2[X]]\n"
    "type ER1 is Wrap[ER2, C ref]\n"
    "type ER2 is Wrap[ER1, C ref]\n"
    "type NB1 is Wrap[Id[NB2], NB1]\n"
    "type NB2 is Wrap[Id[NB1], NB2]\n"
    "type AW is RW\n"
    "type RW is Wrap[AW, RW]\n"
    "type RI is Wrap[Id[RI], RI]\n"
    "type WrapOne[X: Any #any*] is Box[X->C ref, (None | X)] ref\n"
    "type RecOut is View[WrapOne[RecOut], Box[(None | RecOut)] ref]\n"
    "type RecWrap is WrapOne[RecWrap]\n"
    "type RecG[X: Any #any*] is View[X, Box[(None | RecG[X])] ref]\n"
    "type UseG[Y: Any #any*] is Box[Y->C ref, (None | Y)] box\n"
    "type UseG2[Y: Any #any*] is View2[C ref, UseG[Y]]\n"
    "type Mid[T: Any #any*] is Box[T->C ref, (None | T)] val\n"
    "type AMid is Mid[AMid]\n"
    "type GMid[Y: Any #any] is Mid[GMid[Y]]\n"
    "type Helper[T: Any #any*] is Mid[T]\n"
    "type HRec is Helper[HRec]\n"
    "type PairId[A: Any #any*, B: Any #any*] is B\n"
    "type MixHelper is Mid[PairId[Helper[C box], HRec]]\n"
    "type S is (None | Box[box->S])\n"
    "type AUnf is Wrap[AUnf, S]\n"
    "type WrapAUnf is AUnf\n"
    "type BoxView[L: Any #any*, R: Any #any*] is Box[L->R]\n"
    "type RecPos is (None | Id[BoxView[Id[Foo box], RecPos]])\n"
    "type RecPos2 is (None | Id2[BoxView[Id[Foo box], RecPos2]])\n"
    "type RPos is (C ref | BoxView[Foo box, Box[RPos] ref])\n"
    "primitive P\n"
    "  fun f(\n"
    "    r1: R1, r2: R2,\n"
    "    gr1: GR1[U64], gr2: GR2[U64],\n"
    "    er1: ER1, er2: ER2,\n"
    "    nb1: NB1, nb2: NB2,\n"
    "    aw: AW, rw: RW,\n"
    "    ri: RI, id_ri: Id[RI],\n"
    "    rec_out: RecOut, wrap_out: WrapOne[RecOut],\n"
    "    rec_wrap: RecWrap, wrap_rec: WrapOne[RecWrap],\n"
    "    rec_g_nest: RecG[UseG2[RecG[C box]]],\n"
    "    use_g2_rec: UseG2[RecG[C box]],\n"
    "    a_mid: AMid, mid_a: Mid[AMid],\n"
    "    g_mid: GMid[U8], mid_g: Mid[GMid[U8]],\n"
    "    h_rec: HRec, mid_h: Mid[HRec],\n"
    "    mix_helper: MixHelper,\n"
    "    wrap_a: WrapAUnf,\n"
    "    rec_pos: RecPos, rec_pos2: RecPos2, r_pos: RPos)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  // Mutually recursive and wrapper-cycle pairs unfold identically regardless
  // of order within an unfold_scope.
  struct { const char* a; const char* b; } pairs[] = {
    {"r1", "r2"},
    {"gr1", "gr2"},
    {"er1", "er2"},
    {"nb1", "nb2"},
    {"rec_out", "wrap_out"},
    {"rec_wrap", "wrap_rec"},
    {"rec_g_nest", "use_g2_rec"},
    {"a_mid", "mid_a"},
    {"g_mid", "mid_g"},
    {"h_rec", "mid_h"},
  };

  for(const auto& p : pairs)
  {
    SCOPED_TRACE(p.a);
    ast_t* a = type_of(p.a);
    ast_t* b = type_of(p.b);

    unfold_scope_begin();
    ast_t* a_first = typealias_unfold(a);
    ast_t* b_after_a = typealias_unfold(b);
    unfold_scope_end();

    unfold_scope_begin();
    ast_t* b_first = typealias_unfold(b);
    ast_t* a_after_b = typealias_unfold(a);
    unfold_scope_end();

    ASSERT_NE((void*)NULL, a_first);
    ASSERT_NE((void*)NULL, b_after_a);
    ASSERT_NE((void*)NULL, b_first);
    ASSERT_NE((void*)NULL, a_after_b);
    ASSERT_TRUE(type_same_tree(a_first, a_after_b));
    ASSERT_TRUE(type_same_tree(b_first, b_after_a));

    ast_free_unattached(a_first);
    ast_free_unattached(b_after_a);
    ast_free_unattached(b_first);
    ast_free_unattached(a_after_b);
  }

  // NB1/NB2 keep Box's first typearg deferred as TK_ARROW through Wrap and Id.
  for(const char* name : {"nb1", "nb2"})
  {
    SCOPED_TRACE(name);
    ast_t* u_nb = typealias_unfold(type_of(name));
    ASSERT_NE((void*)NULL, u_nb);
    ASSERT_EQ(TK_NOMINAL, ast_id(u_nb));
    ast_t* arg0 = ast_child(ast_childidx(u_nb, 2));
    ASSERT_EQ(TK_ARROW, ast_id(arg0));
    ast_free_unattached(u_nb);
  }

  // Context-dependent unfolds across 3 nested frames (RecG -> UseG2 -> UseG)
  // must not poison memoization: unfolding RecG[UseG2[RecG[C box]]] first
  // leaves standalone UseG2[RecG[C box]] reducing RecG[C box]->C ref to C box.
  {
    unfold_scope_begin();
    ast_t* u_nest = typealias_unfold(type_of("rec_g_nest"));
    ast_t* u_solo = typealias_unfold(type_of("use_g2_rec"));
    unfold_scope_end();

    ASSERT_NE((void*)NULL, u_nest);
    ASSERT_NE((void*)NULL, u_solo);
    ASSERT_EQ(TK_NOMINAL, ast_id(u_nest));
    ASSERT_EQ(TK_BOX, type_cap(u_nest));

    ASSERT_EQ(TK_NOMINAL, ast_id(u_solo));
    ast_t* solo_arg0 = ast_child(ast_childidx(u_solo, 2));
    ASSERT_EQ(TK_NOMINAL, ast_id(solo_arg0));
    ASSERT_EQ(TK_BOX, type_cap(solo_arg0));

    ast_free_unattached(u_nest);
    ast_free_unattached(u_solo);
  }

  // PairId[Helper[C box], HRec] reaches Helper both outside and through a
  // recursive alias, hitting active Mid and keeping Box's first typearg
  // deferred as TK_ARROW.
  {
    ast_t* u_mix = typealias_unfold(type_of("mix_helper"));
    ASSERT_NE((void*)NULL, u_mix);
    ASSERT_EQ(TK_NOMINAL, ast_id(u_mix));
    ast_t* mix_arg0 = ast_child(ast_childidx(u_mix, 2));
    ASSERT_EQ(TK_ARROW, ast_id(mix_arg0));
    ast_free_unattached(u_mix);
  }

  // Wrapper aliases match their target recursive alias.
  struct { const char* a; const char* b; } eq_pairs[] = {
    {"aw", "rw"},
    {"id_ri", "ri"},
    {"wrap_rec", "rec_wrap"},
    {"mid_a", "a_mid"},
    {"mid_g", "g_mid"},
    {"mid_h", "h_rec"},
  };

  for(const auto& p : eq_pairs)
  {
    SCOPED_TRACE(p.a);
    ast_t* ua = typealias_unfold(type_of(p.a));
    ast_t* ub = typealias_unfold(type_of(p.b));
    ASSERT_NE((void*)NULL, ua);
    ASSERT_NE((void*)NULL, ub);
    ASSERT_TRUE(type_same_tree(ua, ub));
    ast_free_unattached(ua);
    ast_free_unattached(ub);
  }

  // Cross-mode unfold on wrapper alias agrees.
  {
    ast_t* wa = type_of("wrap_a");
    ast_t* u_flat = typealias_unfold(wa);
    ast_t* u_nested = typealias_unfold_nested(wa);
    ASSERT_NE((void*)NULL, u_flat);
    ASSERT_NE((void*)NULL, u_nested);
    ASSERT_TRUE(type_same_tree(u_flat, u_nested));
    ASSERT_EQ(TK_NOMINAL, ast_id(u_flat));
    ast_t* arg0 = ast_child(ast_childidx(u_flat, 2));
    ASSERT_EQ(TK_ARROW, ast_id(arg0));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(arg0)));
    ast_free_unattached(u_flat);
    ast_free_unattached(u_nested);
  }

  // Positive controls: non-recursive Id/Id2[Foo box] and outer
  // Foo box->Box[RPos] still normalize/reduce.
  for(const char* name : {"rec_pos", "rec_pos2"})
  {
    SCOPED_TRACE(name);
    ast_t* u_rp = typealias_unfold(type_of(name));
    ASSERT_NE((void*)NULL, u_rp);
    ast_t* box_m = ast_childidx(u_rp, 1);
    ast_t* u_box = (ast_id(box_m) == TK_TYPEALIASREF) ?
      typealias_unfold(box_m) : ast_dup(box_m);
    ASSERT_NE((void*)NULL, u_box);
    ASSERT_EQ(TK_NOMINAL, ast_id(u_box));
    ast_t* arg = ast_child(ast_childidx(u_box, 2));
    ASSERT_EQ(TK_ARROW, ast_id(arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(arg)));
    ast_free_unattached(u_box);
    ast_free_unattached(u_rp);
  }

  {
    ast_t* u_pos = typealias_unfold(type_of("r_pos"));
    ASSERT_NE((void*)NULL, u_pos);
    ast_t* pos_m = ast_childidx(u_pos, 1);
    ast_t* u_pm = (ast_id(pos_m) == TK_TYPEALIASREF) ?
      typealias_unfold(pos_m) : ast_dup(pos_m);
    ASSERT_NE((void*)NULL, u_pm);
    ASSERT_EQ(TK_NOMINAL, ast_id(u_pm));
    ast_t* pos_arg = ast_child(ast_childidx(u_pm, 2));
    ASSERT_EQ(TK_NOMINAL, ast_id(pos_arg));
    ASSERT_EQ(TK_BOX, type_cap(pos_arg));
    ast_free_unattached(u_pm);
    ast_free_unattached(u_pos);
  }
}


TEST_F(ViewpointOriginTest, ExpandBoundSidesPreservesVcaseAndArrowBounds)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "class Foo\n"
    "class Bar\n"
    "class Hold[X: Any #any]\n"
    "  let pair: (X, C ref)\n"
    "  new create(x: X) => pair = (consume x, C)\n"
    "type BoxAlias is Foo box\n"
    "type T0Alias[X: Any #read] is X\n"
    "primitive P\n"
    "  fun f[A: Any #any, T: Any #read, T0: Any #read](\n"
    "    t_v: T,\n"
    "    c_ref: C ref,\n"
    "    foo_box: Foo box,\n"
    "    bar_box: Bar box,\n"
    "    box_alias: BoxAlias,\n"
    "    t0_alias: T0Alias[T0],\n"
    "    h: Hold[A] iso)\n"
    "  =>\n"
    "    let both = (consume h).pair\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* t_v = type_of("t_v");
  ast_t* c_ref = type_of("c_ref");
  ast_t* foo_box = type_of("foo_box");
  ast_t* bar_box = type_of("bar_box");
  ast_t* box_alias = type_of("box_alias");
  ast_t* t0_alias = type_of("t0_alias");
  ast_t* both = type_of("both");
  ASSERT_EQ(TK_TUPLETYPE, ast_id(both));
  ast_t* ctx_arr = ast_childidx(both, 1);
  ASSERT_EQ(TK_ARROW, ast_id(ctx_arr));

  // BoxAlias->T and (Foo box | Bar box)->T both return TK_TYPEPARAMREF bounds
  // (not un-evaluated TK_ARROW nodes).
  ast_t* u_box = ast_from(foo_box, TK_UNIONTYPE);
  ast_append(u_box, ast_dup(foo_box));
  ast_append(u_box, ast_dup(bar_box));

  for(ast_t* left : {box_alias, u_box})
  {
    ast_t* arr = ast_from(left, TK_ARROW);
    ast_append(arr, ast_dup(left));
    ast_append(arr, ast_dup(t_v));
    ast_t* up = viewpoint_upper(arr, &opt);
    ast_t* lo = viewpoint_lower(arr, &opt);
    ASSERT_NE((void*)NULL, up);
    ASSERT_NE((void*)NULL, lo);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(up));
    ASSERT_EQ(TK_BOX, type_cap(up));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(lo));
    ASSERT_EQ(TK_VAL, type_cap(lo));
    ast_free_unattached(up);
    ast_free_unattached(lo);
    ast_free_unattached(arr);
  }

  ast_free_unattached(u_box);

  // Nested box->(T0Alias->(T->C ref)) resolves to C box.
  {
    ast_t* inner_t = ast_from(t_v, TK_ARROW);
    ast_append(inner_t, ast_dup(t_v));
    ast_append(inner_t, ast_dup(c_ref));
    ast_t* mid = ast_from(t0_alias, TK_ARROW);
    ast_append(mid, ast_dup(t0_alias));
    ast_append(mid, inner_t);
    ast_t* outer = ast_from(foo_box, TK_ARROW);
    ast_append(outer, ast_from(foo_box, TK_BOX));
    ast_append(outer, mid);
    ast_t* up = viewpoint_upper(outer, &opt);
    ASSERT_NE((void*)NULL, up);
    ASSERT_EQ(TK_NOMINAL, ast_id(up));
    ASSERT_EQ(TK_BOX, type_cap(up));
    ast_free_unattached(up);
    ast_free_unattached(outer);
  }

  // Alias left over varying inner arrow preserves per-case vcase bounds
  // (C tag vs C val) for both upper and lower bounds, rather than returning
  // an un-bounded TK_ARROW.
  {
    ast_t* outer = ast_from(box_alias, TK_ARROW);
    ast_append(outer, ast_dup(box_alias));
    ast_append(outer, ast_dup(ctx_arr));

    struct case_env_t
    {
      pass_opt_t* opt;
      bool saw_tag;
      bool saw_val;
      bool saw_lo_tag;
      bool saw_lo_val;
    } env = {&opt, false, false, false, false};

    auto check = [](ast_t* a, ast_t* b, const viewpoint_case_t* vcase,
      void* raw) -> bool {
      (void)b;
      auto* e = (case_env_t*)raw;
      ast_t* up = viewpoint_upper_in(a, vcase, e->opt);
      ast_t* lo = viewpoint_lower_in(a, vcase, e->opt);
      EXPECT_NE((void*)NULL, up);
      EXPECT_NE((void*)NULL, lo);
      if(up != NULL)
      {
        EXPECT_EQ(TK_NOMINAL, ast_id(up));
        if(type_cap(up) == TK_TAG)
          e->saw_tag = true;
        if(type_cap(up) == TK_VAL)
          e->saw_val = true;
        ast_free_unattached(up);
      }
      if(lo != NULL)
      {
        EXPECT_EQ(TK_NOMINAL, ast_id(lo));
        if(type_cap(lo) == TK_TAG)
          e->saw_lo_tag = true;
        if(type_cap(lo) == TK_VAL)
          e->saw_lo_val = true;
        ast_free_unattached(lo);
      }
      return true;
    };

    ASSERT_TRUE(viewpoint_every_case(outer, NULL, check, &env, &opt));
    ASSERT_TRUE(env.saw_tag);
    ASSERT_TRUE(env.saw_val);
    ASSERT_TRUE(env.saw_lo_tag);
    ASSERT_TRUE(env.saw_lo_val);
    ast_free_unattached(outer);
  }
}


TEST_F(ViewpointOriginTest, RecordedStepsResolveConsistencyAndNonTypeargs)
{
  const char* src =
    "class Foo\n"
    "class C\n"
    "class Box[X: Any #any*]\n"
    "type RecIso is (None | Foo iso | Box[box->RecIso])\n"
    "type View[L: Any #any*, R: Any #any*] is L->R\n"
    "type StepArr[L: Any #any*] is View[L, C ref]\n"
    "type StepUnion[L: Any #any*] is (View[L, C ref] | U8)\n"
    "type WrapArr[L: Any #any*, X: Any #any* = StepArr[L]^,\n"
    "  Y: Any #any* = X!] is Box[Y]\n"
    "type WrapUnion[L: Any #any*, X: Any #any* = StepUnion[L]^,\n"
    "  Y: Any #any* = X!] is Box[Y]\n"
    "type WrapRecStep[X: Any #any* = RecIso^, Y: Any #any* = X!] is Box[Y]\n"
    "primitive P\n"
    "  fun f(\n"
    "    foo_box: Foo box,\n"
    "    c_ref: C ref,\n"
    "    u8_v: U8,\n"
    "    rec_iso: RecIso,\n"
    "    h_arr: Box[box->(WrapArr[Foo box] | RecIso)],\n"
    "    h_union: Box[box->(WrapUnion[Foo box] | RecIso)],\n"
    "    h_rec: Box[box->(WrapRecStep | RecIso)])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* foo_box = type_of("foo_box");
  ast_t* c_ref = type_of("c_ref");
  ast_t* u8_v = type_of("u8_v");
  ast_t* rec_iso = type_of("rec_iso");

  auto get_step = [&](const char* name, size_t idx) -> ast_t* {
    ast_t* wrap = ast_child(ast_childidx(
      ast_child(ast_childidx(type_of(name), 2)), 1));
    return ast_childidx(ast_childidx(wrap, 1), idx);
  };

  ast_t* step_arr = get_step("h_arr", 2);
  ASSERT_EQ(TK_ARROW, ast_id(step_arr));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(step_arr));

  ast_t* step_union = get_step("h_union", 2);
  ASSERT_EQ(TK_ARROW, ast_id(step_union));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(step_union));

  ast_t* step_rec = get_step("h_rec", 1);
  ASSERT_EQ(TK_ARROW, ast_id(step_rec));
  ASSERT_NE((void*)NULL, viewpoint_recorded_type(step_rec));

  // Resolving recorded steps with in_typeargs == false reduces both a
  // top-level TK_ARROW and a TK_ARROW inside a TK_UNIONTYPE.
  {
    ast_t* r_arr = viewpoint_reduce_resolve_steps(step_arr, false, &opt);
    ASSERT_NE((void*)NULL, r_arr);
    ASSERT_EQ(TK_NOMINAL, ast_id(r_arr));
    ASSERT_EQ(TK_BOX, type_cap(r_arr));
    ast_free_unattached(r_arr);

    ast_t* r_union = viewpoint_reduce_resolve_steps(step_union, false, &opt);
    ASSERT_NE((void*)NULL, r_union);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(r_union));
    ast_t* m0 = ast_child(r_union);
    ASSERT_EQ(TK_NOMINAL, ast_id(m0));
    ASSERT_EQ(TK_BOX, type_cap(m0));
    ast_free_unattached(r_union);
  }

  // Outside typeargs (in_typeargs == false), viewpoint_reduce resolves a
  // nested recursive recorded-steps arrow inside a container on its right side.
  {
    ast_t* u_right = ast_from(u8_v, TK_UNIONTYPE);
    ast_append(u_right, ast_dup(step_rec));
    ast_append(u_right, ast_dup(u8_v));
    ast_t* outer_step = ast_from(u8_v, TK_ARROW);
    ast_append(outer_step, ast_from(u8_v, TK_REF));
    ast_append(outer_step, u_right);
    arrow_mods_append(outer_step, CAP_EPH_ALIAS, outer_step);
    ast_setflag(outer_step, AST_FLAG_RECORDED_STEPS);

    ast_t* res = viewpoint_reduce(outer_step, ast_child(outer_step), false,
      &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(res));
    ast_t* box_m = NULL;
    for(ast_t* m = ast_child(res); m != NULL; m = ast_sibling(m))
    {
      ASSERT_NE(TK_ARROW, ast_id(m));
      ASSERT_NE(TK_UNIONTYPE, ast_id(m));
      if((ast_id(m) == TK_NOMINAL) &&
        (strcmp(ast_name(ast_childidx(m, 1)), "Box") == 0))
        box_m = m;
    }
    ASSERT_NE((void*)NULL, box_m);
    ast_t* box_arg = ast_child(ast_childidx(box_m, 2));
    ASSERT_EQ(TK_ARROW, ast_id(box_arg));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(box_arg)));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(box_arg, 1)));
    ast_free_unattached(res);
    ast_free_unattached(outer_step);
  }

  // viewpoint_reduce(R) and viewpoint_reduce(ref->R) agree on non-recursive
  // recorded-steps arrows, and also on recursive recorded-steps arrows
  // containing a sibling arrow (leaving Foo box->C ref normalized as
  // box->C ref rather than diverging).
  {
    ast_t* ref_wrap = ast_from(step_union, TK_ARROW);
    ast_append(ref_wrap, ast_from(step_union, TK_REF));
    ast_append(ref_wrap, ast_dup(step_union));

    ast_t* r_direct = viewpoint_reduce(step_union, ast_child(step_union), true,
      &opt);
    ast_t* r_via_ref = viewpoint_reduce(ref_wrap, ast_child(ref_wrap), true,
      &opt);
    ASSERT_NE((void*)NULL, r_direct);
    ASSERT_NE((void*)NULL, r_via_ref);
    ASSERT_TRUE(type_same_tree(r_direct, r_via_ref));
    ast_free_unattached(r_direct);
    ast_free_unattached(r_via_ref);
    ast_free_unattached(ref_wrap);
  }

  {
    ast_t* inner_arr = ast_from(foo_box, TK_ARROW);
    ast_append(inner_arr, ast_dup(foo_box));
    ast_append(inner_arr, ast_dup(c_ref));
    ast_t* u_mix = ast_from(foo_box, TK_UNIONTYPE);
    ast_append(u_mix, inner_arr);
    ast_append(u_mix, ast_dup(rec_iso));
    ast_t* rec_mix = ast_from(foo_box, TK_ARROW);
    ast_append(rec_mix, ast_from(foo_box, TK_REF));
    ast_append(rec_mix, u_mix);
    arrow_mods_append(rec_mix, CAP_EPH_ALIAS, rec_mix);
    ast_setflag(rec_mix, AST_FLAG_RECORDED_STEPS);

    ast_t* ref_mix = ast_from(rec_mix, TK_ARROW);
    ast_append(ref_mix, ast_from(rec_mix, TK_REF));
    ast_append(ref_mix, ast_dup(rec_mix));

    ast_t* r_direct = viewpoint_reduce(rec_mix, ast_child(rec_mix), true,
      &opt);
    ast_t* r_via_ref = viewpoint_reduce(ref_mix, ast_child(ref_mix), true,
      &opt);
    ASSERT_NE((void*)NULL, r_direct);
    ASSERT_NE((void*)NULL, r_via_ref);
    ASSERT_TRUE(type_same_tree(r_direct, r_via_ref));
    ASSERT_EQ(TK_ARROW, ast_id(r_direct));
    ASSERT_NE((void*)NULL, viewpoint_recorded_type(r_direct));
    ast_t* m0 = ast_child(ast_childidx(r_direct, 1));
    ASSERT_EQ(TK_ARROW, ast_id(m0));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(m0)));
    ast_free_unattached(r_direct);
    ast_free_unattached(r_via_ref);
    ast_free_unattached(ref_mix);
    ast_free_unattached(rec_mix);
  }

  // When viewpoint_only_steps returns NULL in in_typeargs on a recursive
  // recorded-steps arrow, viewpoint_reduce_resolve_steps returns the
  // normalized deferred copy instead of NULL.
  {
    ast_t* inner = ast_from(foo_box, TK_ARROW);
    ast_append(inner, ast_dup(foo_box));
    ast_append(inner, ast_dup(rec_iso));
    ast_t* rec_step = ast_from(foo_box, TK_ARROW);
    ast_append(rec_step, ast_from(foo_box, TK_REF));
    ast_append(rec_step, inner);
    ast_setflag(rec_step, AST_FLAG_RECORDED_STEPS);

    ASSERT_EQ((void*)NULL,
      viewpoint_reduce_resolve_steps(rec_step, false, &opt));

    ast_t* res = viewpoint_reduce_resolve_steps(rec_step, true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_NE((void*)NULL, viewpoint_recorded_type(res));
    ast_t* res_inner = ast_childidx(res, 1);
    ASSERT_EQ(TK_ARROW, ast_id(res_inner));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(res_inner)));
    ast_free_unattached(res);
    ast_free_unattached(rec_step);
  }
}


TEST_F(ViewpointOriginTest, DeferredRecursiveAliasLeftNominalRightCompilesIR)
{
  // Deferred arrows whose left side is a recursive alias and whose right side
  // is a nominal type (mutually recursive, generic with distinct typeargs, or
  // self-recursive) must open cleanly during reach and codegen.
  const char* src =
    "class C\n"
    "class Box[X: Any #any*, Base: Any #any* = None]\n"
    "  new create() => None\n"
    "type Wrap[L: Any #any*, R: Any #any*] is Box[L->R, (None | L)] ref\n"
    "type ER1 is Wrap[ER2, C ref]\n"
    "type ER2 is Wrap[ER1, C ref]\n"
    "type GRec[Y: Any #any] is Wrap[GRec[U8], C ref]\n"
    "type SRec is Wrap[SRec, C ref]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let e: ER1 = Box[C ref, (None | ER2)]\n"
    "    let g: GRec[U32] = Box[C ref, (None | GRec[U8])]\n"
    "    let s: SRec = Box[C ref, (None | SRec)]\n"
    "    None\n";

  DO(test_compile(src, "ir"));
}


TEST_F(ViewpointOriginTest, OpenLeftArrowAliasToTypeParamPreservesTypeParam)
{
  // An alias standing for a cap-set type parameter on the left of a nominal
  // arrow (`Alias[T]->C box` or `Alias[T]->C ref`) must open exactly to
  // `T->C box` / `T->C ref` instead of collapsing via a lossy upper bound.
  const char* src =
    "class C\n"
    "class Boxed\n"
    "class Holder[X: Any #any*]\n"
    "type Alias[X: Any #read] is X\n"
    "type Rec is (None | Holder[box->Rec])\n"
    "primitive P\n"
    "  fun f[T: Boxed #read, U: Any #any](\n"
    "    a_hold: Holder[box->(Alias[T] | Rec)],\n"
    "    c_box: C box,\n"
    "    c_ref: C ref,\n"
    "    u_tp: U,\n"
    "    rec_v: Rec)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* alias_t = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("a_hold"), 2)), 1));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(alias_t));
  ast_t* c_box = type_of("c_box");
  ast_t* c_ref = type_of("c_ref");
  ast_t* u_tp = type_of("u_tp");
  ast_t* rec_v = type_of("rec_v");

  // Alias[T]->C box opens exactly to T->C box (not lossy C box), and
  // (Alias[T]->C box)->U / (Alias[T]->C box)->Rec preserve T instead of
  // collapsing to box->U / box->Rec.
  {
    ast_t* left_box = make_arrow(alias_t, ast_dup(alias_t), ast_dup(c_box));
    ASSERT_TRUE(viewpoint_can_open(left_box));
    ast_t* opened = viewpoint_open(left_box, &opt);
    ASSERT_NE((void*)NULL, opened);
    ASSERT_EQ(TK_ARROW, ast_id(opened));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(opened)));
    ast_free_unattached(opened);

    ast_t* vt = viewpoint_type(left_box, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(ast_child(vt))));
    ast_free_unattached(vt);

    ast_t* defer = make_arrow(left_box, ast_dup(left_box), ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(defer, ast_child(defer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);
    ast_free_unattached(defer);
    ast_free_unattached(left_box);
  }

  // Alias[T]->C ref opens to T->C ref, which then unwraps onto T when
  // adapting U (producing T->U rather than box->U).
  {
    ast_t* left_ref = make_arrow(alias_t, ast_dup(alias_t), ast_dup(c_ref));
    ASSERT_TRUE(viewpoint_can_open(left_ref));
    ast_t* vt = viewpoint_type(left_ref, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(vt)));
    ast_free_unattached(vt);
    ast_free_unattached(left_ref);
  }
}


TEST_F(ViewpointOriginTest, ViewpointCanOpenAndOpenMembersGuards)
{
  {
    const char* src =
      "class C\n"
      "interface I1\n"
      "interface I2\n"
      "class Holder[X: Any #any*]\n"
      "type Alias[X: Any #read] is X\n"
      "type Rec is (None | Holder[box->Rec])\n"
      "primitive P\n"
      "  fun f[T: C #read, U: Any #any](\n"
      "    i1_b: I1 box,\n"
      "    i2_v: I2 val,\n"
      "    c_box: C box,\n"
      "    c_ref: C ref,\n"
      "    u8_v: U8,\n"
      "    u_tp: U,\n"
      "    a_hold: Holder[box->(Alias[T] | Rec)])\n"
      "  =>\n"
      "    None\n";

    TEST_COMPILE(src);

    ast_t* i1_b = type_of("i1_b");
    ast_t* i2_v = type_of("i2_v");
    ast_t* c_box = type_of("c_box");
    ast_t* c_ref = type_of("c_ref");
    ast_t* u8_v = type_of("u8_v");
    ast_t* u_tp = type_of("u_tp");
    ast_t* alias_t = ast_child(ast_childidx(
      ast_child(ast_childidx(type_of("a_hold"), 2)), 1));

    // (I1 box & I2 val)->U can open and distributes to (box->U & val->U).
    ast_t* isect = ast_from(i1_b, TK_ISECTTYPE);
    ast_append(isect, ast_dup(i1_b));
    ast_append(isect, ast_dup(i2_v));
    ast_t* isect_arr = ast_from(i1_b, TK_ARROW);
    ast_append(isect_arr, isect);
    ast_append(isect_arr, ast_dup(u_tp));
    ASSERT_TRUE(viewpoint_can_open(isect_arr));
    ast_t* isect_open = viewpoint_open(isect_arr, &opt);
    ASSERT_NE((void*)NULL, isect_open);
    ASSERT_EQ(TK_ISECTTYPE, ast_id(isect_open));
    ast_free_unattached(isect_open);
    ast_free_unattached(isect_arr);

    // (Alias[T]->C box)->U has an openable nested arrow on its left spine.
    ast_t* inner = ast_from(alias_t, TK_ARROW);
    ast_append(inner, ast_dup(alias_t));
    ast_append(inner, ast_dup(c_box));
    ast_t* nested_arr = ast_from(alias_t, TK_ARROW);
    ast_append(nested_arr, inner);
    ast_append(nested_arr, ast_dup(u_tp));
    ASSERT_TRUE(viewpoint_can_open(nested_arr));
    ast_t* nested_open = viewpoint_open(nested_arr, &opt);
    ASSERT_NE((void*)NULL, nested_open);
    ASSERT_EQ(TK_ARROW, ast_id(nested_open));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(nested_open)));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(ast_child(nested_open))));
    ast_free_unattached(nested_open);
    ast_free_unattached(nested_arr);

    // (C box, C box)->(C ref | U8) cannot open because tuple left stays intact.
    ast_t* tup = ast_from(c_box, TK_TUPLETYPE);
    ast_append(tup, ast_dup(c_box));
    ast_append(tup, ast_dup(c_box));
    ast_t* rhs_u = ast_from(c_ref, TK_UNIONTYPE);
    ast_append(rhs_u, ast_dup(c_ref));
    ast_append(rhs_u, ast_dup(u8_v));
    ast_t* tup_arr = ast_from(c_box, TK_ARROW);
    ast_append(tup_arr, tup);
    ast_append(tup_arr, rhs_u);
    ASSERT_FALSE(viewpoint_can_open(tup_arr));
    ASSERT_EQ((void*)NULL, viewpoint_open(tup_arr, &opt));
    ast_free_unattached(tup_arr);

    // viewpoint_open_members hoists opened union arrows into the parent union.
    ast_t* u_left = ast_from(c_box, TK_UNIONTYPE);
    ast_append(u_left, ast_dup(i1_b));
    ast_append(u_left, ast_dup(i2_v));
    ast_t* u_arr = make_arrow(c_box, u_left, ast_dup(u_tp));
    ast_t* parent_u = ast_from(c_box, TK_UNIONTYPE);
    ast_append(parent_u, u_arr);
    ast_append(parent_u, ast_dup(u8_v));
    ast_t* opened_u = viewpoint_open_members(parent_u, &opt);
    ASSERT_NE((void*)NULL, opened_u);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(opened_u));
    ASSERT_EQ((size_t)3, ast_childcount(opened_u));
    for(ast_t* m = ast_child(opened_u); m != NULL; m = ast_sibling(m))
      ASSERT_NE(TK_UNIONTYPE, ast_id(m));
    ast_free_unattached(opened_u);
    ast_free_unattached(parent_u);
  }

  // At the `name` pass before aliases can open, `(Rec->C box)->C box` cannot
  // make progress: `viewpoint_open` returns NULL, and `viewpoint_open_members`
  // on a union containing it stops at the arrow and returns NULL rather than
  // mutating the arrow or returning an unchanged copy.
  {
    TearDown();
    SetUp();
    const char* src =
      "class C\n"
      "class Holder[X: Any #any*]\n"
      "type Rec is (None | Holder[box->Rec])\n"
      "primitive P\n"
      "  fun f(rec_v: Rec, c_box: C box, u8_v: U8) =>\n"
      "    None\n";

    DO(test_compile(src, "name"));

    ast_t* rec_v = type_of("rec_v");
    ast_t* c_box = type_of("c_box");
    ast_t* u8_v = type_of("u8_v");

    ast_t* inner = ast_from(rec_v, TK_ARROW);
    ast_append(inner, ast_dup(rec_v));
    ast_append(inner, ast_dup(c_box));
    ast_t* stalled_arr = ast_from(rec_v, TK_ARROW);
    ast_append(stalled_arr, inner);
    ast_append(stalled_arr, ast_dup(c_box));
    ASSERT_TRUE(viewpoint_can_open(stalled_arr));
    ASSERT_EQ((void*)NULL, viewpoint_open(stalled_arr, &opt));

    ast_t* outer_u = ast_from(u8_v, TK_UNIONTYPE);
    ast_append(outer_u, stalled_arr);
    ast_append(outer_u, ast_dup(u8_v));
    ASSERT_EQ((void*)NULL, viewpoint_open_members(outer_u, &opt));
    ast_free_unattached(outer_u);
  }
}


TEST_F(ViewpointOriginTest,
  OpenLeftArrowAndViewsThroughRefPreserveIftypeTypeParam)
{
  // Inside `iftype T <: (Boxed box | Boxed ref)` (or `Boxed ref`), viewpoint
  // adaptation and deferred reduction must not collapse or strip an arrow
  // rooted at `T` (declared `#read`) using the branch narrowing.
  const char* src =
    "class Boxed\n"
    "class Mid[A]\n"
    "class Inner[A]\n"
    "class Other[A]\n"
    "class Holder[X: Any #any*]\n"
    "type InnerBox[A] is Inner[A] box\n"
    "type InnerRef[A] is Inner[A] ref\n"
    "type Rec is (None | Holder[box->Rec])\n"
    "primitive P\n"
    "  fun f[T: Boxed #read, TVal: Boxed val, A: Any #any, U: Any #any](\n"
    "    t_in: T,\n"
    "    t_val: TVal,\n"
    "    mid_ref: Mid[A] ref,\n"
    "    inner_ref: Inner[A] ref,\n"
    "    mid_box: Mid[A] box,\n"
    "    inner_box: Inner[A] box,\n"
    "    other_box: Other[A] box,\n"
    "    inner_box_h: Holder[box->(InnerBox[A] | Rec)],\n"
    "    inner_ref_h: Holder[box->(InnerRef[A] | Rec)],\n"
    "    u_tp: U,\n"
    "    rec_v: Rec)\n"
    "  =>\n"
    "    iftype T <: (Boxed box | Boxed ref) then\n"
    "      let t_narrow: T = t_in\n"
    "      None\n"
    "    end\n"
    "    iftype T <: Boxed val then\n"
    "      let t_narrow_val: T = t_in\n"
    "      None\n"
    "    end\n"
    "    iftype T <: Boxed ref then\n"
    "      let t_narrow_ref: T = t_in\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);

  ast_t* t_in_p = type_of("t_in");
  ast_t* t_narrow = type_of("t_narrow");
  ast_t* t_narrow_val = type_of("t_narrow_val");
  ast_t* t_narrow_ref = type_of("t_narrow_ref");
  ast_t* t_val = type_of("t_val");
  ast_t* mid_ref = type_of("mid_ref");
  ast_t* inner_ref = type_of("inner_ref");
  ast_t* mid_box = type_of("mid_box");
  ast_t* inner_box = type_of("inner_box");
  ast_t* other_box = type_of("other_box");
  ast_t* inner_box_alias = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("inner_box_h"), 2)), 1));
  ast_t* inner_ref_alias = ast_child(ast_childidx(
    ast_child(ast_childidx(type_of("inner_ref_h"), 2)), 1));
  ast_t* u_tp = type_of("u_tp");
  ast_t* rec_v = type_of("rec_v");

  ASSERT_EQ(TK_CAP_READ, type_cap(t_in_p));
  ASSERT_EQ(TK_CAP_READ, type_cap(t_narrow));
  ASSERT_EQ(TK_VAL, type_cap(t_narrow_val));
  ASSERT_EQ(TK_REF, type_cap(t_narrow_ref));
  ASSERT_EQ(TK_VAL, type_cap(t_val));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(inner_box_alias));
  ASSERT_EQ(TK_TYPEALIASREF, ast_id(inner_ref_alias));

  // Verify t_narrow (T <: Boxed box | Boxed ref) narrows T->Mid[A] box to
  // single capability {box} while keeping T's written cap as #read, and
  // t_narrow_ref narrows T to {ref}.
  {
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    ast_t* check_mid = make_arrow(t_narrow, ast_dup(t_narrow),
      ast_dup(mid_box));
    ASSERT_TRUE(viewpoint_possible_caps(check_mid, caps, ephs, &count, &opt));
    ASSERT_EQ(1, count);
    ASSERT_EQ(TK_BOX, caps[0]);
    ast_free_unattached(check_mid);

    count = 0;
    ASSERT_TRUE(viewpoint_possible_caps(t_narrow_ref, caps, ephs, &count,
      &opt));
    ASSERT_EQ(1, count);
    ASSERT_EQ(TK_REF, caps[0]);
  }

  // ((T->Mid[A] ref)->Inner[A] ref)->U and ->Rec unwrap through `ref` to T,
  // preserving `T` rather than reducing it to a bare capability. Declared
  // single-cap `TVal: Boxed val` also keeps `TVal` rather than reducing to
  // `val`.
  {
    ast_t* t_mid = make_arrow(t_narrow, ast_dup(t_narrow), ast_dup(mid_ref));
    ast_t* t_in = make_arrow(t_narrow, t_mid, ast_dup(inner_ref));

    ast_t* vt = viewpoint_type(t_in, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* defer = make_arrow(t_narrow, ast_dup(t_in), ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(defer, ast_child(defer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);
    ast_free_unattached(defer);
    ast_free_unattached(t_in);
  }

  {
    ast_t* tv_mid = make_arrow(t_val, ast_dup(t_val), ast_dup(mid_ref));
    ast_t* tv_in = make_arrow(t_val, tv_mid, ast_dup(inner_ref));

    ast_t* vt = viewpoint_type(tv_in, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* defer = make_arrow(t_val, ast_dup(tv_in), ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(defer, ast_child(defer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);
    ast_free_unattached(defer);
    ast_free_unattached(tv_in);
  }

  // ((T->Mid[A] box)->Inner[A] box)->U, ->Rec, and `box->(...)` keep the
  // nested arrow because T's declared constraint (#read) allows both box and
  // val.
  {
    ast_t* t_mid = make_arrow(t_narrow, ast_dup(t_narrow), ast_dup(mid_box));
    ast_t* t_in = make_arrow(t_narrow, t_mid, ast_dup(inner_box));

    ast_t* vt = viewpoint_type(t_in, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* defer = make_arrow(t_narrow, ast_dup(t_in), ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(defer, ast_child(defer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);

    ast_t* wrapped = make_arrow(t_narrow, ast_from(t_narrow, TK_BOX), defer);
    ast_t* wred = viewpoint_reduce(wrapped, ast_child(wrapped), true, &opt);
    ASSERT_NE((void*)NULL, wred);
    ASSERT_EQ(TK_ARROW, ast_id(wred));
    ast_t* w_inner = ast_childidx(wred, 1);
    ASSERT_EQ(TK_ARROW, ast_id(w_inner));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(w_inner)));
    ast_free_unattached(wred);
    ast_free_unattached(wrapped);
    ast_free_unattached(t_in);
  }

  // Transparent alias RHS (`(T->Mid[A] box)->InnerBox[A]`) and union RHS
  // (`(T->Mid[A] box)->(Inner[A] box | Other[A] box)`) must likewise preserve
  // `T` instead of collapsing to `box`.
  {
    ast_t* t_mid = make_arrow(t_narrow, ast_dup(t_narrow), ast_dup(mid_box));
    ast_t* alias_in = make_arrow(t_narrow, t_mid, ast_dup(inner_box_alias));

    ast_t* vt = viewpoint_type(alias_in, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* defer = make_arrow(t_narrow, ast_dup(alias_in), ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(defer, ast_child(defer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);
    ast_free_unattached(defer);
    ast_free_unattached(alias_in);
  }

  {
    ast_t* t_mid = make_arrow(t_narrow, ast_dup(t_narrow), ast_dup(mid_box));
    ast_t* u_rhs = ast_from(inner_box, TK_UNIONTYPE);
    ast_append(u_rhs, ast_dup(inner_box));
    ast_append(u_rhs, ast_dup(other_box));
    ast_t* u_in = make_arrow(t_narrow, t_mid, u_rhs);

    ast_t* vt = viewpoint_type(u_in, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(vt));
    ASSERT_EQ((size_t)2, ast_childcount(vt));
    for(ast_t* m = ast_child(vt); m != NULL; m = ast_sibling(m))
    {
      ASSERT_EQ(TK_ARROW, ast_id(m));
      ASSERT_EQ(TK_ARROW, ast_id(ast_child(m)));
    }
    ast_free_unattached(vt);
    ast_free_unattached(u_in);
  }

  // Inside `iftype T <: Boxed ref`, `((T->Mid[A] ref)!->InnerRef[A])->U` and
  // `->Rec` must not strip to `U` or `Rec` because `T`'s declared constraint
  // is `#read`.
  {
    ast_t* t_mid = make_arrow(t_narrow_ref, ast_dup(t_narrow_ref),
      ast_dup(mid_ref));
    arrow_mods_append(t_mid, CAP_EPH_ALIAS, t_mid);
    ast_t* ref_in = make_arrow(t_narrow_ref, t_mid, ast_dup(inner_ref_alias));

    ast_t* vt = viewpoint_type(ref_in, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* defer = make_arrow(t_narrow_ref, ast_dup(ref_in), ast_dup(rec_v));
    ast_t* red = viewpoint_reduce(defer, ast_child(defer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red)));
    ast_free_unattached(red);
    ast_free_unattached(defer);
    ast_free_unattached(ref_in);
  }

  // Inside `iftype T <: Boxed ref`, `(box->T)->U`, `(box->T)->Rec`, and
  // `(Mid[A] ref->T)->Rec` must not unwrap through narrowed `T` to `box` or
  // strip to `Rec`.
  {
    ast_t* box_t = make_arrow(t_narrow_ref, ast_from(t_narrow_ref, TK_BOX),
      ast_dup(t_narrow_ref));
    ast_t* vt = viewpoint_type(box_t, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ast_free_unattached(vt);

    ast_t* defer_bt = make_arrow(t_narrow_ref, ast_dup(box_t), ast_dup(rec_v));
    ast_t* red_bt = viewpoint_reduce(defer_bt, ast_child(defer_bt), true,
      &opt);
    ASSERT_NE((void*)NULL, red_bt);
    ASSERT_EQ(TK_ARROW, ast_id(red_bt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red_bt)));
    ast_free_unattached(red_bt);
    ast_free_unattached(defer_bt);
    ast_free_unattached(box_t);

    ast_t* mid_t = make_arrow(t_narrow_ref, ast_dup(mid_ref),
      ast_dup(t_narrow_ref));
    ast_t* defer_mt = make_arrow(t_narrow_ref, mid_t, ast_dup(rec_v));
    ast_t* red_mt = viewpoint_reduce(defer_mt, ast_child(defer_mt), true,
      &opt);
    ASSERT_NE((void*)NULL, red_mt);
    ASSERT_EQ(TK_ARROW, ast_id(red_mt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(red_mt)));
    ast_free_unattached(red_mt);
    ast_free_unattached(defer_mt);
  }

  // Inside `iftype T <: Boxed ref`, `t_narrow_ref->U` must not strip because
  // `T`'s declared constraint is `#read`. Inside `iftype T <: Boxed val`,
  // `t_narrow_val->Inner[A] box` and its transparent alias
  // `t_narrow_val->InnerBox[A]` both reduce to `val` on the left of `->Rec`.
  {
    ast_t* vt_ref_u = viewpoint_type(t_narrow_ref, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt_ref_u);
    ASSERT_EQ(TK_ARROW, ast_id(vt_ref_u));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(vt_ref_u)));
    ast_free_unattached(vt_ref_u);

    ast_t* tv_nom = make_arrow(t_narrow_val, ast_dup(t_narrow_val),
      ast_dup(inner_box));
    ast_t* tv_al = make_arrow(t_narrow_val, ast_dup(t_narrow_val),
      ast_dup(inner_box_alias));
    ast_t* def_nom = make_arrow(t_narrow_val, tv_nom, ast_dup(rec_v));
    ast_t* def_al = make_arrow(t_narrow_val, tv_al, ast_dup(rec_v));
    ast_t* red_nom = viewpoint_reduce(def_nom, ast_child(def_nom), true, &opt);
    ast_t* red_al = viewpoint_reduce(def_al, ast_child(def_al), true, &opt);
    ASSERT_NE((void*)NULL, red_nom);
    ASSERT_NE((void*)NULL, red_al);
    ASSERT_TRUE(type_same_tree(red_nom, red_al));
    ASSERT_EQ(TK_ARROW, ast_id(red_nom));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(red_nom)));
    ast_free_unattached(red_nom);
    ast_free_unattached(red_al);
    ast_free_unattached(def_nom);
    ast_free_unattached(def_al);
  }

  // End-to-end compile: returning Box[(box->T)->Rec] from `iftype T <: Inner
  // ref` preserves `T` in the invariant type argument, so merging with the
  // outer branch yields a single Box[...] nominal instead of a union.
  {
    TearDown();
    SetUp();
    const char* e2e =
      "class Cell\n"
      "class Box[X]\n"
      "  new create() => None\n"
      "type Rec is (Cell ref | Box[box->Rec])\n"
      "class Outer[U: Any #read]\n"
      "  let u: U\n"
      "  new create(u': U) => u = consume u'\n"
      "class Inner\n"
      "  fun box make(): Box[this->Rec] => Box[this->Rec]\n"
      "primitive P\n"
      "  fun f[T: Inner #read](o: Outer[T] box) =>\n"
      "    let merged =\n"
      "      iftype T <: Inner ref then\n"
      "        o.u.make()\n"
      "      else\n"
      "        o.u.make()\n"
      "      end\n"
      "    None\n";

    TEST_COMPILE(e2e);
    ast_t* merged = type_of("merged");
    ASSERT_EQ(TK_NOMINAL, ast_id(merged));
    ast_t* marg = ast_child(ast_childidx(merged, 2));
    ASSERT_EQ(TK_ARROW, ast_id(marg));
    ASSERT_EQ(TK_DISPATCHTHIS, ast_id(ast_child(marg)));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(ast_child(marg))));
  }
}


TEST_F(ViewpointOriginTest, ViewsThroughRefAndWalkDeferredClosedAliasGuards)
{
  // A non-ephemeral `Foo box->C ref` carrying a `TK_VIEWCTX` with a
  // non-sendable sibling still unwraps through `C ref` to `box->U`.
  {
    const char* src =
      "class C\n"
      "  new create() => None\n"
      "class Foo\n"
      "class Hold[A: Any #any]\n"
      "  let pair: (A, C ref)\n"
      "  new create(a: A) => pair = (consume a, C)\n"
      "primitive P\n"
      "  fun f[A: Any #any, U: Any #any](\n"
      "    foo_box: Foo box, c_ref: C ref, u_tp: U, h: Hold[A] iso)\n"
      "  =>\n"
      "    let both = (consume h).pair\n"
      "    None\n";

    TEST_COMPILE(src);

    ast_t* foo_box = type_of("foo_box");
    ast_t* c_ref = type_of("c_ref");
    ast_t* u_tp = type_of("u_tp");
    ast_t* both = type_of("both");
    ASSERT_EQ(TK_TUPLETYPE, ast_id(both));
    ast_t* ctx_src = ast_childidx(both, 1);
    ast_t* ctx = ast_arrow_view_ctx(ctx_src);
    ASSERT_NE((void*)NULL, ctx);

    ast_t* arr = ast_from(foo_box, TK_ARROW);
    ast_append(arr, ast_dup(foo_box));
    ast_append(arr, ast_dup(c_ref));
    ast_arrow_set_view_ctx(arr, ast_dup(ctx));

    ast_t* vt = viewpoint_type(arr, u_tp, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(vt)));
    ast_free_unattached(vt);
    ast_free_unattached(arr);
  }

  {
    TearDown();
    SetUp();
    const char* src =
      "class C\n"
      "class Foo\n"
      "class Holder[X: Any #any*]\n"
      "type Rec is (None | Holder[box->Rec])\n"
      "primitive P\n"
      "  fun f(rec_v: Rec, foo_ref: Foo ref, foo_box: Foo box,\n"
      "    c_ref: C ref, c_box: C box)\n"
      "  =>\n"
      "    None\n";

    DO(test_compile(src, "name"));

    ast_t* rec_v = type_of("rec_v");
    ast_t* foo_ref = type_of("foo_ref");
    ast_t* foo_box = type_of("foo_box");
    ast_t* c_ref = type_of("c_ref");
    ast_t* c_box = type_of("c_box");

    // At the `name` pass before aliases can open, a `TK_VIEWCTX`-bearing
    // `Rec->C ref` stays opaque on the left.
    ast_t* ctx = ast_from(c_ref, TK_VIEWCTX);
    ast_append(ctx, ast_from(c_ref, TK_NONE));
    ast_t* seg = ast_from(c_ref, TK_VIEWSEG);
    ast_append(seg, ast_from(c_ref, TK_NONE));
    ast_t* sibs = ast_from(c_ref, TK_TUPLETYPE);
    ast_append(sibs, ast_dup(c_ref));
    ast_append(seg, sibs);
    ast_append(ctx, seg);

    ast_t* rec_ctx_arr = ast_from(rec_v, TK_ARROW);
    ast_append(rec_ctx_arr, ast_dup(rec_v));
    ast_append(rec_ctx_arr, ast_dup(c_ref));
    ast_arrow_set_view_ctx(rec_ctx_arr, ctx);

    ast_t* vt = viewpoint_type(rec_ctx_arr, c_box, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(TK_ARROW, ast_id(ast_child(vt)));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(ast_child(vt))));
    ast_free_unattached(vt);
    ast_free_unattached(rec_ctx_arr);

    // Left-side fallback: outer `Foo box->((Foo box->C box)->Rec)` normalizes
    // the inner `Foo box->C box` to `box->C box` while leaving `(...)->Rec`
    // unreduced.
    ast_t* inner = ast_from(foo_box, TK_ARROW);
    ast_append(inner, ast_dup(foo_box));
    ast_append(inner, ast_dup(c_box));
    ast_t* mid = ast_from(rec_v, TK_ARROW);
    ast_append(mid, inner);
    ast_append(mid, ast_dup(rec_v));
    ast_t* outer = ast_from(foo_box, TK_ARROW);
    ast_append(outer, ast_dup(foo_box));
    ast_append(outer, mid);

    ast_t* red = viewpoint_reduce(outer, ast_child(outer), true, &opt);
    ASSERT_NE((void*)NULL, red);
    ASSERT_EQ(TK_ARROW, ast_id(red));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(red)));
    ast_t* red_mid = ast_childidx(red, 1);
    ASSERT_EQ(TK_ARROW, ast_id(red_mid));
    ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_childidx(red_mid, 1)));
    ast_t* red_inner = ast_child(red_mid);
    ASSERT_EQ(TK_ARROW, ast_id(red_inner));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(red_inner)));
    ast_free_unattached(red);
    ast_free_unattached(outer);

    // Right-side fallback: `Foo box->((Rec->(Foo box->C box)) | Rec)`
    // normalizes `Foo box->C box` while leaving `Rec->(...)` unreduced.
    {
      ast_t* r_in = ast_from(foo_box, TK_ARROW);
      ast_append(r_in, ast_dup(foo_box));
      ast_append(r_in, ast_dup(c_box));
      ast_t* rec_arr = ast_from(rec_v, TK_ARROW);
      ast_append(rec_arr, ast_dup(rec_v));
      ast_append(rec_arr, r_in);
      ast_t* u_r = ast_from(rec_v, TK_UNIONTYPE);
      ast_append(u_r, rec_arr);
      ast_append(u_r, ast_dup(rec_v));
      ast_t* out_r = ast_from(foo_box, TK_ARROW);
      ast_append(out_r, ast_dup(foo_box));
      ast_append(out_r, u_r);

      ast_t* red_r = viewpoint_reduce(out_r, ast_child(out_r), true, &opt);
      ASSERT_NE((void*)NULL, red_r);
      ASSERT_EQ(TK_ARROW, ast_id(red_r));
      ASSERT_EQ(TK_BOX, ast_id(ast_child(red_r)));
      ast_t* m0 = ast_child(ast_childidx(red_r, 1));
      ASSERT_EQ(TK_ARROW, ast_id(m0));
      ASSERT_EQ(TK_TYPEALIASREF, ast_id(ast_child(m0)));
      ast_t* m0_r = ast_childidx(m0, 1);
      ASSERT_EQ(TK_ARROW, ast_id(m0_r));
      ASSERT_EQ(TK_BOX, ast_id(ast_child(m0_r)));
      ast_free_unattached(red_r);
      ast_free_unattached(out_r);
    }

    // Stripping `Foo ref->` from `Foo ref->(Foo box->Rec)` stops at the inner
    // arrow waiting on `Rec`, leaving `Foo box` as `TK_NOMINAL`.
    {
      ast_t* inner_b = ast_from(foo_box, TK_ARROW);
      ast_append(inner_b, ast_dup(foo_box));
      ast_append(inner_b, ast_dup(rec_v));
      ast_t* ref_out = ast_from(foo_ref, TK_ARROW);
      ast_append(ref_out, ast_dup(foo_ref));
      ast_append(ref_out, inner_b);

      ast_t* red_ref = viewpoint_reduce(ref_out, ast_child(ref_out), true,
        &opt);
      ASSERT_NE((void*)NULL, red_ref);
      ASSERT_EQ(TK_ARROW, ast_id(red_ref));
      ASSERT_EQ(TK_NOMINAL, ast_id(ast_child(red_ref)));
      ast_free_unattached(red_ref);
      ast_free_unattached(ref_out);
    }
  }
}


TEST_F(ViewpointOriginTest, WrittenAliasOfRefViewWithCapOrModRejected)
{
  // An alias whose written body is a viewpoint (`ref->X` or `View[Boxed ref,
  // X]`) remains forbidden as a written viewpoint origin even when a
  // capability or modifier on the alias would reduce the inner `ref->` during
  // unfolding.
  {
    const char* bad_src =
      "class Boxed\n"
      "type RefView[X] is ref->X\n"
      "type WrappedRefView[X] is RefView[X]!\n"
      "type RefViewVal[X] is RefView[X] val\n"
      "type RefViewBox[X] is RefView[X] box\n"
      "type View[L, R] is L->R\n"
      "type BoxedRefView[X] is View[Boxed ref, X]\n"
      "type BoxedRefViewVal[X] is View[Boxed ref, X] val\n"
      "class C[T: Boxed #read, U: Any #any]\n"
      "  fun a(x: RefView[T]!->U) => None\n"
      "  fun b(x: RefView[T]^->U) => None\n"
      "  fun c(x: WrappedRefView[T]->U) => None\n"
      "  fun d(x: RefViewVal[T]->U) => None\n"
      "  fun e(x: RefViewVal[T]!->U) => None\n"
      "  fun f(x: RefViewBox[T]->U) => None\n"
      "  fun g(x: BoxedRefView[T]!->U) => None\n"
      "  fun h(x: BoxedRefViewVal[T]->U) => None\n";

    DO(expect_errors_at(bad_src, {
      {10, NOT_A_VIEWPOINT},
      {11, NOT_A_VIEWPOINT},
      {12, NOT_A_VIEWPOINT},
      {13, NOT_A_VIEWPOINT},
      {14, NOT_A_VIEWPOINT},
      {15, NOT_A_VIEWPOINT},
      {16, NOT_A_VIEWPOINT},
      {17, NOT_A_VIEWPOINT}}));
  }

  // Positive control: transparent aliases of a type parameter (without a
  // written viewpoint in the alias body) remain valid written origins.
  {
    TearDown();
    SetUp();
    const char* ok_src =
      "class Boxed\n"
      "type Id[X] is X\n"
      "type IdVal[X] is Id[X] val\n"
      "class C[T: Boxed #read, U: Any #any]\n"
      "  fun a(x: Id[T]!->U) => None\n"
      "  fun b(x: IdVal[T]->U) => None\n"
      "  fun c(x: IdVal[T]!->U) => None\n";

    TEST_COMPILE(ok_src);
  }
}


TEST_F(ViewpointOriginTest, DeferredRecursiveAliasDeclaredRefTypeParamStripped)
{
  // Declared-`ref` type parameters (directly or through a transparent alias)
  // strip from deferred recursive-alias viewpoints in both outer and nested
  // positions, matching inherited signatures in trait composition.
  {
    const char* src =
      "class Boxed\n"
      "type S is (None | Array[S])\n"
      "type Id[X: Boxed #read] is X\n"
      "trait T1[X: Boxed #read]\n"
      "  fun f(): Array[X->S]\n"
      "  fun g(): Array[box->X->S]\n"
      "  fun h(): Array[Id[X]->S]\n"
      "trait T2\n"
      "  fun f(): Array[S]\n"
      "  fun g(): Array[box->S]\n"
      "  fun h(): Array[S]\n"
      "trait Both[M: Boxed ref] is (T1[M] & T2)\n"
      "class C[M: Boxed ref] is Both[M]\n"
      "  fun f(): Array[S] => Array[S]\n"
      "  fun g(): Array[box->S] => Array[box->S]\n"
      "  fun h(): Array[S] => Array[S]\n";

    TEST_COMPILE(src);
  }

  // Negative control: an `iftype`-narrowed `#read` type parameter must NOT
  // strip in deferred recursive-alias viewpoints.
  {
    TearDown();
    SetUp();
    const char* src =
      "class Boxed\n"
      "class Box[X]\n"
      "  new create() => None\n"
      "type S is (None | Box[box->S])\n"
      "primitive P\n"
      "  fun f[T: Boxed #read](t: T, s: S) =>\n"
      "    iftype T <: Boxed ref then\n"
      "      let t_ref: T = t\n"
      "      None\n"
      "    end\n";

    TEST_COMPILE(src);

    ast_t* t_ref = type_of("t_ref");
    ast_t* s = type_of("s");
    ast_t* outer = make_arrow(t_ref, ast_dup(t_ref), ast_dup(s));
    ast_t* res = viewpoint_reduce(outer, ast_child(outer), true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_child(res)));
    ast_free_unattached(res);
    ast_free_unattached(outer);
  }
}


TEST_F(ViewpointOriginTest, TraitSignatureMismatchedRecordedStepDepthMatches)
{
  // One trait may still hold a deferred recursive recorded-steps viewpoint
  // while the sibling trait already expanded it once during flatten. Trait
  // signature comparison resolves only the unexpanded side (including direct
  // and nested union/intersection members, reverse trait order, symmetric
  // ordering, and generic method type parameters) so matching signatures
  // agree while genuinely different ones still clash.
  {
    const char* src =
      "class Box[A: Any #any*]\n"
      "class Cell\n"
      "interface I1\n"
      "interface RecI[X: Any #any*]\n"
      "type R[X: Any #any*] is (Box[X^] iso | None)\n"
      "type S is R[S!]\n"
      "type StepS[X: Any #any* = S!, Y: Any #any* = X^] is Y\n"
      "type RG[A: Any #any*, X: Any #any*] is (Box[(A, X^)] iso | None)\n"
      "type SG[A: Any #any*] is RG[A, SG[A]!]\n"
      "type StepSG[A: Any #any*, X: Any #any* = SG[A]!, Y: Any #any* = X^]\n"
      "  is Y\n"
      "trait T1[L: Cell #read]\n"
      "  fun f(x: Box[L->StepS])\n"
      "  fun g(x: Box[L->StepS], y: Box[StepS])\n"
      "  fun u_both(x: Box[(L->StepS | Box[L->StepS])])\n"
      "  fun u_sym(x: Box[(L->StepS | StepS)])\n"
      "  fun isect_m(x: Box[(I1 ref & RecI[L->StepS] ref)])\n"
      "  fun gen_m[A: Any #any*](\n"
      "    x: Box[(L->StepSG[A] | Box[L->StepSG[A]])])\n"
      "trait T2[L: Cell #read]\n"
      "  fun f(x: Box[StepS])\n"
      "  fun g(x: Box[StepS], y: Box[L->StepS])\n"
      "  fun u_both(x: Box[(StepS | Box[StepS])])\n"
      "  fun u_sym(x: Box[(StepS | L->StepS)])\n"
      "  fun isect_m(x: Box[(I1 ref & RecI[StepS] ref)])\n"
      "  fun gen_m[A: Any #any*](\n"
      "    x: Box[(L->StepSG[A] | Box[StepSG[A]])])\n"
      "trait BothForward is (T1[Cell ref] & T2[Cell ref])\n"
      "trait BothReverse is (T2[Cell ref] & T1[Cell ref])\n";

    TEST_COMPILE(src);
  }

  // Negative control: genuinely different signatures still clash.
  {
    TearDown();
    SetUp();
    const char* bad_src =
      "class Box[A: Any #any*]\n"
      "class Cell\n"
      "type R[X: Any #any*] is (Box[X^] iso | None)\n"
      "type S is R[S!]\n"
      "type StepS[X: Any #any* = S!, Y: Any #any* = X^] is Y\n"
      "trait T1[L: Cell #read]\n"
      "  fun f(x: Box[L->StepS])\n"
      "trait T2\n"
      "  fun f(x: Box[U8])\n"
      "trait Bad is (T1[Cell ref] & T2)\n";

    const char* errs[] = { "clashing definitions for method 'f'", NULL };
    DO(test_expected_errors(bad_src, "expr", errs));
  }
}


TEST_F(ViewpointOriginTest, SettleLeavingIftypeNormalizesFixedNominalOrigin)
{
  // When a narrowed type-parameter viewpoint leaves an iftype whose outer
  // constraint can be `tag`, `viewpoint_settle` normalizes the fixed `Any`
  // receiver to its bare capability (or strips `Any ref->`), rather than
  // leaking `Any box->U` / `Any ref->U` into the leaving type.
  {
    const char* src =
      "class Cell[U: Any #any]\n"
      "  var item: U\n"
      "  new create(u: U) => item = consume u\n"
      "primitive Example\n"
      "  fun leave_ref[T: Cell[U] #any, U: Any #any](t: T) =>\n"
      "    let x_ref =\n"
      "      iftype T <: Cell[U] ref then\n"
      "        t.item\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    None\n"
      "  fun leave_box[T: Cell[U] #any, U: Any #any](t: T) =>\n"
      "    let x_box =\n"
      "      iftype T <: Cell[U] box then\n"
      "        t.item\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    None\n"
      "  fun leave_val[T: Cell[U] #any, U: Any #any](t: T) =>\n"
      "    let x_val =\n"
      "      iftype T <: Cell[U] val then\n"
      "        t.item\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    None\n"
      "  fun leave_iso[T: Cell[U] #any, U: Any #any](t: T) =>\n"
      "    let x_iso =\n"
      "      iftype T <: Cell[U] iso then\n"
      "        t.item\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    None\n"
      "  fun leave_trn[T: Cell[U] #any, U: Any #any](t: T) =>\n"
      "    let x_trn =\n"
      "      iftype T <: Cell[U] trn then\n"
      "        t.item\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    None\n"
      "  fun leave_val_super[T: Cell[A] #any, A: Any #any,\n"
      "    B: Any #any](t: T): (val->B | None)\n"
      "  =>\n"
      "    iftype (T, A^) <: (Cell[A] val, B) then\n"
      "      t.item\n"
      "    else\n"
      "      None\n"
      "    end\n";

    TEST_COMPILE(src);

    auto non_none_member = [](ast_t* u) -> ast_t* {
      EXPECT_EQ(TK_UNIONTYPE, ast_id(u));
      for(ast_t* m = ast_child(u); m != NULL; m = ast_sibling(m))
      {
        if((ast_id(m) == TK_NOMINAL) &&
          (strcmp(ast_name(ast_childidx(m, 1)), "None") == 0))
          continue;
        return m;
      }
      return NULL;
    };

    ast_t* m_ref = non_none_member(type_of("x_ref"));
    ASSERT_NE((void*)NULL, m_ref);
    ASSERT_EQ(TK_TYPEPARAMREF, ast_id(m_ref));
    ASSERT_EQ(TK_ALIASED, type_eph(m_ref));

    ast_t* m_box = non_none_member(type_of("x_box"));
    ASSERT_NE((void*)NULL, m_box);
    ASSERT_EQ(TK_ARROW, ast_id(m_box));
    ASSERT_EQ(TK_BOX, ast_id(ast_child(m_box)));
    ASSERT_FALSE(ast_checkflag(m_box, AST_FLAG_ARROW_BUILT));

    ast_t* m_val = non_none_member(type_of("x_val"));
    ASSERT_NE((void*)NULL, m_val);
    ASSERT_EQ(TK_ARROW, ast_id(m_val));
    ASSERT_EQ(TK_VAL, ast_id(ast_child(m_val)));
    ASSERT_FALSE(ast_checkflag(m_val, AST_FLAG_ARROW_BUILT));

    ast_t* m_iso = non_none_member(type_of("x_iso"));
    ASSERT_NE((void*)NULL, m_iso);
    ASSERT_EQ(TK_ARROW, ast_id(m_iso));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(m_iso)));
    ASSERT_FALSE(ast_checkflag(m_iso, AST_FLAG_ARROW_BUILT));
    ASSERT_FALSE(arrow_mods_empty(m_iso));

    ast_t* m_trn = non_none_member(type_of("x_trn"));
    ASSERT_NE((void*)NULL, m_trn);
    ASSERT_EQ(TK_ARROW, ast_id(m_trn));
    ASSERT_EQ(TK_TRN, ast_id(ast_child(m_trn)));
    ASSERT_FALSE(ast_checkflag(m_trn, AST_FLAG_ARROW_BUILT));
    ASSERT_FALSE(arrow_mods_empty(m_trn));
  }

  // Direct `viewpoint_settle` on recursive-alias right sides.
  {
    TearDown();
    SetUp();
    const char* src =
      "class C\n"
      "class Box[A: Any #any*]\n"
      "type Rec is (None | Box[box->Rec])\n"
      "type RecIso is (None | Box[box->RecIso] iso)\n"
      "primitive P\n"
      "  fun f[A: Any #any](\n"
      "    a_ref: Any ref,\n"
      "    a_box: Any box,\n"
      "    a_trn_a: Any trn!,\n"
      "    c_ref: C ref,\n"
      "    a_tp: A,\n"
      "    rec_v: Rec,\n"
      "    rec_iso: RecIso)\n"
      "  =>\n"
      "    None\n";

    TEST_COMPILE(src);

    ast_t* a_ref = type_of("a_ref");
    ast_t* a_box = type_of("a_box");
    ast_t* a_trn_a = type_of("a_trn_a");
    ast_t* c_ref = type_of("c_ref");
    ast_t* rec_v = type_of("rec_v");
    ast_t* rec_iso = type_of("rec_iso");

    // 1. Unmodified `Any ref->Rec` and bare `ref->Rec` strip to `Rec`.
    for(ast_t* l : {a_ref, (ast_t*)NULL})
    {
      ast_t* left = (l != NULL) ? ast_dup(l) : ast_from(rec_v, TK_REF);
      ast_t* arr = make_arrow(rec_v, left, ast_dup(rec_v));
      bool changed = true;
      ast_t* res = viewpoint_settle(arr, true, &changed, &opt);
      ASSERT_NE((void*)NULL, res);
      ASSERT_FALSE(changed);
      ASSERT_EQ(TK_TYPEALIASREF, ast_id(res));
      ast_free_unattached(res);
      ast_free_unattached(arr);
    }

    // 2. Modified `(Any ref->RecIso)!` (non-identity `!`) normalizes left to
    //    `TK_REF`, clears `AST_FLAG_ARROW_BUILT`, and preserves `!`.
    {
      ast_t* arr = make_arrow(rec_iso, ast_dup(a_ref), ast_dup(rec_iso));
      ast_setflag(arr, AST_FLAG_ARROW_BUILT);
      arrow_mods_append(arr, CAP_EPH_ALIAS, arr);
      bool changed = true;
      ast_t* res = viewpoint_settle(arr, true, &changed, &opt);
      ASSERT_NE((void*)NULL, res);
      ASSERT_FALSE(changed);
      ASSERT_EQ(TK_ARROW, ast_id(res));
      ASSERT_EQ(TK_REF, ast_id(ast_child(res)));
      ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
      ASSERT_FALSE(arrow_mods_empty(res));
      ast_free_unattached(res);
      ast_free_unattached(arr);
    }

    // 3. `Any box->Rec` and `Any trn!->Rec` with `AST_FLAG_ARROW_BUILT` and
    //    `TK_VIEWCTX` normalize left to `TK_BOX` and clear flag & context.
    for(ast_t* l : {a_box, a_trn_a})
    {
      ast_t* arr = make_arrow(rec_v, ast_dup(l), ast_dup(rec_v));
      ast_setflag(arr, AST_FLAG_ARROW_BUILT);
      ast_t* ctx = ast_from(c_ref, TK_VIEWCTX);
      ast_append(ctx, ast_from(c_ref, TK_NONE));
      ast_t* seg = ast_from(c_ref, TK_VIEWSEG);
      ast_append(seg, ast_from(c_ref, TK_NONE));
      ast_t* sibs = ast_from(c_ref, TK_TUPLETYPE);
      ast_append(sibs, ast_dup(c_ref));
      ast_append(seg, sibs);
      ast_append(ctx, seg);
      ast_arrow_set_view_ctx(arr, ctx);

      bool changed = true;
      ast_t* res = viewpoint_settle(arr, true, &changed, &opt);
      ASSERT_NE((void*)NULL, res);
      ASSERT_FALSE(changed);
      ASSERT_EQ(TK_ARROW, ast_id(res));
      ASSERT_EQ(TK_BOX, ast_id(ast_child(res)));
      ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
      ASSERT_EQ((void*)NULL, ast_arrow_view_ctx(res));
      ast_free_unattached(res);
      ast_free_unattached(arr);
    }

    // 4. Recorded-steps arrow `(ref->Rec)!` is left unstripped and unrebuilt.
    {
      ast_t* arr = make_arrow(rec_v, ast_from(rec_v, TK_REF), ast_dup(rec_v));
      arrow_mods_append(arr, CAP_EPH_ALIAS, arr);
      ast_setflag(arr, AST_FLAG_RECORDED_STEPS);
      bool changed = true;
      ast_t* res = viewpoint_settle(arr, true, &changed, &opt);
      ASSERT_NE((void*)NULL, res);
      ASSERT_FALSE(changed);
      ASSERT_EQ(TK_ARROW, ast_id(res));
      ASSERT_EQ(TK_REF, ast_id(ast_child(res)));
      ASSERT_NE((void*)NULL, viewpoint_recorded_type(res));
      ast_free_unattached(res);
      ast_free_unattached(arr);
    }

    // 5. `Any iso^->Rec` and `Any trn^->Rec` with `AST_FLAG_ARROW_BUILT` and
    //    a varying `TK_VIEWCTX` (sibling `A: Any #any`) normalize left to bare
    //    `iso^`/`trn^`, clear the flag, and preserve `TK_VIEWCTX`.
    ast_t* a_tp = type_of("a_tp");
    for(token_id cap : {TK_ISO, TK_TRN})
    {
      ast_t* any_eph = ast_dup(a_box);
      ast_setid(ast_childidx(any_eph, 3), cap);
      type_set_eph(any_eph, TK_EPHEMERAL);
      ast_t* arr = make_arrow(rec_v, any_eph, ast_dup(rec_v));
      ast_setflag(arr, AST_FLAG_ARROW_BUILT);
      ast_t* ctx = ast_from(c_ref, TK_VIEWCTX);
      ast_append(ctx, ast_from(c_ref, TK_NONE));
      ast_t* seg = ast_from(c_ref, TK_VIEWSEG);
      ast_append(seg, ast_from(c_ref, TK_NONE));
      ast_t* sibs = ast_from(c_ref, TK_VIEWSIBS);
      ast_append(sibs, ast_dup(a_tp));
      ast_append(seg, sibs);
      ast_append(ctx, seg);
      ast_arrow_set_view_ctx(arr, ctx);

      bool changed = true;
      ast_t* res = viewpoint_settle(arr, true, &changed, &opt);
      ASSERT_NE((void*)NULL, res);
      ASSERT_FALSE(changed);
      ASSERT_EQ(TK_ARROW, ast_id(res));
      ASSERT_EQ(cap, ast_id(ast_child(res)));
      ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(res)));
      ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
      ASSERT_NE((void*)NULL, ast_arrow_view_ctx(res));
      ast_free_unattached(res);
      ast_free_unattached(arr);
    }
  }
}


TEST_F(ViewpointOriginTest, EphemeralNominalOriginInGenericArgCompilesIR)
{
  // Ephemeral `iso^` and `trn^` concrete nominal receivers normalize to bare
  // `iso^->` / `trn^->` so wrapping `(consume cell).item` in a generic inside
  // an `iftype` branch compiles through IR without leaking `Cell[T, U]`.
  const char* src =
    "class Cell[T: Any #any, U: Any #any]\n"
    "  var item: U\n"
    "  new create(u: U) => item = consume u\n"
    "class Wrap[X: Any #any]\n"
    "  let v: X\n"
    "  new create(x: X) => v = consume x\n"
    "class Inner\n"
    "  var n: U64 = 0\n"
    "  new iso create(v: U64) => n = v\n"
    "  fun ref inc() => n = n + 1\n"
    "  fun box read(): U64 => n\n"
    "class Outer\n"
    "  var inner: Inner ref\n"
    "  new create(i: Inner ref) => inner = i\n"
    "  fun box get(): this->Inner ref => inner\n"
    "  fun box share(to: {(this->Inner ref)} val) => to(inner)\n"
    "primitive Runner\n"
    "  fun wrap_iso[T: Any #any, U: Any #any](cell: Cell[T, U] iso): U64 =>\n"
    "    iftype T <: U64 then\n"
    "      let v = (consume cell).item\n"
    "      let w = Wrap(v)\n"
    "      let capture = {()(w) => None }\n"
    "      0\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "  fun wrap_trn[T: Any #any, U: Any #any](cell: Cell[T, U] trn): U64 =>\n"
    "    iftype T <: U64 then\n"
    "      let v = (consume cell).item\n"
    "      let w = Wrap(v)\n"
    "      let capture = {()(w) => None }\n"
    "      0\n"
    "    else\n"
    "      1\n"
    "    end\n"
    "  fun call_on_iso_eph[A: Outer #read](cell: Cell[U64, A] iso): Inner box\n"
    "  =>\n"
    "    (consume cell).item.get()\n"
    "  fun call_on_trn_eph[A: Outer ref](cell: Cell[U64, A] trn): Inner ref\n"
    "  =>\n"
    "    (consume cell).item.get()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1: Cell[U64, Inner iso] iso =\n"
    "      recover Cell[U64, Inner iso](Inner(1)) end\n"
    "    let c2: Cell[U64, Inner val] trn =\n"
    "      recover Cell[U64, Inner val](recover val Inner(2) end) end\n"
    "    let c3: Cell[U64, Outer ref] iso =\n"
    "      recover Cell[U64, Outer ref](Outer(Inner(3))) end\n"
    "    let c4: Cell[U64, Outer ref] trn =\n"
    "      recover Cell[U64, Outer ref](Outer(Inner(4))) end\n"
    "    Runner.wrap_iso[U64, Inner iso](consume c1)\n"
    "    Runner.wrap_trn[U64, Inner val](consume c2)\n"
    "    Runner.call_on_iso_eph[Outer ref](consume c3)\n"
    "    Runner.call_on_trn_eph[Outer ref](consume c4)\n";

  DO(test_compile(src, "ir"));

  // Negative control for chained `trn^->A`: `.>` keeps the receiver alive, so
  // `this` is `box` (not `ref`).
  {
    TearDown();
    SetUp();
    const char* bad_chain =
      "class Cell[A: Any #any]\n"
      "  var item: A\n"
      "  new create(a: A) => item = consume a\n"
      "class Inner\n"
      "class Outer\n"
      "  var inner: Inner ref = Inner\n"
      "  fun box share(to: {(this->Inner ref)} val) => to(inner)\n"
      "primitive P\n"
      "  fun bad[A: Outer ref](cell: Cell[A] trn) =>\n"
      "    (consume cell).item.>share({(i: Inner ref) => None} val)\n";

    const char* errs[] = { "argument not assignable to parameter", NULL };
    DO(test_expected_errors(bad_chain, "expr", errs));
  }
}


TEST_F(ViewpointOriginTest, BareEphemeralOriginPrintGennameSubtypeExtractAndCtx)
{
  // Verify bare `iso^` and `trn^` origins across printing, genname, subtype
  // caching, viewpoint_extract, viewpoint_left_is_ephemeral_isolated,
  // uniform ephemeral compound origins, and TK_VIEWCTX preservation.
  const char* src =
    "class C\n"
    "class D\n"
    "class Box[X: Any #any*]\n"
    "type Rec is (None | Box[box->Rec])\n"
    "type RecIso[L: C iso] is (None | Box[L->RecIso[L]])\n"
    "type RecIsoE[L: C iso] is (None | Box[L^->RecIsoE[L]])\n"
    "type RecTrn[L: C trn] is (None | Box[L->RecTrn[L]])\n"
    "type RecTrnE[L: C trn] is (None | Box[L^->RecTrnE[L]])\n"
    "primitive P\n"
    "  fun f[A: C #read, B: Any #any](\n"
    "    c_iso: C iso, c_iso_e: C iso^,\n"
    "    c_trn: C trn, c_trn_e: C trn^,\n"
    "    u_iso_e: (C iso^ | D iso^),\n"
    "    u_trn_e: (C trn^ | D trn^),\n"
    "    u_iso_mix: (C iso | D iso^),\n"
    "    u_trn_mix: (C trn | D trn^),\n"
    "    a: A, b: B, rec_v: Rec,\n"
    "    r_iso: RecIso[C iso], r_iso_e: RecIsoE[C iso],\n"
    "    r_trn: RecTrn[C trn], r_trn_e: RecTrnE[C trn])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* c_iso = type_of("c_iso");
  ast_t* c_iso_e = type_of("c_iso_e");
  ast_t* c_trn = type_of("c_trn");
  ast_t* c_trn_e = type_of("c_trn_e");
  ast_t* a = type_of("a");
  ast_t* b = type_of("b");
  ast_t* rec_v = type_of("rec_v");

  // 1. ast_print_type and genname_type distinguish iso vs iso^ and trn vs trn^.
  ast_t* iso_a = viewpoint_type(c_iso, a, &opt);
  ast_t* iso_e_a = viewpoint_type(c_iso_e, a, &opt);
  ast_t* trn_a = viewpoint_type(c_trn, a, &opt);
  ast_t* trn_e_a = viewpoint_type(c_trn_e, a, &opt);
  ASSERT_NE((void*)NULL, iso_a);
  ASSERT_NE((void*)NULL, iso_e_a);
  ASSERT_NE((void*)NULL, trn_a);
  ASSERT_NE((void*)NULL, trn_e_a);

  ASSERT_STREQ("iso->A #read", ast_print_type(iso_a, opt.strtab));
  ASSERT_STREQ("iso^->A #read", ast_print_type(iso_e_a, opt.strtab));
  ASSERT_STREQ("trn->A #read", ast_print_type(trn_a, opt.strtab));
  ASSERT_STREQ("trn^->A #read", ast_print_type(trn_e_a, opt.strtab));

  const char* gn_iso = genname_type(type_of("r_iso"), opt.strtab);
  const char* gn_iso_e = genname_type(type_of("r_iso_e"), opt.strtab);
  const char* gn_trn = genname_type(type_of("r_trn"), opt.strtab);
  const char* gn_trn_e = genname_type(type_of("r_trn_e"), opt.strtab);
  ASSERT_NE((const char*)NULL, strstr(gn_iso, "_v_iso_"));
  ASSERT_NE((const char*)NULL, strstr(gn_iso_e, "_v_isoeph_"));
  ASSERT_NE((const char*)NULL, strstr(gn_trn, "_v_trn_"));
  ASSERT_NE((const char*)NULL, strstr(gn_trn_e, "_v_trneph_"));

  // 2. Subtype cache must not conflate `iso->A` with `iso^->A` (or trn/trn^).
  ASSERT_TRUE(is_subtype(iso_e_a, iso_a, NULL, &opt));
  ASSERT_FALSE(is_subtype(iso_a, iso_e_a, NULL, &opt));
  ASSERT_TRUE(is_subtype(trn_e_a, trn_a, NULL, &opt));
  ASSERT_FALSE(is_subtype(trn_a, trn_e_a, NULL, &opt));

  // 3. viewpoint_left_is_ephemeral_isolated and viewpoint_extract on bare caps.
  bool concrete = false;
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(ast_child(iso_e_a),
    &concrete, &opt));
  ASSERT_TRUE(concrete);
  concrete = false;
  ASSERT_TRUE(viewpoint_left_is_ephemeral_isolated(ast_child(trn_e_a),
    &concrete, &opt));
  ASSERT_TRUE(concrete);
  ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(ast_child(iso_a), NULL,
    &opt));
  ASSERT_FALSE(viewpoint_left_is_ephemeral_isolated(ast_child(trn_a), NULL,
    &opt));

  ast_t* c_box = ast_dup(c_iso);
  ast_setid(ast_childidx(c_box, 3), TK_BOX);
  ast_t* ext_iso_e = viewpoint_extract(ast_child(iso_e_a), c_box, &opt);
  ast_t* ext_trn_e = viewpoint_extract(ast_child(trn_e_a), c_box, &opt);
  ast_t* ext_iso = viewpoint_extract(ast_child(iso_a), c_box, &opt);
  ast_t* ext_trn = viewpoint_extract(ast_child(trn_a), c_box, &opt);
  ASSERT_NE((void*)NULL, ext_iso_e);
  ASSERT_NE((void*)NULL, ext_trn_e);
  ASSERT_NE((void*)NULL, ext_iso);
  ASSERT_NE((void*)NULL, ext_trn);
  ASSERT_EQ(TK_VAL, type_cap(ext_iso_e));
  ASSERT_EQ(TK_VAL, type_cap(ext_trn_e));
  ASSERT_EQ(TK_TAG, type_cap(ext_iso));
  ASSERT_EQ(TK_BOX, type_cap(ext_trn));
  ast_free_unattached(ext_iso_e);
  ast_free_unattached(ext_trn_e);
  ast_free_unattached(ext_iso);
  ast_free_unattached(ext_trn);
  ast_free_unattached(c_box);

  ast_free_unattached(iso_a);
  ast_free_unattached(iso_e_a);
  ast_free_unattached(trn_a);
  ast_free_unattached(trn_e_a);

  // 4. Uniform ephemeral compound origins normalize in both eager and deferred
  //    paths.
  for(auto tc : std::vector<std::pair<const char*, token_id>>{
    {"u_iso_e", TK_ISO}, {"u_trn_e", TK_TRN}})
  {
    SCOPED_TRACE(tc.first);
    ast_t* vt = viewpoint_type(type_of(tc.first), a, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_ARROW, ast_id(vt));
    ASSERT_EQ(tc.second, ast_id(ast_child(vt)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(vt)));
    ASSERT_FALSE(ast_checkflag(vt, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(vt);
  }

  for(auto tc : std::vector<std::pair<const char*, token_id>>{
    {"u_iso_e", TK_ISO}, {"u_trn_e", TK_TRN}})
  {
    SCOPED_TRACE(tc.first);
    ast_t* arr = make_arrow(rec_v, ast_dup(type_of(tc.first)), ast_dup(rec_v));
    ast_t* res = viewpoint_reduce(arr, ast_child(arr), true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(tc.second, ast_id(ast_child(res)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(res)));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ast_free_unattached(res);
    ast_free_unattached(arr);
  }

  // Negative control: same-cap mixed-ephemerality compound origins must not
  // collapse to a single bare capability in either eager or deferred paths.
  for(auto tc : std::vector<std::pair<const char*, token_id>>{
    {"u_iso_mix", TK_ISO}, {"u_trn_mix", TK_TRN}})
  {
    SCOPED_TRACE(tc.first);
    ast_t* mix = type_of(tc.first);
    ast_t* vt = viewpoint_type(mix, a, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_UNIONTYPE, ast_id(vt));
    ASSERT_EQ((size_t)2, ast_childcount(vt));
    bool saw_plain = false;
    bool saw_eph = false;
    for(ast_t* m = ast_child(vt); m != NULL; m = ast_sibling(m))
    {
      ASSERT_EQ(TK_ARROW, ast_id(m));
      ASSERT_EQ(tc.second, ast_id(ast_child(m)));
      if(ast_bare_cap_eph(ast_child(m)) == TK_EPHEMERAL)
        saw_eph = true;
      else
        saw_plain = true;
    }
    ASSERT_TRUE(saw_plain);
    ASSERT_TRUE(saw_eph);
    ast_free_unattached(vt);

    ast_t* arr = make_arrow(rec_v, ast_dup(mix), ast_dup(rec_v));
    ast_t* res = viewpoint_reduce(arr, ast_child(arr), true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_UNIONTYPE, ast_id(ast_child(res)));
    ast_free_unattached(res);
    ast_free_unattached(arr);
  }

  // 5. view_adapted with VIEWPOINT_DOWNGRADE_VARIES normalizes C iso^ to iso^
  //    and preserves TK_VIEWCTX.
  {
    ast_t* tup = ast_from(a, TK_TUPLETYPE);
    ast_append(tup, ast_dup(a));
    ast_append(tup, ast_dup(b));
    ast_t* vt = viewpoint_type(c_iso_e, tup, &opt);
    ASSERT_NE((void*)NULL, vt);
    ASSERT_EQ(TK_TUPLETYPE, ast_id(vt));
    ast_t* elem0 = ast_child(vt);
    ASSERT_EQ(TK_ARROW, ast_id(elem0));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(elem0)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(elem0)));
    ASSERT_FALSE(ast_checkflag(elem0, AST_FLAG_ARROW_BUILT));
    ASSERT_NE((void*)NULL, ast_arrow_view_ctx(elem0));
    ast_free_unattached(vt);
    ast_free_unattached(tup);
  }

  // 6. apply_deferred_arrow_left preserves TK_VIEWCTX on ephemeral bare caps
  //    and normalizes deferred arrows inside TK_VIEWCTX.
  {
    ast_t* arr = make_arrow(c_iso_e, ast_dup(c_iso_e), ast_dup(rec_v));
    ast_t* ctx = ast_from(c_iso_e, TK_VIEWCTX);
    ast_append(ctx, ast_from(c_iso_e, TK_NONE));
    ast_t* seg = ast_from(c_iso_e, TK_VIEWSEG);
    ast_append(seg, ast_from(c_iso_e, TK_NONE));
    ast_t* sibs = ast_from(c_iso_e, TK_VIEWSIBS);
    ast_append(sibs, make_arrow(c_iso, ast_dup(c_iso), ast_dup(rec_v)));
    ast_append(seg, sibs);
    ast_append(ctx, seg);
    ast_arrow_set_view_ctx(arr, ctx);

    ast_t* res = viewpoint_reduce(arr, ast_child(arr), true, &opt);
    ASSERT_NE((void*)NULL, res);
    ASSERT_EQ(TK_ARROW, ast_id(res));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(res)));
    ASSERT_EQ(TK_EPHEMERAL, ast_bare_cap_eph(ast_child(res)));
    ASSERT_FALSE(ast_checkflag(res, AST_FLAG_ARROW_BUILT));
    ast_t* res_ctx = ast_arrow_view_ctx(res);
    ASSERT_NE((void*)NULL, res_ctx);
    ast_t* res_seg = ast_childidx(res_ctx, 1);
    ASSERT_NE((void*)NULL, res_seg);
    ast_t* res_sib = ast_child(ast_childidx(res_seg, 1));
    ASSERT_EQ(TK_ARROW, ast_id(res_sib));
    ASSERT_EQ(TK_ISO, ast_id(ast_child(res_sib)));
    ASSERT_EQ(TK_NONE, ast_bare_cap_eph(ast_child(res_sib)));
    ast_free_unattached(res);
    ast_free_unattached(arr);
  }
}


TEST_F(ViewpointOriginTest, GuardAndTypeAssumeDistinguishBareEphemeralCap)
{
  // `iftype` specialization, `guard_types_agree`, `guard_possible_caps_rec`,
  // and `type_assume` must treat `iso->A` and `iso^->A` (and `trn->A` vs
  // `trn^->A`) as distinct types rather than colliding on bare capability
  // token id.
  for(const char* cap : {"iso", "trn"})
  {
    SCOPED_TRACE(cap);
    TearDown();
    SetUp();

    // Negative control: `iso` vs `iso^` and `trn` vs `trn^` guards disagree.
    std::string bad_src = std::string(
      "class Origin\n"
      "class Wrap[X: Any #any*]\n"
      "type PlainView[L: Origin ") + cap + ", R: Any #read] is L->R\n"
      "type EphView[L: Origin " + cap + ", R: Any #read] is L^->R\n"
      "interface SubI\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): U64\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): U64\n"
      "    iftype B <: Wrap[PlainView[Origin " + cap + ", A]]\n"
      "class BadImpl\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): U64 => 0\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): String\n"
      "    iftype B <: Wrap[EphView[Origin " + cap + ", A]]\n"
      "  =>\n"
      "    \"bad\"\n"
      "primitive P\n"
      "  fun check(b: BadImpl) =>\n"
      "    let i: SubI = b\n";

    const char* errs[] = { "right side must be a subtype of left side", NULL };
    DO(test_expected_errors(bad_src.c_str(), "expr", errs));

    // Positive control: matching `iso^` / `trn^` guards agree, and
    // `guard_possible_caps_rec` on an unwrapped `iso^->A` / `trn^->A` refutes
    // a non-ephemeral `Origin iso` / `Origin trn` branch.
    TearDown();
    SetUp();
    std::string ok_src = std::string(
      "class Origin\n"
      "class Wrap[X: Any #any*]\n"
      "type EphView[L: Origin ") + cap + ", R: Any #read] is L^->R\n"
      "interface SubI\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): U64\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): String\n"
      "    iftype B <: Wrap[EphView[Origin " + cap + ", A]]\n"
      "  fun g[A: Origin #read, B: Wrap[Origin " + cap + "]](x: A): U64\n"
      "class GoodImpl\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): U64 => 0\n"
      "  fun f[A: Any #read, B: Any #any*](x: A): String\n"
      "    iftype B <: Wrap[EphView[Origin " + cap + ", A]]\n"
      "  =>\n"
      "    \"ok\"\n"
      "  fun g[A: Origin #read, B: Wrap[Origin " + cap + "]](x: A): U64 => 0\n"
      "  fun g[A: Origin #read, B: Wrap[Origin " + cap + "]](x: A): String\n"
      "    iftype B <: Wrap[EphView[Origin " + cap + ", A]]\n"
      "  =>\n"
      "    \"dead\"\n"
      "primitive P\n"
      "  fun check(g: GoodImpl) =>\n"
      "    let i: SubI = g\n";

    TEST_COMPILE(ok_src.c_str());
  }

  // `iftype` guard assumption on `B <: Wrap[iso->A]` must not satisfy
  // `Wrap[iso^->A]` (and same for `trn` vs `trn^`), while `B <: Wrap[iso^->A]`
  // does satisfy `Wrap[iso^->A]`.
  for(const char* cap : {"iso", "trn"})
  {
    SCOPED_TRACE(cap);
    TearDown();
    SetUp();

    std::string bad_src = std::string(
      "class Origin\n"
      "class Wrap[X: Any #any*]\n"
      "type PlainView[L: Origin ") + cap + ", R: Any #read] is L->R\n"
      "type EphView[L: Origin " + cap + ", R: Any #read] is L^->R\n"
      "primitive P\n"
      "  fun bad[A: Any #read, B: Any #any](b: B):\n"
      "    Wrap[EphView[Origin " + cap + ", A]] ?\n"
      "  =>\n"
      "    iftype B <: Wrap[PlainView[Origin " + cap + ", A]] then\n"
      "      b\n"
      "    else\n"
      "      error\n"
      "    end\n";

    const char* errs[] = { "function body isn't the result type", NULL };
    DO(test_expected_errors(bad_src.c_str(), "expr", errs));

    TearDown();
    SetUp();
    std::string ok_src = std::string(
      "class Origin\n"
      "class Wrap[X: Any #any*]\n"
      "type EphView[L: Origin ") + cap + ", R: Any #read] is L^->R\n"
      "primitive P\n"
      "  fun ok[A: Any #read, B: Any #any](b: B):\n"
      "    Wrap[EphView[Origin " + cap + ", A]] ?\n"
      "  =>\n"
      "    iftype B <: Wrap[EphView[Origin " + cap + ", A]] then\n"
      "      b\n"
      "    else\n"
      "      error\n"
      "    end\n";

    TEST_COMPILE(ok_src.c_str());
  }
}

TEST_F(ViewpointOriginTest, UnsatisfiableAndUndecidedOriginsStayArrow)
{
  const char* src =
    "class A\n"
    "class B\n"
    "trait TB\n"
    "class Sat is TB\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Sub[X]\n"
    "class Box[X]\n"
    "class W[X]\n"
    "interface GrowTwo[X]\n"
    "  fun f(): GrowTwo[W[X]]\n"
    "interface GrowThree[X]\n"
    "  fun f(): GrowThree[W[X]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "type Through[L: Any #read] is L->String ref\n"
    "type ThroughRef[L: Any #read] is L->Foo ref\n"
    "primitive P\n"
    "  fun unsat_ref[X: (A ref & B ref), R: Boxed ref](\n"
    "    p_disjoint: X->String ref,\n"
    "    p_through: Through[X->Boxed ref],\n"
    "    p_through_tp: Through[X->R])\n"
    "  =>\n"
    "    None\n"
    "  fun unsat_trait[X: (A ref & TB ref)](p_trait: X->String ref) => None\n"
    "  fun unsat_mod[X: (A #read & B #read)](\n"
    "    p_mod: X ref->String ref) => None\n"
    "  fun unsat_comp[U: (Key val & Boxed val),\n"
    "    V: (Key #read & Boxed #read)](\n"
    "    p_val_ref: U->Foo ref,\n"
    "    p_through_arrow: ThroughRef[U->Boxed val],\n"
    "    p_read_val: V->Foo val,\n"
    "    p_read_tag: V->Foo tag,\n"
    "    p_nested_box: box->(U->Foo ref))\n"
    "  =>\n"
    "    None\n"
    "  fun unsat_iftype[U: (Key #read & Boxed #read)]() =>\n"
    "    iftype U <: Key val then\n"
    "      let p_narrow: (U->Foo ref | None) = None\n"
    "    end\n"
    "  fun indet_ref[X: (Impl ref & GrowTwo[U8] ref),\n"
    "    Y: (X & Impl ref)](p_indet_ref: Y->String ref)\n"
    "  =>\n"
    "    None\n"
    "  fun indet_val[X: (Impl val & GrowTwo[U8] val),\n"
    "    Y: (X & Impl val)](p_indet_val: Y->Foo ref)\n"
    "  =>\n"
    "    None\n"
    "  fun sat_controls[T1: (Sat ref & TB ref),\n"
    "    T2: (Sat val & TB val),\n"
    "    T3: (Sat #read & TB #read),\n"
    "    T4: Key val,\n"
    "    U: (Key #read & Boxed #read),\n"
    "    Z, T5: Box[Z] ref](\n"
    "    ok_ref: T1->String ref,\n"
    "    ok_val_ref: T2->Foo ref,\n"
    "    ok_read_val: T3->Foo val,\n"
    "    ok_param_nom: T5->String ref,\n"
    "    ok_box_val: box->(T2->Foo ref),\n"
    "    ok_box_ref: box->(T1->Foo ref),\n"
    "    ok_through: Through[T1->Boxed ref],\n"
    "    ok_outer_sat_inner_unsat: T4->Sub[U->Key ref] ref)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  auto unfold_with_opt = [&](ast_t* t) -> ast_t* {
    pass_opt_t* saved_opt = pass_active_opt_push(&opt);
    ast_t* u = typealias_unfold(t);
    pass_active_opt_pop(saved_opt);
    return u;
  };

  ASSERT_ID(TK_ARROW, type_of("p_disjoint"));
  ast_t* through_unfolded = unfold_with_opt(type_of("p_through"));
  ASSERT_NE((void*)NULL, through_unfolded);
  ASSERT_ID(TK_ARROW, through_unfolded);
  ASSERT_ID(TK_ARROW, ast_child(through_unfolded));
  ast_free_unattached(through_unfolded);
  ast_t* through_tp_unfolded = unfold_with_opt(type_of("p_through_tp"));
  ASSERT_NE((void*)NULL, through_tp_unfolded);
  ASSERT_ID(TK_ARROW, through_tp_unfolded);
  ASSERT_ID(TK_ARROW, ast_child(through_tp_unfolded));
  ast_free_unattached(through_tp_unfolded);
  ast_t* through_arrow_unfolded = unfold_with_opt(type_of("p_through_arrow"));
  ASSERT_NE((void*)NULL, through_arrow_unfolded);
  ASSERT_ID(TK_ARROW, through_arrow_unfolded);
  ASSERT_ID(TK_ARROW, ast_child(through_arrow_unfolded));
  ast_free_unattached(through_arrow_unfolded);
  ASSERT_ID(TK_ARROW, type_of("p_trait"));
  ASSERT_ID(TK_ARROW, type_of("p_mod"));
  ASSERT_ID(TK_ARROW, type_of("p_val_ref"));
  ASSERT_ID(TK_ARROW, type_of("p_read_val"));
  ASSERT_ID(TK_ARROW, type_of("p_read_tag"));
  ASSERT_ID(TK_ARROW, type_of("p_nested_box"));
  ASSERT_ID(TK_ARROW, type_of("p_indet_ref"));
  ASSERT_ID(TK_ARROW, type_of("p_indet_val"));

  ast_t* p_narrow = type_of("p_narrow");
  ASSERT_ID(TK_UNIONTYPE, p_narrow);
  bool saw_arrow = false;
  for(ast_t* m = ast_child(p_narrow); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_ARROW)
      saw_arrow = true;
  }
  ASSERT_TRUE(saw_arrow);

  ASSERT_ID(TK_NOMINAL, type_of("ok_ref"));
  ASSERT_EQ(TK_REF, type_cap(type_of("ok_ref")));

  ASSERT_ID(TK_NOMINAL, type_of("ok_val_ref"));
  ASSERT_EQ(TK_VAL, type_cap(type_of("ok_val_ref")));

  ASSERT_ID(TK_NOMINAL, type_of("ok_read_val"));
  ASSERT_EQ(TK_VAL, type_cap(type_of("ok_read_val")));

  ASSERT_ID(TK_NOMINAL, type_of("ok_param_nom"));
  ASSERT_EQ(TK_REF, type_cap(type_of("ok_param_nom")));

  ASSERT_ID(TK_NOMINAL, type_of("ok_box_val"));
  ASSERT_EQ(TK_VAL, type_cap(type_of("ok_box_val")));

  ASSERT_ID(TK_NOMINAL, type_of("ok_box_ref"));
  ASSERT_EQ(TK_BOX, type_cap(type_of("ok_box_ref")));

  ast_t* ok_through = unfold_with_opt(type_of("ok_through"));
  ASSERT_NE((void*)NULL, ok_through);
  ASSERT_ID(TK_NOMINAL, ok_through);
  ASSERT_EQ(TK_REF, type_cap(ok_through));
  ast_free_unattached(ok_through);

  ast_t* outer_sat = type_of("ok_outer_sat_inner_unsat");
  ASSERT_ID(TK_NOMINAL, outer_sat);
  ASSERT_EQ(TK_VAL, type_cap(outer_sat));
  ast_t* inner_arg = ast_child(ast_childidx(outer_sat, 2));
  ASSERT_ID(TK_ARROW, inner_arg);
}

TEST_F(ViewpointOriginTest, GuardConstraintCapsetUnsatAndUndecidedStatus)
{
  const char* src =
    "class Key\n"
    "class Boxed\n"
    "trait TB\n"
    "class Sat is TB\n"
    "class W[X]\n"
    "interface GrowTwo[X]\n"
    "  fun f(): GrowTwo[W[X]]\n"
    "interface GrowThree[X]\n"
    "  fun f(): GrowThree[W[X]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "primitive P\n"
    "  fun f_unsat[U: (Key val & Boxed val)](u: U) => None\n"
    "  fun f_sat[T: (Sat val & TB val)](t: T) => None\n"
    "  fun f_indet_single[A: (Impl #read & GrowTwo[U8] #read)](a: A) => None\n"
    "  fun f_indet_chain[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val)](\n"
    "    b: B)\n"
    "  =>\n"
    "    None\n"
    "  fun f_cap_undecided_sat[C: ((Impl ref & GrowTwo[U8] ref) | U8 val)](\n"
    "    c: C)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  auto tp_of = [&](const char* param_name) -> ast_t* {
    ast_t* ty = type_of(param_name);
    EXPECT_NE((void*)NULL, ty);
    EXPECT_EQ(TK_TYPEPARAMREF, ast_id(ty));
    return (ast_t*)ast_data(ty);
  };

  ast_t* tp_u = tp_of("u");
  ast_t* tp_t = tp_of("t");
  ast_t* tp_a = tp_of("a");
  ast_t* tp_b = tp_of("b");
  ast_t* tp_c = tp_of("c");

  uint8_t cached = 0;
  EXPECT_TRUE(program_get_typeparam_canon(tp_u, &cached));
  EXPECT_TRUE(program_get_typeparam_canon(tp_t, &cached));
  EXPECT_TRUE(program_get_typeparam_canon(tp_a, &cached));
  EXPECT_TRUE(program_get_typeparam_canon(tp_b, &cached));
  EXPECT_TRUE(program_get_typeparam_canon(tp_c, &cached));

  EXPECT_EQ(GUARD_REL_YES, guard_constraint_capset_unsat(tp_u, &opt));
  EXPECT_EQ(GUARD_REL_NO, guard_constraint_capset_unsat(tp_t, &opt));
  EXPECT_EQ(GUARD_REL_INDETERMINATE, guard_constraint_capset_unsat(tp_a, &opt));
  EXPECT_EQ(GUARD_REL_INDETERMINATE, guard_constraint_capset_unsat(tp_b, &opt));
  EXPECT_EQ(GUARD_REL_NO, guard_constraint_capset_unsat(tp_c, &opt));

  capset_status_t st_u = capset_status_decided();
  capset_status_t st_t = capset_status_decided();
  capset_status_t st_a = capset_status_decided();
  capset_status_t st_b = capset_status_decided();
  capset_status_t st_c = capset_status_decided();
  EXPECT_EQ(CAPSET_NONE,
    guard_constraint_exact_capset(tp_u, &opt, false, &st_u));
  EXPECT_FALSE(st_u.sat_undecided);

  EXPECT_NE(CAPSET_NONE,
    guard_constraint_exact_capset(tp_t, &opt, false, &st_t));
  EXPECT_FALSE(st_t.sat_undecided);

  guard_constraint_exact_capset(tp_a, &opt, false, &st_a);
  EXPECT_TRUE(st_a.sat_undecided);

  guard_constraint_exact_capset(tp_b, &opt, false, &st_b);
  EXPECT_TRUE(st_b.sat_undecided);

  guard_constraint_exact_capset(tp_c, &opt, false, &st_c);
  EXPECT_NE(CAPSET_NONE, st_c.maybe_only);
  EXPECT_FALSE(st_c.sat_undecided);
}

TEST_F(ViewpointOriginTest, ViewpointExtractPreservesUnsatAndUndecidedOrigins)
{
  const char* src =
    "class Key\n"
    "class Boxed\n"
    "trait TB\n"
    "class Sat is TB\n"
    "class Holder\n"
    "class Foo\n"
    "interface I1\n"
    "interface I2\n"
    "class W[X]\n"
    "interface GrowTwo[X]\n"
    "  fun f(): GrowTwo[W[X]]\n"
    "interface GrowThree[X]\n"
    "  fun f(): GrowThree[W[X]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "type AliasIso is Foo iso\n"
    "primitive P\n"
    "  fun unsat_origins[\n"
    "    U1: (Key ref & Boxed ref),\n"
    "    U2: (Key iso & Boxed iso),\n"
    "    U3: (Key trn & Boxed trn),\n"
    "    U4: (Key #read & Boxed #read),\n"
    "    A: (Impl iso & GrowTwo[U8] iso),\n"
    "    B: (A & Impl iso),\n"
    "    T1: (Sat ref & TB ref),\n"
    "    T2: (Sat iso & TB iso),\n"
    "    RIso: Foo iso,\n"
    "    RVal: Foo val,\n"
    "    RTrn: Foo trn,\n"
    "    RRef: Foo ref,\n"
    "    RRead: Foo #read](\n"
    "    u_ref: U1, u_iso: U2, u_trn: U3, b_indet: B,\n"
    "    t_ref: T1, t_iso: T2,\n"
    "    u_arrow_iso: U1->Holder iso,\n"
    "    u_arrow_trn: U1->Holder trn,\n"
    "    u_arrow_ref: U1->Holder ref,\n"
    "    t_arrow_ref: T1->Holder ref,\n"
    "    u_view_l: iso->U2,\n"
    "    u_cap_view: box->U4,\n"
    "    holder_iso: Holder iso,\n"
    "    foo_val: Foo val,\n"
    "    foo_val_eph: Foo val^,\n"
    "    foo_iso_alias: Foo iso!,\n"
    "    tp_iso: RIso,\n"
    "    tp_val: RVal,\n"
    "    tp_val_eph: RVal^,\n"
    "    tp_trn: RTrn,\n"
    "    tp_ref: RRef,\n"
    "    tp_read: RRead,\n"
    "    tp_view: box->RRead,\n"
    "    isect_r: (I1 ref & I2 ref),\n"
    "    union_r: (I1 ref | I2 ref),\n"
    "    f_ref: Foo ref, f_iso: Foo iso, f_trn: Foo trn,\n"
    "    f_tup: (Foo iso, Foo ref),\n"
    "    f_alias: AliasIso,\n"
    "    f_arrow: U1->Foo iso,\n"
    "    f_arrow_trn: U1->Foo trn,\n"
    "    f_arrow_val: U1->Foo val)\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* f_ref = type_of("f_ref");
  ast_t* f_iso = type_of("f_iso");
  ast_t* f_trn = type_of("f_trn");
  ast_t* f_tup = type_of("f_tup");
  ast_t* f_alias = type_of("f_alias");
  ast_t* f_arrow = type_of("f_arrow");

  ast_t* ex_u_ref = viewpoint_extract(type_of("u_ref"), f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_u_ref);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_ref));
  ast_free_unattached(ex_u_ref);

  ast_t* ex_u_ref_iso = viewpoint_extract(type_of("u_ref"), f_iso, &opt);
  ASSERT_NE((void*)NULL, ex_u_ref_iso);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_ref_iso));
  ast_t* up_u_ref_iso = viewpoint_upper(ex_u_ref_iso, &opt);
  ASSERT_NE((void*)NULL, up_u_ref_iso);
  EXPECT_EQ(TK_ISO, type_cap(up_u_ref_iso));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(up_u_ref_iso));
  ast_free_unattached(up_u_ref_iso);
  ast_free_unattached(ex_u_ref_iso);

  ast_t* ex_u_iso = viewpoint_extract(type_of("u_iso"), f_iso, &opt);
  ASSERT_NE((void*)NULL, ex_u_iso);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_iso));
  ast_t* up_u_iso = viewpoint_upper(ex_u_iso, &opt);
  ASSERT_NE((void*)NULL, up_u_iso);
  EXPECT_EQ(TK_ISO, type_cap(up_u_iso));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(up_u_iso));
  ast_free_unattached(up_u_iso);
  ast_free_unattached(ex_u_iso);

  ast_t* ex_u_iso_ref = viewpoint_extract(type_of("u_iso"), f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_u_iso_ref);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_iso_ref));
  ast_t* up_u_iso_ref = viewpoint_upper(ex_u_iso_ref, &opt);
  ASSERT_NE((void*)NULL, up_u_iso_ref);
  EXPECT_EQ(TK_TAG, type_cap(up_u_iso_ref));
  ast_free_unattached(up_u_iso_ref);
  ast_free_unattached(ex_u_iso_ref);

  ast_t* ex_indet_ref = viewpoint_extract(type_of("b_indet"), f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_indet_ref);
  EXPECT_EQ(TK_ARROW, ast_id(ex_indet_ref));
  ast_t* up_indet_ref = viewpoint_upper(ex_indet_ref, &opt);
  ASSERT_NE((void*)NULL, up_indet_ref);
  EXPECT_EQ(TK_TAG, type_cap(up_indet_ref));
  ast_free_unattached(up_indet_ref);
  ast_free_unattached(ex_indet_ref);

  ast_t* ex_u_trn_ref = viewpoint_extract(type_of("u_trn"), f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_u_trn_ref);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_trn_ref));
  ast_t* up_u_trn_ref = viewpoint_upper(ex_u_trn_ref, &opt);
  ASSERT_NE((void*)NULL, up_u_trn_ref);
  EXPECT_EQ(TK_BOX, type_cap(up_u_trn_ref));
  ast_free_unattached(up_u_trn_ref);
  ast_free_unattached(ex_u_trn_ref);

  ast_t* ex_u_trn = viewpoint_extract(type_of("u_trn"), f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_u_trn);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_trn));
  ast_t* up_u_trn = viewpoint_upper(ex_u_trn, &opt);
  ASSERT_NE((void*)NULL, up_u_trn);
  EXPECT_EQ(TK_VAL, type_cap(up_u_trn));
  ast_free_unattached(up_u_trn);
  ast_free_unattached(ex_u_trn);

  ast_t* ex_indet = viewpoint_extract(type_of("b_indet"), f_iso, &opt);
  ASSERT_NE((void*)NULL, ex_indet);
  EXPECT_EQ(TK_ARROW, ast_id(ex_indet));
  ast_free_unattached(ex_indet);

  ast_t* ex_arr_iso = viewpoint_extract(type_of("u_arrow_iso"), f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_arr_iso);
  EXPECT_EQ(TK_ARROW, ast_id(ex_arr_iso));
  ast_t* up_arr_iso = viewpoint_upper(ex_arr_iso, &opt);
  ASSERT_NE((void*)NULL, up_arr_iso);
  EXPECT_EQ(TK_VAL, type_cap(up_arr_iso));
  ast_free_unattached(up_arr_iso);
  ast_free_unattached(ex_arr_iso);

  ast_t* ex_arr_trn = viewpoint_extract(type_of("u_arrow_trn"), f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_arr_trn);
  EXPECT_EQ(TK_ARROW, ast_id(ex_arr_trn));
  ast_t* up_arr_trn = viewpoint_upper(ex_arr_trn, &opt);
  ASSERT_NE((void*)NULL, up_arr_trn);
  EXPECT_EQ(TK_VAL, type_cap(up_arr_trn));
  ast_free_unattached(up_arr_trn);
  ast_free_unattached(ex_arr_trn);

  ast_t* ex_u_arr_ref = viewpoint_extract(type_of("u_arrow_ref"), f_iso, &opt);
  ASSERT_NE((void*)NULL, ex_u_arr_ref);
  EXPECT_EQ(TK_ARROW, ast_id(ex_u_arr_ref));
  ast_free_unattached(ex_u_arr_ref);

  ast_t* ex_t_arr_ref = viewpoint_extract(type_of("t_arrow_ref"), f_iso, &opt);
  ASSERT_NE((void*)NULL, ex_t_arr_ref);
  EXPECT_EQ(TK_NOMINAL, ast_id(ex_t_arr_ref));
  EXPECT_EQ(TK_ISO, type_cap(ex_t_arr_ref));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ex_t_arr_ref));
  ast_free_unattached(ex_t_arr_ref);

  ast_t* u_arrow_iso = type_of("u_arrow_iso");
  ast_t* u_arrow_trn = type_of("u_arrow_trn");
  ast_t* holder_iso = type_of("holder_iso");

  ast_t* u_union_iso = ast_from(u_arrow_iso, TK_UNIONTYPE);
  ast_append(u_union_iso, ast_dup(u_arrow_iso));
  ast_append(u_union_iso, ast_dup(holder_iso));
  ast_t* ex_union_iso = viewpoint_extract(u_union_iso, f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_union_iso);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(ex_union_iso));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_union_iso, false, NULL,
    &opt));
  ast_t* ex_union_iso_first = ast_child(ex_union_iso);
  ASSERT_ID(TK_ARROW, ex_union_iso_first);
  ast_t* up_union_iso = viewpoint_upper(ex_union_iso_first, &opt);
  ASSERT_NE((void*)NULL, up_union_iso);
  EXPECT_EQ(TK_VAL, type_cap(up_union_iso));
  ast_free_unattached(up_union_iso);
  ast_free_unattached(ex_union_iso);

  ast_t* ex_union_flat = viewpoint_extract(u_union_iso, type_of("union_r"),
    &opt);
  ASSERT_NE((void*)NULL, ex_union_flat);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(ex_union_flat));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_union_flat, false, NULL,
    &opt));
  for(ast_t* m = ast_child(ex_union_flat); m != NULL; m = ast_sibling(m))
    EXPECT_NE(TK_UNIONTYPE, ast_id(m));
  ast_free_unattached(ex_union_flat);
  ast_free_unattached(u_union_iso);

  ast_t* u_union_mix = ast_from(u_arrow_trn, TK_UNIONTYPE);
  ast_append(u_union_mix, ast_dup(u_arrow_trn));
  ast_append(u_union_mix, ast_dup(holder_iso));
  ast_t* ex_union_mix = viewpoint_extract(u_union_mix, f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_union_mix);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(ex_union_mix));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_union_mix, false, NULL,
    &opt));
  ast_t* ex_union_mix_first = ast_child(ex_union_mix);
  ASSERT_ID(TK_ARROW, ex_union_mix_first);
  ast_t* up_union_mix = viewpoint_upper(ex_union_mix_first, &opt);
  ASSERT_NE((void*)NULL, up_union_mix);
  EXPECT_EQ(TK_VAL, type_cap(up_union_mix));
  ast_free_unattached(up_union_mix);
  ast_free_unattached(ex_union_mix);

  ast_t* ex_union_mix_ref = viewpoint_extract(u_union_mix, f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_union_mix_ref);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(ex_union_mix_ref));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_union_mix_ref, false, NULL,
    &opt));
  ast_free_unattached(ex_union_mix_ref);
  ast_free_unattached(u_union_mix);

  ast_t* u_isect_iso = ast_from(u_arrow_iso, TK_ISECTTYPE);
  ast_append(u_isect_iso, ast_dup(u_arrow_iso));
  ast_append(u_isect_iso, ast_dup(holder_iso));
  ast_t* ex_isect = viewpoint_extract(u_isect_iso, f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_isect);
  EXPECT_EQ(TK_ISECTTYPE, ast_id(ex_isect));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_isect, false, NULL, &opt));
  ast_t* ex_isect_first = ast_child(ex_isect);
  ASSERT_ID(TK_ARROW, ex_isect_first);
  ast_t* up_isect = viewpoint_upper(ex_isect_first, &opt);
  ASSERT_NE((void*)NULL, up_isect);
  EXPECT_EQ(TK_VAL, type_cap(up_isect));
  ast_free_unattached(up_isect);
  ast_free_unattached(ex_isect);

  ast_t* ex_isect_flat = viewpoint_extract(u_isect_iso, type_of("isect_r"),
    &opt);
  ASSERT_NE((void*)NULL, ex_isect_flat);
  EXPECT_EQ(TK_ISECTTYPE, ast_id(ex_isect_flat));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_isect_flat, false, NULL,
    &opt));
  for(ast_t* m = ast_child(ex_isect_flat); m != NULL; m = ast_sibling(m))
    EXPECT_NE(TK_ISECTTYPE, ast_id(m));
  ast_free_unattached(ex_isect_flat);
  ast_free_unattached(u_isect_iso);

  ast_t* ex_val = viewpoint_extract(type_of("foo_val"), f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_val);
  EXPECT_EQ(TK_NOMINAL, ast_id(ex_val));
  EXPECT_EQ(TK_VAL, type_cap(ex_val));
  ast_free_unattached(ex_val);

  ast_t* ex_tup = viewpoint_extract(type_of("u_iso"), f_tup, &opt);
  ASSERT_NE((void*)NULL, ex_tup);
  ASSERT_ID(TK_TUPLETYPE, ex_tup);
  EXPECT_EQ(TK_ARROW, ast_id(ast_child(ex_tup)));
  EXPECT_EQ(TK_ARROW, ast_id(ast_sibling(ast_child(ex_tup))));
  ast_free_unattached(ex_tup);

  ast_t* ex_alias = viewpoint_extract(type_of("u_iso"), f_alias, &opt);
  ASSERT_NE((void*)NULL, ex_alias);
  EXPECT_EQ(TK_ARROW, ast_id(ex_alias));
  ast_free_unattached(ex_alias);

  ast_t* ex_arrow = viewpoint_extract(type_of("u_iso"), f_arrow, &opt);
  ASSERT_NE((void*)NULL, ex_arrow);
  ASSERT_ID(TK_ARROW, ex_arrow);
  EXPECT_TRUE(type_same_tree(ast_child(ex_arrow), type_of("u_iso")));
  ast_free_unattached(ex_arrow);

  ast_t* ex_u_val = viewpoint_extract(type_of("u_iso"), type_of("foo_val"),
    &opt);
  ASSERT_NE((void*)NULL, ex_u_val);
  ASSERT_ID(TK_ARROW, ex_u_val);
  EXPECT_TRUE(type_same_tree(ast_child(ex_u_val), type_of("u_iso")));
  ast_t* up_u_val = viewpoint_upper(ex_u_val, &opt);
  ASSERT_NE((void*)NULL, up_u_val);
  EXPECT_EQ(TK_VAL, type_cap(up_u_val));
  EXPECT_EQ(TK_NONE, type_eph(up_u_val));
  ast_free_unattached(up_u_val);
  ast_free_unattached(ex_u_val);

  ast_t* ex_u_val_eph = viewpoint_extract(type_of("u_iso"),
    type_of("foo_val_eph"), &opt);
  ASSERT_NE((void*)NULL, ex_u_val_eph);
  ASSERT_ID(TK_ARROW, ex_u_val_eph);
  EXPECT_TRUE(type_same_tree(ast_child(ex_u_val_eph), type_of("u_iso")));
  ast_t* up_u_val_eph = viewpoint_upper(ex_u_val_eph, &opt);
  ASSERT_NE((void*)NULL, up_u_val_eph);
  EXPECT_EQ(TK_VAL, type_cap(up_u_val_eph));
  EXPECT_EQ(TK_NONE, type_eph(up_u_val_eph));
  ast_free_unattached(up_u_val_eph);
  ast_free_unattached(ex_u_val_eph);

  ast_t* ex_u_iso_alias = viewpoint_extract(type_of("u_iso"),
    type_of("foo_iso_alias"), &opt);
  ASSERT_NE((void*)NULL, ex_u_iso_alias);
  ASSERT_ID(TK_ARROW, ex_u_iso_alias);
  EXPECT_TRUE(type_same_tree(ast_child(ex_u_iso_alias), type_of("u_iso")));
  ast_t* up_u_iso_alias = viewpoint_upper(ex_u_iso_alias, &opt);
  ASSERT_NE((void*)NULL, up_u_iso_alias);
  EXPECT_EQ(TK_TAG, type_cap(up_u_iso_alias));
  ast_free_unattached(up_u_iso_alias);
  ast_free_unattached(ex_u_iso_alias);

  ast_t* ex_t_ref = viewpoint_extract(type_of("t_ref"), f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_t_ref);
  EXPECT_EQ(TK_NOMINAL, ast_id(ex_t_ref));
  EXPECT_EQ(TK_REF, type_cap(ex_t_ref));
  ast_free_unattached(ex_t_ref);

  ast_t* ex_t_iso = viewpoint_extract(type_of("t_iso"), f_iso, &opt);
  ASSERT_NE((void*)NULL, ex_t_iso);
  EXPECT_EQ(TK_NOMINAL, ast_id(ex_t_iso));
  EXPECT_EQ(TK_ISO, type_cap(ex_t_iso));
  EXPECT_EQ(TK_EPHEMERAL, type_eph(ex_t_iso));
  ast_free_unattached(ex_t_iso);

  struct tp_extract_case_t
  {
    const char* name;
    token_id cap;
    token_id eph;
  };

  const tp_extract_case_t tp_cases[] = {
    {"tp_iso", TK_ISO, TK_EPHEMERAL},
    {"tp_val", TK_VAL, TK_NONE},
    {"tp_val_eph", TK_VAL, TK_NONE},
    {"tp_trn", TK_VAL, TK_NONE},
    {"tp_ref", TK_TAG, TK_NONE},
    {"tp_read", TK_TAG, TK_NONE},
    {"tp_view", TK_TAG, TK_NONE},
  };

  for(const auto& c : tp_cases)
  {
    SCOPED_TRACE(c.name);
    ast_t* ex = viewpoint_extract(type_of("u_iso"), type_of(c.name), &opt);
    ASSERT_NE((void*)NULL, ex);
    EXPECT_EQ(TK_ARROW, ast_id(ex));
    EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex, false, NULL, &opt));
    ast_t* up = viewpoint_upper(ex, &opt);
    ASSERT_NE((void*)NULL, up);
    EXPECT_EQ(c.cap, type_cap(up));
    EXPECT_EQ(c.eph, type_eph(up));
    ast_free_unattached(up);
    ast_free_unattached(ex);
  }

  ast_t* u_cap_view = viewpoint_upper(type_of("u_cap_view"), &opt);
  ASSERT_NE((void*)NULL, u_cap_view);
  ASSERT_ID(TK_TYPEPARAMREF, u_cap_view);
  EXPECT_TRUE(cap_series_ends_in_view(u_cap_view));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(u_cap_view, false, NULL, &opt));

  // Exercise viewpoint_extract with cap_series_ends_in_view on l_type and
  // r_type, plus TK_ARROW right-side trn and val cases.
  ast_t* ex_l_cap_view = viewpoint_extract(u_cap_view, f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_l_cap_view);
  EXPECT_EQ(TK_ARROW, ast_id(ex_l_cap_view));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_l_cap_view, false, NULL,
    &opt));
  ast_free_unattached(ex_l_cap_view);

  ast_t* r_cap_view = viewpoint_upper(type_of("tp_view"), &opt);
  ASSERT_NE((void*)NULL, r_cap_view);
  ASSERT_ID(TK_TYPEPARAMREF, r_cap_view);
  EXPECT_TRUE(cap_series_ends_in_view(r_cap_view));
  ast_t* ex_r_cap_view = viewpoint_extract(type_of("u_iso"), r_cap_view, &opt);
  ASSERT_NE((void*)NULL, ex_r_cap_view);
  EXPECT_EQ(TK_ARROW, ast_id(ex_r_cap_view));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_r_cap_view, false, NULL,
    &opt));
  ast_t* up_r_cap_view = viewpoint_upper(ex_r_cap_view, &opt);
  ASSERT_NE((void*)NULL, up_r_cap_view);
  EXPECT_EQ(TK_TAG, type_cap(up_r_cap_view));
  ast_free_unattached(up_r_cap_view);
  ast_free_unattached(ex_r_cap_view);
  ast_free_unattached(r_cap_view);
  ast_free_unattached(u_cap_view);

  for(const char* arr_name : {"f_arrow_trn", "f_arrow_val"})
  {
    SCOPED_TRACE(arr_name);
    ast_t* ex = viewpoint_extract(type_of("u_iso"), type_of(arr_name), &opt);
    ASSERT_NE((void*)NULL, ex);
    ASSERT_ID(TK_ARROW, ex);
    ast_t* up = viewpoint_upper(ex, &opt);
    ASSERT_NE((void*)NULL, up);
    EXPECT_EQ(TK_VAL, type_cap(up));
    ast_free_unattached(up);
    ast_free_unattached(ex);
  }

  ast_t* u_view_l = type_of("u_view_l");
  ast_t* ex_l_view = viewpoint_extract(u_view_l, f_ref, &opt);
  ASSERT_NE((void*)NULL, ex_l_view);
  EXPECT_EQ(TK_ARROW, ast_id(ex_l_view));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_l_view, false, NULL, &opt));
  ast_t* up_l_view = viewpoint_upper(ex_l_view, &opt);
  ASSERT_NE((void*)NULL, up_l_view);
  EXPECT_EQ(TK_TAG, type_cap(up_l_view));
  ast_free_unattached(up_l_view);
  ast_free_unattached(ex_l_view);

  ast_t* ex_l_view_trn = viewpoint_extract(u_view_l, f_trn, &opt);
  ASSERT_NE((void*)NULL, ex_l_view_trn);
  EXPECT_EQ(TK_ARROW, ast_id(ex_l_view_trn));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ex_l_view_trn, false, NULL,
    &opt));
  ast_t* up_l_view_trn = viewpoint_upper(ex_l_view_trn, &opt);
  ASSERT_NE((void*)NULL, up_l_view_trn);
  EXPECT_EQ(TK_VAL, type_cap(up_l_view_trn));
  ast_free_unattached(up_l_view_trn);
  ast_free_unattached(ex_l_view_trn);
}

TEST_F(ViewpointOriginTest,
  ConcreteNominalOriginTypeArgAndIsectAndTopOriginPromotion)
{
  const char* src =
    "class Key\n"
    "class Boxed\n"
    "trait TB\n"
    "class Sat is TB\n"
    "class Box[X]\n"
    "class Rec\n"
    "class Bar\n"
    "class Foo\n"
    "type EphBox[X] is Box[X] iso^\n"
    "type EphTuple[L: #any*] is L->(Foo ref, Foo ref)\n"
    "primitive P\n"
    "  fun concrete_nom[T: (Sat val & TB val), U: (Key val & Boxed val)](\n"
    "    p_sat: EphTuple[EphBox[T]],\n"
    "    p_unsat: EphTuple[EphBox[U]])\n"
    "  =>\n"
    "    None\n"
    "  fun isect_and_promo[T: (Sat val & TB val), U: (Key val & Boxed val)](\n"
    "    u_any: U->Any ref,\n"
    "    t_any: T->Any ref,\n"
    "    foo_val: Foo val,\n"
    "    lam_u: {(): U->Foo ref} val,\n"
    "    lam_param: {(U->Foo ref)} val,\n"
    "    lam_tp: {[Y: Box[U->Foo ref] val]()} val,\n"
    "    lam_tp_default: {[Y: Any #any = U->Foo ref]()} val,\n"
    "    any_val: Any val,\n"
    "    hoisted: Box[(T->(Rec | U8) | String)],\n"
    "    nom_then_top: (Box[U->Bar ref] val, U->Foo ref),\n"
    "    nom_only: (Box[U->Bar ref] val, Any val),\n"
    "    u_none: (U->Foo ref | None),\n"
    "    f_none: (Foo val | None),\n"
    "    u_tup_none: ((U->Foo ref, U8) | None),\n"
    "    f_tup_none: ((Foo val, U8) | None),\n"
    "    lam_def_none: ({[Y: Any #any]()} val | None),\n"
    "    lam_def_u: ({[Y: Any #any = U->Foo ref]()} val | None))\n"
    "  =>\n"
    "    None\n"
    "  fun join_fixed[T: Box[Foo val] val, S: (Sat val & TB val),\n"
    "    U: (Key val & Boxed val)](\n"
    "    a_u: Box[U->Foo ref] val,\n"
    "    a_s: Box[S->Foo ref] val,\n"
    "    b_t: T)\n"
    "  =>\n"
    "    iftype T <: Box[Foo val] val then\n"
    "      let u_box: Box[U->Foo ref] val = a_u\n"
    "      let s_box: Box[S->Foo ref] val = a_s\n"
    "      let t_box: T = b_t\n"
    "      let u_tup: (Box[U->Foo ref] val, U8) = (a_u, 1)\n"
    "      let t_tup: (T, U8) = (b_t, 1)\n"
    "    end\n";

  TEST_COMPILE(src);

  for(const char* name : {"p_sat", "p_unsat"})
  {
    SCOPED_TRACE(name);
    pass_opt_t* saved_opt = pass_active_opt_push(&opt);
    ast_t* unfolded = typealias_unfold(type_of(name));
    pass_active_opt_pop(saved_opt);
    ASSERT_NE((void*)NULL, unfolded);
    ASSERT_ID(TK_TUPLETYPE, unfolded);
    ast_t* e0 = ast_child(unfolded);
    ast_t* e1 = ast_sibling(e0);
    EXPECT_EQ(TK_NOMINAL, ast_id(e0));
    EXPECT_EQ(TK_VAL, type_cap(e0));
    EXPECT_EQ(TK_NOMINAL, ast_id(e1));
    EXPECT_EQ(TK_VAL, type_cap(e1));
    ast_free_unattached(unfolded);
  }

  ast_t* u_any = type_of("u_any");
  ast_t* t_any = type_of("t_any");
  ast_t* foo_val = type_of("foo_val");
  EXPECT_FALSE(typeexpr_drops_member(TK_ISECTTYPE, u_any, foo_val, &opt));
  ast_t* isect_u = type_isect(&opt, u_any, foo_val);
  ASSERT_NE((void*)NULL, isect_u);
  EXPECT_EQ(TK_ISECTTYPE, ast_id(isect_u));
  ast_free_unattached(isect_u);

  EXPECT_TRUE(typeexpr_drops_member(TK_ISECTTYPE, t_any, foo_val, &opt));
  ast_t* isect_t = type_isect(&opt, t_any, foo_val);
  ASSERT_NE((void*)NULL, isect_t);
  EXPECT_EQ(TK_NOMINAL, ast_id(isect_t));
  if((isect_t != t_any) && (isect_t != foo_val))
    ast_free_unattached(isect_t);

  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("nom_then_top"), type_of("nom_only"), &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("lam_u"), type_of("any_val"), &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("lam_param"), type_of("any_val"), &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("lam_tp"), type_of("any_val"), &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("lam_tp_default"), type_of("any_val"), &opt));

  ast_t* hoisted = type_of("hoisted");
  ASSERT_ID(TK_NOMINAL, hoisted);
  ast_t* hoisted_arg = ast_child(ast_childidx(hoisted, 2));
  ASSERT_ID(TK_UNIONTYPE, hoisted_arg);
  EXPECT_EQ(3u, ast_childcount(hoisted_arg));
  for(ast_t* m = ast_child(hoisted_arg); m != NULL; m = ast_sibling(m))
    EXPECT_NE(TK_UNIONTYPE, ast_id(m));

  ast_t* joined_u = type_join(&opt, TK_UNIONTYPE, false,
    type_of("t_box"), type_of("u_box"));
  ASSERT_NE((void*)NULL, joined_u);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(joined_u));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(joined_u, true, NULL, &opt));
  ast_free_unattached(joined_u);

  ast_t* joined_u_rev = type_join(&opt, TK_UNIONTYPE, false,
    type_of("u_box"), type_of("t_box"));
  ASSERT_NE((void*)NULL, joined_u_rev);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(joined_u_rev));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(joined_u_rev, true, NULL,
    &opt));
  ast_free_unattached(joined_u_rev);

  ast_t* joined_s = type_join(&opt, TK_UNIONTYPE, false,
    type_of("t_box"), type_of("s_box"));
  ASSERT_NE((void*)NULL, joined_s);
  EXPECT_EQ(TK_TYPEPARAMREF, ast_id(joined_s));
  ast_free_unattached(joined_s);

  ast_t* joined_tup = type_join(&opt, TK_UNIONTYPE, false,
    type_of("t_tup"), type_of("u_tup"));
  ASSERT_NE((void*)NULL, joined_tup);
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(joined_tup, true, NULL, &opt));
  ast_free_unattached(joined_tup);

  ast_t* joined_isect = type_join(&opt, TK_ISECTTYPE, false,
    type_of("f_none"), type_of("u_none"));
  ASSERT_NE((void*)NULL, joined_isect);
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(joined_isect, true, NULL,
    &opt));
  ast_free_unattached(joined_isect);

  ast_t* joined_tup_isect = type_join(&opt, TK_ISECTTYPE, false,
    type_of("f_tup_none"), type_of("u_tup_none"));
  ASSERT_NE((void*)NULL, joined_tup_isect);
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(joined_tup_isect, true, NULL,
    &opt));
  ast_free_unattached(joined_tup_isect);

  ast_t* joined_lam_isect = type_join(&opt, TK_ISECTTYPE, false,
    type_of("lam_def_none"), type_of("lam_def_u"));
  ASSERT_NE((void*)NULL, joined_lam_isect);
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(joined_lam_isect, true, NULL,
    &opt));
  ast_free_unattached(joined_lam_isect);

  ast_t* joined_lam_isect_rev = type_join(&opt, TK_ISECTTYPE, false,
    type_of("lam_def_u"), type_of("lam_def_none"));
  ASSERT_NE((void*)NULL, joined_lam_isect_rev);
  EXPECT_TRUE(
    viewpoint_type_has_declared_unsat(joined_lam_isect_rev, true, NULL, &opt));
  ast_free_unattached(joined_lam_isect_rev);
}

TEST_F(ViewpointOriginTest, DeferredEmbedViewpointOrigin)
{
  const char* ok_src =
    "trait TB\n"
    "class A is TB\n"
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "type ViewFoo[X: A #read] is X->Foo ref\n"
    "class EmbedSimple[X, T: Box[X] ref]\n"
    "  embed f: T->Foo ref = Foo\n"
    "class EmbedIsect[T: (A val & TB val)]\n"
    "  embed f: T->Foo ref = Foo\n"
    "class EmbedAlias[T: (A val & TB val)]\n"
    "  embed f: ViewFoo[T] = Foo\n"
    "class EmbedSelfCtor[T: (A val & TB val)]\n"
    "  embed f: T->Foo ref = f.create()\n"
    "class EmbedAliasSelfCtor[T: (A val & TB val)]\n"
    "  embed f: ViewFoo[T] = f.create()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    EmbedIsect[A val]\n"
    "    EmbedAlias[A val]\n"
    "    EmbedSelfCtor[A val]\n"
    "    EmbedAliasSelfCtor[A val]\n";

  DO(test_compile(ok_src, "ir"));

  struct embed_err_t
  {
    const char* src;
    const char* err;
  };

  const embed_err_t bad_cases[] = {
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "class C[U: (Key val & Boxed val)]\n"
      "  embed f: U->Foo ref = Foo\n",
      "embedded fields must be classes or structs"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "type ViewFoo[X: Key #read] is X->Foo ref\n"
      "class C[U: (Key val & Boxed val)]\n"
      "  embed f: ViewFoo[U] = Foo\n",
      "embedded fields must be classes or structs"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Foo\n"
      "class C[T: (A val & TB val)]\n"
      "  embed f: T->Foo tag = Foo\n",
      "embedded fields cannot be tag"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Foo\n"
      "type ViewTag[X: A #read] is X->Foo tag\n"
      "class C[T: (A val & TB val)]\n"
      "  embed f: ViewTag[T] = Foo\n",
      "embedded fields cannot be tag"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class C[T: (A val & TB val)]\n"
      "  embed f: T->TB ref = A\n",
      "embedded fields must be classes or structs"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Rec[T: (A val & TB val)]\n"
      "  embed f: T->Rec[T] ref = Rec[T]\n",
      "embedded fields can't be recursive"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "type ViewRec[X: A #read, Y: (A val & TB val)] is X->RecAlias[Y] ref\n"
      "class RecAlias[T: (A val & TB val)]\n"
      "  embed f: ViewRec[T, T] = RecAlias[T]\n",
      "embedded fields can't be recursive"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "type ViewRec[X: A #read, Y: (A val & TB val)] is X->RecNested[Y] ref\n"
      "class RecNested[T: (A val & TB val)]\n"
      "  embed f: T->ViewRec[T, T] = RecNested[T]\n",
      "embedded fields can't be recursive"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Foo\n"
      "class Bad[X: U8]\n"
      "type Wrap[L: Any #read] is L->Foo val\n"
      "class C[T: (A val & TB val)]\n"
      "  embed f: Wrap[T->Bad[String] ref] = Foo\n",
      "type argument is outside its constraint"
    },
  };

  for(const auto& c : bad_cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }
}

TEST_F(ViewpointOriginTest, DeferredNoneReturnAndConstructorRef)
{
  const char* ok_src =
    "trait TB\n"
    "class A is TB\n"
    "class Box[X]\n"
    "class Foo\n"
    "  new ref create() => None\n"
    "class FooVal\n"
    "  new val create() => None\n"
    "type AliasFoo is Foo ref\n"
    "type AliasFoo2 is AliasFoo\n"
    "type Id[X] is X\n"
    "type ViewFoo[X: A #read] is X->FooVal ref\n"
    "type ViewNone[X: A #read] is X->None\n"
    "type AliasNone is None\n"
    "type ViewNoneInner[X: A #read] is X->None\n"
    "trait TNone[X: (A val & TB val)]\n"
    "  fun f(): X->None =>\n"
    "    let y: U32 = 1\n"
    "trait TAliasNone[X: (A val & TB val)]\n"
    "  fun f(): X->AliasNone =>\n"
    "    let y: U32 = 1\n"
    "trait TNestedAliasNone[X: (A val & TB val)]\n"
    "  fun f(): X->ViewNoneInner[X] =>\n"
    "    let y: U32 = 1\n"
    "trait TNoneAlias[X: (A val & TB val)]\n"
    "  fun f(): ViewNone[X] =>\n"
    "    let y: U32 = 1\n"
    "trait TNoneId[X: (A val & TB val)]\n"
    "  fun f(): Id[X->None] =>\n"
    "    let y: U32 = 1\n"
    "trait TLeftBase[L: A #read]\n"
    "  fun f(x: L->Foo ref): L->Foo ref => x\n"
    "trait TOuterNone[L: Foo #read]\n"
    "  fun f(): L->None =>\n"
    "    let y: U32 = 1\n"
    "trait TOuterNoneA[L: A #read]\n"
    "  fun f(): L->None =>\n"
    "    let y: U32 = 1\n"
    "trait TArrowYErr[X: (A val & TB val), Y]\n"
    "  fun f(): X->Y ? => error\n"
    "class ImplNone is TNone[A val]\n"
    "class ImplGeneric[Y: (A val & TB val)] is TNone[Y]\n"
    "class ImplGenericSimple[Y: A val] is TNone[Y]\n"
    "class ImplNoneAlias is TNoneAlias[A val]\n"
    "class ImplAliasNone is TAliasNone[A val]\n"
    "class ImplNestedAliasNone is TNestedAliasNone[A val]\n"
    "class ImplNoneId is TNoneId[A val]\n"
    "trait TNoneIdGroup[T: (A val & TB val), X: Any #any]\n"
    "  fun f(): Id[T->None] =>\n"
    "    let y: U8 = 1\n"
    "  fun f(): Id[T->None] iftype X <: U8 =>\n"
    "    let y: U8 = 2\n"
    "class ImplNoneIdGroup is TNoneIdGroup[A val, U8]\n"
    "class ImplLeft[T: (A ref & TB ref), X: A #read] is TLeftBase[T->X]\n"
    "class COuterNone[B: (A val & TB val)] is TOuterNone[B->Foo ref]\n"
    "class COuterSimple[B: (A ref & TB ref), X: A val] is TOuterNoneA[B->X]\n"
    "class CArrowYErr is TArrowYErr[A val, None]\n"
    "trait TrThis[X]\n"
    "  fun box f(x: this->X): this->X => x\n"
    "class CTrThis is TrThis[None]\n"
    "class C[T: (A val & TB val)]\n"
    "  let fld: T->FooVal ref = fld.create()\n"
    "  let fld_alias: ViewFoo[T] = fld_alias.create()\n"
    "  fun box f_this_t(): this->T->None =>\n"
    "    let y: U8 = 1\n"
    "  fun box f_t_this(): T->this->None =>\n"
    "    let y: U8 = 1\n"
    "  fun box local_ctor() =>\n"
    "    let x: T->FooVal ref = x.create()\n"
    "    let z: ViewFoo[T] = z.create()\n"
    "    let w: this->T->FooVal val = w.create()\n"
    "    let q: T->this->FooVal val = q.create()\n"
    "class CRef[T: (A ref & TB ref)]\n"
    "  fun box local_alias_ctor() =>\n"
    "    let x: T->AliasFoo = x.create()\n"
    "    let y: T->AliasFoo2 = y.create()\n"
    "primitive P\n"
    "  fun f_none_param[X, T: Box[X] ref](): T->None =>\n"
    "    let y: U8 = 1\n"
    "  fun f_none_isect[T: (A val & TB val)](): T->None =>\n"
    "    let y: U8 = 1\n"
    "  fun f_none_alias[T: (A val & TB val)](): ViewNone[T] =>\n"
    "    let y: U8 = 1\n"
    "  fun f_none_id[T: (A val & TB val)](): Id[T->None] =>\n"
    "    let y: U8 = 1\n"
    "  fun local_prim_this_ctor[T: (A ref & TB ref)]() =>\n"
    "    let x: this->T->FooVal val = x.create()\n"
    "  fun f_this_t[T: (A val & TB val)](): this->T->None =>\n"
    "    let y: U8 = 1\n"
    "  fun f_t_this[T: (A val & TB val)](): T->this->None =>\n"
    "    let y: U8 = 1\n"
    "  fun f_guarded[T: (A val & TB val), X](): T->None =>\n"
    "    let y: U8 = 1\n"
    "  fun f_guarded[T: (A val & TB val), X](): T->None iftype X <: U8 =>\n"
    "    let y: U8 = 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    CTrThis.f(None)\n"
    "    ImplNone.f()\n"
    "    ImplGeneric[A val].f()\n"
    "    ImplGenericSimple[A val].f()\n"
    "    ImplNoneAlias.f()\n"
    "    ImplAliasNone.f()\n"
    "    ImplNestedAliasNone.f()\n"
    "    ImplNoneId.f()\n"
    "    ImplNoneIdGroup.f()\n"
    "    ImplLeft[A ref, A val].f(Foo)\n"
    "    COuterNone[A val].f()\n"
    "    COuterSimple[A ref, A val].f()\n"
    "    try CArrowYErr.f()? end\n"
    "    C[A val].local_ctor()\n"
    "    CRef[A ref].local_alias_ctor()\n"
    "    P.local_prim_this_ctor[A ref]()\n";

  DO(test_compile(ok_src, "ir"));

  struct err_case_t
  {
    const char* src;
    const char* err;
  };

  const err_case_t bad_cases[] = {
    {
      "class Key\n"
      "class Boxed\n"
      "trait TNoneU[U: (Key val & Boxed val)]\n"
      "  fun f(): U->None =>\n"
      "    let y: U32 = 1\n"
      "class BadImplNoneU[U: (Key val & Boxed val)] is TNoneU[U]\n",
      "the left side is undefined but its value is used"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "type ViewNone[L: Any #read] is L->None\n"
      "trait TViewNoneU[U: (Key val & Boxed val)]\n"
      "  fun f(): ViewNone[U] =>\n"
      "    let y: U32 = 1\n"
      "class BadImplViewNoneU[U: (Key val & Boxed val)] is TViewNoneU[U]\n",
      "the left side is undefined but its value is used"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "primitive P\n"
      "  fun f[U: (Key val & Boxed val)](): U->None =>\n"
      "    let y: U8 = 1\n",
      "the left side is undefined but its value is used"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "type Id[X] is X\n"
      "primitive P\n"
      "  fun f[U: (Key val & Boxed val)](): Id[U->None] =>\n"
      "    let y: U8 = 1\n",
      "the left side is undefined but its value is used"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class C\n"
      "  fun box f[U: (Key val & Boxed val)](): this->U->None =>\n"
      "    let y: U8 = 1\n",
      "the left side is undefined but its value is used"
    },
    {
      "trait TParam[X]\n"
      "  fun f(): X =>\n"
      "    let y: U32 = 1\n"
      "class ImplParam is TParam[None]\n",
      "function body isn't the result type"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "trait TArrowY[X: (A val & TB val), Y]\n"
      "  fun f(): X->Y =>\n"
      "    let y: U32 = 1\n"
      "class CArrowY is TArrowY[A val, None]\n",
      "function body isn't the result type"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Bad[X: U8]\n"
      "type WrapNone[L: Any #read] is L->None\n"
      "primitive P\n"
      "  fun f[T: (A val & TB val)](): WrapNone[T->Bad[String] ref] =>\n"
      "    let y: U8 = 1\n",
      "type argument is outside its constraint"
    },
    {
      "class Key\n"
      "class Boxed\n"
      "class Foo\n"
      "  new val create() => None\n"
      "primitive P\n"
      "  fun f[U: (Key val & Boxed val)]() =>\n"
      "    let x: U->Foo ref = x.create()\n",
      "can't use 'x' inside its own initialiser"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Foo\n"
      "  new val create() => None\n"
      "primitive P\n"
      "  fun f[T: (A val & TB val)]() =>\n"
      "    let x: T->Foo ref = (x).create()\n",
      "can't use 'x' inside its own initialiser"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Foo\n"
      "  new val create() => None\n"
      "type ViewFoo[X: A #read] is X->Foo ref\n"
      "primitive P\n"
      "  fun f[T: (A val & TB val)]() =>\n"
      "    let z: ViewFoo[T] = (z).create()\n",
      "can't use 'z' inside its own initialiser"
    },
    {
      "trait TB\n"
      "class A is TB\n"
      "class Foo\n"
      "  new val create() => None\n"
      "primitive P\n"
      "  fun f[T: (A val & TB val)]() =>\n"
      "    let x: T->Foo ref = (if true then let x: U8 = 1 end; x.create())\n",
      "when a nested scope redeclares it"
    },
  };

  for(const auto& c : bad_cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, c.err);
  }
}

TEST_F(ViewpointOriginTest, InferenceFieldStandsForAndMemoBypass)
{
  const char* ok_src =
    "trait TB\n"
    "class A is TB\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo is TB\n"
    "class Box[X]\n"
    "interface val HasFoo\n"
    "  fun get(): Foo val\n"
    "class ImplHas[X: Any #share]\n"
    "  let _x: X\n"
    "  new val create(x: X) => _x = x\n"
    "  fun get(): X => _x\n"
    "class K[X]\n"
    "  let fld: X\n"
    "  new ref create(x: X) => fld = consume x\n"
    "type ViewFoo[X: A #read] is X->Foo ref\n"
    "type Pair[X: A #read, Y: HasFoo #read] is (Y->Foo ref, ViewFoo[X])\n"
    "type BothIsect[X] is (X & X)\n"
    "type UnsatLam is {[M: (Key val & Boxed val)](M->Foo ref): None} val\n"
    "trait MemoBase\n"
    "  fun memo_sig[S: (ImplHas[ViewFoo[T]] val & HasFoo val),\n"
    "    T: (A val & TB val)](p: Pair[T, S]) => None\n"
    "  fun memo_sig[S: (ImplHas[ViewFoo[T]] val & HasFoo val),\n"
    "    T: (A val & TB val)](p: (Foo val, Foo val))\n"
    "    iftype S <: A val\n"
    "  =>\n"
    "    None\n"
    "class MemoSub is MemoBase\n"
    "primitive P\n"
    "  fun diamond_capset[\n"
    "    D: (A val & BothIsect[BothIsect[BothIsect[BothIsect[BothIsect[\n"
    "      BothIsect[BothIsect[BothIsect[BothIsect[BothIsect[BothIsect[\n"
    "      BothIsect[BothIsect[BothIsect[BothIsect[BothIsect[BothIsect[\n"
    "      BothIsect[BothIsect[BothIsect[TB val]]]]]]]]]]]]]]]]]]]])]\n"
    "    (d_x: D->Foo ref): Foo val\n"
    "  =>\n"
    "    d_x\n"
    "  fun same[X](a: Box[X], b: Box[X]) => None\n"
    "  fun infer_sat[T: (A val & TB val)](\n"
    "    a: Box[Foo val], b: Box[T->Foo val])\n"
    "  =>\n"
    "    same(a, b)\n"
    "  fun infer_same_unsat_lam(\n"
    "    a: Box[UnsatLam],\n"
    "    b: Box[UnsatLam])\n"
    "  =>\n"
    "    same(a, b)\n"
    "  fun field_sat[S: (A val & TB val), T: K[S->Foo ref] ref](r: T) =>\n"
    "    iftype T <: K[Foo val] ref then\n"
    "      let v: Foo val = r.fld\n"
    "    end\n"
    "  fun memo_ok[S: (ImplHas[ViewFoo[T]] val & HasFoo val),\n"
    "    T: (A val & TB val)](\n"
    "    p: Pair[T, S]): Foo val\n"
    "  =>\n"
    "    let second = p._2\n"
    "    second\n"
    "  fun memo_iftype[S: ImplHas[ViewFoo[T]] val, T: (A val & TB val)](\n"
    "    p: (S->Foo ref, ViewFoo[T]))\n"
    "  =>\n"
    "    iftype S <: HasFoo val then\n"
    "      let narrowed_p: Pair[T, S] = p\n"
    "      let narrowed_second = narrowed_p._2\n"
    "      let check_val: Foo val = narrowed_second\n"
    "    end\n";

  TEST_COMPILE(ok_src);
  ast_t* d_x_ty = type_of("d_x");
  ASSERT_NE((void*)NULL, d_x_ty);
  EXPECT_EQ(TK_NOMINAL, ast_id(d_x_ty));
  EXPECT_EQ(TK_VAL, type_cap(d_x_ty));
  ast_t* second_ty = type_of("second");
  ASSERT_NE((void*)NULL, second_ty);
  ASSERT_ID(TK_NOMINAL, second_ty);
  EXPECT_EQ(TK_VAL, type_cap(second_ty));
  ast_t* narrowed_second_ty = type_of("narrowed_second");
  ASSERT_NE((void*)NULL, narrowed_second_ty);
  ASSERT_ID(TK_NOMINAL, narrowed_second_ty);
  EXPECT_EQ(TK_VAL, type_cap(narrowed_second_ty));

  const char* infer_bad =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X]\n"
    "primitive P\n"
    "  fun same[X](a: Box[X], b: Box[X]) => None\n"
    "  fun infer_unsat[U: (Key val & Boxed val)](\n"
    "    a: Box[Foo val], b: Box[U->Foo val])\n"
    "  =>\n"
    "    same(a, b)\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(infer_bad,
    "the arguments give conflicting types for type parameter 'X'");

  const char* infer_bad_sym =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X]\n"
    "primitive P\n"
    "  fun same[X](a: Box[X], b: Box[X]) => None\n"
    "  fun infer_unsat_sym[U: (Key val & Boxed val)](\n"
    "    a: Box[(U->Foo val, Foo val)], b: Box[(Foo val, U->Foo val)])\n"
    "  =>\n"
    "    same(a, b)\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(infer_bad_sym,
    "the arguments give conflicting types for type parameter 'X'");

  const char* infer_bad_lam_lit =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X]\n"
    "primitive P\n"
    "  fun same[X](a: Box[X], b: Box[X]) => None\n"
    "  fun infer_unsat_lam_lit(\n"
    "    a: Box[{[M: (Key val & Boxed val)](M->Foo ref): None} val],\n"
    "    b: Box[{[N: (Key val & Boxed val)](N->Foo ref): None} val])\n"
    "  =>\n"
    "    same(a, b)\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(infer_bad_lam_lit,
    "the arguments give conflicting types for type parameter 'X'");

  const char* infer_bad_lam =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X]\n"
    "primitive P\n"
    "  fun same[X](a: Box[X], b: Box[X]) => None\n"
    "  fun infer_unsat_lam[\n"
    "    U: (Key val & Boxed val), V: (Key val & Boxed val)](\n"
    "    a: Box[{[M: U](M->Foo ref): None} val],\n"
    "    b: Box[{[M: V](M->Foo ref): None} val])\n"
    "  =>\n"
    "    same(a, b)\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(infer_bad_lam,
    "the arguments give conflicting types for type parameter 'X'");

  const char* field_bad =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X]\n"
    "class K[X]\n"
    "  let fld: X\n"
    "  new ref create(x: X) => fld = consume x\n"
    "primitive P\n"
    "  fun field_unsat[U: (Key val & Boxed val), F: Box[Foo val] val,\n"
    "    R: K[Box[U->Foo ref] val] ref](r: R)\n"
    "  =>\n"
    "    iftype F <: Box[Foo val] val then\n"
    "      iftype R <: K[F] ref then\n"
    "        let v = r.fld\n"
    "      end\n"
    "    end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(field_bad, "and neither is more specific");
}

TEST_F(ViewpointOriginTest,
  IsectMemberUnsatisfiableOrUndecidedViewpointUnionNotDropped)
{
  const char* cases[] = {
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T\n"
    "type UUnion[X: Key #read] is (X->Foo ref | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](x: (UUnion[U] & T val)) => None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((U->Foo ref | Any val) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "type AliasView[X: Key #read] is X->Foo ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: (((AliasView[U], U8) | Any val) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: (Impl val & GrowTwo[U8] val), B: (A & Impl val)](\n"
    "    x: ((B->Foo ref | Any val) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "type DropOrigin[X: Key #read] is X->Any ref\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((U->Foo ref | DropOrigin[U] val) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "type Drop[X, Y] is X\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((U->Foo ref | Drop[Any val, U->Foo ref]) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "type StripInner[X] is X val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((U->Foo ref | StripInner[U->Any ref]) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Bar\n"
    "class Foo\n"
    "type AliasU[X: Key #read] is (X->Bar ref | Any val)\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((U->Foo ref | AliasU[U]) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "type Id[X] is X\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((U->Foo ref | Id[U->Any ref] val) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "primitive P\n"
    "  fun f[A: Key val]() => None\n"
    "  fun f[A: Key val]() iftype A <: Boxed val =>\n"
    "    object\n"
    "      fun g(x: ((A->Foo ref | Any val) & Foo val)) => None\n"
    "    end\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T\n"
    "  fun apply(): Foo val\n"
    "type LamStrip[X] is {(): X val} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: (({(): U->Foo ref} val | LamStrip[U->Any ref]) & T val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T\n"
    "  fun apply(): Foo val\n"
    "type Drop[A, B] is A\n"
    "type LamDrop[X] is {(): Drop[Any val, X]} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: (({(): U->Foo ref} val | LamDrop[U->Foo ref]) & T val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T\n"
    "  fun apply(): Foo val\n"
    "type LamUnused[X] is {(): Any val} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: (({(): U->Foo ref} val | LamUnused[U->Foo ref]) & T val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "type LamUse[X] is {(): X} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((LamUse[U->Foo ref] | Any val) & Foo val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "trait T\n"
    "type NestedAliasLam[X: Key val] is {[M: X](): {(): M->Foo ref} val} val\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    x: ((NestedAliasLam[U] | Any val) & T val))\n"
    "  =>\n"
    "    None\n",
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "primitive P\n"
    "  fun take_i[U: (Key val & Boxed val)](x: (U->Foo ref & Foo val)) =>\n"
    "    None\n",
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "can't be a member of an intersection type");
  }
}

TEST_F(ViewpointOriginTest, NonRegularRecursiveAliasesAndLambdaLocalOrigins)
{
  const char* src =
    "trait TB\n"
    "class A is TB\n"
    "class Key\n"
    "class Boxed\n"
    "class A1\n"
    "class B1\n"
    "class Foo\n"
    "class Box[X]\n"
    "type RecLam[X] is ({(RecLam[Box[X]]): None} val | None)\n"
    "type RecLamArr[X: Any #read, Y: Box[X] #read = Box[X] val] is\n"
    "  ({(Y->Foo ref): RecLamArr[Box[X] val]} val | None)\n"
    "type DeepP[X] is ({(DeepP[Box[X] val]): None} val | Box[X] val)\n"
    "type Wrap[X: Key #read] is {[M: X](): M->Foo ref} val\n"
    "type Wrap2[X: A1 #read] is {[M: X](): M->Foo ref} val\n"
    "type WrapA[X] is\n"
    "  {[M: (Key val & Boxed val)](): {[N: M](): (N->Foo ref, X)} val} val\n"
    "type WrapB[X] is\n"
    "  {[M: (A1 val & B1 val)](): {[N: M](): (N->Foo ref, X)} val} val\n"
    "type NestedAliasLam[X: Key val] is {[M: X](): {(): M->Foo ref} val} val\n"
    "primitive P\n"
    "  fun rec_aliases[\n"
    "    T: (A val & TB val), U: (Key val & Boxed val)](\n"
    "    r_t: (RecLam[T->Foo ref] | Any val),\n"
    "    r_u: (RecLam[U->Foo ref] | Any val),\n"
    "    ra_t: (RecLamArr[T->Foo ref] | Any val),\n"
    "    ra_u: (RecLamArr[U->Foo ref] | Any val),\n"
    "    dp_u: (DeepP[DeepP[DeepP[U->Foo ref]]] | Any val),\n"
    "    rec_u_only: RecLam[U->Foo ref],\n"
    "    rec_arr_u_only: RecLamArr[U->Foo ref],\n"
    "    wrap_a: WrapA[U8],\n"
    "    wrap_a2: WrapA[U8],\n"
    "    wrap_b: WrapB[U8],\n"
    "    nested_alias_lam_u: NestedAliasLam[U],\n"
    "    any_v: Any val)\n"
    "  =>\n"
    "    None\n"
    "  fun lambda_origins[\n"
    "    U: (Key val & Boxed val),\n"
    "    V: (Key val & Boxed val),\n"
    "    W: (A1 val & B1 val)](\n"
    "    lam_two:\n"
    "      {[M: (Key val & Boxed val), N: (A1 val & B1 val)]\n"
    "        (M->Foo ref): N->Foo ref} val,\n"
    "    lam_one:\n"
    "      {[M: (Key val & Boxed val), N: (A1 val & B1 val)]\n"
    "        (M->Foo ref): Any val} val,\n"
    "    tup_two:\n"
    "      ({[M: (Key val & Boxed val)](): M->Foo ref} val,\n"
    "        {[N: (A1 val & B1 val)](): N->Foo ref} val),\n"
    "    tup_one:\n"
    "      ({[M: (Key val & Boxed val)](): M->Foo ref} val, Any val),\n"
    "    lam_nested:\n"
    "      {[M: (Key val & Boxed val)]():\n"
    "        (M->Foo ref, {[N: (A1 val & B1 val)](): N->Foo ref} val)} val,\n"
    "    lam_outer:\n"
    "      {[M: (Key val & Boxed val)](): (M->Foo ref, Any val)} val,\n"
    "    wraps_uv: (Wrap[U], Wrap[V]),\n"
    "    wraps_uw: (Wrap[U], Wrap2[W]),\n"
    "    wraps_u_only: (Wrap[U], Any val))\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* any_v = type_of("any_v");
  EXPECT_EQ(TK_NOMINAL, folded_id("r_t"));
  EXPECT_EQ(TK_NOMINAL, folded_id("ra_t"));
  EXPECT_EQ(TK_UNIONTYPE, folded_id("r_u"));
  EXPECT_EQ(2u, ast_childcount(type_of("r_u")));
  EXPECT_EQ(TK_UNIONTYPE, folded_id("ra_u"));
  EXPECT_EQ(2u, ast_childcount(type_of("ra_u")));
  EXPECT_EQ(TK_UNIONTYPE, folded_id("dp_u"));
  EXPECT_EQ(2u, ast_childcount(type_of("dp_u")));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("rec_u_only"), any_v, &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("rec_arr_u_only"), any_v, &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("wrap_a"), type_of("wrap_b"), &opt));
  EXPECT_FALSE(viewpoint_erases_declared_unsat_origin(
    type_of("wrap_a"), type_of("wrap_a2"), &opt));
  EXPECT_EQ(GUARD_REL_INDETERMINATE, viewpoint_same_declared_unsat_origins(
    type_of("wrap_a"), type_of("wrap_b"), &opt));
  EXPECT_EQ(GUARD_REL_YES, viewpoint_same_declared_unsat_origins(
    type_of("wrap_a"), type_of("wrap_a2"), &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("nested_alias_lam_u"), any_v, &opt));

  struct pair_case_t
  {
    const char* sub;
    const char* super;
    guard_rel_t same;
  };

  // Wrap and Wrap2 have a type parameter, and the lambda type in each of them
  // is a generic one. ponyc can't tell which origins such a type has.
  const pair_case_t pairs[] = {
    {"lam_two", "lam_one", GUARD_REL_NO},
    {"tup_two", "tup_one", GUARD_REL_NO},
    {"lam_nested", "lam_outer", GUARD_REL_NO},
    {"wraps_uv", "wraps_u_only", GUARD_REL_INDETERMINATE},
    {"wraps_uw", "wraps_u_only", GUARD_REL_INDETERMINATE},
  };

  for(const auto& p : pairs)
  {
    SCOPED_TRACE(p.sub);
    ast_t* sub_ty = type_of(p.sub);
    ast_t* super_ty = type_of(p.super);
    EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(sub_ty, super_ty, &opt));
    EXPECT_EQ(p.same,
      viewpoint_same_declared_unsat_origins(sub_ty, super_ty, &opt));

    ast_t* joined = type_join(&opt, TK_UNIONTYPE, false, sub_ty, super_ty);
    ASSERT_NE((void*)NULL, joined);
    EXPECT_EQ(TK_UNIONTYPE, ast_id(joined));
    EXPECT_EQ(2u, ast_childcount(joined));
    ast_free_unattached(joined);
  }
}

TEST_F(ViewpointOriginTest, SettleUnsatOriginForcesViewContext)
{
  const char* src =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "interface I1\n"
    "interface I2\n"
    "primitive P\n"
    "  fun f[U: (Key iso & Boxed iso), A: Any #any, X: Foo #any,\n"
    "    W: Foo #read](\n"
    "    p_var: U^->(Foo ref, A),\n"
    "    p_always: U^->(Foo ref, A),\n"
    "    p_iso: U^->(X, A),\n"
    "    p_view: U^->(W->X, A),\n"
    "    p_leaf: U^->((W->I1 ref & W->I2 ref), A))\n"
    "  =>\n"
    "    iftype A <: (Foo ref | Foo val) then\n"
    "      let e_var = p_var._1\n"
    "      let e_iso = p_iso._1\n"
    "      let e_view = p_view._1\n"
    "      let e_leaf = p_leaf._1\n"
    "    end\n"
    "    iftype A <: Foo ref then\n"
    "      let e_always = p_always._1\n"
    "    end\n";

  TEST_COMPILE(src);

  struct settle_case_t
  {
    const char* name;
    viewpoint_downgrade_t expected;
  };

  const settle_case_t cases[] = {
    {"e_var", VIEWPOINT_DOWNGRADE_ALWAYS},
    {"e_always", VIEWPOINT_DOWNGRADE_ALWAYS},
    {"e_iso", VIEWPOINT_DOWNGRADE_EXCEPT_ISO},
    {"e_view", VIEWPOINT_DOWNGRADE_VARIES},
    {"e_leaf", VIEWPOINT_DOWNGRADE_ALWAYS},
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    ast_t* ty = type_of(c.name);
    ASSERT_NE((void*)NULL, ty);

    if(ast_id(ty) == TK_ISECTTYPE)
      ty = ast_child(ty);

    ASSERT_ID(TK_ARROW, ty);

    bool changed = false;
    ast_t* settled = viewpoint_settle(ty, false, &changed, &opt);
    ASSERT_NE((void*)NULL, settled);
    ASSERT_ID(TK_ARROW, settled);
    EXPECT_TRUE(changed);
    ast_t* ctx = ast_arrow_view_ctx(settled);
    ASSERT_NE((void*)NULL, ctx);

    ast_t* seg = ast_childidx(ctx, 1);
    ASSERT_NE((void*)NULL, seg);

    // Each member of the intersection has the whole intersection as its leaf.
    EXPECT_EQ(strcmp(c.name, "e_leaf") == 0,
      ast_id(ast_child(ctx)) != TK_NONE);
    EXPECT_EQ(TK_VIEWFORCED, ast_id(ast_childidx(seg, 1)));
    EXPECT_EQ(c.expected, viewpoint_arrow_downgrade(settled, &opt));
    ast_free_unattached(settled);
  }

  bool open_always_changed = false;
  ast_t* open_always = viewpoint_settle(type_of("e_always"), true,
    &open_always_changed, &opt);
  ASSERT_NE((void*)NULL, open_always);
  ASSERT_ID(TK_ARROW, open_always);
  EXPECT_TRUE(open_always_changed);
  ast_t* open_always_ctx = ast_arrow_view_ctx(open_always);
  ASSERT_NE((void*)NULL, open_always_ctx);
  EXPECT_EQ(TK_VIEWFORCED,
    ast_id(ast_childidx(ast_childidx(open_always_ctx, 1), 1)));
  EXPECT_EQ(VIEWPOINT_DOWNGRADE_ALWAYS,
    viewpoint_arrow_downgrade(open_always, &opt));
  ast_free_unattached(open_always);

  bool open_iso_changed = false;
  ast_t* open_iso = viewpoint_settle(type_of("e_iso"), true,
    &open_iso_changed, &opt);
  ASSERT_NE((void*)NULL, open_iso);
  ASSERT_ID(TK_ARROW, open_iso);
  ast_t* open_iso_ctx = ast_arrow_view_ctx(open_iso);
  ASSERT_NE((void*)NULL, open_iso_ctx);
  EXPECT_NE(TK_VIEWFORCED,
    ast_id(ast_childidx(ast_childidx(open_iso_ctx, 1), 1)));
  EXPECT_EQ(VIEWPOINT_DOWNGRADE_VARIES,
    viewpoint_arrow_downgrade(open_iso, &opt));
  ast_free_unattached(open_iso);
}

TEST_F(ViewpointOriginTest, CapsetOverLimitSetsSatUndecidedAndBlocksSimplify)
{
  std::string decls =
    "class Foo\n"
    "  new ref create() => None\n";
  std::string c_is;
  std::string big;

  for(int i = 0; i < 32; i++)
  {
    std::string ki = "K" + std::to_string(i);
    decls += "trait val " + ki + "\n";

    if(i < 30)
    {
      if(i > 0)
        c_is += " & ";

      c_is += ki;
    }
  }

  decls += "class C is (" + c_is + ")\n";

  for(int i = 0; i < 16; i++)
  {
    if(i > 0)
      big += " & ";

    big += "(K" + std::to_string(2 * i) + " | K" +
      std::to_string(2 * i + 1) + ")";
  }

  std::string ok_src = decls +
    "primitive P\n"
    "  fun f[D: (C val & " + big + ")](d_tp: D, d_view: D->Foo ref) => None\n";

  TEST_COMPILE(ok_src.c_str());

  ast_t* d_tp = type_of("d_tp");
  ASSERT_ID(TK_TYPEPARAMREF, d_tp);
  capset_status_t st = capset_status_decided();
  (void)guard_constraint_exact_capset((ast_t*)ast_data(d_tp), &opt, false,
    &st);
  EXPECT_TRUE(st.sat_undecided);
  EXPECT_EQ(GUARD_REL_INDETERMINATE,
    guard_constraint_capset_unsat((ast_t*)ast_data(d_tp), &opt));
  EXPECT_EQ(TK_ARROW, ast_id(type_of("d_view")));

  std::string no_value_src = decls +
    "primitive P\n"
    "  fun f[D: (C val & " + big + ")](): D->Foo ref => Foo\n";

  TearDown();
  SetUp();
  // C doesn't provide K30 or K31, so nothing fits D and there is no value.
  TEST_COMPILE(no_value_src.c_str());
}

TEST_F(ViewpointOriginTest, DeferredCompoundRightArrowSpineReReduced)
{
  const char* src =
    "trait TB\n"
    "class Good is TB\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Box[X]\n"
    "type Id[X] is X\n"
    "type ViewFoo[X: Good #read] is X->Foo ref\n"
    "type Rec is (None | Box[Rec])\n"
    "primitive P\n"
    "  fun f[\n"
    "    V: (Good ref & TB ref),\n"
    "    U: (Key ref & Boxed ref)](\n"
    "    sat_rec: Box[box->(V->Rec | U8)],\n"
    "    sat_foo: Box[box->(V->Foo ref | Rec)],\n"
    "    sat_tup: Box[box->(V->Rec, U8)],\n"
    "    sat_id: Box[box->(Id[V->Foo ref] | Rec)],\n"
    "    sat_vf: Box[box->(ViewFoo[V] | Rec)],\n"
    "    unsat_rec: Box[box->(U->Rec | U8)],\n"
    "    unsat_foo: Box[box->(U->Foo ref | Rec)],\n"
    "    unsat_id: Box[box->(Id[U->Foo ref] | Rec)])\n"
    "  =>\n"
    "    None\n";

  TEST_COMPILE(src);

  auto inner_first = [&](const char* name, token_id container_id) -> ast_t* {
    ast_t* box = type_of(name);
    EXPECT_EQ(TK_NOMINAL, ast_id(box));
    ast_t* targ = ast_child(ast_childidx(box, 2));
    EXPECT_EQ(TK_ARROW, ast_id(targ));
    ast_t* right = ast_childidx(targ, 1);
    EXPECT_EQ(container_id, ast_id(right));
    return ast_child(right);
  };

  ast_t* sat_rec = inner_first("sat_rec", TK_UNIONTYPE);
  ASSERT_ID(TK_TYPEALIASREF, sat_rec);

  ast_t* sat_foo = inner_first("sat_foo", TK_UNIONTYPE);
  ASSERT_ID(TK_NOMINAL, sat_foo);
  EXPECT_EQ(TK_REF, type_cap(sat_foo));

  ast_t* sat_tup = inner_first("sat_tup", TK_TUPLETYPE);
  ASSERT_ID(TK_TYPEALIASREF, sat_tup);

  ast_t* sat_id = inner_first("sat_id", TK_UNIONTYPE);
  ASSERT_ID(TK_TYPEALIASREF, sat_id);
  ast_t* sat_id_arg = ast_child(ast_childidx(sat_id, 1));
  ASSERT_ID(TK_NOMINAL, sat_id_arg);
  EXPECT_EQ(TK_REF, type_cap(sat_id_arg));

  ast_t* sat_vf = inner_first("sat_vf", TK_UNIONTYPE);
  ASSERT_ID(TK_TYPEALIASREF, sat_vf);
  pass_opt_t* saved_opt = pass_active_opt_push(&opt);
  ast_t* sat_vf_unfolded = typealias_unfold(sat_vf);
  pass_active_opt_pop(saved_opt);
  ASSERT_NE((void*)NULL, sat_vf_unfolded);
  ASSERT_ID(TK_NOMINAL, sat_vf_unfolded);
  EXPECT_EQ(TK_REF, type_cap(sat_vf_unfolded));
  ast_free_unattached(sat_vf_unfolded);

  EXPECT_EQ(TK_ARROW, ast_id(inner_first("unsat_rec", TK_UNIONTYPE)));
  EXPECT_EQ(TK_ARROW, ast_id(inner_first("unsat_foo", TK_UNIONTYPE)));
  ast_t* unsat_id = inner_first("unsat_id", TK_UNIONTYPE);
  ASSERT_ID(TK_TYPEALIASREF, unsat_id);
  EXPECT_EQ(TK_ARROW, ast_id(ast_child(ast_childidx(unsat_id, 1))));
}

TEST_F(ViewpointOriginTest, SelfUnfoldLambdaAliasArgsAndNonReboundOrigins)
{
  const char* src =
    "trait IOk\n"
    "class Key is IOk\n"
    "class Boxed\n"
    "interface IBad1\n"
    "  fun m(): U8\n"
    "interface IBad2\n"
    "  fun m(): String\n"
    "class Foo\n"
    "class Box[X]\n"
    "type BadLam is {[M: (Key val & Boxed val)](): M->Foo ref} val\n"
    "type AliasOfBadLam is BadLam\n"
    "type BadIsect is (IBad1 val & IBad2 val)\n"
    "type DeepIsectLam[A, B: Any #read] is\n"
    "  {[M: (B & Key #read)](): (M->Foo ref, A)} val\n"
    "type SelfUnfold[X: Key #read] is\n"
    "  ((Box[SelfUnfold[X]] val | Any val), X->Foo ref)\n"
    "type RecLam[X] is ({(RecLam[Box[X]]): None} val | None)\n"
    "type RecLamArr[X: Any #read, Y: Box[X] #read = Box[X] val] is\n"
    "  ({(Y->Foo ref): RecLamArr[Box[X] val]} val | None)\n"
    "type WithArrow[X: Any #read, Y: Foo #read] is (Box[X] val, Y->Foo ref)\n"
    "primitive P\n"
    "  fun same[T](a: Box[T] val, b: Box[T] val) => None\n"
    "  fun f[U: (Key val & Boxed val)](\n"
    "    self_u: SelfUnfold[U],\n"
    "    deep_isect: (DeepIsectLam[DeepIsectLam[DeepIsectLam[\n"
    "      DeepIsectLam[U8, (IBad1 val & IBad2 val)], IOk val],\n"
    "      IOk val], IOk val] | Any val),\n"
    "    deep_isect_alias: (DeepIsectLam[DeepIsectLam[DeepIsectLam[\n"
    "      DeepIsectLam[U8, BadIsect], IOk val],\n"
    "      IOk val], IOk val] | Any val),\n"
    "    rec_lam_bad: (RecLam[BadLam] | Any val),\n"
    "    rec_arr_bad: (RecLamArr[BadLam] | Any val),\n"
    "    rec_arr_ok: (RecLamArr[Foo val] | Any val),\n"
    "    wa_dir: (WithArrow[\n"
    "      {[M: (Key val & Boxed val)](): M->Foo ref} val, Foo val]\n"
    "      | Any val),\n"
    "    wa_alias: (WithArrow[BadLam, Foo val] | Any val),\n"
    "    wa_dir_only: WithArrow[\n"
    "      {[M: (Key val & Boxed val)](): M->Foo ref} val, Foo val],\n"
    "    wa_alias_only: WithArrow[BadLam, Foo val],\n"
    "    box_bad: Box[BadLam] val,\n"
    "    box_alias_bad: Box[AliasOfBadLam] val,\n"
    "    box_u_lr: Box[(BadLam | None)] val,\n"
    "    box_u_rl: Box[(None | BadLam)] val,\n"
    "    u_lr: (BadLam | None),\n"
    "    u_rl: (None | BadLam),\n"
    "    lit_a: {[M: (Key val & Boxed val)](): M->Foo ref} val,\n"
    "    lit_b: {[N: (Key val & Boxed val)](): N->Foo ref} val,\n"
    "    any_v: Any val)\n"
    "  =>\n"
    "    same(box_bad, box_alias_bad)\n"
    "    same(box_u_lr, box_u_rl)\n";

  TEST_COMPILE(src);

  ast_t* any_v = type_of("any_v");
  pass_opt_t* saved_opt = pass_active_opt_push(&opt);
  ast_t* self_unfolded = typealias_unfold(type_of("self_u"));
  pass_active_opt_pop(saved_opt);
  ASSERT_NE((void*)NULL, self_unfolded);
  ASSERT_ID(TK_TUPLETYPE, self_unfolded);
  ast_t* self_first = ast_child(self_unfolded);
  EXPECT_EQ(TK_UNIONTYPE, ast_id(self_first));
  EXPECT_EQ(2u, ast_childcount(self_first));
  ast_free_unattached(self_unfolded);

  EXPECT_EQ(TK_UNIONTYPE, ast_id(type_of("deep_isect")));
  EXPECT_EQ(2u, ast_childcount(type_of("deep_isect")));
  EXPECT_EQ(TK_UNIONTYPE, ast_id(type_of("deep_isect_alias")));
  EXPECT_EQ(2u, ast_childcount(type_of("deep_isect_alias")));

  EXPECT_EQ(TK_UNIONTYPE, folded_id("rec_lam_bad"));
  EXPECT_EQ(2u, ast_childcount(type_of("rec_lam_bad")));
  EXPECT_EQ(TK_UNIONTYPE, folded_id("rec_arr_bad"));
  EXPECT_EQ(2u, ast_childcount(type_of("rec_arr_bad")));
  EXPECT_EQ(TK_NOMINAL, folded_id("rec_arr_ok"));

  EXPECT_EQ(TK_UNIONTYPE, ast_id(type_of("wa_dir")));
  EXPECT_EQ(2u, ast_childcount(type_of("wa_dir")));
  EXPECT_EQ(TK_UNIONTYPE, ast_id(type_of("wa_alias")));
  EXPECT_EQ(2u, ast_childcount(type_of("wa_alias")));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("wa_dir_only"), any_v, &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("wa_alias_only"), any_v, &opt));

  EXPECT_EQ(GUARD_REL_YES, viewpoint_same_declared_unsat_origins(
    type_of("box_bad"), type_of("box_alias_bad"), &opt));
  EXPECT_FALSE(viewpoint_erases_declared_unsat_origin(
    type_of("box_bad"), type_of("box_alias_bad"), &opt));
  EXPECT_EQ(GUARD_REL_YES, viewpoint_same_declared_unsat_origins(
    type_of("u_lr"), type_of("u_rl"), &opt));
  EXPECT_FALSE(viewpoint_erases_declared_unsat_origin(
    type_of("u_lr"), type_of("u_rl"), &opt));

  EXPECT_EQ(GUARD_REL_NO, viewpoint_same_declared_unsat_origins(
    type_of("lit_a"), type_of("lit_b"), &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    type_of("lit_a"), type_of("lit_b"), &opt));
}

TEST_F(ViewpointOriginTest, DeclaredUnsatExIndetAndViewCtxOnlyOrigin)
{
  const char* src =
    "trait TB\n"
    "class Sat is TB\n"
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Bar\n"
    "class W[X]\n"
    "interface GrowTwo[X]\n"
    "  fun f(): GrowTwo[W[X]]\n"
    "interface GrowThree[X]\n"
    "  fun f(): GrowThree[W[X]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "primitive P\n"
    "  fun f[\n"
    "    T: (Sat iso & TB iso),\n"
    "    U: (Key val & Boxed val),\n"
    "    UR: (Key #read & Boxed #read),\n"
    "    A: (Impl val & GrowTwo[U8] val),\n"
    "    B: (A & Impl val)](\n"
    "    sat_v: Foo val,\n"
    "    indet_only: B->Foo ref,\n"
    "    indet_then_unsat: (B->Foo ref, U->Foo ref),\n"
    "    ctx_tup: T^->(Foo ref, UR->Bar ref))\n"
    "  =>\n"
    "    let ctx_elem = ctx_tup._1\n";

  TEST_COMPILE(src);

  bool saw_indet = true;
  EXPECT_FALSE(viewpoint_type_has_declared_unsat(
    type_of("sat_v"), false, &saw_indet, &opt));
  EXPECT_FALSE(saw_indet);

  saw_indet = false;
  EXPECT_FALSE(viewpoint_type_has_declared_unsat(
    type_of("indet_only"), false, &saw_indet, &opt));
  EXPECT_TRUE(saw_indet);

  saw_indet = false;
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(
    type_of("indet_then_unsat"), false, &saw_indet, &opt));
  EXPECT_TRUE(saw_indet);

  ast_t* ctx_elem = type_of("ctx_elem");
  ASSERT_ID(TK_ARROW, ctx_elem);
  EXPECT_NE((void*)NULL, ast_arrow_view_ctx(ctx_elem));
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(ctx_elem, false, NULL, &opt));
  EXPECT_TRUE(viewpoint_erases_declared_unsat_origin(
    ctx_elem, type_of("sat_v"), &opt));
}

TEST_F(ViewpointOriginTest,
  ViewpointSimplifiedDefaultPreservesUnsatTypeArgOrigin)
{
  const char* src =
    "class Key\n"
    "class Boxed\n"
    "class Foo\n"
    "class Holder[A: Any #any, B: Foo #read = B->A]\n"
    "primitive P\n"
    "  fun f[U: (Key val & Boxed val)](h: Holder[U->Foo ref]) => None\n";

  TEST_COMPILE(src);

  ast_t* h = type_of("h");
  ASSERT_ID(TK_NOMINAL, h);
  ast_t* targs = ast_childidx(h, 2);
  ASSERT_EQ(2u, ast_childcount(targs));
  ast_t* arg0 = ast_child(targs);
  ast_t* arg1 = ast_sibling(arg0);
  ASSERT_ID(TK_ARROW, arg0);
  ASSERT_ID(TK_ARROW, arg1);
  EXPECT_TRUE(viewpoint_type_has_declared_unsat(arg1, false, NULL, &opt));
}
