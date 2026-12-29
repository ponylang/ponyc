#include <gtest/gtest.h>
#include <platform.h>
#include <ast/error.h>

#include "util.h"

#include <string>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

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

// With `(M ref & Any ref)` for `T`, `T->S ref` is `(S ref & S ref)`. Code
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
