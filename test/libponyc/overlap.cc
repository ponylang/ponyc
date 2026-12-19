#include <gtest/gtest.h>
#include <algorithm>
#include <string>
#include <platform.h>
#include <type/overlap.h>
#include <type/reify.h>
#include <type/subtype.h>
#include <type/typealias.h>
#include <type/typeparam.h>
#include <vector>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// Runs the query in both argument orders and asserts that each gives
// `expected`.
#define OVERLAP_BOTH(expected, a, b) \
  ASSERT_TRUE(both_orders(OVERLAP_##expected, a, b))

class OverlapTest : public PassTest
{
protected:
  virtual void TearDown()
  {
    overlap_set_work_limit(0);
    PassTest::TearDown();
  }

  static const char* result_name(overlap_t r)
  {
    switch(r)
    {
      case OVERLAP_NO: return "NO";
      case OVERLAP_MAYBE: return "MAYBE";
      case OVERLAP_INDETERMINATE: return "INDETERMINATE";
    }

    return "?";
  }

  ::testing::AssertionResult both_orders(overlap_t expected, const char* a,
    const char* b)
  {
    ast_t* ta = type_of(a);
    ast_t* tb = type_of(b);

    if((ta == NULL) || (tb == NULL))
      return ::testing::AssertionFailure() << "no type for " << a << " or "
        << b;

    overlap_t ab = could_overlap(ta, tb, &opt);
    overlap_t ba = could_overlap(tb, ta, &opt);

    if((ab == expected) && (ba == expected))
      return ::testing::AssertionSuccess();

    return ::testing::AssertionFailure() << a << " vs " << b << ": "
      << result_name(ab) << ", reversed " << result_name(ba) << ", expected "
      << result_name(expected);
  }

  // Both orders give `expected`, and each reaches the work limit or work
  // budget exactly when `hit` is true.
  ::testing::AssertionResult both_orders_stop(overlap_t expected,
    const char* a, const char* b, bool hit)
  {
    ast_t* ta = type_of(a);
    ast_t* tb = type_of(b);

    if((ta == NULL) || (tb == NULL))
      return ::testing::AssertionFailure() << "no type for " << a << " or "
        << b;

    overlap_t ab = could_overlap(ta, tb, &opt);
    bool hit_ab = overlap_limit_hit();
    overlap_t ba = could_overlap(tb, ta, &opt);
    bool hit_ba = overlap_limit_hit();

    if((ab == expected) && (ba == expected) && (hit_ab == hit) &&
      (hit_ba == hit))
      return ::testing::AssertionSuccess();

    return ::testing::AssertionFailure() << a << " vs " << b << ": "
      << result_name(ab) << (hit_ab ? " at the limit" : "") << ", reversed "
      << result_name(ba) << (hit_ba ? " at the limit" : "") << ", expected "
      << result_name(expected) << (hit ? " at the limit" : "");
  }
};

// The counts of one could_overlap call.
struct OverlapCounts
{
  overlap_t result;
  size_t steps;
  size_t validations;
  size_t occurs_visits;
  size_t scans;
  size_t nodes;

  size_t total() const
  {
    return steps + validations + occurs_visits + scans + nodes;
  }
};

// Each of the five counts of `large` is at most `factor` times the same count
// of `small`, or at most `factor` where the count of `small` is 0.
static ::testing::AssertionResult counts_within(const OverlapCounts& large,
  const OverlapCounts& small, size_t factor)
{
  const char* names[] = {"steps", "validations", "occurs visits", "scans",
    "nodes"};
  size_t l[] = {large.steps, large.validations, large.occurs_visits,
    large.scans, large.nodes};
  size_t s[] = {small.steps, small.validations, small.occurs_visits,
    small.scans, small.nodes};

  for(size_t i = 0; i < 5; i++)
  {
    if(l[i] > (factor * std::max(s[i], (size_t)1)))
      return ::testing::AssertionFailure() << names[i] << " grew from "
        << s[i] << " to " << l[i] << ", more than " << factor << " times";
  }

  return ::testing::AssertionSuccess();
}

static OverlapCounts measure(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  OverlapCounts c;
  c.result = could_overlap(a, b, opt);
  c.steps = overlap_step_count();
  c.validations = overlap_validation_count();
  c.occurs_visits = overlap_occurs_visit_count();
  c.scans = overlap_scan_count();
  c.nodes = overlap_node_count();
  return c;
}

// Closed types with different type arguments, alone and as type arguments of
// an open pair.
TEST_F(OverlapTest, ClosedTypeArgumentsDiffer)
{
  const char* src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](box_u8: Box[U8], box_string: Box[String],\n"
    "    pair_a_u8: Pair[A, U8], pair_a_string: Pair[A, String],\n"
    "    box_u8_again: Box[U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_u8", "box_string");
  OVERLAP_BOTH(NO, "pair_a_u8", "pair_a_string");
  OVERLAP_BOTH(MAYBE, "box_u8", "box_u8_again");
}

// A type argument that holds no type parameter is the same type as another
// only when each is a subtype of the other. U8 is a subtype of
// `(U8 | String)`, but not the other way round.
TEST_F(OverlapTest, ClosedTypeArgumentsCheckBothDirections)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](l: Pair[A, U8], r: Pair[A, (U8 | String)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "l", "r");
}

// A closed alias is unfolded to decompose its union.
TEST_F(OverlapTest, ClosedAliasUnion)
{
  const char* src =
    "class Foo\n"
    "class Box[T]\n"
    "type JT is (F64 | I64 | Bool | None | String | Foo)\n"

    "interface Test\n"
    "  fun z(jt: JT, s: String, u8: U8, box_jt: Box[JT],\n"
    "    box_inline: Box[(F64 | I64 | Bool | None | String | Foo)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "jt", "s");
  OVERLAP_BOTH(NO, "jt", "u8");
  OVERLAP_BOTH(MAYBE, "box_jt", "box_inline");
}

// Two different classes, closed and open.
TEST_F(OverlapTest, DistinctConcreteDefinitions)
{
  const char* src =
    "class C1\n"
    "class C2\n"
    "class Box[T]\n"
    "class Wrap[T]\n"

    "interface Test\n"
    "  fun z[A, B](c1: C1, c2: C2, box_a: Box[A], wrap_b: Wrap[B],\n"
    "    box_b: Box[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c1", "c2");
  OVERLAP_BOTH(NO, "box_a", "wrap_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
}

// A tuple against a tuple of another arity, a class, a trait, or an
// interface with methods.
TEST_F(OverlapTest, TupleAgainstOtherShapes)
{
  const char* src =
    "class C1\n"
    "class Box[T]\n"
    "trait T1\n"
    "  fun f(): U8\n"
    "interface I1\n"
    "  fun f(): U8\n"

    "interface Test\n"
    "  fun z[A](two: (U8, String), three: (U8, String, U8),\n"
    "    two_a: (A, U8), three_a: (A, U8, U8), c1: C1, box_a: Box[A],\n"
    "    two_a_string: (A, String),\n"
    "    t1: T1, i1: I1, two_same: (U8, String))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "two", "three");
  OVERLAP_BOTH(NO, "two_a", "three_a");
  OVERLAP_BOTH(NO, "two", "c1");
  OVERLAP_BOTH(NO, "two_a", "box_a");
  OVERLAP_BOTH(NO, "two", "t1");
  OVERLAP_BOTH(NO, "two_a", "t1");
  OVERLAP_BOTH(NO, "two", "i1");
  OVERLAP_BOTH(NO, "two_a", "i1");
  OVERLAP_BOTH(MAYBE, "two", "two_same");
  OVERLAP_BOTH(MAYBE, "two", "two_a_string");
}

// The tuple rules at invariant positions and in method results: a tuple
// against a tuple of another arity, a tuple against a class, and a class
// against a tuple.
TEST_F(OverlapTest, TupleRulesInTypeArgumentsAndResults)
{
  const char* src =
    "class C1\n"
    "class Box[T]\n"
    "class CT[A]\n"
    "  fun f(): (A, U8) => error\n"
    "interface IC\n"
    "  fun f(): C1\n"
    "interface I3\n"
    "  fun f(): (U8, U8, U8)\n"
    "class CC[A]\n"
    "  fun f(): Box[A] => error\n"
    "interface ITup\n"
    "  fun f(): (U8, U8)\n"

    "interface Test\n"
    "  fun z[A](box_tuple_a: Box[(A, U8)], box_three: Box[(U8, U8, U8)],\n"
    "    box_c1: Box[C1], ct_a: CT[A], ic: IC, i3: I3, cc_a: CC[A],\n"
    "    itup: ITup)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_tuple_a", "box_three");
  OVERLAP_BOTH(NO, "box_tuple_a", "box_c1");
  OVERLAP_BOTH(NO, "ct_a", "ic");
  OVERLAP_BOTH(NO, "ct_a", "i3");
  OVERLAP_BOTH(NO, "cc_a", "itup");
}

// Binding A to a type that holds A only through tuple elements needs an
// infinite type, directly, through a binding, or through an alias.
TEST_F(OverlapTest, OccursThroughTupleOnly)
{
  const char* src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "type TupleOf[Z] is (Z, U8)\n"

    "interface Test\n"
    "  fun z[A, X, Y](box_a: Box[A], box_tuple_a: Box[(A, U8)],\n"
    "    pair_xx: Pair[X, X], pair_tuple_y_y: Pair[(Y, U8), Y],\n"
    "    box_alias_a: Box[TupleOf[A]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_a", "box_tuple_a");
  OVERLAP_BOTH(NO, "pair_xx", "pair_tuple_y_y");
  OVERLAP_BOTH(NO, "box_a", "box_alias_a");
}

// An occurrence under a union or an intersection on a tuple path can be
// absorbed: `(Any tag, U8)` solves `A = ((A | Any tag), U8)`, since
// `((Any tag, U8) | Any tag)` is `Any tag`.
TEST_F(OverlapTest, OccursThroughUnionOnTuplePath)
{
  const char* src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "interface E\n"

    "interface Test\n"
    "  fun z[A, B, X, Y](box_a: Box[A],\n"
    "    box_any: Box[((A | Any tag), U8)], box_b: Box[((A | B), U8)],\n"
    "    box_e: Box[((A | E), U8)], box_isect: Box[((A & B), U8)],\n"
    "    pair_xx: Pair[X, X], pair_any_y: Pair[((Y | Any tag), U8), Y])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_any");
  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_e");
  OVERLAP_BOTH(MAYBE, "pair_xx", "pair_any_y");

  // The engine doesn't prove an occurrence under an intersection rigid.
  OVERLAP_BOTH(MAYBE, "box_a", "box_isect");
}

// A trait or an interface is never the same type as a class, and an
// interface is never a subtype of a trait.
TEST_F(OverlapTest, AbstractUnderConcreteOrTrait)
{
  const char* src =
    "class C1\n"
    "class CG[X]\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait TG[X]\n"
    "trait TF[X]\n"
    "  fun f(): X\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "interface IG[X]\n"
    "  fun f(): X\n"

    "interface Test\n"
    "  fun z[A, B](box_t1: Box[T1], box_c1: Box[C1], box_i1: Box[I1],\n"
    "    box_tg_a: Box[TG[A]], box_cg_b: Box[CG[B]], box_ig_a: Box[IG[A]],\n"
    "    box_tg_b: Box[TG[B]], box_tf_b: Box[TF[B]], t1: T1, c1: C1)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_t1", "box_c1");
  OVERLAP_BOTH(NO, "box_tg_a", "box_cg_b");
  OVERLAP_BOTH(NO, "box_i1", "box_t1");
  OVERLAP_BOTH(NO, "box_ig_a", "box_tg_b");
  OVERLAP_BOTH(NO, "t1", "c1");

  // The interface has the trait's method, so only the rule that an interface
  // is never a subtype of a trait gives NO.
  OVERLAP_BOTH(NO, "box_ig_a", "box_tf_b");
}

// Two different traits or interfaces at a value position: one class can
// provide both.
TEST_F(OverlapTest, TwoAbstractTypesAtValuePosition)
{
  const char* src =
    "trait T1\n"
    "  fun f(): U8\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "class C is T1\n"
    "  fun f(): U8 => 0\n"
    "trait TG[X]\n"
    "interface IG[X]\n"
    "  fun f(): X\n"

    "interface Test\n"
    "  fun z[A, B](t1: T1, i1: I1, tg_a: TG[A], ig_b: IG[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "t1", "i1");
  OVERLAP_BOTH(MAYBE, "tg_a", "ig_b");
}

// A value of a type parameter's type is a value of its constraint, so it can
// have another type that overlaps the constraint without being a supertype
// of it: X can be CTW.
TEST_F(OverlapTest, ConstrainedTypeParameterAtValuePosition)
{
  const char* src =
    "trait TW\n"
    "class CTW is TW\n"

    "interface Test\n"
    "  fun z[X: TW](x: X, ctw: CTW)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "x", "ctw");
}

// An intersection at a value position needs a value of every member: C
// provides T1 but not T2, and CG provides T1 but not T2 for any type argument.
TEST_F(OverlapTest, IntersectionAtValuePosition)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "class C is T1\n"
    "class CG[X] is T1\n"
    "class C12 is (T1 & T2)\n"

    "interface Test\n"
    "  fun z[A](t1_t2: (T1 & T2), c: C, cg_a: CG[A], c12: C12)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "t1_t2", "c");
  OVERLAP_BOTH(NO, "t1_t2", "cg_a");
  OVERLAP_BOTH(MAYBE, "t1_t2", "c12");
}

// Two unions as type arguments are the same type when each is a subtype of
// the other. Their members don't pair up one by one: A can be
// `(U8 | String)`.
TEST_F(OverlapTest, UnionTypeArgumentsAsSets)
{
  const char* src =
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A](box_a_u8: Box[(A | U8)], box_u8_string: Box[(U8 | String)],\n"
    "    box_u8: Box[U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a_u8", "box_u8_string");
  OVERLAP_BOTH(MAYBE, "box_a_u8", "box_u8");
}

// A struct or a `\nosupertype\` type against another definition, under an
// interface or `Any`, and a bare type against a non-bare one.
TEST_F(OverlapTest, StructNosupertypeAndBareness)
{
  const char* src =
    "struct S1\n"
    "struct SG[X]\n"
    "class C1\n"
    "class Box[T]\n"
    "class \\nosupertype\\ NS[X]\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "class CBare[A]\n"
    "  fun f(): @{(A): None} ? => error\n"
    "interface IAny\n"
    "  fun f(): Any ?\n"

    "interface Test\n"
    "  fun z[A](s1: S1, c1: C1, sg_a: SG[A], box_a: Box[A], any: Any,\n"
    "    ns_a: NS[A], ns_u8: NS[U8], bare: @{(): None}, i1: I1,\n"
    "    bare_a: @{(A): None}, c_bare: CBare[A], i_any: IAny)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "s1", "c1");
  OVERLAP_BOTH(NO, "sg_a", "box_a");
  OVERLAP_BOTH(NO, "sg_a", "any");
  OVERLAP_BOTH(NO, "s1", "any");
  OVERLAP_BOTH(NO, "ns_a", "box_a");
  OVERLAP_BOTH(NO, "ns_a", "any");
  OVERLAP_BOTH(NO, "ns_u8", "any");
  OVERLAP_BOTH(NO, "bare", "i1");
  OVERLAP_BOTH(NO, "bare_a", "i1");

  // `Any` has no methods, so only bareness keeps the bare result type from
  // being a subtype of it.
  OVERLAP_BOTH(NO, "c_bare", "i_any");
}

// A bare type is a subtype of `Pointer[None]`, although `Pointer` is a
// concrete type with another definition. `Pointer[B]` can be `Pointer[None]`.
TEST_F(OverlapTest, BareTypeUnderPointerNone)
{
  const char* src =
    "class CB[A]\n"
    "  fun f(): @{(A): None} ? => error\n"
    "interface IP[B]\n"
    "  fun f(): Pointer[B] ?\n"

    "interface Test\n"
    "  fun z[A, B](cb_a: CB[A], ip_b: IP[B], ip_none: IP[None],\n"
    "    ip_u8: IP[U8], bare: @{(): None}, bare_a: @{(A): None},\n"
    "    ptr_none: Pointer[None], ptr_b: Pointer[B], ptr_u8: Pointer[U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cb_a", "ip_b");
  OVERLAP_BOTH(MAYBE, "cb_a", "ip_none");
  OVERLAP_BOTH(NO, "cb_a", "ip_u8");
  OVERLAP_BOTH(MAYBE, "bare", "ptr_none");
  OVERLAP_BOTH(MAYBE, "bare_a", "ptr_b");
  OVERLAP_BOTH(NO, "bare_a", "ptr_u8");
}

// A class against an interface whose method it lacks or can't match in
// shape.
TEST_F(OverlapTest, MethodShapeMismatch)
{
  const char* src =
    "class CMissing[A]\n"
    "  fun f(): A => error\n"
    "interface IMissing[B]\n"
    "  fun g(): B\n"

    "class CNew[A]\n"
    "  new create() => None\n"
    "interface INew[B]\n"
    "  fun create(): B\n"

    "class CParams[A]\n"
    "  fun f(x: A) => None\n"
    "interface IParams[B]\n"
    "  fun f()\n"

    "class CTypeParams[A]\n"
    "  fun f[Q](): A => error\n"
    "interface ITypeParams[B]\n"
    "  fun f(): B\n"

    "class CGroup[A]\n"
    "  fun f(): U8 ? => error\n"
    "  fun f(): U8 iftype A <: U8 ? => error\n"
    "interface IGroup[B]\n"
    "  fun f(): B\n"

    "primitive PBare[A]\n"
    "  fun @f(x: U32) => None\n"
    "interface IBare[B]\n"
    "  fun f(x: U32)\n"

    "interface Test\n"
    "  fun z[A, B](c_missing: CMissing[A], i_missing: IMissing[B],\n"
    "    c_missing_u8: CMissing[U8], i_missing_u8: IMissing[U8],\n"
    "    c_new: CNew[A], i_new: INew[B], c_params: CParams[A],\n"
    "    i_params: IParams[B], c_type_params: CTypeParams[A],\n"
    "    i_type_params: ITypeParams[B], c_group: CGroup[A],\n"
    "    i_group: IGroup[B], p_bare: PBare[A], i_bare: IBare[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_missing", "i_missing");
  OVERLAP_BOTH(NO, "c_missing_u8", "i_missing_u8");
  OVERLAP_BOTH(NO, "c_new", "i_new");
  OVERLAP_BOTH(NO, "c_params", "i_params");
  OVERLAP_BOTH(NO, "c_type_params", "i_type_params");
  OVERLAP_BOTH(NO, "c_group", "i_group");
  OVERLAP_BOTH(NO, "p_bare", "i_bare");
}

// Parameters are contravariant: the class's method can take more than the
// interface's method passes, never less.
TEST_F(OverlapTest, ParameterContravariance)
{
  const char* src =
    "class CP[A]\n"
    "  fun f(x: (U8 | String)): A => error\n"
    "interface IP[B]\n"
    "  fun f(x: U8): B\n"
    "class CQ[A]\n"
    "  fun f(x: U8) => None\n"
    "interface IQ[B]\n"
    "  fun f(x: (U8 | String))\n"

    "interface Test\n"
    "  fun z[A, B](cp_a: CP[A], ip_b: IP[B], cq_a: CQ[A], iq_b: IQ[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cp_a", "ip_b");
  OVERLAP_BOTH(NO, "cq_a", "iq_b");
}

// A method that can't fail satisfies an interface method that can, never the
// other way round.
TEST_F(OverlapTest, PartialityDirection)
{
  const char* src =
    "class CNP[A]\n"
    "  fun f(): A => error\n"
    "interface IP[B]\n"
    "  fun f(): B ?\n"
    "class CP[A]\n"
    "  fun f(): A ? => error\n"
    "interface INP[B]\n"
    "  fun f(): B\n"

    "interface Test\n"
    "  fun z[A, B](cnp_a: CNP[A], ip_b: IP[B], cp_a: CP[A], inp_b: INP[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cnp_a", "ip_b");
  OVERLAP_BOTH(NO, "cp_a", "inp_b");
}

// A class that lists a trait can still be a subtype of an interface through
// its methods.
TEST_F(OverlapTest, StructuralAlongsideProvides)
{
  const char* src =
    "trait TW\n"
    "class CP2[A] is TW\n"
    "  fun f(): U8 => 0\n"
    "interface IE\n"
    "  fun f(): U8\n"

    "interface Test\n"
    "  fun z[A](cp2_a: CP2[A], ie: IE)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cp2_a", "ie");
}

// A method that the class lacks gives NO before any method's types are
// compared, even when an earlier method of the interface leads to a chain
// that grows without end.
TEST_F(OverlapTest, MissingMethodBeforeExpansiveMethod)
{
  const char* src =
    "class Box[T]\n"
    "class CE[A]\n"
    "  fun e(): CE[Box[A]] ? => error\n"
    "interface IE[A]\n"
    "  fun e(): IE[Box[A]] ?\n"
    "  fun missing(): U8\n"
    "interface IM[A]\n"
    "  fun missing(): U8\n"

    "interface Test\n"
    "  fun z[A](ce_a: CE[A], ie_a: IE[A], im_a: IM[A])";

  TEST_COMPILE(src);

  // An interface with the missing method alone needs no comparison of
  // types. Finding the missing method first keeps IE within twice that work;
  // comparing `e` first counts more.
  OverlapCounts missing_only = measure(type_of("ce_a"), type_of("im_a"), &opt);
  ASSERT_EQ(OVERLAP_NO, missing_only.result);
  OverlapCounts reversed = measure(type_of("im_a"), type_of("ce_a"), &opt);
  ASSERT_EQ(OVERLAP_NO, reversed.result);
  overlap_set_work_limit(2 * std::max(missing_only.total(), reversed.total()));
  ASSERT_TRUE(both_orders_stop(OVERLAP_NO, "ce_a", "ie_a", false));
}

// An interface that lists a trait doesn't make its implementers subtypes
// of the trait (ponylang/ponyc#7832).
TEST_F(OverlapTest, TraitOnlyThroughInterfaceProvides)
{
  const char* src =
    "trait T\n"
    "interface IT is T\n"
    "class CI[A] is IT\n"
    "class CT[A] is T\n"

    "interface Test\n"
    "  fun z[A](ci_a: CI[A], ci_u8: CI[U8], t: T, ct_a: CT[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "ci_a", "t");
  OVERLAP_BOTH(NO, "ci_u8", "t");
  OVERLAP_BOTH(MAYBE, "ct_a", "t");
}

// A class whose provides list has one trait and an interface is compared with
// a trait through its trait entry alone. With one alternative, the binding of
// A to U8 that the entry forces stays for the rest of the query.
TEST_F(OverlapTest, SingleTraitEntryBindingIsForced)
{
  const char* src =
    "trait T[X]\n"
    "trait T2\n"
    "interface I\n"
    "interface IT is T2\n"
    "class C[A] is (T[A] & I)\n"
    "class CI[A] is (T[A] & IT)\n"
    "class K[X]\n"
    "  fun f(): CI[X] => CI[X]\n"
    "  fun g(): X ? => error\n"
    "interface J\n"
    "  fun f(): T[U8]\n"
    "  fun g(): String ?\n"

    "interface Test\n"
    "  fun z[A](c_a: (C[A], A), t_u8: (T[U8], String), k_a: K[A], j: J)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_a", "t_u8");
  OVERLAP_BOTH(NO, "k_a", "j");
}

// A binding that breaks the type parameter's constraint.
TEST_F(OverlapTest, ConstraintViolation)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"

    "interface Test\n"
    "  fun z[S: String val, A](box_wrap_s: Box[Wrap[S]],\n"
    "    box_wrap_u8: Box[Wrap[U8]], box_wrap_string: Box[Wrap[String]],\n"
    "    box_wrap_a: Box[Wrap[A]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "box_wrap_s", "box_wrap_u8");
  OVERLAP_BOTH(MAYBE, "box_wrap_s", "box_wrap_string");
  OVERLAP_BOTH(MAYBE, "box_wrap_s", "box_wrap_a");
}

// Linking two classes keeps the constraints of both on the root. Unifying A
// with B links them, and then B can't be U8, because A must be a String.
TEST_F(OverlapTest, LinkKeepsConstraints)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[B, A: String val](l: Pair[A, A], r: Pair[B, U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "l", "r");
}

// ponylang/ponyc#7974: type parameters constrained by the same class with
// different type arguments.
TEST_F(OverlapTest, SameClassConstraints)
{
  const char* src =
    "class Wrap[X]\n"
    "class Box[X]\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y], C: Wrap[U8],\n"
    "    D: (Wrap[X] | None), E: Array[X], F: Array[Y]]\n"
    "    (box_a: Box[A], box_b: Box[B], box_c: Box[C], box_d: Box[D],\n"
    "     box_b_none: Box[(B | None)], box_e: Box[E], box_f: Box[F])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_c");
  OVERLAP_BOTH(MAYBE, "box_d", "box_b_none");
  OVERLAP_BOTH(MAYBE, "box_e", "box_f");

  // A can't be `(B | None)`: None isn't a Wrap[X].
  OVERLAP_BOTH(NO, "box_a", "box_b_none");
}

// ponylang/ponyc#7096 and the shape in its comments.
TEST_F(OverlapTest, TypeParameterInSuperPosition)
{
  const char* src =
    "interface Empty\n"
    "class Bar[T]\n"
    "class Box[T]\n"
    "class Wrap[T]\n"

    "interface Test\n"
    "  fun z[A, X: Any val, W: Wrap[X]](box_bar_u32: Box[Bar[U32]],\n"
    "    box_isect: Box[(Bar[A] & Empty)], box_w: Box[W],\n"
    "    box_wrap_u8: Box[Wrap[U8]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_bar_u32", "box_isect");
  OVERLAP_BOTH(MAYBE, "box_w", "box_wrap_u8");
}

// ponylang/ponyc#7973: a class whose methods return subtypes of what the
// interface's methods return.
TEST_F(OverlapTest, StructuralCovariantResults)
{
  const char* src =
    "class MyIter[T] is Iterator[T]\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): T ? => error\n"

    "interface Src[T]\n"
    "  fun get(): Iterator[T]\n"

    "class C[T]\n"
    "  fun get(): MyIter[T] => MyIter[T]\n"

    // The shape of Array and ReadSeq in the standard library.
    "class ArrValues[A, B]\n"
    "  new create() => None\n"
    "  fun has_next(): Bool => false\n"
    "  fun ref next(): A ? => error\n"
    "class Arr[A]\n"
    "  fun values(): ArrValues[A, this->Arr[A]]^ =>\n"
    "    ArrValues[A, this->Arr[A]]\n"
    "interface RSeq[B]\n"
    "  fun values(): Iterator[this->B]^\n"

    "interface Test\n"
    "  fun z[A: Any val, B: Any val](arr_a: Arr[A] val, rseq_b: RSeq[B] val,\n"
    "    c_a: C[A], src_b: Src[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "arr_a", "rseq_b");
  OVERLAP_BOTH(MAYBE, "c_a", "src_b");
}

// ponylang/ponyc#7972: an arrow counts as its right side.
TEST_F(OverlapTest, ArrowCountsAsRightSide)
{
  const char* src =
    "class Pair[X, Y]\n"

    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A: Any val, B: Any val](pair_a: Pair[A, box->A],\n"
    "    pair_b: Pair[box->B, B], box_a: Box[A],\n"
    "    box_arrow_union: Box[(box->A | U8)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "pair_a", "pair_b");

  // The occurs check also counts an arrow as its right side: `A` can be
  // `(box->A | U8)` when A is a union that holds U8.
  OVERLAP_BOTH(MAYBE, "box_a", "box_arrow_union");
}

// Each arm of a union starts from the same substitution: the first arm's
// binding of A to U8 must not make the second arm fail.
TEST_F(OverlapTest, UnionArmsStartFromSameState)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](pair_a_string: Pair[A, String],\n"
    "    arms: (Pair[U8, U8] | Pair[String, String]))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "pair_a_string", "arms");
}

// ponylang/ponyc#7833 and the sibling-union shape: an occurrence under a type
// argument can be satisfied by a recursive alias, so it gives MAYBE.
TEST_F(OverlapTest, OccursUnderTypeArgument)
{
  const char* src =
    "interface WrapI[X]\n"
    "  fun f(): X\n"
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A: Any #read, B: Any #read](box_a: Box[A],\n"
    "    box_tree: Box[(None | Array[A])],\n"
    "    box_tree2: Box[Array[(None | A)]], box_iface: Box[WrapI[A]],\n"
    "    box_origin: Box[A->String box],\n"
    "    box_origin_tuple: Box[(A->String box, U8)], box_rhs: Box[B->A],\n"
    "    box_wrap_tuple: Box[(Wrap[A], U8)], box_wrap: Box[Wrap[A]],\n"
    "    box_sibling: Box[Pair[A, (A | U8)]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_tree");
  OVERLAP_BOTH(MAYBE, "box_a", "box_tree2");
  OVERLAP_BOTH(MAYBE, "box_a", "box_iface");
  OVERLAP_BOTH(MAYBE, "box_a", "box_origin");

  // An arrow counts as its right side even inside a tuple: the occurrence of
  // A on the left of the arrow isn't one the occurs check counts.
  OVERLAP_BOTH(MAYBE, "box_a", "box_origin_tuple");
  OVERLAP_BOTH(MAYBE, "box_a", "box_rhs");
  OVERLAP_BOTH(MAYBE, "box_a", "box_wrap_tuple");
  OVERLAP_BOTH(MAYBE, "box_a", "box_wrap");
  OVERLAP_BOTH(MAYBE, "box_a", "box_sibling");
}

// A generic class pattern against a trait or interface operand: each side
// can be a subtype of the other.
TEST_F(OverlapTest, GenericClassAgainstAbstractOperand)
{
  const char* src =
    "trait T[X]\n"
    "class Box[X] is T[X]\n"
    "interface I[X]\n"
    "  fun get(): X\n"
    "class Cell[X: Any val]\n"
    "  let _x: X\n"
    "  new create(x: X) => _x = x\n"
    "  fun get(): X => _x\n"

    "interface Test\n"
    "  fun z[A: Any val](t_u8: (T[U8] | None), box_a: Box[A],\n"
    "    i_u8: (I[U8] | None), cell_a: Cell[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "t_u8", "box_a");
  OVERLAP_BOTH(MAYBE, "i_u8", "cell_a");
}

// An intersection against an interface is compared with its members'
// combined methods: neither member alone has both.
TEST_F(OverlapTest, IntersectionCombinedMethods)
{
  const char* src =
    "interface I1[X]\n"
    "  fun a(): X ?\n"
    "interface I2[X]\n"
    "  fun b(): X ?\n"
    "interface I[X]\n"
    "  fun a(): X ?\n"
    "  fun b(): X ?\n"
    "class K[A]\n"
    "  fun f(x: I[A]) => None\n"
    "interface J[A]\n"
    "  fun f(x: (I1[A] & I2[A]))\n"
    "class KU[A]\n"
    "  fun f(x: (I[A] | U8)) => None\n"

    "interface Test\n"
    "  fun z[A](k_a: K[A], j_a: J[A], ku_a: KU[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "k_a", "j_a");

  // Against a union, the whole intersection is compared with each member of
  // the union, not only each member of the intersection.
  OVERLAP_BOTH(MAYBE, "ku_a", "j_a");
}

// An intersection with an unbound type parameter can be a subtype of any
// interface: X can be J.
TEST_F(OverlapTest, IntersectionWithUnboundTypeParameter)
{
  const char* src =
    "class Box[T]\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "interface J\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"

    "interface Test\n"
    "  fun z[X](box_isect: Box[(I1 & X)], box_j: Box[J])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_isect", "box_j");
}

// A NO found in a position that names a method type parameter holds for
// every instantiation of it: `(A, U8)` is never a subtype of `(A, String)`.
TEST_F(OverlapTest, NoAtMethodTypeParameterPosition)
{
  const char* src =
    "class CW[X]\n"
    "  fun m[A](x: (A, String), y: X): None => None\n"
    "interface IW\n"
    "  fun m[A](x: (A, U8), y: U8): None\n"

    "interface Test\n"
    "  fun z[B](cw: CW[B], iw: IW)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "cw", "iw");
}

// In a remembered key, a placeholder stands for the method type parameters
// of the comparisons in progress, and matches only them. The union arm
// `K2[A2]` against `J2[A1]` fails with A1 bound to U8 and A2 to String, which
// stores `A1 <: A2` as NO. K's method m then compares B with B, for the
// method type parameter B, which holds. If B matched the stored A1 and A2,
// that comparison would give NO.
TEST_F(OverlapTest, PlaceholderMatchesOnlyMethodTypeParameters)
{
  const char* src =
    "class Pair[X, Y]\n"
    "class K2[X]\n"
    "  fun h(x: X) => None\n"
    "  fun h2() => None\n"
    "interface EH\n"
    "  fun h2()\n"
    "interface J2[Y]\n"
    "  fun h(x: Y)\n"
    "class K[Z]\n"
    "  fun m[B](x: B) => None\n"
    "interface J\n"
    "  fun m[B](x: B)\n"

    "interface Test\n"
    "  fun z[A1, A2](left: (Pair[A1, A2], K2[A2], K[A1]),\n"
    "    right: (Pair[U8, String], (J2[A1] | EH), J))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "left", "right");
}

// `^` inside type arguments doesn't change which runtime types match.
TEST_F(OverlapTest, EphemeralInTypeArguments)
{
  const char* src =
    "class Wrap[X]\n"

    "interface Test\n"
    "  fun z[A](eph: Wrap[String iso^], plain: Wrap[String iso],\n"
    "    aliased: Wrap[A!], unaliased: Wrap[A],\n"
    "    union_eph: Wrap[(String iso^ | U8)],\n"
    "    union_plain: Wrap[(String iso | U8)],\n"
    "    tuple_eph: Wrap[(String iso^, U8)],\n"
    "    tuple_plain: Wrap[(String iso, U8)])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "eph", "plain");
  OVERLAP_BOTH(MAYBE, "aliased", "unaliased");
  OVERLAP_BOTH(MAYBE, "union_eph", "union_plain");
  OVERLAP_BOTH(MAYBE, "tuple_eph", "tuple_plain");
}

// `!` on `iso` or `trn` changes the capability: `String iso!` is
// `String tag`, and `String trn!` is `String box`.
TEST_F(OverlapTest, AliasedCapabilityInTypeArguments)
{
  const char* src =
    "class Wrap[X]\n"

    "interface Test\n"
    "  fun z(iso_alias: Wrap[String iso!], tag_plain: Wrap[String tag],\n"
    "    trn_alias: Wrap[String trn!], box_plain: Wrap[String box])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "iso_alias", "tag_plain");
  OVERLAP_BOTH(MAYBE, "trn_alias", "box_plain");
}

// subtype.c decides each part of the two types that holds no type parameter,
// capabilities inside its type arguments included, so `Pair[U8, String iso]`
// and `Pair[U8, String val]` never match, alone or inside a pair that holds
// one. The engine ignores the capability of each type it compares itself,
// including a type argument at an invariant position: with A in the same
// type arguments, it compares `String iso` with `String val`.
TEST_F(OverlapTest, CapabilitiesInTypeArgumentsOnlyWhenClosed)
{
  const char* src =
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A](pair_a_iso: Pair[A, String iso],\n"
    "    pair_u8_val: Pair[U8, String val],\n"
    "    pair_u8_iso: Pair[U8, String iso],\n"
    "    tuple_a_iso: (A, Pair[U8, String iso]),\n"
    "    tuple_u8_val: (U8, Pair[U8, String val]))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "pair_u8_iso", "pair_u8_val");
  OVERLAP_BOTH(NO, "tuple_a_iso", "tuple_u8_val");
  OVERLAP_BOTH(MAYBE, "pair_a_iso", "pair_u8_val");
}

// An alias reference's own `^` is removed like a nominal type's.
TEST_F(OverlapTest, EphemeralAliasReference)
{
  const char* src =
    "class Wrap[X]\n"
    "type S is String\n"

    "interface Test\n"
    "  fun z(alias_eph: Wrap[S iso^], plain: Wrap[String iso],\n"
    "    alias_plain: Wrap[S iso], nested_eph: Wrap[Wrap[S iso^]],\n"
    "    nested_plain: Wrap[Wrap[String iso]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "alias_eph", "plain");
  OVERLAP_BOTH(MAYBE, "alias_eph", "alias_plain");
  OVERLAP_BOTH(MAYBE, "nested_eph", "nested_plain");
}

// `^` inside an alias body counts like `^` written in place, also through
// another alias, and when the pair holds a type parameter elsewhere.
TEST_F(OverlapTest, EphemeralInAliasBody)
{
  const char* src =
    "class Wrap[X]\n"
    "class Box[T]\n"
    "type SE is String iso^\n"
    "type WSE is Wrap[SE]\n"

    "interface Test\n"
    "  fun z[A](wrap_se: Wrap[SE], wrap_eph: Wrap[String iso^],\n"
    "    wrap_iso: Wrap[String iso],\n"
    "    box_wse: Box[WSE], box_wrap_iso: Box[Wrap[String iso]],\n"
    "    box_se_a: Box[(A, Wrap[SE])], box_eph_a: Box[(A, Wrap[String iso^])])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "wrap_se", "wrap_eph");
  OVERLAP_BOTH(MAYBE, "wrap_se", "wrap_iso");
  OVERLAP_BOTH(MAYBE, "wrap_eph", "wrap_iso");
  OVERLAP_BOTH(MAYBE, "box_wse", "box_wrap_iso");
  OVERLAP_BOTH(MAYBE, "box_se_a", "box_eph_a");
}

// A type parameter constrained by a type that names it can be instantiated,
// so a binding that meets the constraint only through an occurrence under a
// type argument gives MAYBE.
TEST_F(OverlapTest, SelfReferentialConstraints)
{
  const char* src =
    "class Node[T]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[X: Node[Node[X]], Y: Node[Node[Y]], P: Node[P], Q: Node[Q]]\n"
    "    (box_x: Box[X], box_node_y: Box[Node[Y]], box_p: Box[P],\n"
    "     box_node_q: Box[Node[Q]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_x", "box_node_y");
  OVERLAP_BOTH(MAYBE, "box_p", "box_node_q");
}

// A sub method with an extra trailing parameter that has a default. The
// language design allows it, but subtype.c rejects it until
// ponylang/ponyc#7243 is fixed. The engine gives MAYBE on purpose.
TEST_F(OverlapTest, TrailingDefaultParameter)
{
  const char* src =
    "class CD[A]\n"
    "  fun f(x: U8 = 0): A => error\n"
    "class CN[A]\n"
    "  fun f(x: U8): A => error\n"
    "interface ID[B]\n"
    "  fun f(): B\n"

    "interface Test\n"
    "  fun z[A, B](cd_a: CD[A], cn_a: CN[A], id_b: ID[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cd_a", "id_b");
  OVERLAP_BOTH(NO, "cn_a", "id_b");
}

// A sub method with fewer parameters, an extra parameter whose default is
// `__loc`, which the caller fills in, and an extra parameter of a bare
// method all give NO. With a trailing default, the shared parameters and the
// result are still compared.
TEST_F(OverlapTest, ParameterCounts)
{
  const char* src =
    "class CFew[A]\n"
    "  fun f(): A => error\n"
    "interface IMore[B]\n"
    "  fun f(x: U8): B\n"

    "interface val SourceLoc\n"
    "  fun file(): String\n"
    "  fun type_name(): String\n"
    "  fun method_name(): String\n"
    "  fun line(): USize\n"
    "  fun pos(): USize\n"
    "class CLoc[A]\n"
    "  fun f(loc: SourceLoc = __loc): A => error\n"
    "interface INone[B]\n"
    "  fun f(): B\n"

    "primitive PBare[A]\n"
    "  fun @f(x: U8 = 0): None => None\n"
    "interface IBare[B]\n"
    "  fun @f(): None\n"

    "class CDef[A]\n"
    "  fun f(x: U8 = 0): (A, String) => error\n"
    "interface IDef[B]\n"
    "  fun f(): (B, U8)\n"

    "interface Test\n"
    "  fun z[A, B](c_few: CFew[A], i_more: IMore[B], c_loc: CLoc[A],\n"
    "    i_none: INone[B], p_bare: PBare[A], i_bare: IBare[B],\n"
    "    c_def: CDef[A], i_def: IDef[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_few", "i_more");
  OVERLAP_BOTH(NO, "c_loc", "i_none");
  OVERLAP_BOTH(NO, "p_bare", "i_bare");
  OVERLAP_BOTH(NO, "c_def", "i_def");
}

// A method group matches when its default or any specialization can, and
// a guarded interface method with no default isn't compared.
TEST_F(OverlapTest, MethodGroups)
{
  const char* src =
    "class CM[A]\n"
    "  fun f(): U8 ? => error\n"
    "  fun f(): U8 iftype A <: U8 => 1\n"
    "interface IM[B]\n"
    "  fun f(): U8\n"

    "class CS[A]\n"
    "  fun f(): String => \"\"\n"
    "interface IL[B]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype B <: U8\n"

    "interface Test\n"
    "  fun z[A, B](cm_a: CM[A], im_b: IM[B], cs_a: CS[A], il_b: IL[B])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cm_a", "im_b");
  OVERLAP_BOTH(MAYBE, "cs_a", "il_b");
}

// subtype.c compares a method of the sub type with the method of an interface
// method group that the interface's type arguments pick: a specialization
// whose guard holds, or the default. So the sub type's method has to fail
// against every method of the group for a NO.
TEST_F(OverlapTest, InterfaceMethodGroups)
{
  const char* src =
    "class CN[A]\n"
    "  fun f(): None => None\n"
    "interface IW[B]\n"
    "  fun f(): (U8 | None)\n"
    "  fun f(): U8 iftype B <: U8\n"

    "class CP[A]\n"
    "  fun f(): U8 ? => error\n"
    "interface IG[B]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype B <: U8\n"

    "interface Test\n"
    "  fun z[A, B](cn_a: CN[A], iw_b: IW[B], cn_s: CN[String],\n"
    "    iw_s: IW[String], cp_a: CP[A], ig_b: IG[B], cp_u8: CP[U8],\n"
    "    ig_u8: IG[U8])";

  TEST_COMPILE(src);

  // The default is compared when the guard is false.
  ASSERT_TRUE(is_subtype_ignore_cap(type_of("cn_s"), type_of("iw_s"), NULL,
    &opt));
  OVERLAP_BOTH(MAYBE, "cn_a", "iw_b");
  OVERLAP_BOTH(MAYBE, "cn_s", "iw_s");

  ASSERT_FALSE(is_subtype_ignore_cap(type_of("cp_u8"), type_of("ig_u8"), NULL,
    &opt));
  OVERLAP_BOTH(NO, "cp_a", "ig_b");
  OVERLAP_BOTH(NO, "cp_u8", "ig_u8");
}

// Before PASS_VERIFY rejects an interface specialization whose signature
// doesn't satisfy its default's, subtype.c compares the sub type's method
// with that specialization when its guard holds. A sub type's method that
// fails against the default can satisfy the specialization, so the result
// isn't NO. The specialization differs from the default in its result, its
// partiality, or its number of parameters.
TEST_F(OverlapTest, InterfaceSpecializationUnlikeDefault)
{
  const char* src =
    "interface IR[A]\n"
    "  fun f(): U8\n"
    "  fun f(): String iftype A <: U8\n"
    "class DR[X]\n"
    "  fun f(): String => \"\"\n"

    "interface IE[A]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype A <: U8 ?\n"
    "class DE[X]\n"
    "  fun f(): U8 ? => error\n"

    "interface IP[A]\n"
    "  fun f(): U8\n"
    "  fun f(x: U8): U8 iftype A <: U8\n"
    "class DP[X]\n"
    "  fun f(x: U8): U8 => x\n"

    "interface Test\n"
    "  fun z[X, B](dr: DR[X], ir_u8: IR[U8], ir_b: IR[B], de: DE[X],\n"
    "    ie_u8: IE[U8], ie_b: IE[B], dp: DP[X], ip_u8: IP[U8], ip_b: IP[B])";

  TEST_COMPILE(src);

  const char* pairs[][3] = {
    {"dr", "ir_u8", "ir_b"},
    {"de", "ie_u8", "ie_b"},
    {"dp", "ip_u8", "ip_b"}
  };

  for(auto& p : pairs)
  {
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(p[0]), type_of(p[1]), NULL,
      &opt)) << p[0] << " vs " << p[1];
    OVERLAP_BOTH(MAYBE, p[0], p[1]);
    OVERLAP_BOTH(MAYBE, p[0], p[2]);
  }
}

// A `fun` and a `be` can satisfy each other: they differ only in receiver
// capability.
TEST_F(OverlapTest, FunAndBehaviour)
{
  const char* src =
    "interface IBe\n"
    "  be f()\n"
    "class CTag[A]\n"
    "  fun tag f() => None\n"
    "interface IFun\n"
    "  fun box f()\n"
    "actor ABe[X]\n"
    "  be f() => None\n"

    "interface Test\n"
    "  fun z[A](i_be: IBe tag, c_tag: CTag[A], i_fun: IFun tag,\n"
    "    a_be: ABe[A])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "c_tag", "i_be");
  OVERLAP_BOTH(MAYBE, "a_be", "i_fun");
}

// A tuple is a subtype of an interface with no methods when each element is.
TEST_F(OverlapTest, TupleAgainstAny)
{
  const char* src =
    "struct S1\n"

    "interface Test\n"
    "  fun z[A](tuple_a: (A, U8), any: Any, tuple_s: (S1, U8))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "tuple_a", "any");
  OVERLAP_BOTH(NO, "tuple_s", "any");
}

// A method with a guard isn't a member of an interface for type arguments
// that make the guard false. So an interface whose methods all have guards
// can have no methods and hold a tuple, and an interface with a method group
// or a method that has no guard can't.
TEST_F(OverlapTest, TupleAgainstInterfaceWithGuardedMethods)
{
  // A tuple fits only an empty interface. An interface with a specialization
  // has its unguarded method too, so it is never empty.
  const char* src =
    "struct S1\n"
    "interface IE[B]\n"
    "interface IM[B]\n"
    "  fun g(): U8\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype B <: U8\n"
    "interface IMG[B]\n"
    "  fun f(): U8\n"
    "  fun f(): U8 iftype B <: U8\n"

    "interface Test\n"
    "  fun z[A, B](two: (U8, U8), two_a: (A, U8), tuple_s: (S1, U8),\n"
    "    aa: (A, A), ie_string: IE[String], ie_b: IE[B],\n"
    "    im_string: IM[String], im_b: IM[B], img_u8: IMG[U8],\n"
    "    img_b: IMG[B])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype_ignore_cap(type_of("two"), type_of("ie_string"),
    NULL, &opt));
  OVERLAP_BOTH(MAYBE, "two", "ie_string");
  OVERLAP_BOTH(MAYBE, "two_a", "ie_b");
  OVERLAP_BOTH(NO, "two", "img_u8");
  OVERLAP_BOTH(NO, "tuple_s", "ie_b");
  OVERLAP_BOTH(NO, "aa", "im_b");
  OVERLAP_BOTH(NO, "aa", "im_string");
  OVERLAP_BOTH(NO, "aa", "img_b");
}

// Until ponylang/ponyc#7705 rejects intersections of classes as type
// arguments, an unbound type parameter as a sub type can be a subtype of
// anything.
TEST_F(OverlapTest, UnboundTypeParameterAsSub)
{
  const char* src =
    "interface I1\n"
    "  fun f(): U8\n"
    "class Box[T]\n"
    "class CR[A]\n"
    "  fun f(): A => error\n"
    "interface IR\n"
    "  fun f(): I1\n"
    "interface IU\n"
    "  fun f(): (I1 | String)\n"
    "class C1\n"
    "class C2\n"
    "class CRC[A: C1]\n"
    "  fun f(): A => error\n"
    "interface IRC\n"
    "  fun f(): C2\n"

    "interface Test\n"
    "  fun z[A, R: C1](cr_a: CR[A], ir: IR, iu: IU,\n"
    "    box_union_a: Box[(A | U8)], box_union_i1: Box[(I1 | U8)],\n"
    "    crc_r: CRC[R], irc: IRC)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "cr_a", "ir");
  OVERLAP_BOTH(MAYBE, "cr_a", "iu");
  OVERLAP_BOTH(MAYBE, "box_union_a", "box_union_i1");

  // R, constrained by C1, can still be `(C1 & C2)`, a subtype of C2.
  OVERLAP_BOTH(MAYBE, "crc_r", "irc");
}

// A subtype of an unbound type parameter is a subtype of its constraint: U8
// is never a subtype of a B that is a String.
TEST_F(OverlapTest, UnboundTypeParameterAsSuper)
{
  const char* src =
    "class CU[A]\n"
    "  fun f(): U8 => 0\n"
    "interface IU[B: String val]\n"
    "  fun f(): B\n"
    "interface IA[B]\n"
    "  fun f(): B\n"

    "interface Test\n"
    "  fun z[A, B: String val, C](cu_a: CU[A], iu_b: IU[B], ia_c: IA[C])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "cu_a", "iu_b");
  OVERLAP_BOTH(MAYBE, "cu_a", "ia_c");
}

// Unifying two interfaces revisits the same pair through their methods; the
// revisit is assumed to hold.
TEST_F(OverlapTest, SameDefinitionRevisit)
{
  const char* src =
    "interface Rec1[X]\n"
    "  fun f(): Box[Rec1[X]]\n"
    "interface Rec2[X]\n"
    "  fun f(): Box[Rec2[X]]\n"
    "class Box[T]\n"

    "interface Test\n"
    "  fun z[A, B](box_rec1: Box[Rec1[A]], box_rec2: Box[Rec2[B]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_rec1", "box_rec2");
}

// Until ponylang/ponyc#7705 rejects intersections of classes as type
// arguments, `(C1 & C2)` is a valid one, so type parameters constrained by
// different classes can be the same type at an invariant position. A value
// still can't be an instance of both classes.
TEST_F(OverlapTest, DistinctConstraintsBeforeIntersectionValidation)
{
  const char* src =
    "class C1\n"
    "class C2\n"
    "class Box[X]\n"

    "interface Test\n"
    "  fun z[X: C1, A: C2](box_x: Box[X], box_a: Box[A], x: X, a: A)";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_x", "box_a");
  OVERLAP_BOTH(NO, "x", "a");
}

// Shapes for which a proof that they never match lets an `iso` and a `ref`
// alias one object: ponylang/ponyc#7974 (`box_a` vs `box_b`), #7096 (`box_a`
// vs `box_wrap_u8`) and #7833 (`cell_c` vs `getter_c`). The engine must not
// prove them disjoint.
TEST_F(OverlapTest, MemoryHoleShapes)
{
  const char* src =
    "class Wrap[X]\n"
    "class Box[X]\n"
    "class Cell[A]\n"
    "  fun get(): A ? => error\n"
    "interface Getter[B]\n"
    "  fun get(): Wrap[B] ?\n"

    "interface Test\n"
    "  fun z[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y], C]\n"
    "    (box_a: Box[A], box_b: Box[B], box_wrap_u8: Box[Wrap[U8]],\n"
    "     cell_c: Cell[C], getter_c: Getter[C])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_b");
  OVERLAP_BOTH(MAYBE, "box_a", "box_wrap_u8");
  OVERLAP_BOTH(MAYBE, "cell_c", "getter_c");
}

// Structurally equal interfaces with different type arguments are the same
// type at an invariant position.
TEST_F(OverlapTest, PhantomInterface)
{
  const char* src =
    "interface Phantom[X]\n"
    "  fun f(): U8\n"
    "class Box[X]\n"

    "interface Test\n"
    "  fun z[A: I32 val](box_a: Box[Phantom[A]],\n"
    "    box_string: Box[Phantom[String val]])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "box_a", "box_string");
}

// A remembered result is used again only while the classes it read are in the
// same state. In the first arm, Q is linked with R and A, then A's binding
// fails its constraint, so the arm is NO. The second arm is satisfiable with
// R = Q = B = U8; if the first arm's results were used there because the
// classes looked the same, it would be NO too.
TEST_F(OverlapTest, RememberedResultNeedsSameState)
{
  const char* src =
    "class Box[T]\n"
    "class Triple[X, Y, Z]\n"

    "interface Test\n"
    "  fun z[R, Q, A: String val, B: U8 val]\n"
    "    (left: Triple[R, R, (Box[R] | Box[None])],\n"
    "     right_a_first: (Triple[Q, A, (Box[U8] | Box[None])] |\n"
    "       Triple[Q, B, (Box[U8] | Box[None])]),\n"
    "     right_b_first: (Triple[Q, B, (Box[U8] | Box[None])] |\n"
    "       Triple[Q, A, (Box[U8] | Box[None])]))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(MAYBE, "left", "right_a_first");
  OVERLAP_BOTH(MAYBE, "left", "right_b_first");
}

// A remembered result that a query uses becomes part of what the query read.
// The two arms of `right` have the same second type argument,
// `(Box[U8] | Box[String])`, so the second arm meets results remembered in
// the first.
TEST_F(OverlapTest, RememberedResultReadsPropagate)
{
  const char* src =
    "class Box[T]\n"
    "class Box2[T]\n"
    "class Quad[W, X, Y, Z]\n"

    "interface Test\n"
    "  fun z[X]\n"
    "    (left: Quad[X, (Box[X] | Box[String] | Box[U8]),\n"
    "       (Box2[X] | Box2[String] | Box2[U8] | Box2[None]), X],\n"
    "     right: (Quad[String, (Box[U8] | Box[String]),\n"
    "         (Box2[U8] | Box2[None]), U8] |\n"
    "       Quad[U8, (Box[U8] | Box[String]),\n"
    "         (Box2[None] | Box2[U8] | Box2[String]), U8]))";

  TEST_COMPILE(src);

  // The second arm's third type argument keeps the order it is written in.
  ast_t* right = type_of("right");
  ASSERT_EQ(TK_UNIONTYPE, ast_id(right));
  ast_t* third = ast_childidx(ast_childidx(ast_childidx(right, 1), 2), 2);
  ASSERT_EQ(TK_UNIONTYPE, ast_id(third));
  ast_t* first_member = ast_child(third);
  ASSERT_EQ(TK_NOMINAL, ast_id(first_member));
  ast_t* member_arg = ast_child(ast_childidx(first_member, 2));
  ASSERT_STREQ("None", ast_name(ast_childidx(member_arg, 1)));

  OVERLAP_BOTH(MAYBE, "left", "right");
}

// A remembered result holds only while the bindings it read are the same. In
// each pair, the first union arm binds a type parameter and finds NO through
// its binding, and the second arm binds it to another type, under which the
// same step holds. The steps read the binding at a value position, in the
// occurs check, and while flattening an intersection.
TEST_F(OverlapTest, BindingReadsAcrossUnionArms)
{
  const char* src =
    "class Pair[X, Y]\n"
    "interface E\n"
    "interface IA\n"
    "  fun a(): U8\n"
    "interface I2\n"
    "  fun b(): U8\n"
    "interface J\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    "class K[X]\n"
    "  fun f(): (X & I2) => error\n"
    "interface JJ\n"
    "  fun f(): J\n"

    "interface Test\n"
    "  fun z[A, B, X](value_left: (Pair[A, A], A),\n"
    "    value_right:\n"
    "      ((Pair[U8, U8], String) | (Pair[String, String], String)),\n"
    "    occurs_left: Pair[B, A],\n"
    "    occurs_right:\n"
    "      (Pair[(A, U8), (B, U8)] | Pair[(U8, U8), (B, U8)]),\n"
    "    flatten_left: (Pair[X, U8], K[X]),\n"
    "    flatten_right: ((Pair[E, U8], JJ) | (Pair[IA, U8], JJ)))";

  TEST_COMPILE(src);

  // A is String in the second arm.
  OVERLAP_BOTH(MAYBE, "value_left", "value_right");

  // In the first arm, B is `(A, U8)`, so `A = (B, U8)` needs an infinite
  // type. In the second, B is `(U8, U8)` and A is `((U8, U8), U8)`.
  OVERLAP_BOTH(MAYBE, "occurs_left", "occurs_right");

  // In the first arm, `(E & I2)` has no method a. In the second, `(IA & I2)`
  // has both of J's methods.
  OVERLAP_BOTH(MAYBE, "flatten_left", "flatten_right");
}

// A's binding `(B & J)` names B, so a link of A's and B's classes that kept
// A's binding would bind B's class to a type that holds B. In `right_open`,
// B's binding also has a type parameter, so a link would keep A's binding.
// Three rules keep these queries finite, and each one alone is enough:
// unify_step doesn't link two classes when either binding names the other,
// and flatten_isect stops at a class already on its path and skips a class
// whose binding it has flattened.
TEST_F(OverlapTest, SelfNamingBindingEnds)
{
  const char* src =
    "class Triple[X, Y, Z]\n"
    "interface I\n"
    "  fun f(): U8\n"
    "interface IQ[X]\n"
    "  fun f(): U8\n"
    "interface J\n"
    "  fun f(): U8\n"

    "interface Test\n"
    "  fun z[A, B, Q](left: Triple[A, B, A], right: Triple[(B & J), I, B],\n"
    "    right_open: Triple[(B & J), IQ[Q], B])";

  TEST_COMPILE(src);

  overlap_set_work_limit(10000);

  // Each query allocates its union-find nodes again, at other addresses, so
  // a choice that depends on those addresses can differ between the repeats.
  for(size_t i = 0; i < 4; i++)
  {
    ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "left", "right", false));
    ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "left", "right_open", false));
  }
}

// Linking two bound classes keeps one binding for both. The choice doesn't
// depend on the order of the types or on their names: a binding with no type
// parameter wins, so A ends up as U8 and can't overlap String. Each `_ba`
// spelling swaps the roles of A and B.
TEST_F(OverlapTest, LinkKeepsTheSameBindingInEveryOrder)
{
  const char* src =
    "class Triple[X, Y, Z]\n"
    "interface E\n"
    "class CG[Z]\n"
    "  fun g(): Z ? => error\n"
    "interface IU\n"
    "  fun g(): U8 ?\n"

    "interface Test\n"
    "  fun z[A, B, Q](left: (Triple[A, B, A], A),\n"
    "    right: (Triple[(Q | U8), U8, B], String),\n"
    "    left_ba: (Triple[B, A, B], B),\n"
    "    right_ba: (Triple[(Q | U8), U8, A], String),\n"
    "    cg_left: (Triple[A, B, A], CG[A]),\n"
    "    cg_right: (Triple[(B | U8), E, B], IU),\n"
    "    cg_left_ba: (Triple[B, A, B], CG[B]),\n"
    "    cg_right_ba: (Triple[(A | U8), E, A], IU))";

  TEST_COMPILE(src);

  // Each query allocates its union-find nodes again, at other addresses, so
  // a choice that depends on those addresses can differ between the repeats.
  for(size_t i = 0; i < 4; i++)
  {
    OVERLAP_BOTH(NO, "left", "right");
    OVERLAP_BOTH(NO, "left_ba", "right_ba");
    OVERLAP_BOTH(NO, "cg_left", "cg_right");
    OVERLAP_BOTH(NO, "cg_left_ba", "cg_right_ba");
  }
}

// An open pair that grows through a recursive generic definition stops at the
// engine's guard (ponylang/ponyc#1216), and a closed pair stops at
// subtype.c's guard.
TEST_F(OverlapTest, ExpansiveCycleIsIndeterminate)
{
  const char* src =
    "interface Iter[A]\n"
    "  fun enum[B](): Iter[(B, A)]\n"
    "class CI[A]\n"
    "  fun enum[B](): CI[(B, A)] => CI[(B, A)]\n"

    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"

    "interface Test\n"
    "  fun z[A](ci_a: CI[A], iter_a: Iter[A], loop: (LoopI | None),\n"
    "    grow: GrowBare[P1])";

  TEST_COMPILE(src);

  // Without the guard, the chain grows until the work budget stops it.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "ci_a", "iter_a", false));

  OVERLAP_BOTH(INDETERMINATE, "loop", "grow");
}

// A chain that grows through a type parameter's constraint. `get` compares
// `CC[A]` with Y, then with Y's constraint `K[Y]`, whose method leads to a
// larger `CC` against Y again. The chain reaches a pair against Y before it
// reaches the first pair against `K[Y]`, so the guard first stops it at a step
// that expands Y's constraint.
TEST_F(OverlapTest, GuardStopsConstraintExpansion)
{
  const char* src =
    "class Wrap[T]\n"
    "interface K[Z]\n"
    "  fun f(): Z\n"
    "class CC[T]\n"
    "  fun f(): CC[Wrap[T]] => CC[Wrap[T]]\n"
    "interface HasY[Q]\n"
    "  fun get(): Q\n"
    "class HasCC[T]\n"
    "  fun get(): CC[T] => CC[T]\n"

    "interface Test\n"
    "  fun z[Y: K[Y], A](has_cc: HasCC[A], has_y: HasY[Y])";

  TEST_COMPILE(src);

  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "has_cc", "has_y",
    false));
}

// Unions of aliases nested `depth` deep: each level is a union of two classes
// applied to the level below.
static std::string tower_source(int depth)
{
  std::string src =
    "class W0[T]\n"
    "class V0[T]\n"
    "type T0[X] is (W0[X] | V0[X])\n";

  for(int k = 1; k <= depth; k++)
  {
    std::string ks = std::to_string(k);
    std::string prev = std::to_string(k - 1);
    src += "class W" + ks + "[T]\n";
    src += "class V" + ks + "[T]\n";
    src += "type T" + ks + "[X] is (W" + ks + "[T" + prev + "[X]] | V" + ks +
      "[T" + prev + "[X]])\n";
  }

  return src;
}

// The occurs check walks a recursive alias once for each context, so it ends,
// and it walks each distinct alias reference of a tower once.
TEST_F(OverlapTest, OccursThroughRecursiveAliases)
{
  std::string src =
    "class Box[T]\n"
    "class Pair[X, Y]\n"
    "type S is Pair[S, (S | U8)]\n"
    "type L[X] is Pair[X, (L[X] | None)]\n" + tower_source(24) +
    "interface Test\n"
    "  fun z[A, B](box_a: Box[A], box_s: Box[S], box_l: Box[L[A]],\n"
    "    box_t6: Box[T6[B]], box_t24: Box[T24[B]])";

  TEST_COMPILE(src.c_str());

  overlap_set_work_limit(10000);
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_a", "box_s", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_a", "box_l", false));

  // The occurs visits of each order, for the tower 6 and 24 deep.
  size_t visits[2][2];
  const char* towers[2] = {"box_t6", "box_t24"};

  for(size_t t = 0; t < 2; t++)
  {
    ast_t* box_a = type_of("box_a");
    ast_t* tower = type_of(towers[t]);
    ASSERT_EQ(OVERLAP_MAYBE, could_overlap(box_a, tower, &opt));
    ASSERT_FALSE(overlap_limit_hit());
    visits[t][0] = overlap_occurs_visit_count();
    ASSERT_EQ(OVERLAP_MAYBE, could_overlap(tower, box_a, &opt));
    ASSERT_FALSE(overlap_limit_hit());
    visits[t][1] = overlap_occurs_visit_count();
  }

  for(size_t order = 0; order < 2; order++)
  {
    ASSERT_GT(visits[0][order], 0u);
    ASSERT_LE(visits[1][order], 8 * visits[0][order]);
  }
}

// Cycles through constraints and through methods that return the
// intersection being checked end with MAYBE.
TEST_F(OverlapTest, CyclesEndWithMaybe)
{
  const char* src =
    "class Box[T]\n"
    "interface IA[T]\n"
    "  fun f(): (IA[T] & IB[T])\n"
    "interface IB[T]\n"
    "  fun g(): (IA[T] & IB[T])\n"
    "interface J[T]\n"
    "  fun f(): J[T]\n"
    "  fun g(): J[T]\n"

    "interface Test\n"
    "  fun z[X: Y, Y: X, A](x: X, u8: U8, box_x: Box[X], box_u8: Box[U8],\n"
    "    box_isect: Box[(IA[A] & IB[A])], box_j: Box[J[A]])";

  TEST_COMPILE(src);

  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "x", "u8", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_x", "box_u8", false));
  ASSERT_TRUE(both_orders_stop(OVERLAP_MAYBE, "box_isect", "box_j", false));
}

// A conjunct that needs a binding that a later conjunct makes runs again. So
// for these definitions, the order of the methods doesn't change the answer.
// The order can still decide whether a type parameter's first binding holds
// a type parameter (see FirstBindingDecidesCapabilityCheck).
TEST_F(OverlapTest, OrderIndependence)
{
  const char* src =
    "class Box[T]\n"
    "class C[T]\n"
    "  fun f(): T => error\n"
    "  fun g(x: Box[T]) => None\n"
    "interface IFG\n"
    "  fun f(): U8\n"
    "  fun g(x: Box[String])\n"
    "interface IGF\n"
    "  fun g(x: Box[String])\n"
    "  fun f(): U8\n"

    "class Box2[T]\n"
    "  fun get(): T ? => error\n"
    "interface I2\n"
    "  fun get(): U8 ?\n"
    "class K[X, Y]\n"
    "  fun m0(x: Box2[X]) => None\n"
    "  fun m1(): X ? => error\n"
    "  fun m2(x: Box2[Y]) => None\n"
    "interface J[Z]\n"
    "  fun m0(x: Box2[Box2[Z]])\n"
    "  fun m1(): I2 ?\n"
    "  fun m2(x: Box2[String])\n"
    "interface J2[Z]\n"
    "  fun m2(x: Box2[String])\n"
    "  fun m0(x: Box2[Box2[Z]])\n"
    "  fun m1(): I2 ?\n"

    "class Wrap[T]\n"
    "class Pair[X, Y]\n"

    "interface Test\n"
    "  fun z[A, B](c_a: C[A], i_fg: IFG, i_gf: IGF, k_ba: K[B, A],\n"
    "    j_a: J[A], j2_a: J2[A], pair_aa: Pair[A, A],\n"
    "    pair_wrap_a_u8: Pair[Wrap[A], U8])";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "c_a", "i_fg");
  OVERLAP_BOTH(NO, "c_a", "i_gf");
  OVERLAP_BOTH(NO, "k_ba", "j_a");
  OVERLAP_BOTH(NO, "k_ba", "j2_a");
  OVERLAP_BOTH(NO, "pair_aa", "pair_wrap_a_u8");
}

// The engine ignores the capability of each type it compares itself, but
// subtype.c compares the capabilities inside the type arguments of a pair
// that holds no type parameter. So whether a type parameter's first binding
// holds a type parameter can decide the result, and the order of the methods
// or of the two types decides which binding comes first. Each NO here is
// true; the MAYBE results are less precise.
//
// K's methods force A to be both `Box[String val]` and `Box[String ref]`. In
// J's order, p binds A to `Box[String val]`, and r compares
// `Box[String ref]` with that binding in subtype.c, capabilities included.
// In J2's order, q first binds A to `Box[D]`, so p and r compare D, bound to
// `String val`, with the engine's rules.
//
// The intersections force A to be `Box[String val]`, which `Wrap[A]` and
// `Wrap[Box[String ref]]` can't both hold. With `left` first, A's first
// binding is `Box[D]`; with `right` first, it is `Box[String val]`.
TEST_F(OverlapTest, FirstBindingDecidesCapabilityCheck)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"
    "class K[X]\n"
    "  fun p(x: Wrap[X]) => None\n"
    "  fun q(x: Wrap[X]) => None\n"
    "  fun r(x: Wrap[X]) => None\n"
    "interface J[D]\n"
    "  fun p(x: Wrap[Box[String val]])\n"
    "  fun q(x: Wrap[Box[D]])\n"
    "  fun r(x: Wrap[Box[String ref]])\n"
    "interface J2[D]\n"
    "  fun q(x: Wrap[Box[D]])\n"
    "  fun p(x: Wrap[Box[String val]])\n"
    "  fun r(x: Wrap[Box[String ref]])\n"

    "interface Test\n"
    "  fun z[A, D, F1, F2, G](k: K[A], j: J[D], j2: J2[D],\n"
    "    left: ((Pair[A, F1] & Pair[F2, A]), Wrap[A]),\n"
    "    right: ((Pair[G, Box[String val]] & Pair[Box[D], Box[D]]),\n"
    "      Wrap[Box[String ref]]))";

  TEST_COMPILE(src);

  OVERLAP_BOTH(NO, "k", "j");
  OVERLAP_BOTH(MAYBE, "k", "j2");

  ast_t* left = type_of("left");
  ast_t* right = type_of("right");
  ASSERT_EQ(OVERLAP_MAYBE, could_overlap(left, right, &opt));
  ASSERT_FALSE(overlap_limit_hit());
  ASSERT_EQ(OVERLAP_NO, could_overlap(right, left, &opt));
}

// The type arguments of a chain of n type parameters, each bound to a type
// that names the one before it three times (ponylang/ponyc#7098). With
// `with_none`, each link is also a union with None.
static std::string chain_source(int n, bool with_none)
{
  std::string s = std::to_string(n);
  std::string foo = "Foo" + s;
  std::string src = "class " + foo + "[";

  for(int i = 0; i <= 2 * n; i++)
    src += std::string((i == 0) ? "" : ", ") + "P" + std::to_string(i);

  src += "]\n";

  std::string params;
  std::string op = foo + "[";
  std::string pat = foo + "[";

  for(int side = 0; side < 2; side++)
  {
    std::string v = (side == 0) ? "A" : "B";

    for(int i = 1; i <= n; i++)
    {
      std::string name = v + std::to_string(i);
      params += std::string(params.empty() ? "" : ", ") + name;
      op += name + ", ";

      if(i == 1)
      {
        pat += "U8, ";
      } else {
        std::string prev = v + std::to_string(i - 1);
        std::string link = "Bar[" + prev + ", " + prev + ", " + prev + "]";

        if(with_none)
          link = "(" + link + " | None)";

        pat += link + ", ";
      }
    }
  }

  op += "A" + s + "]";
  pat += "B" + s + "]";

  return src + "interface Test" + s + "\n  fun z[" + params + "](op" + s +
    ": " + op + ", pat" + s + ": " + pat + ")\n";
}

// The complexity tests compare a workload of size n with one of size 4n.
// Linear counts grow about 4 times and are bounded at 8 times; counts that
// are quadratic by design grow about 16 times and are bounded at 32 times.
// Exponential growth exceeds both. Each larger query runs under a work limit
// of 64 times the smaller query's total, so a regression fails quickly, and
// each of its five counts must stay within 32 times the smaller query's, so
// every test bounds all five. A test adds tighter bounds for the counts that
// are linear on its workload.
//
// The check for a pair in progress scans the frames in progress with the
// same relation and heads, and nested pairs on these workloads share heads,
// so scans are quadratic by design. The node count adds the size of every
// compared pair, so it is quadratic by design wherever the pairs grow with n.
//
// Measures a query of size n under the work limit already set, then one of
// size 4n under a work limit of 64 times the first query's total. Both run in
// both argument orders, and each must give `expected` without reaching its
// limit.
#define MEASURE_PAIR(expected, small_a, small_b, large_a, large_b, small, \
  large) \
  OverlapCounts small = measure(type_of(small_a), type_of(small_b), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  OverlapCounts small##_reversed = \
    measure(type_of(small_b), type_of(small_a), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  ASSERT_EQ(OVERLAP_##expected, small.result); \
  ASSERT_EQ(OVERLAP_##expected, small##_reversed.result); \
  overlap_set_work_limit(64 * std::max(small.total(), \
    small##_reversed.total())); \
  OverlapCounts large = measure(type_of(large_a), type_of(large_b), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  OverlapCounts large##_reversed = \
    measure(type_of(large_b), type_of(large_a), &opt); \
  ASSERT_FALSE(overlap_limit_hit()); \
  ASSERT_EQ(OVERLAP_##expected, large.result); \
  ASSERT_EQ(OVERLAP_##expected, large##_reversed.result); \
  ASSERT_TRUE(counts_within(large, small, 32)); \
  ASSERT_TRUE(counts_within(large##_reversed, small##_reversed, 32))

// Unions of aliases nested d deep: without remembered results each level
// checks the level below four times.
TEST_F(OverlapTest, ComplexityAliasTower)
{
  std::string src = "class Box[T]\n" + tower_source(24) +
    "interface Test\n"
    "  fun z[A, B](box_a6: Box[T6[A]], box_b6: Box[T6[B]],\n"
    "    box_a24: Box[T24[A]], box_b24: Box[T24[B]])";

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "box_a6", "box_b6", "box_a24", "box_b24", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
}

// The #7098 chain: each link binds a type parameter to a type that names the
// previous one three times, and the last position unifies the two chains.
// Linking the chains' classes first keeps the relation steps and the memo
// validation linear. Each bind walks the chain bound so far, so occurs visits
// are quadratic by design.
TEST_F(OverlapTest, ComplexityBindingChain)
{
  std::string src = "class Bar[Q0, Q1, Q2]\n" + chain_source(10, false) +
    chain_source(40, false);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "op10", "pat10", "op40", "pat40", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 8 * small.validations);
  ASSERT_LE(large_reversed.validations, 8 * small_reversed.validations);
  ASSERT_LE(large.occurs_visits, 32 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 32 * small_reversed.occurs_visits);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
}

// The #7098 chain with each link a union with None. Unifying two unions
// checks both directions, and each direction links the chains' classes inside
// a union arm that is then restored, so the second direction needs the
// first's remembered results. Each lookup checks a read set of up to the
// whole chain, so memo validation is quadratic by design. The chains are
// short enough to stay within OVERLAP_MAX_DEPTH.
TEST_F(OverlapTest, ComplexityUnionChain)
{
  std::string src = "class Bar[Q0, Q1, Q2]\n" + chain_source(5, true) +
    chain_source(20, true);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "op5", "pat5", "op20", "pat20", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
  ASSERT_LE(large.occurs_visits, 32 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 32 * small_reversed.occurs_visits);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
}

// k classes and k interfaces in a cycle, each with m methods, named with
// `tag`. With `own_typeparam`, method i of each definition has its own type
// parameter B and returns the next definition of its kind applied to
// `(B, A)`, which spreads the ponylang/ponyc#1216 shape over k definitions.
// Without it, the methods have no type parameters and return the next
// definition applied to `Box[A]`. Each definition's type argument grows at
// each step, so the guard stops every chain, and each step fans out over the
// m methods.
static std::string expansive_source(const std::string& tag, int k, int m,
  bool own_typeparam)
{
  std::string src;

  for(int j = 0; j < k; j++)
  {
    std::string next = std::to_string((j + 1) % k);
    std::string c = "C" + tag + "D" + std::to_string(j);
    std::string i = "I" + tag + "D" + std::to_string(j);
    std::string c_next = "C" + tag + "D" + next;
    std::string i_next = "I" + tag + "D" + next;
    std::string arg = own_typeparam ? "[(B, A)]" : "[Box[A]]";
    std::string tps = own_typeparam ? "[B]" : "";

    src += "class " + c + "[A]\n";

    for(int n = 0; n < m; n++)
      src += "  fun e" + std::to_string(n) + tps + "(): " + c_next + arg +
        " ? => error\n";

    src += "interface " + i + "[A]\n";

    for(int n = 0; n < m; n++)
      src += "  fun e" + std::to_string(n) + tps + "(): " + i_next + arg +
        " ?\n";
  }

  return src;
}

// The expansive cycles stop at the guard. A result that rests on the guard's
// stop is remembered while the frames it rests on are in progress, so the m
// methods of a definition share one computation, and the methods' own type
// parameters count as one type in the remembered pairs. The work then grows
// with k * m: going from k to 4k definitions, or from m to 4m methods, gives
// about 4 times the steps. A type argument grows once per definition in the
// cycle before the guard stops it, so the size of each compared pair grows
// with k, and the node count, which adds the pair sizes, is quadratic in k by
// design. This sharing needs every method to grow the type argument the same
// way: methods that grow it in different ways share nothing, and the work
// budget bounds them.
TEST_F(OverlapTest, ComplexityExpansiveCycles)
{
  std::string src = "class Box[T]\n" +
    expansive_source("ka", 2, 4, true) + expansive_source("kb", 8, 4, true) +
    expansive_source("ma", 2, 4, true) + expansive_source("mb", 2, 16, true) +
    expansive_source("kc", 2, 4, false) +
    expansive_source("kd", 8, 4, false) +
    expansive_source("mc", 2, 4, false) +
    expansive_source("md", 2, 16, false) +
    "interface Test\n"
    "  fun z[A](c_ka: CkaD0[A], i_ka: IkaD0[A], c_kb: CkbD0[A],\n"
    "    i_kb: IkbD0[A], c_ma: CmaD0[A], i_ma: ImaD0[A], c_mb: CmbD0[A],\n"
    "    i_mb: ImbD0[A], c_kc: CkcD0[A], i_kc: IkcD0[A], c_kd: CkdD0[A],\n"
    "    i_kd: IkdD0[A], c_mc: CmcD0[A], i_mc: ImcD0[A], c_md: CmdD0[A],\n"
    "    i_md: ImdD0[A])";

  TEST_COMPILE(src.c_str());

  // Far above what the small workloads need with the guard, so that without
  // it they stop instead of growing forever.
  size_t small_limit = 10000;

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_ka", "i_ka", "c_kb", "i_kb", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 32 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 32 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_ma", "i_ma", "c_mb", "i_mb", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_kc", "i_kc", "c_kd", "i_kd", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 32 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 32 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(small_limit);
    MEASURE_PAIR(INDETERMINATE, "c_mc", "i_mc", "c_md", "i_md", small,
      large);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
    ASSERT_LE(large.scans, 8 * small.scans);
    ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  }
}

// A ladder of levels 0 to d, named with `tag`. Each level has two kinds of
// definition, X and Y, each as a class and as an interface. Both forward
// methods lead to the next level's X and Y, and a back method leads to the
// previous level's definition of the same kind. No type argument grows, so
// revisits, not the guard, end every cycle.
static std::string ladder_source(const std::string& tag, int d)
{
  std::string src;

  for(int i = 0; i <= d; i++)
  {
    for(int side = 0; side < 2; side++)
    {
      for(int kind = 0; kind < 2; kind++)
      {
        std::string pre = ((side == 0) ? "C" : "J") + tag;
        std::string kn = (kind == 0) ? "X" : "Y";
        std::string tail = (side == 0) ? " ? => error\n" : " ?\n";
        src += ((side == 0) ? "class " : "interface ") + pre + kn +
          std::to_string(i) + "[A]\n";

        if(i < d)
        {
          src += "  fun nx(): " + pre + "X" + std::to_string(i + 1) + "[A]" +
            tail;
          src += "  fun ny(): " + pre + "Y" + std::to_string(i + 1) + "[A]" +
            tail;
        }

        if(i > 0)
          src += "  fun bk(): " + pre + kn + std::to_string(i - 1) + "[A]" +
            tail;

        src += "  fun id(): U8" + tail;
      }
    }
  }

  return src;
}

// A level's result rests on the frame of the level above it, through the back
// method. When that frame ends with MAYBE, the level's remembered result then
// rests on what that frame rested on, so reaching the level through its other
// parent uses it again. Each level is then compared a fixed number of times,
// against 2^d times without this rule.
TEST_F(OverlapTest, ComplexityLadder)
{
  std::string src = ladder_source("a", 8) + ladder_source("b", 32) +
    "interface Test\n"
    "  fun z[A](c8: CaX0[A], j8: JaX0[A], c32: CbX0[A], j32: JbX0[A])";

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(MAYBE, "c8", "j8", "c32", "j32", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.scans, 8 * small.scans);
  ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
}

// Two types nested d levels deep, named with `tag`. Level k of `l` is
// `P<k>[A<k>, ...]`, and level k of `r` is an alias for the union of
// `P<k>[U8, T]` and `P<k>[String, T]`, so each alternative binds A<k> another
// way. The innermost pair names every A<k> and ends in U8 against String, so
// every alternative is NO.
static std::string rebind_source(const std::string& tag, int d)
{
  std::string decls;
  std::string lb = "U8";
  std::string rb = "String";
  std::string tps;

  for(int k = d; k >= 1; k--)
  {
    std::string ks = tag + std::to_string(k);
    decls += "class B" + ks + "[X, Y]\nclass P" + ks + "[X, Y]\n" +
      "type R" + ks + "[T] is (P" + ks + "[U8, T] | P" + ks +
      "[String, T])\n";
    lb = "B" + ks + "[A" + ks + ", " + lb + "]";
    rb = "B" + ks + "[A" + ks + ", " + rb + "]";
    tps += std::string(tps.empty() ? "" : ", ") + "A" + ks;
  }

  std::string l = "Box[" + lb + "]";
  std::string r = "Box[" + rb + "]";

  for(int k = 1; k <= d; k++)
  {
    std::string ks = tag + std::to_string(k);
    l = "P" + ks + "[A" + ks + ", " + l + "]";
    r = "R" + ks + "[" + r + "]";
  }

  return decls + "interface Test" + tag + "\n  fun z[" + tps + "](l" + tag +
    ": " + l + ", r" + tag + ": " + r + ")\n";
}

// Each alternative binds A<k> another way. A step that only finds two type
// parameters in the same class reads how the classes are linked, not their
// bindings, so the NO results found below the first alternative are used
// again in the second. Without that, each level doubles the work in one
// argument order.
TEST_F(OverlapTest, ComplexityRebindingAlternatives)
{
  std::string src = "class Box[T]\n" + rebind_source("a", 4) +
    rebind_source("b", 16);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "la", "ra", "lb", "rb", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.scans, 8 * small.scans);
  ASSERT_LE(large_reversed.scans, 8 * small_reversed.scans);
  ASSERT_LE(large.occurs_visits, 8 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 8 * small_reversed.occurs_visits);

  // The pairs and the read sets grow with d, so the nodes and the
  // validations are quadratic by design.
  ASSERT_LE(large.nodes, 32 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 32 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
}

// k classes and k interfaces in a cycle, named with `tag`, each with m
// methods. Method n returns the next definition of its kind applied to
// `W<n>[A]`, so each method grows the type argument another way, and no two
// methods' steps give the same pair.
static std::string growth_source(const std::string& tag, int k, int m)
{
  std::string src;

  for(int n = 0; n < m; n++)
    src += "class W" + tag + std::to_string(n) + "[T]\n";

  for(int j = 0; j < k; j++)
  {
    std::string next = std::to_string((j + 1) % k);

    for(int side = 0; side < 2; side++)
    {
      std::string pre = ((side == 0) ? "C" : "I") + tag;
      src += ((side == 0) ? "class " : "interface ") + pre +
        std::to_string(j) + "[A]\n";

      for(int n = 0; n < m; n++)
      {
        std::string ns = std::to_string(n);
        src += "  fun e" + ns + "(): " + pre + next + "[W" + tag + ns +
          "[A]] ?" + ((side == 0) ? " => error\n" : "\n");
      }
    }
  }

  return src;
}

// k classes and k interfaces in a cycle, named with `tag`, whose methods
// return the next definition of their kind applied to tuples that grow the
// type argument in different ways, as zip and enumerate do.
static std::string zip_source(const std::string& tag, int k)
{
  const char* sigs[] = {
    "[B](): NEXT[(A, B)]",
    "[B](): NEXT[(B, A)]",
    "[B, C](): NEXT[(A, B, C)]",
    "[B, C, D](): NEXT[(A, B, C, D)]",
    "(): NEXT[(USize, A)]",
    NULL
  };

  std::string src;

  for(int j = 0; j < k; j++)
  {
    for(int side = 0; side < 2; side++)
    {
      std::string pre = ((side == 0) ? "CZ" : "IZ") + tag;
      std::string next = pre + std::to_string((j + 1) % k);
      std::string tail = (side == 0) ? " ? => error\n" : " ?\n";
      src += ((side == 0) ? "class " : "interface ") + pre +
        std::to_string(j) + "[A]\n";

      for(int n = 0; sigs[n] != NULL; n++)
      {
        std::string sig = sigs[n];
        sig.replace(sig.find("NEXT"), 4, next);
        src += "  fun g" + std::to_string(n) + sig + tail;
      }
    }
  }

  return src;
}

// Each method grows the type argument another way, so the guard stops each
// chain but the chains don't share remembered results, and the work grows
// exponentially with k. The work budget stops the larger ones with
// INDETERMINATE.
TEST_F(OverlapTest, BudgetStopsGrowingCycles)
{
  std::string src = growth_source("a", 2, 2) + growth_source("b", 2, 3) +
    growth_source("c", 3, 3) + zip_source("z", 2) +
    "interface Test\n"
    "  fun z[A](ca: Ca0[A], ia: Ia0[A], cb: Cb0[A], ib: Ib0[A],\n"
    "    cc: Cc0[A], ic: Ic0[A], cz: CZz0[A], iz: IZz0[A])";

  TEST_COMPILE(src.c_str());

  // The guard stops every chain within the budget.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "ca", "ia", false));

  // These need more than the budget.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "cb", "ib", true));
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "cc", "ic", true));
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "cz", "iz", true));
}

// The type arguments of a chain of k levels of intersections, named with
// `tag`. A0 and B0 are bound to C, A<j> to `(A<j-1> & B<j-1>)` and B<j> to
// A<j>, so A<k> reaches C 2^k times through the bindings. The last position
// compares A<k> with an interface, which flattens A<k>'s intersection.
static std::string flat_source(const std::string& tag, int k)
{
  std::string foo = "Foo" + tag;
  std::string tps;
  std::string a = foo + "[A0, B0, ";
  std::string b = foo + "[C" + tag + ", C" + tag + ", ";

  for(int j = 0; j <= k; j++)
  {
    std::string js = std::to_string(j);
    tps += std::string((j == 0) ? "" : ", ") + "A" + js + ", B" + js;

    if(j > 0)
    {
      std::string prev = std::to_string(j - 1);
      a += "A" + js + ", B" + js + ", ";
      b += "(A" + prev + " & B" + prev + "), A" + js + ", ";
    }
  }

  a += "A" + std::to_string(k) + "]";
  b += "I" + tag + "]";

  std::string src = "class " + foo + "[";

  for(int i = 0; i < 2 * (k + 1) + 1; i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  return src + "]\n"
    "interface I" + tag + "\n  fun m(): None\n"
    "class C" + tag + "\n  fun m(): None => None\n"
    "interface Test" + tag + "\n  fun z[" + tps + "](a" + tag + ": " + a +
    ", b" + tag + ": " + b + ")\n";
}

// An intersection is compared through the members its bindings reach, and
// each class's binding is flattened once, so the work grows with k, not with
// 2^k. Each bind's occurs check walks the bindings so far, so occurs visits
// are quadratic by design, and so are the validations of the remembered
// results along the chain.
TEST_F(OverlapTest, ComplexityFlattenedIntersections)
{
  std::string src = flat_source("a", 5) + flat_source("b", 20);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "aa", "ba", "ab", "bb", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
  ASSERT_LE(large.occurs_visits, 32 * small.occurs_visits);
  ASSERT_LE(large_reversed.occurs_visits, 32 * small_reversed.occurs_visits);
  ASSERT_LE(large.scans, 32 * small.scans);
  ASSERT_LE(large_reversed.scans, 32 * small_reversed.scans);
}

// n type parameters linked in a chain, named with `tag`; the last is bound to
// a tuple of w `Box[Box[U8]]`, and a union of all of them is compared with a
// union of two other classes. Every comparison of a type parameter in the
// union reaches the large tuple through the chain, mostly through
// remembered results.
static std::string wide_tuple_source(const std::string& tag, int n, int w)
{
  std::string x = "(";

  for(int i = 0; i < w; i++)
    x += std::string((i == 0) ? "" : ", ") + "Box[Box[U8]]";

  x += ")";

  std::string tps;
  std::string args_b;

  for(int i = 1; i <= n; i++)
  {
    tps += std::string((i == 1) ? "" : ", ") + "T" + std::to_string(i);

    if(i > 1)
      args_b += "T" + std::to_string(i) + ", ";
  }

  std::string src = "class Foo" + tag + "[";

  for(int i = 0; i < n; i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  std::string tps_union = tps;
  size_t pos = 0;

  while((pos = tps_union.find(", ", pos)) != std::string::npos)
    tps_union.replace(pos, 2, " | ");

  return src + "]\nclass Y1" + tag + "\nclass Y2" + tag + "\n"
    "interface Test" + tag + "\n  fun z[" + tps + "](a" + tag + ": (Foo" +
    tag + "[" + tps + "], (" + tps_union + ")), b" + tag + ": (Foo" + tag +
    "[" + args_b + x + "], (Y1" + tag + " | Y2" + tag + ")))\n";
}

// Each relation step counts the size of its pair before it hashes the pair,
// including a step that a remembered result answers. So the count grows with
// the size of the pairs: about linearly from w = 8 to w = 32. With w = 32, the
// steps that remembered results answer hold the large tuple, so going from
// n = 10 to n = 40 about doubles the time, and the count must grow by at
// least half as well.
TEST_F(OverlapTest, ComplexityLargePairs)
{
  std::string src = "class Box[T]\n" + wide_tuple_source("p", 10, 8) +
    wide_tuple_source("q", 10, 32) + wide_tuple_source("r", 40, 32);

  TEST_COMPILE(src.c_str());

  {
    MEASURE_PAIR(NO, "ap", "bp", "aq", "bq", small, large);
    ASSERT_GE(large.nodes, 2 * small.nodes);
    ASSERT_GE(large_reversed.nodes, 2 * small_reversed.nodes);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(NO, "aq", "bq", "ar", "br", small, large);
    ASSERT_GE(2 * large.nodes, 3 * small.nodes);
    ASSERT_GE(2 * large_reversed.nodes, 3 * small_reversed.nodes);
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());
  }
}

// d levels of a class and an interface, named with `tag`, each with a method
// that returns its type argument. The type arguments of `a` bind T<i> to
// `Cd<i>[T<i-1>]` and S<i> to `Wd<i>[S<i-1>]`, so comparing T<d> with S<d>
// descends d levels, and each level's remembered result reads the classes
// of every level below it.
static std::string deep_source(const std::string& tag, int d)
{
  std::string src;
  std::string a;
  std::string b;
  std::string tps;

  for(int i = 1; i <= d; i++)
  {
    std::string is = std::to_string(i);
    src += "class Cd" + tag + is + "[A]\n  fun f(): A ? => error\n";
    src += "interface Wd" + tag + is + "[A]\n  fun f(): A ?\n";
  }

  for(int i = d; i >= 1; i--)
  {
    std::string is = std::to_string(i);
    std::string prev = std::to_string(i - 1);
    a += "T" + is + ", ";
    b += "Cd" + tag + is + "[T" + prev + "], ";
  }

  a += "T0, ";
  b += "U8, ";

  for(int i = d; i >= 1; i--)
  {
    std::string is = std::to_string(i);
    std::string prev = std::to_string(i - 1);
    a += "S" + is + ", ";
    b += "Wd" + tag + is + "[S" + prev + "], ";
  }

  a += "S0";
  b += "String";

  for(int i = 0; i <= d; i++)
    tps += std::string((i == 0) ? "" : ", ") + "T" + std::to_string(i);

  for(int i = 0; i <= d; i++)
    tps += ", S" + std::to_string(i);

  src += "class Foo" + tag + "[";

  for(int i = 0; i < 2 * (d + 1); i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  std::string ds = std::to_string(d);
  return src + "]\ninterface Test" + tag + "\n  fun z[" + tps + "](a" + tag +
    ": (Foo" + tag + "[" + a + "], T" + ds + "), b" + tag + ": (Foo" + tag +
    "[" + b + "], S" + ds + "))\n";
}

// A remembered result copies the read set of its frame, which grows with the
// depth, so the validations, which count the copies, are quadratic by design.
TEST_F(OverlapTest, ComplexityDeepReadSets)
{
  std::string src = deep_source("p", 10) + deep_source("q", 40);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "ap", "bp", "aq", "bq", small, large);
  ASSERT_LE(large.steps, 8 * small.steps);
  ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  ASSERT_LE(large.nodes, 8 * small.nodes);
  ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  ASSERT_LE(large.validations, 32 * small.validations);
  ASSERT_LE(large_reversed.validations, 32 * small_reversed.validations);
}

// A class with m methods and an interface, named with `tag`, with the same m
// methods and one more, and a union of n instantiations of the class with
// different type arguments. Every member of the union misses the interface's
// last method.
static std::string missing_source(const std::string& tag, int m, int n)
{
  std::string src = "class C" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8 => x\n";

  src += "interface I" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8\n";

  src += "  fun last(): U16\n";
  std::string u;

  for(int i = 0; i < n; i++)
  {
    std::string d = "D" + tag + std::to_string(i);
    src += "class " + d + "\n";
    u += std::string((i == 0) ? "" : " | ") + "C" + tag + "[(A | " + d + ")]";
  }

  return src + "interface Test" + tag + "\n  fun z[A](a" + tag + ": (" + u +
    "), b" + tag + ": I" + tag + "[A])\n";
}

// The check for a method that no provider has counts each method it
// examines, so its count grows with the number of methods. It depends only
// on the definitions, so a query runs it once for each pair of definitions:
// n members of the union with the same class cost little more than one.
TEST_F(OverlapTest, ComplexityMissingMethodChecks)
{
  std::string src = missing_source("m25", 25, 4) +
    missing_source("m100", 100, 4) + missing_source("n16", 100, 16);

  TEST_COMPILE(src.c_str());

  {
    MEASURE_PAIR(NO, "am25", "bm25", "am100", "bm100", small, large);
    ASSERT_GE(large.steps, 2 * small.steps);
    ASSERT_GE(large_reversed.steps, 2 * small_reversed.steps);
    ASSERT_LE(large.steps, 8 * small.steps);
    ASSERT_LE(large_reversed.steps, 8 * small_reversed.steps);
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(NO, "am100", "bm100", "an16", "bn16", small, large);

    // Four times the members would be four times the work if each member
    // repeated the check.
    ASSERT_LE(large.total(), 3 * small.total());
    ASSERT_LE(large_reversed.total(), 3 * small_reversed.total());
  }
}

// A tuple of k copies of `C[D]` against k copies of `I[D]`, named with `tag`.
// C has the m methods of I, so each element pair is a subtype.
static std::string closed_tuple_source(const std::string& tag, int m, int k)
{
  std::string src = "class D" + tag + "\nclass C" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8 => x\n";

  src += "interface I" + tag + "[T]\n";

  for(int i = 0; i < m; i++)
    src += "  fun m" + std::to_string(i) + "(x: U8): U8\n";

  std::string c = "C" + tag + "[D" + tag + "]";
  std::string i = "I" + tag + "[D" + tag + "]";
  std::string a = c;
  std::string b = i;

  if(k > 1)
  {
    a = "(" + c;
    b = "(" + i;

    for(int j = 1; j < k; j++)
    {
      a += ", " + c;
      b += ", " + i;
    }

    a += ")";
    b += ")";
  }

  return src + "interface Test" + tag + "\n  fun z(a" + tag + ": " + a +
    ", b" + tag + ": " + b + ")\n";
}

// A pair that holds no type parameter goes to subtype.c, and the engine
// counts the work that subtype.c reports, which grows with the interface's
// methods. Each distinct pair goes to subtype.c once per query,
// so k copies of a pair cost little more than one.
TEST_F(OverlapTest, ComplexityClosedPairs)
{
  std::string src = closed_tuple_source("m25", 25, 1) +
    closed_tuple_source("m100", 100, 1) + closed_tuple_source("k4", 25, 4);

  TEST_COMPILE(src.c_str());

  {
    MEASURE_PAIR(MAYBE, "am25", "bm25", "am100", "bm100", small, large);
    ASSERT_GE(large.nodes, 2 * small.nodes);
    ASSERT_GE(large_reversed.nodes, 2 * small_reversed.nodes);
    ASSERT_LE(large.nodes, 8 * small.nodes);
    ASSERT_LE(large_reversed.nodes, 8 * small_reversed.nodes);
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(MAYBE, "am25", "bm25", "ak4", "bk4", small, large);
    ASSERT_LE(large.total(), 2 * small.total());
    ASSERT_LE(large_reversed.total(), 2 * small_reversed.total());
  }
}

// k classes D and k interfaces J, named with `tag`, whose methods each take
// w parameters of type U8 and return the next one, ending in U8 and String.
// n classes C each return the first D, and the interface I returns the first
// J. Each C against I is a pair that holds no type parameter, which subtype.c
// checks through the whole chain.
static std::string closed_chain_source(const std::string& tag, int n, int k,
  int w = 0)
{
  std::string f = "\n  fun f(";

  for(int p = 0; p < w; p++)
    f += std::string((p == 0) ? "" : ", ") + "p" + std::to_string(p) + ": U8";

  f += "): ";
  std::string src;

  for(int j = 0; j < k; j++)
  {
    std::string d = "D" + tag + "N" + std::to_string(j);
    std::string i = "J" + tag + "N" + std::to_string(j);
    std::string next = std::to_string(j + 1);

    if(j + 1 < k)
    {
      src += "class " + d + f + "D" + tag + "N" + next + " => D" + tag + "N" +
        next + "\n";
      src += "interface " + i + f + "J" + tag + "N" + next + "\n";
    } else {
      src += "class " + d + f + "U8 => 0\n";
      src += "interface " + i + f + "String\n";
    }
  }

  std::string first_d = "D" + tag + "N0";
  src += "interface I" + tag + f + "J" + tag + "N0\n";
  std::string u;

  for(int c = 0; c < n; c++)
  {
    std::string name = "C" + tag + "N" + std::to_string(c);
    src += "class " + name + f + first_d + " => " + first_d + "\n";
    u += ((c == 0) ? "" : " | ") + name;
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    "N0, i" + tag + ": I" + tag + ", u" + tag + ": (" + u + "))\n";
}

// k classes C and k interfaces I in a cycle, named with `tag`, each with a
// method that returns the next one of its kind applied to its type argument
// wrapped in W. `C0[U8]` against `I0[U16]` holds no type parameter, and
// subtype.c's check of it goes around the cycle with type arguments that grow
// at each step until its guard stops it.
static std::string closed_cycle_source(const std::string& tag, int k)
{
  std::string src = "class W" + tag + "[T]\n";

  for(int j = 0; j < k; j++)
  {
    std::string next = std::to_string((j + 1) % k);

    for(int side = 0; side < 2; side++)
    {
      std::string kind = (side == 0) ? "C" : "I";
      std::string name = kind + tag + "N" + std::to_string(j);
      src += std::string((side == 0) ? "class " : "interface ") + name +
        "[A]\n";
      src += "  fun e(): " + kind + tag + "N" + next + "[W" + tag + "[A]] ?" +
        ((side == 0) ? " => error\n" : "\n");
    }
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    "N0[U8], i" + tag + ": I" + tag + "N0[U16])\n";
}

// A pair that holds no type parameter can lead subtype.c through a cycle of
// definitions whose type arguments grow at each step, so the work of each
// step grows with the cycle's length, and the engine's count of subtype.c's
// work grows with its square. subtype.c's guard stops the check, which gives
// INDETERMINATE. Each type has one method: with two, subtype.c's check takes
// time exponential in the cycle's length (ponylang/ponyc#8091).
TEST_F(OverlapTest, ComplexityClosedPairCycle)
{
  std::string src = closed_cycle_source("k5", 5) +
    closed_cycle_source("k20", 20);

  TEST_COMPILE(src.c_str());

  OverlapCounts small = measure(type_of("ck5"), type_of("ik5"), &opt);
  ASSERT_EQ(OVERLAP_INDETERMINATE, small.result);
  ASSERT_FALSE(overlap_limit_hit());
  overlap_set_work_limit(64 * small.total());
  OverlapCounts large = measure(type_of("ck20"), type_of("ik20"), &opt);
  ASSERT_EQ(OVERLAP_INDETERMINATE, large.result);
  ASSERT_FALSE(overlap_limit_hit());

  ASSERT_GE(large.total(), 8 * small.total());
  ASSERT_LE(large.total(), 32 * small.total());
  ASSERT_TRUE(counts_within(large, small, 32));
}

// The engine counts the work subtype.c reports for each pair that holds no
// type parameter, including the work on definitions that the pair doesn't
// name. So the count of one such pair grows with the chain behind it, and a
// union of such pairs stops at the first pair after the work limit.
// subtype.c scans its stack of checks in progress at each step, so its work
// is quadratic in the chain's length by design.
TEST_F(OverlapTest, ComplexityClosedPairChains)
{
  std::string src = closed_chain_source("k25", 1, 25) +
    closed_chain_source("k100", 40, 100);

  TEST_COMPILE(src.c_str());

  OverlapCounts small = measure(type_of("ck25"), type_of("ik25"), &opt);
  ASSERT_EQ(OVERLAP_NO, small.result);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapCounts large = measure(type_of("ck100"), type_of("ik100"), &opt);
  ASSERT_EQ(OVERLAP_NO, large.result);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapCounts large_reversed =
    measure(type_of("ik100"), type_of("ck100"), &opt);
  ASSERT_EQ(OVERLAP_NO, large_reversed.result);
  ASSERT_FALSE(overlap_limit_hit());

  ASSERT_GE(large.total(), 5 * small.total());
  ASSERT_LE(large.total(), 32 * small.total());
  ASSERT_TRUE(counts_within(large, small, 32));

  // The union has 40 members, and the limit is 8 pairs' work.
  size_t pair = std::max(large.total(), large_reversed.total());
  size_t limit = 8 * pair;
  overlap_set_work_limit(limit);
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "uk100", "ik100",
    true));
  ASSERT_LT(measure(type_of("uk100"), type_of("ik100"), &opt).total(),
    limit + (2 * pair));
  ASSERT_LT(measure(type_of("ik100"), type_of("uk100"), &opt).total(),
    limit + (2 * pair));
}

// subtype.c's work count includes the nodes of each method that it reifies
// to compare two methods. So a chain whose methods take 8 parameters counts
// more than a chain of the same length whose methods take 1.
TEST_F(OverlapTest, ComplexityClosedPairSignatures)
{
  std::string src = closed_chain_source("w1", 1, 10, 1) +
    closed_chain_source("w8", 1, 10, 8);

  TEST_COMPILE(src.c_str());

  MEASURE_PAIR(NO, "cw1", "iw1", "cw8", "iw8", narrow, wide);
  ASSERT_GE(wide.total(), 2 * narrow.total());
  ASSERT_GE(wide_reversed.total(), 2 * narrow_reversed.total());
  ASSERT_LE(wide.total(), 8 * narrow.total());
  ASSERT_LE(wide_reversed.total(), 8 * narrow_reversed.total());
}

// k classes D[A] and k interfaces J[A], named with `tag`, whose methods each
// take 8 parameters of type U8 and return the next one applied to A, ending
// in U8 and String. When `group` is true, each class's method is a method
// group: a default and a specialization for `A <: U8` with the same
// signature. The class C's method returns D0[U8], and the interface I's
// method returns J0[U8]. C against I is a pair that holds no type parameter,
// which subtype.c checks through the whole chain.
static std::string group_chain_source(const std::string& tag, int k,
  bool group)
{
  std::string f = "\n  fun f(";

  for(int p = 0; p < 8; p++)
    f += std::string((p == 0) ? "" : ", ") + "p" + std::to_string(p) + ": U8";

  f += "): ";
  std::string g = " iftype A <: U8";
  std::string src;

  for(int j = 0; j < k; j++)
  {
    std::string d = "D" + tag + "N" + std::to_string(j);
    std::string i = "J" + tag + "N" + std::to_string(j);
    std::string next_d = "D" + tag + "N" + std::to_string(j + 1) + "[A]";
    std::string next_i = "J" + tag + "N" + std::to_string(j + 1) + "[A]";
    std::string result = (j + 1 < k) ? next_d : "U8";
    std::string body = (j + 1 < k) ? next_d : "0";

    src += "class " + d + "[A]" + f + result + " => " + body;

    if(group)
      src += f + result + g + " => " + body;

    src += "\ninterface " + i + "[A]" + f +
      ((j + 1 < k) ? next_i : "String") + "\n";
  }

  std::string d0 = "D" + tag + "N0[U8]";
  src += "interface I" + tag + f + "J" + tag + "N0[U8]\n";
  src += "class C" + tag + f + d0 + " => " + d0 + "\n";
  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    ", i" + tag + ": I" + tag + ")\n";
}

// subtype.c's work count includes the nodes of each method of a method group
// that it reifies to pick the method to compare, the specializations as well
// as the default. So a chain whose classes' methods are groups counts more
// than the same chain with plain methods.
TEST_F(OverlapTest, ComplexityClosedPairGroupSignatures)
{
  std::string src = group_chain_source("p", 10, false) +
    group_chain_source("g", 10, true);

  TEST_COMPILE(src.c_str());

  OverlapCounts plain = measure(type_of("cp"), type_of("ip"), &opt);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapCounts plain_reversed = measure(type_of("ip"), type_of("cp"), &opt);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapCounts grouped = measure(type_of("cg"), type_of("ig"), &opt);
  ASSERT_FALSE(overlap_limit_hit());
  OverlapCounts grouped_reversed = measure(type_of("ig"), type_of("cg"),
    &opt);
  ASSERT_FALSE(overlap_limit_hit());

  ASSERT_EQ(OVERLAP_NO, plain.result);
  ASSERT_EQ(OVERLAP_NO, plain_reversed.result);
  ASSERT_EQ(OVERLAP_NO, grouped.result);
  ASSERT_EQ(OVERLAP_NO, grouped_reversed.result);

  // Each level of the grouped chain reifies one more method.
  ASSERT_GE(3 * grouped.total(), 4 * plain.total());
  ASSERT_GE(3 * grouped_reversed.total(), 4 * plain_reversed.total());
}

// k traits, named with `tag`, each of which provides the next with its type
// argument doubled: T1[A] is T2[(A, A)], and so on up to Tk. n classes C
// provide T1[U8]. Each C against the unrelated trait Z is a pair that holds
// no type parameter, and subtype.c's check of it reifies each trait in the
// chain, so it builds type arguments of up to 2^k elements.
static std::string doubling_chain_source(const std::string& tag, int n,
  int k)
{
  std::string t = "T" + tag + "N";
  std::string src = "trait Z" + tag + "\n";

  for(int j = 1; j < k; j++)
    src += "trait " + t + std::to_string(j) + "[A] is " + t +
      std::to_string(j + 1) + "[(A, A)]\n";

  src += "trait " + t + std::to_string(k) + "[A]\n";
  std::string u;

  for(int c = 0; c < n; c++)
  {
    std::string name = "C" + tag + "N" + std::to_string(c);
    src += "class " + name + " is " + t + "1[U8]\n";
    u += ((c == 0) ? "" : " | ") + name;
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    "N0, z" + tag + ": Z" + tag + ", u" + tag + ": (" + u + "))\n";
}

// k aliases, named with `tag`, each of which is the next applied to its type
// argument doubled: A1[X] is A2[(X, X)], and so on up to Ak[X] is X. When
// `in_super` is false, the class C's method returns A1[U8] and the interface
// I's method returns String; when it is true, C's method returns String and
// I's method returns A1[U8]. C against I is a pair that holds no type
// parameter, and subtype.c's check of it unfolds each alias in the chain, so
// it builds type arguments of up to 2^k elements.
static std::string doubling_alias_source(const std::string& tag, int k,
  bool in_super = false)
{
  std::string a = "A" + tag + "N";
  std::string src;

  for(int j = 1; j < k; j++)
    src += "type " + a + std::to_string(j) + "[X] is " + a +
      std::to_string(j + 1) + "[(X, X)]\n";

  src += "type " + a + std::to_string(k) + "[X] is X\n";

  if(in_super)
  {
    src += "class C" + tag + "\n  fun f(): String => \"\"\n";
    src += "interface I" + tag + "\n  fun f(): " + a + "1[U8]\n";
  } else {
    src += "class C" + tag + "\n  fun f(): " + a + "1[U8] => error\n";
    src += "interface I" + tag + "\n  fun f(): String\n";
  }

  return src + "interface Test" + tag + "\n  fun z(c" + tag + ": C" + tag +
    ", i" + tag + ": I" + tag + ")\n";
}

// subtype.c's work count includes the nodes of the trees that its checks
// build by reification and by unfolding aliases. Two more traits or aliases
// in a doubling chain make those trees four times as large, so the engine's
// count of the pair grows with them. A union of such pairs stops at the first
// pair after the work limit.
TEST_F(OverlapTest, ComplexityClosedPairBuiltTrees)
{
  std::string src = doubling_chain_source("k8", 1, 8) +
    doubling_chain_source("k10", 20, 10) + doubling_alias_source("a8", 8) +
    doubling_alias_source("a10", 10) + doubling_alias_source("s8", 8, true) +
    doubling_alias_source("s10", 10, true);

  TEST_COMPILE(src.c_str());

  {
    MEASURE_PAIR(NO, "ck8", "zk8", "ck10", "zk10", small, large);
    ASSERT_GE(large.total(), 3 * small.total());
    ASSERT_GE(large_reversed.total(), 3 * small_reversed.total());
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());

    // The union has 20 members, and the limit is 4 pairs' work.
    size_t pair = std::max(large.total(), large_reversed.total());
    size_t limit = 4 * pair;
    overlap_set_work_limit(limit);
    ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "uk10", "zk10",
      true));
    ASSERT_LT(measure(type_of("uk10"), type_of("zk10"), &opt).total(),
      limit + (2 * pair));
    ASSERT_LT(measure(type_of("zk10"), type_of("uk10"), &opt).total(),
      limit + (2 * pair));
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(NO, "ca8", "ia8", "ca10", "ia10", small, large);
    ASSERT_GE(large.total(), 3 * small.total());
    ASSERT_GE(large_reversed.total(), 3 * small_reversed.total());
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());
  }

  {
    overlap_set_work_limit(0);
    MEASURE_PAIR(NO, "cs8", "is8", "cs10", "is10", small, large);
    ASSERT_GE(large.total(), 3 * small.total());
    ASSERT_GE(large_reversed.total(), 3 * small_reversed.total());
    ASSERT_LE(large.total(), 8 * small.total());
    ASSERT_LE(large_reversed.total(), 8 * small_reversed.total());
  }
}

// A chain of n distinct classes and n distinct interfaces, named with `tag`,
// whose methods each return the next one. Neither a revisit nor the guard
// stops it, so each level holds one more relation step in progress.
static std::string method_chain_source(const std::string& tag, int n)
{
  std::string src;

  for(int i = 0; i < n; i++)
  {
    std::string c = "C" + tag + "N" + std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string i_name = "I" + tag + "N" + std::to_string(i);
    src += "class " + c + "[T]\n";

    if(i + 1 < n)
      src += "  fun f(): C" + tag + "N" + next + "[T] ? => error\n";
    else
      src += "  fun f(): U8 => 0\n";

    src += "interface " + i_name + "\n";

    if(i + 1 < n)
      src += "  fun f(): I" + tag + "N" + next + " ?\n";
    else
      src += "  fun f(): U16 ?\n";
  }

  return src + "interface Test" + tag + "\n  fun z[A](a" + tag + ": C" + tag +
    "N0[A], b" + tag + ": I" + tag + "N0)\n";
}

// The depth limit stops a chain longer than the limit with INDETERMINATE,
// before it can use up the C stack. A shorter chain still gives NO.
TEST_F(OverlapTest, DepthLimitStopsLongChains)
{
  std::string src = method_chain_source("p", 100) +
    method_chain_source("q", 3600);

  TEST_COMPILE(src.c_str());

  OverlapCounts shorter = measure(type_of("ap"), type_of("bp"), &opt);
  ASSERT_EQ(OVERLAP_NO, shorter.result);
  OverlapCounts reversed = measure(type_of("bp"), type_of("ap"), &opt);
  ASSERT_EQ(OVERLAP_NO, reversed.result);
  size_t limit = 64 * std::max(shorter.total(), reversed.total());
  overlap_set_work_limit(limit);

  // The longer chain stops within the work limit, so the depth limit stopped
  // it.
  ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, "aq", "bq", true));
  ASSERT_LT(measure(type_of("aq"), type_of("bq"), &opt).total(), limit);
  ASSERT_LT(measure(type_of("bq"), type_of("aq"), &opt).total(), limit);
}

// Four pairs, named with `tag`, each of which nests one kind of call n deep:
// tuples nested n deep that hold no type parameter, which relate decomposes
// one level at a time; a chain of n bindings, each naming the one before it,
// which the occurs check follows; aliases of intersections nested n deep,
// which flattening the intersection unfolds; and a chain of n aliases inside
// a type argument, which the check for a type that holds no type parameter
// unfolds.
static std::string nested_source(const std::string& tag, int n)
{
  std::string src = "class Bar" + tag + "[T]\nclass Foo" + tag + "[";

  for(int i = 0; i <= n; i++)
    src += std::string((i == 0) ? "" : ", ") + "X" + std::to_string(i);

  src += "]\n";

  std::string tuple_u8 = "U8";
  std::string tuple_string = "String";

  for(int i = 0; i < n; i++)
  {
    tuple_u8 = "(" + tuple_u8 + ", U8)";
    tuple_string = "(" + tuple_string + ", U8)";
  }

  std::string params;
  std::string occ_a = "Foo" + tag + "[";
  std::string occ_b = "Foo" + tag + "[";

  for(int i = 1; i <= n; i++)
  {
    std::string a = "A" + tag + "N" + std::to_string(i);
    params += a + ", ";
    occ_a += a + ", ";

    if(i == 1)
      occ_b += "U8, ";
    else
      occ_b += "Bar" + tag + "[A" + tag + "N" + std::to_string(i - 1) + "], ";
  }

  std::string last = "A" + tag + "N" + std::to_string(n);
  occ_a += last + "]";
  occ_b += "Bar" + tag + "[(" + last + ", U8)]]";

  src += "interface I" + tag + "\n  fun i(): U8\n";
  src += "interface J" + tag + "\n  fun i(): U8\n  fun j(): U8\n";
  src += "interface Box" + tag + "[T]\n";

  for(int i = 0; i < n; i++)
  {
    src += "type X" + tag + "N" + std::to_string(i) + "[Y] is (Box" + tag +
      "[Y] & X" + tag + "N" + std::to_string(i + 1) + "[Y])\n";
  }

  src += "type X" + tag + "N" + std::to_string(n) + "[Y] is (Box" + tag +
    "[Y] & I" + tag + ")\n";
  src += "class C" + tag + "[T]\n  fun f(): X" + tag + "N0[T] ? => error\n";
  src += "interface K" + tag + "\n  fun f(): J" + tag + " ?\n";

  for(int i = 0; i < n; i++)
  {
    src += "type T" + tag + "N" + std::to_string(i) + " is (T" + tag + "N" +
      std::to_string(i + 1) + ", U8)\n";
  }

  src += "type T" + tag + "N" + std::to_string(n) + " is U8\n";
  src += "class W" + tag + "[T]\n";

  return src + "interface Test" + tag + "\n  fun z[" + params + "Q](" +
    "tuple_u8" + tag + ": " + tuple_u8 + ", tuple_string" + tag + ": " +
    tuple_string + ", occ_a" + tag + ": " + occ_a + ", occ_b" + tag + ": " +
    occ_b + ", c" + tag + ": C" + tag + "[Q], k" + tag + ": K" + tag +
    ", walk_q" + tag + ": (W" + tag + "[T" + tag + "N0], Q), walk_u8" + tag +
    ": (W" + tag + "[T" + tag + "N0], U8))\n";
}

// Relation steps, the occurs check, flattening an intersection and the check
// for a type that holds no type parameter each nest a C call for each level
// they go down, and all of them count toward the depth limit. Each pair
// nested 20 deep finishes. Each one nested 200 deep stops with INDETERMINATE
// within a work limit of 64 times the shorter pair's count, so the depth
// limit stopped it.
TEST_F(OverlapTest, DepthLimitCountsNestedCalls)
{
  std::string src = nested_source("s", 20) + nested_source("l", 200);

  TEST_COMPILE(src.c_str());

  struct Shape
  {
    const char* a;
    const char* b;
    overlap_t shorter;
  };

  const Shape shapes[] = {
    {"tuple_u8", "tuple_string", OVERLAP_NO},
    {"occ_a", "occ_b", OVERLAP_NO},
    {"c", "k", OVERLAP_NO},
    {"walk_q", "walk_u8", OVERLAP_MAYBE},
  };

  for(const Shape& shape : shapes)
  {
    std::string sa = std::string(shape.a) + "s";
    std::string sb = std::string(shape.b) + "s";
    std::string la = std::string(shape.a) + "l";
    std::string lb = std::string(shape.b) + "l";

    overlap_set_work_limit(0);
    OverlapCounts shorter = measure(type_of(sa.c_str()), type_of(sb.c_str()),
      &opt);
    ASSERT_EQ(shape.shorter, shorter.result) << sa;
    ASSERT_FALSE(overlap_limit_hit()) << sa;
    OverlapCounts reversed = measure(type_of(sb.c_str()),
      type_of(sa.c_str()), &opt);
    ASSERT_EQ(shape.shorter, reversed.result) << sa;
    ASSERT_FALSE(overlap_limit_hit()) << sa;

    size_t limit = 64 * std::max(shorter.total(), reversed.total());
    overlap_set_work_limit(limit);
    ASSERT_TRUE(both_orders_stop(OVERLAP_INDETERMINATE, la.c_str(),
      lb.c_str(), true));
    ASSERT_LT(measure(type_of(la.c_str()), type_of(lb.c_str()), &opt).total(),
      limit) << la;
    ASSERT_LT(measure(type_of(lb.c_str()), type_of(la.c_str()), &opt).total(),
      limit) << la;
  }
}

// The concrete runtime types in `type`: a class, actor, primitive or struct
// with any type arguments, or a tuple of those, found as `type` itself or as
// a member of its unions and intersections, with aliases unfolded. Appends
// copies, which the caller frees.
static void collect_runtime_types(ast_t* type, std::vector<ast_t*>* out)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        collect_runtime_types(unfolded, out);
        ast_free_unattached(unfolded);
      }
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        collect_runtime_types(c, out);
      return;

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return;

      switch(ast_id(def))
      {
        case TK_CLASS:
        case TK_ACTOR:
        case TK_PRIMITIVE:
        case TK_STRUCT:
          out->push_back(ast_dup(type));
          return;

        default:
          return;
      }
    }

    case TK_TUPLETYPE:
    {
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(ast_id(c) != TK_NOMINAL)
          return;

        ast_t* def = (ast_t*)ast_data(c);

        if((def == NULL) || (ast_id(def) == TK_TRAIT) ||
          (ast_id(def) == TK_INTERFACE))
          return;
      }

      out->push_back(ast_dup(type));
      return;
    }

    default:
      return;
  }
}

// Whether `type` names the type parameter `typeparam`.
static bool names_typeparam(ast_t* type, ast_t* typeparam)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if((def != NULL) && (typeparam_root(def) == typeparam_root(typeparam)))
      return true;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(names_typeparam(c, typeparam))
      return true;
  }

  return false;
}

// Soundness: when the engine says NO for a generic pair, no substitution of
// witnesses for its type parameters lets one runtime type be a subtype of
// both sides. The witnesses include the unusual ones that make the engine's
// rules conservative: an intersection of two classes, a recursive alias that
// absorbs an intersection, a recursive alias through a union, structurally
// equal interfaces, an F-bounded class, `Any tag` and a tuple that a union
// with `Any tag` absorbs, type arguments with capabilities, a bare lambda
// type, `Pointer[None]`, which every bare type is a subtype of, a class that
// provides a trait and an interface, an alias whose body holds `^`, an
// interface with no methods, and an intersection of two primitives. Each
// pair marked to give NO reaches a rule that gives NO, and each pair has at
// least one substitution that meets the constraints.
TEST_F(OverlapTest, NoIsSoundForWitnessSubstitutions)
{
  const char* src =
    "class Box[T]\n"
    "class Wrap[T]\n"
    "class Pair[X, Y]\n"
    "class C1\n"
    "class C2\n"
    "trait TW\n"
    "class CTW is TW\n"
    "interface IE1\n"
    "  fun f(): U8\n"
    "interface IE2\n"
    "  fun f(): U8\n"
    "class CE\n"
    "  fun f(): U8 => 0\n"
    "interface Cmp[T]\n"
    "  fun cmp(t: T): Bool\n"
    "class FB is Cmp[FB]\n"
    "  fun cmp(t: FB): Bool => true\n"
    "type R is Wrap[(R & (R | U8))]\n"
    "type S is Pair[S, (S | U8)]\n"
    "class CMissing[A]\n"
    "  fun f(): A => error\n"
    "interface IMissing[B]\n"
    "  fun g(): B\n"
    "class CGet[A]\n"
    "  fun get(): A => error\n"
    "interface IGet[B]\n"
    "  fun get(): Wrap[B]\n"
    "interface JFG\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"
    "type SA is String\n"
    "class CBare[A]\n"
    "  fun f(): @{(A): None} ? => error\n"
    "interface IPtr[B]\n"
    "  fun f(): Pointer[B] ?\n"
    "trait TG[X]\n"
    "interface IG[X]\n"
    "  fun f(): X\n"
    "class CTG is TG[U8]\n"
    "  fun f(): U8 => 0\n"
    "type SE is String iso^\n"
    "interface Phantom[X]\n"
    "primitive P1\n"
    "primitive P2\n"
    "class CNP[A]\n"
    "  fun f(): A => error\n"
    "interface IP[B]\n"
    "  fun f(): B ?\n"
    "interface I1[X]\n"
    "  fun a(): X ?\n"
    "interface I2[X]\n"
    "  fun b(): X ?\n"
    "interface I12[X]\n"
    "  fun a(): X ?\n"
    "  fun b(): X ?\n"
    "class KU[A]\n"
    "  fun f(x: (I12[A] | U8)) => None\n"
    "interface J12[A]\n"
    "  fun f(x: (I1[A] & I2[A]))\n"
    "struct SG[X]\n"
    "  fun f(): U8 => 0\n"
    "class \\nosupertype\\ NSG[X]\n"
    "  fun f(): U8 => 0\n"
    "interface IAny\n"
    "  fun f(): Any ?\n"
    "trait TI\n"
    "interface ITI is TI\n"
    "class CITI[A] is ITI\n"
    "class CNew[A]\n"
    "  new create() => None\n"
    "interface INew[B]\n"
    "  fun create(): B\n"
    "class CParams[A]\n"
    "  fun f(x: A) => None\n"
    "interface IParams[B]\n"
    "  fun f()\n"
    "class CTypeParams[A]\n"
    "  fun f[Q](): A => error\n"
    "interface ITypeParams[B]\n"
    "  fun f(): B\n"
    "class CPart[A]\n"
    "  fun f(): A ? => error\n"
    "interface INoPart[B]\n"
    "  fun f(): B\n"
    "class CQ[A]\n"
    "  fun f(x: U8): A => error\n"
    "interface IQ[B]\n"
    "  fun f(x: (U8 | String)): B\n"
    "class CU[A]\n"
    "  fun f(): U8 => 0\n"
    "interface IU[B: String val]\n"
    "  fun f(): B\n"
    "class CN\n"
    "  fun f(): U8 => 0\n"
    "interface ITup[B]\n"
    "  fun f(): (B, U8)\n"

    "interface Witnesses\n"
    "  fun w(w_u8: U8, w_string: String, w_wrap_u8: Wrap[U8],\n"
    "    w_wrap_string: Wrap[String], w_tw: TW, w_ctw: CTW, w_ie1: IE1,\n"
    "    w_ie2: IE2, w_ce: CE, w_fb: FB, w_r: R, w_s: S,\n"
    "    w_c1: C1, w_c2: C2, w_c1_c2: (C1 & C2), w_none: None,\n"
    "    w_any: Any tag, w_tuple_any: (Any tag, U8), w_jfg: JFG,\n"
    "    w_wrap_iso: Wrap[String iso], w_wrap_tag: Wrap[String tag],\n"
    "    w_bare: @{(): None}, w_ptr_none: Pointer[None], w_ctg: CTG,\n"
    "    w_wrap_se: Wrap[SE], w_phantom: Phantom[U8], w_p1_p2: (P1 & P2))\n"

    "interface Test\n"
    "  fun z[A, B, X: C1, Y: C2, T: String val, V, W: TW]\n"
    "    (box_a: Box[A], wrap_b: Wrap[B], box_b: Box[B],\n"
    "     box_tuple_a: Box[(A, U8)], box_wrap_a: Box[Wrap[A]],\n"
    "     box_pair_a: Box[Pair[A, (A | U8)]],\n"
    "     box_wrap_tuple_a: Box[(Wrap[A], U8)],\n"
    "     c_missing_a: CMissing[A], i_missing_b: IMissing[B],\n"
    "     c_get_a: CGet[A], i_get_a: IGet[A],\n"
    "     box_wrap_t: Box[Wrap[T]], box_wrap_u8: Box[Wrap[U8]],\n"
    "     pair_aa: Pair[A, A], pair_wrap_a_u8: Pair[Wrap[A], U8],\n"
    "     box_x: Box[X], box_y: Box[Y], x: X, y: Y, a: A, b: B,\n"
    "     a_u8: (A | U8), b_string: (B | String), tuple_ab: (A, B),\n"
    "     tuple_ba: (B, A), box_any_tuple_a: Box[((A | Any tag), U8)],\n"
    "     box_b_tuple_a: Box[((A | B), U8)],\n"
    "     box_isect_tuple_a: Box[((A & B), U8)],\n"
    "     box_ie1_v: Box[(IE1 & V)], box_jfg: Box[JFG],\n"
    "     wrap_iso_alias: Wrap[String iso!], wrap_tag: Wrap[String tag],\n"
    "     wrap_trn_alias: Wrap[String trn!], wrap_box: Wrap[String box],\n"
    "     wrap_sa_eph: Wrap[SA iso^], wrap_iso: Wrap[String iso],\n"
    "     c_bare_a: CBare[A], i_ptr_b: IPtr[B], tg_a: TG[A], ig_b: IG[B],\n"
    "     pair_a_wrap_se: Pair[A, Wrap[SE]], tuple_a_u8: (A, U8),\n"
    "     tuple_a_u8_u8: (A, U8, U8),\n"
    "     cn: CN, itup_a: ITup[A], pair_a_u8: Pair[A, U8],\n"
    "     pair_a_u8_string: Pair[A, (U8 | String)], w_tp: W,\n"
    "     pair_a_wrap_eph: Pair[A, Wrap[String iso^]],\n"
    "     box_a_u8: Box[(A | U8)], box_u8_string: Box[(U8 | String)],\n"
    "     cnp_a: CNP[A], ip_b: IP[B], ku_a: KU[A], j12_a: J12[A],\n"
    "     sg_a: SG[A], nsg_a: NSG[A], ie1: IE1, bare_a: @{(A): None},\n"
    "     i_any: IAny, i_ptr_u8: IPtr[U8], box_ig_a: Box[IG[A]],\n"
    "     box_tg_b: Box[TG[B]], citi_a: CITI[A], ti: TI,\n"
    "     c_new_a: CNew[A], i_new_u8: INew[U8], c_params_a: CParams[A],\n"
    "     i_params_u8: IParams[U8], c_tparams_a: CTypeParams[A],\n"
    "     i_tparams_u8: ITypeParams[U8], c_part_a: CPart[A],\n"
    "     i_nopart_u8: INoPart[U8], cq_a: CQ[A], iq_u8: IQ[U8],\n"
    "     cu_a: CU[A], iu_t: IU[T], isect_tw_tg_a: (TW & TG[A]), ctw: CTW,\n"
    "     pair_u8_iso: Pair[U8, String iso],\n"
    "     pair_u8_val: Pair[U8, String val])";

  TEST_COMPILE(src);

  const char* witness_names[] = {"w_u8", "w_string", "w_wrap_u8",
    "w_wrap_string", "w_tw", "w_ctw", "w_ie1", "w_ie2", "w_ce", "w_fb", "w_r",
    "w_s", "w_c1", "w_c2", "w_c1_c2", "w_none", "w_any", "w_tuple_any",
    "w_jfg", "w_wrap_iso", "w_wrap_tag", "w_bare", "w_ptr_none",
    "w_ctg", "w_wrap_se", "w_phantom", "w_p1_p2", NULL};

  std::vector<ast_t*> witnesses;
  std::vector<ast_t*> universe;

  for(size_t i = 0; witness_names[i] != NULL; i++)
  {
    ast_t* w = type_of(witness_names[i]);
    ASSERT_NE((ast_t*)NULL, w);
    witnesses.push_back(w);
    collect_runtime_types(w, &universe);
  }

  ast_t* method = lookup_member("Test", "z");
  ASSERT_NE((ast_t*)NULL, method);
  ast_t* typeparams = ast_childidx(method, 2);
  size_t param_count = ast_childcount(typeparams);

  struct GenericPair
  {
    const char* a;
    const char* b;
    bool expect_no;
  };

  const GenericPair pairs[] = {
    {"box_a", "wrap_b", true},
    {"box_a", "box_b", false},
    {"box_a", "box_tuple_a", true},
    {"box_a", "box_wrap_a", false},
    {"box_a", "box_pair_a", false},
    {"box_a", "box_wrap_tuple_a", false},
    {"c_missing_a", "i_missing_b", true},
    {"c_get_a", "i_get_a", false},
    {"box_wrap_t", "box_wrap_u8", true},
    {"pair_aa", "pair_wrap_a_u8", true},
    {"box_x", "box_y", false},
    {"x", "y", true},
    {"a", "b", false},
    {"a_u8", "b_string", false},
    {"tuple_ab", "tuple_ba", false},
    {"box_a", "box_any_tuple_a", false},
    {"box_a", "box_b_tuple_a", false},
    {"box_a", "box_isect_tuple_a", false},
    {"box_ie1_v", "box_jfg", false},
    {"wrap_iso_alias", "wrap_tag", false},
    {"wrap_trn_alias", "wrap_box", false},
    {"wrap_sa_eph", "wrap_iso", false},
    {"c_bare_a", "i_ptr_b", false},
    {"tg_a", "ig_b", false},
    {"pair_a_wrap_se", "pair_a_wrap_eph", false},
    {"box_a_u8", "box_u8_string", false},
    {"cnp_a", "ip_b", false},
    {"ku_a", "j12_a", false},
    {"sg_a", "ie1", true},
    {"nsg_a", "ie1", true},
    {"bare_a", "ie1", true},
    {"c_bare_a", "i_any", true},
    {"c_bare_a", "i_ptr_u8", true},
    {"tuple_ab", "box_a", true},
    {"tuple_ab", "tg_a", true},
    {"tuple_ab", "ig_b", true},
    {"box_ig_a", "box_tg_b", true},
    {"citi_a", "ti", true},
    {"c_new_a", "i_new_u8", true},
    {"c_params_a", "i_params_u8", true},
    {"c_tparams_a", "i_tparams_u8", true},
    {"c_part_a", "i_nopart_u8", true},
    {"cq_a", "iq_u8", true},
    {"cu_a", "iu_t", true},
    {"isect_tw_tg_a", "ctw", true},
    {"pair_u8_iso", "pair_u8_val", true},
    {"tuple_a_u8", "tuple_a_u8_u8", true},
    {"cn", "itup_a", true},
    {"pair_a_u8", "pair_a_u8_string", true},
    {"w_tp", "ctw", false},
    {NULL, NULL, false}
  };

  size_t no_count = 0;
  size_t expected_no = 0;
  size_t guard_stops = 0;
  bool box_x_y_witnessed = false;

  for(size_t p = 0; pairs[p].a != NULL; p++)
  {
    ast_t* generic_a = type_of(pairs[p].a);
    ast_t* generic_b = type_of(pairs[p].b);
    overlap_t ab = could_overlap(generic_a, generic_b, &opt);
    overlap_t ba = could_overlap(generic_b, generic_a, &opt);

    if(pairs[p].expect_no)
    {
      EXPECT_EQ(OVERLAP_NO, ab) << pairs[p].a << " vs " << pairs[p].b;
      EXPECT_EQ(OVERLAP_NO, ba) << pairs[p].b << " vs " << pairs[p].a;
      expected_no++;
    }

    if((ab == OVERLAP_NO) || (ba == OVERLAP_NO))
      no_count++;

    // Only the type parameters the pair names vary. Each of the others takes
    // the first witness that meets its constraint.
    std::vector<size_t> varying;
    std::vector<size_t> fixed(param_count, 0);
    size_t k = 0;

    for(ast_t* tp = ast_child(typeparams); tp != NULL;
      tp = ast_sibling(tp), k++)
    {
      if(names_typeparam(generic_a, tp) || names_typeparam(generic_b, tp))
      {
        varying.push_back(k);
        continue;
      }

      for(size_t w = 0; w < witnesses.size(); w++)
      {
        ast_t* constraint = ast_childidx(tp, 1);

        if((ast_id(constraint) == TK_NONE) ||
          is_subtype_constraint(witnesses[w], constraint, NULL, &opt))
        {
          fixed[k] = w;
          break;
        }
      }
    }

    // Every substitution of witnesses for the varying type parameters, as the
    // digits of a number in base witnesses.size().
    size_t combos = 1;
    size_t valid = 0;

    for(size_t v = 0; v < varying.size(); v++)
      combos *= witnesses.size();

    for(size_t combo = 0; combo < combos; combo++)
    {
      std::vector<size_t> picks = fixed;
      size_t rest = combo;

      for(size_t v : varying)
      {
        picks[v] = rest % witnesses.size();
        rest /= witnesses.size();
      }

      ast_t* typeargs = ast_from(typeparams, TK_TYPEARGS);

      for(size_t pick : picks)
        ast_append(typeargs, ast_dup(witnesses[pick]));

      if(!check_constraints(method, typeparams, typeargs, false, &opt))
      {
        ast_free_unattached(typeargs);
        continue;
      }

      valid++;

      ast_t* ra = reify(generic_a, typeparams, typeargs, &opt, true);
      ast_t* rb = reify(generic_b, typeparams, typeargs, &opt, true);
      ASSERT_NE((ast_t*)NULL, ra);
      ASSERT_NE((ast_t*)NULL, rb);

      std::vector<ast_t*> candidates;
      collect_runtime_types(ra, &candidates);
      collect_runtime_types(rb, &candidates);

      bool witnessed = false;

      for(ast_t* c : universe)
        candidates.push_back(ast_dup(c));

      for(ast_t* c : candidates)
      {
        bool stopped_a = false;
        bool stopped_b = false;

        bool sub_a = is_subtype_ignore_cap_noting_guard(c, ra, &stopped_a,
          &opt);
        bool sub_b = sub_a &&
          is_subtype_ignore_cap_noting_guard(c, rb, &stopped_b, &opt);

        if(stopped_a || stopped_b)
          guard_stops++;

        if(sub_b)
        {
          witnessed = true;

          EXPECT_TRUE((ab != OVERLAP_NO) && (ba != OVERLAP_NO))
            << pairs[p].a << " vs " << pairs[p].b << " is NO, but "
            << ast_print_type(c, opt.strtab) << " is a subtype of "
            << ast_print_type(ra, opt.strtab) << " and of "
            << ast_print_type(rb, opt.strtab);
        }
      }

      if(witnessed && (std::string(pairs[p].a) == "box_x"))
        box_x_y_witnessed = true;

      for(ast_t* c : candidates)
        ast_free_unattached(c);

      ast_free_unattached(ra);
      ast_free_unattached(rb);
      ast_free_unattached(typeargs);
    }

    EXPECT_GT(valid, 0u) << pairs[p].a << " vs " << pairs[p].b;
  }

  for(ast_t* c : universe)
    ast_free_unattached(c);

  // The pairs marked to give NO must give it, and some substitution must
  // give `Box[X]` and `Box[Y]` a common runtime type. A subtype check that
  // subtype.c's guard stopped gives no answer either way.
  ASSERT_GE(no_count, expected_no);
  ASSERT_TRUE(box_x_y_witnessed);
  ASSERT_EQ(0u, guard_stops);
}
