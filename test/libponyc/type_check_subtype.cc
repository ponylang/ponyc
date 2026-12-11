#include <gtest/gtest.h>
#include <string>
#include <platform.h>
#include <type/subtype.h>
#include <type/alias.h>
#include <type/assemble.h>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

class SubTypeTest: public PassTest
{};


// TODO: is_literal, is_constructable, is_known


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
    "  fun z(c1: C1, c2: C2, c3: C3,\n"
    "    t1: T1, t2: T2, t3: T3,\n"
    "    t1and2: (T1 & T2),\n"
    "    t3iso: T3 iso,\n"
    "    t3trn: T3 trn,\n"
    "    t1val: T1 val,\n"
    "    t1isoand2iso: (T1 iso & T2 iso),\n"
    "    t1trnand2trn: (T1 trn & T2 trn),\n"
    "    t1valand2box: (T1 val & T2 box),\n"
    "    t1refand2box: (T1 ref & T2 box))";

  TEST_COMPILE(src);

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
  ASSERT_FALSE(is_subtype(type_of("t1"), type_of("t1refand2box"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("t3iso"), type_of("t1refand2box"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t3iso"), type_of("t1valand2box"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t3trn"), type_of("t1refand2box"), NULL, &opt));
  ASSERT_FALSE(is_subtype(type_of("t3trn"), type_of("t1valand2box"), NULL, &opt));

  ASSERT_FALSE(is_subtype(type_of("t1val"), type_of("t1valand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t1refand2box"), type_of("t1"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("t1valand2box"), type_of("t1val"), NULL, &opt));

  // ephemerals
  ast_t* t3isohat = consume_type(type_of("t3iso"), TK_NONE, true, NULL, &opt);
  ast_t* t3trnhat = consume_type(type_of("t3trn"), TK_NONE, true, NULL, &opt);
  ASSERT_TRUE(is_subtype(t3isohat, type_of("t1refand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t3isohat, type_of("t1valand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t3trnhat, type_of("t1refand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t3trnhat, type_of("t1valand2box"), NULL, &opt));
  ast_free_unattached(t3isohat);
  ast_free_unattached(t3trnhat);

  ast_t* t1t2iso = consume_type(type_of("t1isoand2iso"), TK_NONE, true, NULL, &opt);
  ast_t* t1t2trn = consume_type(type_of("t1trnand2trn"), TK_NONE, true, NULL, &opt);
  ASSERT_TRUE(is_subtype(t1t2iso, type_of("t1refand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t1t2trn, type_of("t1refand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t1t2iso, type_of("t1valand2box"), NULL, &opt));
  ASSERT_TRUE(is_subtype(t1t2trn, type_of("t1valand2box"), NULL, &opt));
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
    "  fun z[X: (C1 box | C2 box)](t1valand2val: (T1 val & T2 val),\n"
    "    t1boxand2box: (T1 box & T2 box),\n"
    "    xand2box: (X & T2 box),\n"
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

  // No member of the union is a supertype of the intersection, but its
  // element X is a subtype of the whole union.
  ASSERT_TRUE(is_subtype(type_of("xand2box"), type_of("c1_or_c2"), NULL,
    &opt));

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
    "  fun z(i: I, foobar: (HasFoo & HasBar))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  // (HasFoo & HasBar) <: I — aggregate methods cover the interface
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

    "class HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "class HasBar\n"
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

    "class HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "class HasBar\n"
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

    "class HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "class HasBar\n"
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

    "class HasFoo\n"
    "  fun foo(): U32 => 1\n"

    "class HasBar\n"
    "  fun bar(): U32 => 2\n"

    "class HasBaz\n"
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

    "class WrongFoo\n"
    "  fun foo(): U64 => 1\n"

    "class RightFoo\n"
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
    "  fun z(c1: C1, c2: C2, c3: C3,\n"
    "    iofu: ((C1 | C2) & (C1 | C3)))";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("c1"), type_of("iofu"), NULL, &opt));

  // TODO: Fix this, intersect of non-independent and combinable types
  // ((C1 | C2) & (C1 | C3)) <: C1
  //ASSERT_TRUE(is_subtype(type_of("iofu"), type_of("c1"), NULL, &opt));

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

  // ((C1 | C2), (C1 | C2)) <: ((C1, C1) | (C1, C2) | (C2, C1) | (C2, C2))
  ASSERT_TRUE(is_subtype(type_of("tofu"), type_of("uoft4"), NULL, &opt));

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
    "    nn: (N1 & N1), n1n2: (N1 & N2), ss: (S1 & S2), s1n1: (S1 & N1),\n"
    "    nsn: (N1 & S1 & N2), bb: (@{(U32): U32} & @{(U64): U64}),\n"
    "    n1: N1, s1: S1, b1: @{(U32): U32},\n"
    "    any: Any, empty: Empty, empty_tag: Empty tag, empty_val: Empty val)";

  TEST_COMPILE(src);

  const char* isects[] = {"nn", "n1n2", "ss", "s1n1", "nsn", "bb"};
  const char* supers[] = {"any", "empty", "empty_tag", "empty_val"};

  for(const char* sub : isects)
  {
    for(const char* super : supers)
    {
      SCOPED_TRACE(std::string(sub) + " <: " + super);
      ASSERT_FALSE(is_subtype(type_of(sub), type_of(super), NULL, &opt));
      ASSERT_FALSE(is_subtype_constraint(type_of(sub), type_of(super), NULL,
        &opt));
      ASSERT_FALSE(is_subtype_ignore_cap(type_of(sub), type_of(super), NULL,
        &opt));
    }
  }

  // `iftype` checks against a constraint such as `Any #any`.
  ast_t* any_any = ast_childidx((ast_t*)ast_data(type_of("x")), 1);

  for(const char* sub : isects)
  {
    SCOPED_TRACE(std::string(sub) + " <: Any #any");
    ASSERT_FALSE(is_subtype_constraint(type_of(sub), any_any, NULL, &opt));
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
    "  fun z[A, B](tn: (TN1 & TN2), ab: (A & B),\n"
    "    arr: (this->N1 & this->N1), n1c: (N1 & C),\n"
    "    any: Any, empty: Empty)";

  TEST_COMPILE(src);

  for(const char* sub : {"tn", "ab", "arr"})
  {
    for(const char* super : {"any", "empty"})
    {
      SCOPED_TRACE(std::string(sub) + " <: " + super);
      ASSERT_FALSE(is_subtype_ignore_cap(type_of(sub), type_of(super), NULL,
        &opt));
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
    "  fun z(s_t: (SM ref & T box), t_s: (T box & SM ref),\n"
    "    n_t: (NM ref & T box), t_n: (T box & NM ref),\n"
    "    b_t: (@{(U32): U32} & T box), t_b: (T box & @{(U32): U32}),\n"
    "    ir: IR ref, ir_box: IR box, iv: IV val, iv_box: IV box)";

  TEST_COMPILE(src);

  // The struct or nosupertype member's `ref` doesn't make T's `box` a `ref`.
  for(const char* sub : {"s_t", "t_s", "n_t", "t_n"})
  {
    SCOPED_TRACE(sub);
    ASSERT_FALSE(is_subtype(type_of(sub), type_of("ir"), NULL, &opt));
    ASSERT_FALSE(is_subtype_constraint(type_of(sub), type_of("ir"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype(type_of(sub), type_of("ir_box"), NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), type_of("ir"), NULL,
      &opt));
  }

  // The bare lambda's `val` doesn't make T's `box` a `val`.
  for(const char* sub : {"b_t", "t_b"})
  {
    SCOPED_TRACE(sub);
    ASSERT_FALSE(is_subtype(type_of(sub), type_of("iv"), NULL, &opt));
    ASSERT_FALSE(is_subtype_constraint(type_of(sub), type_of("iv"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype(type_of(sub), type_of("iv_box"), NULL, &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), type_of("iv"), NULL,
      &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectIneligibleMemberIsNeutral)
{
  // For each X and E below, (X & E) and (E & X) are subtypes of an interface
  // exactly when E is: X can't be a subtype of these interfaces on its own.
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
    "class T1\n"
    "  fun box m1(): U32 => 1\n"
    "class T2\n"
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
  {
    src += ",\n    e" + std::to_string(e) + ": " + eligible[e];

    for(size_t x = 0; x < ineligible_count; x++)
    {
      std::string suffix = std::to_string(x) + "_" + std::to_string(e);
      src += ",\n    xe" + suffix + ": (" + ineligible[x] + " & " +
        eligible[e] + ")";
      src += ",\n    ex" + suffix + ": (" + eligible[e] + " & " +
        ineligible[x] + ")";
    }
  }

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
          std::string suffix = std::to_string(x) + "_" + std::to_string(e);

          for(const char* order : {"xe", "ex"})
          {
            std::string sub = order + suffix;
            bool actual = checks[c](type_of(sub.c_str()), type_of(super),
              NULL, &opt);

            EXPECT_EQ(expected, actual) << check_names[c] << ": (" <<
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
    "  fun z(n_c: (NM ref & C ref), s_c: (SM ref & C ref), ir: IR ref)";

  TEST_COMPILE(src);

  for(const char* sub : {"n_c", "s_c"})
  {
    SCOPED_TRACE(sub);
    ASSERT_FALSE(is_subtype(type_of(sub), type_of("ir"), NULL, &opt));
    ASSERT_FALSE(is_subtype_constraint(type_of(sub), type_of("ir"), NULL,
      &opt));
    ASSERT_FALSE(is_subtype_ignore_cap(type_of(sub), type_of("ir"), NULL,
      &opt));
  }
}


TEST_F(SubTypeTest, IsSubTypeIntersectIneligibleMemberWithCombinedMethods)
{
  // In n_fb and fb_n, HasFoo and HasBar together provide I's methods, so only
  // the aggregate structural check can make them subtypes of I.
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
    "  fun z(n_fb: (N1 & HasFoo & HasBar), fb_n: (HasFoo & HasBar & N1),\n"
    "    s_fb: (SM ref & HasFoo box & HasBar box), nsc: (N1 & S1 & C),\n"
    "    i: I, i_box: I box, empty: Empty)";

  TEST_COMPILE(src);

  for(const char* sub : {"n_fb", "fb_n"})
  {
    SCOPED_TRACE(sub);
    ASSERT_TRUE(is_subtype(type_of(sub), type_of("i"), NULL, &opt));
    ASSERT_TRUE(is_subtype_constraint(type_of(sub), type_of("i"), NULL,
      &opt));
    ASSERT_TRUE(is_subtype_ignore_cap(type_of(sub), type_of("i"), NULL,
      &opt));
  }

  // SM's `ref` doesn't make the `box` members a `ref`.
  ASSERT_TRUE(is_subtype(type_of("s_fb"), type_of("i_box"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("s_fb"), type_of("i_box"), NULL,
    &opt));
  ASSERT_FALSE(is_subtype(type_of("s_fb"), type_of("i"), NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("s_fb"), type_of("i"), NULL,
    &opt));

  // C alone is a subtype of Empty.
  ASSERT_TRUE(is_subtype(type_of("nsc"), type_of("empty"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("nsc"), type_of("empty"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(type_of("nsc"), type_of("empty"), NULL,
    &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNonNominalMemberSatisfiesInterface)
{
  // TC and E are subtypes of Empty on their own, so an intersection with
  // either is one too.
  const char* src =
    "class \\nosupertype\\ N1\n"
    "class C\n"
    "type TC is C\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[E: Empty](tcn: (TC & N1), en: (E & N1), empty: Empty)";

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


TEST_F(SubTypeTest, IsSubTypeTypeparamConstrainedByIneligibleIntersect)
{
  const char* src =
    "class \\nosupertype\\ N1\n"
    "struct S1\n"
    "class C\n"
    "interface Empty\n"

    "interface Test\n"
    "  fun z[A: (N1 & N1), B: (S1 & C)](a: A, b: B, any: Any,\n"
    "    empty: Empty)";

  TEST_COMPILE(src);

  ASSERT_FALSE(is_subtype(type_of("a"), type_of("any"), NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("a"), type_of("any"), NULL,
    &opt));
  ASSERT_FALSE(is_subtype_ignore_cap(type_of("a"), type_of("any"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype(type_of("b"), type_of("empty"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("b"), type_of("empty"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(type_of("b"), type_of("empty"), NULL,
    &opt));
}


TEST_F(SubTypeTest, IsSubTypeIntersectNonBareMemberBareInterface)
{
  const char* src =
    "primitive P\n"
    "  fun @apply(x: U32): U32 => x\n"
    "primitive D\n"

    "interface Test\n"
    "  fun z(pd: (P & D), bd: (@{(U32): U32} & D),\n"
    "    bare: @{(U32): U32})";

  TEST_COMPILE(src);

  // P and D aren't bare, so neither can be a subtype of a bare interface,
  // even though P has a bare `apply`.
  ASSERT_FALSE(is_subtype(type_of("pd"), type_of("bare"), NULL, &opt));
  ASSERT_FALSE(is_subtype_constraint(type_of("pd"), type_of("bare"), NULL,
    &opt));
  ASSERT_FALSE(is_subtype_ignore_cap(type_of("pd"), type_of("bare"), NULL,
    &opt));

  ASSERT_TRUE(is_subtype(type_of("bd"), type_of("bare"), NULL, &opt));
  ASSERT_TRUE(is_subtype_constraint(type_of("bd"), type_of("bare"), NULL,
    &opt));
  ASSERT_TRUE(is_subtype_ignore_cap(type_of("bd"), type_of("bare"), NULL,
    &opt));
}


TEST_F(SubTypeTest, NosupertypeIntersectNotAny)
{
  const char* src =
    "class \\nosupertype\\ N1\n"

    "primitive P\n"
    "  fun apply(n: (N1 & N1)): Any =>\n"
    "    n";

  TEST_ERRORS_1(src, "function body isn't the result type");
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
    "  fun z(none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    union: (Bool | None), intersect: (Bool & None))";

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
  ASSERT_FALSE(is_none(type_of("intersect")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsBool)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z(none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    union: (Bool | None), intersect: (Bool & None))";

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
  ASSERT_FALSE(is_bool(type_of("intersect")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsFloat)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z(none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    f32ornone: (F32 | None), f32andnone: (F32 & None),\n"
    "    f32or64: (F32 | F64), f32and64: (F32 & F64))";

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
  ASSERT_FALSE(is_float(type_of("f32andnone")));
  ASSERT_FALSE(is_float(type_of("f32or64")));
  ASSERT_FALSE(is_float(type_of("f32and64")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsInteger)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z(none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    u8ornone: (U8 | None), u8andnone: (U8 & None),\n"
    "    u8ori32: (U8 | I32), u8andi32: (U8 & I32))";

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
  ASSERT_FALSE(is_integer(type_of("u8andnone")));
  ASSERT_FALSE(is_integer(type_of("u8ori32")));
  ASSERT_FALSE(is_integer(type_of("u8andi32")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsMachineWord)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z(none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    u8ornone: (U8 | None), u8andnone: (U8 & None),\n"
    "    u8ori32: (U8 | I32), u8andi32: (U8 & I32))";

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
  ASSERT_FALSE(is_machine_word(type_of("u8andnone")));
  ASSERT_FALSE(is_machine_word(type_of("u8ori32")));
  ASSERT_FALSE(is_machine_word(type_of("u8andi32")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsConcrete)
{
  const char* src =
    "trait T1\n"
    "class C1\n"
    "primitive P1\n"

    "interface Test\n"
    "  fun z(none: None, bool: Bool,\n"
    "    u8: U8, u16: U16, u32: U32, usize: USize, u64: U64, u128: U128,\n"
    "    i8: I8, i16: I16, i32: I32, isize: ISize, i64: I64, i128: I128,\n"
    "    f32: F32, f64: F64,\n"
    "    c1: C1, p1: P1, t1: T1,\n"
    "    t1ornone: (T1 | None), t1andnone: (T1 val & None),\n"
    "    c1ort1: (C1 | T1), c1andt1: (C1 & T1))";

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
  ASSERT_TRUE(is_concrete(type_of("t1andnone")));
  ASSERT_FALSE(is_concrete(type_of("c1ort1")));
  ASSERT_TRUE(is_concrete(type_of("c1andt1")));

  pass_opt_init(&opt);
}


TEST_F(SubTypeTest, IsSubTypeArrow)
{
  const char* src =
    "trait T1\n"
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
    "  fun f[A: (I32 & Real[A])](a: A, b: (I32 & Real[A])) =>\n"
    "    None";

  TEST_COMPILE(src);

  pass_opt_t opt;
  pass_opt_init(&opt);

  ASSERT_TRUE(is_subtype(type_of("a"), type_of("b"), NULL, &opt));
  ASSERT_TRUE(is_subtype(type_of("b"), type_of("a"), NULL, &opt));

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


TEST_F(SubTypeTest, TupleTagTagSubAnyVal)
{
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C tag, C tag)) =>\n"
    "    let x': Any val = consume x";

  TEST_COMPILE(src);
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
    "  fun apply(x: (@{(U32): U32} val, U32 val)) =>\n"
    "    let x': Any val = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleWithStructElementNotSubAny)
{
  const char* src =
    "struct S\n"

    "primitive P\n"
    "  fun apply(x: (S val, U32 val)) =>\n"
    "    let x': Any val = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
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


TEST_F(SubTypeTest, TupleValTagDerivedCapIsVal)
{
  // A tuple of (val, tag) elements has derived cap val.
  const char* src =
    "actor Actr\n"

    "type Rec is (USize, Actr tag)\n"

    "class PQ[T: Any #read]\n"
    "  let _data: Array[T]\n"
    "  new create() => _data = Array[T]\n"
    "  fun ref insert(value: T) => _data.push(value)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let pq = PQ[Rec]\n"
    "    pq.insert((1, Actr))";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleValTagWithExplicitValCap)
{
  // A capability on a tuple type alias is an error — the tuple's cap is
  // derived from its elements, not applied from outside.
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


TEST_F(SubTypeTest, TupleIsoValDerivedCapIsIso)
{
  // A tuple of (iso, val) elements has derived cap iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C val)) =>\n"
    "    let x': Any iso = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTrnValDerivedCapIsTrn)
{
  // A tuple of (trn, val) elements has derived cap trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C trn, C val)) =>\n"
    "    let x': Any trn = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleValBoxDerivedCapIsBox)
{
  // A tuple of (val, box) elements has derived cap box.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C val, C box)) =>\n"
    "    let x': Any box = x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleIsoTrnDerivedCapIsTrn)
{
  // A tuple of (iso, trn) elements has derived cap trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C trn)) =>\n"
    "    let x': Any trn = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTrnBoxDerivedCapIsRef)
{
  // A tuple of (trn, box) elements has derived cap ref, not trn,
  // because box is not safe to write through trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C trn, C box)) =>\n"
    "    let x': Any ref = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTrnBoxNotSubAnyTrn)
{
  // A tuple of (trn, box) has derived cap ref, which is not a subcap of trn.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C trn, C box)) =>\n"
    "    let x': Any trn = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleValBoxNotSubAnyVal)
{
  // A tuple of (val, box) has derived cap box, which is not a subcap of val.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C val, C box)) =>\n"
    "    let x': Any val = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleRefIsoNotSubAnyVal)
{
  // A tuple of (ref, iso) elements has derived cap ref, not a subcap of val.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C ref, C iso)) =>\n"
    "    let x': Any val = consume x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleIsoValConsumedDerivedCapIsEphemeralIso)
{
  // Consuming a tuple of (iso, val) produces ephemeral iso^ derived cap.
  // Without ephemeral tracking, non-ephemeral iso is not a subcap of iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C val)) =>\n"
    "    let x': Any iso = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleIsoValNonEphemeralNotSubAnyIso)
{
  // Without consume, the derived cap iso is non-ephemeral,
  // which is not a subcap of iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: (C iso, C val)) =>\n"
    "    let x': Any iso = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleGenericReadCapDerivedCapIsRef)
{
  // A type parameter with #read cap expands to {ref, val, box}.
  // Combined with tag, the derived cap is ref.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: Any #read](x: (A, C tag)) =>\n"
    "    let x': Any ref = x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleGenericReadCapNotSubAnyVal)
{
  // A type parameter with #read cap expands to {ref, val, box}.
  // Combined with tag, the derived cap is ref, not a subcap of val.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: Any #read](x: (A, C tag)) =>\n"
    "    let x': Any val = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(SubTypeTest, TupleNestedDerivedCapFromLeafElements)
{
  // Nested tuple: caps are collected from all leaf elements.
  // ((iso, val), tag) has leaf caps {iso, val, tag}, derived cap iso.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply(x: ((C iso, C val), C tag)) =>\n"
    "    let x': Any iso = consume x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleTypeParamElementDerivedCap)
{
  // A type parameter element is handled as TK_TYPEPARAMREF.
  // A ref type parameter combined with val gives derived cap ref.
  const char* src =
    "class C\n"

    "primitive P\n"
    "  fun apply[A: C ref](x: (A, C val)) =>\n"
    "    let x': Any ref = x";

  TEST_COMPILE(src);
}


TEST_F(SubTypeTest, TupleAliasCapAnnotationIsError)
{
  // Any capability on a tuple type alias is rejected, even when the cap
  // matches the derived cap.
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
  // recursion-divergence guard in is_x_sub_x.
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


TEST_F(SubTypeTest, TupleUnionExpansionAtLimit)
{
  // 4 classes x 4 tuple positions = 4^4 = 256 alternatives, exactly at the
  // cap. The expansion should succeed — the only error is the type mismatch,
  // not the limit error.
  const char* src =
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "class C4\n"

    "type Big is\n"
    "  ( (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4) )\n"

    "type Target is\n"
    "  ( (C1, C1, C1, C1)\n"
    "  | (C2, C2, C2, C2) )\n"

    "primitive P\n"
    "  fun apply(x: Big): Target =>\n"
    "    x";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, TupleUnionExpansionExceedsLimit)
{
  // 4 classes x 5 tuple positions = 4^5 = 1024 alternatives, exceeding the
  // 256-alternative cap. The compiler should report an error rather than
  // silently falling back.
  const char* src =
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "class C4\n"

    "type Big is\n"
    "  ( (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4)\n"
    "  , (C1 | C2 | C3 | C4) )\n"

    "type Target is\n"
    "  ( (C1, C1, C1, C1, C1)\n"
    "  | (C2, C2, C2, C2, C2) )\n"

    "primitive P\n"
    "  fun apply(x: Big): Target =>\n"
    "    x";

  const char* errs[] = {
    "tuple-of-unions subtype check exceeded the 256-alternative limit",
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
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
  // Instantiating Dummy with T! places T! ahead of T in AST order; reification
  // must apply each occurrence's own modifier, not apply ! to the unaliased T.
  const char* src =
    "class C[Dummy: Any #send, T: Any #send]\n"
    "  fun box check(v: this->T) => None\n"
    "primitive P\n"
    "  fun bad[T: Any #send](c: C[T!, T] trn, x: T!) =>\n"
    "    c.check(x)\n";

  const char* errs[] = {
    "argument not assignable to parameter",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, ViewpointReifyEphemeralTypeArgDoesNotSmear)
{
  // Instantiating Dummy with T^ places T^ ahead of T in AST order; reification
  // must not apply ^ to the unaliased RHS T in C[T^, T] trn->T.
  const char* src =
    "class C[Dummy: Any #send, T: Any #send]\n"
    "  fun box get(): this->T ? => error\n"
    "primitive P\n"
    "  fun bad[T: Any #send](c: C[T^, T] trn): T^ ? =>\n"
    "    c.get()?\n";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}


TEST_F(SubTypeTest, ViewpointUpperNestedArrowTagLhsRejected)
{
  const char* src =
    "trait B\n"
    "primitive P\n"
    "  fun bad[U: Any tag, T: B iso](x: U->trn->T): B tag =>\n"
    "    x\n";

  const char* errs[] = {
    "function body isn't the result type",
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
    "class A\n"

    "interface IValid\n"
    "  fun f(x: U8)\n"

    "interface IInvalid\n"
    "  fun f(x: (A iso & A val))\n"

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
  // While subtyping compares two method signatures, `this` can be ref even
  // inside a primitive.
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
    "method 'get' is missing a required specialization",
    "this specialization has the required guard but an incompatible "
      "signature",
    "X box is not a subtype of X ref: box is not a subcap of ref",
    "(X box, X val, X box) is not a pairwise subtype of (X ref, X val, X box)",
    "method result this->X box is not a subtype of this->X ref",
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
    "  fun apply(c: (C ref & J ref)): I => c";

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
    "  fun apply(c: (C ref & J ref)): I => c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, CachedThisArrowResultInPrimitiveNotReusedForMethods)
{
  // The type arguments nest deep enough for the compiler to use cached subtype
  // results, and the intersection with the empty interface Q keeps the check
  // from collecting error frames, so the cache is used. The type arguments
  // compare this->X box with this->X ref where `this` can't be ref, and then
  // I1 ref with I2 ref compares the same types where `this` can be ref.
  const char* src =
    "class X\n"
    "interface I1\n"
    "  fun box get(): this->X box\n"
    "interface I2\n"
    "  fun box get(): this->X ref\n"
    "class G0[T]\n"
    "class G1[T]\n"
    "class G2[T]\n"
    "class G3[T]\n"
    "class G4[T]\n"
    "class G5[T]\n"
    "class G6[T]\n"
    "class G7[T]\n"
    "class G8[T]\n"
    "class G9[T]\n"
    "interface Q\n"
    "primitive P\n"
    "  fun box f(\n"
    "    v: (G9[G8[G7[G6[G5[G4[G3[G2[G1[G0[(this->X box, I1 ref)]]]]]]]]]] ref & Q ref))\n"
    "    : G9[G8[G7[G6[G5[G4[G3[G2[G1[G0[(this->X ref, I2 ref)]]]]]]]]]] ref\n"
    "  =>\n"
    "    v";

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

TEST_F(SubTypeTest, SpecializationGuardsInPrimitiveKeepRef)
{
  // The guards belong to C's and I's methods, where `this` can be ref, so
  // Cell[this->Foo ref] and Cell[this->Foo box] are different guards, even
  // when the check runs inside a primitive's method.
  const char* src =
    "class Foo\n"
    "class Cell[T: Any box]\n"
    "interface I[A: Any ref]\n"
    "  fun box get(a: A): U8\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo box] ref\n"
    "class C[A: Any ref]\n"
    "  fun box get(a: A): U8 => 1\n"
    "  fun box get(a: A): U8 iftype A <: Cell[this->Foo ref] ref => 2\n"
    "primitive P\n"
    "  fun apply(c: C[Cell[Foo box] ref] ref): I[Cell[Foo box] ref] ref =>\n"
    "    c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(SubTypeTest, ClassNotSubInterfaceWhenTypeArgThisDiffersFromMethodThis)
{
  // See ponylang/ponyc#7414. S.get() is String val on an S val, but I[this->String ref].get() is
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

TEST_F(SubTypeTest, PrimitiveTypeArgThisStillCoversRef)
{
  // In P's method, `this` is val or box, but the nested check of again()
  // matches the outer check as an assumption, and there `this` can be ref.
  // Leaving ref out would let b.again().get() return a String ref.
  const char* src =
    "interface B[R]\n"
    "  fun box get(): R\n"
    "  fun box again(): B[this->String ref] box\n"
    "class A\n"
    "  fun box get(): String val => \"hello\"\n"
    "  fun box again(): A box => this\n"
    "primitive P\n"
    "  fun box launder(a: A ref): String ref =>\n"
    "    let b: B[this->String ref] ref = a\n"
    "    b.again().get()\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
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

TEST_F(SubTypeTest, ObjectLiteralNotSubProvidesWhenTypeArgThisDiffers)
{
  // The provides list's `this` is f's receiver, but get()'s `this` is the
  // object literal's.
  const char* src =
    "trait T[R]\n"
    "  fun box get(): R\n"
    "class C\n"
    "  fun box f(): T[this->String ref] ref =>\n"
    "    object ref is T[this->String ref]\n"
    "      let s: String ref = String\n"
    "      fun box get(): this->String ref => s\n"
    "    end\n";

  TEST_ERRORS_1(src, "type does not implement its provides list");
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

// Known failing: inference copies g's `this` into the lambda, where `this` is
// the lambda object. See ponylang/ponyc#7527.
TEST_F(SubTypeTest, DISABLED_LambdaInferredParamTakesTypeArgThis)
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

TEST_F(SubTypeTest, IsectWithThisArrowMemberSubInterface)
{
  // Each capability of `this` turns this->S ref into a nominal member, so S
  // and K together provide I's methods.
  const char* src =
    "interface I\n"
    "  fun box get(): String val\n"
    "  fun box k()\n"
    "class S\n"
    "  fun box get(): String val => \"\"\n"
    "interface K\n"
    "  fun box k()\n"
    "class C\n"
    "  fun box f(sk: (this->S ref & K box)): I box => sk\n";

  TEST_COMPILE(src);
}

// Known failing, like DISABLED_LambdaInferredParamTakesTypeArgThis.
TEST_F(SubTypeTest, DISABLED_LambdaInferredDontCareParamTakesTypeArgThis)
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
