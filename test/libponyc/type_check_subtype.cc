#include <gtest/gtest.h>
#include <algorithm>
#include <random>
#include <set>
#include <string>
#include <vector>
#include <platform.h>
#include <type/subtype.h>
#include <type/subtype_cache.h>
#include <type/alias.h>
#include <type/assemble.h>
#include <pass/expr.h>
#include <type/cap.h>
#include <type/guard.h>
#include <type/type_assume.h>
#include <type/typeparam.h>
#include <type/union_fold.h>
#include <type/viewpoint.h>
#include "ponyassert.h"
#include "util.h"

// Whether `sub` in Test.z is a subtype of `super` there. The check has to have
// an answer.
#define ASSERT_DECIDED(expected, sub, super) \
  { \
    bool stopped = true; \
    ASSERT_EQ(expected, is_subtype_noting_guard(type_of(sub), type_of(super), \
      &stopped, &opt)); \
    ASSERT_FALSE(stopped); \
  }

// The same, and the answer has to come from a finite check (see
// run_finite_check in subtype.c).
#define ASSERT_DECIDED_FINITELY(expected, sub, super) \
  { \
    size_t answers = subtype_finite_answers(); \
    ASSERT_DECIDED(expected, sub, super); \
    ASSERT_EQ(answers + 1, subtype_finite_answers()); \
  }

// Sets the limits of finite checks for as long as it exists.
class FiniteLimits
{
public:
  FiniteLimits(size_t work, size_t nodes)
    : _old(subtype_set_finite_limits({work, nodes}))
  {}

  ~FiniteLimits()
  {
    subtype_set_finite_limits(_old);
  }

  FiniteLimits(const FiniteLimits&) = delete;
  FiniteLimits& operator=(const FiniteLimits&) = delete;

private:
  finite_limits_t _old;
};

static bool frame_contains(errorframe_t frame, const char* text)
{
  for(errormsg_t* e = frame; e != NULL; e = e->frame)
  {
    if(strstr(e->msg, text) != NULL)
      return true;
  }

  return false;
}

// Asserts that the check of two types stops, and that no finite check has an
// answer.
#define ASSERT_STOPS(sub, super) \
  { \
    size_t answers = subtype_finite_answers(); \
    bool stopped = false; \
    ASSERT_FALSE(is_subtype_noting_guard(type_of(sub), type_of(super), \
      &stopped, &opt)); \
    ASSERT_TRUE(stopped); \
    ASSERT_EQ(answers, subtype_finite_answers()); \
  }

// Asserts that `check`, a statement, leaves the subtype assumption stack
// empty.
#define ASSERT_LEAVES_NO_ASSUMPTIONS(check) \
  { \
    check; \
    ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE)); \
  }

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

class SubTypeTest: public PassTest
{
protected:
  // The constraint, as written, of the type parameter that is the type of
  // `name`. An `&` in a constraint can combine types that can't be members of
  // one intersection type, such as two classes, or types with different
  // capabilities. Checking the type parameter itself reads its upper bound,
  // which leaves out the members that don't have the type parameter's
  // capability.
  ast_t* constraint_of(const char* name)
  {
    ast_t* type = type_of(name);
    pony_assert((type != NULL) && (ast_id(type) == TK_TYPEPARAMREF));
    return ast_childidx((ast_t*)ast_data(type), 1);
  }
};


// TODO: is_literal, is_known


TEST_F(SubTypeTest, IsSubTypeClassTrait)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3 is (T1 & T2)\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C3 is T3\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c3: C3, t1: T1, t2: T2, t3: T3)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("c1"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("t2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("t3"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("t1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("t2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("t3"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeClassInterface)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "interface I3\n"
    "  fun f()\n"
    "  fun g()\n"

    "class C1\n"
    "  fun f() => None\n"

    "class C3\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Z\n"
    "  fun z(c1: C1, c3: C3, i1: I1, i2: I2, i3: I3)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("c1"), type_of("i1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("i2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("i3"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("i1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("i2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("i3"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeClassClass)
{
  const char* src =
    "class C1\n"
    "  fun f() => None\n"

    "class C2\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Z\n"
    "  fun z(c1: C1, c2: C2)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("c1"), type_of("c1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("c2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c2"), type_of("c1"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeTraitTrait)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T1b\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3 is (T1 & T2)\n"

    "interface Test\n"
    "  fun z(t1: T1, t1b: T1b, t3: T3)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("t1"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("t3"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t3"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("t1b"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1b"), type_of("t1"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeInterfaceInterface)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"

    "interface I1b\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "interface I3 is (I1 & I2)\n"

    "interface Test\n"
    "  fun z(i1: I1, i1b: I1b, i3: I3)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("i1"), type_of("i1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("i1"), type_of("i3"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("i3"), type_of("i1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("i1"), type_of("i1b"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("i1b"), type_of("i1"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeTraitInterface)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "interface Test\n"
    "  fun z(i1: I1, i2: I2, t1: T1)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("t1"), type_of("i1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("i2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("i1"), type_of("t1"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypePrimitivePrimitive)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"

    "interface Test\n"
    "  fun z(p1: P1, p2: P2)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("p1"), type_of("p1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("p1"), type_of("p2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("p2"), type_of("p1"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypePrimitiveTrait)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "primitive P1\n"

    "primitive P2 is T2\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(p1: P1, p2: P2, t1: T1 box, t2: T2 box)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(is_subtype(type_of("p1"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("p1"), type_of("t2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("p2"), type_of("t1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("p2"), type_of("t2"), NULL, &opt));

  pass_opt_init(&opt);
}

TEST_F(SubTypeTest, IsSubTypeUnion)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3 is (T1 & T2)\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2 is T2\n"
    "  fun g() => None\n"

    "class C3 is T3\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, c3: C3,\n"
    "    t1: T1, t2: T2,\n"
    "    c1or2: (C1 | C2), t1or2: (T1 | T2))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("c1"), type_of("c1or2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c2"), type_of("c1or2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c3"), type_of("c1or2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1or2"), type_of("c1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c1or2"), type_of("c1or2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c1"), type_of("t1or2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1or2"), type_of("c1"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersect)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "trait T3 is (T1 & T2)\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2 is T2\n"
    "  fun g() => None\n"

    "class C3 is T3\n"
    "  fun f() => None\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z[V: (T1 val & T2 #read), R: (T1 ref & T2 #read)](\n"
    "    c1: C1, c2: C2, c3: C3,\n"
    "    t1: T1, t2: T2, t3: T3,\n"
    "    t1and2: (T1 & T2),\n"
    "    t3iso: T3 iso,\n"
    "    t3trn: T3 trn,\n"
    "    t1val: T1 val,\n"
    "    t1isoand2iso: (T1 iso & T2 iso),\n"
    "    t1trnand2trn: (T1 trn & T2 trn),\n"
    "    v: V, r: R)";

  TEST_COMPILE(src);

  // Only a constraint can combine two capabilities.
  ast_t* t1valand2read = constraint_of("v");
  ast_t* t1refand2read = constraint_of("r");

  pass_opt_t opt;
  pass_opt_init(&opt);


  // intersections of caps
  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("t1and2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("t1and2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t3"), type_of("t1and2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c3"), type_of("t1and2"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t1and2"), type_of("t1and2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1and2"), type_of("c3"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1val"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("t1val"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1"), t1refand2read, NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("t3iso"), t1refand2read, NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t3iso"), t1valand2read, NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t3trn"), t1refand2read, NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t3trn"), t1valand2read, NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("t1val"), t1valand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t1refand2read, type_of("t1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t1valand2read, type_of("t1val"), NULL, &opt));

  // ephemerals
  ast_t* t3isohat = consume_type(type_of("t3iso"), TK_NONE, true, NULL, &opt);
  ast_t* t3trnhat = consume_type(type_of("t3trn"), TK_NONE, true, NULL, &opt);
  ASSERT_TRUE(is_subtype(t3isohat, t1refand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t3isohat, t1valand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t3trnhat, t1refand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t3trnhat, t1valand2read, NULL, &opt));
  ast_free_unattached(t3isohat);
  ast_free_unattached(t3trnhat);

  ast_t* t1t2iso = consume_type(type_of("t1isoand2iso"), TK_NONE, true, NULL, &opt);
  ast_t* t1t2trn = consume_type(type_of("t1trnand2trn"), TK_NONE, true, NULL, &opt);
  ASSERT_TRUE(is_subtype(t1t2iso, t1refand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t1t2trn, t1refand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t1t2iso, t1valand2read, NULL, &opt));
  ASSERT_TRUE(is_subtype(t1t2trn, t1valand2read, NULL, &opt));
  ast_free_unattached(t1t2iso);
  ast_free_unattached(t1t2trn);

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectSubUnionMember)
{
  // An intersection is a subtype of a union when it is a subtype of one of
  // the union's members, even when no single element of the intersection
  // is.
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "interface I\n"
    "  fun f()\n"
    "  fun g()\n"

    "class C1\n"
    "class C2\n"

    "interface Test\n"
    "  fun z[X: (C1 box | C2 box), Y: (X & T2 box)](\n"
    "    t1valand2val: (T1 val & T2 val),\n"
    "    t1boxand2box: (T1 box & T2 box),\n"
    "    y: Y,\n"
    "    t1boxand2box_or_c1: ((T1 box & T2 box) | C1 box),\n"
    "    t1valand2val_or_c1: ((T1 val & T2 val) | C1 box),\n"
    "    i_or_c1: (I box | C1 box),\n"
    "    c1_or_c2: (C1 box | C2 box),\n"
    "    t1_or_c1: (T1 box | C1 box))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // A member of the union that the whole intersection is a subtype of.
  ASSERT_TRUE(is_subtype(type_of("t1valand2val"),
    type_of("t1boxand2box_or_c1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t1valand2val"), type_of("i_or_c1"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype(type_of("t1valand2val"), type_of("t1_or_c1"), NULL,
    &opt));

  // The members' capabilities still apply.
  ASSERT_FALSE(is_subtype(type_of("t1boxand2box"),
    type_of("t1valand2val_or_c1"), NULL, &opt));

  // No member of the union is a supertype of Y's upper bound, but the bound's
  // element X is a subtype of the whole union.
  ASSERT_TRUE(is_subtype(type_of("y"), type_of("c1_or_c2"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("t1valand2val"), type_of("c1_or_c2"), NULL,
    &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectInterface)
{
  const char* src =
    "interface I1\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "interface I3\n"
    "  fun f()\n"
    "  fun g()\n"

    "interface Test\n"
    "  fun z(i1: I1, i2: I2, i3: I3,\n"
    "    i1and2: (I1 & I2))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (I1 & I2) <: I3
  ASSERT_TRUE(is_subtype(type_of("i1and2"), type_of("i3"), NULL, &opt));

  // I3 <: (I1 & I2)
  ASSERT_TRUE(is_subtype(type_of("i3"), type_of("i1and2"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectClassesInterface)
{
  const char* src =
    "interface I\n"
    "  fun foo(): U32\n"
    "  fun bar(): U32\n"

    "class HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "class HasBar\n"
    "  fun bar(): U32 => 2\n"

    "interface Test\n"
    "  fun z[X: (HasFoo & HasBar)](i: I, foobar: X)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // X's upper bound, (HasFoo & HasBar), is a subtype of I: its members
  // together cover the interface.
  ASSERT_TRUE(is_subtype(type_of("foobar"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectPartialCoverage)
{
  const char* src =
    "interface I\n"
    "  fun foo(): U32\n"
    "  fun bar(): U32\n"
    "  fun baz(): U32\n"

    "trait HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "trait HasBar\n"
    "  fun bar(): U32 => 2\n"

    "interface Test\n"
    "  fun z(i: I, foobar: (HasFoo & HasBar))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (HasFoo & HasBar) is NOT <: I — baz() is missing
  ASSERT_FALSE(is_subtype(type_of("foobar"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectSingleMemberSatisfies)
{
  const char* src =
    "interface I\n"
    "  fun foo(): U32\n"

    "trait HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "trait HasBar\n"
    "  fun bar(): U32 => 2\n"

    "interface Test\n"
    "  fun z(i: I, foobar: (HasFoo & HasBar))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (HasFoo & HasBar) <: I — HasFoo alone covers I
  ASSERT_TRUE(is_subtype(type_of("foobar"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectCapMismatch)
{
  const char* src =
    "interface I\n"
    "  fun foo(): U32\n"
    "  fun bar(): U32\n"

    "trait HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "trait HasBar\n"
    "  fun bar(): U32 => 2\n"

    "interface Test\n"
    "  fun z(i: I, i_box: I box,\n"
    "    foobar: (HasFoo & HasBar),\n"
    "    foobar_tag: (HasFoo tag & HasBar tag))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (HasFoo ref & HasBar ref) <: I box — ref <: box
  ASSERT_TRUE(is_subtype(type_of("foobar"), type_of("i_box"), NULL, &opt));

  // (HasFoo tag & HasBar tag) is NOT <: I ref — tag is not <: ref
  ASSERT_FALSE(is_subtype(type_of("foobar_tag"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectThreeMembers)
{
  const char* src =
    "interface I\n"
    "  fun foo(): U32\n"
    "  fun bar(): U32\n"
    "  fun baz(): U32\n"

    "trait HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "trait HasBar\n"
    "  fun bar(): U32 => 2\n"

    "trait HasBaz\n"
    "  fun baz(): U32 => 3\n"

    "interface Test\n"
    "  fun z(i: I, foobarbaz: (HasFoo & HasBar & HasBaz))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (HasFoo & HasBar & HasBaz) <: I — three members collectively cover I
  ASSERT_TRUE(is_subtype(type_of("foobarbaz"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectSignatureMismatch)
{
  const char* src =
    "interface I\n"
    "  fun foo(): U32\n"

    "trait WrongFoo\n"
    "  fun foo(): U64 => 1\n"

    "trait RightFoo\n"
    "  fun foo(): U32 => 1\n"

    "interface Test\n"
    "  fun z(i: I,\n"
    "    wrong_only: (WrongFoo & RightFoo),\n"
    "    wrong_no_right: (WrongFoo & WrongFoo))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (WrongFoo & RightFoo) <: I — RightFoo has the compatible signature
  ASSERT_TRUE(is_subtype(type_of("wrong_only"), type_of("i"), NULL, &opt));

  // (WrongFoo & WrongFoo) is NOT <: I — no member has a compatible foo()
  ASSERT_FALSE(is_subtype(type_of("wrong_no_right"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeIntersectOfUnion)
{
  const char* src =
    "class C1\n"
    "class C2\n"
    "class C3\n"

    "interface Test\n"
    "  fun z[X: ((C1 | C2) & (C1 | C3))](c1: C1, c2: C2, c3: C3, x: X)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ast_t* iofu = constraint_of("x");
  ASSERT_TRUE(is_subtype(type_of("c1"), iofu, NULL, &opt));

  // ((C1 | C2) & (C1 | C3)) <: C1, because no type can be two of the classes.
  ASSERT_TRUE(is_subtype(iofu, type_of("c1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(iofu, type_of("c2"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeTuple)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2 is T2\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, t1: T1, t2: T2,\n"
    "    c1c2: (C1, C2), t1t1: (T1, T1), t1t2: (T1, T2), t2t1: (T2, T1))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("t1t1"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1t1"), type_of("t1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c1c2"), type_of("t1t2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1c2"), type_of("t2t1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t1t2"), type_of("t1t2"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t1t2"), type_of("c1c2"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeUnionOfTuple)
{
  const char* src =
    "class C1\n"
    "class C2\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2,\n"
    "    uoft3: ((C1, C1) | (C1, C2) | (C2, C1)),\n"
    "    uoft4: ((C1, C1) | (C1, C2) | (C2, C1) | (C2, C2)),\n"
    "    tofu: ((C1 | C2), (C1 | C2)))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // C1 <!: ((C1 | C2), (C1 | C2))
  ASSERT_FALSE(is_subtype(type_of("c1"), type_of("tofu"), NULL, &opt));

  // ((C1, C1) | (C1, C2) | (C2, C1) | (C2, C2)) <: ((C1 | C2), (C1 | C2))
  ASSERT_TRUE(is_subtype(type_of("uoft4"), type_of("tofu"), NULL, &opt));

  // ((C1, C1) | (C1, C2) | (C2, C1)) <: ((C1 | C2), (C1 | C2))
  ASSERT_TRUE(is_subtype(type_of("uoft3"), type_of("tofu"), NULL, &opt));

  // Subtyping doesn't distribute a tuple over the unions in its elements, so
  // ((C1 | C2), (C1 | C2)) <!: ((C1, C1) | (C1, C2) | (C2, C1) | (C2, C2))
  ASSERT_FALSE(is_subtype(type_of("tofu"), type_of("uoft4"), NULL, &opt));

  // ((C1 | C2), (C1 | C2)) <!: ((C1, C1) | (C1, C2) | (C2, C1))
  ASSERT_FALSE(is_subtype(type_of("tofu"), type_of("uoft3"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeCap)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "interface Test\n"
    "  fun z(c1iso: C1 iso, c1ref: C1 ref, c1val: C1 val,\n"
    "    c1box: C1 box, c1tag: C1 tag,\n"
    "    t1iso: T1 iso, t1ref: T1 ref, t1val: T1 val,\n"
    "    t1box: T1 box, t1tag: T1 tag)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE (is_subtype(type_of("c1iso"), type_of("t1iso"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1ref"), type_of("t1iso"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1val"), type_of("t1iso"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1box"), type_of("t1iso"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1tag"), type_of("t1iso"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("c1iso"), type_of("t1ref"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1ref"), type_of("t1ref"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1val"), type_of("t1ref"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1box"), type_of("t1ref"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1tag"), type_of("t1ref"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("c1iso"), type_of("t1val"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1ref"), type_of("t1val"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1val"), type_of("t1val"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1box"), type_of("t1val"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1tag"), type_of("t1val"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("c1iso"), type_of("t1box"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1ref"), type_of("t1box"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1val"), type_of("t1box"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1box"), type_of("t1box"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("c1tag"), type_of("t1box"), NULL, &opt));

  ASSERT_TRUE (is_subtype(type_of("c1iso"), type_of("t1tag"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1ref"), type_of("t1tag"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1val"), type_of("t1tag"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1box"), type_of("t1tag"), NULL, &opt));
  ASSERT_TRUE (is_subtype(type_of("c1tag"), type_of("t1tag"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeNosupertypeInterface)
{
  const char* src =
    "primitive \\nosupertype\\ P\n"

    "interface Test\n"
    "  fun z(p: P, a: Any val)";

  TEST_COMPILE(src);

  // Use the same pass_opt (and so the same interned-string table) that compiled
  // the code. is_subtype checks the `nosupertype` annotation by interning that
  // name and comparing it by pointer identity against the annotation already on
  // the AST. A fresh pass_opt would have a different table, so the comparison
  // would never match.
  ASSERT_FALSE(is_subtype(type_of("p"), type_of("a"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNoEligibleMember)
{
  const char* src =
    "class \\nosupertype\\ N1\n"
    "class \\nosupertype\\ N2\n"
    "struct S1\n"
    "struct S2\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[X: Any #any](x: X,\n"
    "    n1: N1, n2: N2, s1: S1, s2: S2, b1: @{(U32): U32},\n"
    "    b2: @{(U64): U64},\n"
    "    any: Any, empty: Empty, empty_tag: Empty tag, empty_val: Empty val)";

  TEST_COMPILE(src);

  // A program can't write an intersection type with these members, but an
  // iftype condition can narrow a type parameter's bound to one.
  ast_t* isects[] = {typeexpr_of(TK_ISECTTYPE, {"n1", "n1"}),
    typeexpr_of(TK_ISECTTYPE, {"n1", "n2"}),
    typeexpr_of(TK_ISECTTYPE, {"s1", "s2"}),
    typeexpr_of(TK_ISECTTYPE, {"s1", "n1"}),
    typeexpr_of(TK_ISECTTYPE, {"n1", "s1", "n2"}),
    typeexpr_of(TK_ISECTTYPE, {"b1", "b2"})};
  const char* supers[] = {"any", "empty", "empty_tag", "empty_val"};

  // No type argument fits two different classes or structs. As a constraint,
  // such an intersection is a subtype of every constraint.
  auto none_fits = [&](ast_t* sub)
  {
    return (sub != isects[0]) && (sub != isects[5]);
  };

  for(ast_t* sub : isects)
  {
    for(const char* super : supers)
    {
      SCOPED_TRACE(std::string(ast_print_type(sub, opt.strtab)) + " <: " +
        super);
      ASSERT_FALSE(is_subtype(sub, type_of(super), NULL, &opt));
      ASSERT_EQ(none_fits(sub),
        is_subtype_constraint(sub, type_of(super), NULL, &opt));
      ASSERT_FALSE(is_subtype_ignore_cap(sub, type_of(super), NULL, &opt));
    }
  }

  // `iftype` checks against a constraint such as `Any #any`.
  ast_t* any_any = ast_childidx((ast_t*)ast_data(type_of("x")), 1);

  for(ast_t* sub : isects)
  {
    SCOPED_TRACE(std::string(ast_print_type(sub, opt.strtab)) +
      " <: Any #any");
    ASSERT_EQ(none_fits(sub), is_subtype_constraint(sub, any_any, NULL, &opt));
  }

  // The members on their own aren't subtypes either.
  for(const char* sub : {"n1", "s1", "b1"})
  {
    for(const char* super : supers)
    {
      SCOPED_TRACE(std::string(sub) + " <: " + super);
      ASSERT_FALSE(is_subtype(type_of(sub), type_of(super), NULL, &opt));
    }
  }
}


TEST_F(SubTypeTest, IsSubTypeIgnoreCapIntersectNonNominalMembers)
{
  const char* src =
    "class \\nosupertype\\ N1\n"
    "class \\nosupertype\\ N2\n"
    "type TN1 is N1\n"
    "type TN2 is N2\n"
    "class C\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[A, B, TN: (TN1 & TN2), AB: (A & B), N1C: (N1 & C)](\n"
    "    tn: TN, ab: AB, n1c: N1C, this_n1: this->N1, any: Any,\n"
    "    empty: Empty)";

  TEST_COMPILE(src);

  // This check compares a type parameter as its constraint. A constraint
  // can't have a viewpoint in it.
  for(ast_t* sub : {type_of("tn"), type_of("ab"),
    typeexpr_of(TK_ISECTTYPE, {"this_n1", "this_n1"})})
  {
    for(const char* super : {"any", "empty"})
    {
      SCOPED_TRACE(std::string(ast_print_type(sub, opt.strtab)) + " <: " +
        super);
      ASSERT_FALSE(is_subtype_ignore_cap(sub, type_of(super), NULL, &opt));
    }
  }

  ASSERT_TRUE(is_subtype_ignore_cap(type_of("n1c"), type_of("empty"), NULL,
    &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectIneligibleMemberCapNotCounted)
{
  const char* src =
    "class T\n"
    "  fun box m(): U32 => 1\n"
    "struct SM\n"
    "  fun box m(): U32 => 1\n"
    "class \\nosupertype\\ NM\n"
    "  fun box m(): U32 => 1\n"
    "interface IR\n"
    "  fun ref m(): U32\n"
    "interface IV\n"
    "  fun box m(): U32\n"

    "interface Test\n"
    "  fun z(s: SM ref, t: T box, n: NM ref, b: @{(U32): U32},\n"
    "    ir: IR ref, ir_box: IR box, iv: IV val, iv_box: IV box)";

  TEST_COMPILE(src);

  // A program can't write an intersection type with these members, but an
  // iftype condition can narrow a type parameter's bound to one.
  // The struct or nosupertype member's `ref` doesn't make T's `box` a `ref`.
  // No type argument fits both members. So as a constraint, the intersection is
  // a subtype of every constraint.
  for(ast_t* sub : {typeexpr_of(TK_ISECTTYPE, {"s", "t"}),
    typeexpr_of(TK_ISECTTYPE, {"t", "s"}),
    typeexpr_of(TK_ISECTTYPE, {"n", "t"}),
    typeexpr_of(TK_ISECTTYPE, {"t", "n"})})
  {
    SCOPED_TRACE(ast_print_type(sub, opt.strtab));
    ASSERT_FALSE(is_subtype(sub, type_of("ir"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(sub, type_of("ir"), NULL, &opt));
    ASSERT_TRUE(is_subtype(sub, type_of("ir_box"), NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(sub, type_of("ir"), NULL, &opt));
  }

  // The bare lambda's `val` doesn't make T's `box` a `val`.
  for(ast_t* sub : {typeexpr_of(TK_ISECTTYPE, {"b", "t"}),
    typeexpr_of(TK_ISECTTYPE, {"t", "b"})})
  {
    SCOPED_TRACE(ast_print_type(sub, opt.strtab));
    ASSERT_FALSE(is_subtype(sub, type_of("iv"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(sub, type_of("iv"), NULL, &opt));
    ASSERT_TRUE(is_subtype(sub, type_of("iv_box"), NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(sub, type_of("iv"), NULL, &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectIneligibleMemberIsNeutral)
{
  // For each X and E below, (X & E) and (E & X) are subtypes of an interface
  // exactly when E is: X can't be a subtype of these interfaces on its own.
  // As a constraint, they are subtypes of every interface, because no type
  // argument fits both X and E.
  const char* ineligible[] = {"N1 ref", "N1 iso", "S1 ref", "S1 trn",
    "S1 val", "NM ref", "SM ref", "@{(U32): U32}"};
  const char* eligible[] = {"T box", "C ref", "C iso", "(T1 box & T2 box)",
    "(T1 ref & T2 ref)"};
  const char* supers[] = {"empty", "empty_tag", "any", "ir", "ir_box", "iv",
    "i2", "i2_box"};
  const size_t eligible_count = sizeof(eligible) / sizeof(eligible[0]);
  const size_t ineligible_count = sizeof(ineligible) / sizeof(ineligible[0]);

  std::string src =
    "class \\nosupertype\\ N1\n"
    "class \\nosupertype\\ NM\n"
    "  fun box m(): U32 => 1\n"
    "  fun box m1(): U32 => 1\n"
    "struct S1\n"
    "struct SM\n"
    "  fun box m(): U32 => 1\n"
    "  fun box m2(): U32 => 1\n"
    "class T\n"
    "  fun box m(): U32 => 1\n"
    "trait T1\n"
    "  fun box m1(): U32 => 1\n"
    "trait T2\n"
    "  fun box m2(): U32 => 1\n"
    "class C\n"
    "interface Empty\n"
    "interface IR\n"
    "  fun ref m(): U32\n"
    "interface IV\n"
    "  fun box m(): U32\n"
    "interface I2\n"
    "  fun box m1(): U32\n"
    "  fun box m2(): U32\n"

    "interface Test\n"
    "  fun z(empty: Empty, empty_tag: Empty tag, any: Any, ir: IR ref,\n"
    "    ir_box: IR box, iv: IV val, i2: I2 ref, i2_box: I2 box";

  for(size_t e = 0; e < eligible_count; e++)
    src += ",\n    e" + std::to_string(e) + ": " + eligible[e];

  for(size_t x = 0; x < ineligible_count; x++)
    src += ",\n    x" + std::to_string(x) + ": " + ineligible[x];

  src += ")";

  TEST_COMPILE(src.c_str());

  typedef bool (*check_fn)(ast_t*, ast_t*, errorframe_t*, pass_opt_t*);
  const check_fn checks[] = {is_subtype, is_subtype_constraint,
    is_subtype_ignore_cap};
  const char* check_names[] = {"is_subtype", "is_subtype_constraint",
    "is_subtype_ignore_cap"};

  size_t base_true = 0;
  size_t base_false = 0;

  for(size_t c = 0; c < sizeof(checks) / sizeof(checks[0]); c++)
  {
    for(size_t e = 0; e < eligible_count; e++)
    {
      std::string base = "e" + std::to_string(e);

      for(const char* super : supers)
      {
        bool expected = checks[c](type_of(base.c_str()), type_of(super),
          NULL, &opt);

        if(expected)
          base_true++;
        else
          base_false++;

        for(size_t x = 0; x < ineligible_count; x++)
        {
          std::string xname = "x" + std::to_string(x);

          for(const char* order : {"xe", "ex"})
          {
            // A program can't write an intersection type with these members,
            // but an iftype condition can narrow a type parameter's bound to
            // one.
            ast_t* sub = (order[0] == 'x') ?
              typeexpr_of(TK_ISECTTYPE, {xname.c_str(), base.c_str()}) :
              typeexpr_of(TK_ISECTTYPE, {base.c_str(), xname.c_str()});
            bool actual = checks[c](sub, type_of(super), NULL, &opt);

            EXPECT_EQ(expected || (checks[c] == is_subtype_constraint), actual)
              << check_names[c] << ": (" <<
              (order[0] == 'x' ? ineligible[x] : eligible[e]) << " & " <<
              (order[0] == 'x' ? eligible[e] : ineligible[x]) << ") <: " <<
              super;
          }
        }
      }
    }
  }

  ASSERT_GT(base_true, 0u);
  ASSERT_GT(base_false, 0u);
}


TEST_F(SubTypeTest, IsSubTypeIntersectIneligibleMemberProvidesNoMethod)
{
  const char* src =
    "class \\nosupertype\\ NM\n"
    "  fun box m(): U32 => 1\n"
    "struct SM\n"
    "  fun box m(): U32 => 1\n"
    "class C\n"
    "interface IR\n"
    "  fun ref m(): U32\n"

    "interface Test\n"
    "  fun z(n: NM ref, s: SM ref, c: C ref, ir: IR ref)";

  TEST_COMPILE(src);

  // A program can't write an intersection type with these members, but an
  // iftype condition can narrow a type parameter's bound to one. No type
  // argument fits both members. So as a constraint, it is a subtype of every
  // constraint.
  for(ast_t* sub : {typeexpr_of(TK_ISECTTYPE, {"n", "c"}),
    typeexpr_of(TK_ISECTTYPE, {"s", "c"})})
  {
    SCOPED_TRACE(ast_print_type(sub, opt.strtab));
    ASSERT_FALSE(is_subtype(sub, type_of("ir"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(sub, type_of("ir"), NULL, &opt));
    ASSERT_FALSE(is_subtype_ignore_cap(sub, type_of("ir"), NULL, &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectIneligibleMemberWithCombinedMethods)
{
  // In NFB's and FBN's upper bounds, HasFoo and HasBar together provide I's
  // methods, so only the aggregate structural check can make values of them
  // subtypes of I. As constraints, they are subtypes of every constraint,
  // because no type argument fits N1, HasFoo and HasBar.
  const char* src =
    "class \\nosupertype\\ N1\n"
    "struct S1\n"
    "struct SM\n"
    "class C\n"
    "class HasFoo\n"
    "  fun box foo(): U32 => 1\n"
    "class HasBar\n"
    "  fun box bar(): U32 => 2\n"
    "interface I\n"
    "  fun box foo(): U32\n"
    "  fun box bar(): U32\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[NFB: (N1 & HasFoo & HasBar), FBN: (HasFoo & HasBar & N1)](\n"
    "    n_fb: NFB, fb_n: FBN,\n"
    "    sm: SM ref, f: HasFoo box, b: HasBar box, n1: N1, s1: S1, c: C,\n"
    "    i: I, i_box: I box, empty: Empty)";

  TEST_COMPILE(src);

  // A program can't write an intersection type with these members, but an
  // iftype condition can narrow a type parameter's bound to one.
  ast_t* s_fb = typeexpr_of(TK_ISECTTYPE, {"sm", "f", "b"});
  ast_t* nsc = typeexpr_of(TK_ISECTTYPE, {"n1", "s1", "c"});

  for(const char* sub : {"n_fb", "fb_n"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(type_of(sub), type_of("i"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(type_of(sub), type_of("i"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), type_of("i"), NULL,
      &opt));
  }

  // SM's `ref` doesn't make the `box` members a `ref`. No type argument fits
  // all three. So as a constraint, s_fb is a subtype of every constraint.
  ASSERT_TRUE(is_subtype(s_fb, type_of("i_box"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(s_fb, type_of("i_box"), NULL, &opt));
  ASSERT_FALSE(is_subtype(s_fb, type_of("i"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(s_fb, type_of("i"), NULL, &opt));

  // C alone is a subtype of Empty. As a constraint, nsc is a subtype of every
  // constraint.
  ASSERT_TRUE(is_subtype(nsc, type_of("empty"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(nsc, type_of("empty"), NULL, &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(nsc, type_of("empty"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNonNominalMemberSatisfiesInterface)
{
  // TC and E are subtypes of Empty on their own, so an upper bound that
  // combines either with N1 is one too. As constraints, both are subtypes of
  // every constraint, because no type argument fits.
  const char* src =
    "class \\nosupertype\\ N1\n"
    "class C\n"
    "type TC is C\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[E: Empty, TCN: (TC & N1), EN: (E & N1)](tcn: TCN, en: EN,\n"
    "    empty: Empty)";

  TEST_COMPILE(src);

  for(const char* sub : {"tcn", "en"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(type_of(sub), type_of("empty"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(type_of(sub), type_of("empty"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), type_of("empty"), NULL,
      &opt));
  }
}


// A and A2 provide I's f, B provides I's o, and Other provides neither.
#define ISECT_PROVIDERS \
  "trait A\n" \
  "  fun box f(): U8 => 0\n" \
  "trait A2\n" \
  "  fun box f(): U8 => 1\n" \
  "trait Other\n" \
  "  fun box g(): U8 => 2\n" \
  "trait B\n" \
  "  fun box o(): None => None\n" \
  "interface HasF\n" \
  "  fun box f(): U8\n" \
  "interface I\n" \
  "  fun box f(): U8\n" \
  "  fun box o(): None\n"

TEST_F(SubTypeTest, IsSubTypeIntersectAliasMemberProvidesMethods)
{
  const char* src =
    ISECT_PROVIDERS
    "trait P\n"
    "  fun box p(): U8 => 3\n"
    "interface I3\n"
    "  fun box f(): U8\n"
    "  fun box o(): None\n"
    "  fun box p(): U8\n"
    "type BB is B\n"
    "type AB is (A & B)\n"

    "interface Test\n"
    "  fun z(a_bb: (A & BB), bb_a: (BB & A), ab_p: (AB & P), i: I,\n"
    "    i3: I3)";

  TEST_COMPILE(src);

  for(auto pair : {std::make_pair("a_bb", "i"), std::make_pair("bb_a", "i"),
    std::make_pair("ab_p", "i3")})
  {
    SCOPED_TRACE(std::string(pair.first) + " <: " + pair.second);
    ast_t* sub = type_of(pair.first);
    ast_t* super = type_of(pair.second);
    ASSERT_TRUE(is_subtype(sub, super, NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(sub, super, NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(sub, super, NULL, &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectUnionMember)
{
  // A method comes from a union, written or through an alias, only if every
  // member of it provides one.
  const char* src =
    ISECT_PROVIDERS
    "type AA is (A | A2)\n"
    "type AO is (A | Other)\n"

    "interface Test\n"
    "  fun z[AAB: (AA & B), W: ((A | A2) & B), AOB: (AO & B)](\n"
    "    aa_b: AAB, written: W, ao_b: AOB, i: I,\n"
    "    split: ((A & B) | (A2 & B)))";

  TEST_COMPILE(src);

  ast_t* i = type_of("i");

  for(const char* sub : {"aa_b", "written"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(type_of(sub), i, NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(type_of(sub), i, NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), i, NULL, &opt));
  }

  // An intersection distributes over a union.
  ast_t* written = type_of("written");
  ast_t* split = type_of("split");
  ASSERT_TRUE(is_subtype(written, split, NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(written, split, NULL, &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(written, split, NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("ao_b"), i, NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("ao_b"), i, NULL, &opt));
  ASSERT_FALSE(is_subtype_ignore_cap(type_of("ao_b"), i, NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectTypeparamMemberProvidesMethods)
{
  const char* src =
    ISECT_PROVIDERS

    "interface Test\n"
    "  fun z[T: HasF ref, U, TB: (T & B ref), BT: (B ref & T),\n"
    "    UB: (U & B ref)](t_b: TB, b_t: BT, u_b: UB, i: I)";

  TEST_COMPILE(src);

  ast_t* i = type_of("i");

  for(const char* sub : {"t_b", "b_t"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(type_of(sub), i, NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(type_of(sub), i, NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), i, NULL, &opt));
  }

  // U has no constraint, so nothing provides f.
  ASSERT_FALSE(is_subtype(type_of("u_b"), i, NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("u_b"), i, NULL, &opt));
  ASSERT_FALSE(is_subtype_ignore_cap(type_of("u_b"), i, NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNominalMembersProvideAllMethods)
{
  // A and B provide I's methods. The union's members have different
  // capabilities, and F's #any and ref are each not a subcap of the other,
  // but the nominal members alone are a supertype that is a subtype of I.
  const char* src =
    ISECT_PROVIDERS

    "interface Test\n"
    "  fun z[F: Other #any, X: ((Other | None) & A & B), Y: (F & A & B)](\n"
    "    x: X, y: Y, i: I)";

  TEST_COMPILE(src);

  for(const char* sub : {"x", "y"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(constraint_of(sub), type_of("i"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(constraint_of(sub), type_of("i"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(constraint_of(sub), type_of("i"), NULL,
      &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectDeepConstraintChain)
{
  // X's upper bound has T20 in it, which reaches A through twenty
  // constraints.
  const char* src =
    ISECT_PROVIDERS
    "trait E\n"

    "interface Test\n"
    "  fun z[T0: A ref, T1: (T0 & E ref), T2: (T1 & E ref),\n"
    "    T3: (T2 & E ref), T4: (T3 & E ref), T5: (T4 & E ref),\n"
    "    T6: (T5 & E ref), T7: (T6 & E ref), T8: (T7 & E ref),\n"
    "    T9: (T8 & E ref), T10: (T9 & E ref), T11: (T10 & E ref),\n"
    "    T12: (T11 & E ref), T13: (T12 & E ref), T14: (T13 & E ref),\n"
    "    T15: (T14 & E ref), T16: (T15 & E ref), T17: (T16 & E ref),\n"
    "    T18: (T17 & E ref), T19: (T18 & E ref),\n"
    "    T20: (T19 & E ref), X: (T20 & B ref)](x: X, i: I)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("x"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectUnionAlternativeWithoutCap)
{
  // N gives no capability, and a value of the union can be an N box, so the
  // union doesn't have A's ref, and N box alone isn't ref either.
  const char* src =
    "class \\nosupertype\\ N\n"
    "class A\n"
    "type AN is (A ref | N box)\n"

    "interface Test\n"
    "  fun z[W: ((A ref | N box) & N box), AL: (AN & N box)](written: W,\n"
    "    aliased: AL, any_ref: Any ref, any_box: Any box)";

  TEST_COMPILE(src);

  // No member has a capability that every value of it has.
  for(const char* sub : {"written", "aliased"})
  {
    for(const char* super : {"any_ref", "any_box"})
    {
      SCOPED_TRACE(std::string(sub) + " <: " + super);
      ASSERT_FALSE(is_subtype(constraint_of(sub), type_of(super), NULL, &opt));
      ASSERT_FALSE(is_subtype_constraint(constraint_of(sub), type_of(super),
        NULL, &opt));
    }
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectNestedIntersectionCap)
{
  // In the union's first member, the inner union has no capability that
  // every value of it has, so C's val decides. So every value of the outer
  // union is val, as at the top level.
  const char* src =
    "class \\nosupertype\\ N\n"
    "class A\n"
    "trait val C\n"
    "  fun f(): U8 => 0\n"
    "trait val D\n"
    "  fun f(): U8 => 1\n"
    "trait E\n"
    "  fun box g(): U8 => 2\n"
    "interface I\n"
    "  fun box f(): U8\n"
    "  fun box g(): U8\n"

    "interface Test\n"
    "  fun z[T: ((N box | A val) & C val & E val),\n"
    "    U: ((((N box | A val) & C val) | D val) & E val)](top: T,\n"
    "    nested: U, i: I val)";

  TEST_COMPILE(src);

  for(const char* sub : {"top", "nested"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(constraint_of(sub), type_of("i"), NULL, &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectEphemeralCapIsSameCap)
{
  // ref^ and ref are each a subcap of the other, so they are the same
  // capability.
  const char* src =
    ISECT_PROVIDERS

    "interface Test\n"
    "  fun z(x: (A ref^ & B ref), aa: (A ref^ | A2 ref), b: B ref,\n"
    "    i: I ref)";

  TEST_COMPILE(src);

  // An intersection type can't have a union in it, and a constraint can't
  // have a `^`.
  for(ast_t* sub : {type_of("x"), typeexpr_of(TK_ISECTTYPE, {"aa", "b"})})
  {
    SCOPED_TRACE(ast_print_type(sub, opt.strtab));
    ASSERT_TRUE(is_subtype(sub, type_of("i"), NULL, &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectConstraintDag)
{
  // Each of P1 to P22 is reached through two constraints, so a walk that
  // revisits a type parameter for each way to reach it takes 2^22 steps.
  const char* src =
    ISECT_PROVIDERS

    "interface Test\n"
    "  fun z[P0: A ref, Q0: A ref, P1: (P0 | Q0), Q1: (Q0 | P0),\n"
    "    P2: (P1 | Q1), Q2: (Q1 | P1), P3: (P2 | Q2), Q3: (Q2 | P2),\n"
    "    P4: (P3 | Q3), Q4: (Q3 | P3), P5: (P4 | Q4), Q5: (Q4 | P4),\n"
    "    P6: (P5 | Q5), Q6: (Q5 | P5), P7: (P6 | Q6), Q7: (Q6 | P6),\n"
    "    P8: (P7 | Q7), Q8: (Q7 | P7), P9: (P8 | Q8), Q9: (Q8 | P8),\n"
    "    P10: (P9 | Q9), Q10: (Q9 | P9), P11: (P10 | Q10),\n"
    "    Q11: (Q10 | P10), P12: (P11 | Q11), Q12: (Q11 | P11),\n"
    "    P13: (P12 | Q12), Q13: (Q12 | P12), P14: (P13 | Q13),\n"
    "    Q14: (Q13 | P13), P15: (P14 | Q14), Q15: (Q14 | P14),\n"
    "    P16: (P15 | Q15), Q16: (Q15 | P15), P17: (P16 | Q16),\n"
    "    Q17: (Q16 | P16), P18: (P17 | Q17), Q18: (Q17 | P17),\n"
    "    P19: (P18 | Q18), Q19: (Q18 | P18), P20: (P19 | Q19),\n"
    "    Q20: (Q19 | P19), P21: (P20 | Q20), Q21: (Q20 | P20),\n"
    "    P22: (P21 | Q21), Q22: (Q21 | P21),\n"
    "    X: (P22 & B ref)](x: X, i: I)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("x"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectSameGenericCap)
{
  // Members with the same generic capability have that capability, though a
  // generic capability isn't a subcap of itself.
  const char* src =
    ISECT_PROVIDERS

    "interface Test\n"
    "  fun z[R: (A #read & B #read), N: (A #any & B #any), IR: I #read,\n"
    "    IA: I #any, RA: A #read, SB: B #share, RS: (RA & SB)](r: R, n: N,\n"
    "    rs: RS, i_box: I box, i_tag: I tag, i_ref: I ref, ir: IR,\n"
    "    ia: IA)";

  TEST_COMPILE(src);

  // A constraint check compares against the type parameter's constraint.
  ast_t* i_read = ast_childidx((ast_t*)ast_data(type_of("ir")), 1);
  ast_t* i_any = ast_childidx((ast_t*)ast_data(type_of("ia")), 1);

  ASSERT_TRUE(is_subtype(type_of("r"), type_of("i_box"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("r"), i_read, NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("n"), type_of("i_tag"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("n"), i_any, NULL, &opt));

  // Different generic capabilities aren't the same capability.
  ASSERT_FALSE(is_subtype(constraint_of("rs"), type_of("i_tag"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("r"), type_of("i_ref"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectMixedCapsInEitherOrder)
{
  // The members of an intersection must have a lowest capability. T's
  // capability is #alias, and neither #alias nor box is a subcap of the
  // other. Neither val nor ref is a subcap of the other. So neither
  // intersection is a subtype of I, in either order, though the members
  // provide I's methods.
  //
  // A constraint check is different. A type argument for `(T #alias & B box)`
  // must fit both members, so it can only be a box, and then it fits I box. No
  // type argument fits both A ref and Bv val, so the intersection of those is a
  // subtype of every constraint.
  const char* src =
    ISECT_PROVIDERS
    "trait Bv\n"
    "  fun box o(): None => None\n"

    "interface Test\n"
    "  fun z[T: HasF #alias, TB: (T & B box), BT: (B box & T)](\n"
    "    t_b: TB, b_t: BT, a: A ref, bv: Bv val, i_box: I box,\n"
    "    i: I ref, i_val: I val)";

  TEST_COMPILE(src);

  for(ast_t* sub : {constraint_of("t_b"), constraint_of("b_t"),
    typeexpr_of(TK_ISECTTYPE, {"a", "bv"}),
    typeexpr_of(TK_ISECTTYPE, {"bv", "a"})})
  {
    for(const char* super : {"i_box", "i", "i_val"})
    {
      SCOPED_TRACE(std::string(ast_print_type(sub, opt.strtab)) + " <: " +
        super);
      ASSERT_TRUE(is_subtype_ignore_cap(sub, type_of(super), NULL, &opt));
      ASSERT_FALSE(is_subtype(sub, type_of(super), NULL, &opt));

      bool only_box = (sub == constraint_of("t_b")) ||
        (sub == constraint_of("b_t"));
      ASSERT_EQ(!only_box || (strcmp(super, "i_box") == 0),
        is_subtype_constraint(sub, type_of(super), NULL, &opt));
    }
  }
}


TEST_F(SubTypeTest, CombiningCapsKeepsThoseOfANarrowedTypeParameter)
{
  // In the iftype, the bound of A has a C and a D that are only a val, although
  // their own constraints allow more.
  const char* src =
    "trait T\n"
    "trait U\n"

    "primitive P\n"
    "  fun z[C: T #any, D: U #read, A: (C & D)](a: A, t: T val) =>\n"
    "    iftype A <: Any val then\n"
    "      let a2: A = a\n"
    "    end";

  TEST_COMPILE(src);

  ast_t* bound = typeparam_upper(type_of("a2"), &opt);
  ASSERT_ID(TK_ISECTTYPE, bound);
  ast_t* c_and_d = ast_child(bound);
  ASSERT_ID(TK_ISECTTYPE, c_and_d);
  ASSERT_TRUE(is_subtype_constraint(c_and_d, type_of("t"), NULL, &opt));
  ast_free_unattached(bound);
}


TEST_F(SubTypeTest, IsSubTypeIntersectUsesLowestCap)
{
  // The intersection's capability is that of the member whose capability is
  // a subcap of every other member's: ref here.
  const char* src =
    ISECT_PROVIDERS
    "type BB is B\n"
    "type AB is (A ref & B ref)\n"

    "interface Test\n"
    "  fun z[ABB: (A ref & BB #read), BBA: (BB #read & A ref),\n"
    "    ABQ: (AB & Other #read)](a_bb: ABB, bb_a: BBA, ab_q: ABQ, i: I ref,\n"
    "    i_box: I box)";

  TEST_COMPILE(src);

  // A constraint can't be written with these capabilities, because no type
  // argument meets it.
  type_set_start_cap(ast_childidx(constraint_of("a_bb"), 1), TK_BOX);
  type_set_start_cap(ast_child(constraint_of("bb_a")), TK_BOX);
  type_set_start_cap(ast_childidx(constraint_of("ab_q"), 1), TK_BOX);

  // In ab_q, AB's members join the other members, so A's ref is the
  // lowest. A constraint needs the exact capability, and no type argument is
  // both a ref and a box. So as constraints, these are subtypes of every
  // constraint.
  for(const char* sub : {"a_bb", "bb_a", "ab_q"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(constraint_of(sub), type_of("i"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(constraint_of(sub), type_of("i"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype(constraint_of(sub), type_of("i_box"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(constraint_of(sub), type_of("i_box"),
      NULL, &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectManyUnionMembersOthersProvideMethods)
{
  // No member of the twelve aliases provides I's methods. A and B provide
  // them.
  const char* src =
    ISECT_PROVIDERS
    "trait X1\n"
    "trait Y1\n"
    "type Alt1 is (X1 | Y1)\n"
    "trait X2\n"
    "trait Y2\n"
    "type Alt2 is (X2 | Y2)\n"
    "trait X3\n"
    "trait Y3\n"
    "type Alt3 is (X3 | Y3)\n"
    "trait X4\n"
    "trait Y4\n"
    "type Alt4 is (X4 | Y4)\n"
    "trait X5\n"
    "trait Y5\n"
    "type Alt5 is (X5 | Y5)\n"
    "trait X6\n"
    "trait Y6\n"
    "type Alt6 is (X6 | Y6)\n"
    "trait X7\n"
    "trait Y7\n"
    "type Alt7 is (X7 | Y7)\n"
    "trait X8\n"
    "trait Y8\n"
    "type Alt8 is (X8 | Y8)\n"
    "trait X9\n"
    "trait Y9\n"
    "type Alt9 is (X9 | Y9)\n"
    "trait X10\n"
    "trait Y10\n"
    "type Alt10 is (X10 | Y10)\n"
    "trait X11\n"
    "trait Y11\n"
    "type Alt11 is (X11 | Y11)\n"
    "trait X12\n"
    "trait Y12\n"
    "type Alt12 is (X12 | Y12)\n"

    "interface Test\n"
    "  fun z[X: (A & B & Alt1 & Alt2 & Alt3 & Alt4 & Alt5 & Alt6 & Alt7 &\n"
    "    Alt8 & Alt9 & Alt10 & Alt11 & Alt12)](x: X, i: I)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("x"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectManyUnionsIndependentOfGrouping)
{
  // Whatever the order or grouping of the members, AA or A2 provides f and B
  // provides o.
  const char* src =
    ISECT_PROVIDERS
    "type AA is (A | A2)\n"
    "trait X1\n"
    "trait Y1\n"
    "trait X2\n"
    "trait Y2\n"
    "trait X3\n"
    "trait Y3\n"
    "trait X4\n"
    "trait Y4\n"
    "trait X5\n"
    "trait Y5\n"
    "trait X6\n"
    "trait Y6\n"
    "trait X7\n"
    "trait Y7\n"
    "trait X8\n"
    "trait Y8\n"
    "type Big is ((X1 | Y1) & (X2 | Y2) & (X3 | Y3) & (X4 | Y4) &\n"
    "  (X5 | Y5) & (X6 | Y6) & (X7 | Y7) & (X8 | Y8))\n"
    "type BigOrA is ((A & Big) | A2)\n"
    "type AABig is (AA & Big)\n"

    "interface Test\n"
    "  fun z[T1: (AA & Big & B), T2: (Big & AA & B), T3: (AABig & B),\n"
    "    T4: (AA & B & (X1 | Y1) & (X2 | Y2) & (X3 | Y3) & (X4 | Y4) &\n"
    "      (X5 | Y5) & (X6 | Y6) & (X7 | Y7) & (X8 | Y8)),\n"
    "    T5: (BigOrA & B), T6: (Big & B)](a_big: T1, big_a: T2,\n"
    "    grouped: T3, written: T4, big_or_a: T5, big_only: T6, i: I)";

  TEST_COMPILE(src);

  for(const char* sub : {"a_big", "big_a", "grouped", "written", "big_or_a"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(type_of(sub), type_of("i"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(type_of(sub), type_of("i"), NULL,
      &opt));
  }

  // Nothing in Big provides f.
  ASSERT_FALSE(is_subtype(type_of("big_only"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNestedIndependentOfMethodOrder)
{
  // Comparing Ua's a with an interface's a checks a type whose upper bound has
  // many unions inside the check of (Ua[X] & Ub[Y]). The result is the same
  // whichever of a and b the interface declares first.
  const char* src =
    ISECT_PROVIDERS
    "type AA is (A | A2)\n"
    "trait X1\n"
    "trait Y1\n"
    "type Alt1 is (X1 | Y1)\n"
    "trait X2\n"
    "trait Y2\n"
    "type Alt2 is (X2 | Y2)\n"
    "trait X3\n"
    "trait Y3\n"
    "type Alt3 is (X3 | Y3)\n"
    "trait X4\n"
    "trait Y4\n"
    "type Alt4 is (X4 | Y4)\n"
    "trait X5\n"
    "trait Y5\n"
    "type Alt5 is (X5 | Y5)\n"
    "trait X6\n"
    "trait Y6\n"
    "type Alt6 is (X6 | Y6)\n"
    "trait Ua[X: (A & B & Alt1 & Alt2 & Alt3 & Alt4 & Alt5 & Alt6)]\n"
    "  fun box a(): X\n"
    "trait Ub[X: (AA & B)]\n"
    "  fun box b(): X\n"
    "interface KAB\n"
    "  fun box a(): I\n"
    "  fun box b(): I\n"
    "interface KBA\n"
    "  fun box b(): I\n"
    "  fun box a(): I\n"

    "interface Test\n"
    "  fun z[X: (A & B & Alt1 & Alt2 & Alt3 & Alt4 & Alt5 & Alt6),\n"
    "    Y: (AA & B)](x: (Ua[X] & Ub[Y]), kab: KAB, kba: KBA)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("x"), type_of("kab"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("x"), type_of("kba"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectAliasMemberInMethodResult)
{
  // Comparing Um's m with K's m checks (X & YY) <: J inside the check of
  // (Um & Bo) <: K, whose members are all nominal types.
  const char* src =
    "interface J\n"
    "  fun box x(): U8\n"
    "  fun box y(): U8\n"
    "trait X\n"
    "  fun box x(): U8 => 1\n"
    "trait Y\n"
    "  fun box y(): U8 => 2\n"
    "type YY is Y\n"
    "trait Um\n"
    "  fun box m(): (X & YY)\n"
    "trait Bo\n"
    "  fun box o(): None => None\n"
    "interface K\n"
    "  fun box m(): J\n"
    "  fun box o(): None\n"

    "interface Test\n"
    "  fun z(x: (Um & Bo), k: K)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("x"), type_of("k"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectArrowMembersProvideMethods)
{
  // In a box method, this->A and this->B have the upper bound box. A
  // constraint check needs the arrow's exact capability, which an upper
  // bound doesn't give.
  const char* src =
    ISECT_PROVIDERS

    "interface Test\n"
    "  fun box z(arr: (this->A & this->B), i_box: I box, i: I ref)";

  TEST_COMPILE(src);

  ast_t* arr = type_of("arr");
  ASSERT_TRUE(is_subtype(arr, type_of("i_box"), NULL, &opt));
  ASSERT_FALSE(is_subtype(arr, type_of("i"), NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(arr, type_of("i_box"), NULL, &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(arr, type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeTypeparamConstrainedByIneligibleIntersect)
{
  const char* src =
    "class \\nosupertype\\ N1\n"
    "struct S1\n"
    "class C\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[A: (N1 & N1), B: C](a: A, b: B, any: Any, empty: Empty) =>\n"
    "    iftype B <: S1 then\n"
    "      let b2: B = b\n"
    "    end";

  TEST_COMPILE(src);

  // A program can't write a constraint that is an intersection with a struct
  // member, but the iftype
  // narrows B's bound to (C & S1) in its then branch.
  ast_t* b2 = type_of("b2");
  ASSERT_ID(TK_TYPEPARAMREF, b2);
  ast_t* b2_constraint = ast_childidx((ast_t*)ast_data(b2), 1);
  ASSERT_ID(TK_ISECTTYPE, b2_constraint);

  ASSERT_FALSE(is_subtype(type_of("a"), type_of("any"), NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("a"), type_of("any"), NULL,
    &opt));
  ASSERT_FALSE(is_subtype_ignore_cap(type_of("a"), type_of("any"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype(b2, type_of("empty"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(b2, type_of("empty"), NULL, &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(b2, type_of("empty"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNonBareMemberBareInterface)
{
  const char* src =
    "primitive P\n"
    "  fun @apply(x: U32): U32 => x\n"
    "primitive D\n"

    "interface Test\n"
    "  fun z[PD: (P & D)](pd: PD, d: D, bare: @{(U32): U32})";

  TEST_COMPILE(src);

  // A program can't write an intersection type with these members, but an
  // iftype condition can narrow a type parameter's bound to one.
  ast_t* bd = typeexpr_of(TK_ISECTTYPE, {"bare", "d"});

  // P and D aren't bare, so neither can be a subtype of a bare interface,
  // even though P has a bare `apply`. No type argument fits both. So as a
  // constraint, PD's bound is a subtype of every constraint.
  ASSERT_FALSE(is_subtype(type_of("pd"), type_of("bare"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("pd"), type_of("bare"), NULL,
    &opt));
  ASSERT_FALSE(is_subtype_ignore_cap(type_of("pd"), type_of("bare"), NULL,
    &opt));

  ASSERT_TRUE(is_subtype(bd, type_of("bare"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(bd, type_of("bare"), NULL, &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(bd, type_of("bare"), NULL, &opt));
}


TEST_F(SubTypeTest, NosupertypeIntersectNotAny)
{
  const char* src =
    "class \\nosupertype\\ N1\n"

    "primitive P\n"
    "  fun apply[X: (N1 & N1)](n: X): Any =>\n"
    "    n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SubTypeTest, RecursiveInterfaceChecksMethodCapability)
{
  // Checking C <: I compares f's results, C ref <: I iso^, while C <: I is
  // assumed. The assumption gives the structure, and the capabilities still
  // have to match: ref isn't a subcap of iso^, so C isn't a subtype of I.
  // C2's f returns an iso^, so C2 is.
  const char* src =
    "interface I\n"
    "  fun ref f(): I iso^\n"
    "class C\n"
    "  fun ref f(): C ref => this\n"
    "class C2\n"
    "  fun ref f(): C2 iso^ => C2\n"

    "interface Test\n"
    "  fun z(c: C, c2: C2, i: I)";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("c"), type_of("i"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype(type_of("c2"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, RecursiveInterfaceChecksTypeArgumentCapability)
{
  // Checking C <: I[String ref] compares f's results, C <: I[String iso],
  // and then get's results, String ref <: String iso^.
  const char* src =
    "interface I[A]\n"
    "  fun ref get(): A^\n"
    "  fun ref f(): I[String iso]\n"
    "class C\n"
    "  var _s: String ref = String\n"
    "  fun ref get(): String ref => _s\n"
    "  fun ref f(): C => this\n"

    "interface Test\n"
    "  fun z(c: C, i: I[String ref])";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, RecursiveInterfaceChecksLowerMethodCapability)
{
  // Checking C <: I compares f's results, C box <: I ref, while C <: I is
  // assumed. C's f gives a box where I's gives a ref.
  const char* src =
    "interface I\n"
    "  fun ref f(): I ref\n"
    "class C\n"
    "  fun ref f(): C box => this\n"

    "interface Test\n"
    "  fun z(c: C, i: I)";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, RecursiveInterfaceChecksAliasTypeArgumentCapability)
{
  // As RecursiveInterfaceChecksTypeArgumentCapability, with the type
  // argument written through an alias.
  const char* src =
    "type S is String\n"
    "interface I[A]\n"
    "  fun ref get(): A^\n"
    "  fun ref f(): I[S iso]\n"
    "class C\n"
    "  var _s: String ref = String\n"
    "  fun ref get(): S ref => _s\n"
    "  fun ref f(): C => this\n"

    "interface Test\n"
    "  fun z(c: C, i: I[S ref])";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, RecursiveInterfaceCapabilityVariantsDontCount)
{
  // Each method's result is C at another type argument capability, so the
  // check goes through four variants of C <: I. They differ only in
  // capabilities, so the guard doesn't count them, and each closes on its own
  // assumption.
  const char* src =
    "interface I[A]\n"
    "  fun a(): I[String iso]\n"
    "  fun b(): I[String trn]\n"
    "  fun c(): I[String ref]\n"
    "  fun d(): I[String val]\n"
    "class C[A]\n"
    "  new create() => None\n"
    "  fun a(): C[String iso] => C[String iso]\n"
    "  fun b(): C[String trn] => C[String trn]\n"
    "  fun c(): C[String ref] => C[String ref]\n"
    "  fun d(): C[String val] => C[String val]\n"

    "interface Test\n"
    "  fun z(c: C[String tag], i: I[String tag])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, RecursiveInterfaceRotatingTypeArgumentsDontCount)
{
  // The type arguments rotate through four orders. Each order is checked once,
  // and the last one closes on the first.
  const char* src =
    "interface I[A, B, C, D]\n"
    "  fun rot(): I[B, C, D, A]\n"
    "class K[A, B, C, D]\n"
    "  new create() => None\n"
    "  fun rot(): K[B, C, D, A] => K[B, C, D, A]\n"
    "primitive P\n"
    "  fun f(k: K[U8, U16, U32, U64]): I[U8, U16, U32, U64] => k\n"

    "interface Test\n"
    "  fun z(k: K[U8, U16, U32, U64], i: I[U8, U16, U32, U64])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("k"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, RecursiveInterfaceDropsPairsProvenInFailedCheck)
{
  // Checking W's a against K's a tries C <: I first, which fails (C's f
  // returns a ref where I's returns an iso^), and then C <: IZ, which holds.
  // Before C <: I fails, comparing h's results finds that D <: I2 holds while
  // C <: I is assumed. When C <: I fails, D <: I2 isn't proven any more, so
  // checking b's results checks it again, and it fails.
  const char* src =
    "interface I\n"
    "  fun ref h(): I2\n"
    "  fun ref f(): I iso^\n"
    "interface I2\n"
    "  fun ref k(): I\n"
    "interface IZ\n"
    "  fun zz(): None\n"
    "class C\n"
    "  fun ref f(): C ref => this\n"
    "  fun ref h(): D => D\n"
    "  fun zz(): None => None\n"
    "class D\n"
    "  fun ref k(): C => C\n"
    "interface K\n"
    "  fun a(): (I | IZ)\n"
    "  fun b(): I2\n"
    "class W\n"
    "  fun a(): C => C\n"
    "  fun b(): D => D\n"

    "interface Test\n"
    "  fun z(w: W, k: K)";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("w"), type_of("k"), NULL, &opt));
}


TEST_F(SubTypeTest, BareTypeIsNoSubtypeOfPointer)
{
  const char* src =
    "type F is @{()}\n"
    "interface I\n"
    "  fun f(): Pointer[None] tag\n"
    "class C\n"
    "  fun f(): F => @{() => None}\n"

    "interface Test\n"
    "  fun z[A](f: F, c: C, i: I, p_iso: Pointer[None] iso,\n"
    "    p_trn: Pointer[None] trn, p_ref: Pointer[None] ref,\n"
    "    p_val: Pointer[None] val, p_box: Pointer[None] box,\n"
    "    p_tag: Pointer[None] tag, p_u8: Pointer[U8] tag,\n"
    "    p_a: Pointer[A] tag)";

  TEST_COMPILE(src);

  for(const char* p : {"p_iso", "p_trn", "p_ref", "p_val", "p_box", "p_tag",
    "p_u8", "p_a"})
  {
    SCOPED_TRACE(p);
    ASSERT_FALSE(is_subtype(type_of("f"), type_of(p), NULL, &opt));
    ASSERT_FALSE(is_subtype_ignore_cap(type_of("f"), type_of(p), NULL, &opt));
    ASSERT_FALSE(is_subtype(type_of(p), type_of("f"), NULL, &opt));
  }

  ASSERT_FALSE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectRecursiveInterface)
{
  // Checking (A & B) <: I compares f's results, which needs (A & B) <: I
  // again. That check closes on the assumption, as a class's would.
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "  fun o()\n"
    "trait A\n"
    "  fun f(): (A & B)\n"
    "trait B\n"
    "  fun o()\n"

    "interface Test\n"
    "  fun z(ab: (A & B), i: I)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectRecursiveInterfaceChecksCapability)
{
  // As IsSubTypeIntersectRecursiveInterface, but I's f returns an iso^ and
  // A's f a ref, so the recursive check fails on the capability.
  const char* src =
    "interface I\n"
    "  fun ref f(): I iso^\n"
    "  fun o()\n"
    "trait A\n"
    "  fun ref f(): (A ref & B ref)\n"
    "trait B\n"
    "  fun o()\n"

    "interface Test\n"
    "  fun z(ab: (A & B), i: I)";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectChainOfInterfaces)
{
  // Each (Ak & Bk) <: Ik needs (Ak+1 & Bk+1) <: Ik+1, and A5 and B5 each
  // provide one of I5's methods. The chain is six checks deep.
  std::string src;

  for(int k = 0; k < 6; k++)
  {
    std::string n = std::to_string(k);
    std::string next = std::to_string(k + 1);
    src += "interface I" + n + "\n";

    if(k < 5)
      src += "  fun f(): I" + next + "\n";
    else
      src += "  fun p" + n + "()\n";

    src += "  fun o" + n + "()\n";
    src += "trait A" + n + "\n";

    if(k < 5)
      src += "  fun f(): (A" + next + " & B" + next + ")\n";
    else
      src += "  fun p" + n + "()\n";

    src += "trait B" + n + "\n  fun o" + n + "()\n";
  }

  src += "interface Test\n  fun z(ab: (A0 & B0), i: I0)";

  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectAgainstIntersectionOfRecursiveInterfaces)
{
  // (A & B) <: (I & J) checks (A & B) <: I and (A & B) <: J. Comparing I's
  // f needs (A & B) <: (I & J) again.
  const char* src =
    "interface I\n"
    "  fun f(): (I & J)\n"
    "interface J\n"
    "  fun o()\n"
    "trait A\n"
    "  fun f(): (A & B)\n"
    "trait B\n"
    "  fun o()\n"

    "interface Test\n"
    "  fun z(ab: (A & B), ij: (I & J))";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("ij"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectGrowingRecursionEnds)
{
  // Each level's intersection has a larger type argument than the last, as
  // in #1216, so no check repeats; the recursion-divergence guard ends the
  // recursion. Its answer is false; what matters is that the check ends.
  const char* src =
    "interface Iter[X]\n"
    "  fun enum[Y](): Iter[(Y, X)]\n"
    "  fun o()\n"
    "trait A[X]\n"
    "  fun enum[Y](): (A[(Y, X)] & B)\n"
    "trait B\n"
    "  fun o()\n"

    "interface Test\n"
    "  fun z(ab: (A[U8] & B), i: Iter[U8])";

  TEST_COMPILE(src);

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt)));
}


TEST_F(SubTypeTest, IntersectGrowingMembersRejected)
{
  // The result type of A.f has a type parameter as a member, so it is
  // rejected. If it weren't, each level of comparing (A[Q] & Q) with a
  // recursive interface would give an intersection with one more member than
  // the last.
  const char* src =
    "trait Q\n"
    "trait B[X: Any ref]\n"
    "trait A[T: Any ref]\n"
    "  fun f(): (A[(T & B[T])] & T)\n"

    "interface Test\n"
    "  fun z(aq: (A[Q] & Q))";

  const char* errs[] = {
    "T ref is a type parameter, so it can't be a member of an intersection "
      "type: only traits and interfaces can",
    "T ref is a type parameter, so it can't be a member of an intersection "
      "type: only traits and interfaces can",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, IsSubTypeIntersectRecursiveInterfaceManyOrders)
{
  // Each method returns the intersection in another order. They're all the
  // same type, so each check closes on the first, however many orders there
  // are.
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "  fun g(): I\n"
    "  fun h(): I\n"
    "  fun k(): I\n"
    "trait A\n"
    "  fun f(): (B & A & C)\n"
    "  fun g(): (C & B & A)\n"
    "trait B\n"
    "  fun h(): (A & C & B)\n"
    "  fun k(): (C & A & B)\n"
    "trait C\n"

    "interface Test\n"
    "  fun z(abc: (A & B & C), i: I)";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("abc"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectRecursiveInterfaceInUnion)
{
  // Checking (A & B) against a union with I checks (A & B) <: I, and
  // comparing I's f needs (A & B) <: (I | None), and so (A & B) <: I, again.
  const char* src =
    "interface I\n"
    "  fun f(): (I | None)\n"
    "  fun o()\n"
    "trait A\n"
    "  fun f(): (A & B)\n"
    "trait B\n"
    "  fun o()\n"

    "interface Test\n"
    "  fun z(ab: (A & B), i: (I | None))";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectRotatingTypeArgumentsClose)
{
  // The check goes through the four orders of the type arguments until it gets
  // back to the first one.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"
    "interface I[T1, T2, T3, T4]\n"
    "  fun f(): I[T2, T3, T4, T1]\n"
    "  fun o()\n"
    "trait A[T1, T2, T3, T4]\n"
    "  fun f(): (A[T2, T3, T4, T1] & B)\n"
    "  fun o()\n"
    "trait B\n"
    "  fun z()\n"
    "interface Test\n"
    "  fun z(ab: (A[P1, P2, P3, P4] & B),\n"
    "    i: I[P1, P2, P3, P4])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
  ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE));
}


TEST_F(SubTypeTest, IsSubTypeIntersectFailingChainEndsInBoundedTime)
{
  // A chain of forty intersection checks whose last level closes on the
  // first and lacks z. The check ends with false. Without the refuted-pair
  // memo, each level doubles the work, so a regression would not finish.
  std::string src;
  const int k_max = 40;

  for(int k = 0; k < k_max; k++)
  {
    std::string n = std::to_string(k);
    std::string next = std::to_string(k + 1);
    std::string ret = "(S" + next + " & T" + next + ")";
    src += "interface J" + n + "\n  fun f(): J" + next + "\n";
    src += "trait S" + n + "\n  fun f(): " + ret + "\n";
    src += "trait T" + n + "\n  fun f(): " + ret + "\n";
  }

  std::string last = std::to_string(k_max);
  src += "interface J" + last + "\n  fun g(): J0\n  fun z()\n";
  src += "trait S" + last + "\n  fun g(): (S0 & T0)\n";
  src += "trait T" + last + "\n  fun g(): (S0 & T0)\n";
  src += "interface Test\n  fun z(st: (S0 & T0), j: J0)";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype(type_of("st"), type_of("j"), NULL, &opt)));
}


TEST_F(SubTypeTest, IsSubTypeIntersectThreeGenericMembersRecursionEnds)
{
  // Three members whose type arguments grow at each level, as in #1216. The
  // recursion-divergence guard's answer is false; what matters is that the
  // check ends.
  const char* src =
    "interface I[X]\n"
    "  fun f(): I[(U8, X)]\n"
    "trait A1[X]\n"
    "  fun f(): (A1[(U8, X)] & A2[(U8, X)] & A3[(U8, X)] & B)\n"
    "trait A2[X]\n"
    "  fun f(): (A1[(U8, X)] & A2[(U8, X)] & A3[(U8, X)] & B)\n"
    "trait A3[X]\n"
    "  fun f(): (A1[(U8, X)] & A2[(U8, X)] & A3[(U8, X)] & B)\n"
    "trait B\n"
    "  fun o(): None\n"

    "interface Test\n"
    "  fun z(x: (A1[U8] & A2[U8] & A3[U8] & B), i: I[U8])";

  TEST_COMPILE(src);

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype(type_of("x"), type_of("i"), NULL, &opt)));
}


TEST_F(SubTypeTest,
  IsSubTypeIntersectFailingChainWithMixedCapsEndsInBoundedTime)
{
  // A chain of forty intersection checks whose last level closes on the
  // first and lacks z. Each level compares the constraint of a method's type
  // parameter. Neither #alias nor W's box is a subcap of the other, so the
  // members' capabilities don't agree and the aggregate check falls back to
  // the nominal members alone. The check ends with false. Without the
  // refuted-pair memo, each level doubles the work, so a regression would not
  // finish.
  std::string src = "trait V\ntype W is V box\n";
  const int k_max = 40;

  for(int k = 0; k < k_max; k++)
  {
    std::string n = std::to_string(k);
    std::string next = std::to_string(k + 1);
    std::string f = "\n  fun f[X: J" + next + " #alias]()\n";
    src += "interface J" + n + "\n  fun f[X: (S" + next + " #alias & T" +
      next + " #alias & W)]()\n";
    src += "trait S" + n + f;
    src += "trait T" + n + f;
  }

  std::string last = std::to_string(k_max);
  src += "interface J" + last +
    "\n  fun g[X: (S0 #alias & T0 #alias & W)]()\n  fun z()\n";
  src += "trait S" + last + "\n  fun g[X: J0 #alias]()\n";
  src += "trait T" + last + "\n  fun g[X: J0 #alias]()\n";
  src += "interface Test\n"
    "  fun z[X: (S0 #alias & T0 #alias & W), Y: J0 #alias](st: X, j: Y)";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype_constraint(constraint_of("st"),
      constraint_of("j"), NULL, &opt)));
}


// Checking A[...] <: I[...] reaches a second rotation, (C & D) <: K, through
// g. f_first chooses which of I's methods comes first, which must not change
// the answer.
static std::string nested_rotations_src(bool f_first)
{
  std::string f = "  fun f(): I[T2, T3, T4, T1]\n";
  std::string g = "  fun g(): K[T1, T2, T3, T4]\n";

  return "interface I[T1, T2, T3, T4]\n" + (f_first ? (f + g) : (g + f)) +
    "  fun o()\n"
    "trait A[T1, T2, T3, T4]\n"
    "  fun f(): (A[T2, T3, T4, T1] & B)\n"
    "  fun g(): (C[T1, T2, T3, T4] & D)\n"
    "  fun o()\n"
    "trait B\n"
    "  fun z()\n"
    "interface K[T1, T2, T3, T4]\n"
    "  fun h(): K[T2, T3, T4, T1]\n"
    "  fun q()\n"
    "trait C[T1, T2, T3, T4]\n"
    "  fun h(): (C[T2, T3, T4, T1] & D)\n"
    "  fun q()\n"
    "trait D\n"
    "  fun w()\n"
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"
    "interface Test\n"
    "  fun z(ab: (A[P1, P2, P3, P4] & B), i: I[P1, P2, P3, P4])";
}


TEST_F(SubTypeTest, IsSubTypeIntersectNestedRotationsFFirst)
{
  std::string src = nested_rotations_src(true);
  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
  ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNestedRotationsGFirst)
{
  std::string src = nested_rotations_src(false);
  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
  ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE));
}


TEST_F(SubTypeTest, IsSubTypeIntersectThreeMemberFailingChainEndsInBoundedTime)
{
  // As IsSubTypeIntersectFailingChainEndsInBoundedTime, with three members
  // at each level, each of which provides f. Each level's check is made
  // once, not once for each member that leads to it.
  std::string src;
  const int k_max = 40;

  for(int k = 0; k < k_max; k++)
  {
    std::string n = std::to_string(k);
    std::string next = std::to_string(k + 1);
    std::string ret = "(S" + next + " & T" + next + " & Q" + next + ")";
    src += "interface J" + n + "\n  fun f(): J" + next + "\n";
    src += "trait S" + n + "\n  fun f(): " + ret + "\n";
    src += "trait T" + n + "\n  fun f(): " + ret + "\n";
    src += "trait Q" + n + "\n  fun f(): " + ret + "\n";
  }

  std::string last = std::to_string(k_max);
  std::string first = "(S0 & T0 & Q0)";
  src += "interface J" + last + "\n  fun g(): J0\n  fun z()\n";
  src += "trait S" + last + "\n  fun g(): " + first + "\n";
  src += "trait T" + last + "\n  fun g(): " + first + "\n";
  src += "trait Q" + last + "\n  fun g(): " + first + "\n";
  src += "interface Test\n  fun z(st: " + first + ", j: J0)";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype(type_of("st"), type_of("j"), NULL, &opt)));
}


TEST_F(SubTypeTest, IsSubTypeIntersectSeparateRotationChainsNest)
{
  // Five chains whose type arguments rotate through four orders, each
  // reached from the one before through g. The chains have different
  // definitions, so the recursion-divergence guard counts each chain's
  // checks separately, though the chains nest about 20 checks deep.
  const int chains = 5;
  std::string t = "T1, T2, T3, T4";
  std::string r = "T2, T3, T4, T1";
  std::string src =
    "primitive P1\nprimitive P2\nprimitive P3\nprimitive P4\n";

  for(int i = 1; i <= chains; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    bool last = i == chains;

    src += "interface I" + n + "[" + t + "]\n";
    src += "  fun f(): I" + n + "[" + r + "]\n";
    if(!last)
      src += "  fun g(): I" + next + "[" + t + "]\n";
    src += "  fun o" + n + "()\n";

    src += "trait A" + n + "[" + t + "]\n";
    src += "  fun f(): (A" + n + "[" + r + "] & B" + n + ")\n";
    if(!last)
      src += "  fun g(): (A" + next + "[" + t + "] & B" + next + ")\n";
    src += "  fun o" + n + "()\n";

    src += "trait B" + n + "\n  fun z" + n + "()\n";
  }

  src += "interface Test\n"
    "  fun z(ab: (A1[P1, P2, P3, P4] & B1), i: I1[P1, P2, P3, P4])";

  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
  ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE));
}


TEST_F(SubTypeTest, IsSubTypeIntersectRotationRepeatingItself)
{
  // The type arguments rotate through four orders, and s returns the same
  // intersection at each order. The repeat closes as a cycle.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"
    "interface I[T1, T2, T3, T4]\n"
    "  fun f(): I[T2, T3, T4, T1]\n"
    "  fun s(): I[T1, T2, T3, T4]\n"
    "trait A[T1, T2, T3, T4]\n"
    "  fun f(): (A[T2, T3, T4, T1] & B)\n"
    "  fun s(): (A[T1, T2, T3, T4] & B)\n"
    "trait B\n"
    "  fun z()\n"
    "interface Test\n"
    "  fun z(ab: (A[P1, P2, P3, P4] & B), i: I[P1, P2, P3, P4])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
  ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE));
}


TEST_F(SubTypeTest, IsSubTypeIntersectAlternatingRotations)
{
  // Two rotations, (A & B) <: I and (C & D) <: J, that reach each other
  // through g with the type arguments rotated.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"
    "interface I[T1, T2, T3, T4]\n"
    "  fun f(): I[T2, T3, T4, T1]\n"
    "  fun g(): J[T1, T2, T3, T4]\n"
    "interface J[T1, T2, T3, T4]\n"
    "  fun f(): J[T2, T3, T4, T1]\n"
    "  fun g(): I[T2, T3, T4, T1]\n"
    "trait A[T1, T2, T3, T4]\n"
    "  fun f(): (A[T2, T3, T4, T1] & B)\n"
    "  fun g(): (C[T1, T2, T3, T4] & D)\n"
    "trait B\n"
    "  fun z()\n"
    "trait C[T1, T2, T3, T4]\n"
    "  fun f(): (C[T2, T3, T4, T1] & D)\n"
    "  fun g(): (A[T2, T3, T4, T1] & B)\n"
    "trait D\n"
    "  fun y()\n"
    "interface Test\n"
    "  fun z(ab: (A[P1, P2, P3, P4] & B), i: I[P1, P2, P3, P4])";

  TEST_COMPILE(src);

  ASSERT_TRUE(is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
  ASSERT_EQ(0u, type_assume_depth(TYPE_ASSUME_SUBTYPE));
}


TEST_F(SubTypeTest, AssumptionMatchesUnionAndIntersectionInAnyOrder)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "interface Test\n"
    "  fun z(u1: (T1 | T2), u2: (T2 | T1), u3: (T1 | T3),\n"
    "    u4: (T1 | T2 | T3), i1: (T1 & T2), i2: (T2 & T1), i3: (T1 & T3),\n"
    "    i4: (T1 & T2 & T3))";

  TEST_COMPILE(src);

  ASSERT_TRUE(type_assume_same(type_of("u1"), type_of("u2"), true));
  ASSERT_FALSE(type_assume_same(type_of("u1"), type_of("u3"), true));
  ASSERT_TRUE(type_assume_same(type_of("i1"), type_of("i2"), true));
  ASSERT_FALSE(type_assume_same(type_of("i1"), type_of("i3"), true));
  ASSERT_FALSE(type_assume_same(type_of("u1"), type_of("u4"), true));
  ASSERT_FALSE(type_assume_same(type_of("u4"), type_of("u1"), true));
  ASSERT_FALSE(type_assume_same(type_of("i1"), type_of("i4"), true));
  ASSERT_FALSE(type_assume_same(type_of("i4"), type_of("i1"), true));
}


TEST_F(SubTypeTest, IsSubTypeLargePermutationGroupEndsInBoundedTime)
{
  // Three methods permute I's eight type arguments in different ways, so
  // the check can reach 40,320 orders of them, and it gets too deep before
  // that. With the guards, it has to end without an answer.
  std::string t = "T1, T2, T3, T4, T5, T6, T7, T8";
  std::string rot = "T2, T3, T4, T5, T6, T7, T8, T1";
  std::string swap12 = "T2, T1, T3, T4, T5, T6, T7, T8";
  std::string swap23 = "T1, T3, T2, T4, T5, T6, T7, T8";
  std::string p = "P1, P2, P3, P4, P5, P6, P7, P8";

  std::string src = std::string(TWO_GUARD_TYPE) +
    "primitive P1\nprimitive P2\nprimitive P3\nprimitive P4\n"
    "primitive P5\nprimitive P6\nprimitive P7\nprimitive P8\n"
    "interface I[" + t + "]\n" + TWO_GUARD_IN_INTERFACE +
    "  fun f(): I[" + rot + "]\n"
    "  fun g(): I[" + swap12 + "]\n"
    "  fun h(): I[" + swap23 + "]\n"
    "trait A[" + t + "]\n" + TWO_GUARD_IN_INTERFACE +
    "  fun f(): A[" + rot + "]\n"
    "  fun g(): A[" + swap12 + "]\n"
    "  fun h(): A[" + swap23 + "]\n"
    "interface Test\n"
    "  fun z(a: A[" + p + "], i: I[" + p + "])";

  TEST_COMPILE(src.c_str());

  bool stopped = false;
  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("i"), &stopped,
      &opt)));
  ASSERT_TRUE(stopped);
}


TEST_F(SubTypeTest, IsSubTypeLargePermutationGroupHasAnAnswer)
{
  // Three methods permute I's seven type arguments in different ways, so the
  // check reaches 5,040 orders of them.
  std::string t = "T1, T2, T3, T4, T5, T6, T7";
  std::string rot = "T2, T3, T4, T5, T6, T7, T1";
  std::string swap12 = "T2, T1, T3, T4, T5, T6, T7";
  std::string swap23 = "T1, T3, T2, T4, T5, T6, T7";
  std::string p = "P1, P2, P3, P4, P5, P6, P7";

  std::string src =
    "primitive P1\nprimitive P2\nprimitive P3\nprimitive P4\n"
    "primitive P5\nprimitive P6\nprimitive P7\n"
    "interface I[" + t + "]\n"
    "  fun f(): I[" + rot + "]\n"
    "  fun g(): I[" + swap12 + "]\n"
    "  fun h(): I[" + swap23 + "]\n"
    "trait A[" + t + "]\n"
    "  fun f(): A[" + rot + "]\n"
    "  fun g(): A[" + swap12 + "]\n"
    "  fun h(): A[" + swap23 + "]\n"
    "interface Test\n"
    "  fun z(a: A[" + p + "], i: I[" + p + "])";

  TEST_COMPILE(src.c_str());

  bool stopped = false;
  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_TRUE(is_subtype_noting_guard(type_of("a"), type_of("i"), &stopped,
      &opt)));
  ASSERT_FALSE(stopped);
}


TEST_F(SubTypeTest, IsSubTypeLargeGrowingTypeEndsInBoundedTime)
{
  // As in #1216, the type arguments grow at each level, here from a tuple of
  // 300 members. The recursion-divergence guard's answer is false; what
  // matters is that the check ends.
  std::string tuple = "(U8";

  for(int k = 1; k < 300; k++)
    tuple += ", U8";

  tuple += ")";

  std::string src =
    "interface Iter[A]\n"
    "  fun enum[B](): Iter[(B, A)]\n"
    "trait T[A]\n"
    "  fun enum[B](): T[(B, A)]\n"
    "interface Test\n"
    "  fun z(t: T[" + tuple + "], i: Iter[" + tuple + "])";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype(type_of("t"), type_of("i"), NULL, &opt)));
}


TEST_F(SubTypeTest, IsSubTypeIntersectGrowingUnionEndsInBoundedTime)
{
  // Each of six methods adds a member to the union type argument, so the
  // union grows along each chain of checks until it holds all six. Each
  // level can take any of six methods, and what matters is that the check
  // ends, whatever its answer.
  std::string src;
  std::string i_methods;
  std::string a_methods;

  for(int k = 1; k <= 6; k++)
  {
    std::string n = std::to_string(k);
    src += "primitive P" + n + "\n";
    i_methods += "  fun f" + n + "(): I[(X | P" + n + ")]\n";
    a_methods += "  fun f" + n + "(): (A[(X | P" + n + ")] & B)\n";
  }

  src +=
    "interface I[X]\n" + i_methods + "  fun o()\n"
    "trait A[X]\n" + a_methods +
    "trait B\n"
    "  fun o()\n"
    "interface Test\n"
    "  fun z(ab: (A[None] & B), i: I[None])";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    is_subtype(type_of("ab"), type_of("i"), NULL, &opt));
}


// G's type arguments move in cycles with the lengths in `cycles`. Those have no
// common factor, so the chain of checks repeats only after their product. The
// intersection's other members change at every step. The intersection is the
// upper bound of f's type parameter.
static std::string intersect_chain(const std::vector<int>& cycles, bool guarded)
{
  std::vector<std::string> perm;
  std::string heads;
  std::string q_heads;
  int start = 0;

  for(int c : cycles)
  {
    for(int j = 0; j < c; j++)
      perm.push_back("X" + std::to_string(start + ((j + 1) % c)));

    heads += " & " + perm[start];
    q_heads += " & Q" + std::to_string(start);
    start += c;
  }

  std::string src = guarded ? TWO_GUARD_TYPE : "";
  std::string method = guarded ? TWO_GUARD_IN_INTERFACE : "";
  std::string params;
  std::string args;
  std::string qs;

  for(int k = 0; k < start; k++)
  {
    std::string sep = (k == 0) ? "" : ", ";
    src += "trait Q" + std::to_string(k) + "\n";
    params += sep + "X" + std::to_string(k);
    args += sep + perm[k];
    qs += sep + "Q" + std::to_string(k);
  }

  return src +
    "trait G[" + params + "]\n" + method +
    "  fun f[Y: (G[" + args + "]" + heads + ")](): Y\n"
    "interface J[" + params + "]\n" + method +
    "  fun f[Y: (G[" + args + "]" + heads + ")](): J[" + args + "]\n"
    "interface Test\n"
    "  fun z(x: (G[" + qs + "]" + q_heads + "), j: J[" + qs + "])";
}

TEST_F(SubTypeTest, IsSubTypeIntersectChainChangingMembersEnds)
{
  // 15,015 steps. The iftype guard rules out a finite check, which would use
  // about a gigabyte. The other runs stop at a limit.
  std::string src = intersect_chain({3, 5, 7, 11, 13}, true);
  TEST_COMPILE(src.c_str());
  ASSERT_LEAVES_NO_ASSUMPTIONS(ASSERT_STOPS("x", "j"));
}

TEST_F(SubTypeTest, IsSubTypeIntersectChainChangingMembersHasAnAnswer)
{
  // 420 steps.
  std::string src = intersect_chain({3, 4, 5, 7}, false);
  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_DECIDED_FINITELY(true, "x", "j"));
}

TEST_F(SubTypeTest, FiniteCheckAfterAJoinOfTuples)
{
  // `ponyc` compares the two tuples to make one of them. That sets limits for
  // the checks, and they have to be as before after it.
  std::string src = intersect_chain({3, 4, 5, 7}, false) + "\n"
    "interface val W\n"
    "  fun area(w: U8, h: U8): U8\n"
    "interface val H\n"
    "  fun area(h: U8, w: U8): U8\n"
    "class HasTuples\n"
    "  fun f(): ((W, U8) | (H, U8)) => f()\n"
    "  fun g(): U8 => f()._2\n";
  TEST_COMPILE(src.c_str());
  ASSERT_DECIDED_FINITELY(true, "x", "j");
}


TEST_F(SubTypeTest, IsSubTypeRotationThroughUnionAlternativesEnds)
{
  // A's type arguments rotate by one at each level, and I's method returns
  // a union of three rotations, so each level tries three alternatives.
  const int k = 17;
  std::string t;
  std::string p;
  std::string prims;

  for(int j = 0; j < k; j++)
  {
    std::string sep = (j == 0) ? "" : ", ";
    t += sep + "T" + std::to_string(j);
    p += sep + "P" + std::to_string(j);
    prims += "primitive P" + std::to_string(j) + "\n";
  }

  auto rot = [&](int s)
  {
    std::string r;

    for(int j = 0; j < k; j++)
      r += ((j == 0) ? "" : ", ") + std::string("T") +
        std::to_string((j + s) % k);

    return r;
  };

  std::string src = prims +
    "interface I[" + t + "]\n"
    "  fun f(): (I[" + rot(1) + "] | I[" + rot(2) + "] | I[" + rot(3) + "])\n"
    "trait A[" + t + "]\n"
    "  fun f(): A[" + rot(1) + "]\n"
    "interface Test\n"
    "  fun z(a: A[" + p + "], i: I[" + p + "])";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    is_subtype(type_of("a"), type_of("i"), NULL, &opt));
}


TEST_F(SubTypeTest, IsSubTypeLargeReorderedUnionsInBoundedTime)
{
  // U and V are the same union of 200 primitives, written in opposite
  // orders, and each of C's 10 methods takes and returns V where I's takes
  // and returns U.
  const int n = 200;
  std::string src;
  std::string u;
  std::string v;

  for(int k = 0; k < n; k++)
  {
    src += "primitive P" + std::to_string(k) + "\n";
    u += ((k == 0) ? "" : " | ") + std::string("P") + std::to_string(k);
    v += ((k == 0) ? "" : " | ") + std::string("P") +
      std::to_string(n - 1 - k);
  }

  src += "type U is (" + u + ")\n";
  src += "type V is (" + v + ")\n";
  src += "interface I\n";

  for(int m = 0; m < 10; m++)
    src += "  fun m" + std::to_string(m) + "(x: U): U\n";

  src += "class C\n";

  for(int m = 0; m < 10; m++)
    src += "  fun m" + std::to_string(m) + "(x: V): V => x\n";

  src +=
    "interface Test\n"
    "  fun z(c: C, i: I)";

  TEST_COMPILE(src.c_str());

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt)));
}


TEST_F(SubTypeTest, IsEqType)
{
  const char* src =
    "trait T1\n"
    "  fun f()\n"

    "trait T2\n"
    "  fun g()\n"

    "interface I1\n"
    "  fun f()\n"

    "interface I1b\n"
    "  fun f()\n"

    "interface I2\n"
    "  fun g()\n"

    "class C1 is T1\n"
    "  fun f() => None\n"

    "class C2 is T2\n"
    "  fun g() => None\n"

    "interface Test\n"
    "  fun z(c1: C1, c2: C2, i1: I1, i1b: I1b, i2: I2, t1: T1, t2: T2)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_eqtype(type_of("c1"), type_of("c1"), NULL, &opt));
  ASSERT_TRUE(is_eqtype(type_of("c2"), type_of("c2"), NULL, &opt));
  ASSERT_TRUE(is_eqtype(type_of("i1"), type_of("i1"), NULL, &opt));
  ASSERT_TRUE(is_eqtype(type_of("i2"), type_of("i2"), NULL, &opt));
  ASSERT_TRUE(is_eqtype(type_of("t1"), type_of("t1"), NULL, &opt));
  ASSERT_TRUE(is_eqtype(type_of("t2"), type_of("t2"), NULL, &opt));

  ASSERT_FALSE(is_eqtype(type_of("c1"), type_of("c2"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c2"), type_of("c1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("i1"), type_of("i2"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("i2"), type_of("i1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("t1"), type_of("t2"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("t2"), type_of("t1"), NULL, &opt));

  ASSERT_FALSE(is_eqtype(type_of("c1"), type_of("i1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("i1"), type_of("c1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("i1"), type_of("t1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("t1"), type_of("c1"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("t1"), type_of("i1"), NULL, &opt));

  ASSERT_TRUE(is_eqtype(type_of("i1"), type_of("i1b"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsEqTypeCap)
{
  const char* src =
    "class C1\n"

    "interface Test\n"
    "  fun z(c1iso: C1 iso, c1ref: C1 ref, c1val: C1 val,\n"
    "    c1box: C1 box, c1tag: C1 tag)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE (is_eqtype(type_of("c1iso"), type_of("c1iso"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1ref"), type_of("c1iso"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1val"), type_of("c1iso"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1box"), type_of("c1iso"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1tag"), type_of("c1iso"), NULL, &opt));

  ASSERT_FALSE(is_eqtype(type_of("c1iso"), type_of("c1ref"), NULL, &opt));
  ASSERT_TRUE (is_eqtype(type_of("c1ref"), type_of("c1ref"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1val"), type_of("c1ref"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1box"), type_of("c1ref"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1tag"), type_of("c1ref"), NULL, &opt));

  ASSERT_FALSE(is_eqtype(type_of("c1iso"), type_of("c1val"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1ref"), type_of("c1val"), NULL, &opt));
  ASSERT_TRUE (is_eqtype(type_of("c1val"), type_of("c1val"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1box"), type_of("c1val"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1tag"), type_of("c1val"), NULL, &opt));

  ASSERT_FALSE(is_eqtype(type_of("c1iso"), type_of("c1box"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1ref"), type_of("c1box"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1val"), type_of("c1box"), NULL, &opt));
  ASSERT_TRUE (is_eqtype(type_of("c1box"), type_of("c1box"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1tag"), type_of("c1box"), NULL, &opt));

  ASSERT_FALSE(is_eqtype(type_of("c1iso"), type_of("c1tag"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1ref"), type_of("c1tag"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1val"), type_of("c1tag"), NULL, &opt));
  ASSERT_FALSE(is_eqtype(type_of("c1box"), type_of("c1tag"), NULL, &opt));
  ASSERT_TRUE (is_eqtype(type_of("c1tag"), type_of("c1tag"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsNone)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z[X: (Bool & None)](none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    union: (Bool | None), intersect: X)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_none(type_of("none")));
  ASSERT_FALSE(is_none(type_of("bool")));
  ASSERT_FALSE(is_none(type_of("u8")));
  ASSERT_FALSE(is_none(type_of("u16")));
  ASSERT_FALSE(is_none(type_of("u32")));
  ASSERT_FALSE(is_none(type_of("usize")));
  ASSERT_FALSE(is_none(type_of("u64")));
  ASSERT_FALSE(is_none(type_of("u128")));
  ASSERT_FALSE(is_none(type_of("i8")));
  ASSERT_FALSE(is_none(type_of("i16")));
  ASSERT_FALSE(is_none(type_of("i32")));
  ASSERT_FALSE(is_none(type_of("isize")));
  ASSERT_FALSE(is_none(type_of("i64")));
  ASSERT_FALSE(is_none(type_of("i128")));
  ASSERT_FALSE(is_none(type_of("f32")));
  ASSERT_FALSE(is_none(type_of("f64")));
  ASSERT_FALSE(is_none(type_of("c1")));
  ASSERT_FALSE(is_none(type_of("p1")));
  ASSERT_FALSE(is_none(type_of("t1")));
  ASSERT_FALSE(is_none(type_of("union")));
  ASSERT_FALSE(is_none(constraint_of("intersect")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsBool)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z[X: (Bool & None)](none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    union: (Bool | None), intersect: X)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(is_bool(type_of("none")));
  ASSERT_TRUE(is_bool(type_of("bool")));
  ASSERT_FALSE(is_bool(type_of("u8")));
  ASSERT_FALSE(is_bool(type_of("u16")));
  ASSERT_FALSE(is_bool(type_of("u32")));
  ASSERT_FALSE(is_bool(type_of("usize")));
  ASSERT_FALSE(is_bool(type_of("u64")));
  ASSERT_FALSE(is_bool(type_of("u128")));
  ASSERT_FALSE(is_bool(type_of("i8")));
  ASSERT_FALSE(is_bool(type_of("i16")));
  ASSERT_FALSE(is_bool(type_of("i32")));
  ASSERT_FALSE(is_bool(type_of("isize")));
  ASSERT_FALSE(is_bool(type_of("i64")));
  ASSERT_FALSE(is_bool(type_of("i128")));
  ASSERT_FALSE(is_bool(type_of("f32")));
  ASSERT_FALSE(is_bool(type_of("f64")));
  ASSERT_FALSE(is_bool(type_of("c1")));
  ASSERT_FALSE(is_bool(type_of("p1")));
  ASSERT_FALSE(is_bool(type_of("t1")));
  ASSERT_FALSE(is_bool(type_of("union")));
  ASSERT_FALSE(is_bool(constraint_of("intersect")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsFloat)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z[X: (F32 & None), Y: (F32 & F64)](none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    f32ornone: (F32 | None), f32andnone: X,\n"
    "    f32or64: (F32 | F64), f32and64: Y)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(is_float(type_of("none")));
  ASSERT_FALSE(is_float(type_of("bool")));
  ASSERT_FALSE(is_float(type_of("u8")));
  ASSERT_FALSE(is_float(type_of("u16")));
  ASSERT_FALSE(is_float(type_of("u32")));
  ASSERT_FALSE(is_float(type_of("usize")));
  ASSERT_FALSE(is_float(type_of("u64")));
  ASSERT_FALSE(is_float(type_of("u128")));
  ASSERT_FALSE(is_float(type_of("i8")));
  ASSERT_FALSE(is_float(type_of("i16")));
  ASSERT_FALSE(is_float(type_of("i32")));
  ASSERT_FALSE(is_float(type_of("isize")));
  ASSERT_FALSE(is_float(type_of("i64")));
  ASSERT_FALSE(is_float(type_of("i128")));
  ASSERT_TRUE(is_float(type_of("f32")));
  ASSERT_TRUE(is_float(type_of("f64")));
  ASSERT_FALSE(is_float(type_of("c1")));
  ASSERT_FALSE(is_float(type_of("p1")));
  ASSERT_FALSE(is_float(type_of("t1")));
  ASSERT_FALSE(is_float(type_of("f32ornone")));
  ASSERT_FALSE(is_float(constraint_of("f32andnone")));
  ASSERT_FALSE(is_float(type_of("f32or64")));
  ASSERT_FALSE(is_float(constraint_of("f32and64")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsInteger)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z[X: (U8 & None), Y: (U8 & I32)](none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    u8ornone: (U8 | None), u8andnone: X,\n"
    "    u8ori32: (U8 | I32), u8andi32: Y)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(is_integer(type_of("none")));
  ASSERT_FALSE(is_integer(type_of("bool")));
  ASSERT_TRUE(is_integer(type_of("u8")));
  ASSERT_TRUE(is_integer(type_of("u16")));
  ASSERT_TRUE(is_integer(type_of("u32")));
  ASSERT_TRUE(is_integer(type_of("usize")));
  ASSERT_TRUE(is_integer(type_of("u64")));
  ASSERT_TRUE(is_integer(type_of("u128")));
  ASSERT_TRUE(is_integer(type_of("i8")));
  ASSERT_TRUE(is_integer(type_of("i16")));
  ASSERT_TRUE(is_integer(type_of("i32")));
  ASSERT_TRUE(is_integer(type_of("isize")));
  ASSERT_TRUE(is_integer(type_of("i64")));
  ASSERT_TRUE(is_integer(type_of("i128")));
  ASSERT_FALSE(is_integer(type_of("f32")));
  ASSERT_FALSE(is_integer(type_of("f64")));
  ASSERT_FALSE(is_integer(type_of("c1")));
  ASSERT_FALSE(is_integer(type_of("p1")));
  ASSERT_FALSE(is_integer(type_of("t1")));
  ASSERT_FALSE(is_integer(type_of("u8ornone")));
  ASSERT_FALSE(is_integer(constraint_of("u8andnone")));
  ASSERT_FALSE(is_integer(type_of("u8ori32")));
  ASSERT_FALSE(is_integer(constraint_of("u8andi32")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsMachineWord)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z[X: (U8 & None), Y: (U8 & I32)](none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    u8ornone: (U8 | None), u8andnone: X,\n"
    "    u8ori32: (U8 | I32), u8andi32: Y)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_FALSE(is_machine_word(type_of("none")));
  ASSERT_TRUE(is_machine_word(type_of("bool")));
  ASSERT_TRUE(is_machine_word(type_of("u8")));
  ASSERT_TRUE(is_machine_word(type_of("u16")));
  ASSERT_TRUE(is_machine_word(type_of("u32")));
  ASSERT_TRUE(is_machine_word(type_of("usize")));
  ASSERT_TRUE(is_machine_word(type_of("u64")));
  ASSERT_TRUE(is_machine_word(type_of("u128")));
  ASSERT_TRUE(is_machine_word(type_of("i8")));
  ASSERT_TRUE(is_machine_word(type_of("i16")));
  ASSERT_TRUE(is_machine_word(type_of("i32")));
  ASSERT_TRUE(is_machine_word(type_of("isize")));
  ASSERT_TRUE(is_machine_word(type_of("i64")));
  ASSERT_TRUE(is_machine_word(type_of("i128")));
  ASSERT_TRUE(is_machine_word(type_of("f32")));
  ASSERT_TRUE(is_machine_word(type_of("f64")));
  ASSERT_FALSE(is_machine_word(type_of("c1")));
  ASSERT_FALSE(is_machine_word(type_of("p1")));
  ASSERT_FALSE(is_machine_word(type_of("t1")));
  ASSERT_FALSE(is_machine_word(type_of("u8ornone")));
  ASSERT_FALSE(is_machine_word(constraint_of("u8andnone")));
  ASSERT_FALSE(is_machine_word(type_of("u8ori32")));
  ASSERT_FALSE(is_machine_word(constraint_of("u8andi32")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsConcrete)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z[X: (T1 val & None), Y: (C1 & T1)](none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    t1ornone: (T1 | None), t1andnone: X,\n"
    "    c1ort1: (C1 | T1), c1andt1: Y)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_concrete(type_of("none")));
  ASSERT_TRUE(is_concrete(type_of("bool")));
  ASSERT_TRUE(is_concrete(type_of("u8")));
  ASSERT_TRUE(is_concrete(type_of("u16")));
  ASSERT_TRUE(is_concrete(type_of("u32")));
  ASSERT_TRUE(is_concrete(type_of("usize")));
  ASSERT_TRUE(is_concrete(type_of("u64")));
  ASSERT_TRUE(is_concrete(type_of("u128")));
  ASSERT_TRUE(is_concrete(type_of("i8")));
  ASSERT_TRUE(is_concrete(type_of("i16")));
  ASSERT_TRUE(is_concrete(type_of("i32")));
  ASSERT_TRUE(is_concrete(type_of("isize")));
  ASSERT_TRUE(is_concrete(type_of("i64")));
  ASSERT_TRUE(is_concrete(type_of("i128")));
  ASSERT_TRUE(is_concrete(type_of("f32")));
  ASSERT_TRUE(is_concrete(type_of("f64")));
  ASSERT_TRUE(is_concrete(type_of("c1")));
  ASSERT_TRUE(is_concrete(type_of("p1")));
  ASSERT_FALSE(is_concrete(type_of("t1")));
  ASSERT_FALSE(is_concrete(type_of("t1ornone")));
  ASSERT_TRUE(is_concrete(constraint_of("t1andnone")));
  ASSERT_FALSE(is_concrete(type_of("c1ort1")));
  ASSERT_TRUE(is_concrete(constraint_of("c1andt1")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeArrow)
{
  const char* src =
    "trait T1\n"
    "  new tag create()\n"
    "interface Test\n"
    "  fun f[A, B: T1 #read](a: A, this_a: this->A, b_a: B->A,\n"
    "    b_b_a: B->B->A, box_a: box->A, val_a: val->A)\n"
    "";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("a"), type_of("a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("a"), type_of("this_a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("a"), type_of("b_a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("a"), type_of("b_b_a"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("this_a"), type_of("a"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("this_a"), type_of("this_a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("this_a"), type_of("b_a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("this_a"), type_of("b_b_a"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("b_a"), type_of("a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("b_a"), type_of("this_a"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b_a"), type_of("b_a"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b_a"), type_of("b_b_a"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("b_b_a"), type_of("a"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("b_b_a"), type_of("this_a"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b_b_a"), type_of("b_a"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b_b_a"), type_of("b_b_a"), NULL, &opt));

  ASSERT_TRUE(is_subtype(type_of("val_a"), type_of("box_a"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsFunTagSubBe)
{
  const char* src =
    "trait tag T\n"
    "  be foo()\n"

    "class tag C is T\n"
    "  fun tag foo() => None\n"

    "interface Test\n"
    "  fun z(t: T, c: C)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("c"), type_of("t"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsBeSubFunTag)
{
  const char* src =
    "trait tag T\n"
    "  fun tag foo()\n"

    "actor A is T\n"
    "  be foo() => None\n"

    "interface Test\n"
    "  fun z(t: T, a: A)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("a"), type_of("t"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsTypeparamSubIntersect)
{
  const char* src =
    "class B\n"
    "  fun f[A: (I32 & Real[A])](a: A) =>\n"
    "    None";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ast_t* constraint = constraint_of("a");
  ASSERT_TRUE(is_subtype(type_of("a"), constraint, NULL, &opt));
  ASSERT_TRUE(is_subtype(constraint, type_of("a"), NULL, &opt));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, TupleValRefSubAnyBox)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C val, C ref)) =>\n"
    "    let x': Any box = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTagTagSubAnyTag)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C tag, C tag)) =>\n"
    "    let x': Any tag = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTagTagNotSubAnyVal)
{
  // Each element must be a subtype of Any val, and C tag isn't.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C tag, C tag)) =>\n"
    "    let x': Any val = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleRefValOrValSubAnyBox)
{
  const char* src =
    "class C\n"
    "class D\n"

    "primitive P\n"
    "  fun apply(x: (C ref, (C val | D val))) =>\n"
    "    let x': Any box = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleValTagSubAnyShare)
{
  const char* src =
    "class C[A: Any #share]\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    C[(String val, String tag)]";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleValRefNotSubAnyShare)
{
  const char* src =
    "class C[A: Any #share]\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    C[(String val, String ref)]";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, TupleWithNosupertypeElementNotSubAny)
{
  // A tuple is a subtype of a top type only when each element is a subtype
  // of that type on its own.
  const char* src =
    "class \\nosupertype\\ N\n"

    "primitive P\n"
    "  fun apply(x: (N tag, U32 val)) =>\n"
    "    let x': Any tag = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithBareElementNotSubAny)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = @{(x: U32): U32 => x}\n"
    "    let x': Any val = (f, U32(1))\n";

  const char* errs[] = { "right side must be a subtype of left side", NULL };
  const char* frame0[] = {
    "(@{(U32): U32} val, U32 val^) is not a subtype of Any val^: the element "
    "@{(U32): U32} val is not a subtype of Any val^",
    "@{(U32): U32} val is not a subtype of Any val^: their bareness differ",
    NULL
  };
  const char** frames[] = { frame0, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(SubTypeTest, TupleWithStructElementNotSubAny)
{
  const char* src =
    "struct S\n"
    "  var d: U64 = 0\n"

    "actor Sink\n"
    "  be take(a: Any val) => None\n"

    "primitive P\n"
    "  fun apply(x: (S val, U32 val)) =>\n"
    "    let x': Any val = consume x\n"
    "    Sink.take((recover val S end, U64(3)))\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    "argument not assignable to parameter",
    NULL
  };
  const char* frame0[] = {
    "(S val^, U32 val^) is not a subtype of Any val^: the element S val^ is "
    "not a subtype of Any val^",
    "S val^ is not a subtype of Any val^: a struct can't be a subtype of an "
    "interface",
    NULL
  };
  const char* frame1[] = {
    "argument type is (S val^, U64 val^)",
    "parameter type requires Any val^",
    "(S val^, U64 val^) is not a subtype of Any val^: the element S val^ is "
    "not a subtype of Any val^",
    "S val^ is not a subtype of Any val^: a struct can't be a subtype of an "
    "interface",
    NULL
  };
  const char** frames[] = { frame0, frame1, NULL };

  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(SubTypeTest, TupleWithStructElementNotSubUnionWithAny)
{
  const char* src =
    "struct S\n"

    "primitive P\n"
    "  fun apply(x: (S val, U32 val)) =>\n"
    "    let x': (Any val | None) = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithNosupertypeElementNotSubEmptyInterface)
{
  const char* src =
    "class \\nosupertype\\ N\n"
    "interface Empty\n"

    "primitive P\n"
    "  fun apply(x: (N tag, U32 val)) =>\n"
    "    let x': Empty tag = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithNestedNosupertypeElementNotSubAny)
{
  const char* src =
    "class \\nosupertype\\ N\n"

    "primitive P\n"
    "  fun apply(x: (U32 val, (N tag, U32 val))) =>\n"
    "    let x': Any tag = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithUnionElementContainingNosupertypeNotSubAny)
{
  const char* src =
    "class \\nosupertype\\ N\n"

    "primitive P\n"
    "  fun apply(x: ((N tag | U32 val), U32 val)) =>\n"
    "    let x': Any tag = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithNosupertypeElementOutsideAnyConstraint)
{
  const char* src =
    "class \\nosupertype\\ N\n"
    "class C[A: Any #any]\n"

    "primitive P\n"
    "  fun apply() =>\n"
    "    C[(N, U32)]";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, TupleWithUnconstrainedTypeParamElementNotSubAny)
{
  const char* src =
    "primitive P\n"
    "  fun apply[A](x: (A, U32 val)) =>\n"
    "    let x': Any tag = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithAnyAnyConstrainedTypeParamElementSubAnyTag)
{
  const char* src =
    "primitive P\n"
    "  fun apply[A: Any #any](x: (A, U32 val)) =>\n"
    "    let x': Any tag = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleWithAnyConstrainedTypeParamElementSubAny)
{
  const char* src =
    "primitive P\n"
    "  fun apply[A: Any val](x: (A, U32 val)) =>\n"
    "    let x': Any val = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleValTagOutsideAnyReadConstraint)
{
  // Actr tag doesn't satisfy Any #read, so the tuple doesn't either.
  const char* src =
    "actor Actr\n"

    "type Rec is (USize, Actr tag)\n"

    "class PQ[T: Any #read]\n"
    "  let _data: Array[T]\n"
    "  new create() => _data = Array[T]\n"
    "  fun ref insert(value: T) => _data.push(value)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    PQ[Rec]";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(SubTypeTest, TupleValTagSatisfiesAnySendConstraint)
{
  // Both USize and Actr tag are sendable.
  const char* src =
    "actor Actr\n"

    "type Rec is (USize, Actr tag)\n"

    "class Q[T: Any #send]\n"
    "  let _data: Array[T]\n"
    "  new create() => _data = Array[T]\n"
    "  fun ref insert(value: T) => _data.push(consume value)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q = Q[Rec]\n"
    "    q.insert((1, Actr))";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleValTagWithExplicitValCap)
{
  // A capability on a tuple type alias is an error: a tuple has no
  // capability of its own.
  const char* src =
    "actor Actr\n"

    "type Rec is (USize, Actr tag)\n"

    "class PQ[T: Any #read]\n"
    "  let _data: Array[T]\n"
    "  new create() => _data = Array[T]\n"
    "  fun ref insert(value: T) => _data.push(value)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let pq = PQ[Rec val]\n"
    "    pq.insert((1, Actr))";

  TEST_ERRORS_1(src, "can't apply a capability to a tuple type alias");
}


TEST_F(SubTypeTest, TupleIsoValNotSubAnyIso)
{
  // C val isn't a subtype of Any iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C val)) =>\n"
    "    let x': Any iso = consume x";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "(C iso^, C val^) is not a subtype of Any iso^: the element C val^ is not "
    "a subtype of Any iso^",
    "C val^ is not a subtype of Any iso^: val^ is not a subcap of iso^",
    NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(SubTypeTest, TupleViewpointElementOutsideConcreteConstraint)
{
  // K->String trn is String trn, val or box. String trn isn't an Any box, so
  // the tuple isn't either, for some K (#7576).
  const char* src =
    "class Holder[A: Any box]\n"
    "  var x: A\n"
    "  new create(a: A) => x = a\n"

    "primitive Mk[K: Con #read]\n"
    "  fun take(h: Holder[(K->String trn, U8)]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, TupleBoxTagNotSubAnyBox)
{
  // C tag isn't a subtype of Any box.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C box, C tag)) =>\n"
    "    let x': Any box = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleTrnValNotSubAnyTrn)
{
  // C val isn't a subtype of Any trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C trn, C val)) =>\n"
    "    let x': Any trn = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleValBoxSubAnyBox)
{
  // C val and C box are both subtypes of Any box.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C val, C box)) =>\n"
    "    let x': Any box = x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleIsoTrnConsumedSubAnyTrn)
{
  // C iso^ and C trn^ are both subtypes of Any trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C trn)) =>\n"
    "    let x': Any trn = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTrnBoxNotSubAnyRef)
{
  // C box isn't a subtype of Any ref.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C trn, C box)) =>\n"
    "    let x': Any ref = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleTrnBoxNotSubAnyTrn)
{
  // C box isn't a subtype of Any trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C trn, C box)) =>\n"
    "    let x': Any trn = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleValBoxNotSubAnyVal)
{
  // C box isn't a subtype of Any val.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C val, C box)) =>\n"
    "    let x': Any val = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleRefIsoNotSubAnyVal)
{
  // Neither C ref nor C iso^ is a subtype of Any val.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C ref, C iso)) =>\n"
    "    let x': Any val = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleIsoIsoConsumedSubAnyIso)
{
  // Consuming the tuple makes each element iso^, and each is an Any iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C iso)) =>\n"
    "    let x': Any iso = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleIsoIsoNonEphemeralNotSubAnyIso)
{
  // Without consume, each C iso aliases to C tag, which isn't a subtype of
  // Any iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C iso)) =>\n"
    "    let x': Any iso = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleGenericReadCapAndTagNotSubAnyRef)
{
  // Neither a #read type parameter nor C tag is a subtype of Any ref.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: Any #read](x: (A, C tag)) =>\n"
    "    let x': Any ref = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(SubTypeTest, TupleGenericReadCapAndTagSubAnyTag)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: Any #read](x: (A, C tag)) =>\n"
    "    let x': Any tag = x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleGenericReadCapNotSubAnyVal)
{
  // A #read type parameter can be ref or box, which aren't subtypes of
  // Any val, though C val is.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: Any #read](x: (A, C val)) =>\n"
    "    let x': Any val = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleNestedNotSubAnyIso)
{
  // The per-element rule applies to a nested tuple's elements too: only the
  // nested C val isn't a subtype of Any iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: ((C iso, C val), C iso)) =>\n"
    "    let x': Any iso = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(SubTypeTest, TupleNestedIsoConsumedSubAnyIso)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: ((C iso, C iso), C iso)) =>\n"
    "    let x': Any iso = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTypeParamElementNotSubAnyRef)
{
  // A ref type parameter is an Any ref, but C val isn't.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: C ref](x: (A, C val)) =>\n"
    "    let x': Any ref = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(SubTypeTest, TupleTypeParamElementSubAnyRef)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: C ref](x: (A, C ref)) =>\n"
    "    let x': Any ref = x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleAliasCapAnnotationIsError)
{
  // Any capability on a tuple type alias is rejected.
  const char* src =
    "type Pair is (String, U64)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Pair val = (\"hello\", 42)";

  TEST_ERRORS_1(src, "can't apply a capability to a tuple type alias");
}


TEST_F(SubTypeTest, TupleAliasCapAnnotationEphemeralIsError)
{
  // An ephemeral annotation on a tuple type alias is also rejected.
  const char* src =
    "type Pair is (String, U64)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Pair iso^ = (\"hello\", 42)";

  TEST_ERRORS_1(src, "can't apply a capability to a tuple type alias");
}


TEST_F(SubTypeTest, BoxArrowTypeParamReifiedWithTypeParam)
{
  const char* src =
    "interface _V[A: _V[A] ref]\n"
    "  fun ref reset(delta: A): A\n"
    "  fun ref converge(other: box->A)\n"

    "class ref Container[V: _V[V] ref] is _V[Container[V]]\n"
    "  let _value: V\n"
    "  new ref create(value': V) => _value = value'\n"

    "  fun ref reset(delta: Container[V]): Container[V] =>\n"
    "    _value.reset(delta._value)\n"
    "    delta\n"

    "  fun ref converge(other: Container[V] box) =>\n"
    "    _value.converge(other._value)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}
TEST_F(SubTypeTest, ConsumeIsoSubRef)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: C iso) =>\n"
    "    let x': C ref = consume x";

  TEST_COMPILE(src);
}
TEST_F(SubTypeTest, IsoNotSubRef)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: C iso) =>\n"
    "    let x': C ref = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}
TEST_F(SubTypeTest, CantConsumeRefToIso)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: C ref) =>\n"
    "    let x': C ref = consume iso x";

  TEST_ERRORS_1(src, "can't consume to this capability");
}
TEST_F(SubTypeTest, ConsumeRefNotIso)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: C ref) =>\n"
    "    let x': C iso = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(SubTypeTest, RecursiveInterfaceCompiles)
{
  // Guards against the ponylang/ponyc#1216 fix being too aggressive.
  // Self-referential interfaces must still type-check via the
  // type_assume coinductive mechanism, independent of the
  // recursion-divergence guard in guard_stops_pair.
  const char* src =
    "interface I\n"
    "  fun ref f(): I\n"

    "interface J[A]\n"
    "  fun ref g(): J[A]\n"

    "class C is I\n"
    "  fun ref f(): I => this\n"

    "class D[A] is J[A]\n"
    "  fun ref g(): J[A] => this\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: I = C\n"
    "    let d: J[U32] = D[U32]";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, MutuallyRecursiveInterfacesCompile)
{
  // Additional ponylang/ponyc#1216 guardrail: mutually-recursive
  // interfaces where each interface's method returns the other must
  // still type-check. The subtype check recurses through B's
  // structural check and back to A, closing the proof via the
  // type_assume coinductive mechanism across def-pair boundaries
  // rather than inside a single def.
  const char* src =
    "interface A\n"
    "  fun ref get_b(): B\n"

    "interface B\n"
    "  fun ref get_a(): A\n"

    "class ConcreteA is A\n"
    "  new create() => None\n"
    "  fun ref get_b(): B => ConcreteB\n"

    "class ConcreteB is B\n"
    "  new create() => None\n"
    "  fun ref get_a(): A => ConcreteA\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = ConcreteA\n"
    "    let b: B = ConcreteB";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleOfUnionsIsNotSubtypeOfUnionOfTuples)
{
  // Subtyping doesn't distribute a tuple over the unions in its elements, so
  // a tuple of unions isn't a subtype of the union of its combinations.
  const char* src =
    "class C1\n"
    "class C2\n"

    "primitive P\n"
    "  fun apply(x: ((C1 | C2), C1)): ((C1, C1) | (C2, C1)) =>\n"
    "    x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(SubTypeTest, ViewpointReifyDoesNotClobberConcretizedTypeParam)
{
  const char* src =
    "trait I[T: I[T] #read]\n"
    "  fun box get(): this->T\n"
    "class C is I[C]\n"
    "  fun box get(): this->C => this\n"
    "primitive P\n"
    "  fun test[T: I[T] #read](f: {(): T} val) =>\n"
    "    let v = recover val f() end\n"
    "    let y: T = v.get()\n";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, ViewpointReifyDoesNotClobberConcretizedTypeParamContravariant)
{
  const char* src =
    "trait I[T: I[T] #read]\n"
    "  fun box put(x: this->T) => None\n"
    "primitive P\n"
    "  fun test[T: I[T] #read](f: {(): T} val, y: T) =>\n"
    "    let v = recover val f() end\n"
    "    v.put(y)\n";

  const char* errs[] = {
    "argument not assignable to parameter",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, ViewpointReifyPreservesIftypeNarrowedConstraint)
{
  const char* src =
    "trait A\n"
    "class Box[T: Any #read]\n"
    "  fun box get(): this->T ? => error\n"
    "primitive P\n"
    "  fun test[T: Any #read](b: Box[T] box): A box ? =>\n"
    "    iftype T <: A #read then\n"
    "      b.get()?\n"
    "    else\n"
    "      error\n"
    "    end\n";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, ViewpointReifySendAliasedTypeArgDoesNotSmear)
{
  // Comparing val->T! against val->T reifies T! first; ! must not smear onto
  // the unaliased T in val->T (for T = iso, val->iso! is tag, not <: val;
  // val->T is self-aliasing so removing ! from x compiles without consume).
  const char* src =
    "primitive P\n"
    "  fun bad[T: Any #send](x: val->T!): val->T =>\n"
    "    x\n";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, ViewpointReifyEphemeralTypeArgDoesNotSmear)
{
  // Reifying the pair (trn->T^, trn->T) splits T^ first; ^ must not smear
  // onto the unaliased T in trn->T (for T = iso, trn->iso = iso is not <:
  // trn->iso^ = iso^).
  const char* src =
    "primitive P\n"
    "  fun f[T: Any #send](a: trn->T^, b: trn->T) =>\n"
    "    None\n";

  TEST_COMPILE(src);

  ast_t* a = type_of("a");
  ast_t* b = type_of("b");
  ast_t* r_a = NULL;
  ast_t* r_b = NULL;
  ASSERT_TRUE(viewpoint_reifypair(a, b, a, &r_a, &r_b, &opt));
  ASSERT_NE((void*)NULL, r_a);
  ASSERT_NE((void*)NULL, r_b);
  ASSERT_FALSE(is_subtype(r_b, r_a, NULL, &opt));
  ASSERT_TRUE(is_subtype(r_a, r_b, NULL, &opt));
  viewpoint_reify_free(r_a, r_b);
}


TEST_F(SubTypeTest, ViewpointUpperNestedArrowTagLhsRejected)
{
  const char* src =
    "trait B\n"
    "primitive P\n"
    "  fun bad[U: Con tag, T: B iso](x: U->trn->T): B tag =>\n"
    "    x\n";

  const char* errs[] = {
    "U tag can't be a viewpoint, because it can be a tag",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, DontcareSubtypingAndExactDontcare)
{
  // From issue #6970.
  const char* src =
    "interface Test\n"
    "  fun z(u: U32, s: String, a_ref: Any ref, a_box: Any box,\n"
    "    us: (U32, String), uu: (U32, U32))";

  TEST_COMPILE(src);

  ast_t* t_u32 = type_of("u");
  ast_t* t_str = type_of("s");
  ast_t* t_any_ref = type_of("a_ref");
  ast_t* t_any_box = type_of("a_box");
  ast_t* t_us = type_of("us");
  ast_t* t_uu = type_of("uu");

  ast_t* dc = ast_from(t_u32, TK_DONTCARETYPE);
  ast_t* b_true = ast_from(t_u32, TK_BOOL_TRUE);

  ast_t* dc_str = ast_from(t_u32, TK_TUPLETYPE);
  ast_append(dc_str, ast_dup(dc));
  ast_append(dc_str, ast_dup(t_str));

  ast_t* dc_u32 = ast_from(t_u32, TK_TUPLETYPE);
  ast_append(dc_u32, ast_dup(dc));
  ast_append(dc_u32, ast_dup(t_u32));

  ast_t* u32_dc = ast_from(t_u32, TK_TUPLETYPE);
  ast_append(u32_dc, ast_dup(t_u32));
  ast_append(u32_dc, ast_dup(dc));

  ast_t* u_u32_str = ast_from(t_u32, TK_UNIONTYPE);
  ast_append(u_u32_str, ast_dup(t_u32));
  ast_append(u_u32_str, ast_dup(t_str));

  ast_t* u_u32_dc = ast_from(t_u32, TK_UNIONTYPE);
  ast_append(u_u32_dc, ast_dup(t_u32));
  ast_append(u_u32_dc, ast_dup(dc));

  ast_t* u_dc_dc = ast_from(t_u32, TK_UNIONTYPE);
  ast_append(u_dc_dc, ast_dup(dc));
  ast_append(u_dc_dc, ast_dup(dc));

  ast_t* i_dc_u32 = ast_from(t_u32, TK_ISECTTYPE);
  ast_append(i_dc_u32, ast_dup(dc));
  ast_append(i_dc_u32, ast_dup(t_u32));

  ast_t* i_dc_dc = ast_from(t_u32, TK_ISECTTYPE);
  ast_append(i_dc_dc, ast_dup(dc));
  ast_append(i_dc_dc, ast_dup(dc));

  ast_t* i_u32_str = ast_from(t_u32, TK_ISECTTYPE);
  ast_append(i_u32_str, ast_dup(t_u32));
  ast_append(i_u32_str, ast_dup(t_str));

  // Standard subtyping: any type is a subtype of `_`, while `_` is a subtype
  // only of `_` (or compound types satisfied by `_`).
  ASSERT_TRUE(is_subtype(t_u32, dc, NULL, &opt));
  ASSERT_TRUE(is_subtype(dc, dc, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc, t_u32, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc, t_any_ref, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc, t_any_box, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc, u_u32_str, NULL, &opt));
  ASSERT_TRUE(is_subtype(dc, u_u32_dc, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc, i_dc_u32, NULL, &opt));
  ASSERT_TRUE(is_subtype(dc, i_dc_dc, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc, b_true, NULL, &opt));
  ASSERT_TRUE(is_subtype(b_true, dc, NULL, &opt));

  // Tuple subtyping with `_`.
  ASSERT_TRUE(is_subtype(t_us, dc_str, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc_str, t_us, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc_u32, u32_dc, NULL, &opt));
  ASSERT_FALSE(is_subtype(u32_dc, dc_u32, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc_u32, t_any_ref, NULL, &opt));
  ASSERT_FALSE(is_subtype(dc_u32, t_any_box, NULL, &opt));

  // Exact-dontcare subtyping: concrete types are not subtypes of `_`.
  ASSERT_FALSE(is_subtype_exact_dontcare(t_u32, dc, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(dc, dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(dc, t_u32, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(dc, u_u32_str, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(t_u32, u_u32_dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(t_str, u_u32_dc, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(dc, u_u32_dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(u_u32_dc, dc, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(u_dc_dc, dc, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(i_dc_u32, dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(i_u32_str, dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(dc, i_dc_u32, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(dc, i_dc_dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(b_true, dc, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(t_us, dc_str, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(t_uu, dc_u32, &opt));
  ASSERT_TRUE(is_subtype_exact_dontcare(dc_u32, dc_u32, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(dc_u32, t_any_ref, &opt));
  ASSERT_FALSE(is_subtype_exact_dontcare(dc_u32, t_any_box, &opt));

  // Standard subtyping is restored after is_subtype_exact_dontcare returns.
  ASSERT_TRUE(is_subtype(t_u32, dc, NULL, &opt));

  // contains_dontcare recurses through unions, intersections, and tuples.
  ast_t* tuple_with_u_dc = ast_from(t_u32, TK_TUPLETYPE);
  ast_append(tuple_with_u_dc, ast_dup(u_u32_dc));
  ast_append(tuple_with_u_dc, ast_dup(t_u32));

  ASSERT_TRUE(contains_dontcare(dc));
  ASSERT_TRUE(contains_dontcare(dc_u32));
  ASSERT_TRUE(contains_dontcare(u_u32_dc));
  ASSERT_TRUE(contains_dontcare(i_dc_u32));
  ASSERT_TRUE(contains_dontcare(tuple_with_u_dc));
  ASSERT_FALSE(contains_dontcare(t_u32));
  ASSERT_FALSE(contains_dontcare(t_us));
  ASSERT_FALSE(contains_dontcare(u_u32_str));
  ASSERT_FALSE(contains_dontcare(i_u32_str));
  ASSERT_FALSE(is_subtype(tuple_with_u_dc, t_any_ref, NULL, &opt));

  // type_union and type_isect preserve concrete types alongside `_`
  // independently of operand order.
  ast_t* union_a = type_union(&opt, u_u32_str, dc);
  ast_t* union_b = type_union(&opt, dc, u_u32_str);
  ASSERT_EQ(ast_id(union_a), TK_UNIONTYPE);
  ASSERT_EQ(ast_childcount(union_a), (size_t)3);
  ASSERT_EQ(ast_id(union_b), TK_UNIONTYPE);
  ASSERT_EQ(ast_childcount(union_b), (size_t)3);

  ast_t* isect_a = type_isect(&opt, t_u32, dc);
  ast_t* isect_b = type_isect(&opt, dc, t_u32);
  ASSERT_EQ(ast_id(isect_a), TK_ISECTTYPE);
  ASSERT_EQ(ast_childcount(isect_a), (size_t)2);
  ASSERT_EQ(ast_id(isect_b), TK_ISECTTYPE);
  ASSERT_EQ(ast_childcount(isect_b), (size_t)2);

  ast_t* isect_a_str = type_isect(&opt, isect_a, t_str);
  ast_t* isect_str_b = type_isect(&opt, t_str, isect_b);
  ASSERT_EQ(ast_id(isect_a_str), TK_ISECTTYPE);
  ASSERT_EQ(ast_childcount(isect_a_str), (size_t)3);
  ASSERT_EQ(ast_id(isect_str_b), TK_ISECTTYPE);
  ASSERT_EQ(ast_childcount(isect_str_b), (size_t)3);

  ast_t* isect_dc_dc = type_isect(&opt, dc, dc);
  ASSERT_EQ(ast_id(isect_dc_dc), TK_DONTCARETYPE);

  if(isect_dc_dc != dc)
    ast_free_unattached(isect_dc_dc);
  ast_free_unattached(isect_str_b);
  ast_free_unattached(isect_a_str);
  ast_free_unattached(isect_b);
  ast_free_unattached(isect_a);
  ast_free_unattached(union_b);
  ast_free_unattached(union_a);
  ast_free_unattached(tuple_with_u_dc);

  ast_free_unattached(i_u32_str);
  ast_free_unattached(i_dc_dc);
  ast_free_unattached(i_dc_u32);
  ast_free_unattached(u_dc_dc);
  ast_free_unattached(u_u32_dc);
  ast_free_unattached(u_u32_str);
  ast_free_unattached(u32_dc);
  ast_free_unattached(dc_u32);
  ast_free_unattached(dc_str);
  ast_free_unattached(b_true);
  ast_free_unattached(dc);
}


TEST_F(SubTypeTest, FunSubFunUnconsumableParam)
{
  const char* src =
    "trait A\n"
    "trait B\n"

    "interface IValid\n"
    "  fun f(x: U8)\n"

    "interface IInvalid\n"
    "  fun f(x: (A iso^ & B iso^))\n"

    "interface Test\n"
    "  fun z(i_valid: IValid, i_invalid: IInvalid)";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("i_invalid"), type_of("i_valid"),
    NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("i_valid"), type_of("i_invalid"),
    NULL, &opt));
}

TEST_F(SubTypeTest, PrimitiveSubInterfaceWithThisArrowResultKeepsRef)
{
  // `this` can be ref, so P's this->X box result can't match I's this->X ref
  // result.
  const char* src =
    "class X\n"
    "interface I\n"
    "  fun get(): this->X ref\n"
    "primitive P\n"
    "  fun get(): this->X box => X\n"
    "primitive Q\n"
    "  fun f(): I val => P";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, ClassNotSubInterfaceWithThisArrowResult)
{
  // A class's `this` can be ref, so C's this->X box result can't match I's
  // this->X ref result, even when the check runs inside a primitive's method.
  const char* src =
    "class X\n"
    "interface I\n"
    "  fun box get(): this->X ref\n"
    "class C\n"
    "  let x: X val = X\n"
    "  fun box get(): this->X box => x\n"
    "primitive P\n"
    "  fun apply(): I => C";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, ClassNotSubInterfaceWithThisArrowResultInSpecialization)
{
  const char* src =
    "class X\n"
    "interface I\n"
    "  fun get[A: Any val](a: A): this->X ref\n"
    "  fun get[A: Any val](a: A): this->X ref iftype A <: U32 val\n"
    "class C\n"
    "  var x: X ref = X\n"
    "  let y: X val = X\n"
    "  fun get[A: Any val](a: A): this->X ref => x\n"
    "  fun get[A: Any val](a: A): this->X box iftype A <: U32 val => y\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let i: I = C\n";

  // The error frames come from comparing the specializations with C's `this`
  // as the receiver, so they show the case where `this` is ref.
  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame0[] = {
    "X box is not a subtype of X ref: box is not a subcap of ref",
    "this->X box is not a subtype of this->X ref: "
      "X box is not a subtype of X ref",
    "method result this->X box is not a subtype of this->X ref",
    "this method 'get' isn't a subtype of the supertype's method below, "
      "and ponyc can't show that the two are never chosen for the same types",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(SubTypeTest, ClassIntersectionNotSubInterfaceWithThisArrowResult)
{
  const char* src =
    "class X\n"
    "interface I\n"
    "  fun get(): this->X ref\n"
    "interface J\n"
    "  fun h(): U8\n"
    "class C\n"
    "  let x: X val = X\n"
    "  fun get(): this->X box => x\n"
    "  fun h(): U8 => 1\n"
    "primitive P\n"
    "  fun apply[X1: (C ref & J ref)](c: X1): I => c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest,
  ClassIntersectionNotSubInterfaceWithThisArrowResultInSpecialization)
{
  const char* src =
    "class X\n"
    "interface I\n"
    "  fun get[A: Any val](a: A): this->X ref\n"
    "  fun get[A: Any val](a: A): this->X ref iftype A <: U32 val\n"
    "interface J\n"
    "  fun h(): U8\n"
    "class C\n"
    "  var x: X ref = X\n"
    "  let y: X val = X\n"
    "  fun get[A: Any val](a: A): this->X ref => x\n"
    "  fun get[A: Any val](a: A): this->X box iftype A <: U32 val => y\n"
    "  fun h(): U8 => 1\n"
    "primitive P\n"
    "  fun apply[X1: (C ref & J ref)](c: X1): I => c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, ClassResultAfterNestedPrimitiveComparisonStillChecked)
{
  // Comparing S.pair with I.pair first compares P with J val. After that
  // nested comparison, `this` in S.pair can still be ref.
  const char* src =
    "class X\n"
    "interface J\n"
    "  fun box get(): this->X ref\n"
    "primitive P\n"
    "  fun box get(): this->X ref => X\n"
    "interface I\n"
    "  fun box pair(): (J val, this->X ref)\n"
    "class S\n"
    "  let x: X val = X\n"
    "  fun box pair(): (P, this->X box) => (P, x)\n"
    "primitive Q\n"
    "  fun apply(): I => S";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, SpecializationGuardsInPrimitiveWithSameThisCapCover)
{
  // Control for SpecializationGuardsInPrimitiveKeepRefWithOtherResult: with
  // `box` in both guards, C's specialization covers I's.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #read]\n"
    "interface I[A: Any ref]\n"
    "  fun box get(a: A): (U8 | None)\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref\n"
    "class C[A: Any ref]\n"
    "  fun box get(a: A): (U8 | None) => None\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref => 2\n"
    "primitive P\n"
    "  fun apply(c: C[Cell[Foo box] ref] ref): I[Cell[Foo box] ref] ref =>\n"
    "    c";

  DO(test_compile(src, "expr"));
}

TEST_F(SubTypeTest, SpecializationGuardsInPrimitiveKeepRefWithOtherResult)
{
  // The guards belong to C's and I's methods, where `this` can be ref, so
  // Cell[this->Foo ref] and Cell[this->Foo box] are different guards, even
  // when the check runs inside a primitive's method. A ref receiver gets I's
  // specialization and C's unguarded method.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #read]\n"
    "interface I[A: Any ref]\n"
    "  fun box get(a: A): (U8 | None)\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref\n"
    "class C[A: Any ref]\n"
    "  fun box get(a: A): (U8 | None) => None\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo ref] ref => 2\n"
    "primitive P\n"
    "  fun apply(c: C[Cell[Foo box] ref] ref): I[Cell[Foo box] ref] ref =>\n"
    "    c";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame0[] = {
    "function return type: I[Cell[Foo box] ref] ref",
    "function body type: C[Cell[Foo box] ref] ref^",
    "None val is not a subtype of U8 val",
    "not every element of (U8 val | None val) is a subtype of U8 val",
    "method result (U8 val | None val) is not a subtype of U8 val",
    "if the receiver is a ref, this method 'get' is called, and it isn't a "
      "subtype of the supertype's method below",
    "the supertype's method",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(SubTypeTest, SpecializationGuardsShowTheReceiverThatFails)
{
  // I's specialization returns a U8, and C's method without a guard can return
  // None. C's specialization is never chosen for the receiver in the error.
  const struct { const char* i; const char* c; const char* typearg;
    const char* receiver; } rows[] =
  {
    {"this->Foo box", "this->Foo ref", "Foo box", "ref"},
    {"this->Foo box", "Bar", "Foo val", "val"},
    {"this->Foo ref", "Bar", "Foo box", "box"}
  };

  for(const auto& row : rows)
  {
    std::string arg = std::string("[Cell[") + row.typearg + "] ref] ref";
    std::string src = std::string(
      "class Foo\n"
      "class Bar\n"
      "class Cell[T: Any #any]\n"
      "interface I[A: Any ref]\n"
      "  fun box get(a: A): (U8 | None)\n"
      "  fun box get(a: A): U8 iftype A <: Cell[") + row.i + "] ref\n"
      "class C[A: Any ref]\n"
      "  fun box get(a: A): (U8 | None) => None\n"
      "  fun box get(a: A): U8 iftype A <: Cell[" + row.c + "] ref => 2\n"
      "primitive P\n"
      "  fun apply(c: C" + arg + "): I" + arg + " => c";
    std::string frame = std::string("if the receiver is a ") + row.receiver +
      ", this method 'get' is called, and it isn't a subtype of the "
      "supertype's method below";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "function body isn't the result type", frame.c_str()));
  }
}

TEST_F(SubTypeTest, SpecializationGuardsRuleOutAPattern)
{
  // A ref receiver gets a method from C that doesn't fit the one from I, so a
  // C is never an I.
  const char* never = "this pattern can never match";
  const struct { const char* guard; const char* body; const char* error; }
    rows[] =
  {
    {"this->Foo ref", "match c | let i: I[Cell[Foo box] ref] => 1 else 2 end",
      never},
    {"this->Foo ref", "try c as I[Cell[Foo box] ref]; 1 else 2 end", never},
    {"this->Foo box", "match c | let i: I[Cell[Foo box] ref] => 1 else 2 end",
      NULL},
    {"this->Foo box", "try c as I[Cell[Foo box] ref]; 1 else 2 end", NULL}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "class Foo\n"
      "class Cell[T: Any #any]\n"
      "interface I[A: Any #any]\n"
      "  fun box get(a: A): (U8 | None)\n"
      "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref\n"
      "class C[A: Any #any]\n"
      "  fun box get(a: A): (U8 | None) => None\n"
      "  fun box get(a: A): U8 iftype A <: Cell[") + row.guard +
      "] ref => 2\n"
      "primitive P\n"
      "  fun g(c: (C[Cell[Foo box] ref] | None)): U8 =>\n"
      "    " + row.body;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] = {row.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(SubTypeTest, SpecializationGuardsInPrimitiveWithSameResult)
{
  // The guards differ: Cell[this->Foo ref] and Cell[this->Foo box].
  // Every method here has the same result type, so each of C's methods is a
  // subtype of each of the supertype's, whichever one is chosen.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any #read]\n"
    "interface I[A: Any ref]\n"
    "  fun box get(a: A): U8\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref\n"
    "class C[A: Any ref]\n"
    "  fun box get(a: A): U8 => 1\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo ref] ref => 2\n"
    "primitive P\n"
    "  fun apply(c: C[Cell[Foo box] ref] ref): I[Cell[Foo box] ref] ref =>\n"
    "    c";

  DO(test_compile(src, "expr"));
}

TEST_F(SubTypeTest, TypeArgMustMeetArrowConstraintForEveryLeftCap)
{
  // With L #read, B is String ref, val or box. A String ref type argument
  // meets only the first, so it isn't inside A's constraint.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read]\n"
    "  fun take(h: Holder2[L->String ref, String ref]) => None";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  const char* frame1[] = {
    "argument: String ref",
    "constraint: L #read->String ref",
    "String ref is not in constraint String val: ref is not in constraint val",
    "String ref is not in constraint L #read->String ref: the viewpoint can be "
      "String val",
    NULL};
  const char** frames[] = {frame1, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(SubTypeTest, TypeParamTypeArgMustMeetArrowConstraintForEveryLeftCap)
{
  // M is String ref, which meets only one of String ref, val and box.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read, M: String ref]\n"
    "  fun take(h: Holder2[L->String ref, M]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, TypeArgMustMeetThisArrowConstraintForEveryReceiverCap)
{
  // In a fun box, this->String ref is String ref, val or box.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "class D\n"
    "  fun take(h: Holder2[this->String ref, String ref]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, ArrowConstraintMetWhenEveryCapAllowsIt)
{
  // L->String val is String val for every L, which String val meets.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read]\n"
    "  fun take(h: Holder2[L->String val, String val]) => None";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, ArrowTypeArgMustMeetArrowConstraintForEveryLeftCap)
{
  // val->N is String val, which meets only one of String ref, val and box.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read, N: String ref]\n"
    "  fun take(h: Holder2[L->String ref, val->N]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, ArrowConstraintMetBySameViewpointInTuple)
{
  // Both sides use L, so for each capability of L the tuple meets the
  // constraint.
  const char* src =
    "class Holder[B: Any #read, A: B]\n"
    "primitive Mk[L: Con #read]\n"
    "  fun take(h: Holder[L->Any ref, (L->String ref, L->String ref)]) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, ArrowConstraintMetByItsOwnTypeParam)
{
  // L->L is L for each capability of L.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: String #read]\n"
    "  fun take(h: Holder2[L->L, L]) => None";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, MethodConstraintNotMetForEveryLeftCap)
{
  // With L = Foo ref, C's f needs a String ref, but I's f can pass a
  // String val, so C[L->String ref] isn't an I.
  const char* src =
    "interface I\n"
    "  fun f[A: String val](a: A): None\n"
    "class C[B: String #read]\n"
    "  fun f[A: B](a: A): None => None\n"
    "primitive Mk[L: Con #read]\n"
    "  fun g(c: C[L->String ref]): I => c";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(SubTypeTest, NestedArrowConstraintMetBySameNestedArrow)
{
  // Both sides split L and then M the same way.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read, M: Con #read]\n"
    "  fun take(h: Holder2[L->M->String ref, L->M->String ref]) => None";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TypeArgMustMeetNestedArrowConstraintForEveryLeftCap)
{
  // M->String ref ignores L, so with M = ref it is String ref, while
  // L->M->String ref can be String val.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read, M: Con #read]\n"
    "  fun take(h: Holder2[L->M->String ref, M->String ref]) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(SubTypeTest, ThisArrowConstraintMetBySameViewpointInTuple)
{
  // Both sides use this, so for each receiver capability the tuple meets
  // the constraint.
  const char* src =
    "class Holder[B: Any #read, A: B]\n"
    "class D\n"
    "  fun take(h: Holder[this->Any ref, (this->String ref, this->String ref)])\n"
    "    => None";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, ArrowConstraintMetByArrowTypeArgWithNothingToSplit)
{
  // val->N is String val, which L->String val always is.
  const char* src =
    "class Holder2[B: String #read, A: B]\n"
    "  var _b: (B | None) = None\n"
    "  fun ref put(a: A) => _b = a\n"
    "primitive Mk[L: Con #read, N: String val]\n"
    "  fun take(h: Holder2[L->String val, val->N]) => None";

  TEST_COMPILE(src);
}

// K is an I only if T is an E, and that is only so if K isn't an I. So there is
// no answer.
TEST_F(SubTypeTest, NotingGuardReportsStopInAnImpossibleMember)
{
#define SAME "[T: ((K | E) & I)]"
  const char* src =
    "interface val I\n"
    "  fun f" SAME "(x: T)\n"
    "class val K\n"
    "  fun f" SAME "(x: E) => None\n"
    "class val E\n"
    "  fun f" SAME "(x: T) => None\n"
    "interface Test\n"
    "  fun z(k: K, i: I)";
#undef SAME

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("k"), type_of("i"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  pass_opt_done(&opt);
}


// Some members of the union in each constraint are types that ponyc can't tell
// whether they are an I. The answer is unknown only if no other member shows
// that it's no, in every order.
TEST_F(SubTypeTest, NotingGuardReportsStopInAChoice)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"

    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"

    "class Q[X]\n"
    "  let _n: U32 = 0\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => _n\n"

    "class K\n"
    "  fun o(): U32 => 0\n"

    "class E\n"
    "  fun f(): I => E\n"
    "  fun o(): U32 => 0\n"

    "class E2\n"
    "  fun f(): I => E2\n"
    "  fun o(): U32 => 0\n"

    "interface Test\n"
    "  fun z[A: ((Q[P1] | K) & I), B: ((Q[P1] | E) & I),\n"
    "    C: ((E | Q[P1]) & I), D: ((Q[P1] | E | E2) & I)]\n"
    "    (a: A, b: B, c: C, d: D, p: P1, u: (P1 | W[U8]), e: (E | E2))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  for(const char* super : {"p", "u"})
  {
    SCOPED_TRACE(super);
    ast_t* type = type_of(super);
    bool stopped = false;

    // K isn't an I, and Q might not be one.
    ASSERT_FALSE(is_subtype_noting_guard(constraint_of("a"), type, &stopped,
      &opt));
    ASSERT_TRUE(stopped);

    for(const char* e : {"b", "c"})
    {
      SCOPED_TRACE(e);
      ASSERT_FALSE(is_subtype_noting_guard(constraint_of(e), type, &stopped,
        &opt));
      ASSERT_FALSE(stopped);
    }
  }

  // E and E2 fit, so it depends on Q. For E alone, and for E2 alone, the answer
  // is no.
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(constraint_of("d"), type_of("e"),
    &stopped, &opt));
  ASSERT_TRUE(stopped);

  pass_opt_done(&opt);
}


// Ten unions of two types in one intersection are 1024 choices, which is the
// limit. The check has no answer above it.
TEST_F(SubTypeTest, NotingGuardReportsTooManyChoicesInAnIntersection)
{
  std::string src;
  std::string ten;

  for(int i = 0; i < 11; i++)
  {
    std::string n = std::to_string(i);
    src += "trait val L" + n + "\ntrait val R" + n + "\n";

    if(i < 10)
      ten += ((i > 0) ? " & (L" : "(L") + n + " | R" + n + ")";
  }

  src += "class val N\n"
    "interface Test\n"
    "  fun z[A: (" + ten + "), B: (" + ten + " & (L10 | R10))](a: A, b: B,\n"
    "    n: N)";
  TEST_COMPILE(src.c_str());

  pass_opt_t opt;
  pass_opt_init(&opt);

  bool stopped = true;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("n"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
  ASSERT_FALSE(is_subtype_noting_guard(type_of("b"), type_of("n"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);

  pass_opt_done(&opt);
}


TEST_F(SubTypeTest, NotingGuardReportsStopInUnionMember)
{
  // The recursion-divergence guard stops Q[P1] <: I, because Q.f's result
  // wraps its type argument in another W at each level. Q[P1] <: J fails for
  // certain, because Q has no z. K <: I fails for certain, because K has no f.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"

    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"

    "interface J\n"
    "  fun z(): None\n"
    "  fun o(): U32\n"

    "class Q[X]\n"
    "  let _n: U32 = 0\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => _n\n"

    "class K\n"
    "  fun o(): U32 => 0\n"

    "interface Test\n"
    "  fun z(q: Q[P1], u: (I | J), k: K, i: I)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("q"), type_of("i"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);

  stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("q"), type_of("u"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);

  stopped = true;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("k"), type_of("i"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);

  stopped = false;
  ASSERT_FALSE(is_subtype_ignore_cap_noting_guard(type_of("q"),
    type_of("u"), &stopped, &opt));
  ASSERT_TRUE(stopped);

  stopped = true;
  ASSERT_FALSE(is_subtype_ignore_cap_noting_guard(type_of("k"),
    type_of("i"), &stopped, &opt));
  ASSERT_FALSE(stopped);

  pass_opt_init(&opt);
}

TEST_F(SubTypeTest, GuardStoppedSubtypeProvedThroughProvides)
{
  // Q.f's result wraps Q's type argument in another W at each level, so the
  // direct check of Q[P1] <: I never repeats a query. Q lists A after `is`,
  // and A <: I, so Q[P1] <: I. J lists the interface AI, so J[P1] <: I too.
  // N has the same shape and lists nothing, so the check stays false.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"
    "class Q[X] is A\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "class N[X]\n"
    "  fun f(): N[W[X]] => N[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "interface AI\n"
    "  fun f(): AI\n"
    "  fun o(): U32\n"
    "interface J[X] is AI\n"
    "  fun f(): J[W[X]]\n"
    "  fun o(): U32\n"
    "interface Test\n"
    "  fun z(q: Q[P1], qv: Q[P1] val, qb: Q[P1] box, n: N[P1],\n"
    "    j: J[P1], i: I, iv: I val, ir: I ref)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("q"), type_of("i"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("qv"), type_of("iv"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("qb"), type_of("ir"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("q"), type_of("i"), NULL, &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(type_of("qb"), type_of("ir"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype(type_of("j"), type_of("i"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("n"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}

TEST_F(SubTypeTest, GuardStoppedSubtypeProvedThroughProvidesTogether)
{
  // Neither A nor B is a subtype of I on its own; (A & B) is.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): (A & B)\n"
    "trait B\n"
    "  fun o(): U32\n"
    "class Q[X] is (A & B)\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "primitive Use\n"
    "  fun apply(q: Q[P1]): I => q";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, GuardStoppedSubtypeProvedThroughProvidesOfAnotherType)
{
  // Q lists nothing. The check reaches R[W[P1]] <: I, which grows the same
  // way, and R lists A.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"
    "class R[X] is A\n"
    "  fun f(): R[W[X]] => R[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "class Q[X]\n"
    "  fun f(): R[W[X]] => R[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "primitive Use\n"
    "  fun apply(q: Q[P1]): I => q";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, ProvidesCheckedPastDivergenceGuard)
{
  // Checking that Q2 provides A2 goes through Q2[W[X]], Q2[W[W[X]]] and so
  // on. It succeeds through Q2's own `is` list, as a recursive interface's
  // check succeeds through the assumption being checked.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface A2\n"
    "  fun f(): A2\n"
    "class Q2[X] is A2\n"
    "  fun f(): Q2[W[X]] => Q2[W[X]]\n"
    "primitive Use\n"
    "  fun apply(q: Q2[P1]): A2 => q";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, MatchOnGuardStoppedSubtypeIsExhaustive)
{
  // Q[P1] <: I, so a capture of I covers Q[P1], and the else clause can't
  // run.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"
    "class Q[X] is A\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "primitive Use\n"
    "  fun apply(q: Q[P1]) =>\n"
    "    match q\n"
    "    | let i: I => None\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}

TEST_F(SubTypeTest, GuardStoppedSubtypeThroughProvidesKeepsCapability)
{
  // The growing results are val, so the listed type has to be tried as val
  // too.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I val\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A val\n"
    "  fun o(): U32\n"
    "class Q[X] is A\n"
    "  fun f(): Q[W[X]] val => recover Q[W[X]] end\n"
    "  fun o(): U32 => 0\n"
    "interface Test\n"
    "  fun z(q: Q[P1], i: I)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("q"), type_of("i"), NULL, &opt));

  pass_opt_init(&opt);
}

TEST_F(SubTypeTest, GuardStoppedSubtypeThroughUnrelatedProvides)
{
  // Q lists B, which isn't a subtype of I, so the check stays false and still
  // reports that the recursion-divergence guard stopped part of it.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait B\n"
    "  fun o(): U32\n"
    "class Q[X] is B\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "interface Test\n"
    "  fun z(q: Q[P1], i: I)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("q"), type_of("i"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);

  pass_opt_init(&opt);
}

TEST_F(SubTypeTest, GuardStoppedSubtypeThroughManyProvidesEnds)
{
  // Q lists five interfaces whose f returns Q again, and none of them has g,
  // so every route fails.
  // If each check through a provides list could start another, the work
  // would multiply with each listed interface, and this check would not
  // finish.
  const char* src =
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun g(): U32\n"
    "interface A1[X]\n"
    "  fun f(): Q[W[X]]\n"
    "interface A2[X]\n"
    "  fun f(): Q[W[X]]\n"
    "interface A3[X]\n"
    "  fun f(): Q[W[X]]\n"
    "interface A4[X]\n"
    "  fun f(): Q[W[X]]\n"
    "interface A5[X]\n"
    "  fun f(): Q[W[X]]\n"
    "class Q[X] is (A1[X] & A2[X] & A3[X] & A4[X] & A5[X])\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun g(): U32 => 0\n"
    "interface Test\n"
    "  fun z(q: Q[None], i: I)";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_LEAVES_NO_ASSUMPTIONS(
    ASSERT_FALSE(is_subtype(type_of("q"), type_of("i"), NULL, &opt)));

  pass_opt_init(&opt);
}

TEST_F(SubTypeTest, MatchOnUnionWithGuardStoppedSubtypeIsExhaustive)
{
  // Q[P1] <: I and R <: I, so a capture of I covers the union, and the else
  // clause can't run.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"
    "class Q[X] is A\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "class R is I\n"
    "  fun f(): I => R\n"
    "  fun o(): U32 => 1\n"
    "primitive Use\n"
    "  fun apply(x: (Q[P1] | R)) =>\n"
    "    match x\n"
    "    | let i: I => None\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "match is exhaustive, the else clause is unreachable");
}

TEST_F(SubTypeTest, AsOnUnionWithGuardStoppedSubtypeIsNotNeeded)
{
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"
    "class Q[X] is A\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "class R is I\n"
    "  fun f(): I => R\n"
    "  fun o(): U32 => 1\n"
    "primitive Use\n"
    "  fun apply(x: (Q[P1] | R)): I ? =>\n"
    "    x as I";

  TEST_ERRORS_1(src, "Cannot cast to subtype");
}

TEST_F(SubTypeTest, MatchOnUnionWithGuardStoppedSubtypeHasUnreachableCase)
{
  // A capture of I covers the union, so a later case can't run.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"
    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"
    "class Q[X] is A\n"
    "  fun f(): Q[W[X]] => Q[W[X]]\n"
    "  fun o(): U32 => 0\n"
    "class R is I\n"
    "  fun f(): I => R\n"
    "  fun o(): U32 => 1\n"
    "primitive Use\n"
    "  fun apply(x: (Q[P1] | R)) =>\n"
    "    match x\n"
    "    | let i: I => None\n"
    "    | let r: R => None\n"
    "    end";

  TEST_ERRORS_1(src, "match contains unreachable cases");
}

// A method with a different number of parameters fails on the parameter
// count, which is checked before bareness.
TEST_F(SubTypeTest, MethodShapeParameterCountFrames)
{
  const char* src =
    "primitive P\n"
    "  fun @f(x: U32) => None\n"

    "interface val I\n"
    "  fun f()\n"

    "primitive Q\n"
    "  fun apply() =>\n"
    "    let i: I = P";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame[] = {
    "methods have a different number of parameters",
    "P val^ is not a subtype of I val^: method 'f' has an incompatible "
      "signature",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// A constructor never satisfies a method that isn't a constructor.
TEST_F(SubTypeTest, MethodShapeConstructorFrames)
{
  const char* src =
    "class C\n"
    "  new create(x: U8) => None\n"

    "interface I\n"
    "  fun create()\n"

    "primitive Q\n"
    "  fun apply() =>\n"
    "    let i: I = C(1)";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame[] = {
    "only a constructor can be a subtype of a constructor",
    "C ref^ is not a subtype of I ref^: method 'create' has an incompatible "
      "signature",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

// A method that isn't a constructor never satisfies a constructor.
TEST_F(SubTypeTest, MethodShapeFunAgainstConstructorFrames)
{
  const char* src =
    "class C\n"
    "  new make() => None\n"
    "  fun create() => None\n"

    "interface I\n"
    "  new create()\n"

    "primitive Q\n"
    "  fun apply() =>\n"
    "    let i: I = C.make()";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  const char* frame[] = {
    "only a constructor can be a subtype of a constructor",
    "C ref^ is not a subtype of I ref^: method 'create' has an incompatible "
      "signature",
    NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

static std::string converts_interface(const char* typeparams, const char* from,
  const char* to)
{
  return std::string(
    "class C\n"
    "interface Put[X: Any #any]\n"
    "  fun box put(x: X)\n"
    "interface Get[X: Any #any]\n"
    "  fun box get(): X\n"
    "primitive P\n"
    "  fun up[") + typeparams + "](a: " + from + " box): " + to + " box => a\n";
}

// Z1's type argument can have one capability of the set and Z2's another.
TEST_F(SubTypeTest, InterfaceOverTwoTypeParamsWithOneCapabilitySet)
{
  const char* sets[] = {"#read", "#send", "#share", "#alias", "#any", NULL};
  const char* pairs[][2] = {
    {"Put[Z1]", "Put[Z2]"},
    {"Get[Z1]", "Get[Z2]"},
    {"Put[(Z1 | None)]", "Put[(Z2 | None)]"},
    {"Get[(Z1 | None)]", "Get[(Z2 | None)]"},
    {"Put[Get[Z1] val]", "Put[Get[Z2] val]"},
    {"Put[(Z1, U8)]", "Put[(Z2, U8)]"},
    {"Get[box->Z1]", "Get[box->Z2]"},
    {NULL, NULL}};

  for(size_t i = 0; sets[i] != NULL; i++)
  {
    std::string params = std::string("Z1: C ") + sets[i] + ", Z2: C " + sets[i];

    for(size_t j = 0; pairs[j][0] != NULL; j++)
    {
      std::string src =
        converts_interface(params.c_str(), pairs[j][0], pairs[j][1]);
      SCOPED_TRACE(src);
      // Each program starts with no errors from the one before it.
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

// Z's type argument can be iso, and Z! is then tag.
TEST_F(SubTypeTest, InterfaceOverTypeParamAndItsAlias)
{
  const char* cases[][3] = {
    {"Z: C #send", "Put[Z]", "Put[Z!]"},
    {"Z: C #send", "Get[Z!]", "Get[Z]"},
    {"Z: C #any", "Put[Z]", "Put[Z!]"},
    {"Z: C #any", "Get[Z!]", "Get[Z]"},
    {NULL, NULL, NULL}};

  for(size_t i = 0; cases[i][0] != NULL; i++)
  {
    std::string src =
      converts_interface(cases[i][0], cases[i][1], cases[i][2]);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(SubTypeTest, InterfaceOverEquivalentTypeArguments)
{
  const char* cases[][3] = {
    {"Z: C #read", "Put[Z]", "Put[Z]"},
    {"Z: C #any", "Get[Z]", "Get[Z]"},
    {"Z: C #any", "Put[(Z | None)]", "Put[(None | Z)]"},
    {"Z: C #read", "Put[box->Z]", "Put[box->Z]"},
    {"Z: C #any", "Get[Put[Z] val]", "Get[Put[Z] val]"},
    // A single capability gives both type parameters the same type argument.
    {"Z1: C val, Z2: C val", "Put[Z1]", "Put[Z2]"},
    {"Z1: C val, Z2: C val", "Get[Z1]", "Get[Z2]"},
    {"Z1: C box, Z2: Z1", "Put[Z2]", "Put[Z1]"},
    {"Z1: C box, Z2: Z1", "Get[Z1]", "Get[Z2]"},
    {NULL, NULL, NULL}};

  for(size_t i = 0; cases[i][0] != NULL; i++)
  {
    std::string src =
      converts_interface(cases[i][0], cases[i][1], cases[i][2]);
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

// A method whose parameters a and b have the two types.
static std::string method_with_types(const char* typeparams,
  const char* a, const char* b)
{
  return std::string(
    "class C\nprimitive P\n  fun m[") +
    typeparams + "](a: " + a + ", b: " + b + ") => None\n";
}

// The subtype check doesn't use the fact that Y's type argument has to be Z's.
TEST_F(SubTypeTest, ExactConstraintBetweenTypeParamsWithCapabilitySets)
{
  struct
  {
    const char* typeparams;
    const char* a;
    const char* b;
    bool a_in_b;
    bool b_in_a;
  } cases[] = {
    {"Z: C #any", "Z", "Z", true, true},
    // Only iso and trn differ with ! or ^.
    {"Z: C #read", "Z", "Z^", true, true},
    {"Z: C #read", "Z", "Z!", true, true},
    {"Z: C #share", "Z", "Z!", true, true},
    {"Z: C #alias", "Z", "Z!", true, true},
    {"Z: C #send", "Z", "Z!", false, false},
    {"Z: C #any", "Z", "Z!", false, false},
    {"Z: C #send", "Z", "Z^", false, false},
    {"Z: C #any", "Z", "Z^", false, false},
    {"Z1: C val, Z2: C val", "Z1", "Z2", true, true},
    {"Z: C #read, Y: Z", "Y", "Z", true, false},
    {"Z: C #any, Y: Z, X: Z", "X", "Y", false, false},
    {"Z: C #read, W: C #read, X: (Z & W)", "Z", "W", false, false}};

  for(auto& c : cases)
  {
    std::string src = method_with_types(c.typeparams, c.a, c.b);
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
    bool exp = false;
    bool nm = false;
    EXPECT_EQ(c.a_in_b, is_subtype_constraint_noting_stops(
      type_of("a"), type_of("b"), &exp, &nm, &opt));
    ASSERT_FALSE(exp || nm);
    EXPECT_EQ(c.b_in_a, is_subtype_constraint_noting_stops(
      type_of("b"), type_of("a"), &exp, &nm, &opt));
    ASSERT_FALSE(exp || nm);
  }
}

// The type parameters must have the same type argument.
TEST_F(SubTypeTest, InterfaceOverTypeParamsWithOneTypeArgument)
{
  const char* cases[][3] = {
    {"Z: C #read, Y: Z", "Put[Y]", "Put[Z]"},
    {"Z: C #read, Y: Z", "Get[Z]", "Get[Y]"},
    {"Z: C #any, Y: Z, X: Z", "Put[X]", "Put[Y]"},
    {"Z: C #any, Y: Z, X: Z", "Get[X]", "Get[Y]"},
    {"Z: C #read, W: C #read, X: (Z & W)", "Get[Z]", "Get[W]"},
    {NULL, NULL, NULL}};

  for(size_t i = 0; cases[i][0] != NULL; i++)
  {
    std::string src =
      converts_interface(cases[i][0], cases[i][1], cases[i][2]);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// S[R, Q].m is m[Z: R](): Get[Z], and G[R, Q].m returns Get[Q]. S declares m
// with Z: Q, which must not make Z and Q the same type here.
TEST_F(SubTypeTest, InterfaceMethodTypeParamWithSwappedTypeArguments)
{
  const char* src =
    "class C\n"
    "interface Get[X: C #read]\n"
    "  fun box get(): X\n"
    "class G[A: C #read, B: C #read]\n"
    "  let g: Get[B] box\n"
    "  new create(g': Get[B] box) => g = g'\n"
    "  fun box m[Z: A](): Get[B] box => g\n"
    "  fun box up(g': G[B, A] box): S[B, A] box => up(g')\n"
    "interface S[Q: C #read, R: C #read]\n"
    "  fun box m[Z: Q](): Get[Z] box\n"
    "  fun box up(g: G[R, Q] box): S[R, Q] box => g\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// In G[R, Q, T], Z's type argument is R's and B is Q, so T <: Z and T <: B
// don't match the same types. If they did, G's m that returns C ref would be
// left out of the comparison with S's m that returns C val.
TEST_F(SubTypeTest, InterfaceMethodGuardsWithSwappedTypeArguments)
{
  const char* src =
    "class C\n"
    "interface S[Q: C #read, R: C #read, T: C #read]\n"
    "  fun box m[Z: Q](): C box => C\n"
    "  fun box m[Z: Q](): C val iftype T <: R => recover val C end\n"
    "  fun box up(g: G[R, Q, T] box): S[R, Q, T] box => g\n"
    "class G[A: C #read, B: C #read, T: C #read]\n"
    "  fun box m[Z: A](): C box => C\n"
    "  fun box m[Z: A](): C val iftype T <: Z => recover val C end\n"
    "  fun box m[Z: A](): C ref iftype T <: B => C\n"
    "  fun box up(g: G[B, A, T] box): S[B, A, T] box => up(g)\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// K's method for A <: Y fits I's method for A <: Z, because Y's type argument
// has to be Z's.
TEST_F(SubTypeTest, InterfaceMethodGuardOnTypeParamAndItsBound)
{
  const char* src =
    "class C\n"
    "interface I[Z: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Z => C\n"
    "class K[Y: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Y => C\n"
    "primitive P\n"
    "  fun up[Z: C #read, Y: Z, A: C #read](k: K[Y, A] box): I[Z, A] box =>\n"
    "    k\n";

  TEST_COMPILE(src);
}

// A <: Y and A <: Z match the same types when Y: Z and Z: C #read, so within-
// type shadowing drops I's unreachable specialization for A <: Z.
TEST_F(SubTypeTest, InterfaceMethodGuardThatCannotRunIsDropped)
{
  const char* src =
    "class C\n"
    "interface I[Y: C #read, Z: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Y => C\n"
    "  fun f(): C val iftype A <: Z => recover val C end\n"
    "class K[Y: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Y => C\n"
    "primitive P\n"
    "  fun up[Z: C #read, Y: Z, A: C #read](k: K[Y, A] box)\n"
    "    : I[Y, Z, A] box\n"
    "  =>\n"
    "    k\n";

  TEST_COMPILE(src);
}

// Inside a recursive subtype check, guard shadowing must not use sibling
// constraints on out-of-scope method type parameters to drop a specialization,
// because is_assumption_instance can alpha-rename those parameters to
// unrelated ones without the sibling.
TEST_F(SubTypeTest, RecursiveSharedTypeargSiblingNotUsedAcrossRenaming)
{
  const char* recursive_bad =
    "class C\n"
    "interface val T[P: C #read, Q: C #read, A: C #read]\n"
    "  fun f[M: C #read, N: C #read, Z: (M & N),\n"
    "    K: C #read, L: C #read, B: C #read](): (T[M, N, B], T[K, L, B])\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "interface val S[P: C #read, Q: C #read, A: C #read]\n"
    "  fun f[M: C #read, N: C #read, Z: (M & N),\n"
    "    K: C #read, L: C #read, B: C #read](): (S[M, N, B], S[K, L, B])\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "primitive Use\n"
    "  fun up(s: S[C val, C val, C val]): T[C val, C val, C val] => s\n";
  TEST_ERRORS_1(recursive_bad, "function body isn't the result type");

  // Reified sibling Z: (M & K) (from Z: (P & K)) mixes an in-scope M with an
  // out-of-scope K; K can be renamed to L, so guard shadowing must not join M
  // and K through Z.
  TearDown();
  SetUp();
  const char* mixed_sibling_bad =
    "class C\n"
    "interface val T[P: C #read, Q: C #read, A: C #read]\n"
    "  fun f[K: C #read, L: C #read, Z: (P & K), B: C #read]():\n"
    "    (T[P, K, B], T[P, L, B])\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "interface val S[P: C #read, Q: C #read, A: C #read]\n"
    "  fun f[K: C #read, L: C #read, Z: (P & K), B: C #read]():\n"
    "    (S[P, K, B], S[P, L, B])\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "primitive Use\n"
    "  fun up[M: C #read](s: S[M, M, M]): T[M, M, M] => s\n";
  TEST_ERRORS_1(mixed_sibling_bad, "function body isn't the result type");

  // Siblings Z1: (M & N) and Z2: (N & Q2) are directly named in the top
  // assumption pair, while N in their constraints is not; guard shadowing
  // skips Z1 and Z2 rather than joining M and Q2 through an unnamed parameter.
  TearDown();
  SetUp();
  const char* top_constraint_outside_bad =
    "class C\n"
    "interface val T[P: C #read, Q: C #read, U: C #read, V: C #read,\n"
    "  A: C #read]\n"
    "  fun f[M: C #read, N: C #read, Q2: C #read, Z1: (M & N), Z2: (N & Q2),\n"
    "    B: C #read](): T[M, Q2, Z1, Z2, B]\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "interface val S[P: C #read, Q: C #read, U: C #read, V: C #read,\n"
    "  A: C #read]\n"
    "  fun f[M: C #read, N: C #read, Q2: C #read, Z1: (M & N), Z2: (N & Q2),\n"
    "    B: C #read](): S[M, Q2, Z1, Z2, B]\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "primitive Use\n"
    "  fun up(s: S[C val, C val, C val, C val, C val])\n"
    "    : T[C val, C val, C val, C val, C val]\n"
    "  =>\n"
    "    s\n";
  TEST_ERRORS_1(top_constraint_outside_bad,
    "function body isn't the result type");

  // Out-of-scope parameters M and Q2 share an unnamed plain-bound ancestor N
  // (excluded by subtype_find_named / expanded by add_goals in
  // is_assumption_instance); guard shadowing must not join M and Q2 through N.
  TearDown();
  SetUp();
  const char* plain_bound_ancestor_bad =
    "class C\n"
    "interface val T[P: C #read, Q: C #read, A: C #read]\n"
    "  fun next[K: C #read, L: C #read](): WSuper[K, L]\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "interface val S[P: C #read, Q: C #read, A: C #read]\n"
    "  fun next[K: C #read, L: C #read](): WSub[K, L]\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "interface val WSuper[P: C #read, Q: C #read]\n"
    "  fun f[M: P, Q2: Q, B: C #read](): T[M, Q2, B]\n"
    "interface val WSub[P: C #read, Q: C #read]\n"
    "  fun f[M: P, Q2: Q, B: C #read](): S[M, Q2, B]\n"
    "interface val StartSuper\n"
    "  fun go[N: C #read](): WSuper[N, N]\n"
    "interface val StartSub\n"
    "  fun go[N: C #read](): WSub[N, N]\n"
    "primitive Use\n"
    "  fun up(x: StartSub): StartSuper => x\n";
  TEST_ERRORS_1(plain_bound_ancestor_bad,
    "function body isn't the result type");

  // Same soundness boundary when the unnamed plain-bound ancestors N and W are
  // in type_assume_in_scope with an in-scope sibling X: (N & W).
  TearDown();
  SetUp();
  const char* in_scope_plain_bound_ancestor_bad =
    "class C\n"
    "interface val T[P: C #read, Q: C #read, A: C #read]\n"
    "  fun next[K: C #read, L: C #read](): WSuper[K, L]\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "interface val S[P: C #read, Q: C #read, A: C #read]\n"
    "  fun next[K: C #read, L: C #read](): WSub[K, L]\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "interface val WSuper[P: C #read, Q: C #read]\n"
    "  fun f[M: P, Q2: Q, B: C #read](): T[M, Q2, B]\n"
    "interface val WSub[P: C #read, Q: C #read]\n"
    "  fun f[M: P, Q2: Q, B: C #read](): S[M, Q2, B]\n"
    "interface val StartSuper[N: C #read, W: C #read, X: (N & W)]\n"
    "  fun go(): WSuper[N, W]\n"
    "interface val StartSub[N: C #read, W: C #read, X: (N & W)]\n"
    "  fun go(): WSub[N, W]\n"
    "primitive Use\n"
    "  fun up[N: C #read, W: C #read, X: (N & W)](x: StartSub[N, W, X])\n"
    "    : StartSuper[N, W, X]\n"
    "  =>\n"
    "    x\n";
  TEST_ERRORS_1(in_scope_plain_bound_ancestor_bad,
    "function body isn't the result type");

  // Same soundness boundary when the unnamed plain-bound ancestor is a member
  // of an intersection constraint (C #read & R).
  TearDown();
  SetUp();
  const char* isect_plain_bound_ancestor_bad =
    "class C\n"
    "interface val T[P: C #read, Q: C #read, R: Any #any, A: C #read]\n"
    "  fun f[X: C #read, M: (C #read & R), N: (C #read & R), B: C #read]():\n"
    "    (T[C val, C val, X, C val], T[M, N, Any box, B])\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "class val K[P: C #read, Q: C #read, R: Any #any, A: C #read]\n"
    "  fun f[X: C #read, M: (C #read & R), N: (C #read & R), B: C #read]():\n"
    "    (K[C val, C val, X, C val], K[M, N, Any box, B])\n"
    "  =>\n"
    "    (K[C val, C val, X, C val], K[M, N, Any box, B])\n"
    "  fun g(): (U64 | String) => U64(42)\n"
    "  fun g(): U64 iftype A <: P => U64(1)\n"
    "primitive Use\n"
    "  fun up(k: K[C val, C val, C val, C val])\n"
    "    : T[C val, C val, C val, C val]\n"
    "  =>\n"
    "    k\n";
  TEST_ERRORS_1(isect_plain_bound_ancestor_bad,
    "function body isn't the result type");

  // An enclosing active frame excludes plain-bound N while a deeper
  // intersection-against-interface frame re-exposes N; guard shadowing must
  // check all active frames so M and Q2 are not joined through N.
  TearDown();
  SetUp();
  const char* nested_frame_cycle_bad =
    "class C\n"
    "  fun box g[A: C #read](): U64 => U64(42)\n"
    "interface val SubG[X: C #read]\n"
    "  fun box g[A: C #read](): (U64 | String)\n"
    "  fun box g[A: C #read](): U64 iftype A <: X\n"
    "interface val I[X: C #read, Y: C #read]\n"
    "  fun box g[A: C #read](): (U64 | String)\n"
    "  fun box g[A: C #read](): U64 iftype A <: X\n"
    "  fun box g[A: C #read](): String iftype A <: Y\n"
    "interface val T[P: (C #read & SubG[P]), Q: C #read]\n"
    "  fun next[K: C #read, L: C #read](): WSuper[K, L]\n"
    "  fun get(): I[P, Q] box\n"
    "interface val S[P: (C #read & SubG[P]), Q: C #read]\n"
    "  fun next[K: C #read, L: C #read](): WSub[K, L]\n"
    "  fun get(): P box\n"
    "interface val WSuper[P: C #read, Q: C #read]\n"
    "  fun f[M: (P & SubG[M]), Q2: Q](): T[M, Q2]\n"
    "interface val WSub[P: C #read, Q: C #read]\n"
    "  fun f[M: (P & SubG[M]), Q2: Q](): S[M, Q2]\n"
    "interface val StartSuper\n"
    "  fun go[N: C #read](): WSuper[N, N]\n"
    "interface val StartSub\n"
    "  fun go[N: C #read](): WSub[N, N]\n"
    "primitive Use\n"
    "  fun up(x: StartSub): StartSuper => x\n";
  TEST_ERRORS_1(nested_frame_cycle_bad,
    "function body isn't the result type");

  // Same nested-frame soundness boundary when a non-recursive second method
  // reuses the proven enclosing frame via proven_stacks.
  TearDown();
  SetUp();
  const char* nested_frame_proven_bad =
    "class C\n"
    "  fun box g[A: C #read](): U64 => U64(42)\n"
    "interface val SubG[X: C #read]\n"
    "  fun box g[A: C #read](): (U64 | String)\n"
    "  fun box g[A: C #read](): U64 iftype A <: X\n"
    "interface val I[X: C #read, Y: C #read]\n"
    "  fun box g[A: C #read](): (U64 | String)\n"
    "  fun box g[A: C #read](): U64 iftype A <: X\n"
    "  fun box g[A: C #read](): String iftype A <: Y\n"
    "interface val T[P: (C #read & SubG[P]), Q: C #read]\n"
    "  fun get(): I[P, Q] box\n"
    "interface val S[P: (C #read & SubG[P]), Q: C #read]\n"
    "  fun get(): P box\n"
    "interface val StartSuper\n"
    "  fun first[N: C #read, M: (N & SubG[M]), Q2: N](): T[M, Q2]\n"
    "  fun second[K: C #read, L: C #read, M: (K & SubG[M]), Q2: L]():\n"
    "    T[M, Q2]\n"
    "interface val StartSub\n"
    "  fun first[N: C #read, M: (N & SubG[M]), Q2: N](): S[M, Q2]\n"
    "  fun second[K: C #read, L: C #read, M: (K & SubG[M]), Q2: L]():\n"
    "    S[M, Q2]\n"
    "primitive Use\n"
    "  fun up(x: StartSub): StartSuper => x\n";
  TEST_ERRORS_1(nested_frame_proven_bad,
    "function body isn't the result type");

  // Same nested-frame soundness boundary via sibling X: (M & Q2) re-exposed in
  // a deeper intersection frame while absent from the enclosing frame.
  TearDown();
  SetUp();
  const char* nested_frame_sibling_bad =
    "class C\n"
    "  fun box g[A: C #read](): U64 => U64(42)\n"
    "interface val SubG[X: C #read]\n"
    "  fun box g[A: C #read](): (U64 | String)\n"
    "  fun box g[A: C #read](): U64 iftype A <: X\n"
    "interface val I[X: C #read, Y: C #read]\n"
    "  fun box g[A: C #read](): (U64 | String)\n"
    "  fun box g[A: C #read](): U64 iftype A <: X\n"
    "  fun box g[A: C #read](): String iftype A <: Y\n"
    "interface val T[P: (C #read & SubG[P]), Q: C #read]\n"
    "  fun get(): I[P, Q] box\n"
    "interface val S[P: (C #read & SubG[P]), Q: C #read]\n"
    "  fun get(): P box\n"
    "interface val StartSuper\n"
    "  fun first[M: (C #read & SubG[M]), Q2: C #read, X: (M & Q2),\n"
    "    U: (X & SubG[U])](): T[U, Q2]\n"
    "  fun second[K: (C #read & SubG[K]), L: C #read, U: (K & SubG[U])]():\n"
    "    T[U, L]\n"
    "interface val StartSub\n"
    "  fun first[M: (C #read & SubG[M]), Q2: C #read, X: (M & Q2),\n"
    "    U: (X & SubG[U])](): S[U, Q2]\n"
    "  fun second[K: (C #read & SubG[K]), L: C #read, U: (K & SubG[U])]():\n"
    "    S[U, L]\n"
    "primitive Use\n"
    "  fun up(x: StartSub): StartSuper => x\n";
  TEST_ERRORS_1(nested_frame_sibling_bad,
    "function body isn't the result type");

  // Same soundness boundary when an unnamed plain-bound ancestor enters
  // alongside an intersection from a type alias in the constraint, and the type
  // parameter is a type argument of that alias, as in `M: RecBoth[M]`.
  TearDown();
  SetUp();
  const char* alias_isect_plain_bound_bad =
    "interface val RecIf[E: Any #any]\n"
    "  fun box rec(): (RecIf[E] val | None)\n"
    "interface val Empty1\n"
    "type RecBoth[E: Any #any] is\n"
    "  (RecIf[(E | None)] val & Empty1 val)\n"
    "interface val Base\n"
    "  new val create()\n"
    "  fun box rec(): None\n"
    "class val C1 is Base\n"
    "  new val create() => None\n"
    "  fun box rec(): None => None\n"
    "interface val T[P: Base, Q: Base, R: Any #any, A: Base]\n"
    "  fun f[X: Base, M: (Base & RecBoth[M] & R), N: (Base & RecBoth[N] & R),\n"
    "    B: Base](): (T[C1, C1, X, C1], T[M, N, Any val, B])\n"
    "  fun g(): (U64 | String)\n"
    "  fun g(): U64 iftype A <: P\n"
    "  fun g(): String iftype A <: Q\n"
    "class val K[P: Base, Q: Base, R: Any #any, A: Base]\n"
    "  fun f[X: Base, M: (Base & RecBoth[M] & R), N: (Base & RecBoth[N] & R),\n"
    "    B: Base](): (K[C1, C1, X, C1], K[M, N, Any val, B])\n"
    "  =>\n"
    "    (K[C1, C1, X, C1], K[M, N, Any val, B])\n"
    "  fun g(): (U64 | String) => U64(42)\n"
    "  fun g(): U64 iftype A <: P => U64(1)\n"
    "primitive Use\n"
    "  fun up(k: K[C1, C1, C1, C1]): T[C1, C1, C1, C1] => k\n";
  TEST_ERRORS_1(alias_isect_plain_bound_bad,
    "function body isn't the result type");

  // Nested structural subtyping where the sibling X: (Z & W) is directly named
  // in the top assumption pair (in subtype or supertype) compiles, including
  // multi-hop chains (X: Z, Y: (X & W)), in-scope multi-hop siblings, and
  // siblings on the compared generic method itself.
  TearDown();
  SetUp();
  const char* nested_ok =
    "class C\n"
    "trait L[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String) => 0\n"
    "  fun f(): U8 iftype A <: P => 1\n"
    "  fun f(): String iftype A <: Q => \"\"\n"
    "interface I[P: C #read, Q: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): String iftype A <: Q\n"
    "interface IWithX[P: C #read, Q: C #read, X: (P & Q), A: Any #any]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): String iftype A <: Q\n"
    "interface IGenericMethod[B1: Any #any, B2: Any #any]\n"
    "  fun ref self(): IGenericMethod[B1, B2]\n"
    "  fun f[Z: B1, W: B2, X: (Z & W), A: Any #any](): (U8 | String)\n"
    "  fun f[Z: B1, W: B2, X: (Z & W), A: Any #any](): U8 iftype A <: Z\n"
    "  fun f[Z: B1, W: B2, X: (Z & W), A: Any #any](): String iftype A <: W\n"
    "class KGenericMethod[B1: Any #any, B2: Any #any]\n"
    "  fun ref self(): KGenericMethod[B1, B2] => this\n"
    "  fun f[Z: B1, W: B2, X: (Z & W), A: Any #any](): (U8 | String) => 0\n"
    "  fun f[Z: B1, W: B2, X: (Z & W), A: Any #any](): U8 iftype A <: Z => 1\n"
    "class K[Z: C #read, W: C #read, X: (Z & W), A: Any #any] is L[Z, W, A]\n"
    "class K2[Z: C #read, W: C #read, X: Z, Y: (X & W), A: Any #any]\n"
    "  is L[Z, W, A]\n"
    "class KSimple[Z: C #read, A: Any #any]\n"
    "  fun f(): (U8 | String) => 0\n"
    "  fun f(): U8 iftype A <: Z => 1\n"
    "interface Outer\n"
    "  fun make[Z: C #read, W: C #read, X: (Z & W), A: Any #any]():\n"
    "    I[Z, W, A]\n"
    "  fun make2[Z: C #read, W: C #read, X: Z, Y: (X & W), A: Any #any]():\n"
    "    I[Z, W, A]\n"
    "  fun make_sup[Z: C #read, W: C #read, X: (Z & W), A: Any #any]():\n"
    "    IWithX[Z, W, X, A]\n"
    "class Provider\n"
    "  fun make[Z: C #read, W: C #read, X: (Z & W), A: Any #any]():\n"
    "    K[Z, W, X, A]\n"
    "  =>\n"
    "    K[Z, W, X, A]\n"
    "  fun make2[Z: C #read, W: C #read, X: Z, Y: (X & W), A: Any #any]():\n"
    "    K2[Z, W, X, Y, A]\n"
    "  =>\n"
    "    K2[Z, W, X, Y, A]\n"
    "  fun make_sup[Z: C #read, W: C #read, X: (Z & W), A: Any #any]():\n"
    "    KSimple[Z, A]\n"
    "  =>\n"
    "    KSimple[Z, A]\n"
    "primitive Use\n"
    "  fun outer(p: Provider): Outer => p\n"
    "  fun up[Z: C #read, W: C #read, X: (Z & W), A: Any #any](\n"
    "    k: KSimple[Z, A]): I[Z, W, A]\n"
    "  =>\n"
    "    k\n"
    "  fun up2[Z: C #read, W: C #read, X: Z, Y: (X & W), A: Any #any](\n"
    "    k: KSimple[Z, A]): I[Z, W, A]\n"
    "  =>\n"
    "    k\n"
    "  fun up2_rev[Z: C #read, W: C #read, Y: (X & W), X: Z, A: Any #any](\n"
    "    k: KSimple[Z, A]): I[Z, W, A]\n"
    "  =>\n"
    "    k\n"
    "  fun generic_method[P: C #read, Q: C #read](k: KGenericMethod[P, Q])\n"
    "    : IGenericMethod[P, Q]\n"
    "  =>\n"
    "    k\n";
  TEST_COMPILE(nested_ok);
}

// The iftype narrows A from C tag to Y, so A leads to Z through the narrowing,
// and not through A's declaration.
TEST_F(SubTypeTest, NarrowingToTypeParamWithAliasedConstraint)
{
  const char* src =
    "class C\n"
    "primitive P\n"
    "  fun f[Z: C #any, Y: Z!, A: C tag](a: A, z: Z!): Z! =>\n"
    "    iftype A <: Y then a else consume z end\n";

  TEST_COMPILE(src);

  // Z can be C iso, and then a C tag isn't a Z.
  const char* bad =
    "class C\n"
    "primitive P\n"
    "  fun f[Z: C #any, Y: Z!, A: C tag](a: A, z: Z): Z =>\n"
    "    iftype A <: Y then a else consume z end\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bad, "function body isn't the result type");
}

// K provides I[B, A, T], so I's guarded m is for T <: A. X's type argument is
// B's, so T <: X doesn't match every type that T <: A does, and K's m that
// returns C ref doesn't fit I's m that returns C val.
TEST_F(SubTypeTest, ProvidedMethodGuardsWithSwappedTypeArguments)
{
  const char* src =
    "class C\n"
    "interface I[Q: C #read, R: C #read, T: C #read]\n"
    "  fun box m[X: Q](): C box => C\n"
    "  fun box m[X: Q](): C val iftype T <: R => recover val C end\n"
    "class K[A: C #read, B: C #read, T: C #read] is I[B, A, T]\n"
    "  fun box m[X: B](): C box => C\n"
    "  fun box m[X: B](): C val iftype T <: X => recover val C end\n"
    "  fun box m[X: B](): C ref iftype T <: A => C\n";

  TEST_ERRORS_1(src, "type does not implement its provides list");
}

// Y's type argument has to be Z's, so the two guards say the same.
TEST_F(SubTypeTest, ProvidedMethodGuardOnTypeParamAndItsBound)
{
  const char* src =
    "class C\n"
    "trait T[Z: Any #read, A: Any #read]\n"
    "  fun box f(): C box => C\n"
    "  fun box f(): C ref iftype A <: Z => C\n"
    "class K[Z: C #read, Y: Z, A: C #read] is T[Z, A]\n"
    "  let c: C val\n"
    "  new create(c': C val) => c = c'\n"
    "  fun box f(): C box => c\n"
    "  fun box f(): C ref iftype A <: Y => C\n";

  TEST_COMPILE(src);
}

// A and B are C #read, so A <: B and B <: A each hold only when A and B have
// the same type argument.
TEST_F(SubTypeTest, InterfaceMethodGuardsInOppositeDirections)
{
  const char* src =
    "class C\n"
    "interface I[A: C #read, B: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: B => C\n"
    "class K[A: C #read, B: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype B <: A => C\n"
    "primitive P\n"
    "  fun up[A: C #read, B: C #read](k: K[A, B] box): I[A, B] box => k\n";

  TEST_COMPILE(src);
}

// With N = OnlyHasG val and M = C val, both of K's guards hold, so K's method
// gives a String where I's gives a U8. The compiler doesn't find that a C is an
// OnlyGives, but an OnlyHasG is one, and a C is an OnlyHasG.
TEST_F(SubTypeTest, InterfaceMethodGuardsRelatedThroughATypeParam)
{
  const char* src =
    "class TagG\n"
    "  fun box g(): String tag => \"\"\n"
    "interface HasG\n"
    "  fun box g(): Any val\n"
    "interface Gives[X: Any val]\n"
    "  fun box g(): X\n"
    "interface OnlyGives\n"
    "  fun box m[A: Any val, B: Any val](): (U8 | String)\n"
    "  fun box m[A: Any val, B: Any val](): U8 iftype A <: Gives[B] val\n"
    "interface OnlyHasG\n"
    "  fun box m[A: Any val, B: Any val](): (U8 | String)\n"
    "  fun box m[A: Any val, B: Any val](): U8 iftype A <: HasG val\n"
    "class C\n"
    "  fun box m[A: Any val, B: Any val](): (U8 | String) => 0\n"
    "  fun box m[A: Any val, B: Any val](): (U8 | String) iftype A <: TagG val\n"
    "    => 0\n"
    "  fun box m[A: Any val, B: Any val](): U8 iftype A <: HasG val => 1\n"
    "interface CLike\n"
    "  fun box m[A: Any val, B: Any val](): (U8 | String)\n"
    "  fun box m[A: Any val, B: Any val](): (U8 | String) iftype A <: TagG val\n"
    "  fun box m[A: Any val, B: Any val](): U8 iftype A <: HasG val\n"
    "interface I\n"
    "  fun box f[N: OnlyGives val, M: N](): (U8 | String)\n"
    "  fun box f[N: OnlyGives val, M: N](): U8 iftype M <: CLike val\n"
    "class K\n"
    "  fun box f[N: OnlyGives val, M: N](): (U8 | String) => 0\n"
    "  fun box f[N: OnlyGives val, M: N](): (U8 | String) iftype M <: C val\n"
    "    => \"\"\n"
    "  fun box f[N: OnlyGives val, M: N](): U8 iftype M <: CLike val => 1\n"
    "primitive P\n"
    "  fun up(k: K val): I val => k\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// Y's type argument has to be Z's.
TEST_F(SubTypeTest, TypeArgumentThatBoundsItsConstraint)
{
  const char* src =
    "class C\n"
    "class D[Y: C #any, X: Y]\n"
    "primitive P\n"
    "  fun m[Z: C #any, Y: Z]() => D[Y, Z]\n";

  TEST_COMPILE(src);
}

// `C[C[...C[inner]...]]` with `depth` times C.
static std::string nested_type(const char* c, size_t depth, const char* inner)
{
  std::string type(inner);

  for(size_t i = 0; i < depth; i++)
    type = std::string(c) + "[" + type + "]";

  return type;
}

// Two types that are written the same way are the same type, however deep they
// nest one definition.
TEST_F(SubTypeTest, DeeplyNestedTypeIsItself)
{
  std::string deep = nested_type("C", 5, "U8");
  std::string deeper = nested_type("C", 400, "U8");
  std::string src =
    "class C[X]\n"
    "interface Test\n"
    "  fun z(a: " + deep + ", b: " + deep + ",\n"
    "    c: " + deeper + ", d: " + deeper + ")\n";

  TEST_COMPILE(src.c_str());

  bool stopped = true;
  ASSERT_TRUE(is_subtype_noting_guard(type_of("a"), type_of("b"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
  ASSERT_TRUE(is_eqtype(type_of("a"), type_of("b"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("c"), type_of("d"), NULL, &opt));
  ASSERT_TRUE(is_eqtype(type_of("c"), type_of("d"), NULL, &opt));
}

TEST_F(SubTypeTest, DeeplyNestedTypeArgumentOfEachKindOfTypeIsItself)
{
  const char* kinds[] = {"class", "actor", "struct", "primitive", "trait",
    "interface"};

  for(size_t i = 0; i < (sizeof(kinds) / sizeof(kinds[0])); i++)
  {
    SCOPED_TRACE(kinds[i]);
    std::string type = "K[" + nested_type("C", 5, "U8") + "]";
    std::string src =
      "class C[X]\n" +
      std::string(kinds[i]) + " K[X]\n"
      "interface Test\n"
      "  fun z(a: " + type + ", b: " + type + ",\n"
      "    c: (" + type + ", U8), d: (" + type + ", U8))\n";

    TEST_COMPILE(src.c_str());

    ASSERT_TRUE(is_subtype(type_of("a"), type_of("b"), NULL, &opt));
    ASSERT_TRUE(is_eqtype(type_of("a"), type_of("b"), NULL, &opt));
    ASSERT_TRUE(is_eqtype(type_of("c"), type_of("d"), NULL, &opt));
  }
}

TEST_F(SubTypeTest, DeeplyNestedTypeProvidesTraitWithSameTypeArgument)
{
  std::string deep = nested_type("C", 5, "U8");
  std::string src =
    "trait T[X]\n"
    "class C[X] is T[X]\n"
    "interface Test\n"
    "  fun z(a: C[" + deep + "], b: T[" + deep + "])\n";

  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_subtype(type_of("a"), type_of("b"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("b"), type_of("a"), NULL, &opt));
}

TEST_F(SubTypeTest, DeeplyNestedUnionInAnotherOrderIsTheSameType)
{
  std::string src =
    "class C[X]\n"
    "interface Test\n"
    "  fun z(a: " + nested_type("C", 5, "(U8 | None)") + ",\n"
    "    b: " + nested_type("C", 5, "(None | U8)") + ")\n";

  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_eqtype(type_of("a"), type_of("b"), NULL, &opt));
}

TEST_F(SubTypeTest, NestedTypesWithDifferentInnermostTypeDiffer)
{
  for(size_t depth : {1, 4, 5, 40})
  {
    SCOPED_TRACE(depth);
    std::string src =
      "class C[X]\n"
      "class D\n"
      "interface Test\n"
      "  fun z(a: " + nested_type("C", depth, "D val") + ",\n"
      "    b: " + nested_type("C", depth, "U8") + ",\n"
      "    c: " + nested_type("C", depth, "D ref") + ")\n";

    TEST_COMPILE(src.c_str());

    bool stopped = true;
    ASSERT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("b"), &stopped,
      &opt));
    ASSERT_FALSE(stopped);
    stopped = true;
    ASSERT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("c"), &stopped,
      &opt));
    ASSERT_FALSE(stopped);
    ASSERT_FALSE(is_eqtype(type_of("a"), type_of("b"), NULL, &opt));
    ASSERT_FALSE(is_eqtype(type_of("a"), type_of("c"), NULL, &opt));
  }
}

TEST_F(SubTypeTest, DeeplyNestedAliasIsItsType)
{
  std::string src =
    "type Byte is U8\n"
    "class C[X]\n"
    "interface Test\n"
    "  fun z(a: " + nested_type("C", 40, "Byte") + ",\n"
    "    b: " + nested_type("C", 40, "U8") + ")\n";

  TEST_COMPILE(src.c_str());

  ASSERT_TRUE(is_eqtype(type_of("a"), type_of("b"), NULL, &opt));
}

TEST_F(SubTypeTest, TypeWithRecursiveAliasesIsItself)
{
  const char* src =
    "class C[X]\n"
    "primitive N0\n"
    "primitive N1\n"
    "primitive N2\n"
    "primitive N3\n"
    "type E0 is (N0 | C[E0] | C[E1])\n"
    "type E1 is (N1 | C[E1] | C[E2])\n"
    "type E2 is (N2 | C[E2] | C[E3])\n"
    "type E3 is (N3 | C[E3] | C[E0])\n"
    "interface Test\n"
    "  fun z(a: C[C[C[E0]]], b: C[C[C[E0]]])\n";

  TEST_COMPILE(src);

  bool stopped = true;
  ASSERT_TRUE(is_subtype_noting_guard(type_of("a"), type_of("b"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
  ASSERT_TRUE(is_eqtype(type_of("a"), type_of("b"), NULL, &opt));
}

TEST_F(SubTypeTest, DeeplyNestedClassAsDeeplyNestedInterface)
{
  std::string src =
    "interface val I[X: Any val]\n"
    "  fun f(): X\n"
    "class val C[X: Any val]\n"
    "  let _x: X\n"
    "  new val create(x: X) => _x = x\n"
    "  fun f(): X => _x\n"
    "primitive P\n"
    "  fun m(c: " + nested_type("C", 40, "None") + "): ";

  TEST_COMPILE((src + nested_type("I", 40, "None") + " => c\n").c_str());
  TEST_ERRORS_1((src + nested_type("I", 40, "U8") + " => c\n").c_str(),
    "function body isn't the result type");
}

// Each written lambda type is an interface of its own.
TEST_F(SubTypeTest, DeeplyNestedLambdaTypeWrittenTwiceIsOneType)
{
  std::string type = nested_type("C", 40, "{(U8): U8} val");
  std::string src =
    "class C[X]\n"
    "primitive P\n"
    "  fun m(c: " + type + "): " + type + " => c\n";

  TEST_COMPILE(src.c_str());
}

// The viewpoint gives String box here.
TEST_F(SubTypeTest, DeeplyNestedTypeThroughViewpointIsItself)
{
  std::string view = nested_type("C", 40, "this->A");
  std::string src =
    "class C[X]\n"
    "class K[A]\n"
    "  fun h(): " + view + " => " + view + "\n"
    "primitive P\n"
    "  fun m(k: K[String ref] box): " + nested_type("C", 40, "String box") +
      " => k.h()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(SubTypeTest, RotatingTypeArgumentsAreComparedUntilTheyRepeat)
{
  // Rot's three type arguments and RotI's two repeat together after six steps.
  // Seven and five repeat after 35.
  const char* src =
    "interface RotI[A, B]\n"
    "  fun f(): RotI[B, A]\n"
    "class Rot[A, B, C]\n"
    "  fun f(): Rot[B, C, A] => Rot[B, C, A]\n"
    "interface RotI5[A, B, C, D, E]\n"
    "  fun f(): RotI5[B, C, D, E, A]\n"
    "class Rot7[A, B, C, D, E, F, G]\n"
    "  fun f(): Rot7[B, C, D, E, F, G, A] => Rot7[B, C, D, E, F, G, A]\n"
    "interface Bad5[A, B, C, D, E]\n"
    "  fun f(): Bad5[B, C, D, E, A]\n"
    "  fun g(): E\n"
    "class BadRot7[A, B, C, D, E, F, G]\n"
    "  fun f(): BadRot7[B, C, D, E, F, G, A] => f()\n"
    "  fun g(): U8 => 0\n"
    "interface Test\n"
    "  fun z(a: Rot[U8, U16, U32], b: RotI[I8, I16],\n"
    "    c: Rot7[U8, U16, U32, U64, I8, I16, I32],\n"
    "    d: RotI5[I8, I16, I32, I64, U8],\n"
    "    e: BadRot7[U8, U8, U8, U8, U8, U8, I32],\n"
    "    f: Bad5[U8, U8, U8, U8, U8], g: Bad5[U16, U8, U8, U8, U8])\n";

  TEST_COMPILE(src);

  ASSERT_DECIDED(true, "a", "b");
  ASSERT_DECIDED(true, "c", "d");
  ASSERT_DECIDED(true, "e", "f");
  ASSERT_DECIDED(false, "e", "g");
}

TEST_F(SubTypeTest, RotationThroughAnotherTypeIsComparedUntilItRepeats)
{
  const char* src =
    "trait HasZ\n"
    "  fun z()\n"
    "trait T5[A, B, C, D, E]\n"
    "  fun f(): (T5[B, C, D, E, A] & HasZ)\n"
    "interface I5[A, B, C, D, E]\n"
    "  fun f(): I5[B, C, D, E, A]\n"
    "interface A1[A, B, C, D, E]\n"
    "  fun f(): Array[A1[B, C, D, E, A]]\n"
    "interface A2[A, B, C, D, E]\n"
    "  fun f(): Array[A2[B, C, D, E, A]]\n"
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "trait Cascade[A, B, C, D, E, F]\n"
    "  fun f(): (Cascade[U8, W[A], W[B], W[C], W[D], W[E]] & HasZ)\n"
    "interface Test\n"
    "  fun z(a: (T5[U8, U16, U32, U64, U128] & HasZ),\n"
    "    b: I5[U8, U16, U32, U64, U128],\n"
    "    c: A1[U8, U16, U32, U64, U128], d: A2[U8, U16, U32, U64, U128],\n"
    "    e: (Cascade[U8, U8, U8, U8, U8, U8] & HasZ), i: I)\n";

  TEST_COMPILE(src);

  ASSERT_DECIDED(true, "a", "b");
  ASSERT_DECIDED(true, "c", "d");
  ASSERT_DECIDED(true, "e", "i");
}

TEST_F(SubTypeTest, TypeArgumentsThatStopGrowingAreComparedUntilTheyRepeat)
{
  // Each type argument moves to the next type parameter and grows. After as
  // many steps as there are type parameters, nothing changes any more.
  std::string src = "class W[X]\ninterface I\n  fun f(): I\n";

  for(int count : {3, 5, 12})
  {
    std::string params = "X0";
    std::string args = "U8";
    std::string start = "U8";

    for(int i = 1; i < count; i++)
    {
      params += ", X" + std::to_string(i);
      args += ", W[X" + std::to_string(i - 1) + "]";
      start += ", U8";
    }

    std::string name = "Cascade" + std::to_string(count);
    src += "class " + name + "[" + params + "]\n"
      "  fun f(): " + name + "[" + args + "] => f()\n"
      "interface Test" + name + "\n"
      "  fun z(): " + name + "[" + start + "]\n";
  }

  src +=
    "primitive P\n"
    "  fun a(t: TestCascade3): I => t.z()\n"
    "  fun b(t: TestCascade5): I => t.z()\n"
    "  fun c(t: TestCascade12): I => t.z()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(SubTypeTest, DeclarationOrderDoesntChangeACheckThatEnds)
{
  // k's result is what f's becomes after four steps.
  const char* f = "  fun f(): I\n";
  const char* k = "  fun k(): I\n";

  for(bool swap : {false, true})
  {
    SCOPED_TRACE(swap);
    std::string src =
      "class W[X]\n"
      "interface I\n" + std::string(swap ? k : f) + (swap ? f : k) +
      "class S[A, B, C, D, E]\n"
      "  fun f(): S[U8, W[A], W[B], W[C], W[D]] => f()\n"
      "  fun k(): S[U8, W[U8], W[W[U8]], W[W[W[U8]]], W[W[W[W[U8]]]]] => k()\n"
      "interface Test\n"
      "  fun z(s: S[U8, U8, U8, U8, U8], i: I)\n";

    TEST_COMPILE(src.c_str());
    ASSERT_DECIDED(true, "s", "i");
  }
}

TEST_F(SubTypeTest, TypeArgumentsThatKeepGrowingHaveNoAnswer)
{
  const char* src =
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => f()\n"
    "class GrowPair[X, Y]\n"
    "  fun f(): GrowPair[Y, W[X]] => f()\n"
    "class GrowBeside[X]\n"
    "  fun f(): GrowBeside[(X, U8)] => f()\n"
    "class GrowOther[X]\n"
    "  fun f(): GrowBack[W[X]] => f()\n"
    "class GrowBack[X]\n"
    "  fun f(): GrowOther[X] => f()\n"
    "interface Test\n"
    "  fun z(i: LoopI, a: GrowBare[U8], b: GrowPair[U8, U16],\n"
    "    c: GrowBeside[U8], d: GrowOther[U8])\n";

  TEST_COMPILE(src);

  for(const char* name : {"a", "b", "c", "d"})
  {
    SCOPED_TRACE(name);
    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(type_of(name), type_of("i"), &stopped,
      &opt));
    ASSERT_TRUE(stopped);
  }
}

TEST_F(SubTypeTest, TypeArgumentSeenThroughThisAgainAndAgainRepeats)
{
  // copy's result is Bag again, seen through the `this` of one more method.
  const char* src =
    "class C\n"
    "interface Copy\n"
    "  fun copy(): Copy\n"
    "class Bag[X]\n"
    "  fun copy(): Bag[this->X] => copy()\n"
    "class Alias[X]\n"
    "  fun copy(): Alias[this->X!] => copy()\n"
    "class Two[X, Y]\n"
    "  fun copy(): Two[this->Y, this->X] => copy()\n"
    "interface CopyC\n"
    "  fun copy(): CopyC\n"
    "  fun c(): C val\n"
    "class No[X]\n"
    "  fun copy(): No[this->X] => copy()\n"
    "  fun c(): C ref => C\n"
    "interface Test[T]\n"
    "  fun z(i: Copy, ic: CopyC, no: No[C],\n"
    "    a: Bag[C], b: Bag[C iso], c: Bag[C val], d: Bag[T],\n"
    "    e: Bag[(C | C iso)], f: Bag[(C, C trn)], g: Alias[C],\n"
    "    h: Alias[C iso], j: Alias[T], k: Two[C, C iso], l: Bag[Bag[C]])\n";

  TEST_COMPILE(src);

  for(const char* name :
    {"a", "b", "c", "d", "e", "f", "g", "h", "j", "k", "l"})
  {
    SCOPED_TRACE(name);
    ASSERT_TRUE(is_subtype(type_of(name), type_of("i"), NULL, &opt));
  }

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("no"), type_of("ic"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
}

TEST_F(SubTypeTest, TypeArgumentSeenThroughAConcreteCapabilityRepeats)
{
  const char* src =
    "class C\n"
    "interface Copy\n"
    "  fun copy(): Copy\n"
    "class BagVal[X]\n"
    "  fun copy(): BagVal[val->X] => copy()\n"
    "class BagBox[X]\n"
    "  fun copy(): BagBox[box->X] => copy()\n"
    "class Both[X]\n"
    "  fun copy(): Both[this->(val->X)] => copy()\n"
    "interface Test[T]\n"
    "  fun z(i: Copy, a: BagVal[C], b: BagVal[C iso], c: BagBox[C],\n"
    "    d: BagBox[C iso], e: Both[C], f: Both[C iso], g: Both[T])\n";

  TEST_COMPILE(src);

  for(const char* name : {"a", "b", "c", "d", "e", "f", "g"})
  {
    SCOPED_TRACE(name);
    ASSERT_TRUE(is_subtype(type_of(name), type_of("i"), NULL, &opt));
  }
}

TEST_F(SubTypeTest, ThisOfTwoMethodsCanHaveDifferentCapabilities)
{
  // The `this` in the result of get or copy can be ref while the `this` in the
  // result of m is val. Then m gives a Cell[C val] where the interface has a
  // Cell[C ref].
  const char* src =
    "class C\n"
    "class Cell[X]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"
    "class F[X]\n"
    "  fun m(): Cell[this->X] => m()\n"
    "interface J[X]\n"
    "  fun m(): Cell[X]\n"
    "interface JThis[X]\n"
    "  fun m(): Cell[this->X]\n"
    "class Outer[X]\n"
    "  fun get(): F[this->X] => get()\n"
    "interface OuterJ[X]\n"
    "  fun get(): J[this->X]\n"
    "interface OuterThis[X]\n"
    "  fun get(): JThis[this->X]\n"
    "class Bag[X]\n"
    "  fun copy(): Bag[this->X] => copy()\n"
    "  fun m(): Cell[this->X] => m()\n"
    "interface Copy[X]\n"
    "  fun copy(): Copy[this->X]\n"
    "  fun m(): Cell[X]\n"
    "interface CopyThis[X]\n"
    "  fun copy(): CopyThis[this->X]\n"
    "  fun m(): Cell[this->X]\n"
    "interface Copier[X]\n"
    "  fun copy(): Copy[this->X]\n"
    "interface Test\n"
    "  fun z(o: Outer[C], o_val: Outer[C val], oj: OuterJ[C],\n"
    "    oj_val: OuterJ[C val], ot: OuterThis[C], b: Bag[C],\n"
    "    b_val: Bag[C val], c: Copy[C], c_val: Copy[C val], ct: CopyThis[C],\n"
    "    cr: Copier[C], cr_val: Copier[C val])\n";

  TEST_COMPILE(src);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("o"), type_of("oj"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
  ASSERT_FALSE(is_subtype_noting_guard(type_of("b"), type_of("c"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
  ASSERT_FALSE(is_subtype_noting_guard(type_of("b"), type_of("cr"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);

  ASSERT_TRUE(is_subtype(type_of("o_val"), type_of("oj_val"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("o"), type_of("ot"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b_val"), type_of("c_val"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b"), type_of("ct"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b_val"), type_of("cr_val"), NULL, &opt));
}

TEST_F(SubTypeTest, TypesThatGetVeryLargeHaveNoAnswer)
{
  // The first four steps each drop one type argument, so no type has all of the
  // parts of an earlier one, and every step makes X five times as large.
  const char* src =
    "interface T[A, B, C, D, X]\n"
    "  fun f(): T[B, C, D, None, (X, X, X, X, X)]\n"
    "class G[A, B, C, D, X]\n"
    "  fun f(): G[B, C, D, None, (X, X, X, X, X)] => f()\n"
    "primitive P0\n"
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "interface Test\n"
    "  fun z(g: G[P0, P1, P2, P3, U8], t: T[P0, P1, P2, P3, U8])\n";

  TEST_COMPILE(src);

  subtype_count_work(true);
  size_t before = subtype_work_count();
  bool stopped = false;
  bool ok = is_subtype_noting_guard(type_of("g"), type_of("t"), &stopped, &opt);
  size_t work = subtype_work_count() - before;
  subtype_count_work(false);

  ASSERT_FALSE(ok);
  ASSERT_TRUE(stopped);
  ASSERT_LT(work, 1000000u);
}

TEST_F(SubTypeTest, TypeParametersFromAConstraintOnlyChangePlaces)
{
  // The check starts with X, and gets to A, B and C through its constraint.
  // Both methods only reorder them, so there are six types.
  const char* src =
    "interface T\n"
    "  fun rot(): T\n"
    "  fun swap(): T\n"
    "class G[A, B, C]\n"
    "  fun rot(): G[B, C, A] => rot()\n"
    "  fun swap(): G[B, A, C] => swap()\n"
    "interface Test\n"
    "  fun z[A, B, C, X: G[A, B, C] ref](x: X, t: T)\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(is_subtype(type_of("x"), type_of("t"), NULL, &opt));
}

TEST_F(SubTypeTest, DeepChainOfTypesHasAnAnswer)
{
  // Each step puts 17 type arguments in another order, and it takes 210 steps
  // to get back to the first one. The tuples make each step 50 levels deeper,
  // so without a limit, a check that goes down into each step overflows the C
  // stack.
  std::string open(50, '(');
  std::string close;
  std::string params = "[A0";
  std::string args = "[P0";
  std::string rotated = "[";

  for(int i = 0; i < 50; i++)
    close += ", U8)";

  for(int i = 1; i < 17; i++)
  {
    params += ", A" + std::to_string(i);
    args += ", P" + std::to_string(i);
  }

  for(int i : {1, 0, 3, 4, 2, 6, 7, 8, 9, 5, 11, 12, 13, 14, 15, 16, 10})
    rotated += std::string((i == 1) ? "" : ", ") + "A" + std::to_string(i);

  std::string src;

  for(int i = 0; i < 17; i++)
    src += "primitive P" + std::to_string(i) + "\n";

  src +=
    "interface T" + params + "]\n"
    "  fun f(): " + open + "T" + rotated + "]" + close + "\n"
    "class G" + params + "]\n"
    "  fun f(): " + open + "G" + rotated + "]" + close + " => f()\n"
    "interface Test\n"
    "  fun z(g: G" + args + "], t: T" + args + "])\n";

  TEST_COMPILE(src.c_str());

  ASSERT_DECIDED_FINITELY(true, "g", "t");
}

TEST_F(SubTypeTest, CheckThatIsTooLongAndHasAnIftypeGuardUsesTheProvidesList)
{
  // The methods reorder the type arguments in more than 1,000 ways. When the
  // check gives up, comparing g0 fails because its guard has no answer. C lists
  // the interface, so it's a subtype anyway.
  const char* src =
    "primitive P0\n"
    "primitive P1\n"
    "primitive P2\n"
    "class C[A, B, C1, D, E] is I[A, B, C1, D, E]\n"
    "  fun g0(): String iftype A <: P0 => \"s\"\n"
    "  fun g0(): String => \"d\"\n"
    "  fun m0(): C[C1, E, A, B, D] => m0()\n"
    "  fun m1(): C[A, C1, E, C1, C1] => m1()\n"
    "  fun m2(): C[B, A, C1, D, E] => m2()\n"
    "interface I[A, B, C1, D, E]\n"
    "  fun m0(): I[C1, E, A, B, D]\n"
    "  fun m1(): I[A, C1, E, C1, C1]\n"
    "  fun g0(): String\n"
    "  fun m2(): I[B, A, C1, D, E]\n"
    "interface Test\n"
    "  fun z(c: C[String, P1, P0, P2, U8], i: I[String, P1, P0, P2, U8])\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}

// Each step moves the type arguments of Shift on by one place and wraps them,
// so after five steps the first ones are gone. But steps of `two` after steps
// of `one` make the types grow again.
//
// Comparing the types takes a long run if `guarded` is true, and a finite check
// if not.
static std::string shift_types(bool guarded)
{
  return std::string("class Wrap[X]\n") + (guarded ? TWO_GUARD_TYPE : "") +
    "interface Steps\n" + (guarded ? TWO_GUARD_IN_INTERFACE : "") +
    "  fun one(): Steps\n"
    "  fun two(): Steps\n"
    "class Shift[A, B, C, D, E]\n" + (guarded ? TWO_GUARD_IN_CLASS : "") +
    "  fun one(): Shift[U8, Wrap[A], Wrap[B], Wrap[C], Wrap[D]] => one()\n"
    "  fun two(): Shift[U8, Wrap[Wrap[A]], Wrap[Wrap[B]], Wrap[Wrap[C]],\n"
    "    Wrap[Wrap[D]]] => two()\n"
    "interface Test\n"
    "  fun z(a: Shift[U8, U8, U8, U8, U8], b: Steps)\n";
}

TEST_F(SubTypeTest, TypesThatGrowOftenButNotForeverAreCompared)
{
  for(bool guarded : {false, true})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    TEST_COMPILE(shift_types(guarded).c_str());
    size_t answers = subtype_finite_answers();
    ASSERT_DECIDED(true, "a", "b");
    ASSERT_EQ(answers + (guarded ? 0 : 1), subtype_finite_answers());
  }
}

static size_t count_frames(errormsg_t* error)
{
  size_t count = 0;

  for(errormsg_t* frame = error->frame; frame != NULL; frame = frame->frame)
    count++;

  return count;
}

// The interface Step, and the class Many, which isn't a subtype of it. The
// method `last` is only wrong for the type whose arguments are all Bad. The
// check first goes through the 1,024 types that have a Fine at the end. Sets
// `start` to the type to check. Comparing the types takes a long run if
// `guarded` is true, and a finite check if not.
static std::string many_types(std::string* start, bool guarded = false)
{
  const int count = 11;
  std::string params, any;
  *start = "Many[";

  for(int i = 0; i < count; i++)
  {
    std::string p = "P" + std::to_string(i);
    params += ((i == 0) ? "" : ", ") + p;
    any += ((i == 0) ? "" : " | ") + p;
    *start += (i == (count - 1)) ? "Bad]" : "Fine, ";
  }

  std::string step = "interface Step\n";
  std::string type = "class Many[" + params + "]\n";

  for(int n = 0; n < count; n++)
  {
    int changed = (n + count - 1) % count;
    std::string name = "  fun set" + std::to_string(changed) + "(): ";
    std::string next = "Many[";

    for(int i = 0; i < count; i++)
      next += std::string((i == 0) ? "" : ", ") + ((i != changed) ?
        ("P" + std::to_string(i)) : (i == (count - 1)) ? "Fine" : "Bad");

    step += name + "Step\n";
    type += name + next + "] => set" + std::to_string(changed) + "()\n";
  }

  return std::string("primitive Fine\nprimitive Bad\n") +
    (guarded ? TWO_GUARD_TYPE : "") +
    step + (guarded ? TWO_GUARD_IN_INTERFACE : "") + "  fun last(x: Fine)\n" +
    type + (guarded ? TWO_GUARD_IN_CLASS : "") + "  fun last(x: (" + any +
    ")) => None\n";
}

TEST_F(SubTypeTest, AThousandCombinationsOfTypeArgumentsAreCompared)
{
  // Each method sets one of the ten type arguments to Yes, so there are 1,024
  // types.
  const int count = 10;
  std::string params, all_no, step, type;

  for(int i = 0; i < count; i++)
  {
    std::string comma = (i == 0) ? "" : ", ";
    params += comma + "P" + std::to_string(i);
    all_no += comma + "No";
  }

  for(int n = 0; n < count; n++)
  {
    std::string name = "  fun set" + std::to_string(n) + "()";
    step += name + ": Step\n";
    type += name + ": Builder[";

    for(int i = 0; i < count; i++)
      type += std::string((i == 0) ? "" : ", ") +
        ((i == n) ? "Yes" : ("P" + std::to_string(i)));

    type += "] => set" + std::to_string(n) + "()\n";
  }

  for(bool guarded : {false, true})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    std::string src = std::string("primitive Yes\nprimitive No\n") +
      (guarded ? TWO_GUARD_TYPE : "") +
      "interface Step\n" + (guarded ? TWO_GUARD_IN_INTERFACE : "") + step +
      "class Builder[" + params + "]\n" + (guarded ? TWO_GUARD_IN_CLASS : "") +
      type +
      "interface Test\n"
      "  fun z(a: Builder[" + all_no + "], b: Step)\n";

    TEST_COMPILE(src.c_str());
    size_t answers = subtype_finite_answers();
    ASSERT_DECIDED(true, "a", "b");
    ASSERT_EQ(answers + (guarded ? 0 : 1), subtype_finite_answers());
  }
}

TEST_F(SubTypeTest, WrongMethodAfterMoreThanAThousandTypesIsADefiniteNo)
{
  for(bool guarded : {false, true})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    std::string start;
    std::string src = many_types(&start, guarded) +
      "interface Test\n"
      "  fun z(a: " + start + ", b: Step)\n";

    TEST_COMPILE(src.c_str());
    size_t answers = subtype_finite_answers();
    ASSERT_DECIDED(false, "a", "b");
    ASSERT_EQ(answers + (guarded ? 0 : 1), subtype_finite_answers());
  }
}

// The types of Grow never stop growing. Each step can wrap either type
// argument, so the number of chains doubles with each step.
static const char* const grow_types =
  "class Wrap[X]\n"
  "interface Loop\n"
  "  fun left(): Loop\n"
  "  fun right(): Loop\n"
  "class Grow[A, B]\n"
  "  fun left(): Grow[Wrap[A], B] => left()\n"
  "  fun right(): Grow[A, Wrap[B]] => right()\n";

// Here, the bound of B gets larger at each step.
static const char* const grow_bound_types =
  "interface val Get[A: Any val]\n"
  "  fun get(): A\n"
  "interface Loops[A: Any val]\n"
  "  fun left[B: Any val](): Any box\n"
  "  fun left[B: Any val](): Loops[B] box iftype B <: Get[A] val\n"
  "  fun right[B: Any val](): Any box\n"
  "  fun right[B: Any val](): Loops[B] box iftype B <: Get[A] val\n"
  "type Loop is Loops[U8]\n"
  "class Grow[A: Any val, X: Any val]\n"
  "  fun left[B: Any val](): Any box => None\n"
  "  fun left[B: Any val](): Grow[B, X] box iftype B <: Get[A] val =>\n"
  "    left[B]()\n"
  "  fun right[B: Any val](): Any box => None\n"
  "  fun right[B: Any val](): Grow[B, X] box iftype B <: Get[A] val =>\n"
  "    right[B]()\n";

TEST_F(SubTypeTest, TypesThatGrowForeverGiveTheSameAnswerInAnyOrder)
{
  // Only a finite check or a long run could find out that Many isn't a subtype
  // of Step. But types that can grow forever have neither. In a long run, the
  // types of Grow could use up the limit first.
  std::string start;
  std::string step = many_types(&start);
  std::string many = "  fun many(): ";
  std::string grow = "  fun grow(): ";

  for(int i = 0; i < 4; i++)
  {
    SCOPED_TRACE(i);
    bool many_first = (i % 2) == 0;
    std::string types = step + ((i < 2) ? grow_types : grow_bound_types);
    TearDown();
    SetUp();
    std::string sub_many = many + start + " => many()\n";
    std::string sub_grow = grow + "Grow[U8, U8] => grow()\n";
    std::string src = types +
      "interface BothI\n" +
      (many_first ? (many + "Step\n" + grow + "Loop\n") :
        (grow + "Loop\n" + many + "Step\n")) +
      "class Both\n" +
      (many_first ? (sub_many + sub_grow) : (sub_grow + sub_many)) +
      "interface Test\n"
      "  fun z(a: Both, b: BothI)\n";

    TEST_COMPILE(src.c_str());

    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("b"), &stopped,
      &opt));
    ASSERT_TRUE(stopped);
  }
}

TEST_F(SubTypeTest, ACheckWithALimitOnItsWorkHasNoFiniteCheckOrLongRun)
{
  for(bool guarded : {false, true})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    TEST_COMPILE(shift_types(guarded).c_str());

    subtype_work_limit_t outer = subtype_limit_work(100000000);
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of("a"), type_of("b"), &stopped,
      &opt);
    bool spent = subtype_unlimit_work(outer);

    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
    ASSERT_FALSE(spent);
  }
}

// The work of a check without an answer. With `limited`, it has no finite check
// and no long run.
static size_t undecided_work(ast_t* sub, ast_t* super, bool limited,
  pass_opt_t* opt)
{
  size_t before = subtype_work_count();
  subtype_work_limit_t outer = {0, false};

  if(limited)
    outer = subtype_limit_work(1000000000);
  else
    subtype_count_work(true);

  bool stopped = false;
  EXPECT_FALSE(is_subtype_noting_guard(sub, super, &stopped, opt));
  EXPECT_TRUE(stopped);

  if(limited)
    EXPECT_FALSE(subtype_unlimit_work(outer));
  else
    subtype_count_work(false);

  return subtype_work_count() - before;
}

// Whether a NoAnswer is a HasM has no answer, and types that grow aren't the
// reason. To find that out takes a search for type arguments.
static const char* const no_answer_types =
  "class val Dog\n"
  "class val Egg\n"
  "interface HasM\n"
  "  fun box m[M: Any val, X: (M & Egg val)](): (U8 | String)\n"
  "  fun box m[M: Any val, X: (M & Egg val)](): U8 iftype M <: Dog val\n"
  "class NoAnswer\n"
  "  fun box m[M: Any val, X: (M & Egg val)](): (U8 | String) => 0\n";

TEST_F(SubTypeTest, LongRunWithoutAnAnswerLeavesNothingBehind)
{
  // The short run ends at the result. The long run gets past that, and has no
  // answer for the parameter. A check with a limit on its work has no long run,
  // and everything has to be the same after both.
  std::string src = shift_types(false) + no_answer_types +
    "interface FI\n"
    "  fun f(x: NoAnswer): Steps\n"
    "class F\n"
    "  fun f(x: HasM): Shift[U8, U8, U8, U8, U8] => f(x)\n"
    "interface Test2\n"
    "  fun y(c: F, d: FI)\n";

  TEST_COMPILE(src.c_str());
  ASSERT_GT(undecided_work(type_of("c"), type_of("d"), false, &opt),
    undecided_work(type_of("c"), type_of("d"), true, &opt));

  bool expansive[2] = {false, false};
  bool other[2] = {false, false};
  size_t unshown[2];
  guard_typeargs_limit_t after[2];

  for(int i = 0; i < 2; i++)
  {
    bool limited = (i == 0);
    subtype_work_limit_t work = {0, false};
    guard_typeargs_limit_t outer = guard_typeargs_limit_swap({0, 1});
    size_t before = subtype_unshown_count();

    if(limited)
      work = subtype_limit_work(100000000);

    bool ok = is_subtype_noting_stops(type_of("c"), type_of("d"),
      &expansive[i], &other[i], &opt);

    if(limited)
      subtype_unlimit_work(work);

    unshown[i] = subtype_unshown_count() - before;
    after[i] = guard_typeargs_limit_swap(outer);
    ASSERT_FALSE(ok);
  }

  ASSERT_GT(after[0].checks, 0u);
  ASSERT_EQ(after[0].checks, after[1].checks);
  ASSERT_EQ(1u, after[1].searches);
  ASSERT_EQ(unshown[0], unshown[1]);
  ASSERT_EQ(expansive[0], expansive[1]);
  ASSERT_EQ(other[0], other[1]);
}

TEST_F(SubTypeTest, ShadowingRecheckOnTrueFallbackMarksUnshownGuard)
{
  // In K[U8].f, guard_simplify_copy finishes with rechecks == 0 because it
  // does not inspect sibling X: (Z & W). In guard_set_shadows_3val for
  // `P <: U8`, sibling X joins Z and W and triggers an unshown proof stop
  // (rechecks > 0), so out->unshown_guard keeps the mismatch undecided.
  std::string src =
    "class val Dog\n"
    "class val Egg\n"
    "interface HasMVal\n"
    "  fun val m[M: Any val, X: (M & Egg val)](): (U8 | String)\n"
    "  fun val m[M: Any val, X: (M & Egg val)](): U8 iftype M <: Dog val\n"
    "class NoAnswerVal\n"
    "  fun val m[M: Any val, X: (M & Egg val)](): (U8 | String) => 0\n"
    "interface I\n"
    "  fun box f[Z: NoAnswerVal #read,\n"
    "    W: (NoAnswerVal #read &\n"
    "      (HasMVal val | NoAnswerVal ref | NoAnswerVal box)),\n"
    "    X: (Z & W)](): U8\n"
    "class K[P: Any #any]\n"
    "  fun box f[Z: NoAnswerVal #read,\n"
    "    W: (NoAnswerVal #read &\n"
    "      (HasMVal val | NoAnswerVal ref | NoAnswerVal box)),\n"
    "    X: (Z & W)](): U8 => 0\n"
    "  fun box f[Z: NoAnswerVal #read,\n"
    "    W: (NoAnswerVal #read &\n"
    "      (HasMVal val | NoAnswerVal ref | NoAnswerVal box)),\n"
    "    X: (Z & W)](): U8\n"
    "    iftype Z <: (NoAnswerVal ref | NoAnswerVal box) => 1\n"
    "  fun box f[Z: NoAnswerVal #read,\n"
    "    W: (NoAnswerVal #read &\n"
    "      (HasMVal val | NoAnswerVal ref | NoAnswerVal box)),\n"
    "    X: (Z & W)](): (U8 | String)\n"
    "    iftype P <: U8 => \"\"\n"
    "primitive Use\n"
    "  fun up(k: K[U8] box): I box => k\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame0[] = {
    "function return type: I box",
    "function body type: K[U8 val] box^",
    "String val is not a subtype of U8 val",
    "not every element of (U8 val | String val) is a subtype of U8 val",
    "method result (U8 val | String val) is not a subtype of U8 val",
    "this method 'f' doesn't match the supertype's, and ponyc can't tell "
    "whether the two are ever chosen for the same types",
    NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(SubTypeTest, LongRunFindsADefiniteNoAfterAPartWithoutAnAnswer)
{
  // The result has no answer. Only the long run finds out that the parameter
  // doesn't fit.
  std::string start;
  std::string types = many_types(&start);
  std::string src = types + no_answer_types +
    "interface FI\n"
    "  fun f(x: " + start + "): HasM\n"
    "class F\n"
    "  fun f(x: Step): NoAnswer => f(x)\n"
    "interface Test\n"
    "  fun z(a: F, b: FI)\n";

  TEST_COMPILE(src.c_str());
  ASSERT_DECIDED(false, "a", "b");
}

TEST_F(SubTypeTest, LongRunStopsAtVeryLargeTypes)
{
  // Like Shift, but four steps of `two` make a tuple with 2,401 elements.
  std::string src = std::string(TWO_GUARD_TYPE) +
    "interface Steps\n" + TWO_GUARD_IN_INTERFACE +
    "  fun one(): Steps\n"
    "  fun two(): Steps\n"
    "class Big[A, B, C, D, E]\n" + TWO_GUARD_IN_CLASS +
    "  fun one(): Big[U8, (A, A), (B, B), (C, C), (D, D)] => one()\n"
    "  fun two(): Big[U8, (A, A, A, A, A, A, A), (B, B, B, B, B, B, B),\n"
    "    (C, C, C, C, C, C, C), (D, D, D, D, D, D, D)] => two()\n"
    "interface Test\n"
    "  fun z(a: Big[U8, U8, U8, U8, U8], b: Steps)\n";

  TEST_COMPILE(src.c_str());

  ASSERT_GT(undecided_work(type_of("a"), type_of("b"), false, &opt),
    undecided_work(type_of("a"), type_of("b"), true, &opt));
}

// Each step puts 17 type arguments in another order, and it takes 210 steps to
// get back to the first one. That's too deep, and nothing grows. There's a
// guard (see TWO_GUARD_TYPE). Sets `args` to the type arguments to start with.
static std::string permuted_types(std::string* args)
{
  std::string params = "[";
  std::string rotated = "[";
  std::string src;
  *args = "[";

  for(int i = 0; i < 17; i++)
  {
    std::string comma = (i == 0) ? "" : ", ";
    params += comma + "A" + std::to_string(i);
    *args += comma + "Q" + std::to_string(i);
    src += "primitive Q" + std::to_string(i) + "\n";
  }

  for(int i : {1, 0, 3, 4, 2, 6, 7, 8, 9, 5, 11, 12, 13, 14, 15, 16, 10})
    rotated += std::string((i == 1) ? "" : ", ") + "A" + std::to_string(i);

  *args += "]";
  return src + TWO_GUARD_TYPE +
    "interface TurnI" + params + "]\n" + TWO_GUARD_IN_INTERFACE +
    "  fun turn(): TurnI" + rotated + "]\n"
    "class Turn" + params + "]\n" + TWO_GUARD_IN_CLASS +
    "  fun turn(): Turn" + rotated + "] => turn()\n";
}

TEST_F(SubTypeTest, TypesThatGrowForeverTakeNoLongRun)
{
  std::string src = std::string(grow_types) +
    "interface Test\n"
    "  fun z(a: Grow[U8, U8], b: Loop)\n";

  TEST_COMPILE(src.c_str());

  size_t work = undecided_work(type_of("a"), type_of("b"), true, &opt);
  ASSERT_EQ(work, undecided_work(type_of("a"), type_of("b"), false, &opt));
}

TEST_F(SubTypeTest, LongRunOverALimitDoesntTakeExponentiallyLong)
{
  // The types of Long stop growing, but only after a chain that is too deep for
  // the long run too. Each level gets to the next one in two ways, and the last
  // one to Long.
  const size_t levels = 20;
  std::string src =
    "class Wrap[X]\n" + std::string(TWO_GUARD_TYPE) +
    "interface LongI\n" + TWO_GUARD_IN_INTERFACE +
    "  fun s1(): LongI\n"
    "  fun s2(): LongI\n"
    "  fun s3(): LongI\n"
    "class Long[A0, A1, A2, A3, A4, A5]\n" + TWO_GUARD_IN_CLASS;

  for(size_t n = 1; n <= 3; n++)
  {
    std::string name = "s" + std::to_string(n) + "()";
    src += "  fun " + name + ": Long[U8";

    for(int i = 0; i < 5; i++)
      src += ", " + nested_type("Wrap", n, ("A" + std::to_string(i)).c_str());

    src += "] => " + name + "\n";
  }

  for(size_t i = 0; i <= levels; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string next_i = (i == levels) ? "LongI" : ("Level" + next);
    std::string next_c = (i == levels) ? "Long[U8, U8, U8, U8, U8, U8]" :
      ("AtLevel" + next);

    src += "interface TakesI" + n + "\n"
      "  fun give" + n + "(): " + next_i + "\n"
      "interface TakesC" + n + "\n"
      "  fun give" + n + "(): " + next_c + "\n"
      "interface Level" + n + "\n"
      "  fun level" + n + "(p: TakesC" + n + "): " + next_i + "\n"
      "class AtLevel" + n + "\n"
      "  fun level" + n + "(p: TakesI" + n + "): " + next_c + " =>\n"
      "    level" + n + "(p)\n";
  }

  src += "interface Test\n"
    "  fun z(a: AtLevel0, b: Level0)\n";

  TEST_COMPILE(src.c_str());
  size_t work = undecided_work(type_of("a"), type_of("b"), false, &opt);
  ASSERT_GT(work, undecided_work(type_of("a"), type_of("b"), true, &opt));
  ASSERT_LT(work, 20000000u);
}

TEST_F(SubTypeTest, ChainThatIsTooDeepTakesNoLongRun)
{
  std::string args;
  std::string types = permuted_types(&args);
  std::string src = shift_types(false) + types +
    "interface Test2\n"
    "  fun y(c: Turn" + args + ", d: TurnI" + args + ")\n";

  TEST_COMPILE(src.c_str());

  size_t work = undecided_work(type_of("c"), type_of("d"), true, &opt);
  ASSERT_EQ(work, undecided_work(type_of("c"), type_of("d"), false, &opt));

  // Shift has a finite check, and that makes no difference for the next check.
  ASSERT_DECIDED(true, "a", "b");
  ASSERT_EQ(work, undecided_work(type_of("c"), type_of("d"), false, &opt));
}

TEST_F(SubTypeTest, ErrorOfAWrongMethodAfterMoreThanAThousandTypes)
{
  for(bool guarded : {false, true})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    std::string start;
    std::string src = many_types(&start, guarded) +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let b: Step = " + start + "\n";

    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_no_frame_contains(0, "recursion-divergence guard"));

    DO(check_frame_contains(0, "is not a subtype of Step ref"));
    ASSERT_LT(count_frames(errors_get_first(opt.check.errors)), 300u);
  }
}

TEST_F(SubTypeTest, CapabilityChangeOfAViewpointIsNoGrowth)
{
  // A step makes one of the arrows ephemeral or an alias, and the guard ignores
  // capabilities. After five steps, the types are the first ones again.
  for(const char* mark : {"^", "!"})
  {
    SCOPED_TRACE(mark);
    TearDown();
    SetUp();
    std::string src =
      "class C[A: #any*, B: #any*, C1: #any*, D: #any*, E: #any*]\n"
      "  fun rot(): C[B" + std::string(mark) + ", C1, D, E, A] => rot()\n"
      "interface I[A: #any*, B: #any*, C1: #any*, D: #any*, E: #any*]\n"
      "  fun rot(): I[B" + std::string(mark) + ", C1, D, E, A]\n"
      "interface Test\n"
      "  fun z[V: Con iso, T: Any #any](\n"
      "    c: C[V->T, V->T, V->T, V->T, V->T],\n"
      "    i: I[V->T, V->T, V->T, V->T, V->T])\n";

    TEST_COMPILE(src.c_str());
    ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
  }
}

TEST_F(SubTypeTest, AVeryLongChainOfTypeArgumentsHasAnAnswer)
{
  // With an alias in it, a type isn't compared by its name alone.
  std::string shorter = nested_type("C", 250, "Byte");
  std::string longer = nested_type("C", 350, "Byte");
  std::string src =
    "type Byte is U8\n"
    "class C[X]\n"
    "interface Test\n"
    "  fun z(a: " + shorter + ", b: " + nested_type("C", 250, "U8") + ",\n"
    "    c: " + longer + ", d: " + nested_type("C", 350, "U8") + ")\n";

  TEST_COMPILE(src.c_str());

  ASSERT_DECIDED(true, "a", "b");
  ASSERT_DECIDED(true, "c", "d");
}

// A type parameter that has to have a constructor needs that of each member of
// the union that it's compared with.
TEST_F(SubTypeTest, MemberWithAnotherConstructorDecidesAConstraint)
{
  const char* src =
    "class W[X]\n"
    "interface G1[X]\n"
    "  fun f(): G1[W[X]]\n"
    "interface G2[X]\n"
    "  fun f(): G2[W[X]]\n"
    "class K[X]\n"
    "  new create() => None\n"
    "class D\n"
    "  new create() => None\n"
    "interface New\n"
    "  new create()\n"
    "class C\n"
    "  fun h[A: New ref](): None => None\n"
    "interface I\n"
    "  fun h[A: (K[G1[U8]] ref | K[G2[U8]] ref | D ref)](): None\n"
    "interface J\n"
    "  fun h[A: (K[G1[U8]] ref | K[G2[U8]] ref)](): None\n"
    "interface Test\n"
    "  fun z(c: C, i: I, j: J)\n";

  TEST_COMPILE(src);

  ASSERT_DECIDED(false, "c", "i");
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("c"), type_of("j"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
}

TEST_F(SubTypeTest, AnswerForEachCapabilityOfThisIsKept)
{
  // Each method compares its result for each capability that `this` can have.
  // If the answers weren't kept, the check would compare the same types again
  // below each of the other methods, and go over its limit.
  const char* src =
    "interface T[A, B, C, D, E]\n"
    "  fun a(): T[this->B, A, C, D, E]\n"
    "  fun b(): T[A, this->C, B, D, E]\n"
    "  fun c(): T[A, B, this->D, C, E]\n"
    "  fun d(): T[A, B, C, this->E, D]\n"
    "  fun e(): T[E, B, C, D, this->A]\n"
    "class G[A, B, C, D, E]\n"
    "  fun a(): G[this->B, A, C, D, E] => a()\n"
    "  fun b(): G[A, this->C, B, D, E] => b()\n"
    "  fun c(): G[A, B, this->D, C, E] => c()\n"
    "  fun d(): G[A, B, C, this->E, D] => d()\n"
    "  fun e(): G[E, B, C, D, this->A] => e()\n"
    "class X\n"
    "interface Test\n"
    "  fun z(g: G[X, X, X, X, X], t: T[X, X, X, X, X])\n";

  TEST_COMPILE(src);

  size_t answers = subtype_finite_answers();
  ASSERT_TRUE(is_subtype(type_of("g"), type_of("t"), NULL, &opt));
  ASSERT_EQ(answers, subtype_finite_answers());
}

TEST_F(SubTypeTest, MismatchIsFoundAfterACheckGoesOverALimit)
{
  // The results of the methods grow, and comparing them goes over the limit on
  // the size of the types. HasAge isn't a HasName, and that comparison is only
  // one level deep, so it still has an answer.
  const char* src =
    "interface HasName\n"
    "  fun name(): String\n"
    "interface HasAge\n"
    "  fun age(): U8\n"
    "class List[A]\n"
    "interface Stream[A, K]\n"
    "  fun pairs(k: K): Stream[(this->A, this->A), HasName]\n"
    "  fun indexed(k: K): Stream[(U8, this->A), HasName]\n"
    "  fun chunks(k: K): Stream[List[this->A], HasName]\n"
    "class Pipe[A]\n"
    "  fun pairs(k: HasName): Pipe[(this->A, this->A)] => pairs(k)\n"
    "  fun indexed(k: HasName): Pipe[(U8, this->A)] => indexed(k)\n"
    "  fun chunks(k: HasName): Pipe[List[this->A]] => chunks(k)\n"
    "class X\n"
    "interface Test\n"
    "  fun z(p: Pipe[X], a: Stream[X, HasAge], n: Stream[X, HasName])\n";

  TEST_COMPILE(src);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("p"), type_of("a"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);

  // The first methods' parameters don't tell these two apart, so the check has
  // no answer. It shows that the limit applies here.
  ASSERT_FALSE(is_subtype_noting_guard(type_of("p"), type_of("n"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
}

TEST_F(SubTypeTest, WorkLimitStopsChecks)
{
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "class C\n"
    "  fun f(): C => f()\n"
    "interface Test\n"
    "  fun z(c: C, i: I)\n";

  TEST_COMPILE(src);

  // The limit inside doesn't give more work than the one around it.
  subtype_work_limit_t outer = subtype_limit_work(1);
  subtype_work_limit_t inner = subtype_limit_work(1000);
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("c"), type_of("i"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  ASSERT_TRUE(subtype_work_spent());
  ASSERT_TRUE(subtype_unlimit_work(inner));
  ASSERT_TRUE(subtype_unlimit_work(outer));

  // Nothing of the limit is left, and nothing counts anymore.
  ASSERT_FALSE(subtype_work_spent());
  size_t before = subtype_work_count();
  ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
  ASSERT_EQ(before, subtype_work_count());

  outer = subtype_limit_work(1000);
  ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
  ASSERT_FALSE(subtype_unlimit_work(outer));
}

TEST_F(SubTypeTest, GuardShadowingWorkLimitStopsAndPreservesCompletedYes)
{
  const char* src =
    "class C\n"
    "  fun ref mut_op() => None\n"
    "interface Mut\n"
    "  fun ref mut_op()\n"
    "interface val Empty\n"
    "interface val RecIf[E: Any #any]\n"
    "  fun box rec(): (RecIf[E] val | None)\n"
    "type RecDrop[E: Any #any, P: Any #any] is\n"
    "  (RecIf[(E | None)] val & Empty val)\n"
    "interface val Base\n"
    "  new val create()\n"
    "  fun box rec(): None\n"
    "interface I[Y: C #read, Z: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Y => C\n"
    "  fun f(): C val iftype A <: Z => recover val C end\n"
    "  fun f(): C box iftype A <: C box => C\n"
    "interface IControl[Y: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Y => C\n"
    "  fun f(): C box iftype A <: C box => C\n"
    "class K[Y: C #read, A: C #read]\n"
    "  fun f(): C box => C\n"
    "  fun f(): C ref iftype A <: Y => C\n"
    "  fun f(): C box iftype A <: C box => C\n"
    "interface IAlias[P: Base, Q: Base, A: Base]\n"
    "  fun f(): (U8 | String)\n"
    "  fun f(): U8 iftype A <: P\n"
    "  fun f(): String iftype A <: Q\n"
    "class KAlias[P: Base, A: Base]\n"
    "  fun f(): (U8 | String) => U8(0)\n"
    "  fun f(): U8 iftype A <: P => U8(1)\n"
    "interface Test\n"
    "  fun z[Z: C #read, Y: Z, A: C #read, ZB: Base, YB: ZB, AB: Base,\n"
    "    U: Any #any, M: (YB & RecDrop[M, U])](k: K[Y, A] box,\n"
    "    i: I[Y, Z, A] box, ic: IControl[Y, A] box,\n"
    "    ka: KAlias[M, AB] box, ia: IAlias[M, ZB, AB] box)\n"
    "class GSplit[Z: C #read, A: Any #any]\n"
    "  fun m(): U8 => 0\n"
    "  fun m(): U8 iftype A <: Z => 1\n"
    "  fun m(): U8 iftype A <: C ref and Z <: Mut ref => 2\n"
    "class GOr[A: Any #any]\n"
    "  fun m(): U8 => 0\n"
    "  fun m(): U8 iftype A <: U8 => 1\n"
    "  fun m(): U8 iftype A <: U16 => 2\n"
    "  fun m(): U8 iftype A <: U8 or A <: U16 => 3\n";

  TEST_COMPILE(src);

  // Warm up caches, then measure control work (without the covered spec) vs.
  // full work and cap the budget below full_work so exhaustion occurs inside
  // guard shadowing rather than at subtype entry.
  ASSERT_TRUE(is_subtype(type_of("k"), type_of("ic"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("k"), type_of("i"), NULL, &opt));

  size_t before = subtype_work_count();
  subtype_work_limit_t lim = subtype_limit_work(100000);
  bool ok = is_subtype(type_of("k"), type_of("ic"), NULL, &opt);
  size_t prefix_work = subtype_work_count() - before;
  bool spent = subtype_unlimit_work(lim);
  ASSERT_TRUE(ok);
  ASSERT_FALSE(spent);

  before = subtype_work_count();
  lim = subtype_limit_work(100000);
  ok = is_subtype(type_of("k"), type_of("i"), NULL, &opt);
  size_t full_work = subtype_work_count() - before;
  spent = subtype_unlimit_work(lim);
  ASSERT_TRUE(ok);
  ASSERT_FALSE(spent);
  ASSERT_GT(full_work, prefix_work);

  lim = subtype_limit_work((prefix_work + full_work) / 2);
  bool stopped = false;
  ok = is_subtype_noting_guard(type_of("k"), type_of("i"), &stopped, &opt);
  bool spent_now = subtype_work_spent();
  spent = subtype_unlimit_work(lim);
  ASSERT_FALSE(ok);
  ASSERT_TRUE(stopped);
  ASSERT_TRUE(spent_now);
  ASSERT_TRUE(spent);

  // Sweeping work budgets across guard_parts_cover_by_case setup with an
  // intersection alias that drops an unused type argument stops cleanly without
  // crashing. The type parameter bounds itself through the alias.
  ASSERT_TRUE(is_subtype(type_of("ka"), type_of("ia"), NULL, &opt));
  before = subtype_work_count();
  lim = subtype_limit_work(100000);
  ok = is_subtype(type_of("ka"), type_of("ia"), NULL, &opt);
  size_t alias_work = subtype_work_count() - before;
  spent = subtype_unlimit_work(lim);
  ASSERT_TRUE(ok);
  ASSERT_FALSE(spent);
  ASSERT_GT(alias_work, 1u);

  for(size_t budget = 1; budget < alias_work; budget++)
  {
    SCOPED_TRACE(budget);
    lim = subtype_limit_work(budget);
    stopped = false;
    ok = is_subtype_noting_guard(type_of("ka"), type_of("ia"), &stopped, &opt);
    spent_now = subtype_work_spent();
    spent = subtype_unlimit_work(lim);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
    ASSERT_TRUE(spent_now);
    ASSERT_TRUE(spent);
  }

  // Direct guard_set_shadows_3val on a capability-splitting pair exhausting
  // the work budget mid-search inside case_compare_each.
  ast_t* g_def = lookup_type("GSplit");
  ASSERT_NE((void*)NULL, g_def);
  ast_t* group = ast_get(g_def, stringtab(opt.strtab, "m"));
  ASSERT_NE((void*)NULL, group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(group));
  ast_t* spec1 = ast_childidx(group, 1);
  ast_t* spec2 = ast_childidx(group, 2);
  ast_t* e_guards[1] = {ast_childidx(spec1, 5)};
  ast_t* e_owners[1] = {spec1};
  ast_t* e_tps[1] = {ast_childidx(spec1, 2)};

  ASSERT_EQ(GUARD_REL_YES, guard_set_shadows_3val(e_guards, e_owners, e_tps, 1,
    ast_childidx(spec2, 5), spec2, ast_childidx(spec2, 2), NULL, NULL, &opt));

  before = subtype_work_count();
  lim = subtype_limit_work(100000);
  guard_rel_t rel = guard_set_shadows_3val(e_guards, e_owners, e_tps, 1,
    ast_childidx(spec2, 5), spec2, ast_childidx(spec2, 2), NULL, NULL, &opt);
  size_t case_work = subtype_work_count() - before;
  spent = subtype_unlimit_work(lim);
  ASSERT_EQ(GUARD_REL_YES, rel);
  ASSERT_FALSE(spent);
  ASSERT_GT(case_work, 1u);

  lim = subtype_limit_work(case_work / 2);
  size_t which = SIZE_MAX;
  bool together = true;
  rel = guard_set_shadows_3val(e_guards, e_owners, e_tps, 1,
    ast_childidx(spec2, 5), spec2, ast_childidx(spec2, 2), &which, &together,
    &opt);
  spent_now = subtype_work_spent();
  spent = subtype_unlimit_work(lim);
  ASSERT_EQ(GUARD_REL_INDETERMINATE, rel);
  ASSERT_EQ(0u, which);
  ASSERT_FALSE(together);
  ASSERT_TRUE(spent_now);
  ASSERT_TRUE(spent);

  // Exhausting the work budget at any point during the `together` refinement
  // loop preserves the completed GUARD_REL_YES result and `together == true`.
  ast_t* gor_def = lookup_type("GOr");
  ASSERT_NE((void*)NULL, gor_def);
  ast_t* gor_group = ast_get(gor_def, stringtab(opt.strtab, "m"));
  ASSERT_NE((void*)NULL, gor_group);
  ASSERT_EQ(TK_METHODGROUP, ast_id(gor_group));
  ast_t* os1 = ast_childidx(gor_group, 1);
  ast_t* os2 = ast_childidx(gor_group, 2);
  ast_t* os3 = ast_childidx(gor_group, 3);
  ast_t* o_guards[2] = {ast_childidx(os1, 5), ast_childidx(os2, 5)};
  ast_t* o_owners[2] = {os1, os2};
  ast_t* o_tps[2] = {ast_childidx(os1, 2), ast_childidx(os2, 2)};

  before = subtype_work_count();
  lim = subtype_limit_work(10000);
  rel = guard_set_shadows_3val(o_guards, o_owners, o_tps, 2,
    ast_childidx(os3, 5), os3, ast_childidx(os3, 2), NULL, NULL, &opt);
  size_t main_work = subtype_work_count() - before;
  spent = subtype_unlimit_work(lim);
  ASSERT_EQ(GUARD_REL_YES, rel);
  ASSERT_FALSE(spent);
  ASSERT_GT(main_work, 0u);

  before = subtype_work_count();
  together = false;
  lim = subtype_limit_work(10000);
  rel = guard_set_shadows_3val(o_guards, o_owners, o_tps, 2,
    ast_childidx(os3, 5), os3, ast_childidx(os3, 2), NULL, &together, &opt);
  size_t full_together_work = subtype_work_count() - before;
  spent = subtype_unlimit_work(lim);
  ASSERT_EQ(GUARD_REL_YES, rel);
  ASSERT_TRUE(together);
  ASSERT_FALSE(spent);
  ASSERT_GT(full_together_work, main_work);

  for(size_t budget = main_work + 1; budget <= full_together_work; budget++)
  {
    SCOPED_TRACE(budget);
    together = false;
    lim = subtype_limit_work(budget);
    rel = guard_set_shadows_3val(o_guards, o_owners, o_tps, 2,
      ast_childidx(os3, 5), os3, ast_childidx(os3, 2), NULL, &together, &opt);
    spent_now = subtype_work_spent();
    spent = subtype_unlimit_work(lim);
    ASSERT_TRUE(spent_now);
    ASSERT_TRUE(spent);
    ASSERT_EQ(GUARD_REL_YES, rel);
    ASSERT_TRUE(together);
  }
}

TEST_F(SubTypeTest, WorkLimitDoesNotStopIsolatedChecks)
{
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "class C\n"
    "  fun f(): C => f()\n"
    "interface Test\n"
    "  fun z(c: C, i: I)\n";

  TEST_COMPILE(src);

  subtype_work_limit_t outer = subtype_limit_work(1);
  subtype_isolated_state_t saved = subtype_isolate_begin();
  bool in_isolation = is_subtype(type_of("c"), type_of("i"), NULL, &opt);
  subtype_isolate_end(saved);
  bool after = is_subtype(type_of("c"), type_of("i"), NULL, &opt);

  ASSERT_TRUE(subtype_unlimit_work(outer));
  ASSERT_TRUE(in_isolation);
  ASSERT_FALSE(after);
}

TEST_F(SubTypeTest, AnswerOfCheckThatRunsOutOfWorkIsNotKept)
{
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "class C\n"
    "  fun f(): C => f()\n"
    "interface Test\n"
    "  fun z(c: C, i: I)\n";

  TEST_COMPILE(src);

  subtype_kept_start(0);
  subtype_work_limit_t outer = subtype_limit_work(1);
  bool limited = is_subtype(type_of("c"), type_of("i"), NULL, &opt);
  bool spent = subtype_unlimit_work(outer);
  bool ok = is_subtype(type_of("c"), type_of("i"), NULL, &opt);
  subtype_kept_stop();

  ASSERT_FALSE(limited);
  ASSERT_TRUE(spent);
  ASSERT_TRUE(ok);
}

TEST_F(SubTypeTest, KeptAnswerSaysWhetherTheCheckHadALimit)
{
  // Without a limit on its work, the check has an answer from a finite check or
  // a long run. It doesn't matter which check comes first.
  for(bool guarded : {false, true})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    TEST_COMPILE(shift_types(guarded).c_str());

    for(bool limited_first : {true, false})
    {
      SCOPED_TRACE(limited_first);
      subtype_kept_start(0);

      for(bool limited : {limited_first, !limited_first})
      {
        subtype_work_limit_t outer = {0, false};

        if(limited)
          outer = subtype_limit_work(100000000);

        bool ok = is_subtype(type_of("a"), type_of("b"), NULL, &opt);
        EXPECT_EQ(!limited, ok);

        if(limited)
          EXPECT_FALSE(subtype_unlimit_work(outer));
      }

      subtype_kept_stop();
    }
  }
}

TEST_F(SubTypeTest, KeptAnswersAreTheSameAnswers)
{
  // The answer of each check is kept between the start and the stop, so the
  // second round looks them up. Some checks differ only in a capability, in
  // the check kind, or in the order of the types, and have different answers.
  const char* src =
    "interface I[A]\n"
    "  fun next(): I[A]\n"
    "  fun get(): this->A\n"
    "class C[A]\n"
    "  fun next(): C[A] => next()\n"
    "  fun get(): this->A => get()\n"
    "interface Grow[A]\n"
    "  fun grow(): Grow[C[A]]\n"
    "class G[A]\n"
    "  fun grow(): G[C[A]] => grow()\n"
    "class X\n"
    "class Y\n"
    "interface Test\n"
    "  fun z(cref: C[X] ref, cbox: C[X] box, ctag: C[X] tag,\n"
    "    iref: I[X] ref, ibox: I[X] box, iy: I[Y] ref,\n"
    "    grow: Grow[X], g: G[X])\n";

  TEST_COMPILE(src);

  subtype_kept_start(0);
  bool ok[2][8];
  bool stopped[2] = {false, false};
  size_t work[2];

  for(size_t i = 0; i < 2; i++)
  {
    subtype_count_work(true);
    size_t before = subtype_work_count();
    ok[i][0] = is_subtype(type_of("cref"), type_of("iref"), NULL, &opt);
    ok[i][1] = is_subtype(type_of("cbox"), type_of("iref"), NULL, &opt);
    ok[i][2] = is_subtype(type_of("cbox"), type_of("ibox"), NULL, &opt);
    ok[i][3] = is_subtype(type_of("ctag"), type_of("ibox"), NULL, &opt);
    ok[i][4] = is_subtype_ignore_cap(type_of("ctag"), type_of("ibox"), NULL,
      &opt);
    ok[i][5] = is_subtype(type_of("cref"), type_of("iy"), NULL, &opt);
    ok[i][6] = is_subtype(type_of("iref"), type_of("cref"), NULL, &opt);
    ok[i][7] = is_subtype_noting_guard(type_of("g"), type_of("grow"),
      &stopped[i], &opt);
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
  }

  subtype_kept_stop();

  for(size_t i = 0; i < 2; i++)
  {
    ASSERT_TRUE(ok[i][0]);
    ASSERT_FALSE(ok[i][1]);
    ASSERT_TRUE(ok[i][2]);
    ASSERT_FALSE(ok[i][3]);
    ASSERT_TRUE(ok[i][4]);
    ASSERT_FALSE(ok[i][5]);
    ASSERT_FALSE(ok[i][6]);
    ASSERT_FALSE(ok[i][7]);
    ASSERT_TRUE(stopped[i]);
  }

  ASSERT_LT(work[1] * 5, work[0]);
}

TEST_F(SubTypeTest, OnlyAnswersOfLongChecksAreKept)
{
  // `c` is a subtype of `i` after a few steps, and `l` is one of `i` after many
  // more.
  std::string src =
    "interface I\n"
    "  fun next(): I\n"
    "class C\n"
    "  fun next(): C => next()\n"
    "interface Test\n"
    "  fun z(c: C, i: I, l: L0)\n";

  for(int n = 0; n < 20; n++)
  {
    std::string next = (n < 19) ? ("L" + std::to_string(n + 1)) : "C";
    src += "class L" + std::to_string(n) + "\n"
      "  fun next(): " + next + " => next()\n";
  }

  TEST_COMPILE(src.c_str());

  subtype_kept_start(8);
  size_t work[2][2];

  for(size_t i = 0; i < 2; i++)
  {
    subtype_count_work(true);
    size_t before = subtype_work_count();
    EXPECT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
    size_t between = subtype_work_count();
    EXPECT_TRUE(is_subtype(type_of("l"), type_of("i"), NULL, &opt));
    work[i][0] = between - before;
    work[i][1] = subtype_work_count() - between;
    subtype_count_work(false);
  }

  subtype_kept_stop();

  EXPECT_GT(work[0][0], (size_t)0);
  EXPECT_EQ(work[0][0], work[1][0]);
  EXPECT_GT(work[0][1], (size_t)0);
  EXPECT_EQ((size_t)0, work[1][1]);
}

TEST_F(SubTypeTest, KeptAnswerSaysWhyItStopped)
{
  // The types of `grow` never stop growing. Whether the guard of Guarded holds
  // depends on that check, and that is another kind of stop.
  const char* src =
    "class Wrap[A]\n"
    "interface Grow[A]\n"
    "  fun grow(): Grow[Wrap[A]]\n"
    "class G[A]\n"
    "  fun grow(): G[Wrap[A]] => grow()\n"
    "class X\n"
    "interface HasF\n"
    "  fun f(): X\n"
    "class Guarded[A]\n"
    "  fun f(): X => f()\n"
    "  fun f(): G[X] iftype A <: Grow[X] => G[X]\n"
    "interface Test\n"
    "  fun z(g: G[X], grow: Grow[X], guarded: Guarded[G[X]], hasf: HasF)\n";

  TEST_COMPILE(src);

  subtype_kept_start(0);

  for(size_t i = 0; i < 2; i++)
  {
    SCOPED_TRACE(i);
    bool expansive = false;
    bool other = false;
    EXPECT_FALSE(is_subtype_noting_stops(type_of("g"), type_of("grow"),
      &expansive, &other, &opt));
    EXPECT_TRUE(expansive);
    EXPECT_FALSE(other);

    expansive = false;
    other = false;
    EXPECT_FALSE(is_subtype_noting_stops(type_of("guarded"), type_of("hasf"),
      &expansive, &other, &opt));
    EXPECT_FALSE(expansive);
    EXPECT_TRUE(other);
  }

  subtype_kept_stop();
}

TEST_F(SubTypeTest, ShortCheckAndFullCheckKeepTheirOwnAnswers)
{
  // The type arguments are back in the first order after five steps. The short
  // check stops before that.
  const char* src =
    "interface I[A, B, C, D, E]\n"
    "  fun turn(): I[B, C, D, E, A]\n"
    "interface J[A, B, C, D, E]\n"
    "  fun turn(): J[B, C, D, E, A]\n"
    "class P1\n"
    "class P2\n"
    "class P3\n"
    "class P4\n"
    "class P5\n"
    "interface Test\n"
    "  fun z(i: I[P1, P2, P3, P4, P5], j: J[P1, P2, P3, P4, P5])\n";

  TEST_COMPILE(src);

  subtype_kept_start(0);
  bool short_before = is_eqtype_short(type_of("i"), type_of("j"), &opt);
  bool full = is_eqtype(type_of("i"), type_of("j"), NULL, &opt);
  bool short_after = is_eqtype_short(type_of("i"), type_of("j"), &opt);
  subtype_kept_stop();

  ASSERT_FALSE(short_before);
  ASSERT_TRUE(full);
  ASSERT_FALSE(short_after);
}

TEST_F(SubTypeTest, CheckWithoutAnAnswerDoesntTakeExponentiallyLong)
{
  // The types of `grow` never stop growing, and a check that compares all of
  // the methods at each step takes minutes.
  const char* src =
    "interface T[A, B]\n"
    "  fun view(): T[this->B, T[A, A]]\n"
    "  fun use_it[Z: K[T[A, A]]](x: Z): None\n"
    "  fun ref grow(): T[A, T[B, A]]\n"
    "class G[A, B]\n"
    "  fun view(): G[this->B, G[A, A]] => view()\n"
    "  fun use_it[Z: K[T[A, A]]](x: Z): None => None\n"
    "  fun ref grow(): G[A, G[B, A]] => grow()\n"
    "class K[A]\n"
    "class X\n"
    "interface Test\n"
    "  fun z(g: G[X, U8], t: T[X, U8])\n";

  TEST_COMPILE(src);

  subtype_count_work(true);
  size_t before = subtype_work_count();
  bool stopped = false;
  bool ok = is_subtype_noting_guard(type_of("g"), type_of("t"), &stopped, &opt);
  size_t work = subtype_work_count() - before;
  subtype_count_work(false);

  ASSERT_FALSE(ok);
  ASSERT_TRUE(stopped);
  ASSERT_LT(work, 20000000u);
}

TEST_F(SubTypeTest, CheckOverALimitDoesntTakeExponentiallyLong)
{
  // Each level gets to the next one in two ways, through the result of its
  // method and through the parameter. The last level has no answer, because the
  // types of `grow` never stop growing.
  const size_t levels = 16;
  std::string src =
    "class Wrap[A]\n"
    "interface Grows[A]\n"
    "  fun grow(): Grows[Wrap[A]]\n"
    "class Grower[A]\n"
    "  fun grow(): Grower[Wrap[A]] => grow()\n";

  for(size_t i = 0; i <= levels; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string next_i = (i == levels) ? "Grows[U8]" : ("Level" + next);
    std::string next_c = (i == levels) ? "Grower[U8]" : ("AtLevel" + next);

    src += "interface TakesI" + n + "\n"
      "  fun give" + n + "(): " + next_i + "\n"
      "interface TakesC" + n + "\n"
      "  fun give" + n + "(): " + next_c + "\n"
      "interface Level" + n + "\n"
      "  fun level" + n + "(p: TakesC" + n + "): " + next_i + "\n"
      "class AtLevel" + n + "\n"
      "  fun level" + n + "(p: TakesI" + n + "): " + next_c +
        " => level" + n + "(p)\n";
  }

  src += "interface Test\n"
    "  fun z(c: AtLevel0, i: Level0)\n";

  TEST_COMPILE(src.c_str());

  subtype_count_work(true);
  size_t before = subtype_work_count();
  bool stopped = false;
  bool ok = is_subtype_noting_guard(type_of("c"), type_of("i"), &stopped, &opt);
  size_t work = subtype_work_count() - before;
  subtype_count_work(false);

  ASSERT_FALSE(ok);
  ASSERT_TRUE(stopped);
  ASSERT_LT(work, 2000000u);
}

TEST_F(SubTypeTest, TypeArgumentSeenThroughThisIsOneStep)
{
  // The methods of C reorder the type arguments in more than 1,000 ways, so the
  // check of a runs a second time, and that stops inside four others with the
  // same definitions. It uses C's provides list. The four levels of CSrc are
  // few enough, because the capabilities of `this` at a level aren't more
  // levels.
  const char* src =
    "primitive P0\n"
    "primitive P1\n"
    "primitive P2\n"
    "interface IEnd\n"
    "  fun name(): String\n"
    "class CEnd\n"
    "  fun name(): String => name()\n"
    "interface Src[A]\n"
    "  fun get[B: Any val](): Mid[B, this->A]\n"
    "class CSrc[A]\n"
    "  fun get[B: Any val](): CMid[B, this->A] => get[B]()\n"
    "interface Mid[B: Any val, A]\n"
    "  fun peek(): (A | None)\n"
    "  fun name(): String\n"
    "class CMid[B: Any val, A]\n"
    "  fun peek(): (A | None) => None\n"
    "  fun name(): String => name()\n"
    "class C[A, B, C1, D, E] is I[A, B, C1, D, E]\n"
    "  fun g0(): String iftype A <: P0 => \"s\"\n"
    "  fun g0(): String => \"d\"\n"
    "  fun m0(): C[C1, E, A, B, D] => m0()\n"
    "  fun m1(): C[A, C1, E, C1, C1] => m1()\n"
    "  fun m2(): C[B, A, C1, D, E] => m2()\n"
    "interface I[A, B, C1, D, E]\n"
    "  fun m0(): I[C1, E, A, B, D]\n"
    "  fun m1(): I[A, C1, E, C1, C1]\n"
    "  fun g0(): String\n"
    "  fun m2(): I[B, A, C1, D, E]\n"
    "class Both\n"
    "  fun a(): C[String, P1, P0, P2, U8] => a()\n"
    "  fun b(): CSrc[CSrc[CSrc[CSrc[CEnd]]]] => b()\n"
    "interface BothI\n"
    "  fun a(): I[String, P1, P0, P2, U8]\n"
    "  fun b(): Src[Src[Src[Src[IEnd]]]]\n"
    "interface Test\n"
    "  fun z(c: Both, i: BothI)\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
}

TEST_F(SubTypeTest, DefiniteNoForOneLowerBoundWinsOverAnotherWithoutAnAnswer)
{
  // The parameter of `a` has to fit both types that A can be. Whether it fits
  // K[G2[U8]] has no answer, and it doesn't fit D.
  for(const char* bound :
    {"(K[G2[U8]] ref | D ref)", "(D ref | K[G2[U8]] ref)"})
  {
    SCOPED_TRACE(bound);
    TearDown();
    SetUp();
    std::string src =
      "class W[X]\n"
      "interface G1[X]\n"
      "  fun f(): G1[W[X]]\n"
      "interface G2[X]\n"
      "  fun f(): G2[W[X]]\n"
      "class K[X]\n"
      "class D\n"
      "interface I\n"
      "  fun h[A: " + std::string(bound) + "](a: {(A)}): None\n"
      "class C\n"
      "  fun h[A: " + std::string(bound) + "](a: {(K[G1[U8]] ref)}): None =>\n"
      "    None\n"
      "interface Test\n"
      "  fun z(c: C, i: I)\n";

    TEST_COMPILE(src.c_str());

    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(type_of("c"), type_of("i"), &stopped,
      &opt));
    ASSERT_FALSE(stopped);
  }
}

TEST_F(SubTypeTest, DefiniteNoInASignatureWinsOverAPartWithoutAnAnswer)
{
  // The results of f grow at each step, so they have no answer.
  struct { const char* sub; const char* super; bool decided; } cases[] =
  {
    {"  fun f(x: U8): X[Array[B]]\n", "  fun f(x: U8): IX\n", false},
    {"  fun f(x: U8): X[Array[B]]\n", "  fun f(x: String): IX\n", true},
    {"  fun f(x: U8): X[Array[B]] ?\n", "  fun f(x: U8): IX\n", true},
    {"  fun f[C: U8](x: U8): X[Array[B]]\n",
      "  fun f[C: U8](x: U8): IX\n", false},
    {"  fun f[C: U8](x: U8): X[Array[B]]\n",
      "  fun f[C: String](x: U8): IX\n", true},
    // The other way around, a parameter has no answer.
    {"  fun f(y: IX, x: U8): X[B]\n",
      "  fun f(y: X[U8], x: String): IX\n", true}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.sub) + c.super);
    TearDown();
    SetUp();
    std::string src =
      "interface X[B]\n" + std::string(c.sub) +
      "interface IX\n" + c.super +
      "interface Test\n"
      "  fun z(x1: X[U8], ix: IX)\n";

    TEST_COMPILE(src.c_str());

    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(type_of("x1"), type_of("ix"),
      &stopped, &opt));
    ASSERT_EQ(!c.decided, stopped);
  }
}

TEST_F(SubTypeTest, DefiniteCapabilityFailureWinsOverAPartWithoutAnAnswer)
{
  // Whether a Grow[U8] is a Loop has no answer. The capabilities do.
  struct { const char* sub; const char* super; bool decided; } cases[] =
  {
    {"box->Grow[U8]", "Loop box", false},
    {"box->Grow[U8]", "Loop ref", true},
    {"this->Grow[U8]", "Loop ref", true},
    {"Grow[U8] iso^", "this->Loop", false},
    {"Grow[U8] box", "this->Loop", true},
    {"this->Grow[U8]", "this->Loop", false},
    {"this->Grow[U8]", "this->Loop iso", true},
    {"this->Grow[U8]", "T", true},
    {"T", "this->Grow[Array[U8]] iso", true},
    {"E[Grow[U8]] ref", "E[Loop] ref", false},
    {"E[Grow[U8]] box", "E[Loop] ref", true},
    {"E[Grow[U8]] ref", "Tr[Loop] ref", false},
    {"E[Grow[U8]] box", "Tr[Loop] ref", true},
    {"Tr[Grow[U8]] ref", "Tr[Loop] ref", false},
    {"Tr[Grow[U8]] box", "Tr[Loop] ref", true},
    // Two bare lambda types need the same parameter types.
    {"@{(U8): Grow[U8]}", "@{(U8): Loop}", false},
    {"@{((U8 | U16)): Grow[U8]}", "@{(U8): Loop}", true}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.sub) + ", " + c.super);
    TearDown();
    SetUp();
    std::string src =
      "interface Grow[X]\n"
      "  fun f(): Grow[Array[X]]\n"
      "interface Loop\n"
      "  fun f(): Loop\n"
      "trait Tr[X]\n"
      "class E[X] is Tr[X]\n"
      "interface Test\n"
      "  fun z[T: Grow[U16] #read](x1: " + std::string(c.sub) + ", x2: " +
        c.super + ")\n";

    TEST_COMPILE(src.c_str());

    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(type_of("x1"), type_of("x2"),
      &stopped, &opt));
    ASSERT_EQ(!c.decided, stopped);
  }
}

TEST_F(SubTypeTest, DefiniteNoForOneThisWinsOverAnotherWithoutAnAnswer)
{
  // When `this` is ref, g has no answer and h is a subtype. When it's val, h
  // definitely isn't one.
  const char* src =
    "class E\n"
    "interface X[A: Any #read, B]\n"
    "  fun g(): X[A, Array[B]]\n"
    "  fun ref h(): A\n"
    "interface IX[A: Any #read, B]\n"
    "  fun g(): IX[A, Array[Array[B]]]\n"
    "  fun ref h(): E ref\n"
    "interface C[A: Any #read]\n"
    "  fun f(): X[this->A, U8]\n"
    "interface I[A: Any #read]\n"
    "  fun f(): IX[this->A, U8]\n"
    "interface Test\n"
    "  fun z(r: X[E ref, U8], ir: IX[E ref, U8], c: C[E ref], i: I[E ref])\n";

  TEST_COMPILE(src);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("r"), type_of("ir"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  ASSERT_FALSE(is_subtype_noting_guard(type_of("c"), type_of("i"), &stopped,
    &opt));
  ASSERT_FALSE(stopped);
}

TEST_F(SubTypeTest, LevelsOfARecursiveAliasDontCountAsGrowth)
{
  // The levels of Four and Five have different sizes, and a check of the two
  // goes through every pair of levels.
  const char* src =
    "class val A\n"
    "class val B[X]\n"
    "type Four is (A | B[(A | B[(A | B[(A | B[Four])])])])\n"
    "type Five is (A | B[(A | B[(A | B[(A | B[(A | B[Five])])])])])\n"
    "interface Test\n"
    "  fun z(four: Four, five: Five)\n";

  TEST_COMPILE(src);
  ASSERT_DECIDED(true, "four", "five");
  ASSERT_DECIDED(true, "five", "four");
}

TEST_F(SubTypeTest, LevelsOfARecursiveAliasDontCountAsGrowthFromAnyLevel)
{
  // The check starts in the middle of both aliases, so the types get larger
  // than all of the earlier ones each time that it's back at the outermost
  // level of one of them.
  std::string seven = "Seven";
  std::string eight = "Eight";

  for(int i = 0; i < 8; i++)
  {
    seven = (i < 7) ? "(A | B[" + seven + "])" : seven;
    eight = "(A | B[" + eight + "])";
  }

  std::string src =
    "class val A\n"
    "class val B[X]\n"
    "type Seven is " + seven + "\n"
    "type Eight is " + eight + "\n"
    "interface Test\n"
    "  fun z(a: (A | B[Seven]),\n"
    "    b: (A | B[(A | B[(A | B[(A | B[(A | B[Eight])])])])]))\n";

  TEST_COMPILE(src.c_str());
  ASSERT_DECIDED(true, "a", "b");
  ASSERT_DECIDED(true, "b", "a");
}

TEST_F(SubTypeTest, ChecksAfterAStopCountOnceEach)
{
  // The result has no answer, so the check goes on to find out if a parameter
  // definitely fails. Comparing Fast with Slow goes through 140 pairs, and
  // there are four of those before the last parameter, which fails. Together
  // that's less than SUBTYPE_EXTRA_CHECKS.
  const char* params = "[A, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P]";
  const char* moved = "[B, C, D, A, F, G, H, I, E, K, L, M, N, O, P, J]";
  const char* args = "[U16, U8, U8, U8, U16, U8, U8, U8, U8, U16, U8, U8, U8, "
    "U8, U8, U8]";
  std::string src =
    "class W[X]\n"
    "class No\n"
    "interface Loop\n"
    "  fun f(): Loop\n"
    "class Grow[X]\n"
    "  fun f(): Grow[W[X]] => f()\n"
    "interface HasQ\n"
    "  fun q(): U8\n";
  std::string step;
  std::string root;

  for(int i = 0; i < 4; i++)
  {
    std::string n = std::to_string(i);
    src += "interface Slow" + n + params + "\n"
      "  fun c" + n + "(): Slow" + n + moved + "\n"
      "class Fast" + n + params + "\n"
      "  fun c" + n + "(): Fast" + n + moved + " => c" + n + "()\n";
    step += "p" + n + ": Fast" + n + args + ", ";
    root += "p" + n + ": Slow" + n + args + ", ";
  }

  src +=
    "interface Step\n"
    "  fun m(" + step + "last: No): Loop\n"
    "class Root\n"
    "  fun m(" + root + "last: HasQ): Grow[U8] => m(" +
      "p0, p1, p2, p3, last)\n"
    "interface Test\n"
    "  fun z(r: Root, s: Step)\n";

  TEST_COMPILE(src.c_str());
  ASSERT_DECIDED(false, "r", "s");
}

TEST_F(SubTypeTest, GrowingArgumentOfARecursiveAliasHasNoAnswer)
{
  const char* src =
    "class val A\n"
    "class val B[X]\n"
    "class val W[X]\n"
    "type R[X] is (A | X | B[(A | B[R[X]])])\n"
    "interface M1[X]\n"
    "  fun f(): M1[R[W[X]]]\n"
    "interface M2[X]\n"
    "  fun f(): M2[R[W[X]]]\n"
    "interface Test\n"
    "  fun z(a: M1[U8], b: M2[U8])\n";

  TEST_COMPILE(src);

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("b"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
}

TEST_F(SubTypeTest, PairInBothOrdersCountsOnceForTheGuard)
{
  // The methods of C reorder the type arguments in more than 1,000 ways, so the
  // check of a runs a second time, and that stops inside four others with the
  // same definitions. It uses C's provides list. g's parameter is compared the
  // other way around, and that is the same pair of types. After three steps,
  // next's results don't depend on T's type arguments any more.
  const char* g = "  fun g(x: T[A, B, C1]): None\n";
  const char* next = "  fun next[D: Any val](d: D): T[D, A, B]\n";

  for(bool swap : {false, true})
  {
    SCOPED_TRACE(swap);
    TearDown();
    SetUp();
    std::string src =
      "primitive P0\n"
      "primitive P1\n"
      "primitive P2\n"
      "class C[A, B, C1, D, E] is I[A, B, C1, D, E]\n"
      "  fun g0(): String iftype A <: P0 => \"s\"\n"
      "  fun g0(): String => \"d\"\n"
      "  fun m0(): C[C1, E, A, B, D] => m0()\n"
      "  fun m1(): C[A, C1, E, C1, C1] => m1()\n"
      "  fun m2(): C[B, A, C1, D, E] => m2()\n"
      "interface I[A, B, C1, D, E]\n"
      "  fun m0(): I[C1, E, A, B, D]\n"
      "  fun m1(): I[A, C1, E, C1, C1]\n"
      "  fun g0(): String\n"
      "  fun m2(): I[B, A, C1, D, E]\n"
      "interface T[A, B, C1]\n" + std::string(swap ? next : g) +
        (swap ? g : next) +
      "class Both\n"
      "  fun a(): C[String, P1, P0, P2, U8] => a()\n"
      "  fun b(): T[U8, U8, U8] => b()\n"
      "interface BothI\n"
      "  fun a(): I[String, P1, P0, P2, U8]\n"
      "  fun b(): T[U16, U16, U16]\n"
      "interface Test\n"
      "  fun z(c: Both, i: BothI)\n";

    TEST_COMPILE(src.c_str());
    ASSERT_TRUE(is_subtype(type_of("c"), type_of("i"), NULL, &opt));
  }
}

static size_t full_comparisons;

static bool count_full_comparison(ast_t*, ast_t*, ast_t*, ast_t*, int)
{
  full_comparisons++;
  return false;
}

TEST_F(SubTypeTest, AssumptionsWithOtherCapabilitiesInsideAreNotCompared)
{
  // Types in the same row differ at most in capabilities, in the order of
  // members, and in which type parameter they name.
  const std::vector<std::vector<const char*>> rows =
  {
    {"G[G[C ref]]", "G[G[C val]]", "G[G[C ref]] val"},
    {"G[C iso]", "G[C iso^]"},
    {"G[(C ref | D val)]", "G[(D val | C ref)]", "G[(C val | D ref)]",
      "G[(C val | D val)]"},
    {"G[(E ref & F ref)]", "G[(F ref & E ref)]", "G[(E val & F val)]"},
    {"G[(C ref, D val)]", "G[(C val, D ref)]"},
    {"G[L[C ref] ref]", "G[L[C val] ref]", "G[L[C ref] val]"},
    {"G[X]", "G[Y]", "G[W]"},
    {"G[(X | C ref)]", "G[(Y | C ref)]", "G[(W | C ref)]"},
    {"G[P->C ref]", "G[P->C box]", "G[Q->C ref]"},
    {"G[P->G[C ref]]", "G[P->G[C val]]"}
  };

  std::string src =
    "class C\n"
    "class D\n"
    "interface E\n"
    "  fun e(): None\n"
    "interface F\n"
    "  fun f(): None\n"
    "class G[A: Any #any*]\n"
    "type L[A: Any #any*] is (A | G[L[A]])\n"
    "interface Test\n"
    "  fun z[X: D val, Y: D val, W: D ref, P: D #read, Q: D #read](\n";

  for(size_t row = 0; row < rows.size(); row++)
  {
    for(size_t i = 0; i < rows[row].size(); i++)
    {
      src += "    t" + std::to_string(row) + "_" + std::to_string(i) + ": " +
        rows[row][i] + ",\n";
    }
  }

  src += "    last: None)\n";
  TEST_COMPILE(src.c_str());

  // Enters (a, b) after the assumption (stored_a, stored_b). Returns whether
  // the assumption answers it.
  auto answers = [](ast_t* a, ast_t* b, ast_t* stored_a, ast_t* stored_b)
  {
    full_comparisons = 0;
    EXPECT_EQ(-1, type_assume_enter_tagged(TYPE_ASSUME_SUBTYPE, stored_a,
      stored_b, 0, count_full_comparison, false, 0, 0, NULL));
    int found = type_assume_enter_tagged(TYPE_ASSUME_SUBTYPE, a, b, 0,
      count_full_comparison, false, 0, 0, NULL);

    if(found == -1)
      type_assume_leave(TYPE_ASSUME_SUBTYPE);

    type_assume_leave(TYPE_ASSUME_SUBTYPE);
    return found == 0;
  };

  typedef std::vector<std::pair<std::string, std::string>> pairs_t;
  auto has = [](const pairs_t& pairs, const char* a, const char* b)
  {
    for(auto& pair : pairs)
    {
      if(((pair.first == a) && (pair.second == b)) ||
        ((pair.first == b) && (pair.second == a)))
        return true;
    }

    return false;
  };

  const pairs_t same =
  {
    {"G[(C ref | D val)]", "G[(D val | C ref)]"},
    {"G[(E ref & F ref)]", "G[(F ref & E ref)]"}
  };

  // These differ only in the capability of the type itself, or in which type
  // parameter they name. An assumption about one can answer for the other.
  const pairs_t compared =
  {
    {"G[G[C ref]]", "G[G[C ref]] val"},
    {"G[X]", "G[Y]"},
    {"G[(X | C ref)]", "G[(Y | C ref)]"},
    {"G[P->C ref]", "G[Q->C ref]"}
  };

  for(size_t row = 0; row < rows.size(); row++)
  {
    for(size_t i = 0; i < rows[row].size(); i++)
    {
      for(size_t j = 0; j < rows[row].size(); j++)
      {
        const char* a_type = rows[row][i];
        const char* b_type = rows[row][j];
        SCOPED_TRACE(std::string(a_type) + ", " + b_type);
        std::string prefix = "t" + std::to_string(row) + "_";
        ast_t* a = type_of((prefix + std::to_string(i)).c_str());
        ast_t* b = type_of((prefix + std::to_string(j)).c_str());
        bool expected = (i == j) || has(same, a_type, b_type);
        size_t count = has(compared, a_type, b_type) ? 1 : 0;

        ASSERT_EQ(expected, type_assume_same(a, b, true));

        if(expected)
        {
          ASSERT_EQ(type_assume_hash_caps(a), type_assume_hash_caps(b));
        }

        ASSERT_EQ(expected, answers(a, a, b, a));
        ASSERT_EQ(count, full_comparisons);
        ASSERT_EQ(expected, answers(a, a, a, b));
        ASSERT_EQ(count, full_comparisons);
      }
    }
  }

  // A repeated member doesn't make another type.
  ast_t* once = type_of("t2_0");
  ast_t* twice = ast_dup(once);
  ast_t* members = ast_child(ast_childidx(twice, 2));
  ast_append(members, ast_child(members));
  ASSERT_TRUE(type_assume_same(once, twice, true));
  ASSERT_EQ(type_assume_hash_caps(once), type_assume_hash_caps(twice));
  ASSERT_TRUE(answers(once, once, twice, twice));
  ast_free_unattached(twice);
}

TEST_F(SubTypeTest, CheckThatTakesTooLongKeepsItsOtherAnswers)
{
  // The five methods of K and R reorder six type arguments, which makes the
  // check too deep. K is a subtype of the union through Zt, so X is one of Y if
  // the check of b has an answer.
  std::string src =
    std::string(TWO_GUARD_TYPE) +
    "trait Zt\n"
    "interface R[A, B, C, D, E, F]\n" + TWO_GUARD_IN_INTERFACE +
    "  fun m0(): R[B, A, C, D, E, F]\n"
    "  fun m1(): R[A, C, B, D, E, F]\n"
    "  fun m2(): R[A, B, D, C, E, F]\n"
    "  fun m3(): R[A, B, C, E, D, F]\n"
    "  fun m4(): R[A, B, C, D, F, E]\n"
    "class K[A, B, C, D, E, F] is Zt\n" + TWO_GUARD_IN_CLASS +
    "  fun m0(): K[B, A, C, D, E, F] => m0()\n"
    "  fun m1(): K[A, C, B, D, E, F] => m1()\n"
    "  fun m2(): K[A, B, D, C, E, F] => m2()\n"
    "  fun m3(): K[A, B, C, E, D, F] => m3()\n"
    "  fun m4(): K[A, B, C, D, F, E] => m4()\n"
    "interface T[A, B, C, D]\n"
    "  fun g(t: T[A, B, C, D]): None\n"
    "  fun next(): T[None, A, B, C]\n"
    "interface Y\n"
    "  fun a(): (R[I8, I16, I32, I64, I128, ILong] | Zt)\n"
    "  fun b(): T[U16, U16, U16, U16]\n"
    "interface X\n"
    "  fun a(): K[U8, U16, U32, U64, U128, ULong]\n"
    "  fun b(): T[U8, U8, U8, U8]\n"
    "interface Test\n"
    "  fun z(x: X, y: Y, c: K[U8, U16, U32, U64, U128, ULong],\n"
    "    r: R[I8, I16, I32, I64, I128, ILong])\n";

  TEST_COMPILE(src.c_str());

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("c"), type_of("r"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  ASSERT_DECIDED(true, "x", "y");
}

TEST_F(SubTypeTest, ErrorsOfADeepFailureInBoundedTime)
{
  // Each level tries both members of the union, so 60 levels have 2^60 ways to
  // reach the innermost types.
  std::string sub = "U8";
  std::string super = "U16";

  for(int i = 0; i < 60; i++)
  {
    sub = "C[" + sub + "]";
    super = "I[" + super + "]";
  }

  std::string src =
    "interface val J[X: Any val]\n"
    "  fun f(): X\n"
    "interface val I[X: Any val]\n"
    "  fun f(): (X | J[X])\n"
    "class val C[X: Any val]\n"
    "  let _x: X\n"
    "  new val create(x: X) => _x = x\n"
    "  fun f(): X => _x\n"
    "primitive P\n"
    "  fun m(c: " + sub + "): " + super + " => c\n";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(SubTypeTest, GrowingIntersectionIsASubtypeThroughWhatItsMembersProvide)
{
  // T's type argument grows at each step. T provides A, and (A & J) is a
  // subtype of I. K needs a method that nothing has.
  const char* src =
    "class W[X]\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun p(): U32\n"
    "interface K\n"
    "  fun f(): I\n"
    "  fun q(): U32\n"
    "interface J\n"
    "  fun p(): U32\n"
    "trait A\n"
    "  fun f(): (A & J)\n"
    "trait T[X] is A\n"
    "  fun f(): (T[W[X]] & J)\n"
    "type TW[X] is TA[W[X]]\n"
    "type TJ[X] is (TI[W[X]] & J)\n"
    "trait TA[X] is A\n"
    "  fun f(): (TW[X] & J)\n"
    "trait TI[X] is A\n"
    "  fun f(): (TJ[X] & J)\n"
    "interface Test\n"
    "  fun z(t: (T[U8] & J), ta: (TA[U8] & J), ti: (TI[U8] & J), i: I, k: K)"
    "\n";

  TEST_COMPILE(src);

  // An alias of a member, or of several of them, makes no difference.
  for(const char* t : {"t", "ta", "ti"})
  {
    SCOPED_TRACE(t);
    ASSERT_DECIDED(true, t, "i");
    ASSERT_DECIDED(false, t, "k");
  }
}

// A viewpoint through a type parameter that can be tag isn't a valid type
// argument, although the two sides are written the same way. The assignment has
// no error of its own, because its two sides are the same type.
TEST_F(SubTypeTest, ViewpointThroughTagIsNotAValidTypeArgument)
{
  const char* src =
    "class G[T]\n"
    "class C[T: Any #any]\n"
    "  fun f[U: Con tag](g: G[U->T]) =>\n"
    "    let x: G[U->T] = g\n";

  const char* errs[] = {
    "U tag can't be a viewpoint, because it can be a tag",
    "U tag can't be a viewpoint, because it can be a tag",
    NULL
  };

  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, ClassNotSubInterfaceWhenTypeArgThisDiffersFromMethodThis)
{
  // S.get() is String val on an S val, but I[this->String ref].get() is
  // String ref when exploit's receiver is ref.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class S\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class C\n"
    "  fun box exploit(sb: S box): this->String ref =>\n"
    "    let i: I[this->String ref] box = sb\n"
    "    i.get()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(SubTypeTest, IsectNotSubInterfaceWhenTypeArgThisDiffersFromMethodThis)
{
  // Only J and K together provide I's methods.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "  fun box k()\n"
    "interface J\n"
    "  fun box get(): this->String ref\n"
    "interface K\n"
    "  fun box k()\n"
    "class C\n"
    "  fun box exploit(jk: (J box & K box)): this->String ref =>\n"
    "    let i: I[this->String ref] box = jk\n"
    "    i.get()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(SubTypeTest, ClassSubInterfaceWithTypeArgThisForEveryReceiver)
{
  // String val is a subtype of this->String box for every receiver.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class S\n"
    "  fun box get(): String val => \"\"\n"
    "class C\n"
    "  fun box f(sb: S box): this->String box =>\n"
    "    let i: I[this->String box] box = sb\n"
    "    i.get()\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, ClassNotSubInterfaceWhenNestedTypeArgThisDiffers)
{
  // On a ref receiver, Outer.wrap().get() returns a String ref, but W.wrap()
  // returns sv, an S val, whose get() returns a String val.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "interface Outer\n"
    "  fun box wrap(): I[this->String ref] box\n"
    "class S\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class W\n"
    "  let sv: S val = S\n"
    "  fun box wrap(): S box => sv\n"
    "primitive P\n"
    "  fun apply(w: W ref): Outer ref => w\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(SubTypeTest, TypeArgThisOnSubSideNotSubInterfaceWithMethodThis)
{
  // On a C val receiver, h is an H[String val], but J.get() returns a
  // String ref on a ref receiver.
  const char* src =
    "interface J\n"
    "  fun box get(): this->String ref\n"
    "interface H[A]\n"
    "  fun box get(): this->A\n"
    "class C\n"
    "  fun box exploit(h: H[this->String ref] ref): J ref => h\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(SubTypeTest, TypeArgThisOnBothSidesSubInterface)
{
  // Both `this` are f's receiver, so they take the same capability.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "interface H[A]\n"
    "  fun box get(): A\n"
    "class C\n"
    "  fun box f(h: H[this->String box] box): I[this->String box] box => h\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, SelfNotSubInterfaceWithTypeArgThis)
{
  // I's get() runs on a box receiver, where S.get() returns a String box, so
  // S box isn't an I[String ref] box when asi()'s receiver is ref.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class S\n"
    "  var s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "  fun box asi(): I[this->String ref] box => this\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(SubTypeTest, LambdaInferredParamTakesTypeArgThis)
{
  const char* src =
    "class L[A]\n"
    "  fun box each(f: {(this->A!): Bool} box) => None\n"
    "class C[A]\n"
    "  let _l: L[A] = L[A]\n"
    "  fun box g() => _l.each({(a) => true})\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, LambdaWithOwnThisParamNotSubLambdaTypeWithOuterThis)
{
  // In the lambda, `this` is the lambda object, not g's receiver.
  const char* src =
    "class L[A]\n"
    "  fun box each(f: {(this->A!): Bool} box) => None\n"
    "class C[A]\n"
    "  let _l: L[A] = L[A]\n"
    "  fun box g() => _l.each({(a: this->A!): Bool => true})\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(SubTypeTest, LambdaWithBoxViewParamSubLambdaTypeWithOuterThis)
{
  const char* src =
    "class L[A]\n"
    "  fun box each(f: {(this->A!): Bool} box) => None\n"
    "class C[A]\n"
    "  let _l: L[A] = L[A]\n"
    "  fun box g() => _l.each({(a: box->A!): Bool => true})\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, LambdaInferredDontCareParamTakesTypeArgThis)
{
  const char* src =
    "class L[A]\n"
    "  fun box each(f: {(this->A!): Bool} box) => None\n"
    "class C[A]\n"
    "  let _l: L[A] = L[A]\n"
    "  fun box g() => _l.each({(_) => true})\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, LambdaInferredParamKeepsInterfaceMethodThis)
{
  // Fn.apply's own `this` becomes the lambda's `this`, so the inferred
  // parameter matches Fn's.
  const char* src =
    "interface Fn\n"
    "  fun box apply(xs: Array[this->String ref] box)\n"
    "interface Id\n"
    "  fun box apply(a: this->String ref): this->String ref\n"
    "primitive P\n"
    "  fun h() =>\n"
    "    let f: Fn = {(xs) => None}\n"
    "    let g: Id = {(a) => a}\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, TypeArgThisHasToFitWhenItIsRefAndWhenItIsVal)
{
  // What fits both also fits when it's box.
  const char* head =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class V\n"
    "  fun box get(): String val => \"\"\n"
    "class W\n"
    "  fun box get(): String ref => String\n"
    "class C\n";

  std::string src = std::string(head) +
    "  fun box f(v: V box): I[this->String ref] box => v";
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type", "when 'this' is ref"));

  TearDown();
  SetUp();
  src = std::string(head) +
    "  fun box f(w: W box): I[this->String ref] box => w";
  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "function body isn't the result type", "when 'this' is val"));
}

TEST_F(SubTypeTest, ObjectLiteralWithOwnThisNotSubInterfaceWithOuterThis)
{
  // In the type of the variable, `this` is f's receiver, and in the result of
  // get, it's the literal. For a ref T, one can be ref and the other val.
  const char* src =
    "interface Gen[T]\n"
    "  fun box get(): T\n"
    "class C\n"
    "  let s: String ref = String\n"
    "  fun box f() =>\n"
    "    let g: Gen[this->String ref] ref =\n"
    "      object ref\n"
    "        let s: String ref = String\n"
    "        fun box get(): this->String ref => s\n"
    "      end\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

// `this` is in the constraint of X, and not in the compared types.
static const char* const constraint_prefix =
  "class S\n"
  "interface I[R]\n"
  "  fun box get(): R\n"
  "class K[A: Any #read]\n"
  "  let _a: A\n"
  "  new create(a: A) => _a = consume a\n"
  "  fun box inner(): this->A => _a\n";

TEST_F(SubTypeTest, ThisInConstraintIsntTheComparedMethodsThis)
{
  // K[X].inner() on a ref returns X, whose get() can return an S val. Own's
  // inner() on a ref returns an I[S ref].
  std::string src = std::string(constraint_prefix) +
    "interface Own\n"
    "  fun box inner(): I[this->S ref] box\n"
    "class C\n"
    "  fun box f[X: I[this->S ref] #read](k: K[X] ref): Own ref => k\n";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(SubTypeTest, ThisInConstraintIsTheThisOfTheTypeArgument)
{
  // Both are f's receiver.
  std::string src = std::string(constraint_prefix) +
    "interface HasI[R]\n"
    "  fun box inner(): I[R] box\n"
    "class Get[R]\n"
    "  fun ref apply(y: I[R] box) => None\n"
    "class C\n"
    "  fun box f[X: I[this->S ref] #read](k: K[X] box): HasI[this->S ref] box\n"
    "  =>\n"
    "    k\n"
    "  fun box g[X: Any #read](x: X) =>\n"
    "    iftype X <: I[this->S box] #read then\n"
    "      let l: {ref(X)} ref = Get[this->S box]\n"
    "      l(x)\n"
    "    end\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(SubTypeTest, ThisInConstraintOfAnotherTypeParameter)
{
  // X's constraint has Y in it, and Y's has the `this`.
  std::string src = std::string(constraint_prefix) +
    "interface Own\n"
    "  fun box inner(): I[I[this->S ref] box] box\n"
    "class C\n"
    "  fun box f[Y: I[this->S ref] box, X: I[Y] #read](k: K[X] ref): Own ref\n"
    "  =>\n"
    "    k\n";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(SubTypeTest, RecursiveInterfaceWithThisInTypeArgument)
{
  // Each step puts another viewpoint on the type argument. The checks have to
  // end.
  const char* src =
    "class S\n"
    "interface View[T: Any #read]\n"
    "  fun box item(): this->T\n"
    "  fun box again(): View[this->T] box\n"
    "class Node[T: Any #read]\n"
    "  let t: T\n"
    "  new create(t': T) => t = consume t'\n"
    "  fun box item(): this->T => t\n"
    "  fun box again(): Node[this->T] box => Node[this->T](t)\n"
    "class C\n"
    "  fun box g(x: Node[S ref] box): View[S ref] box => x\n"
    "  fun box h(x: Node[this->S ref] box): View[this->S ref] box => x\n";

  TEST_COMPILE(src);
}

// Each of these gets another viewpoint on a type argument at each step. The
// checks have to end.
TEST_F(SubTypeTest, RecursiveInterfaceWithViewpointInTypeArgument)
{
  std::string prefix =
    "class S\n"
    "interface VA[T: Any #any]\n"
    "  fun box item(): this->T\n"
    "  fun box again(): VA[this->T] box\n"
    "interface VB[T: Any #any]\n"
    "  fun box item(): this->T\n"
    "  fun box again(): VB[this->T] box\n"
    "interface BA[T: Any #any]\n"
    "  fun box again(): BA[box->T] box\n"
    "interface BB[T: Any #any]\n"
    "  fun box again(): BB[box->T] box\n"
    "interface EA[T: Any #any*]\n"
    "  fun box item(): this->T\n"
    "  fun box again(): EA[this->T^] box\n"
    "interface EB[T: Any #any*]\n"
    "  fun box item(): this->T\n"
    "  fun box again(): EB[this->T^] box\n"
    "class C\n";

  for(const char* method : {
    "  fun box f(x: VA[S val] box): VB[S val] box => x\n",
    "  fun box f(x: VA[S val!] box): VB[S val!] box => x\n",
    "  fun box f(x: VA[this->S ref] box): VB[this->S ref] box => x\n",
    "  fun box f(x: this->VA[this->S ref] ref): this->VB[this->S ref] ref =>\n"
    "    x\n",
    "  fun box f(x: {(): VA[this->S ref] val} box)\n"
    "    : {(): VB[this->S ref] val} box\n"
    "  =>\n"
    "    x\n",
    "  fun box f[X: Any #any](x: VA[this->X] box): VB[this->X] box => x\n",
    "  fun box f(x: BA[S ref] box): BB[S ref] box => x\n",
    "  fun box f[X: Any #any](x: BA[X] box): BB[X] box => x\n",
    "  fun box f(x: EA[this->S ref] box): EB[this->S ref] box => x\n",
    "  fun box f(x: (VA[this->S ref] box & Any box)): VB[this->S ref] box => x\n"
    })
  {
    TearDown();
    SetUp();
    std::string src = prefix + method;
    SCOPED_TRACE(method);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(SubTypeTest, RecursiveInterfaceWithViewpointAndAnotherResult)
{
  // The step that differs is after the first one.
  const char* src =
    "class S\n"
    "class D\n"
    "interface VA[T: Any #any]\n"
    "  fun box again(): VA[this->T] box\n"
    "  fun box other(): (VA[this->T] box, S)\n"
    "interface VB[T: Any #any]\n"
    "  fun box again(): VB[this->T] box\n"
    "  fun box other(): (VB[this->T] box, D)\n"
    "class C\n"
    "  fun box f(x: VA[this->S ref] box): VB[this->S ref] box => x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(SubTypeTest, ThisInConstraintsThatReferToEachOther)
{
  std::string src = std::string(constraint_prefix) +
    "interface Own\n"
    "  fun box inner(): I[this->S ref] box\n"
    "class C\n"
    "  fun box f[X: I[this->S ref] #read, Y: I[X] #read, Z: I[Y] #read]\n"
    "    (k: K[X] ref): Own ref\n"
    "  =>\n"
    "    k\n"
    "  fun box g[X: (I[this->S ref] box & K[X] box)](k: K[X] ref): Own ref =>\n"
    "    k\n";

  // The error is in f. No type is a K of itself, so nothing can call g.
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  DO(check_error_line(0, 14));
}

TEST_F(SubTypeTest, ThisInConstraintIntersectionNotSubInterface)
{
  std::string src = std::string(constraint_prefix) +
    "interface HasInner[A: Any #read]\n"
    "  fun box inner(): this->A\n"
    "interface Own\n"
    "  fun box inner(): I[this->S ref] box\n"
    "class C\n"
    "  fun box f[X: I[this->S ref] #read]\n"
    "    (k: (HasInner[X] ref & Any ref)): Own ref\n"
    "  =>\n"
    "    k\n";

  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
}

TEST_F(SubTypeTest, UnionMemberWithoutCapabilityInIntersectionSubInterface)
{
  // A has no constraint, so it has no type to take a capability from.
  for(const char* members : {"A | T trn", "T trn | A", "A | T trn | T2 trn",
    "T trn | A | T2 trn", "A | T iso", "A | T ref"})
  {
    SCOPED_TRACE(members);
    TearDown();
    SetUp();

    std::string src = std::string("trait T\n"
      "trait T2\n"
      "interface I\n"
      "  fun box i(): U8\n"
      "primitive P\n"
      "  fun f[A, B: ((") + members + ") & I box)](b: B): Any tag =>\n"
      "    consume b\n"
      "  fun g[A, B: ((" + members + ") & I trn)](b: B): I box =>\n"
      "    consume b\n"
      "  fun h[A, B: ((" + members + ") & I trn)](b: B): I iso =>\n"
      "    consume b\n";

    // Only h has an error.
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

// A program that converts between two types, in both directions, as the types
// of parameters and results.
static std::string converts_both_ways(const char* a, const char* b)
{
  return std::string(
    "type Early is (C ref | C box)\n"
    "type Two is (Box[LateSame] | Box[C val])\n"
    "class C\n"
    "class Box[A: #any*]\n"
    "interface Get[A]\n"
    "  fun get(): A\n"
    "interface I1\n"
    "  fun f(): U8\n"
    "interface I2\n"
    "  fun f(): U8\n"
    "trait TK\n"
    "trait Prov[A]\n"
    "type Or[A: #any*, B: #any*] is (A | B)\n"
    "primitive P\n"
    "  fun to[X: C #read, V: C val](x: ") + a + "): " + b + " => x\n"
    "  fun from[X: C #read, V: C val](x: " + b + "): " + a + " => x\n"
    "type LateArg is Box[Late]\n"
    "type Late is (C ref | C box)\n"
    "type LateSame is (C val | C val)\n";
}

TEST_F(SubTypeTest, TypeArgumentsThatDifferInAUnionMembersCapability)
{
  // Each pair is equivalent as the type of a value, but not as a type argument.
  const char* pairs[][2] =
  {
    {"Box[(C ref | C box)]", "Box[C box]"},
    {"Box[(C box | C val)]", "Box[C box]"},
    {"Box[(U8 | U8 box)]", "Box[U8 box]"},
    {"Box[(C tag | C box)]", "Box[C tag]"},
    {"Box[Or[C ref, C box]]", "Box[C box]"},
    {"Box[(C ref | C box)]", "Box[(C val | C box)]"},
    {"Box[(C ref | C box | None)]", "Box[(C box | None)]"},
    {"Box[((C ref, U8) | (C box, U8))]", "Box[(C box, U8)]"},
    {"Box[((C ref | C box), U8)]", "Box[(C box, U8)]"},
    {"Box[Box[(C ref | C box)]]", "Box[Box[C box]]"},
    {"Box[(X | C box)]", "Box[C box]"},
    {"Box[(V | C box)]", "Box[C box]"},
    {"Box[(C iso^ | C iso)]", "Box[C iso]"},
    {"Box[Or[C iso, C iso^]]", "Box[C iso]"},
    {"Box[Late]", "Box[C box]"},
    {"Box[Early]", "Box[C box]"},
    {"Box[LateArg]", "Box[Box[C box]]"},
    {"Prov[(C ref | C box)]", "Prov[C box]"},
    {"(Box[(C ref | C box)] | None)", "(Box[C box] | None)"},
    {"(Box[(C ref | C box)], U8)", "(Box[C box], U8)"}
  };

  for(const auto& pair : pairs)
  {
    std::string src = converts_both_ways(pair[0], pair[1]);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"function body isn't the result type",
      "function body isn't the result type", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(SubTypeTest, TypeArgumentsThatAreOneTypeInTwoForms)
{
  const char* pairs[][2] =
  {
    {"Box[(C ref | None)]", "Box[(None | C ref)]"},
    {"Box[(C ref | C ref)]", "Box[C ref]"},
    {"Box[(C ref | C box)]", "Box[(C box | C ref)]"},
    {"Box[(C ref | C box)]", "Box[Or[C ref, C box]]"},
    {"Box[(C ref | C box | C ref)]", "Box[(C ref | C box)]"},
    {"Box[(U8 | (U8 | None))]", "Box[(None | U8)]"},
    {"Box[(U8 | Any val)]", "Box[Any val]"},
    {"Box[I1]", "Box[I2]"},
    {"Box[(TK & Any ref)]", "Box[TK]"},
    {"Box[(Get[C] val | Any val)]", "Box[Any val]"},
    {"Box[((U8 | None), U8)]", "Box[((None | U8), U8)]"},
    {"Box[(X | X)]", "Box[X]"},
    {"Box[(C iso^ | C iso)]", "Box[(C iso | C iso^)]"},
    {"Box[Late]", "Box[(C ref | C box)]"},
    {"Box[Early]", "Box[(C ref | C box)]"},
    {"Box[LateArg]", "Box[Box[(C ref | C box)]]"},
    {"(Box[LateSame] | Box[C val])", "Box[C val]"},
    {"Two", "Box[C val]"},
    {"Box[(X | C box)]", "Box[(C box | X)]"},
    {"Box[(V | C val)]", "Box[C val]"},
    {"Box[box->C]", "Box[C box]"},
    // An interface compares its methods, and a value's type isn't compared
    // exactly.
    {"Get[(C ref | C box)]", "Get[C box]"},
    {"Box[Get[(C ref | C box)]]", "Box[Get[C box]]"},
    {"(C ref | C box)", "C box"},
    {"((C ref | C box), U8)", "(C box, U8)"}
  };

  for(const auto& pair : pairs)
  {
    std::string src = converts_both_ways(pair[0], pair[1]);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(SubTypeTest, NestedArgumentsThatDifferInAUnionMemberConflict)
{
  // Neither argument can decide `A` alone, so their order doesn't matter.
  const char* calls[] = {"P.f(g, h)", "P.f(h, g)"};

  for(const char* call : calls)
  {
    std::string src = std::string(
      "class C\n"
      "class Box[A]\n"
      "primitive P\n"
      "  fun f[A](x: Box[A], y: Box[A]) => None\n"
      "  fun go(g: Box[(C ref | C box)], h: Box[C box]) =>\n"
      "    ") + call + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "the arguments give conflicting types for type parameter 'A'");
  }
}

TEST_F(SubTypeTest, MethodFoundOnAnAliasOfARedundantUnion)
{
  // A value of `(C ref | C box)` is a `C box`, also behind an alias, in a
  // tuple, and as the type that a lambda or an array gets from its context.
  const char* src =
    "class C\n"
    "  let n: U8 = 1\n"
    "  fun f(): U8 => n\n"
    "type A is (C ref | C box)\n"
    "type B is A\n"
    "type N is (B | None)\n"
    "class Box[X]\n"
    "  let v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "  fun get(): this->X => v\n"
    "primitive P\n"
    "  fun a(x: B): U8 => x.f() + x.n\n"
    "  fun b(x: (B, U8)): U8 => x._1.f()\n"
    "  fun c(x: N): U8 => match x | let y: B => y.f() | None => 0 end\n"
    "  fun d(x: Box[B]): U8 => x.get().f()\n"
    "  fun e(x: Box[(B, U8)]): U8 => x.get()._1.f()\n"
    "  fun f(): U8 => g({(x) => x.f() })\n"
    "  fun g(h: {(B): U8}): U8 => h(C)\n"
    "  fun i[X: B](x: X): U8 => x.f()\n";

  TEST_COMPILE(src);
}

TEST_F(SubTypeTest, LocalHasTheSameTypeAsAParameterWithThatType)
{
  // The compiler keeps two members that are the same type. If it left one out
  // in only one of these, the array would have two layouts.
  const char* src =
    "primitive P\n"
    "  fun f(p: Array[((U8, None) | (U8, None))]) =>\n"
    "    let l: Array[((U8, None) | (U8, None))] = p\n"
    "    var v: Array[((U8, None) | (U8, None))] = p\n"
    "    None\n";

  TEST_COMPILE(src);

  ASSERT_ID(TK_UNIONTYPE, ast_child(ast_childidx(type_of("p"), 2)));
  ASSERT_ID(TK_UNIONTYPE, ast_child(ast_childidx(type_of("l"), 2)));
  ASSERT_ID(TK_UNIONTYPE, ast_child(ast_childidx(type_of("v"), 2)));
}

TEST_F(SubTypeTest, DifferentTypeArgumentsThatAreSubtypesOfEachOtherError)
{
  const char* src =
    "class C\n"
    "class G[A: Any #any]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(x: G[C box]): G[(C ref | C box)] =>\n"
    "    x\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame1[] = {
    "function return type: G[(C ref | C box)] ref",
    "function body type: G[C box] ref",
    "the capabilities in C box and (C ref | C box) aren't the same, though "
      "each is a subtype of the other",
    "has different type arguments than",
    "this might be possible if",
    NULL};
  const char** frames[] = {frame1, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(SubTypeTest, MatchOnTypeArgumentThatDiffersInAUnionMember)
{
  // The operand is a G[C box], which is another type than the pattern's.
  const char* src =
    "class C\n"
    "class G[A: Any #any]\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(x: (G[C box] | None)): Bool =>\n"
    "    match x\n"
    "    | let a: G[(C ref | C box)] => true\n"
    "    else false end\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(SubTypeTest, TraitProvidedWithTypeArgumentsThatDifferInAUnionMember)
{
  // These are two traits, and each has a body for f.
  const char* src =
    "class C\n"
    "trait T[A]\n"
    "  fun f(): U8 => 1\n"
    "class K is (T[(C ref | C box)] & T[C box])\n";

  const char* errs[] = {
    "K can't take T's method 'f' under two sets of type arguments", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(SubTypeTest, GuardsThatAddTypeParametersToABound)
{
  // The bounds here lead from one type parameter to the next. The check that
  // compares them must end.
  for(const char* cap : {"#send*", "#any*"})
  {
    for(const char* alias : {"Id[B!]!", "Id[B!]^", "Id[Id[B!]!]!"})
    {
      SCOPED_TRACE(std::string(cap) + " " + alias);
      TearDown();
      SetUp();
      std::string f = std::string("  fun f[A: C ") + cap + ", B: A!, D: A]()";
      std::string src = std::string("class C\n"
        "type Id[X: Any #any*] is X\n"
        "primitive P\n") +
        f + " => None\n" +
        f + " iftype D <: B => None\n" +
        f + " iftype D <: " + alias + " and B <: C iso => None";

      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(SubTypeTest, ViewpointOfATypeParameterWithATupleAsItsBound)
{
  // `C` is the type argument, so `A: C` has a tuple as its bound.
  static const struct
  {
    const char* c;
    const char* sub;
    const char* super;
    bool ok;
  } cases[] =
  {
    {"(T ref, U8)", "box->A", "box->C", true},
    {"(T ref, U8)", "box->A", "(T box, U8)", true},
    {"(T ref, U8)", "box->A", "(Any box, U8)", true},
    {"(T ref, U8)", "box->A", "(T box, U8, U8)", false},
    {"(T ref, U8)", "box->A", "(T box, U16)", false},
    {"(T ref, U8)", "box->A", "(T ref, U8)", false},
    {"(T ref, U8)", "box->A!", "box->C!", true},
    {"(T ref, U8)", "ref->A", "(T ref, U8)", true},
    {"(T ref, U8)", "val->A", "(T val, U8)", true},
    {"(T ref, U8)", "iso->A", "(T tag, U8)", true},
    {"(T ref, U8)", "this->A", "this->C", true},
    {"(T ref, U8)", "this->A", "(T box, U8)", true},
    {"(T ref, U8)", "this->A", "(T ref, U8)", false},
    {"(T iso, U8)", "box->A", "(T tag, U8)", true},
    {"(T iso, U8)", "box->A", "(T box, U8)", false},
    {"(T trn, U8)", "box->A", "(T box, U8)", true},
    {"((T ref, U8), U8)", "box->A", "((T box, U8), U8)", true},
    {"Pair[T ref, U8]", "box->A", "(T box, U8)", true},
    {"((T ref, U8) | (T val, U8))", "box->A", "(T box, U8)", true},
    {"((T ref, U8) | (T val, U16))", "box->A", "(T box, U8)", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.c) + ": " + c.sub + " <: " + c.super);
    TearDown();
    SetUp();
    std::string i = std::string("I[") + c.c + "]";
    std::string k = std::string("K[") + c.c + "]";
    std::string src = std::string("trait T\n"
      "type Pair[X, Y] is (X, Y)\n"
      "interface I[C: Any #any]\n"
      "  fun f[A: C](x: ") + c.sub + ")\n"
      "class K[C: Any #any]\n"
      "  fun f[A: C](x: " + c.super + ") => None\n"
      "primitive P\n"
      "  fun g(k: " + k + "): " + i + " => k";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(SubTypeTest, ViewpointOfATypeParameterWithATupleAsItsBoundInAConstraint)
{
  // `J[super]` is a `J[sub]` only if `super` meets the constraint `sub`, which
  // needs the exact capabilities.
  static const struct
  {
    const char* c;
    const char* sub;
    const char* super;
    bool ok;
  } cases[] =
  {
    {"(T ref, U8)", "box->C", "box->A", true},
    {"(T ref, U8)", "val->C", "val->A", true},
    {"(T ref, U8)", "this->C", "this->A", true},
    {"(T ref, U8)", "(T box, U8)", "box->A", true},
    {"(T ref, U8)", "(T tag, U8)", "box->A", false},
    {"(T ref, U8)", "(T val, U8)", "box->A", false},
    {"(T ref, U8)", "box->A", "box->C", false},
    {"(T iso, U8)", "box->C", "box->A", true},
    {"(T trn, U8)", "box->C", "box->A", true},
    {"((T ref, U8), U8)", "box->C", "box->A", true},
    {"Pair[T ref, U8]", "box->C", "box->A", true},
    {"(T ref | U8)", "box->C", "box->A", true},
    {"(T ref | U8)", "(T tag | U8)", "box->A", false},
    {"((T ref, U8) | None)", "box->C", "box->A", true},
    {"((T ref, U8) | (T val, U8))", "box->C", "box->A", true}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.c) + ": " + c.sub + ", " + c.super);
    TearDown();
    SetUp();
    std::string i = std::string("I[") + c.c + "]";
    std::string k = std::string("K[") + c.c + "]";
    std::string src = std::string("trait T\n"
      "type Pair[X, Y] is (X, Y)\n"
      "interface J[X: Any #any]\n"
      "  fun g[Y: X]()\n"
      "interface I[C: Any #any]\n"
      "  fun f[A: C](x: J[") + c.sub + "])\n"
      "class K[C: Any #any]\n"
      "  fun f[A: C](x: J[" + c.super + "]) => None\n"
      "primitive P\n"
      "  fun g(k: " + k + "): " + i + " => k";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
    }
  }
}

TEST_F(SubTypeTest, ViewpointOfAUnionBoundInAConstraintNeedsKnownCaps)
{
  // With a capability set in the bound, the viewpoint can have a capability
  // that the constraint doesn't allow.
  TEST_COMPILE(
    "trait T\n"
    "class H[X: (T box | U8)]\n"
    "primitive P\n"
    "  fun f[A: (T ref | U8)](x: H[box->A] tag) => None");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "trait T\n"
    "class H[X: (T box | U8)]\n"
    "primitive P\n"
    "  fun f[A: (T #any | U8)](x: H[box->A] tag) => None",
    "type argument is outside its constraint");
}

TEST_F(SubTypeTest, DefinitionsThatRuleOutASubtype)
{
  const char* src =
    "trait T1\n"
    "  fun f(): None => None\n"
    "trait T2 is T1\n"
    "interface IF\n"
    "  fun f(): None\n"
    "interface IG\n"
    "  fun g(): None\n"
    "interface IT is T1\n"
    "class C1 is T2\n"
    "class C2\n"
    "  fun g(x: U8): None => None\n"
    "class C3 is IT\n"
    "class G[A]\n"
    "actor A1 is T1\n"
    "primitive P1 is T1\n"
    "struct S1\n"
    "type AC2 is (T1 | C2)\n"

    "interface Test\n"
    "  fun z(c1: C1, c1tag: C1 tag, c2: C2, c3: C3, a1: A1, p1: P1, s1: S1,\n"
    "    gc1: G[C1], gc2: G[C2], b: @{(): None} val, t1: T1, t2: T2,\n"
    "    vif: IF, ig: IG, pn: Pointer[None] val,\n"
    "    union1: (T1 | C1), union2: (T1 | C2), union3: (C1 | IG),\n"
    "    union4: (C1 | (C1, C1)), isect1: (T1 & IF), isect2: (T1 & IG),\n"
    "    nested: (C1 | (T1 & IG)), tuple: (C1, C1), alias: AC2)\n";

  TEST_COMPILE(src);

  struct { const char* sub; const char* super; bool ruled_out; } cases[] = {
    // A trait has to be in the provides list, or in the one of a trait there.
    {"c1", "t1", false}, {"c1", "t2", false}, {"c2", "t1", true},
    {"a1", "t1", false}, {"a1", "t2", true}, {"p1", "t1", false},
    {"p1", "t2", true},
    // An interface in the list doesn't count.
    {"c3", "t1", true},
    // For an interface, only the names of the methods count.
    {"c1", "vif", false}, {"c1", "ig", true}, {"c2", "vif", true},
    {"c2", "ig", false},
    // Another concrete type is never a supertype.
    {"c1", "c2", true}, {"c1", "a1", true}, {"c1", "p1", true},
    {"c1", "s1", true}, {"c1", "tuple", true}, {"c1", "pn", true},
    // Capabilities and type arguments don't count.
    {"c1tag", "c1", false}, {"c1tag", "t1", false}, {"gc1", "gc2", false},
    // All members of a union, or one of an intersection, have to be ruled out.
    {"c1", "union1", false}, {"c2", "union1", true}, {"c2", "union2", false},
    {"c2", "union3", false}, {"a1", "union3", true}, {"c2", "union4", true},
    {"c1", "isect1", false}, {"c1", "isect2", true}, {"c2", "isect1", true},
    {"c1", "nested", false}, {"c2", "nested", true},
    // The function decides nothing for these.
    {"c1", "alias", false}, {"s1", "t1", false}, {"t1", "c1", false},
    {"vif", "t1", false}, {"tuple", "t1", false}, {"union1", "c2", false},
    {"b", "pn", false}};

  pass_opt_t* opt = &this->opt;

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.sub) + " <: " + c.super);
    ast_t* sub = type_of(c.sub);
    ast_t* super = type_of(c.super);
    ASSERT_NE((void*)NULL, sub);
    ASSERT_NE((void*)NULL, super);
    ASSERT_EQ(c.ruled_out, defs_rule_out_subtype(sub, super));

    if(c.ruled_out)
      ASSERT_FALSE(is_subtype(sub, super, NULL, opt));
  }

  ASSERT_FALSE(is_subtype(type_of("b"), type_of("pn"), NULL, opt));
}

TEST_F(SubTypeTest, DefinitionsWithATraitInManyProvidesLists)
{
  // There are 2^60 ways from C to T0, so this ends only if each trait is
  // followed once.
  std::string src =
    "trait Other\n"
    "trait T0\n";

  for(int i = 1; i <= 60; i++)
  {
    std::string n = std::to_string(i);
    std::string prev = "T" + std::to_string(i - 1);
    src += "trait A" + n + " is " + prev + "\n"
      "trait B" + n + " is " + prev + "\n"
      "trait T" + n + " is (A" + n + " & B" + n + ")\n";
  }

  src +=
    "class C is T60\n"
    "interface Test\n"
    "  fun z(c: C, t0: T0, other: Other)\n";

  TEST_COMPILE(src.c_str());
  ASSERT_FALSE(defs_rule_out_subtype(type_of("c"), type_of("t0")));
  ASSERT_TRUE(defs_rule_out_subtype(type_of("c"), type_of("other")));
}

// `get` is the only method that can be wrong. The other methods lead back to
// the interface with other type arguments.
static std::string wrong_get_in_recursive_interface(const char* sub_get,
  const char* super_get)
{
  return std::string(
    "interface I[A, B, C1]\n"
    "  fun m0(): I[B, C1, A]\n"
    "  fun m1(): I[String iso, B, C1]\n"
    "  fun m2(): I[String ref, B, C1]\n") +
    super_get +
    "class C[A, B, C1]\n"
    "  fun m0(): C[B, C1, A] => m0()\n"
    "  fun m1(): C[String iso, B, C1] => m1()\n"
    "  fun m2(): C[String ref, B, C1] => m2()\n" +
    sub_get +
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[String, String, String]): I[String, String, String] =>\n"
    "    c\n";
}

static const char* wrong_get_reason =
  "String val^ is not a subtype of String iso^: "
  "val^ is not a subcap of iso^";

static const char* wrong_get_method =
  "C[String iso, String iso, String iso] ref is not a subtype of "
  "I[String iso, String iso, String iso] ref: "
  "method 'get' has an incompatible signature";

// `get` matches for the type arguments in `f`. It's wrong only for some that
// the other methods lead to.
TEST_F(SubTypeTest, ErrorNamesTheFailingMethodOfARecursiveInterface)
{
  std::string src = wrong_get_in_recursive_interface(
    "  fun get(x: (A | B | C1)): None => None\n",
    "  fun get(x: String val): None\n");

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, wrong_get_reason));
  DO(check_frame_exact(0, wrong_get_method));
}

// `get` is wrong for all type arguments, so the error also names it for the
// ones in `f`. C[String iso, String val, String val] is from a comparison that
// `m1` leads to.
TEST_F(SubTypeTest, ErrorNamesTheFailingMethodWithAnotherResultType)
{
  std::string src = wrong_get_in_recursive_interface(
    "  fun get(): U8 => 0\n",
    "  fun get(): String\n");

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0,
    "method result U8 val is not a subtype of String val"));
  DO(check_frame_exact(0,
    "C[String iso, String val, String val] ref is not a subtype of "
    "I[String iso, String val, String val] ref: "
    "method 'get' has an incompatible signature"));
}

// N is wrong for `Any tag` because of its annotation, not its capability.
TEST_F(SubTypeTest, ErrorNamesTheFailingMethodWithANosupertypeArgument)
{
  const char* src =
    "interface I[A, B, C1]\n"
    "  fun m0(): I[B, C1, A]\n"
    "  fun m1(): I[N, B, C1]\n"
    "  fun m2(): I[N, B, C1]\n"
    "  fun get(): Any tag\n"
    "class C[A, B, C1]\n"
    "  fun m0(): C[B, C1, A] => m0()\n"
    "  fun m1(): C[N, B, C1] => m1()\n"
    "  fun m2(): C[N, B, C1] => m2()\n"
    "  fun get(): (A | B | C1) => get()\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: C[String, String, String]): I[String, String, String] => c\n"
    "class \\nosupertype\\ N\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_frame_exact(0,
    "C[N ref, String val, String val] ref is not a subtype of "
    "I[N ref, String val, String val] ref: "
    "method 'get' has an incompatible signature"));
}

TEST_F(SubTypeTest, ErrorNamesAMissingMethodOfARecursiveInterface)
{
  std::string src = wrong_get_in_recursive_interface("",
    "  fun get(): String\n");

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0,
    "C[String iso, String val, String val] ref is not a subtype of "
    "I[String iso, String val, String val] ref: it has no method 'get'"));
}

// Both `a` and `b` are wrong because of a type that doesn't match an
// interface. The error for an intersection doesn't say why its members don't
// match, so `b` mustn't go before `a`.
TEST_F(SubTypeTest, ErrorDoesNotPreferAMethodWithAnIntersection)
{
  const char* src =
    "interface J\n"
    "interface I1\n"
    "  fun start(): I2\n"
    "interface I2\n"
    "  fun a(): I3\n"
    "  fun b(): I4\n"
    "interface I3\n"
    "  fun c(): U8\n"
    "interface I4\n"
    "  fun d(): U8\n"
    "interface S4\n"
    "  fun d(): String\n"
    "class C1\n"
    "  fun start(): C2 => C2\n"
    "class C2\n"
    "  fun a(): C3 => C3\n"
    "  fun b(): (S4 & J) => b()\n"
    "class C3\n"
    "  fun c(): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I1 = C1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
  DO(check_frame_exact(0,
    "C3 ref is not a subtype of I3 ref: "
    "method 'c' has an incompatible signature"));
}

// Wraps each type in 28 generic classes, one inside another. Returns the
// declarations of the classes.
static std::string nest_in_classes(std::string* sub, std::string* super)
{
  std::string classes;

  for(int i = 0; i < 28; i++)
  {
    std::string name = "L" + std::to_string(i);
    classes += "class " + name + "[A]\n";
    *sub = name + "[" + *sub + "]";
    *super = name + "[" + *super + "]";
  }

  return classes;
}

// Only `w` fails by itself. A full comparison of `big` checks the type argument
// of each class in both directions, so each class doubles the work.
TEST_F(SubTypeTest, ErrorNamesTheFailingMethodAfterDeepTypeArguments)
{
  std::string sub = "IA";
  std::string super = "IB";
  std::string classes = nest_in_classes(&sub, &super);

  std::string src =
    "interface IA\n"
    "  fun f(): None\n"
    "interface IB\n"
    "  fun f(): None\n" +
    classes +
    "interface I1\n"
    "  fun a(): I2\n"
    "interface I2\n"
    "  fun big(): " + super + "\n"
    "  fun z(): I3\n"
    "  fun w(): U8\n"
    "interface I3\n"
    "  fun c(): U8\n"
    "class C1\n"
    "  fun a(): C2 => C2\n"
    "class C2\n"
    "  fun big(): " + sub + " => big()\n"
    "  fun z(): C3 => C3\n"
    "  fun w(): String => \"\"\n"
    "class C3\n"
    "  fun c(): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I1 = C1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
  DO(check_frame_exact(0,
    "C2 ref is not a subtype of I2 ref: "
    "method 'w' has an incompatible signature"));
}

// `y` fails only because IA doesn't match IB, so it mustn't go before `x`.
TEST_F(SubTypeTest, ErrorDoesNotPreferAMethodWithInterfaceTypeArguments)
{
  const char* src =
    "interface IA\n"
    "  fun f(): None\n"
    "interface IB\n"
    "  fun f(): String\n"
    "class L[A]\n"
    "interface I1\n"
    "  fun a(): I2\n"
    "interface I2\n"
    "  fun x(): I3\n"
    "  fun y(): L[IB]\n"
    "interface I3\n"
    "  fun c(): U8\n"
    "class C1\n"
    "  fun a(): C2 => C2\n"
    "class C2\n"
    "  fun x(): C3 => C3\n"
    "  fun y(): L[IA] => y()\n"
    "class C3\n"
    "  fun c(): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I1 = C1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
}

// `back` has the wrong type argument X, but ponyc is still comparing the same
// two types when it gets to `back`. An error for `back` would have no reason,
// so it mustn't go before `a`. ponyc keeps answers only from depth 8 on
// (use_cache in type/subtype.c), so the two types come at the end of a chain.
TEST_F(SubTypeTest, ErrorDoesNotPreferAMethodThatNeedsAPairInProgress)
{
  const int depth = 8;
  std::string src =
    "class X\n"
    "class Y\n"
    "class K[A, B]\n"
    "interface I3\n"
    "  fun c(): U8\n"
    "class C3\n"
    "  fun c(): String => \"\"\n"
    "interface IA\n"
    "  fun a(): C3\n"
    "  fun back(): K[IA, X]\n"
    "interface IB\n"
    "  fun a(): I3\n"
    "  fun back(): K[IB, Y]\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    bool last = i == depth;
    src += "interface P" + n + "\n  fun s(): " +
      (last ? "K[IB, Y]" : ("P" + next)) + "\n";
    src += "class Q" + n + "\n  fun s(): " +
      (last ? "K[IA, X] => s()" : ("Q" + next + " => Q" + next)) + "\n";
  }

  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: P1 = Q1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
}

// `z` is the first method that fails, so nothing needs a check of `big`. The
// types in its guard and its constraint name a type parameter, so there are no
// cached answers for them, and each class doubles the time.
TEST_F(SubTypeTest, ErrorWithACostlyLaterGuardEndsInBoundedTime)
{
  std::string sub = "(U, IA)";
  std::string super = "(U, IB)";
  std::string classes = nest_in_classes(&sub, &super);

  std::string src =
    "interface IA\n"
    "  fun f(): None\n"
    "interface IB\n"
    "  fun f(): None\n" +
    classes +
    "interface I1\n"
    "  fun a(): I2\n"
    "interface I2\n"
    "  fun z(): I3\n"
    "  fun big[U: Any val, T: " + super + "](): None\n"
    "interface I3\n"
    "  fun c(): U8\n"
    "class C1\n"
    "  fun a(): C2 => C2\n"
    "class C2\n"
    "  fun z(): C3 => C3\n"
    "  fun big[U: Any val, T: Any ref](): None iftype T <: " + sub + " =>\n"
    "    None\n"
    "  fun big[U: Any val, T: Any ref](): None => None\n"
    "class C3\n"
    "  fun c(): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I1 = C1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
}

// For methods `x` that fail because C3 doesn't match I3. C3 fails only because
// C2 doesn't match I2, and those two are still being compared. So an error for
// `x` would have no reason, and `x` mustn't go before `m`.
class ErrorDoesNotPreferXTest: public PassTest
{
  protected:
    void check_error(const char* super_x, const char* sub_x)
    {
      std::string src = std::string(
        "class Cell[A]\n"
        "class C6\n"
        "class \\nosupertype\\ N\n"
        "interface I1\n"
        "  fun p(): (I3^ | C3^)\n"
        "  fun a(): I2\n"
        "interface I2\n"
        "  fun m(): I4\n"
        "  fun ") + super_x + "\n" +
        "interface I3\n"
        "  fun q(): I5\n"
        "interface I4\n"
        "  fun c(): U8\n"
        "interface I5\n"
        "  fun r(): I2\n"
        "class C1\n"
        "  fun p(): C3^ => C3\n"
        "  fun a(): C2 => C2\n"
        "class C2\n"
        "  fun m(): C4 => C4\n"
        "  fun " + sub_x + "\n" +
        "class C3\n"
        "  fun q(): C5 => C5\n"
        "class C4\n"
        "  fun c(): String => \"\"\n"
        "class C5\n"
        "  fun r(): C2 => C2\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let x: I1 = C1\n";

      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
      DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
      DO(check_frame_exact(0,
        "C2 ref is not a subtype of I2 ref: "
        "method 'm' has an incompatible signature"));
    }
};

// The parameter is wrong too, but the error is about the result.
TEST_F(ErrorDoesNotPreferXTest, AWrongParameterAfterTheResult)
{
  DO(check_error("x(p: U8): I3", "x(p: String): C3 => C3"));
}

TEST_F(ErrorDoesNotPreferXTest, AWrongParameterAfterATuple)
{
  DO(check_error("x(p: U8): (I3, U8)", "x(p: String): (C3, U8) => (C3, 0)"));
}

// The other member of the union doesn't match either, but the error for that
// isn't the reason.
TEST_F(ErrorDoesNotPreferXTest, AWrongParameterAfterAUnionWithATuple)
{
  DO(check_error("x(p: U8): (I3 | (U8, U8))", "x(p: String): C3 => C3"));
}

TEST_F(ErrorDoesNotPreferXTest, AClassForAnInterfaceTypeArgument)
{
  DO(check_error("x(): Cell[I3]", "x(): Cell[C3] => x()"));
}

// The error is about the first member that doesn't match.
TEST_F(ErrorDoesNotPreferXTest, AWrongLaterMemberOfAUnion)
{
  DO(check_error("x(): I3", "x(): (C3 | C6 tag) => C3"));
}

// The error compares Cell[C3] with the constraint.
TEST_F(ErrorDoesNotPreferXTest, AWrongParameterAfterATypeParameter)
{
  DO(check_error("x[V: Cell[I3] ref](p: U8): V",
    "x[V: Cell[I3] ref](p: String): Cell[C3] => x[V](p)"));
}

TEST_F(ErrorDoesNotPreferXTest, AWrongParameterAfterATypeParameterParameter)
{
  DO(check_error("x[V: Cell[C3] ref](p: V, q: U8)",
    "x[V: Cell[C3] ref](p: Cell[I3], q: String) => None"));
}

TEST_F(ErrorDoesNotPreferXTest, AWrongLaterMemberOfAnIntersection)
{
  DO(check_error("x(): (I3 & Any ref)", "x(): C3 box => C3"));
}

// The constraint is wider, so it isn't wrong.
TEST_F(ErrorDoesNotPreferXTest, AWiderConstraint)
{
  DO(check_error("x[T: U8](p: C3)", "x[T: Any val](p: I3) => None"));
}

TEST_F(ErrorDoesNotPreferXTest, AWiderConstraintOfAnyCapability)
{
  DO(check_error("x[T: U8](p: C3)", "x[T: #share](p: I3) => None"));
}

// A capability set takes a class that has no supertypes.
TEST_F(ErrorDoesNotPreferXTest, AWiderConstraintOfANosupertypeClass)
{
  DO(check_error("x[T: N val](p: C3)", "x[T: #share](p: I3) => None"));
}

// `w` fails by itself, but a report of it would take exponential time.
TEST_F(SubTypeTest, ErrorWithACostlyReportEndsInBoundedTime)
{
  std::string sub = "(T, IA)";
  std::string super = "(T, IB)";
  std::string classes = nest_in_classes(&sub, &super);

  sub = "(" + sub + ", String)";
  super = "(" + super + ", U8)";

  std::string src =
    "interface IA\n"
    "  fun f(): None\n"
    "interface IB\n"
    "  fun f(): None\n" +
    classes +
    "interface I1\n"
    "  fun a(): I2\n"
    "interface I2\n"
    "  fun z(): I3\n"
    "  fun w[T: Any val](): " + super + " iftype T <: U8 => w[T]()\n"
    "  fun w[T: Any val](): " + super + " => w[T]()\n"
    "interface I3\n"
    "  fun c(): U8\n"
    "class C1\n"
    "  fun a(): C2 => C2\n"
    "class C2\n"
    "  fun z(): C3 => C3\n"
    "  fun w[T: Any val](): " + sub + " => w[T]()\n"
    "class C3\n"
    "  fun c(): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I1 = C1\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0,
    "C2 ref is not a subtype of I2 ref: "
    "method 'z' has an incompatible signature"));
}

// An error is about K6 and J6 hundreds of times. Looking at all their methods
// each time would take minutes.
TEST_F(SubTypeTest, ErrorWithManyMethodsEndsInBoundedTime)
{
  std::string src =
    "interface J7\n"
    "  fun c(): U8\n"
    "class K7\n"
    "  fun c(): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: J0 = K0\n";

  std::string params = "p: Array[U8]";

  for(int i = 0; i < 9; i++)
    params += ", p" + std::to_string(i) + ": Array[U8]";

  for(int i = 0; i < 7; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string j = "J" + next;
    std::string k = "K" + next;

    src += "interface J" + n + "\n"
      "  fun a(): (" + j + ", " + j + ", " + j + ")\n";

    for(int m = 0; (i == 6) && (m < 300); m++)
      src += "  fun e" + std::to_string(m) +
        "(" + params + "): None\n";

    src += "class K" + n + "\n"
      "  fun a(): (" + k + ", " + k + ", " + k + ") => a()\n";

    for(int m = 0; (i == 6) && (m < 300); m++)
      src += "  fun e" + std::to_string(m) +
        "(" + params + "): None => None\n";
  }

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_frame_exact(0, "String val is not a subtype of U8 val"));
}

// A program in which C2 has two methods that don't match I2. `z` fails only
// because C3 doesn't match I3. `w` has the given signatures.
static std::string wrong_w_after_z(const char* super_w, const char* sub_w)
{
  return std::string(
    "type U8OrU16 is (U8 | U16)\n"
    "trait T1\n"
    "interface E0[A]\n"
    "interface G[A]\n"
    "  fun g(): A\n"
    "class Cell[A]\n"
    "  fun f(): None => None\n"
    "interface J\n"
    "  fun f(): None\n"
    "interface I1\n"
    "  fun a(): I2\n"
    "interface I2\n"
    "  fun z(): I3\n"
    "  fun ") + super_w + "\n" +
    "interface I3\n"
    "  fun c(): U8\n"
    "class C1\n"
    "  fun a(): C2 => C2\n"
    "class C2\n"
    "  fun z(): C3 => C3\n"
    "  fun " + sub_w + "\n" +
    "class C3\n"
    "  fun c(): String => \"\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I1 = C1\n";
}

// For methods `w` that fail whatever the methods of any interface are.
class ErrorNamesWTest: public PassTest
{
  protected:
    void check_error(const char* super_w, const char* sub_w)
    {
      std::string src = wrong_w_after_z(super_w, sub_w);
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
      DO(check_frame_exact(0,
        "C2 ref is not a subtype of I2 ref: "
        "method 'w' has an incompatible signature"));
    }
};

TEST_F(ErrorNamesWTest, AWrongTupleElement)
{
  DO(check_error("w(): (U8, U8)", "w(): (U8, String) => (0, \"\")"));
}

TEST_F(ErrorNamesWTest, AWrongTupleSize)
{
  DO(check_error("w(): (U8, U8)", "w(): (U8, U8, U8) => (0, 0, 0)"));
}

TEST_F(ErrorNamesWTest, AWrongMemberOfAnIntersection)
{
  DO(check_error("w(): (Any val & J val)", "w(): Cell[U8] => w()"));
}

TEST_F(ErrorNamesWTest, NoFittingMemberOfAUnion)
{
  DO(check_error("w(): (U8 | U16)", "w(): String => \"\""));
}

TEST_F(ErrorNamesWTest, NoFittingTupleOfAUnion)
{
  DO(check_error("w(): ((U8, U8) | (U16, U16))",
    "w(): (U8, String) => (0, \"\")"));
}

// The result fits, so the error is about the parameter.
TEST_F(ErrorNamesWTest, AWrongParameterAfterAFittingUnion)
{
  DO(check_error("w(p: U8): (U8 | J)", "w(p: String): U8 => 0"));
}

// All members are of another kind.
TEST_F(ErrorNamesWTest, NoFittingKindInAUnion)
{
  DO(check_error("w(): ((U8, U8) | None)", "w(): String => \"\""));
}

TEST_F(ErrorNamesWTest, ATupleForAClass)
{
  DO(check_error("w(): String", "w(): (String, String) => (\"\", \"\")"));
}

TEST_F(ErrorNamesWTest, AWrongTypeArgument)
{
  DO(check_error("w(): Cell[U8]", "w(): Cell[String] => w()"));
}

TEST_F(ErrorNamesWTest, AWrongTypeArgumentCapability)
{
  DO(check_error("w(): Cell[String box]", "w(): Cell[String val] => w()"));
}

TEST_F(ErrorNamesWTest, AnInterfaceForAClassTypeArgument)
{
  DO(check_error("w(): Cell[Cell[U8]]", "w(): Cell[J] => w()"));
}

TEST_F(ErrorNamesWTest, AWrongParameterCount)
{
  DO(check_error("w()", "w(x: U8) => None"));
}

TEST_F(ErrorNamesWTest, AWrongConstraint)
{
  DO(check_error("w[T: Cell[U8]]()", "w[T: Cell[String]]() => None"));
}

TEST_F(ErrorNamesWTest, AConstraintOfAnotherCapability)
{
  DO(check_error("w[T: Cell[U8] ref]()", "w[T: Cell[U8] box]() => None"));
}

TEST_F(ErrorNamesWTest, AWrongParameterWithATypeParameter)
{
  DO(check_error("w[T](p: U8)", "w[T](p: String) => None"));
}

TEST_F(ErrorNamesWTest, AWrongParameterAfterAWiderConstraint)
{
  DO(check_error("w[T: U8](p: U8)", "w[T: Any val](p: String) => None"));
}

TEST_F(ErrorNamesWTest, AWrongParameterAfterAFittingCapability)
{
  DO(check_error("w(p: U8): Cell[U8] box", "w(p: String): Cell[U8] => w(p)"));
}

TEST_F(ErrorNamesWTest, AClassForAnotherTypeArgument)
{
  DO(check_error("w(): Cell[Any ref]", "w(): Cell[Cell[U8]] => w()"));
}

TEST_F(ErrorNamesWTest, AConstraintOfOnlyCapabilities)
{
  DO(check_error("w[T: #share]()", "w[T: Any #share]() => None"));
}

TEST_F(ErrorNamesWTest, AConstraintWithoutTheWrongCapability)
{
  DO(check_error("w[T: Cell[U8] ref]()", "w[T: #share]() => None"));
}

// No type argument fits the constraint of `v`, so `v` matches.
TEST_F(ErrorNamesWTest, AWrongResultAfterAMethodThatNothingCanCall)
{
  DO(check_error("v[T: (U8 & U16)](): U8\n  fun w(): U8",
    "v[T: (U8 & U16)](): String => \"\"\n  fun w(): String => \"\""));
}

TEST_F(ErrorNamesWTest, AWrongPartial)
{
  DO(check_error("w()", "w() ? => error"));
}

TEST_F(ErrorNamesWTest, AWrongReceiver)
{
  DO(check_error("box w()", "ref w() => None"));
}

TEST_F(ErrorNamesWTest, AMissingDefaultArgument)
{
  DO(check_error("w(p: U8 = 0)", "w(p: U8) => None"));
}

// For methods `w` that stay behind `z`.
class ErrorNamesZTest: public PassTest
{
  protected:
    void check_error(const char* super_w, const char* sub_w)
    {
      std::string src = wrong_w_after_z(super_w, sub_w);
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
      DO(check_frame_exact(0,
        "C2 ref is not a subtype of I2 ref: "
        "method 'z' has an incompatible signature"));
    }
};

TEST_F(ErrorNamesZTest, AnInterfaceInAUnion)
{
  DO(check_error("w(): (U8 | J)", "w(): C3 => C3"));
}

// An error for `w` would also compare the methods of J, because it is about all
// the elements.
TEST_F(ErrorNamesZTest, AWrongTupleElementWithAnInterface)
{
  DO(check_error("w(): (U8, J)", "w(): (String, C3) => (\"\", C3)"));
}

// An error for `w` would also compare the methods of J.
TEST_F(ErrorNamesZTest, AnInterfaceOfTheWrongCapability)
{
  DO(check_error("w(): J val", "w(): C3 ref => C3"));
}

// An error is about the type arguments first.
TEST_F(ErrorNamesZTest, AnInterfaceInAClassOfTheWrongCapability)
{
  DO(check_error("w(): Cell[J] val", "w(): Cell[C3] box => w()"));
}

// Finding out if Cell provides T1 can take exponential time.
TEST_F(ErrorNamesZTest, AWrongParameterAfterATrait)
{
  DO(check_error("w(p: U8): T1", "w(p: String): Cell[U8] => w(p)"));
}

TEST_F(ErrorNamesZTest, AnInterfaceForAnotherTypeArgument)
{
  DO(check_error("w(): Cell[Any ref]", "w(): Cell[J] => w()"));
}

TEST_F(ErrorNamesZTest, AWrongParameterAfterAUnionTypeArgument)
{
  DO(check_error("w(p: U8): Cell[(U8 | U16)]",
    "w(p: String): Cell[U8] => w(p)"));
}

TEST_F(ErrorNamesZTest, AUnionTypeArgument)
{
  DO(check_error("w(): Cell[U8]", "w(): Cell[(U8 | U16)] => w()"));
}

// An error for `w` would also compare Cell with G.
TEST_F(ErrorNamesZTest, AWrongParameterAfterAUnionWithAnInterface)
{
  DO(check_error("w(p: U8): (G[U8] | Cell[U8])",
    "w(p: String): Cell[U8] => w(p)"));
}

// The same, because an error for a tuple compares equal elements too.
TEST_F(ErrorNamesZTest, AWrongTupleElementAfterEqualUnions)
{
  DO(check_error("w(): ((G[U8] | Cell[U8]), U8)",
    "w(): ((G[U8] | Cell[U8]), String) => w()"));
}

// Only the parameter of `w` is wrong, and that's because of a method of G.
TEST_F(ErrorNamesZTest, ATupleForAnInterfaceWithoutMethods)
{
  DO(check_error("w(p: Cell[U8]): Any val",
    "w(p: G[U8]): (U8, U8) => (0, 0)"));
}

// As the test before it.
TEST_F(ErrorNamesZTest, TypeArgumentsOfAnInterfaceWithoutMethods)
{
  DO(check_error("w(p: Cell[U8]): E0[U8]",
    "w(p: G[U8]): E0[String] => w(p)"));
}

TEST_F(ErrorNamesZTest, TypeArgumentsOfAnInterface)
{
  DO(check_error("w(): G[U8]", "w(): G[String] => w()"));
}

// The parameter is wrong, but ponyc doesn't look inside the alias before it.
TEST_F(ErrorNamesZTest, AnAliasBeforeAWrongParameter)
{
  DO(check_error("w(p: U8): U8OrU16", "w(p: String): U8 => 0"));
}

TEST_F(ErrorNamesZTest, SpecializationsOfTheSupertype)
{
  DO(check_error(
    "w[T: Any val](): U8 iftype T <: U8 => 0\n"
    "  fun w[T: Any val](): U8 => 0",
    "w[T: Any val](): String => \"\""));
}

TEST_F(ErrorNamesZTest, SpecializationsOfTheSubtype)
{
  DO(check_error("w[T: Any val](): U8",
    "w[T: Any val](): String iftype T <: U8 => \"\"\n"
    "  fun w[T: Any val](): String => \"\""));
}

// Reifying a viewpoint on a type parameter with a capability set reports the
// failing instantiation without printing a synthetic tuple (#8156).
TEST_F(SubTypeTest, ViewpointSubtypeErrorNamesFailingInstanceNotSyntheticTuple)
{
  // Arrow against arrow inside a real tuple.
  {
    const char* src =
      "class Cell[A]\n"
      "  var item: A\n"
      "  new create(a: A) => item = consume a\n"
      "primitive Example\n"
      "  fun f[A: Any #read](c: Cell[A] box): (val->A, val->A) =>\n"
      "    (c.item, c.item)\n";

    const char* errs[] = {"function body isn't the result type", NULL};
    const char* frame0[] = {
      "function return type: (val->A #read, val->A #read)",
      "function body type: (box->A #read, box->A #read)",
      "A box is not a subtype of A val: when the type argument is ref, "
        "box is not a subcap of val",
      "box->A #read is not a subtype of val->A #read: "
        "box->A ref is not a subtype of val->A ref",
      "A box is not a subtype of A val: when the type argument is ref, "
        "box is not a subcap of val",
      "box->A #read is not a subtype of val->A #read: "
        "box->A ref is not a subtype of val->A ref",
      "(box->A #read, box->A #read) is not a "
        "pairwise subtype of (val->A #read, val->A #read)",
      NULL
    };
    const char** frames[] = {frame0, NULL};

    DO(test_expected_error_frames(src, "expr", errs, frames));
  }

  // Arrow against type parameter in an invariant type argument.
  {
    TearDown();
    SetUp();

    const char* src =
      "class Boxed[B]\n"
      "primitive Example\n"
      "  fun f[A: Any #read]() =>\n"
      "    let x: Boxed[val->A] = Boxed[val->A]\n"
      "    let y: Boxed[A] = x\n";

    const char* errs[] = {"right side must be a subtype of left side", NULL};
    const char* frame0[] = {
      "A val is not a subtype of A ref: when the type argument is ref, "
        "val is not a subcap of ref",
      "val->A #read is not a subtype of A #read: "
        "val->A ref is not a subtype of A ref",
      "Boxed[val->A #read] ref has different type arguments than "
        "Boxed[A #read] ref^",
      "this might be possible if either Boxed[val->A #read] ref or "
        "Boxed[A #read] ref^ were an interface rather than a concrete type",
      NULL
    };
    const char** frames[] = {frame0, NULL};

    DO(test_expected_error_frames(src, "expr", errs, frames));
  }

  // Arrow against arrow in an invariant type argument.
  {
    TearDown();
    SetUp();

    const char* src =
      "class Boxed[B]\n"
      "primitive Example\n"
      "  fun f[A: Any #read]() =>\n"
      "    let x: Boxed[box->A] = Boxed[box->A]\n"
      "    let y: Boxed[val->A] = x\n";

    const char* errs[] = {"right side must be a subtype of left side", NULL};
    const char* frame0[] = {
      "A box is not a subtype of A val: when the type argument is ref, "
        "box is not a subcap of val",
      "box->A #read is not a subtype of val->A #read: "
        "box->A ref is not a subtype of val->A ref",
      "Boxed[box->A #read] ref has different type arguments than "
        "Boxed[val->A #read] ref^",
      "this might be possible if either Boxed[box->A #read] ref or "
        "Boxed[val->A #read] ref^ were an interface rather than a concrete "
        "type",
      NULL
    };
    const char** frames[] = {frame0, NULL};

    DO(test_expected_error_frames(src, "expr", errs, frames));
  }

  // Arrow against a type parameter constraint.
  {
    TearDown();
    SetUp();

    const char* src =
      "class Need[T, B: T]\n"
      "primitive Example\n"
      "  fun f[A: Any #read]() =>\n"
      "    let x: Need[A, box->A] = Need[A, box->A]\n";

    const char* errs[] = {
      "type argument is outside its constraint",
      "type argument is outside its constraint",
      NULL
    };
    const char* frame0[] = {
      "argument: box->A #read",
      "constraint: A #read",
      "A box is not a subtype of A ref: when the type argument is ref, "
        "box is not a subcap of ref",
      "box->A #read is not in constraint A #read: "
        "box->A ref is not in constraint A ref",
      NULL
    };
    const char** frames[] = {frame0, frame0, NULL};

    DO(test_expected_error_frames(src, "expr", errs, frames));
  }
}

TEST_F(SubTypeTest, DropsOneMemberIndeterminateReverseSubtype)
{
  const char* defs =
    "interface Super[A: Any #any]\n"
    "  fun f(): Super[Array[A] val]\n"
    "interface Sub[A: Any #any] is Super[A]\n"
    "  fun f(): Sub[Array[A] val]\n"
    "interface Extra1\n"
    "  fun e1()\n"
    "interface Extra2\n"
    "  fun e2()\n"
    "interface Bottom[A: Any #any] is Sub[A]\n"
    "  fun f(): Sub[Array[A] val]\n"
    "  fun extra()\n"
    "class Impl[A: Any #any] is Bottom[A]\n"
    "  new create() => None\n"
    "  fun f(): Sub[Array[A] val] => Impl[Array[A] val]\n"
    "  fun extra() => None\n"
    "class Impl2[A: Any #any] is Super[A]\n"
    "  new create() => None\n"
    "  fun f(): Super[Array[A] val] => Impl2[Array[A] val]\n"
    "class Foo\n"
    "  new ref create() => None\n";

  // Direct API checks.
  {
    std::string src = std::string(defs) +
      "type IndetUnion is (Sub[U8] val | Super[U8] val)\n"
      "type AliasA is (Sub[U8] val | Super[U8] val | Impl[U8] iso^)\n"
      "class User\n"
      "  fun f[X: (Super[U8] val | U8 val)](\n"
      "    s: Sub[U8] val, t: Super[U8] val, u: IndetUnion,\n"
      "    ub: (IndetUnion | Any box),\n"
      "    ub_keep: (IndetUnion | Any box | Foo tag),\n"
      "    ub_surv: (IndetUnion | Foo tag),\n"
      "    ub_one: (IndetUnion | Impl[U8] iso^),\n"
      "    ub_one_u: (AliasA | Bottom[U8] iso^),\n"
      "    ut: ((IndetUnion | Any box), IndetUnion),\n"
      "    su: (Sub[U8] val | U8 val), tu: (Super[U8] val | U16 val),\n"
      "    si: (Sub[U8] val & Extra1 val), ti: (Super[U8] val & Extra2 val),\n"
      "    st: (Sub[U8] val, U8 val), tt: (Super[U8] val, U8 val),\n"
      "    m_def: (Sub[U8] val | X), other_u: (Super[U8] val | U8 val),\n"
      "    m_ind: (Sub[U8] val | Impl2[U8] val),\n"
      "    dropped_u: (Sub[U8] val | Super[U8] val | Any box | Foo tag)) =>\n"
      "    None\n";
    DO(test_compile(src.c_str(), "expr"));
    ast_t* fn = lookup_member("User", "f");
    ASSERT_NE(fn, (void*)NULL);
    ast_t* params = ast_childidx(fn, 3);
    ast_t* sub_t = ast_childidx(ast_childidx(params, 0), 1);
    ast_t* super_t = ast_childidx(ast_childidx(params, 1), 1);
    ast_t* u_t = ast_childidx(ast_childidx(params, 2), 1);
    ast_t* ub_t = ast_childidx(ast_childidx(params, 3), 1);
    ast_t* ub_keep_t = ast_childidx(ast_childidx(params, 4), 1);
    ast_t* ub_surv_t = ast_childidx(ast_childidx(params, 5), 1);
    ast_t* ub_one_t = ast_childidx(ast_childidx(params, 6), 1);
    ast_t* ub_one_u_t = ast_childidx(ast_childidx(params, 7), 1);
    ast_t* ut_t = ast_childidx(ast_childidx(params, 8), 1);
    ast_t* su_t = ast_childidx(ast_childidx(params, 9), 1);
    ast_t* tu_t = ast_childidx(ast_childidx(params, 10), 1);
    ast_t* si_t = ast_childidx(ast_childidx(params, 11), 1);
    ast_t* ti_t = ast_childidx(ast_childidx(params, 12), 1);
    ast_t* st_t = ast_childidx(ast_childidx(params, 13), 1);
    ast_t* tt_t = ast_childidx(ast_childidx(params, 14), 1);
    ast_t* m_def_t = ast_childidx(ast_childidx(params, 15), 1);
    ast_t* other_u_t = ast_childidx(ast_childidx(params, 16), 1);
    ast_t* m_ind_t = ast_childidx(ast_childidx(params, 17), 1);
    ast_t* dropped_u_t = ast_childidx(ast_childidx(params, 18), 1);

    // Sub <: Super is definite true, Super <: Sub is indeterminate: must not
    // drop Sub, and must report indeterminate.
    bool indet = false;
    ASSERT_FALSE(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE,
      sub_t, super_t, &indet, &opt));
    ASSERT_TRUE(indet);

    indet = false;
    ASSERT_FALSE(typeexpr_drops_member_noting_indeterminate(TK_ISECTTYPE,
      super_t, sub_t, &indet, &opt));
    ASSERT_TRUE(indet);

    // Multi-member 3-valued logic: both m_def <: other_u and m_ind <: super_t
    // pass the whole-type fast path and enter the multi-member loop.
    // For m_def vs other_u, Sub is indeterminate and X is definitely not
    // dropped by any single member of other_u, settling to definite false.
    ASSERT_EQ(ast_id(m_def_t), TK_UNIONTYPE);
    ASSERT_EQ(ast_childcount(m_def_t), (size_t)2);
    indet = false;
    ASSERT_FALSE(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE,
      m_def_t, other_u_t, &indet, &opt));
    ASSERT_FALSE(indet);

    // For m_ind vs super_t, Impl2 is dropped by Super and Sub is indeterminate,
    // settling to indeterminate.
    ASSERT_EQ(ast_id(m_ind_t), TK_UNIONTYPE);
    ASSERT_EQ(ast_childcount(m_ind_t), (size_t)2);
    indet = false;
    ASSERT_FALSE(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE,
      m_ind_t, super_t, &indet, &opt));
    ASSERT_TRUE(indet);

    // type_join must report a conflict (NULL) on indeterminate subsumption:
    // direct, append_one_to_union, append_one_to_isect, and tuple-to-tuple.
    ASSERT_EQ(type_join(&opt, TK_UNIONTYPE, false, sub_t, super_t),
      (void*)NULL);
    ASSERT_EQ(type_join(&opt, TK_ISECTTYPE, false, super_t, sub_t),
      (void*)NULL);
    ASSERT_EQ(type_join(&opt, TK_UNIONTYPE, false, su_t, tu_t), (void*)NULL);
    ASSERT_EQ(type_join(&opt, TK_ISECTTYPE, false, si_t, ti_t), (void*)NULL);
    ASSERT_EQ(type_join(&opt, TK_ISECTTYPE, false, st_t, tt_t), (void*)NULL);

    // fold_as_value on a parameterless alias and on
    // ((IndetUnion | Any box), IndetUnion). Element 0 collapses to Any box, so
    // only element 1 makes the tuple undecided.
    indet = false;
    ast_t* folded_u = fold_as_value(u_t, &indet, &opt);
    ASSERT_TRUE(indet);
    if(folded_u != u_t)
      ast_free_unattached(folded_u);

    indet = false;
    ast_t* folded_ut = fold_as_value(ut_t, &indet, &opt);
    ASSERT_TRUE(indet);
    if(folded_ut != ut_t)
      ast_free_unattached(folded_ut);

    // The expr pass keeps both members of (IndetUnion | Any box), because a
    // constraint of Any box doesn't admit a val. As the type of a value, it's
    // Any box, and that's decided.
    ASSERT_EQ(ast_id(ub_t), TK_UNIONTYPE);
    indet = false;
    ast_t* folded_ub = fold_as_value(ub_t, &indet, &opt);
    ASSERT_FALSE(indet);
    ASSERT_EQ(ast_id(folded_ub), TK_NOMINAL);
    if(folded_ub != ub_t)
      ast_free_unattached(folded_ub);

    // (IndetUnion | Any box | Foo tag) drops IndetUnion under Any box while
    // leaving 2 members (Any box | Foo tag), without leaking child indet.
    ASSERT_EQ(ast_id(ub_keep_t), TK_UNIONTYPE);
    indet = false;
    ast_t* folded_ubk = fold_as_value(ub_keep_t, &indet, &opt);
    ASSERT_FALSE(indet);
    ASSERT_EQ(ast_id(folded_ubk), TK_UNIONTYPE);
    ASSERT_EQ(ast_childcount(folded_ubk), (size_t)2);
    if(folded_ubk != ub_keep_t)
      ast_free_unattached(folded_ubk);

    // (IndetUnion | Foo tag) keeps IndetUnion in place: surviving child
    // indeterminacy must propagate.
    ASSERT_EQ(ast_id(ub_surv_t), TK_UNIONTYPE);
    indet = false;
    ast_t* folded_ubs = fold_as_value(ub_surv_t, &indet, &opt);
    ASSERT_TRUE(indet);
    ASSERT_EQ(ast_id(folded_ubs), TK_UNIONTYPE);
    ASSERT_EQ(ast_childcount(folded_ubs), (size_t)2);
    if(folded_ubs != ub_surv_t)
      ast_free_unattached(folded_ubs);

    // The expr pass keeps both members of (IndetUnion | Impl[U8] iso^). As the
    // type of a value, only IndetUnion is left, and that's undecided.
    ASSERT_EQ(ast_id(ub_one_t), TK_UNIONTYPE);
    indet = false;
    ast_t* folded_ubo = fold_as_value(ub_one_t, &indet, &opt);
    ASSERT_TRUE(indet);
    ASSERT_EQ(ast_id(folded_ubo), TK_TYPEALIASREF);
    if(folded_ubo != ub_one_t)
      ast_free_unattached(folded_ubo);

    // (AliasA | Bottom[U8] iso^) folds AliasA to the indeterminate union
    // (Sub[U8] val | Super[U8] val) and collapses to that single survivor
    // TK_UNIONTYPE, preserving indeterminacy.
    ASSERT_EQ(ast_id(ub_one_u_t), TK_UNIONTYPE);
    indet = false;
    ast_t* folded_ubou = fold_as_value(ub_one_u_t, &indet, &opt);
    ASSERT_TRUE(indet);
    ASSERT_EQ(ast_id(folded_ubou), TK_UNIONTYPE);
    ASSERT_EQ(ast_childcount(folded_ubou), (size_t)2);
    if(folded_ubou != ub_one_u_t)
      ast_free_unattached(folded_ubou);

    // Surviving-member cleanup: (Sub | Super | Any box | Foo tag) drops Sub
    // and Super under Any box while keeping 2 members (Any box | Foo tag),
    // with indet == false.
    ASSERT_EQ(ast_id(dropped_u_t), TK_UNIONTYPE);
    indet = false;
    ast_t* folded_du = fold_as_value(dropped_u_t, &indet, &opt);
    ASSERT_FALSE(indet);
    ASSERT_EQ(ast_id(folded_du), TK_UNIONTYPE);
    ASSERT_EQ(ast_childcount(folded_du), (size_t)2);
    if(folded_du != dropped_u_t)
      ast_free_unattached(folded_du);
  }

  // Constructor-recovery target union (Sub | Super) must not silently collapse
  // to Super; it must report an indeterminate constructor-recovery error.
  {
    TearDown();
    SetUp();
    std::string src = std::string(defs) +
      "class User\n"
      "  fun test(): (Sub[U8] val | Super[U8] val) =>\n"
      "    Impl[U8]\n";
    TEST_ERRORS_1(src.c_str(),
      "can't determine whether this constructor call recovers: "
      "a check of its types stopped before it decided");
  }

  // Constructor-recovery target intersection (Sub & Super) must also report
  // indeterminate instead of collapsing to Sub.
  {
    TearDown();
    SetUp();
    std::string src = std::string(defs) +
      "class User\n"
      "  fun test(): (Sub[U8] val & Super[U8] val) =>\n"
      "    Impl[U8]\n";
    TEST_ERRORS_1(src.c_str(),
      "can't determine whether this constructor call recovers: "
      "a check of its types stopped before it decided");
  }

  // Same indeterminate alias referenced twice in one target exercises
  // newref_memo_t cache hits preserving indeterminacy.
  {
    TearDown();
    SetUp();
    std::string src = std::string(defs) +
      "type IndetIsect is (Sub[U8] val & Super[U8] val)\n"
      "type Both[X: Any #any] is ((IndetIsect & X) & IndetIsect)\n"
      "class User\n"
      "  fun bad(): Both[Any val] => Impl[U8]\n";
    TEST_ERRORS_1(src.c_str(),
      "can't determine whether this constructor call recovers: "
      "a check of its types stopped before it decided");
  }

  // Parameterized collapsing union (not pre-folded by pass_expr) and
  // collapsing intersection collapse cleanly and recover without error.
  {
    TearDown();
    SetUp();
    std::string src = std::string(defs) +
      "type CollapseU[X: Any #any] is (Sub[U8] val | Super[U8] val | X)\n"
      "class User\n"
      "  fun test_u(): CollapseU[Any val] => Impl[U8]\n"
      "  fun test_i(): (Sub[U8] val & Super[U8] val & Bottom[U8] val) =>\n"
      "    Impl[U8]\n";
    TEST_COMPILE(src.c_str());
  }

  // Valid programs where an indeterminate pair coexists with an unrelated
  // member (Foo ref), or where all target caps are non-lifting (ref): neither
  // can collapse to a lifting target, so direct-fit calls must compile.
  {
    TearDown();
    SetUp();
    std::string src = std::string(defs) +
      "class User\n"
      "  fun test() =>\n"
      "    let x: (Sub[U8] val | Super[U8] val | Foo ref) = Foo\n"
      "    let y: ((Sub[U8] val & Super[U8] val) | Foo ref) = Foo\n"
      "    let r1: (Sub[U8] ref | Super[U8] ref) = Impl[U8]\n"
      "    let r2: (Sub[U8] ref & Super[U8] ref) = Impl[U8]\n";
    TEST_COMPILE(src.c_str());
  }

  // The compiler can't tell whether Sub[U8] val is redundant in the type of
  // this `if`, so it reports that instead of silently dropping it.
  {
    TearDown();
    SetUp();
    std::string src = std::string(defs) +
      "class User\n"
      "  fun test(b: Bool, s: Sub[U8] val, t: Super[U8] val): Super[U8] val =>\n"
      "    if b then s else t end\n";
    const char* errs[] = {"can't find the type of this expression: ponyc can't "
      "tell whether (Sub[U8 val] val^ | Super[U8 val] val^) has a member that "
      "is a subtype of another one", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

// Under closed sound refutation (is_subtype_noting_guard and
// is_eqtype_exact_noting_guard), imprecise lower bounds, cap-set dependent
// chains, capset_cover widening, uninhabited union-branch intersections, and
// uncallable struct constraints record an indeterminate stop rather than
// definite false, while plain nominal and unconstrained supertype parameters
// remain definite false.
TEST_F(SubTypeTest, ClosedRefutationIsSoundForNarrowedSuperTypeparam)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "trait val T3\n"
    "trait TCap\n"
    "struct SStruct\n"
    "  var v: U8 = 0\n"
    "class CPlain\n"
    "class val C is (T1 & T2)\n"
    "class val COnlyT1 is T1\n"
    "class val D is T1\n"
    "type AnyAlias is Any\n"
    "class val Box[T: Any #any]\n"
    "interface val IPlain\n"
    "  fun f[A: C val](x: D val): A\n"
    "interface val IUnconstrained\n"
    "  fun f[A: Any #any](x: D val): A\n"
    "interface val IBareAnyAlias\n"
    "  fun f[A: #any](x: D val): A!\n"
    "interface val IAnyAliasMod\n"
    "  fun f[A: AnyAlias #any](x: D val): A!\n"
    "interface val IIsect\n"
    "  fun f[A: ((C | D) & T2)](x: C): A\n"
    "interface val ICapIsect\n"
    "  fun f[A: (C #any & Any val)](x: C): A\n"
    "interface val IUnionEqSame\n"
    "  fun f[B: C val, A: (C val | B)](x: Box[C]): Box[A]\n"
    "interface val IUnionEqDiff\n"
    "  fun f[A: (C val | D val)](x: Box[C]): Box[A]\n"
    "interface val ITransitive\n"
    "  fun f[B: ((C val | D val) & T2 val), A: B](x: C val): A\n"
    "interface val IIntermAlias\n"
    "  fun f[B: (CPlain iso | (D val & T2 val)),\n"
    "    A: (B! | CPlain tag)](x: CPlain tag): A\n"
    "interface val ICapDepSub\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): Y\n"
    "interface val ICapDepSubSame\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): Z\n"
    "interface val ICapDepEq\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Box[Z]): Box[Y]\n"
    "interface val IMod\n"
    "  fun f[A: CPlain iso](x: CPlain tag): A!\n"
    "interface val ICapCover\n"
    "  fun f[A: (TCap #any & (Any ref | Any val))](a: A):\n"
    "    (TCap ref | TCap val)\n"
    "interface val IUninhabitedBranch\n"
    "  fun f[A: (COnlyT1 val | D val), X: ((A & T2 val) | T3 val)]\n"
    "    (x: X): T3 val\n"
    "interface val IStructMethod\n"
    "  fun f[A: SStruct ref](): U8\n"
    "class val SPlain\n"
    "  fun f[A: C val](x: D val): D val => x\n"
    "class val SUnconstrained\n"
    "  fun f[A: Any #any](x: D val): D val => x\n"
    "class val SBareAnyAlias\n"
    "  fun f[A: #any](x: D val): D val => x\n"
    "class val SAnyAliasMod\n"
    "  fun f[A: AnyAlias #any](x: D val): D val => x\n"
    "class val SIsect\n"
    "  fun f[A: ((C | D) & T2)](x: C): C => x\n"
    "class val SCapIsect\n"
    "  fun f[A: (C #any & Any val)](x: C): C => x\n"
    "class val SUnionEqSame\n"
    "  fun f[B: C val, A: (C val | B)](x: Box[C]): Box[C] => x\n"
    "class val SUnionEqDiff\n"
    "  fun f[A: (C val | D val)](x: Box[C]): Box[C] => x\n"
    "class val STransitive\n"
    "  fun f[B: ((C val | D val) & T2 val), A: B](x: C val): C val => x\n"
    "class val SIntermAlias\n"
    "  fun f[B: (CPlain iso | (D val & T2 val)),\n"
    "    A: (B! | CPlain tag)](x: CPlain tag): CPlain tag\n"
    "  => x\n"
    "class val SCapDepSub\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): Z => z\n"
    "class val SCapDepEq\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Box[Z]): Box[Z] => z\n"
    "class val SMod\n"
    "  fun f[A: CPlain iso](x: CPlain tag): CPlain tag => x\n"
    "class val SCapCover\n"
    "  fun f[A: (TCap #any & (Any ref | Any val))](a: A): A => a\n"
    "class val SUninhabitedBranch\n"
    "  fun f[A: (COnlyT1 val | D val), X: ((A & T2 val) | T3 val)]\n"
    "    (x: X): X => x\n"
    "class val SStructMethod\n"
    "  fun f[A: SStruct ref](): String => \"no\"\n"
    "class Holder\n"
    "  let p_s: SPlain val = SPlain\n"
    "  let p_i: IPlain val\n"
    "  let u_s: SUnconstrained val = SUnconstrained\n"
    "  let u_i: IUnconstrained val\n"
    "  let ba_s: SBareAnyAlias val = SBareAnyAlias\n"
    "  let ba_i: IBareAnyAlias val\n"
    "  let aa_s: SAnyAliasMod val = SAnyAliasMod\n"
    "  let aa_i: IAnyAliasMod val\n"
    "  let is_s: SIsect val = SIsect\n"
    "  let is_i: IIsect val\n"
    "  let cs_s: SCapIsect val = SCapIsect\n"
    "  let cs_i: ICapIsect val\n"
    "  let ues_s: SUnionEqSame val = SUnionEqSame\n"
    "  let ues_i: IUnionEqSame val\n"
    "  let ued_s: SUnionEqDiff val = SUnionEqDiff\n"
    "  let ued_i: IUnionEqDiff val\n"
    "  let tr_s: STransitive val = STransitive\n"
    "  let tr_i: ITransitive val\n"
    "  let ia_s: SIntermAlias val = SIntermAlias\n"
    "  let ia_i: IIntermAlias val\n"
    "  let cds_s: SCapDepSub val = SCapDepSub\n"
    "  let cds_i: ICapDepSub val\n"
    "  let cds_same_i: ICapDepSubSame val\n"
    "  let cde_s: SCapDepEq val = SCapDepEq\n"
    "  let cde_i: ICapDepEq val\n"
    "  let mod_s: SMod val = SMod\n"
    "  let mod_i: IMod val\n"
    "  let cc_s: SCapCover val = SCapCover\n"
    "  let cc_i: ICapCover val\n"
    "  let ub_s: SUninhabitedBranch val = SUninhabitedBranch\n"
    "  let ub_i: IUninhabitedBranch val\n"
    "  let st_s: SStructMethod val = SStructMethod\n"
    "  let st_i: IStructMethod val\n"
    "  new create(p: IPlain val, u: IUnconstrained val,\n"
    "    ba: IBareAnyAlias val, aa: IAnyAliasMod val, is': IIsect val,\n"
    "    cs: ICapIsect val, ues: IUnionEqSame val, ued: IUnionEqDiff val,\n"
    "    tr: ITransitive val, ia: IIntermAlias val, cds: ICapDepSub val,\n"
    "    cds_same: ICapDepSubSame val, cde: ICapDepEq val, m: IMod val,\n"
    "    cc: ICapCover val, ub: IUninhabitedBranch val,\n"
    "    st: IStructMethod val)\n"
    "  =>\n"
    "    p_i = p; u_i = u; ba_i = ba; aa_i = aa; is_i = is'; cs_i = cs\n"
    "    ues_i = ues; ued_i = ued; tr_i = tr; ia_i = ia; cds_i = cds\n"
    "    cds_same_i = cds_same; cde_i = cde; mod_i = m; cc_i = cc; ub_i = ub\n"
    "    st_i = st\n";

  TEST_COMPILE(src);

  auto check = [&](const char* s, const char* i, bool expect_stopped)
  {
    // Verify with subtype_kept active that plain is_subtype does not poison
    // subsequent closed sound_refutation queries on the same pair, and that
    // sound_refutation results reuse cleanly in the reverse order.
    subtype_kept_start(0);
    EXPECT_FALSE(is_subtype(type_of(s), type_of(i), NULL, &opt))
      << s << " <: " << i;
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of(s), type_of(i), &stopped, &opt);
    EXPECT_FALSE(ok) << s << " <: " << i;
    EXPECT_EQ(expect_stopped, stopped) << s << " <: " << i;
    subtype_kept_stop();

    subtype_kept_start(0);
    stopped = false;
    ok = is_subtype_noting_guard(type_of(s), type_of(i), &stopped, &opt);
    EXPECT_FALSE(ok) << s << " <: " << i;
    EXPECT_EQ(expect_stopped, stopped) << s << " <: " << i;
    EXPECT_FALSE(is_subtype(type_of(s), type_of(i), NULL, &opt))
      << s << " <: " << i;
    subtype_kept_stop();
  };

  // Plain nominal, unconstrained, #any!, and AnyAlias! remain definite false.
  check("p_s", "p_i", false);
  check("u_s", "u_i", false);
  check("ba_s", "ba_i", false);
  check("aa_s", "aa_i", false);

  // Narrowed intersection, transitive chain, modified B! inside union, and
  // cap-set dependent Z: C #read / Y: Z (both sub and eq) stop as indeterminate
  // under sound refutation.
  check("is_s", "is_i", true);
  check("tr_s", "tr_i", true);
  check("ia_s", "ia_i", true);
  check("cds_s", "cds_i", true);
  check("cde_s", "cde_i", true);

  // Capset_cover widening ({ref, val} -> #read), uninhabited union-branch
  // intersection under CHECK_CAP_SUB, and uncallable struct constraints must
  // stop as indeterminate under sound refutation.
  check("cc_s", "cc_i", true);
  check("ub_s", "ub_i", true);
  check("st_s", "st_i", true);

  // Exact lower bounds are proved directly rather than stopped.
  {
    bool stopped = false;
    ASSERT_TRUE(is_subtype_noting_guard(type_of("cs_s"), type_of("cs_i"),
      &stopped, &opt));
    ASSERT_FALSE(stopped);
    ASSERT_TRUE(is_subtype_noting_guard(type_of("mod_s"), type_of("mod_i"),
      &stopped, &opt));
    ASSERT_FALSE(stopped);

    // With A: (C val | B) and B: C val, A can only be a C val.
    ASSERT_TRUE(is_subtype_noting_guard(type_of("ues_s"), type_of("ues_i"),
      &stopped, &opt));
    ASSERT_FALSE(stopped);
  }

  // A type argument for A: (C val | D val) can be a D val.
  check("ued_s", "ued_i", false);

  // is_eqtype_exact_noting_guard also enables closed sound refutation (here
  // ICapDepSub <: ICapDepSubSame holds while the reverse stops on Z <: Y).
  {
    bool stopped = false;
    ASSERT_FALSE(is_eqtype_exact_noting_guard(type_of("cds_same_i"),
      type_of("cds_i"), &stopped, &opt));
    ASSERT_TRUE(stopped);
  }
}

// Closed concrete_rules_out inside an open outer subtype query enables sound
// refutation locally, so an open outer query cannot rule out a concrete union
// member whose closed subtype check against an interface is indeterminate.
TEST_F(SubTypeTest, ClosedConcreteRulesOutInsideOpenQueryEnablesSoundRefutation)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "class val C is (T1 & T2)\n"
    "class val D is T1\n"
    "interface val Large\n"
    "  fun f[A: ((C | D) & T2)](x: C): A\n"
    "class val CC[T: Any val]\n"
    "  fun f[A: ((C | D) & T2)](x: C): A => error\n"
    "class val DD\n"
    "  fun f[A: ((C | D) & T2)](x: C): C => x\n"
    "primitive P\n"
    "  fun bad[T: Any val, X: ((CC[T] val | DD val) & Large val)](x: X):\n"
    "    CC[T] val\n"
    "  =>\n"
    "    x\n";
  TEST_ERRORS_1(src, "function body isn't the result type");
}

// Closed sound refutation stops as indeterminate on uninhabited or imprecise
// constraint, bound, capability, and viewpoint shapes, while unconstrained
// chains and inhabited failing choices stay definite false.
TEST_F(SubTypeTest, ClosedSoundRefutationEdgeCases)
{
  const char* src =
    "trait val T1\n"
    "trait val T2\n"
    "trait val T3\n"
    "class CPlain\n"
    "class DPlain\n"
    "class EPlain\n"
    "class val C is (T1 & T2)\n"
    "  fun id(): U8 => 1\n"
    "class val D is T1\n"
    "class D2 is T2\n"
    "class Boxed\n"
    "  new create() => None\n"
    "class BoxRec[T: Any #any] is T3\n"
    "interface HasCreate\n"
    "  new create()\n"
    "type Id[T: Any #any] is T\n"
    "type AliasB is ((Any ref | Any val) & Any val)\n"
    "type Outer[T: Any #any] is (AliasB | T)\n"
    "type RecArrow[T: Any #any] is (T | BoxRec[RecArrow[T]] ref)\n"
    "interface val HasId[T: Any val]\n"
    "  fun id(): T\n"
    "interface IRef\n"
    "  fun ref m(): U8\n"
    "interface val I1\n"
    "  fun a(): U8\n"
    "interface val I2\n"
    "  fun b(): U8\n"
    "interface I12\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    // Uninhabited CHECK_CAP_SUB intersections (whole and per-choice) and
    // pre_boundary_local_refutes.
    "interface val IUninhabSingle\n"
    "  fun f[X: ((C val & D val) | T3 val)](x: X): T3 val\n"
    "class val SUninhabSingle\n"
    "  fun f[X: ((C val & D val) | T3 val)](x: X): X => x\n"
    "interface val IUninhabCap\n"
    "  fun f[X: (((CPlain ref | DPlain box) & (DPlain ref | CPlain box)) |\n"
    "    T3 val)](x: X): T3 val\n"
    "class val SUninhabCap\n"
    "  fun f[X: (((CPlain ref | DPlain box) & (DPlain ref | CPlain box)) |\n"
    "    T3 val)](x: X): X => x\n"
    "interface val IUninhabTuple[T: Any #any]\n"
    "  fun f[X: ((T & C val) | T3 val)](x: X): T3 val\n"
    "class val SUninhabTuple[T: Any #any]\n"
    "  fun f[X: ((T & C val) | T3 val)](x: X): X => x\n"
    "interface val IUninhabPreBound\n"
    "  fun f[X: ((C val & D val) | IRef ref)](x: X): IRef ref\n"
    "class val SUninhabPreBound\n"
    "  fun f[X: ((C val & D val) | IRef ref)](x: X): X => x\n"
    "interface val IPerChoiceCap\n"
    "  fun f[X: ((D2 ref | T3 val) & (T2 val | EPlain ref))](x: X): T3 val\n"
    "class val SPerChoiceCap\n"
    "  fun f[X: (D2 ref | T3 val)](x: X): X => x\n"
    "interface val IPerChoiceTuple[P1: Any #any, P2: Any #any]\n"
    "  fun f[X: ((P1 | T3 val) & (T2 val | P2))](x: X): T3 val\n"
    "class val SPerChoiceTuple[P1: Any #any]\n"
    "  fun f[X: (P1 | T3 val)](x: X): X => x\n"
    "interface val IPerChoiceInhab\n"
    "  fun f[X: ((D2 val | T3 val) & (T2 val | EPlain val))](x: X): T3 val\n"
    "class val SPerChoiceInhab\n"
    "  fun f[X: (D2 val | T3 val)](x: X): X => x\n"
    // Arrows, uninhabited intersections/unions, and B! that may collapse to
    // one concrete type.
    "interface val IConcrGen[W: Any #any]\n"
    "  fun f[X: W](): U8\n"
    "class val SConcrGen\n"
    "  fun f[X: (C val | C val)](): U8 => 1\n"
    "interface val IConcrArrowV\n"
    "  fun f[V: HasCreate val, B: (C ref | C val)](x: SConcrGen val):\n"
    "    IConcrGen[V->B] val\n"
    "class val SConcrArrowV\n"
    "  fun f[V: HasCreate val, B: (C ref | C val)](x: SConcrGen val):\n"
    "    SConcrGen val => x\n"
    "interface val IConcrArrowVal\n"
    "  fun f[B: (C ref | C val)](x: SConcrGen val): IConcrGen[val->B] val\n"
    "class val SConcrArrowVal\n"
    "  fun f[B: (C ref | C val)](x: SConcrGen val): SConcrGen val => x\n"
    "interface val IConcrUninhabIsect[T: Any #any]\n"
    "  fun f[X: ((T & T2 val) | C val)](): U8\n"
    "class val SConcrUninhabIsect\n"
    "  fun f[X: (C val | C val)](): U8 => 1\n"
    "interface val IConcrUninhabUnion\n"
    "  fun f[X: ((C val & T2 val) | (D val & T2 val))](): U8\n"
    "class val SConcrUninhabUnion\n"
    "  fun f[X: (C val | C val)](): U8 => 1\n"
    "interface val IConcrModTp\n"
    "  fun f[B: (CPlain iso | CPlain tag), X: B!](): U8\n"
    "class val SConcrModTp\n"
    "  fun f[B: (CPlain iso | CPlain tag),\n"
    "    X: (CPlain tag | CPlain tag)](): U8\n"
    "  => 1\n"
    "interface val IConcrModTpDup\n"
    "  fun f[B: (CPlain iso | CPlain tag), Y: B!, Z1: Y, Z2: Y,\n"
    "    X: (Z1 | Z2)](): U8\n"
    "class val SConcrModTpDup\n"
    "  fun f[B: (CPlain iso | CPlain tag), Y: B!, Z1: Y, Z2: Y,\n"
    "    X: (CPlain tag | CPlain tag)](): U8\n"
    "  => 1\n"
    // Speculative alias-keep rollback preserves narrowing imprecision.
    "interface val IKeptAlias\n"
    "  fun f[T: C #read, A: Outer[T]](a: A): C box\n"
    "class val SKeptAlias\n"
    "  fun f[T: C #read, A: Outer[T]](a: A): A => a\n"
    // Alias reaching a type parameter whose constraint is a union.
    "interface val IAliasUnion\n"
    "  fun f[E: C val, B: (C val | E), A: Id[B]](x: C val): A\n"
    "class val SAliasUnion\n"
    "  fun f[E: C val, B: (C val | E), A: Id[B]](x: C val): C val => x\n"
    // Uninhabited cap-incompatible intersection constraint is vacuous.
    "interface val IVacuousCapIsect[T: Any #any]\n"
    "  fun f[X: (T & T2 box)](x: X): T3 val\n"
    "class val SVacuousCapIsect[T: Any #any]\n"
    "  fun f[X: (T & T2 box)](x: X): X => x\n"
    // Cap-set dependent chain Z: CPlain #read, Y: Z against union and alias.
    "interface val ICapDepUnion\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): (Y | D val)\n"
    "class val SCapDepUnion\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): Z => z\n"
    "interface val ICapDepAlias\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): Id[Y]\n"
    "class val SCapDepAlias\n"
    "  fun f[Z: CPlain #read, Y: Z](z: Z): Z => z\n"
    // Unconstrained chain [B, Y: B] remains definite false.
    "interface val IUnconsChain\n"
    "  fun f[B, Y: B](x: D val): Y\n"
    "class val SUnconsChain\n"
    "  fun f[B, Y: B](x: D val): D val => x\n"
    // Viewpoint-arrow intersections in CHECK_CAP_EQ constraint position.
    "interface val GArr[T: Any #any]\n"
    "  fun f[X: T](): U8\n"
    "class val ImplArr\n"
    "  fun f[X: I12 #read](): U8 => 1\n"
    "interface val IArrowEq\n"
    "  fun f[V: Boxed #read](x: ImplArr val):\n"
    "    GArr[(V->I1 ref & V->I2 ref)] val\n"
    "class val SArrowEq\n"
    "  fun f[V: Boxed #read](x: ImplArr val): ImplArr val => x\n"
    "interface val GArr2[P: Any #any]\n"
    "  fun f[X: (I1 #read & P)](): U8\n"
    "interface val IArrowPartialEq\n"
    "  fun f[V: Boxed #read](x: ImplArr val):\n"
    "    GArr2[V->I2 ref] val\n"
    "class val SArrowPartialEq\n"
    "  fun f[V: Boxed #read](x: ImplArr val): ImplArr val => x\n"
    // Disjoint viewpoint-arrow intersection (V->CPlain ref & V->DPlain ref).
    "interface val IArrowDisjointG[P1: Any #any, P2: Any #any]\n"
    "  fun f[X: ((P1 & P2) | T3 val)](x: X): T3 val\n"
    "class val SArrowDisjointG\n"
    "  fun f[X: T3 val](x: X): T3 val => x\n"
    "interface val IArrowDisjoint\n"
    "  fun f[V: Boxed #read](x: SArrowDisjointG val):\n"
    "    IArrowDisjointG[V->CPlain ref, V->DPlain ref] val\n"
    "class val SArrowDisjoint\n"
    "  fun f[V: Boxed #read](x: SArrowDisjointG val):\n"
    "    SArrowDisjointG val => x\n"
    // Multi-member viewpoint-arrow intersection with distinct traits that is
    // uninhabited for every V in Boxed #read.
    "interface val IArrowMultiG[P1: Any #any*, P2: Any #any]\n"
    "  fun f[X: (P1 & P2)](x: X): T3 val\n"
    "interface val IArrowMulti\n"
    "  fun f[V: Boxed #read](x: SArrowDisjointG val):\n"
    "    IArrowMultiG[V->T1 ref, T2 iso] val\n"
    "class val SArrowMulti\n"
    "  fun f[V: Boxed #read](x: SArrowDisjointG val):\n"
    "    SArrowDisjointG val => x\n"
    // Tuple intersected with non-top viewpoint arrow is uninhabited.
    "interface val IArrowTuple\n"
    "  fun f[V: Boxed #read](x: SArrowDisjointG val):\n"
    "    IArrowDisjointG[(CPlain val, DPlain val), V->EPlain ref] val\n"
    "class val SArrowTuple\n"
    "  fun f[V: Boxed #read](x: SArrowDisjointG val):\n"
    "    SArrowDisjointG val => x\n"
    // Tuple, arrow, and aliased-typeparam narrowing loss in apply_cap.
    "interface val ITupleNarrow[P: Any #any]\n"
    "  fun f[X: (P & Any val)](x: X): (CPlain val, DPlain val)\n"
    "class val STupleNarrow[P: Any #any]\n"
    "  fun f[X: P](x: X): X => x\n"
    "interface val IArrowNarrowG[P: Any #any]\n"
    "  fun f[X: (P & Any val)](x: X): CPlain val\n"
    "class val SArrowNarrowG[P: Any #any]\n"
    "  fun f[X: (P & Any val)](x: X): X => x\n"
    "interface val IArrowNarrow\n"
    "  fun f[V: Boxed #read](x: SArrowNarrowG[V->CPlain ref] val):\n"
    "    IArrowNarrowG[V->CPlain ref] val\n"
    "class val SArrowNarrow\n"
    "  fun f[V: Boxed #read](x: SArrowNarrowG[V->CPlain ref] val):\n"
    "    SArrowNarrowG[V->CPlain ref] val => x\n"
    "interface val IAliasCoverNarrow\n"
    "  fun f[B: T1 #any, A: (B! | C box), X: (A & Any box)](x: X):\n"
    "    T1 box\n"
    "class val SAliasCoverNarrow\n"
    "  fun f[B: T1 #any, A: (B! | C box), X: (A & Any box)](x: X): X\n"
    "  => x\n"
    // Recursive arrow with uninhabited branch under fails_without_caps.
    "interface val IRecArrow\n"
    "  fun f[V: Boxed #read, T: ((CPlain ref & DPlain ref) | T3 box)]\n"
    "    (x: V->RecArrow[T]): T3 box\n"
    "class val SRecArrow\n"
    "  fun f[V: Boxed #read, T: ((CPlain ref & DPlain ref) | T3 box)]\n"
    "    (x: V->RecArrow[T]): V->RecArrow[T] => x\n"
    // Imprecise typeparam-cap narrowing under CHECK_CAP_EQ.
    "interface val IImpTpCap\n"
    "  fun f[A: (CPlain iso | DPlain box), X: (A! & Any box)](x: X): A\n"
    "class val SImpTpCap\n"
    "  fun f[A: (CPlain iso | DPlain box), X: A](x: X): A => x\n"
    // Open concrete_rules_out pair inside a closed interface comparison.
    "interface val IOpenConcrete\n"
    "  fun f[A: Any val, X: ((C | D) & HasId[A])](x: X): C\n"
    "class val SOpenConcrete\n"
    "  fun f[A: Any val, X: ((C | D) & HasId[A])](x: X): X => x\n"
    // Bare lambda constraint cannot take any valid type argument.
    "interface val IBareLam\n"
    "  fun f[A: @{(): None} val](): U8\n"
    "class val SBareLam\n"
    "  fun f[A: @{(): None} val](): String => \"no\"\n"
    // Modified type parameter through alias, tuple, and arrow lower bounds.
    "interface val ILowerModTp\n"
    "  fun f[B: (CPlain iso | CPlain tag), A: Id[B!]](x: CPlain tag): A\n"
    "class val SLowerModTp\n"
    "  fun f[B: (CPlain iso | CPlain tag), A: Id[B!]](x: CPlain tag):\n"
    "    CPlain tag\n"
    "  => x\n"
    "interface val ILowerTuple[T: Any #any]\n"
    "  fun f[A: T](x: (C val, C val)): A\n"
    "class val SLowerTuple[T: Any #any]\n"
    "  fun f[A: T](x: (C val, C val)): (C val, C val) => x\n"
    "interface val ILowerArrowG[T: Any #any]\n"
    "  fun f[A: T](x: C val): A\n"
    "class val SLowerArrowG[T: Any #any]\n"
    "  fun f[A: T](x: C val): C val => x\n"
    "interface val ILowerArrow\n"
    "  fun f[V: HasCreate #read](x: SLowerArrowG[V->C ref] val):\n"
    "    ILowerArrowG[V->C ref] val\n"
    "class val SLowerArrow\n"
    "  fun f[V: HasCreate #read](x: SLowerArrowG[V->C ref] val):\n"
    "    SLowerArrowG[V->C ref] val => x\n"
    // cap_series_eph_only narrowing (A: T1 #send*, B: (A! & Any val)) vs
    // non-narrowing negative control (B: (A! & Any #any)).
    "interface val ISmallEph\n"
    "  fun f[A: T1 #send*, B: (T1 #send & Any val)](b: B): T1 val\n"
    "interface val ILargeEph\n"
    "  fun f[A: T1 #send*, B: (A! & Any val)](b: B): T1 val\n"
    "class val SEph\n"
    "  fun f[A: T1 #send*, B: Any #any](b: B): B => consume b\n"
    "interface val ILargeEphExact\n"
    "  fun f[A: T1 #send*, B: (A! & Any #any)](b: B): C val\n"
    "class val SEphExact\n"
    "  fun f[A: T1 #send*, B: Any #any](b: B): B => consume b\n"
    // Unexpanded typeparam intersections in constraint_fits (both uninhabited
    // shapes, transitivity, and inhabited negative control).
    "interface val ISmallUninhabTp\n"
    "  fun f[A: (C val & T1 val), B: (D2 val & T2 val),\n"
    "    X: T3 val](x: X): T3 val\n"
    "interface val ILargeUninhabTp\n"
    "  fun f[A: (C val & T1 val), B: (D2 val & T2 val),\n"
    "    X: ((A & B) | T3 val)](x: X): T3 val\n"
    "class val SUninhabTp\n"
    "  fun f[A: (C val & T1 val), B: (D2 val & T2 val),\n"
    "    X: ((A & B) | T3 val)](x: X): X => x\n"
    "interface val ILargeUninhabTpOne\n"
    "  fun f[A: (C val & T1 val), X: ((A & D2 val) | T3 val)](x: X): T3 val\n"
    "class val SUninhabTpOne\n"
    "  fun f[A: (C val & T1 val), X: ((A & D2 val) | T3 val)](x: X): X => x\n"
    "interface val IInhabTpPair\n"
    "  fun f[A: (C val & T1 val), B: (C val & T2 val),\n"
    "    X: ((A & B) | T3 val)](x: X): T3 val\n"
    "class val SInhabTpPair\n"
    "  fun f[A: (C val & T1 val), B: (C val & T2 val),\n"
    "    X: ((A & B) | T3 val)](x: X): X => x\n"
    // Tuple + top-type arrow in choice_fits returns FITS_SOME_UNCERTAIN
    // (uninhabited for every V in Boxed #read with iso tuple).
    "interface val ITupleTopArrow\n"
    "  fun f[V: Boxed #read, U: CPlain iso, W: DPlain iso]\n"
    "    (x: SArrowDisjointG val): IArrowMultiG[(U, W), V->Any ref] val\n"
    "class val STupleTopArrow\n"
    "  fun f[V: Boxed #read, U: CPlain iso, W: DPlain iso]\n"
    "    (x: SArrowDisjointG val): SArrowDisjointG val\n"
    "  => x\n"
    // Negative control: Z: T1 #read, Y: Z stays definite false (no concrete
    // lower bound on T1).
    "interface val ICapDepTrait\n"
    "  fun f[Z: T1 #read, Y: Z](z: Z): Y\n"
    "class val SCapDepTrait\n"
    "  fun f[Z: T1 #read, Y: Z](z: Z): Z => z\n"
    // #any* narrowed by #send* in apply_cap_to_single.
    "interface val IAnyStarNarrow\n"
    "  fun f[B: T1 #any*](): B ?\n"
    // typeparam_lower_inside returning NULL with imprecision inside a union
    // when outer lower_bound(A val) succeeds with lower_imprecise == false
    // and method_fits(f) returns FITS_SOME (no masking by
    // group_fails_if_callable).
    "interface val ILowerInsideImp\n"
    "  fun f[B: (CPlain iso | (DPlain val & T2 val)),\n"
    "    A: (B | CPlain val)](x: CPlain val): A val\n"
    "class val SLowerInsideImp\n"
    "  fun f[B: (CPlain iso | (DPlain val & T2 val)),\n"
    "    A: (B | CPlain val)](x: CPlain val): CPlain val => x\n"
    // Duplicate recursive alias in union stays expansive-only stop.
    "interface val RecExp[T: Any val]\n"
    "  fun val m[A: Any val](): RecExp[(A, T)] val\n"
    "class val SubRecExp\n"
    "  fun a(): U8 => 1\n"
    "  fun val m[A: Any val](): SubRecExp val => this\n"
    "type RecExpAlias is ((RecExp[U8] val & I1 val) |\n"
    "  BoxRec[RecExpAlias] ref)\n"
    "class ExpAliasHolder[A: SubRecExp val]\n"
    "  let ead_a: A\n"
    "  let ead_al: RecExpAlias\n"
    "  new create(a: A, al: RecExpAlias) => ead_a = a; ead_al = al\n"
    "class Holder\n"
    "  let us_s: SUninhabSingle val = SUninhabSingle\n"
    "  let us_i: IUninhabSingle val\n"
    "  let uc_s: SUninhabCap val = SUninhabCap\n"
    "  let uc_i: IUninhabCap val\n"
    "  let ut_s: SUninhabTuple[(U8, U8)] val = SUninhabTuple[(U8, U8)]\n"
    "  let ut_i: IUninhabTuple[(U8, U8)] val\n"
    "  let up_s: SUninhabPreBound val = SUninhabPreBound\n"
    "  let up_i: IUninhabPreBound val\n"
    "  let pc_s: SPerChoiceCap val = SPerChoiceCap\n"
    "  let pc_i: IPerChoiceCap val\n"
    "  let pt_s: SPerChoiceTuple[(U8, U8)] val = SPerChoiceTuple[(U8, U8)]\n"
    "  let pt_i: IPerChoiceTuple[(U8, U8), (U8, U8, U8)] val\n"
    "  let pi_s: SPerChoiceInhab val = SPerChoiceInhab\n"
    "  let pi_i: IPerChoiceInhab val\n"
    "  let av_s: SConcrArrowV val = SConcrArrowV\n"
    "  let av_i: IConcrArrowV val\n"
    "  let ab_s: SConcrArrowVal val = SConcrArrowVal\n"
    "  let ab_i: IConcrArrowVal val\n"
    "  let ui_s: SConcrUninhabIsect val = SConcrUninhabIsect\n"
    "  let ui_i: IConcrUninhabIsect[T1 ref] val\n"
    "  let uu_s: SConcrUninhabUnion val = SConcrUninhabUnion\n"
    "  let uu_i: IConcrUninhabUnion val\n"
    "  let mt_s: SConcrModTp val = SConcrModTp\n"
    "  let mt_i: IConcrModTp val\n"
    "  let md_s: SConcrModTpDup val = SConcrModTpDup\n"
    "  let md_i: IConcrModTpDup val\n"
    "  let ka_s: SKeptAlias val = SKeptAlias\n"
    "  let ka_i: IKeptAlias val\n"
    "  let au_s: SAliasUnion val = SAliasUnion\n"
    "  let au_i: IAliasUnion val\n"
    "  let vc_s: SVacuousCapIsect[T1 ref] val = SVacuousCapIsect[T1 ref]\n"
    "  let vc_i: IVacuousCapIsect[T1 ref] val\n"
    "  let du_s: SCapDepUnion val = SCapDepUnion\n"
    "  let du_i: ICapDepUnion val\n"
    "  let da_s: SCapDepAlias val = SCapDepAlias\n"
    "  let da_i: ICapDepAlias val\n"
    "  let ch_s: SUnconsChain val = SUnconsChain\n"
    "  let ch_i: IUnconsChain val\n"
    "  let ae_s: SArrowEq val = SArrowEq\n"
    "  let ae_i: IArrowEq val\n"
    "  let ap_s: SArrowPartialEq val = SArrowPartialEq\n"
    "  let ap_i: IArrowPartialEq val\n"
    "  let ad_s: SArrowDisjoint val = SArrowDisjoint\n"
    "  let ad_i: IArrowDisjoint val\n"
    "  let am_s: SArrowMulti val = SArrowMulti\n"
    "  let am_i: IArrowMulti val\n"
    "  let at_s: SArrowTuple val = SArrowTuple\n"
    "  let at_i: IArrowTuple val\n"
    "  let tn_s: STupleNarrow[((CPlain ref | CPlain val),\n"
    "    (DPlain ref | DPlain val))] val =\n"
    "    STupleNarrow[((CPlain ref | CPlain val), (DPlain ref | DPlain val))]\n"
    "  let tn_i: ITupleNarrow[((CPlain ref | CPlain val),\n"
    "    (DPlain ref | DPlain val))] val\n"
    "  let an_s: SArrowNarrow val = SArrowNarrow\n"
    "  let an_i: IArrowNarrow val\n"
    "  let ac_s: SAliasCoverNarrow val = SAliasCoverNarrow\n"
    "  let ac_i: IAliasCoverNarrow val\n"
    "  let ra_s: SRecArrow val = SRecArrow\n"
    "  let ra_i: IRecArrow val\n"
    "  let it_s: SImpTpCap val = SImpTpCap\n"
    "  let it_i: IImpTpCap val\n"
    "  let oc_s: SOpenConcrete val = SOpenConcrete\n"
    "  let oc_i: IOpenConcrete val\n"
    "  let bl_s: SBareLam val = SBareLam\n"
    "  let bl_i: IBareLam val\n"
    "  let lm_s: SLowerModTp val = SLowerModTp\n"
    "  let lm_i: ILowerModTp val\n"
    "  let lt_s: SLowerTuple[(C val, C val)] val =\n"
    "    SLowerTuple[(C val, C val)]\n"
    "  let lt_i: ILowerTuple[(C val, C val)] val\n"
    "  let la_s: SLowerArrow val = SLowerArrow\n"
    "  let la_i: ILowerArrow val\n"
    "  let eph_s: SEph val = SEph\n"
    "  let eph_sm: ISmallEph val\n"
    "  let eph_lg: ILargeEph val\n"
    "  let epx_s: SEphExact val = SEphExact\n"
    "  let epx_i: ILargeEphExact val\n"
    "  let utp_s: SUninhabTp val = SUninhabTp\n"
    "  let utp_sm: ISmallUninhabTp val\n"
    "  let utp_lg: ILargeUninhabTp val\n"
    "  let ut1_s: SUninhabTpOne val = SUninhabTpOne\n"
    "  let ut1_i: ILargeUninhabTpOne val\n"
    "  let itp_s: SInhabTpPair val = SInhabTpPair\n"
    "  let itp_i: IInhabTpPair val\n"
    "  let tta_s: STupleTopArrow val = STupleTopArrow\n"
    "  let tta_i: ITupleTopArrow val\n"
    "  let cdt_s: SCapDepTrait val = SCapDepTrait\n"
    "  let cdt_i: ICapDepTrait val\n"
    "  let asn_i: IAnyStarNarrow val\n"
    "  let lii_s: SLowerInsideImp val = SLowerInsideImp\n"
    "  let lii_i: ILowerInsideImp val\n"
    "  new create(us: IUninhabSingle val, uc: IUninhabCap val,\n"
    "    ut: IUninhabTuple[(U8, U8)] val, up: IUninhabPreBound val,\n"
    "    pc: IPerChoiceCap val,\n"
    "    pt: IPerChoiceTuple[(U8, U8), (U8, U8, U8)] val,\n"
    "    pi: IPerChoiceInhab val, av: IConcrArrowV val,\n"
    "    ab: IConcrArrowVal val, ui: IConcrUninhabIsect[T1 ref] val,\n"
    "    uu: IConcrUninhabUnion val, mt: IConcrModTp val,\n"
    "    md: IConcrModTpDup val, ka: IKeptAlias val, au: IAliasUnion val,\n"
    "    vc: IVacuousCapIsect[T1 ref] val, du: ICapDepUnion val,\n"
    "    da: ICapDepAlias val, ch: IUnconsChain val, ae: IArrowEq val,\n"
    "    ap: IArrowPartialEq val, ad: IArrowDisjoint val,\n"
    "    am: IArrowMulti val, at: IArrowTuple val,\n"
    "    tn: ITupleNarrow[((CPlain ref | CPlain val),\n"
    "      (DPlain ref | DPlain val))] val,\n"
    "    an: IArrowNarrow val, ac: IAliasCoverNarrow val, ra: IRecArrow val,\n"
    "    it: IImpTpCap val, oc: IOpenConcrete val, bl: IBareLam val,\n"
    "    lm: ILowerModTp val, lt: ILowerTuple[(C val, C val)] val,\n"
    "    la: ILowerArrow val, esm: ISmallEph val, elg: ILargeEph val,\n"
    "    epx: ILargeEphExact val, usm: ISmallUninhabTp val,\n"
    "    ulg: ILargeUninhabTp val, ut1: ILargeUninhabTpOne val,\n"
    "    itp: IInhabTpPair val, tta: ITupleTopArrow val,\n"
    "    cdt: ICapDepTrait val, asn: IAnyStarNarrow val,\n"
    "    lii: ILowerInsideImp val)\n"
    "  =>\n"
    "    us_i = us; uc_i = uc; ut_i = ut; up_i = up; pc_i = pc; pt_i = pt\n"
    "    pi_i = pi; av_i = av; ab_i = ab; ui_i = ui; uu_i = uu; mt_i = mt\n"
    "    md_i = md; ka_i = ka; au_i = au; vc_i = vc; du_i = du; da_i = da\n"
    "    ch_i = ch; ae_i = ae; ap_i = ap; ad_i = ad; am_i = am; at_i = at\n"
    "    tn_i = tn; an_i = an; ac_i = ac; ra_i = ra; it_i = it; oc_i = oc\n"
    "    bl_i = bl; lm_i = lm; lt_i = lt; la_i = la; eph_sm = esm\n"
    "    eph_lg = elg; epx_i = epx; utp_sm = usm; utp_lg = ulg; ut1_i = ut1\n"
    "    itp_i = itp; tta_i = tta; cdt_i = cdt; asn_i = asn; lii_i = lii\n";

  TEST_COMPILE(src);

  auto check = [&](const char* s, const char* i, bool expect_stopped)
  {
    ASSERT_FALSE(is_subtype(type_of(s), type_of(i), NULL, &opt))
      << s << " <: " << i;
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of(s), type_of(i), &stopped, &opt);
    ASSERT_FALSE(ok) << s << " <: " << i;
    ASSERT_EQ(expect_stopped, stopped) << s << " <: " << i;
  };

  auto check_true = [&](const char* s, const char* i)
  {
    ASSERT_TRUE(is_subtype(type_of(s), type_of(i), NULL, &opt))
      << s << " <: " << i;
    bool stopped = false;
    ASSERT_TRUE(is_subtype_noting_guard(type_of(s), type_of(i), &stopped, &opt))
      << s << " <: " << i;
    ASSERT_FALSE(stopped) << s << " <: " << i;
  };

  check("us_s", "us_i", true);
  check("uc_s", "uc_i", true);
  // No tuple is a C, so that part of the constraint doesn't count.
  check_true("ut_s", "ut_i");
  check("up_s", "up_i", true);
  check("pc_s", "pc_i", true);
  // A (U8, U8) is neither a T2 nor a (U8, U8, U8).
  check_true("pt_s", "pt_i");
  check("pi_s", "pi_i", false);
  check("av_s", "av_i", true);
  check("ab_s", "ab_i", true);
  // Uninhabited union members (FITS_NONE) are skipped by guarantees_concrete.
  check_true("ui_s", "ui_i");
  check_true("uu_s", "uu_i");
  check("mt_s", "mt_i", true);
  check("md_s", "md_i", true);
  // Concrete witness search proves ka_s </: ka_i (A = Any val, T = C ref);
  // also verify directly that typeparam_upper_nested_ex flags speculative
  // alias-keep rollback imprecision on A: Outer[T].
  check("ka_s", "ka_i", false);
  {
    ast_t* ka_def = (ast_t*)ast_data(type_of("ka_i"));
    ast_t* ka_f = ast_get(ka_def, stringtab(opt.strtab, "f"));
    ast_t* a_param = ast_child(ast_childidx(ka_f, 3));
    ast_t* a_type = ast_childidx(a_param, 1);
    bool imp = false;
    ast_t* ub = typeparam_upper_nested_ex(a_type, &imp, &opt);
    bool has_ub = (ub != NULL);
    ast_free_unattached(ub);
    ASSERT_TRUE(has_ub);
    ASSERT_TRUE(imp);
  }
  check("au_s", "au_i", true);
  // Uninhabited (T1 ref & T2 box) constraint makes the method vacuous.
  check_true("vc_s", "vc_i");
  check("du_s", "du_i", true);
  check("da_s", "da_i", true);
  check("ch_s", "ch_i", false);
  check("ae_s", "ae_i", true);
  check("ap_s", "ap_i", true);
  // Disjoint viewpoint-arrow and tuple-arrow intersections are uninhabited.
  check_true("ad_s", "ad_i");
  check("am_s", "am_i", true);
  check_true("at_s", "at_i");
  // With `& Any val`, each element of the tuple is a val.
  check_true("tn_s", "tn_i");
  check("an_s", "an_i", true);
  // Direct check that typeparam_upper_nested_ex flags TK_ARROW narrowing loss
  // independent of choice_fits.
  {
    ast_t* an_def = (ast_t*)ast_data(type_of("an_i"));
    ast_t* an_f = ast_get(an_def, stringtab(opt.strtab, "f"));
    ast_t* an_ret = ast_childidx(an_f, 4);
    ast_t* g_def = (ast_t*)ast_data(an_ret);
    ast_t* g_f = reify_method_def(ast_get(g_def, stringtab(opt.strtab, "f")),
      ast_childidx(g_def, 1), ast_childidx(an_ret, 2), &opt);
    ast_t* x_param = ast_child(ast_childidx(g_f, 3));
    ast_t* x_type = ast_childidx(x_param, 1);
    bool imp = false;
    ast_t* ub = typeparam_upper_nested_ex(x_type, &imp, &opt);
    bool has_ub = (ub != NULL);
    ast_free_unattached(ub);
    ast_free_unattached(g_f);
    ASSERT_TRUE(has_ub);
    ASSERT_TRUE(imp);
  }
  check("ac_s", "ac_i", true);
  check("ra_s", "ra_i", true);
  // CHECK_CAP_IGNORE on an uninhabited intersection stops under sound
  // refutation.
  {
    ast_t* isect = ast_from(type_of("us_s"), TK_ISECTTYPE);
    ast_append(isect, ast_dup(type_of("ch_s")));
    ast_append(isect, ast_dup(type_of("us_s")));
    bool stopped = false;
    bool ok = is_subtype_ignore_cap_noting_guard(isect, type_of("ch_i"),
      &stopped, &opt);
    ast_free_unattached(isect);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
  }
  check("it_s", "it_i", true);
  check("oc_s", "oc_i", true);
  check("bl_s", "bl_i", true);
  check("lm_s", "lm_i", true);
  // Each type argument for A is a (C val, C val).
  check_true("lt_s", "lt_i");
  check("la_s", "la_i", true);
  check_true("eph_s", "eph_sm");
  check_true("eph_sm", "eph_lg");
  check("eph_s", "eph_lg", true);
  check("epx_s", "epx_i", false);
  check_true("utp_s", "utp_sm");
  check_true("utp_sm", "utp_lg");
  check("utp_s", "utp_lg", true);
  check("ut1_s", "ut1_i", true);
  check("itp_s", "itp_i", false);
  check("tta_s", "tta_i", true);
  check("cdt_s", "cdt_i", false);
  // Direct check that apply_cap_to_single flags #any* narrowed by #send*.
  {
    ast_t* asn_def = (ast_t*)ast_data(type_of("asn_i"));
    ast_t* asn_f = ast_get(asn_def, stringtab(opt.strtab, "f"));
    ast_t* b_copy = ast_dup(ast_childidx(asn_f, 4));
    type_set_start_cap(b_copy, TK_CAP_SEND_STAR);
    bool imp = false;
    ast_t* ub = typeparam_upper_nested_ex(b_copy, &imp, &opt);
    bool has_ub = (ub != NULL);
    ast_free_unattached(ub);
    ast_free_unattached(b_copy);
    ASSERT_TRUE(has_ub);
    ASSERT_TRUE(imp);
  }
  check("lii_s", "lii_i", true);
  {
    ast_t* dup_union = ast_from(type_of("ead_al"), TK_UNIONTYPE);
    ast_append(dup_union, ast_dup(type_of("ead_al")));
    ast_append(dup_union, ast_dup(type_of("ead_al")));
    bool exp_stopped = false;
    bool other_stopped = false;
    bool ok = is_subtype_noting_stops(type_of("ead_a"), dup_union,
      &exp_stopped, &other_stopped, &opt);
    ast_free_unattached(dup_union);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(exp_stopped);
    ASSERT_FALSE(other_stopped);
  }
}

// Positive-result invariance: enabling closed sound_refutation never turns a
// valid subtype (is_subtype == true) into indeterminate, and never turns an
// invalid subtype (is_subtype == false) into true.
TEST_F(SubTypeTest, ClosedSoundRefutationPreservesPositiveResults)
{
  std::string src =
    "trait val T1\n"
    "trait val T2\n"
    "trait val T3\n"
    "interface val I1\n"
    "  fun a(): U8\n"
    "interface val I2\n"
    "  fun b(): U8\n"
    "interface val I12\n"
    "  fun a(): U8\n"
    "  fun b(): U8\n"
    "interface HasCreate\n"
    "  new create()\n"
    "interface val InnerI\n"
    "  fun h[Z: C #read, Y: Z](z: Z): (Y | E val)\n"
    "interface val InnerSup\n"
    "  fun h[Z: C #read, Y: Z](z: Z): (Z | E val)\n"
    "interface val Rec[T: Any val]\n"
    "  fun val r[A: Any val](): Rec[(A, T)] val\n"
    "interface val InnerRecI\n"
    "  fun h[Z: C #read, Y: Z](z: Z): (Y | E val)\n"
    "  fun val r[A: Any val](): Rec[(A, U8)] val\n"
    "trait val InnerT\n"
    "  fun h[Z: C #read, Y: Z](z: Z): Z => z\n"
    "  fun val r[A: Any val](): InnerT val => this\n"
    "interface val ConcrI\n"
    "  fun k[X: ((C val | D val) & T2 val)](): U8\n"
    "trait val ConcrT\n"
    "  fun k[X: (C val | C val)](): U8 => 1\n"
    "interface val IArgEq[T: Any val]\n"
    "  fun g(): T\n"
    "class val C is (T1 & T2 & T3 & InnerT & ConcrT)\n"
    "  fun id(): U8 => 1\n"
    "  fun g(): InnerSup val => C\n"
    "class val F is (T1 & T2 & T3 & InnerT & ConcrT)\n"
    "  fun id(): U8 => 2\n"
    "  fun g(): InnerSup val => F\n"
    "class val D is T1\n"
    "class val E\n"
    "interface val HasId[T: Any val]\n"
    "  fun id(): T\n"
    "type Narrow[A: Any val] is (A & T2 val)\n";

  for(int i = 0; i < 66; i++)
    src += "class val M" + std::to_string(i) + "\n";

  src += "type BigU is (C val";
  for(int i = 0; i < 66; i++)
    src += " | M" + std::to_string(i) + " val";
  src += ")\n";

  src +=
    // Outer BOUNDS_OVERFLOWED with child intersection Narrow[A] <: T3 val.
    "interface val IOver\n"
    "  fun f[A: (C val | D val), Big: BigU, X: (Narrow[A] & Big)](): U8\n"
    "class val SOver\n"
    "  fun f[A: (C val | D val), Big: BigU, X: T3 val](): U8 => 0\n"
    // Non-expansive sound_refutation stop on Y before distributed_isect_sub_x.
    "interface val IDist\n"
    "  fun f[Y: (T1 #any & (Any ref | Any val)),\n"
    "    X: ((C #read | D #read) & T2 #read & Y)](x: X): C box\n"
    "class val SDist\n"
    "  fun f[Y: (T1 #any & (Any ref | Any val)),\n"
    "    X: ((C #read | D #read) & T2 #read & Y)](x: X): X => x\n"
    // Open concrete_rules_out stop before expand_isect_bounds.
    "interface val IBound\n"
    "  fun f[A: (C val | E val), B: Any val,\n"
    "    X: ((C val | D val) & A & HasId[B])](x: X): C val\n"
    "class val SBound\n"
    "  fun f[A: (C val | E val), B: Any val,\n"
    "    X: ((C val | D val) & A & HasId[B])](x: X): X => x\n"
    // members_check_end + REFUTED_TAG_REFUTATION_STOPPED do not block union
    // distribution when a duplicate member fails only via sound_refutation.
    "interface val IMemPos\n"
    "  fun f[X: (InnerT val & InnerT val & (C val | F val | D val) &\n"
    "    T2 val)](x: X): (InnerI val | C val | F val)\n"
    "class val SMemPos\n"
    "  fun f[X: (InnerT val & InnerT val & (C val | F val | D val) &\n"
    "    T2 val)](x: X): X => x\n"
    // typeparam_constructable_agrees refutation stop does not block
    // distribution.
    "interface val IConcrPos\n"
    "  fun f[X: (ConcrT val & (C val | F val | D val) & T2 val)](x: X):\n"
    "    (ConcrI val | C val | F val)\n"
    "class val SConcrPos\n"
    "  fun f[X: (ConcrT val & (C val | F val | D val) & T2 val)](x: X):\n"
    "    X => x\n"
    // interface_typeargs_equal refutation stop does not block distribution.
    "interface val IArgEqPos\n"
    "  fun f[X: (IArgEq[InnerSup val] val & (C val | F val | D val) &\n"
    "    T2 val)](x: X): (IArgEq[InnerI val] val | C val | F val)\n"
    "class val SArgEqPos\n"
    "  fun f[X: (IArgEq[InnerSup val] val & (C val | F val | D val) &\n"
    "    T2 val)](x: X): X => x\n"
    // is_arrow_sub_x falls back to arrow_parts_fit after a refutation stop.
    "interface val IArrPos\n"
    "  fun f[V: (HasCreate #read & (Any ref | Any val))](x: V->InnerT ref):\n"
    "    (InnerI box | InnerT ref | InnerT val)\n"
    "class val SArrPos\n"
    "  fun f[V: (HasCreate #read & (Any ref | Any val))](x: V->InnerT ref):\n"
    "    V->InnerT ref\n"
    "  => x\n"
    // Conjunction precedence (REF > EXP) in is_x_sub_isect_members (both
    // member orders) and members_check_end does not escalate to search stop.
    "interface val IConjRE\n"
    "  fun f[X: (InnerT val & (C val | F val | D val) & T2 val)](x: X):\n"
    "    ((InnerI val & Rec[U8] val) | C val | F val)\n"
    "class val SConjRE\n"
    "  fun f[X: (InnerT val & (C val | F val | D val) & T2 val)](x: X): X =>\n"
    "    x\n"
    "interface val IConjER\n"
    "  fun f[X: (InnerT val & (C val | F val | D val) & T2 val)](x: X):\n"
    "    ((Rec[U8] val & InnerI val) | C val | F val)\n"
    "class val SConjER\n"
    "  fun f[X: (InnerT val & (C val | F val | D val) & T2 val)](x: X): X =>\n"
    "    x\n"
    "interface val IConjMem\n"
    "  fun f[X: (InnerT val & (C val | F val | D val) & T2 val)](x: X):\n"
    "    (InnerRecI val | C val | F val)\n"
    "class val SConjMem\n"
    "  fun f[X: (InnerT val & (C val | F val | D val) & T2 val)](x: X): X =>\n"
    "    x\n"
    // Disjunction precedence (EXP > REF) in isect_type_provides(TK_ISECTTYPE).
    "class val OkTag\n"
    "interface val RecM[T: Any val]\n"
    "  fun val m[A: Any val](): (RecM[(A, T)] val | InnerI val | OkTag val)\n"
    "interface val IExpRefTarget\n"
    "  fun b(): U8\n"
    "  fun val m[A: Any val](): (RecM[(A, U8)] val | InnerI val | OkTag val)\n"
    "trait val ProvideB\n"
    "  fun tag b(): U8 => 1\n"
    "interface val ExpM\n"
    "  fun val m[A: Any val](): (ExpM val | OkTag val)\n"
    "interface val RefM\n"
    "  fun val m[A: Any val](): (InnerT val | OkTag val)\n"
    "class val COk is (T1 & T2 & ProvideB)\n"
    "  fun val m[A: Any val](): OkTag val => OkTag\n"
    "interface val IExpRefDisj\n"
    "  fun f[X: (ProvideB val & ExpM val & RefM val & (COk val | D val) &\n"
    "    T2 val)](x: X): IExpRefTarget val\n"
    "class val SExpRefDisj\n"
    "  fun f[X: (ProvideB val & ExpM val & RefM val & (COk val | D val) &\n"
    "    T2 val)](x: X): X => x\n"
    // Disjunction precedence in isect_parts_sub_x (members REF -> distributed
    // EXP, and union-super distributed EXP -> members NO).
    "interface val IExpRefDist\n"
    "  fun f[X: (ProvideB val & RefM val & (ExpM val | D val) &\n"
    "    T2 val)](x: X): IExpRefTarget val\n"
    "class val SExpRefDist\n"
    "  fun f[X: (ProvideB val & RefM val & (ExpM val | D val) &\n"
    "    T2 val)](x: X): X => x\n"
    "interface val IExpUnion\n"
    "  fun f[X: (ProvideB val & (ExpM val | D val) & T2 val)](x: X):\n"
    "    (IExpRefTarget val | String val)\n"
    "class val SExpUnion\n"
    "  fun f[X: (ProvideB val & (ExpM val | D val) & T2 val)](x: X): X => x\n"
    // constraint_fits disjunction precedence (FITS_SOME_UNCERTAIN >
    // FITS_UNKNOWN): a choice with sound_uncertain prevents a sibling
    // base_uncertain choice (Rec[U8] expansive stop in concrete_rules_out)
    // from escalating into search_guard_stops.
    "interface val IGCF[P: Any #any, Q: Any #any]\n"
    "  fun k[Z: (((C val & P) | (T1 #read & Q)) & Any #read)](): U8\n"
    "trait val ConcrCF\n"
    "  fun k[Z: T3 val](): U8 => 1\n"
    "class val CCF is (T1 & T2 & T3 & ConcrCF)\n"
    "class val FCF is (T1 & T2 & T3 & ConcrCF)\n"
    "interface val ICFDisj\n"
    "  fun f[V: HasCreate #read,\n"
    "    X: (ConcrCF val & (CCF val | FCF val | D val) & T2 val)](x: X):\n"
    "    (IGCF[Rec[U8] val, V->T1 ref] val | CCF val | FCF val)\n"
    "class val SCFDisj\n"
    "  fun f[V: HasCreate #read,\n"
    "    X: (ConcrCF val & (CCF val | FCF val | D val) & T2 val)](x: X): X\n"
    "  => x\n"
    // isect_member_missing ISECT_PROVIDES_INDET uses refutation stop, not
    // search_guard_stops, preserving distribution under CHECK_CAP_SUB.
    // IndetAlias (#send) vs written nominals (#read) overlap at val
    // (inhabited) while having no lowest cap, forcing c->from.nominals
    // fallback with IndetAlias in others; BigU (> DISTRIBUTE_MAX) makes
    // method_fits return FITS_UNKNOWN so IndetOther.g returns
    // ISECT_PROVIDES_INDET.
    "interface IndetOther\n"
    "  fun tag g[A: (BigU & BigU & T2 val)](): (U8 | String)\n"
    "type IndetAlias is IndetOther\n"
    "interface IIndetTarget\n"
    "  fun tag b(): U8\n"
    "  fun tag g[A: (BigU & BigU & T2 val)](): U8\n"
    "class CIndet is (T1 & T2 & ProvideB)\n"
    "  fun tag g[A: (BigU & BigU & T2 val)](): U8 => 1\n"
    "interface val ImBounds[P: ProvideB #read, T: T2 #read,\n"
    "  U: (CIndet #read | D #read), A: IndetAlias #send]\n"
    // Positive-result invariance when isect_member_missing sees
    // flatten_skipped alongside a BOUNDS_MAX-overflowing typeparam member.
    "interface val IFlatSkipPos\n"
    "  fun f[A: ((C val | D val) & T2 val), X: BigU,\n"
    "    Z: (Any #any & Any #read), W: (A & X & Z)](x: W): HasId[U8] tag\n"
    "class val SFlatSkipPos\n"
    "  fun f[A: ((C val | D val) & T2 val), X: BigU,\n"
    "    Z: (Any #any & Any #read), W: (A & X & Z)](x: W): W => x\n"
    // Types for direct isect_parts_sub_x CHECK_CAP_SUB check.
    "class Holder\n"
    "  let bf_ce: (C val | E val) = C\n"
    "  let bf_d: D val = D\n"
    "  let bf_i1: I1 val\n"
    "  let bf_i2: I2 val\n"
    "  let bf_sup: (I12 val | String val) = \"\"\n"
    "  let ov_s: SOver val = SOver\n"
    "  let ov_i: IOver val\n"
    "  let ds_s: SDist val = SDist\n"
    "  let ds_i: IDist val\n"
    "  let bn_s: SBound val = SBound\n"
    "  let bn_i: IBound val\n"
    "  let mp_s: SMemPos val = SMemPos\n"
    "  let mp_i: IMemPos val\n"
    "  let cp_s: SConcrPos val = SConcrPos\n"
    "  let cp_i: IConcrPos val\n"
    "  let ep_s: SArgEqPos val = SArgEqPos\n"
    "  let ep_i: IArgEqPos val\n"
    "  let ap_s: SArrPos val = SArrPos\n"
    "  let ap_i: IArrPos val\n"
    "  let re_s: SConjRE val = SConjRE\n"
    "  let re_i: IConjRE val\n"
    "  let er_s: SConjER val = SConjER\n"
    "  let er_i: IConjER val\n"
    "  let cm_s: SConjMem val = SConjMem\n"
    "  let cm_i: IConjMem val\n"
    "  let xd_s: SExpRefDisj val = SExpRefDisj\n"
    "  let xd_i: IExpRefDisj val\n"
    "  let xdt_s: SExpRefDist val = SExpRefDist\n"
    "  let xdt_i: IExpRefDist val\n"
    "  let xu_s: SExpUnion val = SExpUnion\n"
    "  let xu_i: IExpUnion val\n"
    "  let im_b: ImBounds[ProvideB val, T2 val,\n"
    "    CIndet val, IndetOther val] val\n"
    "  let im_sup: IIndetTarget tag = CIndet\n"
    "  let fs_s: SFlatSkipPos val = SFlatSkipPos\n"
    "  let fs_i: IFlatSkipPos val\n"
    "  let cf_s: SCFDisj val = SCFDisj\n"
    "  let cf_i: ICFDisj val\n"
    "  new create(ov: IOver val, ds: IDist val, bn: IBound val,\n"
    "    mp: IMemPos val, cp: IConcrPos val, ep: IArgEqPos val,\n"
    "    ap: IArrPos val, re: IConjRE val, er: IConjER val,\n"
    "    cm: IConjMem val, xd: IExpRefDisj val, xdt: IExpRefDist val,\n"
    "    xu: IExpUnion val,\n"
    "    ib: ImBounds[ProvideB val, T2 val, CIndet val, IndetOther val] val,\n"
    "    fs: IFlatSkipPos val, cf: ICFDisj val, i1: I1 val, i2: I2 val)\n"
    "  =>\n"
    "    ov_i = ov; ds_i = ds; bn_i = bn; mp_i = mp; cp_i = cp\n"
    "    ep_i = ep; ap_i = ap; re_i = re; er_i = er; cm_i = cm\n"
    "    xd_i = xd; xdt_i = xdt; xu_i = xu; im_b = ib; fs_i = fs\n"
    "    cf_i = cf; bf_i1 = i1; bf_i2 = i2\n";

  TEST_COMPILE(src.c_str());

  auto check_both_true = [&](const char* s, const char* i)
  {
    bool plain = is_subtype(type_of(s), type_of(i), NULL, &opt);
    bool stopped = false;
    bool sound = is_subtype_noting_guard(type_of(s), type_of(i), &stopped,
      &opt);
    ASSERT_TRUE(plain) << s << " <: " << i << " (sound=" << sound
      << ", stopped=" << stopped << ")";
    ASSERT_TRUE(sound) << s << " <: " << i << " (stopped=" << stopped << ")";
    ASSERT_FALSE(stopped) << s << " <: " << i;
  };

  check_both_true("ov_s", "ov_i");
  check_both_true("ds_s", "ds_i");
  check_both_true("bn_s", "bn_i");
  check_both_true("mp_s", "mp_i");
  check_both_true("cp_s", "cp_i");
  check_both_true("ep_s", "ep_i");
  check_both_true("ap_s", "ap_i");
  check_both_true("re_s", "re_i");
  check_both_true("er_s", "er_i");
  check_both_true("cm_s", "cm_i");
  check_both_true("fs_s", "fs_i");
  check_both_true("cf_s", "cf_i");

  // isect_member_missing ISECT_PROVIDES_INDET uses refutation stop, not
  // search_guard_stops, so distributed_isect_sub_x still runs and proves true.
  {
    ast_t* ib_def = (ast_t*)ast_data(type_of("im_b"));
    ast_t* tps = ast_childidx(ib_def, 1);
    ast_t* p_tp = ast_child(tps);
    ast_t* t_tp = ast_sibling(p_tp);
    ast_t* u_tp = ast_sibling(t_tp);
    ast_t* a_tp = ast_sibling(u_tp);
    ast_t* im_sub = ast_from(ast_childidx(p_tp, 1), TK_ISECTTYPE);
    ast_append(im_sub, ast_dup(ast_childidx(p_tp, 1)));
    ast_append(im_sub, ast_dup(ast_childidx(a_tp, 1)));
    ast_append(im_sub, ast_dup(ast_childidx(u_tp, 1)));
    ast_append(im_sub, ast_dup(ast_childidx(t_tp, 1)));
    bool plain = is_subtype(im_sub, type_of("im_sup"), NULL, &opt);
    bool stopped = false;
    bool sound = is_subtype_noting_guard(im_sub, type_of("im_sup"), &stopped,
      &opt);
    ast_free_unattached(im_sub);
    ASSERT_TRUE(plain);
    ASSERT_TRUE(sound);
    ASSERT_FALSE(stopped);
  }

  // Disjunction EXP > REF: both is_subtype and is_subtype_noting_stops return
  // false with a pure expansive stop (REF must not mask EXP or leak `other`).
  auto check_pure_exp = [&](const char* s, const char* i)
  {
    ASSERT_FALSE(is_subtype(type_of(s), type_of(i), NULL, &opt))
      << s << " <: " << i;
    bool exp_stopped = false;
    bool other_stopped = false;
    bool sound = is_subtype_noting_stops(type_of(s), type_of(i),
      &exp_stopped, &other_stopped, &opt);
    ASSERT_FALSE(sound) << s << " <: " << i;
    ASSERT_TRUE(exp_stopped) << s << " <: " << i;
    ASSERT_FALSE(other_stopped) << s << " <: " << i;
  };
  check_pure_exp("xd_s", "xd_i");
  check_pure_exp("xdt_s", "xdt_i");
  check_pure_exp("xu_s", "xu_i");

  // Direct CHECK_CAP_SUB check: ((C val | E val) & D val & I1 val & I2 val)
  // <: (I12 val | String val) is false under is_subtype and must remain false
  // under is_subtype_noting_guard (stopped == true).
  {
    ast_t* bf_sub = ast_from(type_of("bf_ce"), TK_ISECTTYPE);
    ast_append(bf_sub, ast_dup(type_of("bf_ce")));
    ast_append(bf_sub, ast_dup(type_of("bf_d")));
    ast_append(bf_sub, ast_dup(type_of("bf_i1")));
    ast_append(bf_sub, ast_dup(type_of("bf_i2")));
    bool plain = is_subtype(bf_sub, type_of("bf_sup"), NULL, &opt);
    bool stopped = false;
    bool sound = is_subtype_noting_guard(bf_sub, type_of("bf_sup"), &stopped,
      &opt);
    ast_free_unattached(bf_sub);
    ASSERT_FALSE(plain);
    ASSERT_FALSE(sound);
    ASSERT_TRUE(stopped);
  }
}

// Exceeding BOUNDS_MAX (65 union members in a type-parameter bound inside an
// intersection) under closed sound refutation records an indeterminate stop
// instead of returning definite false.
TEST_F(SubTypeTest, ClosedBoundsMaxOverflowUnderSoundRefutation)
{
  std::string src = "trait val T2\nclass val C0 is T2\n";

  for(int i = 1; i < 65; i++)
    src += "class val C" + std::to_string(i) + "\n";

  src += "type BigU is (C0";

  for(int i = 1; i < 65; i++)
    src += " | C" + std::to_string(i);

  src += ")\n"
    "interface val IBig\n"
    "  fun f[A: BigU, X: (A & T2 val)](x: X): C0 val\n"
    "class val SBig\n"
    "  fun f[A: BigU, X: (A & T2 val)](x: X): X => x\n"
    "class Holder\n"
    "  let s: SBig val = SBig\n"
    "  let i: IBig val\n"
    "  new create(i': IBig val) => i = i'\n";

  TEST_COMPILE(src.c_str());

  ASSERT_FALSE(is_subtype(type_of("s"), type_of("i"), NULL, &opt));
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("s"), type_of("i"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
}

// Regression tests for CHECK_CAP_SUB capability narrowing, tuple-element
// cap imprecision under CHECK_CAP_EQ, unordered isect_lowest_cap,
// isect_is_inhabited_exact BOUNDS_UNTRIED union-in-isect, and
// isect_member_missing ISECT_PROVIDES_REF_INDET under closed sound refutation.
TEST_F(SubTypeTest, ClosedSoundRefutationCapNarrowingAndTupleBounds)
{
  const char* src =
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "class C is (T1 & T2)\n"
    "class D2 is T2\n"
    "class E\n"
    "interface I1\n"
    "  fun box m1(): U8\n"
    "interface I2\n"
    "  fun box m2(): U8\n"
    "interface I3\n"
    "  fun box m3(): U8\n"
    "interface ISuper\n"
    "  fun box m1(): U8\n"
    "  fun box m2(): U8\n"
    "interface val Plain1\n"
    "  fun tag a(): U8\n"
    "interface val InnerT\n"
    "  fun tag h[Z: C #read, Y: Z](z: Z): (Z | E val)\n"
    // Defense-in-depth uninhabited intersection with type-parameter bounds.
    "interface val IChoiceUninhab\n"
    "  fun f[A: (C val & T1 val), B: (D2 val & T2 val),\n"
    "    X: ((A & B & (I1 val | I2 val)) | T3 val)](x: X): T3 val\n"
    "class val SChoiceUninhab\n"
    "  fun f[A: (C val & T1 val), B: (D2 val & T2 val),\n"
    "    X: ((A & B & (I1 val | I2 val)) | T3 val)](x: X): X => x\n"
    // Tuple element imprecise_tp_cap promoted to imprecise_other (CHECK_CAP_EQ)
    // for aliased `!` and ephemeral `iso^` via reified generic constraints.
    "interface val GTupVal[P: Any #any]\n"
    "  fun f[X: (P & Any val)](): U8\n"
    "interface val GTupPair[P: Any #any*, R: Any #any*]\n"
    "  fun f[X: (P & R)](): U8\n"
    "class val STupImpl[Q: Any #any*]\n"
    "  fun f[X: Q](): U8 => 0\n"
    "interface val ITupAliased\n"
    "  fun f[A: C #send](x: STupImpl[(C val, C val)] val):\n"
    "    GTupVal[(A!, C val)] val\n"
    "class val STupAliased\n"
    "  fun f[A: C #send](x: STupImpl[(C val, C val)] val):\n"
    "    STupImpl[(C val, C val)] val\n"
    "  => x\n"
    "interface val ITupEph\n"
    "  fun f[A: C #any*](x: STupImpl[(C iso^, C iso^)] val):\n"
    "    GTupPair[(A, C iso^), Any iso^] val\n"
    "class val STupEph\n"
    "  fun f[A: C #any*](x: STupImpl[(C iso^, C iso^)] val):\n"
    "    STupImpl[(C iso^, C iso^)] val\n"
    "  => x\n"
    // Concrete negative control for isect_lowest_cap: same cap `val` vs `ref`
    // stays definite false (`stopped == false`).
    "interface val ILowestNeg\n"
    "  fun f(x: (I1 val & I2 val)): ISuper ref\n"
    "class val SLowestNeg\n"
    "  fun f(x: (I1 val & I2 val)): (I1 val & I2 val) => x\n"
    // reference_guarantees_concrete stops when type_start_cap narrows
    // A: (C ref | C val) to A val, while unqualified B: A against a
    // constructable super-constraint (HasCreate ref) stays definite false.
    "interface HasCreate\n"
    "  new create()\n"
    "interface val IStartCapConcr\n"
    "  fun f[A: (C ref | C val), B: A val](): U8\n"
    "class val SStartCapConcr\n"
    "  fun f[A: (C ref | C val), B: (C val | C val)](): U8 => 1\n"
    "interface val IStartCapUnqual\n"
    "  fun f[A: (C ref | D2 ref), B: A](): U8\n"
    "class val SStartCapUnqual\n"
    "  fun f[A: (C ref | D2 ref), B: HasCreate ref](): U8 => 1\n"
    // Direct check for isect_member_missing ISECT_PROVIDES_REF_INDET on others
    "type InnerAlias is InnerT\n"
    "interface val IRefIndetTarget\n"
    "  fun tag a(): U8\n"
    "  fun tag h[Z: C #read, Y: Z](z: Z): (Y | E val)\n"
    "class CRefIndet is (T1 & T2)\n"
    "  fun tag a(): U8 => 1\n"
    "  fun tag h[Z: C #read, Y: Z](z: Z): E val => E\n"
    "interface val IRefIndetBounds[P: Plain1 #read, T: T2 #read,\n"
    "  U: (CRefIndet #read | D2 #read), A: InnerAlias #send]\n"
    "class Holder[CSub: (T1 #read & T2 val),\n"
    "  CSubU: ((T1 #read | T1 iso) & T2 val)]\n"
    "  let cs_tp: CSub\n"
    "  let csu_tp: CSubU\n"
    "  let t1_val: T1 val\n"
    "  let str_val: String = \"\"\n"
    "  let i13_val: (I1 val | I3 val)\n"
    "  let i2_ref: I2 ref\n"
    "  let isup_val: ISuper val\n"
    "  let cu_s: SChoiceUninhab val = SChoiceUninhab\n"
    "  let cu_i: IChoiceUninhab val\n"
    "  let ta_s: STupAliased val = STupAliased\n"
    "  let ta_i: ITupAliased val\n"
    "  let te_s: STupEph val = STupEph\n"
    "  let te_i: ITupEph val\n"
    "  let ln_s: SLowestNeg val = SLowestNeg\n"
    "  let ln_i: ILowestNeg val\n"
    "  let sc_s: SStartCapConcr val = SStartCapConcr\n"
    "  let sc_i: IStartCapConcr val\n"
    "  let su_s: SStartCapUnqual val = SStartCapUnqual\n"
    "  let su_i: IStartCapUnqual val\n"
    "  let mr_b: IRefIndetBounds[Plain1 val, T2 val,\n"
    "    CRefIndet val, InnerT val] val\n"
    "  let mr_sup: IRefIndetTarget tag = CRefIndet\n"
    "  new create(cs: CSub, csu: CSubU, t1v: T1 val,\n"
    "    i13v: (I1 val | I3 val), i2r: I2 ref,\n"
    "    isv: ISuper val, cui: IChoiceUninhab val, tai: ITupAliased val,\n"
    "    tei: ITupEph val, lni: ILowestNeg val, sci: IStartCapConcr val,\n"
    "    sui: IStartCapUnqual val,\n"
    "    mrb: IRefIndetBounds[Plain1 val, T2 val,\n"
    "      CRefIndet val, InnerT val] val)\n"
    "  =>\n"
    "    cs_tp = consume cs; csu_tp = consume csu; t1_val = t1v\n"
    "    i13_val = i13v; i2_ref = i2r; isup_val = isv\n"
    "    cu_i = cui; ta_i = tai; te_i = tei; ln_i = lni\n"
    "    sc_i = sci; su_i = sui; mr_b = mrb\n";

  TEST_COMPILE(src);

  auto check_stopped = [&](const char* s, const char* i, bool expect_stopped)
  {
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of(s), type_of(i), &stopped, &opt);
    ASSERT_FALSE(ok) << s << " <: " << i;
    ASSERT_EQ(expect_stopped, stopped) << s << " <: " << i;
  };

  // Non-union CHECK_CAP_SUB cap narrowing: (T1 #read & T2 val) is closed,
  // inhabited (not <: String), <: T1 val under CHECK_CAP_EQ, and must stop
  // under closed CHECK_CAP_SUB via isect_is_inhabited_exact.
  {
    ast_t* sub = ast_childidx((ast_t*)ast_data(type_of("cs_tp")), 1);
    ASSERT_FALSE(is_subtype_constraint(sub, type_of("str_val"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(sub, type_of("t1_val"), NULL, &opt));
    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(sub, type_of("t1_val"), &stopped,
      &opt));
    ASSERT_TRUE(stopped);
  }

  // Union CHECK_CAP_SUB cap narrowing: ((T1 #read | T1 iso) & T2 val) is
  // closed, inhabited (not <: String), <: T1 val under CHECK_CAP_EQ, and must
  // stop under closed CHECK_CAP_SUB via isect_is_inhabited_exact rejecting
  // COMBINE_CAPS_CHANGED (non-union super avoids re-entering is_isect_sub_x).
  {
    ast_t* sub = ast_childidx((ast_t*)ast_data(type_of("csu_tp")), 1);
    ASSERT_FALSE(is_subtype_constraint(sub, type_of("str_val"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(sub, type_of("t1_val"), NULL, &opt));
    bool stopped = false;
    ASSERT_FALSE(is_subtype_noting_guard(sub, type_of("t1_val"), &stopped,
      &opt));
    ASSERT_TRUE(stopped);
  }

  // Unordered isect_lowest_cap (val & ref) stops under closed sound refutation
  // (defense-in-depth across isect_check_start and isect_is_inhabited_exact).
  {
    ast_t* sub = ast_from(type_of("i13_val"), TK_ISECTTYPE);
    ast_append(sub, ast_dup(type_of("i13_val")));
    ast_append(sub, ast_dup(type_of("i2_ref")));
    bool stopped = false;
    bool ok = is_subtype_noting_guard(sub, type_of("isup_val"), &stopped, &opt);
    ast_free_unattached(sub);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(stopped);
  }

  // Direct isect_member_missing ISECT_PROVIDES_REF_INDET on others preserves
  // positive-result invariance (both is_subtype and is_subtype_noting_guard
  // return true via distribution).
  {
    ast_t* mb_def = (ast_t*)ast_data(type_of("mr_b"));
    ast_t* tps = ast_childidx(mb_def, 1);
    ast_t* p_tp = ast_child(tps);
    ast_t* t_tp = ast_sibling(p_tp);
    ast_t* u_tp = ast_sibling(t_tp);
    ast_t* a_tp = ast_sibling(u_tp);
    ast_t* mr_sub = ast_from(ast_childidx(p_tp, 1), TK_ISECTTYPE);
    ast_append(mr_sub, ast_dup(ast_childidx(p_tp, 1)));
    ast_append(mr_sub, ast_dup(ast_childidx(a_tp, 1)));
    ast_append(mr_sub, ast_dup(ast_childidx(u_tp, 1)));
    ast_append(mr_sub, ast_dup(ast_childidx(t_tp, 1)));
    bool plain = is_subtype(mr_sub, type_of("mr_sup"), NULL, &opt);
    bool stopped = false;
    bool sound = is_subtype_noting_guard(mr_sub, type_of("mr_sup"), &stopped,
      &opt);
    ast_free_unattached(mr_sub);
    ASSERT_TRUE(plain);
    ASSERT_TRUE(sound);
    ASSERT_FALSE(stopped);
  }

  check_stopped("cu_s", "cu_i", true);
  check_stopped("ta_s", "ta_i", true);
  check_stopped("te_s", "te_i", true);
  check_stopped("ln_s", "ln_i", false);
  check_stopped("sc_s", "sc_i", true);
  check_stopped("su_s", "su_i", false);
}

// Concrete witness search in check_group_defaults, group_methods_compatible,
// and method_has_concrete_typeargs proves definite false for callable
// F-bounded intersection constraints (such as Real[A] val & Number), while
// keeping uncallable struct-constrained methods indeterminate.
TEST_F(SubTypeTest, ClosedFBoundedWitnessRefutation)
{
  const char* src =
    "interface val MyComp[A: MyComp[A] val]\n"
    "  fun eq(that: A): Bool\n"
    "interface val MyReal[A: MyReal[A] val] is MyComp[A]\n"
    "  fun add(that: A): A\n"
    "primitive MyU8 is MyReal[MyU8]\n"
    "  fun eq(that: MyU8): Bool => true\n"
    "  fun add(that: MyU8): MyU8 => this\n"
    "primitive MyF64 is MyReal[MyF64]\n"
    "  fun eq(that: MyF64): Bool => true\n"
    "  fun add(that: MyF64): MyF64 => this\n"
    "primitive MyNoReal\n"
    "type MyNum is (MyU8 | MyF64)\n"
    "interface val IScalesSpec\n"
    "  fun f[A: (MyReal[A] val & MyNum)](a: A): (A | None)\n"
    "  fun f[A: (MyReal[A] val & MyNum)](a: A): A iftype A <: MyF64\n"
    "interface val IScalesPlain\n"
    "  fun f[A: (MyReal[A] val & MyNum)](a: A): A\n"
    "interface val IScalesUncallable\n"
    "  fun f[A: (MyReal[A] val & MyNoReal)](a: A): A\n"
    "primitive PScalesNone\n"
    "  fun f[A: (MyReal[A] val & MyNum)](a: A): (A | None) => None\n"
    "primitive PComparesNone\n"
    "  fun f[A: MyComp[A] val](a: A): Bool => true\n"
    "primitive PPlainNone\n"
    "  fun f[A: (MyReal[A] val & MyNum)](a: A): None => None\n"
    "primitive PUncallableNone\n"
    "  fun f[A: (MyReal[A] val & MyNoReal)](a: A): None => None\n"
    // Free enclosing type parameter V must not be existentially instantiated
    // by witness refutation or method_has_concrete_typeargs.
    "class Boxed\n"
    "  new create() => None\n"
    "class CPlain\n"
    "  new create() => None\n"
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "class val C is T2\n"
    "  new val create() => None\n"
    "class val D\n"
    "interface val IG[P1: Any #any*, P2: Any #any]\n"
    "  fun f[X: (P1 & P2)](x: X): T3 val\n"
    "class val SDisjoint\n"
    "  fun f[X: Any #any](x: X): None => None\n"
    "interface val IArrowUnion\n"
    "  fun g[V: Boxed #read](x: SDisjoint val):\n"
    "    (IG[V->T1 ref, T2 ref] val | IG[V->T1 ref, T2 val] val)\n"
    "class val SArrowUnion\n"
    "  fun g[V: Boxed #read](x: SDisjoint val): SDisjoint val => x\n"
    // Multi-member arrow intersection with specializations covering every cap
    // of V->CPlain ref (ref/val/box) must remain indeterminate rather than
    // being falsely refuted.
    "interface val ICapSetG[P: Any #any*]\n"
    "  fun box f[X: (P & CPlain #any), W: ((C val | D val) & T2 val)](): U8\n"
    "class val SCapSetG[P: Any #any*]\n"
    "  fun box f[X: (P & CPlain #any), W: C val](): U8 => 3\n"
    "interface val ICapSetWitnessA\n"
    "  fun box g[V: Boxed #read](x: SCapSetG[V->CPlain ref] val):\n"
    "    ICapSetG[V->CPlain ref] val\n"
    "class val SCapSetWitnessA\n"
    "  fun box g[V: Boxed #read](x: SCapSetG[V->CPlain ref] val):\n"
    "    SCapSetG[V->CPlain ref] val => x\n"
    "interface val ICapSetSpecG[P: Any #any*]\n"
    "  fun box f[X: (P & CPlain #any)](): U8\n"
    "class val SCapSetSpecG[P: Any #any*]\n"
    "  fun box f[X: (P & CPlain #any)](): (U8 | None) => None\n"
    "  fun box f[X: (P & CPlain #any)](): U8 iftype X <: CPlain ref => 1\n"
    "  fun box f[X: (P & CPlain #any)](): U8 iftype X <: CPlain val => 2\n"
    "  fun box f[X: (P & CPlain #any)](): U8 iftype X <: CPlain box => 3\n"
    "interface val ICapSetWitnessB\n"
    "  fun box g[V: Boxed #read](x: SCapSetSpecG[V->CPlain ref] val):\n"
    "    ICapSetSpecG[V->CPlain ref] val\n"
    "class val SCapSetWitnessB\n"
    "  fun box g[V: Boxed #read](x: SCapSetSpecG[V->CPlain ref] val):\n"
    "    SCapSetSpecG[V->CPlain ref] val => x\n"
    "class Holder\n"
    "  let s_none: PScalesNone val = PScalesNone\n"
    "  let c_none: PComparesNone val = PComparesNone\n"
    "  let p_none: PPlainNone val = PPlainNone\n"
    "  let u_none: PUncallableNone val = PUncallableNone\n"
    "  let au_s: SArrowUnion val = SArrowUnion\n"
    "  let au_i: IArrowUnion val\n"
    "  let ca_s: SCapSetWitnessA val = SCapSetWitnessA\n"
    "  let ca_i: ICapSetWitnessA val\n"
    "  let cb_s: SCapSetWitnessB val = SCapSetWitnessB\n"
    "  let cb_i: ICapSetWitnessB val\n"
    "  let i_spec: IScalesSpec val\n"
    "  let i_plain: IScalesPlain val\n"
    "  let i_uncall: IScalesUncallable val\n"
    "  new create(s: IScalesSpec val, p: IScalesPlain val,\n"
    "    u: IScalesUncallable val, au: IArrowUnion val,\n"
    "    ca: ICapSetWitnessA val, cb: ICapSetWitnessB val)\n"
    "  =>\n"
    "    i_spec = s; i_plain = p; i_uncall = u\n"
    "    au_i = au; ca_i = ca; cb_i = cb\n";

  TEST_COMPILE(src);

  auto check = [&](const char* sub, const char* sup, bool expect_stopped)
  {
    ASSERT_FALSE(is_subtype(type_of(sub), type_of(sup), NULL, &opt))
      << sub << " <: " << sup;
    bool stopped = false;
    bool ok = is_subtype_noting_guard(type_of(sub), type_of(sup), &stopped,
      &opt);
    ASSERT_FALSE(ok) << sub << " <: " << sup;
    ASSERT_EQ(expect_stopped, stopped) << sub << " <: " << sup;
  };

  check("s_none", "i_spec", false);
  check("c_none", "i_spec", false);
  check("p_none", "i_plain", false);
  check("u_none", "i_uncall", true);
  check("au_s", "au_i", true);
  check("ca_s", "ca_i", true);
  check("cb_s", "cb_i", true);
}

TEST_F(SubTypeTest, DeclarationOrderDoesntChangeACheckThatGoesOverALimit)
{
  typedef std::vector<std::string> methods_t;

  auto declare = [](const char* head, methods_t methods, bool reversed)
  {
    if(reversed)
      std::reverse(methods.begin(), methods.end());

    std::string src = head;

    for(auto& method : methods)
      src += "  fun " + method + "\n";

    return src;
  };

  for(bool reversed : {false, true})
  {
    SCOPED_TRACE(reversed);
    std::string src =
      "class W[X]\n"
      "primitive P\n"
      "primitive Q\n" +
      declare("interface I[A, B, C, D, E]\n",
        {"m0(): I[P, A, B, A, E]", "m1(): I[C, B, B, D, B]",
          "m2(): I[E, D, D, C, C]"}, reversed) +
      declare("trait T[A, B, C, D, E]\n",
        {"m0(): T[P, B, B, A, E]", "m1(): T[P, B, B, D, B]",
          "m2(): T[E, D, P, C, C]"}, reversed) +
      declare("interface I1[A, B, C]\n",
        {"m0(): I1[P, P, A]", "m2(x: T2[C, P, A])"}, reversed) +
      declare("interface I2[A, B, C]\n",
        {"m1(): I2[P, B, A]", "m2(): I1[B, P, A]", "m3(): I2[B, C, A]"},
        reversed) +
      declare("trait T1[A, B, C]\n",
        {"m0(): T1[P, P, A]", "m2(x: I2[C, A, A])"}, reversed) +
      declare("trait T2[A, B, C]\n",
        {"m1(): T2[Q, C, A]", "m2(): T1[B, P, A]", "m3(): T2[B, C, A]"},
        reversed) +
      "interface Test\n"
      "  fun z(a: T[Q, W[P], (P, Q), Q, (P, Q)],\n"
      "    b: I[Q, W[P], (P, Q), Q, (P, Q)],\n"
      "    c: T1[W[P], W[P], W[P]], d: I1[W[P], Q, W[P]])\n";

    TEST_COMPILE(src.c_str());
    ASSERT_DECIDED(true, "a", "b");
    ASSERT_DECIDED(true, "c", "d");
  }
}

TEST_F(SubTypeTest, CheckOfAllOrdersOfSevenTypeArgumentsHasAnAnswer)
{
  // r and s lead to each of the 5,040 orders of seven type arguments. `first`
  // of Bad matches unless the first type argument is I32.
  const char* src =
    "class Orders[A, B, C, D, E, F, G]\n"
    "  fun r(): Orders[B, C, D, E, F, G, A] => r()\n"
    "  fun s(): Orders[B, A, C, D, E, F, G] => s()\n"
    "  fun first(): Array[A] => first()\n"
    "interface Good\n"
    "  fun r(): Good\n"
    "  fun s(): Good\n"
    "interface Bad\n"
    "  fun r(): Bad\n"
    "  fun s(): Bad\n"
    "  fun first(): (Array[U8] | Array[U16] | Array[U32] | Array[U64] |\n"
    "    Array[I8] | Array[I16])\n"
    "interface Test\n"
    "  fun z(a: Orders[U8, U16, U32, U64, I8, I16, I32], good: Good,\n"
    "    bad: Bad)\n";

  TEST_COMPILE(src);
  ASSERT_DECIDED_FINITELY(true, "a", "good");
  ASSERT_DECIDED(false, "a", "bad");
}

// Finding out that a Turns is a Good takes a finite check. The type arguments
// of Turns move in cycles of 9, 7 and 5 steps, so it takes 315 steps to get
// back to the first ones. Sets `start` to the type to start with.
static std::string turning_types(std::string* start,
  const std::string& class_method = "",
  const std::string& interface_method = "")
{
  std::string params;
  std::string turned;
  *start = "Turns[";
  int first = 0;

  for(int cycle : {9, 7, 5})
  {
    for(int i = 0; i < cycle; i++)
    {
      std::string comma = ((first + i) == 0) ? "" : ", ";
      params += comma + "T" + std::to_string(first + i);
      turned += comma + "T" + std::to_string(first + ((i + 1) % cycle));
      *start += comma + ((i == 0) ? "U8" : "None");
    }

    first += cycle;
  }

  *start += "]";
  return "class Turns[" + params + "]\n"
    "  fun turn(): Turns[" + turned + "] => turn()\n" + class_method +
    "interface Good\n"
    "  fun turn(): Good\n" + interface_method;
}

// The interface `name`, and the types that a check compares with it. The type
// arguments of Late move as those of Turns do. After 310 steps, and not before,
// `sub` has to be a subtype of `super`. So only a finite check can find out
// whether a Late is a `name`. Sets `start` to the Late to start with. A type
// that isn't a Late is a `name` if it has the methods `next`, which returns a
// `name`, and `all`, which returns (Fine, Fine, Fine).
static std::string late_interface(const std::string& name,
  const std::string& sub, const std::string& super, std::string* start)
{
  *start = "Late[";

  for(int i = 0; i < 21; i++)
    *start += std::string((i == 0) ? "" : ", ") +
      (((i == 3) || (i == 10) || (i == 20)) ? sub : "Fine");

  *start += "]";
  return "interface " + name + "\n"
    "  fun next(): " + name + "\n"
    "  fun all(): ((Fine, Any tag, Any tag) | (Any tag, Fine, Any tag) |\n"
    "    (Any tag, Any tag, Fine) | (" + super + ", Any tag, Any tag))\n";
}

// The class Late of late_interface.
static std::string late_class()
{
  std::string params;
  std::string next;

  for(int i = 0; i < 21; i++)
  {
    std::string comma = (i == 0) ? "" : ", ";
    int first = (i < 9) ? 0 : (i < 16) ? 9 : 16;
    int size = (i < 9) ? 9 : (i < 16) ? 7 : 5;
    params += comma + "X" + std::to_string(i);
    next += comma + "X" + std::to_string(first + ((i - first + 1) % size));
  }

  return
    "primitive Fine\n"
    "class Late[" + params + "]\n"
    "  fun next(): Late[" + next + "] => next()\n"
    "  fun all(): (X8, X15, X20) => all()\n";
}

TEST_F(SubTypeTest, FiniteCheckComparesEveryKindOfPart)
{
  struct part_t
  {
    const char* sub;
    const char* super;
    bool expected;
  };

  const part_t parts[] =
  {
    {"(): Has[U8]", "(): IHas[U8]", true},
    {"(): Has[U8]", "(): IHas[U16]", false},
    {"(p: IHas[U8])", "(p: Has[U8])", true},
    {"(p: IHas[U16])", "(p: Has[U8])", false},
    {"[B: Any #share](): Has[B]", "[B: Any #share](): IHas[B]", true},
    {"[B: Any #share](): Has[B]", "[B: Any #share](): IHas[U8]", false},
    {"[B: X](): Has[B]", "[B: X](): IHas[B]", true},
    {"[B: X](): Has[B]", "[B: X](): IHas[X]", true},
    {"[B: X](): Has[X]", "[B: X](): IHas[B]", false},
    {"[B: IHas[X] val](): Has[B]", "[B: Has[X] val](): IHas[B]", true},
    {"[B: Has[X] val](): Has[B]", "[B: IHas[X] val](): IHas[B]", false},
    {"[B: IHas[B] val](): Has[B]", "[B: IHas[B] val](): IHas[B]", true},
    {"[B: IHas[B] val](): Has[B]", "[B: IHas[B] val](): IHas[X]", false},
    {"[B: (IHas[X] val & Other val)](): Has[B]",
      "[B: (THas[X] val & Other val)](): IHas[B]", true},
    {"[B: (THas[X] val & Other val)](): Has[B]",
      "[B: (IHas[X] val & Other val)](): IHas[B]", false},
    {"[B: IHas[D] val, D: IHas[B] val](): Has[B]",
      "[B: IHas[D] val, D: IHas[B] val](): IHas[B]", true},
    {"[B: IHas[D] val, D: IHas[B] val](): Has[B]",
      "[B: IHas[D] val, D: IHas[B] val](): IHas[D]", false},
    {"(p: (IHas[U8] iso | None))", "(p: (Has[U8] iso | None))", true},
    {"(p: (IHas[U8] iso^ | None))", "(p: (Has[U8] iso | None))", false},
    {"(): Has[U8]", "(): (IHas[U16] | IHas[U8])", true},
    {"(): Has[U8]", "(): (IHas[U16] | IHas[U32])", false},
    {"(): (Has[U8] | Has[U16])", "(): (IHas[U16] | IHas[U8])", true},
    {"(): (Has[U8] | Has[U16])", "(): (IHas[U32] | IHas[U8])", false},
    {"(): (THas[U8] & Other)", "(): IHas[U8]", true},
    {"(): (THas[U8] & Other)", "(): IHas[U16]", false},
    {"(): (THas[U8] & Other)", "(): (IHas[U8] & Other)", true},
    {"(): (THas[U8] | None)", "(): MaybeHas[U8]", true},
    {"(): (THas[U8] | None)", "(): MaybeHas[U16]", false},
    {"(): (Has[U8], U16)", "(): (IHas[U8], U16)", true},
    {"(): (Has[U8], U16)", "(): (IHas[U8], U8)", false},
    {"(): Has[this->Y]", "(): IHas[this->Y]", true},
    {"(): Has[this->Y]", "(): IHas[Y]", false},
    {"(): Lists", "(): THas[U8]", true},
    {"(): Lists", "(): THas[U16]", false},
    // Only Counts is an IHas[U16], so B is a Counts.
    {"[B: ((Has[U8] | Counts) & IHas[U16])](): B",
      "[B: ((Has[U8] | Counts) & IHas[U16])](): ICount", true},
    {"[B: ((Has[U8] | Counts) & IHas[U8])](): B",
      "[B: ((Has[U8] | Counts) & IHas[U8])](): ICount", false},
    // A ref type fits a box type as an argument, but not in a constraint.
    {"[B: IHas[U8] ref]()", "[B: (THas[U8] ref & Other ref)]()", true},
    {"[B: IHas[U8] box]()", "[B: (THas[U8] ref & Other ref)]()", false},
    {"(p: IHas[U8] box)", "(p: (THas[U8] ref & Other ref))", true}
  };

  std::string params = "[X: Any #share, Y: Any #any]";
  std::string src = late_class() +
    "class Has[A: Any #any]\n"
    "  fun has(): A => has()\n"
    "trait THas[A: Any #any]\n"
    "  fun has(): A\n"
    "interface IHas[A: Any #any]\n"
    "  fun has(): A\n"
    "trait Other\n"
    "class Lists is THas[U8]\n"
    "  fun has(): U8 => 0\n"
    "class Counts\n"
    "  fun has(): U16 => 0\n"
    "  fun count(): U8 => 0\n"
    "interface ICount\n"
    "  fun count(): U8\n"
    "type MaybeHas[A: Any #any] is (IHas[A] | None)\n";
  std::string test = "interface Test" + params + "\n  fun z(";
  size_t count = 0;

  for(const part_t& part : parts)
  {
    std::string n = std::to_string(count);
    std::string start;
    std::string late = late_interface("ILate" + n, "Sub" + n + "[X, Y]",
      "Super" + n + "[X, Y]", &start);
    // ILate has the type parameters of Super.
    late.replace(late.find("\n"), 0, params);
    late.replace(late.find("next(): ILate" + n) + 13 + n.size(), 0, "[X, Y]");
    src += "trait Sub" + n + params + "\n"
      "  fun part" + part.sub + "\n"
      "interface Super" + n + params + "\n"
      "  fun part" + part.super + "\n" + late;
    test += std::string((count == 0) ? "" : ", ") + "a" + n + ": " + start +
      ", b" + n + ": ILate" + n + "[X, Y]";
    count++;
  }

  TEST_COMPILE((src + test + ")\n").c_str());

  for(size_t i = 0; i < count; i++)
  {
    SCOPED_TRACE(std::string(parts[i].sub) + " and " + parts[i].super);
    std::string a = "a" + std::to_string(i);
    std::string b = "b" + std::to_string(i);
    ASSERT_DECIDED_FINITELY(parts[i].expected, a.c_str(), b.c_str());
  }
}

TEST_F(SubTypeTest, FiniteCheckOfAUnionHasTheSameAnswerInAnyOrder)
{
  // The check starts with a union.
  for(bool last : {false, true})
  {
    SCOPED_TRACE(last);
    TearDown();
    SetUp();
    std::string start;
    std::string src = late_class() +
      late_interface("Good", "U8", "U8", &start) +
      late_interface("Bad", "U8", "U16", &start) +
      "class Same\n"
      "  fun next(): Same => next()\n"
      "  fun has() => None\n"
      "interface Has\n"
      "  fun has()\n"
      "interface Test\n"
      "  fun z(a: (" + (last ? ("Same | " + start) : (start + " | Same")) +
      "), good: (Has | Good), bad: (Has | Bad))\n";

    TEST_COMPILE(src.c_str());
    ASSERT_DECIDED_FINITELY(true, "a", "good");
    ASSERT_DECIDED_FINITELY(false, "a", "bad");
  }
}

TEST_F(SubTypeTest, FiniteCheckAllowsTypesToGrowUpToALimit)
{
  // Each step doubles all but the first type argument. The last one gets to 2^n
  // elements for n type arguments after the first one. It's a valid program for
  // any n, but with 13, the types are over FINITE_GROWTH_LIMIT.
  for(int count : {8, 13})
  {
    SCOPED_TRACE(count);
    TearDown();
    SetUp();
    std::string params = "X0";
    std::string args = "U8";
    std::string start = "U8";

    for(int i = 1; i <= count; i++)
    {
      std::string before = "X" + std::to_string(i - 1);
      params += ", X" + std::to_string(i);
      args += ", (" + before + ", " + before + ")";
      start += ", U8";
    }

    std::string turns;
    std::string src = turning_types(&turns) +
      "class Big[" + params + "]\n"
      "  fun big(): Big[" + args + "] => big()\n"
      "  fun turns(): " + turns + " => turns()\n"
      "interface IBig\n"
      "  fun big(): IBig\n"
      "  fun turns(): Good\n"
      "interface Test\n"
      "  fun z(a: Big[" + start + "], b: IBig)\n";

    TEST_COMPILE(src.c_str());

    if(count == 8)
      ASSERT_DECIDED_FINITELY(true, "a", "b")
    else
      ASSERT_STOPS("a", "b")
  }
}

TEST_F(SubTypeTest, FiniteCheckEndsWhenAGenericMethodMakesManyCopies)
{
  // `p` leads back to Orders with a new copy of C each time, and `m` and `n`
  // put the type arguments in all orders. The copies can't go in the table. The
  // check stays within this limit for 3 type arguments, but not for 4.
  FiniteLimits limits(1000000, SIZE_MAX);
  const char* others[] = {"U16", "U32"};

  for(int count : {3, 4})
  {
    SCOPED_TRACE(count);
    TearDown();
    SetUp();
    std::string params = "X0, X1";
    std::string turned = "X1";
    std::string swapped = "X1, X0";
    std::string copied = "C, X1";
    std::string args = "U8, None";

    for(int i = 2; i < count; i++)
    {
      std::string param = ", X" + std::to_string(i);
      params += param;
      turned += param;
      swapped += param;
      copied += param;
      args += ", " + std::string(others[i - 2]);
    }

    turned += ", X0";
    std::string start;
    std::string src = turning_types(&start,
      "  fun o(): Orders[" + args + "] => o()\n",
      "  fun o(): IOrders\n") +
      "class Orders[" + params + "]\n"
      "  fun m(): Orders[" + turned + "] => m()\n"
      "  fun n(): Orders[" + swapped + "] => n()\n"
      "  fun p[C: Any #share](): Orders[" + copied + "] => p[C]()\n"
      "interface IOrders\n"
      "  fun m(): IOrders\n"
      "  fun n(): IOrders\n"
      "  fun p[C: Any #share](): IOrders\n"
      "interface Test\n"
      "  fun z(a: " + start + ", b: Good)\n";

    TEST_COMPILE(src.c_str());
    bool stopped = false;
    ASSERT_EQ(count == 3, is_subtype_noting_guard(type_of("a"), type_of("b"),
      &stopped, &opt));
    ASSERT_EQ(count != 3, stopped);
  }
}

TEST_F(SubTypeTest, FiniteCheckOfTypesThatNameATypeParameter)
{
  // A check copies the type parameters of the methods that it compares. X
  // belongs to the method or class around the assignment, so the types name X
  // and not a copy. That's also true if the compared class has that method.
  // Without a finite check, both of these orders of the methods go over a
  // limit.
  const int orders[][3] = {{2, 0, 1}, {2, 1, 0}};

  for(const int* order : orders)
  {
    SCOPED_TRACE(std::to_string(order[0]) + std::to_string(order[1]) +
      std::to_string(order[2]));
    TearDown();
    SetUp();
    const char* i_methods[] = {"  fun m0(): I[None, A, B, A, E]\n",
      "  fun m1(): I[C, B, B, D, B]\n", "  fun m2(): I[E, D, D, C, C]\n"};
    const char* t_methods[] = {"  fun m0(): T[None, B, B, A, E] => m0()\n",
      "  fun m1(): T[None, B, B, D, B] => m1()\n",
      "  fun m2(): T[E, D, None, C, C] => m2()\n"};
    std::string i = "interface I[A, B, C, D, E]\n";
    std::string t = "class T[A, B, C, D, E]\n";

    for(int k = 0; k < 3; k++)
    {
      int n = order[k];
      i += i_methods[n];
      t += t_methods[n];
    }

    std::string body = "[X: Any val](t: T[X, String, (X, None), X, (X, None)])"
      ":\n    I[X, String, (X, None), X, (X, None)]\n  => t\n";
    std::string src = i + t + "  fun inside" + body +
      "primitive P\n"
      "  fun outside" + body +
      "class Holder[X: Any val]\n"
      "  fun f(t: T[X, String, (X, None), X, (X, None)]):\n"
      "    I[X, String, (X, None), X, (X, None)]\n  => t\n";
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(SubTypeTest, FiniteCheckHasALimitOnTheSizeOfItsTypes)
{
  // Ten type arguments have 3,628,800 orders.
  std::string params, turned, args;

  for(int i = 0; i < 10; i++)
  {
    std::string n = std::to_string(i);
    std::string comma = (i == 0) ? "" : ", ";
    params += comma + "T" + n;
    turned += comma + "T" + std::to_string((i + 1) % 10);
    args += comma + ((i < 9) ? ("(U8, U" + std::string((i & 1) ? "16" : "32") +
      ((i & 2) ? ", U8" : "") + ((i & 4) ? ", I8" : "") +
      ((i & 8) ? ", I16" : "") + ")") : "None");
  }

  std::string swapped = "T1, T0" + params.substr(6);
  std::string src =
    "class C[" + params + "]\n"
    "  fun turn(): C[" + turned + "] => turn()\n"
    "  fun swap(): C[" + swapped + "] => swap()\n"
    "interface I[" + params + "]\n"
    "  fun turn(): I[" + turned + "]\n"
    "  fun swap(): I[" + swapped + "]\n"
    "interface Test\n"
    "  fun z(a: C[" + args + "], b: I[" + args + "])\n";

  TEST_COMPILE(src.c_str());
  FiniteLimits limits(SIZE_MAX, 100000);
  ASSERT_STOPS("a", "b");
}

TEST_F(SubTypeTest, FiniteCheckHasALimitOnTheSizeOfItsCopies)
{
  // The types of the 720 orders of the type arguments have 10,087 nodes. The
  // check also makes copies of X, with its constraint. If the constraint names
  // all type parameters, each order needs other copies, and those have far more
  // nodes. If it names only T0, many orders have the same copies.
  for(bool all : {true, false})
  {
    SCOPED_TRACE(all);
    TearDown();
    SetUp();
    std::string tuple = "T0";

    for(int i = 1; i < 24; i++)
      tuple += ", T" + std::to_string(all ? (i % 6) : 0);

    std::string x = "[X: Has[(" + tuple + ")] #any]";
    std::string args = "[U8, U16, U32, U64, I8, I16]";
    std::string src =
      "class Has[A]\n"
      "class Turns[T0, T1, T2, T3, T4, T5]\n"
      "  fun m" + x + "(): Turns[T1, T2, T3, T4, T5, T0] => m[X]()\n"
      "  fun n" + x + "(): Turns[T1, T0, T2, T3, T4, T5] => n[X]()\n"
      "interface ITurns[T0, T1, T2, T3, T4, T5]\n"
      "  fun m" + x + "(): ITurns[T1, T2, T3, T4, T5, T0]\n"
      "  fun n" + x + "(): ITurns[T1, T0, T2, T3, T4, T5]\n"
      "interface Test\n"
      "  fun z(a: Turns" + args + ", b: ITurns" + args + ")\n";

    TEST_COMPILE(src.c_str());

    if(all)
    {
      FiniteLimits limits(SIZE_MAX, 50000);
      ASSERT_STOPS("a", "b");
    }

    FiniteLimits limits(SIZE_MAX, all ? SIZE_MAX : 50000);
    ASSERT_DECIDED_FINITELY(true, "a", "b");
  }
}

TEST_F(SubTypeTest, FiniteCheckHasALimitOnItsWork)
{
  // T has the 120 orders of its type arguments, and I has 24. The methods put
  // them in another order on each side, so the check compares each order of T
  // with each order of I. That's 2,880 pairs, but the types have fewer than
  // 1,000 nodes. Each pair has work for each method.
  size_t work = 0;

  for(int copies : {1, 4})
  {
    SCOPED_TRACE(copies);
    TearDown();
    SetUp();
    std::string t = "trait T[A, B, C, D, E]\n";
    std::string i = "interface I[A, B, C, D]\n";

    for(int n = 0; n < copies; n++)
    {
      std::string m = "  fun m" + std::to_string(n) + "(): ";
      std::string k = "  fun k" + std::to_string(n) + "(): ";
      t += m + "T[B, C, D, E, A]\n" + k + "T[B, A, C, D, E]\n";
      i += m + "I[B, A, C, D]\n" + k + "I[B, C, D, A]\n";
    }

    std::string src = t + i +
      "interface Test\n"
      "  fun z(a: T[U8, U16, U32, U64, I8], b: I[U8, U16, U32, U64])\n";

    TEST_COMPILE(src.c_str());

    if(copies == 1)
    {
      subtype_count_work(true);
      work = subtype_work_count();
      ASSERT_DECIDED_FINITELY(true, "a", "b");
      work = subtype_work_count() - work;
      subtype_count_work(false);
    }

    {
      // For one copy, this is enough, because the other runs had work too.
      FiniteLimits limits(work, SIZE_MAX);

      if(copies == 1)
        ASSERT_DECIDED_FINITELY(true, "a", "b")
      else
        ASSERT_STOPS("a", "b")
    }

    ASSERT_DECIDED_FINITELY(true, "a", "b");
  }
}

TEST_F(SubTypeTest, WorkLimitOfAFiniteCheckEndsTheCheckOfAPair)
{
  // Each pair has 50 methods, so it has more work than these limits.
  std::string start;
  std::string t, i;

  for(int n = 0; n < 50; n++)
  {
    std::string m = "  fun m" + std::to_string(n) + "(): (";

    for(int k = 0; k < 10; k++)
      m += std::string((k == 0) ? "" : ", ") + "U8";

    t += m + ") => m" + std::to_string(n) + "()\n";
    i += m + ")\n";
  }

  std::string src = turning_types(&start, t, i) +
    "interface Test\n"
    "  fun z(a: " + start + ", good: Good)\n";
  TEST_COMPILE(src.c_str());

  const size_t limit = 1000;
  size_t work[2];

  for(size_t n = 0; n < 2; n++)
  {
    FiniteLimits limits(limit * ((n * 2) + 1), SIZE_MAX);
    subtype_count_work(true);
    size_t before = subtype_work_count();
    bool stopped = false;
    EXPECT_FALSE(is_subtype_noting_guard(type_of("a"), type_of("good"),
      &stopped, &opt));
    EXPECT_TRUE(stopped);
    work[n] = subtype_work_count() - before;
    subtype_count_work(false);
  }

  // A check can go over the limit by the last method that it makes.
  const size_t over = 200;
  EXPECT_LT(work[0] + ((limit * 2) - over), work[1]);
  EXPECT_GT(work[0] + ((limit * 2) + over), work[1]);
}

TEST_F(SubTypeTest, WorkOfAFiniteCheckHasTheMembersItCompares)
{
  // Filling in two type arguments that are unions compares each member of one
  // with each member of the other.
  size_t work[3];

  for(size_t n = 0; n < 3; n++)
  {
    TearDown();
    SetUp();
    std::string start;
    std::string src = turning_types(&start);
    std::string args;

    for(const char* arg : {"P", "Q"})
    {
      args += args.empty() ? "(" : "), (";

      for(size_t i = 0; i < (100 * (n + 1)); i++)
      {
        std::string name = arg + std::to_string(i);
        src += "primitive " + name + "\n";
        args += ((i == 0) ? "" : " | ") + name;
      }
    }

    src +=
      "class C[A, B]\n"
      "  fun m(): (A | B) => m()\n"
      "interface I\n"
      "  fun m(): Any tag\n"
      "class Both\n"
      "  fun turns(): " + start + " => turns()\n"
      "  fun c(): C[" + args + ")] => c()\n"
      "interface IBoth\n"
      "  fun turns(): Good\n"
      "  fun c(): I\n"
      "interface Test\n"
      "  fun z(a: Both, b: IBoth)\n";
    TEST_COMPILE(src.c_str());

    subtype_count_work(true);
    size_t before = subtype_work_count();
    ASSERT_DECIDED_FINITELY(true, "a", "b");
    work[n] = subtype_work_count() - before;
    subtype_count_work(false);
  }

  // The types get larger by the same number of nodes each time.
  ASSERT_LT((work[1] - work[0]) * 5 / 4, work[2] - work[1]);
}

TEST_F(SubTypeTest, WorkLimitEndsTheCheckOfTheMethods)
{
  // Each method has a lot less work than the limit, and all of them have more.
  std::string methods[3];

  for(int n = 0; n < 50; n++)
  {
    std::string m = "  fun m" + std::to_string(n) + "(): (";

    for(int k = 0; k < 10; k++)
      m += std::string((k == 0) ? "" : ", ") + "U8";

    methods[n / 25] += m + ")\n";
    methods[2] += m + ") => m" + std::to_string(n) + "()\n";
  }

  std::string src =
    "class C\n" + methods[2] +
    "trait T0\n" + methods[0] +
    "trait T1\n" + methods[1] +
    "interface I\n" + methods[0] + methods[1] +
    "interface Test\n"
    "  fun z(c: C, isect: (T0 & T1), i: I)\n";
  TEST_COMPILE(src.c_str());

  for(const char* sub : {"c", "isect"})
  {
    SCOPED_TRACE(sub);
    subtype_work_limit_t outer = subtype_limit_work(SIZE_MAX / 2);
    size_t before = subtype_work_count();
    EXPECT_TRUE(is_subtype(type_of(sub), type_of("i"), NULL, &opt));
    size_t all = subtype_work_count() - before;
    EXPECT_FALSE(subtype_unlimit_work(outer));

    outer = subtype_limit_work(all / 4);
    before = subtype_work_count();
    is_subtype(type_of(sub), type_of("i"), NULL, &opt);
    size_t limited = subtype_work_count() - before;
    EXPECT_TRUE(subtype_unlimit_work(outer));
    EXPECT_LT(limited, all / 2);
  }
}

TEST_F(SubTypeTest, FiniteCheckDoesntChooseTheElementsOfATupleByAnAssumption)
{
  // To find the elements of a Z under these conditions, the check of `z`
  // compares Q with N. In the table, that would be a new pair, which counts as
  // if it held. Then the first element of a Z could be any subtype of Q, and N
  // isn't a subtype of each of those.
  const char* src =
    "interface val Q\n"
    "  fun q(): U8\n"
    "class val N\n"
    "  fun q(): U8 => 0\n"
    "trait Sub[A, B, C, D, E, X]\n"
    "  fun m0(): Sub[None, B, B, A, E, X]\n"
    "  fun m2(): Sub[E, D, None, C, C, X]\n"
    "  fun m1(): Sub[None, B, B, D, B, X]\n"
    "  fun z(): (N, U8)\n"
    "interface Super[A, B, C, D, E, X]\n"
    "  fun m1(): Super[C, B, B, D, B, X]\n"
    "  fun m0(): Super[None, A, B, A, E, X]\n"
    "  fun m2(): Super[E, D, D, C, C, X]\n"
    "  fun z(): X\n"
    "primitive Uses\n"
    "  fun f[Z: Any val](t: Sub[U8, String, (U8, None), U8, (U8, None), Z])\n"
    "    : Super[U8, String, (U8, None), U8, (U8, None), Z] ?\n"
    "  =>\n"
    "    iftype Z <: ((Q, U8) & (N, U8)) then t else error end\n";

  size_t answers = subtype_finite_answers();
  TEST_COMPILE(src);
  ASSERT_LT(answers, subtype_finite_answers());
}

TEST_F(SubTypeTest, FiniteCheckDoesntNeedAConcreteTypeByAnAssumption)
{
  // The type parameter of a method needs a concrete type argument if the
  // members of the union in its constraint are the same type. I[Fine, Bad] and
  // I[Fine, Fine] aren't the same, and nor are the same types of J. `early`
  // shows that for J. So if M needed a concrete type argument by an assumption
  // about I, IM wouldn't need one, and S wouldn't be an R.
  std::string start;
  std::string src = turning_types(&start) +
    "interface val Fine\n"
    "  fun f(): U8\n"
    "interface val Bad\n"
    "  fun f(): U8\n"
    "  fun g(): U8\n"
    "interface val I[A: Any val, B: Any val]\n"
    "  fun next(): I[B, A]\n"
    "  fun all(): A\n"
    "interface val J[A: Any val, B: Any val]\n"
    "  fun next(): J[B, A]\n"
    "  fun all(): A\n"
    "class val Has[X: Any val]\n"
    "  fun x(): U8 => 0\n"
    "interface val HasX\n"
    "  fun x(): U8\n"
    "class val M\n"
    "  fun m[T: (Has[I[Fine, Fine]] | Has[I[Fine, Bad]])](): None => None\n"
    "interface val IM\n"
    "  fun m[T: (Has[J[Fine, Fine]] | Has[J[Fine, Bad]])](): None\n"
    "class val D\n"
    "  fun d(): M => d()\n"
    "interface val ID\n"
    "  fun d(): IM\n"
    "class S\n"
    "  fun early(): Has[J[Fine, Fine]] => early()\n"
    "  fun late(): D => late()\n"
    "  fun turns(): " + start + " => turns()\n"
    "interface R\n"
    "  fun early(): (Has[J[Fine, Bad]] | HasX)\n"
    "  fun late(): ID\n"
    "  fun turns(): Good\n"
    "interface Test\n"
    "  fun z(s: S, r: R)\n";
  TEST_COMPILE(src.c_str());
  ASSERT_DECIDED_FINITELY(true, "s", "r");
}

TEST_F(SubTypeTest, FiniteCheckWithoutAnAnswerForAConcreteTypeHasNone)
{
  // M needs a concrete type argument, because Five and Three are equivalent. The
  // constraint of IM is an intersection, which doesn't count as needing one. So
  // S isn't an R. But a check of Five and Three that can't use the table takes
  // too many steps, so there's no answer.
  std::string start;
  std::string src = turning_types(&start) +
    "interface val R5[A, B, C, D, E]\n"
    "  fun turn(): R5[B, C, D, E, A]\n"
    "  fun swap(): R5[B, A, C, D, E]\n"
    "interface val R3[A, B, C]\n"
    "  fun turn(): R3[B, C, A]\n"
    "  fun swap(): R3[B, A, C]\n"
    "type Five is R5[U8, U16, U32, U64, U128]\n"
    "type Three is R3[U8, U16, U32]\n"
    "trait val Tr\n"
    "class val Other\n"
    "class val Has[A: Any val] is Tr\n"
    "class val M\n"
    "  fun m[T: (Has[Five] | Has[Three])](): None => None\n"
    "interface val IM\n"
    "  fun m[T: ((Has[Five] | Other) & Tr)](): None\n"
    "class S\n"
    "  fun turns(): " + start + " => turns()\n"
    "  fun late(): M => late()\n"
    "interface R\n"
    "  fun turns(): Good\n"
    "  fun late(): IM\n"
    "interface Test\n"
    "  fun z(s: S, r: R)\n";
  TEST_COMPILE(src.c_str());

  size_t answers = subtype_finite_answers();
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("s"), type_of("r"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  ASSERT_EQ(answers, subtype_finite_answers());
}

TEST_F(SubTypeTest, FiniteCheckWithoutAnAnswerForAUnionMemberHasNone)
{
  // M needs a concrete type argument, because only a One fits its constraint: an
  // Other isn't a Big. The constraint of IM is an intersection, which doesn't
  // count as needing one. So S isn't an R. But a check of Other and Big that
  // can't use the table takes too many steps, so there's no answer.
  std::string late;
  std::string start;
  std::string src = late_class() +
    late_interface("Bad", "U8", "U16", &late) + turning_types(&start) +
    "class val Other\n"
    "  fun big(): " + late + " => big()\n"
    "interface val Big\n"
    "  fun big(): Bad\n"
    "trait val Tr\n"
    "class val One is Tr\n"
    "class val Two\n"
    "class val M\n"
    "  fun m[T: (One | (Other & Big))](): None => None\n"
    "interface val IM\n"
    "  fun m[T: ((One | Two) & Tr)](): None\n"
    "class S\n"
    "  fun turns(): " + start + " => turns()\n"
    "  fun late(): M => late()\n"
    "interface R\n"
    "  fun turns(): Good\n"
    "  fun late(): IM\n"
    "interface Test\n"
    "  fun z(s: S, r: R)\n";
  TEST_COMPILE(src.c_str());

  size_t answers = subtype_finite_answers();
  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("s"), type_of("r"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  ASSERT_EQ(answers, subtype_finite_answers());
}

TEST_F(SubTypeTest, FiniteCheckStopsAtATypeThatIsTooLarge)
{
  // Each step makes ten copies of a type argument, so the types get ten times
  // as large until there is no argument left to copy. A check that went on
  // would have an answer, but with more type parameters it would run out of
  // memory.
  std::string t, i;
  const char* names[] = {"B", "C", "D", "E", "F"};

  for(const char* name : names)
  {
    std::string tuple = std::string("(") + name;

    for(int n = 1; n < 10; n++)
      tuple += std::string(", ") + name;

    t += tuple + "), ";
  }

  std::string src =
    "trait T[A, B, C, D, E, F]\n"
    "  fun m(): T[" + t + "U8]\n"
    "interface I[A, B, C, D, E, F]\n"
    "  fun m(): I[" + t + "U8]\n"
    "interface Test\n"
    "  fun z(a: T[U8, U8, U8, U8, U8, U8], b: I[U8, U8, U8, U8, U8, U8])\n";

  TEST_COMPILE(src.c_str());
  ASSERT_STOPS("a", "b");
}

TEST_F(SubTypeTest, OrderOfTheMethodsDoesntChangeTheAnswer)
{
  // Each family has a class and an interface with the same methods, which move,
  // drop and repeat type arguments, and add U8 to a union. So there's a finite
  // number of types. Each family is there with its methods in three orders.
  // Some random families need more work than a finite check can do by default,
  // and then the order can matter. So there's no limit here.
  FiniteLimits limits(SIZE_MAX, SIZE_MAX);
  const int families = 12;
  const int orders = 3;
  const int count = 4;
  std::mt19937 random(9);
  std::string src =
    "class W[X]\n"
    "primitive P\n"
    "primitive Q\n";
  std::string test = "interface Test\n  fun z(last: None";

  for(int family = 0; family < families; family++)
  {
    const char* params[] = {"A", "B", "C", "D"};
    const char* args[] = {"P", "Q", "W[P]", "(P, Q)", "W[Q]"};
    std::string start;
    std::vector<std::pair<std::string, std::string>> methods;

    for(int i = 0; i < count; i++)
      start += std::string((i == 0) ? "[" : ", ") + args[random() % 5];

    start += "]";

    for(int m = 0; m < 3; m++)
    {
      std::string name = "  fun m" + std::to_string(m) + "(): ";
      std::string lists[2];

      for(auto& list : lists)
      {
        for(int i = 0; i < count; i++)
        {
          std::string param = params[random() % count];
          size_t kind = random() % 24;
          list += std::string((i == 0) ? "[" : ", ") + ((kind == 0) ? "P" :
            (kind == 1) ? ("(" + param + " | U8)") : param);
        }

        list += "]";
      }

      methods.push_back({name + "NAME" + lists[0] + " => m" +
        std::to_string(m) + "()\n", name + "NAME" + lists[1] + "\n"});
    }

    // This one can be wrong, for some of the types.
    methods.push_back({"  fun last(): (A | B) => last()\n",
      "  fun last(): (" + std::string((family % 3 == 0) ? "A" :
        "A | B | P | Q | W[P] | W[Q] | U8") + " | (P, Q))\n"});

    for(int order = 0; order < orders; order++)
    {
      std::string name = std::to_string(family) + "x" + std::to_string(order);
      std::string sub = "class T" + name + "[A, B, C, D]\n";
      std::string super = "interface I" + name + "[A, B, C, D]\n";

      for(auto method : methods)
      {
        if(method.first.find("NAME") != std::string::npos)
        {
          method.first.replace(method.first.find("NAME"), 4, "T" + name);
          method.second.replace(method.second.find("NAME"), 4, "I" + name);
        }

        sub += method.first;
        super += method.second;
      }

      src += sub + super;
      test += ",\n    t" + name + ": T" + name + start + ",\n    i" + name +
        ": I" + name + start;
      seeded_shuffle(methods.data(), methods.size(), &random);
    }
  }

  src += test + ")\n";
  TEST_COMPILE(src.c_str());
  size_t finite_answers = subtype_finite_answers();
  size_t answers[2] = {0, 0};

  for(int family = 0; family < families; family++)
  {
    SCOPED_TRACE(family);
    bool first = false;

    for(int order = 0; order < orders; order++)
    {
      SCOPED_TRACE(order);
      std::string name = std::to_string(family) + "x" + std::to_string(order);
      bool stopped = false;
      bool ok = is_subtype_noting_guard(type_of(("t" + name).c_str()),
        type_of(("i" + name).c_str()), &stopped, &opt);
      ASSERT_FALSE(stopped);

      if(order == 0)
        first = ok;

      ASSERT_EQ(first, ok);
    }

    answers[first ? 1 : 0]++;
  }

  // There are families with each answer, and the finite check gives some.
  ASSERT_LT(2u, answers[0]);
  ASSERT_LT(2u, answers[1]);
  ASSERT_LT(finite_answers + 5, subtype_finite_answers());
}

TEST_F(SubTypeTest, LastingChecksHaveNoLimitOnTheirWork)
{
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "class C\n"
    "  fun f(): C => f()\n"
    "interface Test\n"
    "  fun z(c: C, i: I)\n";

  TEST_COMPILE(src);

  subtype_work_limit_t outer = subtype_limit_work(1);
  size_t before = subtype_work_count();
  subtype_isolated_state_t saved = subtype_lasting_begin();
  bool lasting = is_subtype(type_of("c"), type_of("i"), NULL, &opt);
  subtype_isolate_end(saved);
  size_t work = subtype_work_count() - before;
  bool first = is_subtype(type_of("c"), type_of("i"), NULL, &opt);
  bool after = is_subtype(type_of("c"), type_of("i"), NULL, &opt);

  ASSERT_TRUE(subtype_unlimit_work(outer));
  ASSERT_TRUE(lasting);
  ASSERT_FALSE(first);
  // The work of a result that the program keeps isn't a part of any one check.
  ASSERT_EQ(0u, work);
  ASSERT_FALSE(after);
}

TEST_F(SubTypeTest, WorkOfAnIsolatedFiniteCheckDoesntCount)
{
  std::string start;
  std::string src = turning_types(&start) +
    "interface Test\n"
    "  fun z(a: " + start + ", good: Good)\n";
  TEST_COMPILE(src.c_str());

  subtype_count_work(true);
  size_t before = subtype_work_count();
  subtype_isolated_state_t saved = subtype_isolate_begin();
  ASSERT_DECIDED_FINITELY(true, "a", "good");
  subtype_isolate_end(saved);
  size_t isolated = subtype_work_count() - before;
  ASSERT_DECIDED_FINITELY(true, "a", "good");
  size_t counted = subtype_work_count() - before - isolated;
  subtype_count_work(false);

  ASSERT_EQ(0u, isolated);
  ASSERT_LT(0u, counted);
}

TEST_F(SubTypeTest, WorkOfALimitInAnIsolatedCheckDoesntCount)
{
  const char* src =
    "interface I\n"
    "  fun f(): I\n"
    "class C\n"
    "  fun f(): C => f()\n"
    "interface Test\n"
    "  fun z(c: C, i: I)\n";
  TEST_COMPILE(src);

  subtype_work_limit_t outer = subtype_limit_work(1000);
  size_t before = subtype_work_count();
  subtype_isolated_state_t saved = subtype_isolate_begin();
  subtype_work_limit_t inner = subtype_limit_work(1);
  is_subtype(type_of("c"), type_of("i"), NULL, &opt);
  bool inner_spent = subtype_unlimit_work(inner);
  subtype_isolate_end(saved);
  size_t work = subtype_work_count() - before;
  bool outer_spent = subtype_unlimit_work(outer);

  ASSERT_TRUE(inner_spent);
  ASSERT_EQ(0u, work);
  ASSERT_FALSE(outer_spent);
}

TEST_F(SubTypeTest, IsolatedCheckUnderALimitIsNotAFiniteCheck)
{
  std::string start;
  std::string src = turning_types(&start) +
    "interface Test\n"
    "  fun z(a: " + start + ", good: Good)\n";
  TEST_COMPILE(src.c_str());

  size_t answers = subtype_finite_answers();
  subtype_work_limit_t outer = subtype_limit_work(SIZE_MAX / 2);
  subtype_isolated_state_t saved = subtype_isolate_begin();
  bool stopped = false;
  bool ok = is_subtype_noting_guard(type_of("a"), type_of("good"), &stopped,
    &opt);
  subtype_isolate_end(saved);
  subtype_unlimit_work(outer);

  ASSERT_FALSE(ok);
  ASSERT_TRUE(stopped);
  ASSERT_EQ(answers, subtype_finite_answers());
  ASSERT_DECIDED_FINITELY(true, "a", "good");
}

TEST_F(SubTypeTest, CheckThatTriedAFiniteCheckIsKept)
{
  // The other runs have fewer parts than the minimum here.
  for(bool answer : {true, false})
  {
    SCOPED_TRACE(answer);
    TearDown();
    SetUp();
    std::string start;
    std::string src = turning_types(&start) +
      "interface Test\n"
      "  fun z(a: " + start + ", good: Good)\n";
    TEST_COMPILE(src.c_str());

    FiniteLimits limits(answer ? SIZE_MAX : 100, SIZE_MAX);
    size_t answers = subtype_finite_answers();
    size_t work[2];
    subtype_kept_start(SIZE_MAX);

    for(size_t i = 0; i < 2; i++)
    {
      subtype_count_work(true);
      size_t before = subtype_work_count();
      EXPECT_EQ(answer, is_subtype(type_of("a"), type_of("good"), NULL, &opt));
      work[i] = subtype_work_count() - before;
      subtype_count_work(false);
    }

    subtype_kept_stop();
    EXPECT_GT(work[0], (size_t)0);
    EXPECT_EQ((size_t)0, work[1]);
    EXPECT_EQ(answers + (answer ? 1 : 0), subtype_finite_answers());
  }
}

TEST_F(SubTypeTest, OnlyAnUnlimitedCheckCanBeFinite)
{
  std::string start;
  std::string src = turning_types(&start) +
    "interface Test\n"
    "  fun z(a: " + start + ", good: Good)\n";
  TEST_COMPILE(src.c_str());

  // In a computation that can lead back to itself, there's no finite check.
  subtype_isolated_state_t saved = subtype_lasting_begin();
  bool lasting = is_subtype(type_of("a"), type_of("good"), NULL, &opt);
  subtype_isolated_state_t inner = subtype_isolate_begin();
  bool in_lasting = is_subtype(type_of("a"), type_of("good"), NULL, &opt);
  subtype_isolate_end(inner);
  subtype_isolate_end(saved);
  ASSERT_FALSE(lasting);
  ASSERT_FALSE(in_lasting);

  // An isolated check has no limit itself, but the caller has one.
  subtype_work_limit_t outer = subtype_limit_work(100000000);
  saved = subtype_isolate_begin();
  bool limited = is_subtype(type_of("a"), type_of("good"), NULL, &opt);
  subtype_isolate_end(saved);
  ASSERT_FALSE(subtype_unlimit_work(outer));
  ASSERT_FALSE(limited);

  saved = subtype_isolate_begin();
  bool isolated = is_subtype(type_of("a"), type_of("good"), NULL, &opt);
  subtype_isolate_end(saved);
  ASSERT_TRUE(isolated);
  ASSERT_DECIDED_FINITELY(true, "a", "good");
}

TEST_F(SubTypeTest, KeptAnswerSaysWhetherTheCheckCouldBeFinite)
{
  std::string start;
  std::string src = turning_types(&start) +
    "interface Test\n"
    "  fun z(a: " + start + ", good: Good)\n";
  TEST_COMPILE(src.c_str());

  for(bool lasting_first : {true, false})
  {
    SCOPED_TRACE(lasting_first);
    subtype_kept_start(0);

    for(bool lasting : {lasting_first, !lasting_first})
    {
      subtype_isolated_state_t saved = lasting ? subtype_lasting_begin() :
        subtype_isolate_begin();
      bool ok = is_subtype(type_of("a"), type_of("good"), NULL, &opt);
      subtype_isolate_end(saved);
      EXPECT_EQ(!lasting, ok);
    }

    subtype_kept_stop();
  }
}

TEST_F(SubTypeTest, SizeOfATypeHasTheCapabilityChanges)
{
  const char* src =
    "class C[A: Any #any]\n"
    "interface Test\n"
    "  fun z[X: Any #any](a: None, b: C[U8], c: (C[U8] | None), x: X)\n";

  TEST_COMPILE(src);
  ASSERT_EQ(1u, type_assume_size(type_of("a")));
  ASSERT_EQ(2u, type_assume_size(type_of("b")));
  ASSERT_EQ(4u, type_assume_size(type_of("c")));
  ASSERT_EQ(1u, type_assume_size(type_of("x")));

  ast_t* changed = ast_dup(type_of("b"));
  ast_t* arg = ast_child(ast_childidx(changed, 2));
  ast_replace(&arg, ast_dup(type_of("x")));
  ASSERT_EQ(2u, type_assume_size(changed));
  type_view(arg, CAPENTRY_VIEW_UPPER, TK_CAP_ANY, TK_EPHEMERAL, TK_ISO,
    TK_EPHEMERAL, TK_NONE, arg);
  size_t length = cap_series_length(arg);
  ASSERT_LT(0u, length);
  ASSERT_EQ(2u + length, type_assume_size(changed));
  ast_free_unattached(changed);
}

TEST_F(SubTypeTest, HashOfAUnionHasAllMembers)
{
  // a, b, d and e each leave out one of four classes. In any order of the
  // classes, two of them have the same least and greatest member, so a hash
  // needs the other members too.
  const char* src =
    "class A\nclass B\nclass C\nclass D\n"
    "interface Test\n"
    "  fun z(a: (A | B | D), b: (A | C | D), c: (D | B | A), d: (B | C | D),\n"
    "    e: (A | B | C), f: (A | B | A | D))\n";

  TEST_COMPILE(src);
  std::set<uint64_t> hashes;

  for(const char* name : {"a", "b", "d", "e"})
    hashes.insert(type_assume_hash_caps(type_of(name)));

  ASSERT_EQ(4u, hashes.size());
  ASSERT_EQ(type_assume_hash_caps(type_of("a")),
    type_assume_hash_caps(type_of("c")));
  ASSERT_EQ(type_assume_hash_caps(type_of("a")),
    type_assume_hash_caps(type_of("f")));
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckHasTheTypesThatDontMatch)
{
  for(bool last : {false, true})
  {
    SCOPED_TRACE(last);
    TearDown();
    SetUp();
    std::string sub = "  fun part(): Has[U8] => part()\n";
    std::string super = "  fun part(): IHas[U16]\n";
    std::string start;
    std::string src = turning_types(&start);
    std::string turns = "  fun turns(): " + start + " => turns()\n";
    src +=
      "class Has[A]\n"
      "  fun has(): A => has()\n"
      "interface IHas[A]\n"
      "  fun has(): A\n"
      "class Holder\n" + (last ? (turns + sub) : (sub + turns)) +
      "interface I\n" + (last ? "" : super) + "  fun turns(): Good\n" +
      (last ? super : "") +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let b: I = Holder\n";

    const char* errs[] = {"right side must be a subtype of left side", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_frame_contains(0, "U8 val is not a subtype of U16 val"));
    DO(check_frame_contains(0,
      "Has[U8 val] ref is not a subtype of IHas[U16 val] ref"));
    DO(check_no_frame_contains(0, "recursion-divergence guard"));
    DO(check_no_frame_contains(0, "Turns"));
  }
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckShowsWhereTheTypesAre)
{
  // Has[U8] isn't an IHas[U16], and Has[U32] isn't an IHas[U64]. The check
  // first finds that out for Either, which is right all the same. The error is
  // about Both. It has the details of the first reason only.
  std::string start;
  std::string src =
    "class Holder\n"
    "  fun first(): Either => first()\n"
    "  fun second(): Outer => second()\n"
    "  fun turns(): Start => turns()\n"
    "class Either\n"
    "  fun one(): Has[U8] => one()\n"
    "  fun two(): Has[U32] => two()\n"
    "class Outer\n"
    "  fun both(): Both => both()\n"
    "class Both\n"
    "  fun one(): Has[U8] => one()\n"
    "  fun two(): Has[U32] => two()\n"
    "interface I\n"
    "  fun first(): IEither\n"
    "  fun second(): IOuter\n"
    "  fun turns(): Good\n"
    "interface IEither\n"
    "  fun one(): (IHas[U16] | IHas[U8])\n"
    "  fun two(): (IHas[U64] | IHas[U32])\n"
    "interface IOuter\n"
    "  fun both(): IBoth\n"
    "interface IBoth\n"
    "  fun one(): IHas[U16]\n"
    "  fun two(): IHas[U64]\n"
    "class Has[A]\n"
    "  fun has(): A => has()\n"
    "interface IHas[A]\n"
    "  fun has(): A\n" +
    turning_types(&start) +
    "type Start is " + start + "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: I = Holder\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_no_frame_contains(0, "recursion-divergence guard"));

  size_t line = 0;

  for(errormsg_t* e = errors_get_first(opt.check.errors)->frame; e != NULL;
    e = e->frame)
  {
    if(strcmp(e->msg, "U8 val is not a subtype of U16 val") == 0)
      line = e->line;
  }

  // This is the U8 of Both. Either has one in line 6.
  ASSERT_EQ(11u, line);
  DO(check_no_frame_contains(0, "U32 val is not a subtype of U64 val"));
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckHasTheCapabilitiesThatDontFit)
{
  // The check gets to the wrong capability of `two` last.
  std::string start;
  std::string src =
    "class Holder\n"
    "  fun inner(): Inner => inner()\n"
    "  fun turns(): Start => turns()\n"
    "class Inner\n"
    "  fun one(): Has[U8] => one()\n"
    "  fun two(): Has[U32] box => two()\n"
    "interface I\n"
    "  fun inner(): IInner\n"
    "  fun turns(): Good\n"
    "interface IInner\n"
    "  fun one(): IHas[U16]\n"
    "  fun two(): IHas[U32]\n"
    "class Has[A]\n"
    "  fun has(): A => has()\n"
    "interface IHas[A]\n"
    "  fun has(): A\n" +
    turning_types(&start) +
    "type Start is " + start + "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: I = Holder\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_no_frame_contains(0, "recursion-divergence guard"));
  DO(check_frame_contains(0, "box is not a subcap of ref"));
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckHasNoCircle)
{
  // Inner is wrong because of `one`. That makes Back wrong. Inner needs Back
  // too, but that isn't why it's wrong.
  std::string start;
  std::string src =
    "class Holder\n"
    "  fun back(): Back => back()\n"
    "  fun turns(): Start => turns()\n"
    "class Back\n"
    "  fun inner(): Inner => inner()\n"
    "class Inner\n"
    "  fun back(): Back => back()\n"
    "  fun one(): Has[U8] => one()\n"
    "interface I\n"
    "  fun back(): IBack\n"
    "  fun turns(): Good\n"
    "interface IBack\n"
    "  fun inner(): IInner\n"
    "interface IInner\n"
    "  fun back(): IBack\n"
    "  fun one(): IHas[U16]\n"
    "class Has[A]\n"
    "  fun has(): A => has()\n"
    "interface IHas[A]\n"
    "  fun has(): A\n" +
    turning_types(&start) +
    "type Start is " + start + "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: I = Holder\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_no_frame_contains(0, "recursion-divergence guard"));
  DO(check_frame_contains(0,
    "Inner ref is not a subtype of IInner ref: method 'one' has an"));
  DO(check_no_frame_contains(0,
    "Inner ref is not a subtype of IInner ref: method 'back' has an"));
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckHasEachWrongMethodAndNoOther)
{
  // The check stops at the first wrong method. `a`, `d` and `same` are right,
  // but without a finite check, `a` goes over a limit. `same` leads back to the
  // types of the check. `c` and `e` are wrong for the same reason.
  const char* sub[] = {
    "  fun a(): T[U8, String, (U8, None), U8, (U8, None)]\n",
    "  fun b(): String\n", "  fun c(): Has[U8]\n", "  fun d(): Has[U8]\n",
    "  fun e(): Has[U8]\n", "  fun same(): S^\n"};
  const char* super[] = {
    "  fun a(): I[U8, String, (U8, None), U8, (U8, None)]\n",
    "  fun b(): U8\n", "  fun c(): IHas[U16]\n", "  fun d(): IHas[U8]\n",
    "  fun e(): IHas[U16]\n", "  fun same(): R\n"};

  for(const char* order : {"012345", "543210", "315042", "241503"})
  {
    SCOPED_TRACE(order);
    TearDown();
    SetUp();
    std::string src =
      "interface I[A, B, C, D, E]\n"
      "  fun m2(): I[E, D, D, C, C]\n"
      "  fun m1(): I[C, B, B, D, B]\n"
      "  fun m0(): I[None, A, B, A, E]\n"
      "trait T[A, B, C, D, E]\n"
      "  fun m2(): T[E, D, None, C, C]\n"
      "  fun m1(): T[None, B, B, D, B]\n"
      "  fun m0(): T[None, B, B, A, E]\n"
      "class Has[A]\n"
      "  fun has(): A => has()\n"
      "interface IHas[A]\n"
      "  fun has(): A\n";
    std::string wrong = "trait S\n";
    std::string all = "interface R\n";

    for(const char* p = order; *p != '\0'; p++)
    {
      wrong += sub[*p - '0'];
      all += super[*p - '0'];
    }

    src += wrong + all +
      "class P\n"
      "  fun f(s: S): R => s\n";

    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_no_frame_contains(0, "too many steps"));
    DO(check_no_frame_contains(0, "method 'a'"));
    DO(check_no_frame_contains(0, "method 'd'"));
    DO(check_no_frame_contains(0, "method 'm"));
    DO(check_no_frame_contains(0, "method 'same'"));
    DO(check_frame_contains(0, "method 'b' has an incompatible signature"));
    DO(check_frame_contains(0, "method 'c' has an incompatible signature"));
    DO(check_frame_contains(0, "method 'e' has an incompatible signature"));

    size_t reasons = 0;

    for(errormsg_t* frame = nth_error(0)->frame; frame != NULL;
      frame = frame->frame)
    {
      if(strstr(frame->msg, "method 'has' has an incompatible") != NULL)
        reasons++;
    }

    ASSERT_EQ(1u, reasons);
  }
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckDoesntHaveAPartWithoutAnAnswer)
{
  // Without a finite check, `a` goes over a limit. The finite check has an
  // answer before it gets to the types of `far`. Those lead back to Orders with
  // a new copy of C each time (see
  // FiniteCheckEndsWhenAGenericMethodMakesManyCopies). So the check stops there
  // while it finds the reasons for the error. The same goes for the types of
  // `large`, which lead to one with more nodes than a finite check allows. A
  // NoBad isn't an IBad because it has no `bad`, and not because of `huge`.
  std::string tuple = "(U8";

  for(int i = 0; i < 6000; i++)
    tuple += ", U8";

  tuple += ")";
  std::string src =
    "interface I[A, B, C, D, E]\n"
    "  fun m2(): I[E, D, D, C, C]\n"
    "  fun m1(): I[C, B, B, D, B]\n"
    "  fun m0(): I[None, A, B, A, E]\n"
    "trait T[A, B, C, D, E]\n"
    "  fun m2(): T[E, D, None, C, C]\n"
    "  fun m1(): T[None, B, B, D, B]\n"
    "  fun m0(): T[None, B, B, A, E]\n"
    "class Orders[X0, X1, X2, X3]\n"
    "  fun m(): Orders[X1, X2, X3, X0] => m()\n"
    "  fun n(): Orders[X1, X0, X2, X3] => n()\n"
    "  fun p[C: Any #share](): Orders[C, X1, X2, X3] => p[C]()\n"
    "interface IOrders\n"
    "  fun m(): IOrders\n"
    "  fun n(): IOrders\n"
    "  fun p[C: Any #share](): IOrders\n"
    "class Has[A]\n"
    "  fun has(): A => has()\n"
    "interface IHas[A]\n"
    "  fun has(): A\n"
    "class Large\n"
    "  fun get(): Has[" + tuple + "] => get()\n"
    "interface ILarge\n"
    "  fun get(): IHas[" + tuple + "]\n"
    "class NoBad\n"
    "  fun huge(): Has[" + tuple + "] => huge()\n"
    "interface IBad\n"
    "  fun bad(): U16\n"
    "  fun huge(): IHas[" + tuple + "]\n"
    "class S\n"
    "  fun a(): T[U8, String, (U8, None), U8, (U8, None)] => a()\n"
    "  fun wrong(): Has[U8] => wrong()\n"
    "  fun both(): NoBad => both()\n"
    "  fun far(): Orders[U8, None, U16, U32] => far()\n"
    "  fun large(): Large => large()\n"
    "  fun right(): Has[U8] => right()\n"
    "interface R\n"
    "  fun a(): I[U8, String, (U8, None), U8, (U8, None)]\n"
    "  fun wrong(): IHas[U16]\n"
    "  fun both(): IBad\n"
    "  fun far(): IOrders\n"
    "  fun large(): ILarge\n"
    "  fun right(): IHas[U8]\n"
    "primitive P\n"
    "  fun f(s: S): R => s\n";

  size_t answers = subtype_finite_answers();
  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  ASSERT_LT(answers, subtype_finite_answers());
  DO(check_frame_contains(0, "method 'wrong' has an incompatible signature"));
  DO(check_no_frame_contains(0, "method 'far'"));
  DO(check_no_frame_contains(0, "method 'large'"));
  DO(check_frame_contains(0, "method 'both' has an incompatible signature"));
  DO(check_frame_contains(0, "it has no method 'bad'"));
  DO(check_no_frame_contains(0, "method 'huge'"));
  DO(check_no_frame_contains(0, "method 'right'"));
}

TEST_F(SubTypeTest, FiniteCheckHasALimitOnTheSearchForTheReasons)
{
  // `wrong` gives an answer at once. To find out whether `orders` is wrong too
  // takes a check of all orders of the type arguments. That's within the limit
  // for 7, which have 5,040 orders, but not for 8, which have 40,320. The error
  // names `later` too, even if the search stopped.
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    TearDown();
    SetUp();
    std::string more = (i == 0) ? "" : ", T7";
    std::string rest = "T2, T3, T4, T5, T6" + more;
    std::string src =
      "class Orders[T0, T1, " + rest + "]\n"
      "  fun r(): Orders[T1, " + rest + ", T0] => r()\n"
      "  fun s(): Orders[T1, T0, " + rest + "] => s()\n"
      "interface IOrders\n"
      "  fun r(): IOrders\n"
      "  fun s(): IOrders\n"
      "class Has[A]\n"
      "  fun has(): A => has()\n"
      "interface IHas[A]\n"
      "  fun has(): A\n"
      "class S\n"
      "  fun wrong(): Has[U8] => wrong()\n"
      "  fun orders(): Orders[U8, U16, U32, U64, I8, I16, I32" +
        std::string((i == 0) ? "" : ", I64") + "] => orders()\n"
      "  fun later(): Has[U32] => later()\n"
      "interface R\n"
      "  fun wrong(): IHas[U16]\n"
      "  fun orders(): IOrders\n"
      "  fun later(): IHas[U64]\n"
      "interface Test\n"
      "  fun z(s: S, r: R)\n";

    TEST_COMPILE(src.c_str());
    size_t answers = subtype_finite_answers();
    errorframe_t frame = NULL;
    subtype_count_work(true);
    size_t before = subtype_work_count();
    bool ok = is_subtype(type_of("s"), type_of("r"), &frame, &opt);
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    bool wrong = frame_contains(frame, "method 'wrong'");
    bool orders = frame_contains(frame, "method 'orders'");
    bool later = frame_contains(frame, "method 'later'") &&
      frame_contains(frame,
        "Has[U32 val] ref is not a subtype of IHas[U64 val] ref");
    errorframe_discard(&frame);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(wrong);
    ASSERT_FALSE(orders);
    ASSERT_TRUE(later);
    ASSERT_EQ(answers + 1, subtype_finite_answers());
  }

  // The work of a finite check counts. For each order of 7 type arguments, it
  // makes the types of two methods, and each one names all of the arguments.
  ASSERT_LT(5040u * 2 * 7, work[0]);

  // Without the limit, it would be about eight times as much.
  ASSERT_LT(work[0], work[1]);
  ASSERT_LT(work[1], work[0] * 4);
}

TEST_F(SubTypeTest, FiniteCheckHasALimitOnTheMemoryForTheReasons)
{
  // `wrong` gives an answer at once. To find out whether `orders` is wrong too,
  // the table would get the 5,040 orders of the type arguments.
  const char* src =
    "class Orders[T0, T1, T2, T3, T4, T5, T6]\n"
    "  fun r(): Orders[T1, T2, T3, T4, T5, T6, T0] => r()\n"
    "  fun s(): Orders[T1, T0, T2, T3, T4, T5, T6] => s()\n"
    "interface IOrders\n"
    "  fun r(): IOrders\n"
    "  fun s(): IOrders\n"
    "class Has[A]\n"
    "  fun has(): A => has()\n"
    "interface IHas[A]\n"
    "  fun has(): A\n"
    "class S\n"
    "  fun wrong(): Has[U8] => wrong()\n"
    "  fun orders(): Orders[U8, U16, U32, U64, I8, I16, I32] => orders()\n"
    "interface R\n"
    "  fun wrong(): IHas[U16]\n"
    "  fun orders(): IOrders\n"
    "interface Test\n"
    "  fun z(s: S, r: R)\n";

  TEST_COMPILE(src);
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    FiniteLimits limits(SIZE_MAX, (i == 0) ? SIZE_MAX : 2000);
    size_t answers = subtype_finite_answers();
    errorframe_t frame = NULL;
    subtype_count_work(true);
    size_t before = subtype_work_count();
    bool ok = is_subtype(type_of("s"), type_of("r"), &frame, &opt);
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    bool wrong = frame_contains(frame, "method 'wrong'");
    bool orders = frame_contains(frame, "method 'orders'");
    errorframe_discard(&frame);
    ASSERT_FALSE(ok);
    ASSERT_TRUE(wrong);
    ASSERT_FALSE(orders);
    ASSERT_EQ(answers + 1, subtype_finite_answers());
  }

  ASSERT_LT(work[1] * 4, work[0]);
}

TEST_F(SubTypeTest, FiniteCheckOnlyForTheErrorsHasALimit)
{
  // The first run finds out that the end of the chain of 25 types is wrong, so
  // this needs a finite check only for the errors. That gets to most orders of
  // the type arguments first. There are 5,040 or 40,320 of them.
  for(int count : {7, 8})
  {
    SCOPED_TRACE(count);
    TearDown();
    SetUp();
    std::string params = "T0, T1", turned = "T1", swapped = "T1, T0";
    std::string args = "U8, U16";
    const char* others[] = {"U32", "U64", "I8", "I16", "I32", "I64"};

    for(int i = 2; i < count; i++)
    {
      std::string param = ", T" + std::to_string(i);
      params += param;
      turned += param;
      swapped += param;
      args += ", " + std::string(others[i - 2]);
    }

    turned += ", T0";
    std::string src =
      "class Orders[" + params + "]\n"
      "  fun r(): Orders[" + turned + "] => r()\n"
      "  fun s(): Orders[" + swapped + "] => s()\n"
      "interface IOrders\n"
      "  fun r(): IOrders\n"
      "  fun s(): IOrders\n"
      "class Holder\n"
      "  fun orders(): Orders[" + args + "] => orders()\n"
      "  fun next(): Next0 => next()\n"
      "interface Bad\n"
      "  fun orders(): IOrders\n"
      "  fun next(): INext0\n"
      "class Has[A]\n"
      "  fun has(): A => has()\n"
      "interface IHas[A]\n"
      "  fun has(): A\n"
      "interface Test\n"
      "  fun z(a: Holder, bad: Bad)\n";

    for(int i = 0; i < 25; i++)
    {
      std::string n = std::to_string(i);
      std::string next = std::to_string(i + 1);
      bool end = (i == 24);
      src += "class Next" + n + "\n"
        "  fun next(): " + (end ? "Has[U8]" : ("Next" + next)) + " => next()\n"
        "interface INext" + n + "\n"
        "  fun next(): " + (end ? "IHas[U16]" : ("INext" + next)) + "\n";
    }

    TEST_COMPILE(src.c_str());
    size_t answers = subtype_finite_answers();
    ASSERT_DECIDED(false, "a", "bad");
    ASSERT_EQ(answers, subtype_finite_answers());
    errorframe_t frame = NULL;
    errorframe(&frame, NULL, 0, 0, "before");
    errormsg_t* first = frame;
    ASSERT_FALSE(is_subtype(type_of("a"), type_of("bad"), &frame, &opt));
    bool kept = (frame == first);
    bool found = kept && frame_contains(frame->frame, "method 'next'");
    errorframe_discard(&frame);
    ASSERT_TRUE(kept);
    ASSERT_TRUE(found);
    ASSERT_EQ(answers + ((count == 7) ? 1 : 0), subtype_finite_answers());
  }
}

TEST_F(SubTypeTest, ErrorOfAFiniteCheckEndsInAChainThatIsTooLong)
{
  // It takes 310 steps to get to the type whose `all` is wrong. The error has
  // the first ones.
  std::string start;
  std::string src = late_class() +
    late_interface("I", "U8", "U16", &start) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: I = " + start + "\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
  DO(check_no_frame_contains(0, "recursion-divergence guard"));

  DO(check_frame_contains(0, "method 'next' has an incompatible signature"));
  ASSERT_LT(count_frames(errors_get_first(opt.check.errors)), 300u);
}

TEST_F(SubTypeTest, FiniteCheckInATemporaryScopeHasTheSameAnswer)
{
  std::string start;
  std::string src = late_class() +
    late_interface("Good", "U8", "U8", &start) +
    late_interface("Bad", "U8", "U16", &start) +
    "interface Test\n"
    "  fun z(a: " + start + ", good: Good, bad: Bad)\n";

  TEST_COMPILE(src.c_str());
  subtype_temp_typeparam_enter();
  ASSERT_DECIDED_FINITELY(true, "a", "good");
  subtype_temp_typeparam_enter();
  ASSERT_DECIDED_FINITELY(true, "a", "good");
  ASSERT_DECIDED_FINITELY(false, "a", "bad");
  subtype_temp_typeparam_leave();
  subtype_temp_typeparam_leave();
  ASSERT_DECIDED_FINITELY(true, "a", "good");
}

TEST_F(SubTypeTest, MatchCanUseAFiniteCheck)
{
  std::string start;
  std::string src = turning_types(&start) +
    "primitive P\n"
    "  fun f(x: (" + start + " | String)): U8 =>\n"
    "    match \\exhaustive\\ x\n"
    "    | let g: Good => 0\n"
    "    | let s: String => 1\n"
    "    end\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(SubTypeTest, FiniteCheckFindsCasesAndCastsThatAreNotNeeded)
{
  std::string start;
  std::string types = turning_types(&start);
  std::string head = types + "type Start is " + start + "\n"
    "primitive P\n"
    "  fun f(x: Start): ";

  const char* else_errs[] =
    {"match is exhaustive, the else clause is unreachable", NULL};
  DO(test_expected_errors((head +
    "U8 =>\n"
    "    match x\n"
    "    | let g: Good => 0\n"
    "    else 1 end\n").c_str(), "expr", else_errs));

  TearDown();
  SetUp();
  const char* case_errs[] = {"match contains unreachable cases", NULL};
  DO(test_expected_errors((head +
    "U8 =>\n"
    "    match x\n"
    "    | let g: Good => 0\n"
    "    | let s: Start => 1\n"
    "    end\n").c_str(), "expr", case_errs));

  TearDown();
  SetUp();
  const char* as_errs[] = {"Cannot cast to subtype", NULL};
  DO(test_expected_errors((head +
    "Good ? =>\n"
    "    x as Good\n").c_str(), "expr", as_errs));
}

TEST_F(SubTypeTest, FiniteCheckOfAUnionWithManyMembers)
{
  // None of the members is right because of another one, so each is a part of
  // its own.
  std::string start;
  std::string src = late_class() +
    late_interface("Good", "U8", "U8", &start) +
    late_interface("Bad", "U8", "U16", &start);
  std::string members;

  for(int i = 0; i < 300; i++)
  {
    std::string name = "Member" + std::to_string(i);
    src += "class " + name + "\n"
      "  fun next(): " + name + " => next()\n"
      "  fun all(): (Fine, Fine, Fine) => all()\n"
      "  fun only" + std::to_string(i) + "() => None\n";
    members += name + " | ";
  }

  src +=
    "interface Test\n"
    "  fun z(a: (" + members + start + "), good: Good, bad: Bad)\n";

  TEST_COMPILE(src.c_str());
  ASSERT_DECIDED_FINITELY(true, "a", "good");
  ASSERT_DECIDED_FINITELY(false, "a", "bad");
}

TEST_F(SubTypeTest, FiniteCheckOfAConstraintThatNeedsTheSameTypes)
{
  // To find the capabilities that B can have, ponyc compares Holder with I. It
  // does that while it compares Holder with I.
  for(bool last : {false, true})
  {
    SCOPED_TRACE(last);
    TearDown();
    SetUp();
    std::string start;
    std::string src = late_class() +
      late_interface("Good", "U8", "U8", &start) +
      late_interface("Bad", "U8", "U16", &start);
    std::string sub = "  fun part[B: (Holder val & I val)](): B => part[B]()\n";
    std::string super = "  fun part[B: (Holder val & I val)](): B\n";
    std::string late = "  fun late(): " + start + " => late()\n";
    src +=
      "class Holder\n" + (last ? (late + sub) : (sub + late)) +
      "interface I\n" + (last ? "" : super) + "  fun late(): Good\n" +
      (last ? super : "") +
      "interface IBad\n" + (last ? "" : super) + "  fun late(): Bad\n" +
      (last ? super : "") +
      "interface Test\n"
      "  fun z(a: Holder, b: I, bad: IBad)\n";

    TEST_COMPILE(src.c_str());
    ASSERT_DECIDED(true, "a", "b");
    ASSERT_DECIDED(false, "a", "bad");
  }
}

TEST_F(SubTypeTest, ConstraintThatNeedsItsOwnTypesEnds)
{
  // To find the capabilities that B can have, ponyc compares C with I, and that
  // compares `part` of each one. So it needs the capabilities of B again.
  struct {const char* in_class; const char* in_interface;} cases[] = {
    {"(C[A] & I[A])", "(C[A] & I[A])"},
    {"(C[A] val & I[A] val)", "(C[A] val & I[A] val)"},
    // A larger type at each step.
    {"(C[(A, A)] & I[(A, A)])", "(C[(A, A)] & I[(A, A)])"}};

  for(const char* provides : {"", " is I[A]"})
  {
    for(const auto& c : cases)
    {
      SCOPED_TRACE(std::string(provides) + c.in_class);
      TearDown();
      SetUp();
      std::string src =
        "class C[A]" + std::string(provides) + "\n"
        "  fun part[B: " + c.in_class + "]() => None\n"
        "interface I[A]\n"
        "  fun part[B: " + c.in_interface + "]()\n"
        "primitive P\n"
        "  fun f(c: C[U8]): I[U8] => c\n";
      TEST_COMPILE(src.c_str());
    }
  }

  TearDown();
  SetUp();
  const char* src =
    "class C[A]\n"
    "  fun part[B: (C[A] & I)]() => None\n"
    "interface I\n"
    "  fun part[B: I]()\n"
    "primitive P\n"
    "  fun f(c: C[U8]) => c.part[C[U8]]()\n";
  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(SubTypeTest, FiniteCheckOfATypeParameterWithAUnionInItsConstraint)
{
  // B is a Counts, because Has[Has[U8]] isn't an IHas[IHas[U16]].
  std::string start;
  std::string src = turning_types(&start) +
    "class Has[A: Any #any]\n"
    "  fun has(): A => has()\n"
    "interface IHas[A: Any #any]\n"
    "  fun has(): A\n"
    "class Counts\n"
    "  fun has(): Has[U16] => has()\n"
    "  fun count(): U8 => 0\n"
    "interface ICount\n"
    "  fun count(): U8\n"
    "primitive P\n"
    "  fun f[B: ((Has[Has[U8]] | Counts) & IHas[IHas[U16]])](\n"
    "    a: (" + start + " | B)): (Good | ICount)\n"
    "  => a\n";
  TEST_COMPILE(src.c_str());
}
