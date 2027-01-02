#include <gtest/gtest.h>
#include <string>
#include <platform.h>
#include <type/type_growth.h>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

// Whether the types might grow forever if `a` is compared with `b`.
#define ASSERT_GROWTH(expected, src) \
  { \
    TEST_COMPILE(src); \
    ASSERT_EQ(expected, types_growth(type_of("a"), type_of("b")) == \
      TYPE_GROWTH_FOREVER); \
  }

class TypeGrowthTest : public PassTest
{};

TEST_F(TypeGrowthTest, TypeArgumentThatIsWrappedInItsOwnPlaceGrows)
{
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[Wrap[A]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");
}

TEST_F(TypeGrowthTest, TypeArgumentsThatMoveOnAndDropOutDontGrow)
{
  ASSERT_GROWTH(false,
    "class Wrap[A]\n"
    "class C[A, B, D]\n"
    "  fun f(): C[U8, Wrap[A], Wrap[Wrap[B]]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, U8, U8], b: I)\n");
}

TEST_F(TypeGrowthTest, TypeArgumentThatComesBackLargerGrows)
{
  // A moves to B unchanged, and B comes back to A with a Wrap.
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A, B]\n"
    "  fun f(): C[Wrap[B], A] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, U8], b: I)\n");
}

TEST_F(TypeGrowthTest, TypeArgumentsThatOnlyChangePlacesDontGrow)
{
  ASSERT_GROWTH(false,
    "class C[A, B]\n"
    "  fun f(): C[B, A] => f()\n"
    "  fun g(): C[U8, this->A] => g()\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun g(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, U16], b: I)\n");
}

TEST_F(TypeGrowthTest, OnlyMethodsThatAnInterfaceHasCount)
{
  const char* src =
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[A] => f()\n"
    "  fun grow(): C[Wrap[A]] => grow()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface J\n"
    "  fun f(): J\n"
    "  fun grow(): J\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I, c: J)\n";

  TEST_COMPILE(src);
  ASSERT_EQ(TYPE_GROWTH_FINITE, types_growth(type_of("a"), type_of("b")));
  ASSERT_EQ(TYPE_GROWTH_FOREVER, types_growth(type_of("a"), type_of("c")));
}

TEST_F(TypeGrowthTest, InterfaceFoundLaterAddsMethodsOfEarlierTypes)
{
  // K is the only interface with a method grow, and only the signature of I's f
  // names K. So C's grow counts only once K is found.
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[A] => f()\n"
    "  fun grow(): C[Wrap[A]] => grow()\n"
    "interface K\n"
    "  fun grow(): K\n"
    "interface I\n"
    "  fun f(): K\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");
}

TEST_F(TypeGrowthTest, SupertypeCanGrowToo)
{
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C\n"
    "  fun f(): C => f()\n"
    "interface I[A]\n"
    "  fun f(): I[Wrap[A]]\n"
    "interface Test\n"
    "  fun z(a: C, b: I[U8])\n");
}

TEST_F(TypeGrowthTest, ParametersAndConstraintsCanGrow)
{
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(x: C[Wrap[A]]) => None\n"
    "interface I\n"
    "  fun f(x: C[U8])\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f[B: I[Wrap[A]]]() => None\n"
    "interface I[A]\n"
    "  fun f[B: I[Wrap[A]]]()\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I[U8])\n");
}

TEST_F(TypeGrowthTest, OnlyACycleWithTheGrowingArgumentOnItGrows)
{
  // A moves to B with a Wrap. The only cycle is B's, and nothing grows there.
  ASSERT_GROWTH(false,
    "class Wrap[A]\n"
    "class C[A, B]\n"
    "  fun f(): C[U8, Wrap[A]] => f()\n"
    "  fun g(): C[U8, B] => g()\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun g(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, U8], b: I)\n");

  TearDown();
  SetUp();

  // The search from P goes through Q and R and fails. The one from R doesn't.
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[P, Q, R]\n"
    "  fun f(): C[U8, Wrap[P], Q] => f()\n"
    "  fun g(): C[U8, Wrap[R], Q] => g()\n"
    "interface I\n"
    "  fun f(): I\n"
    "  fun g(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, U8, U8], b: I)\n");

  TearDown();
  SetUp();

  // A moves to both B and D, and only D leads back to A.
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A, B, D]\n"
    "  fun f(): C[Wrap[D], A, A] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, U8, U8], b: I)\n");
}

TEST_F(TypeGrowthTest, SomeViewpointsCanGrow)
{
  ASSERT_GROWTH(false,
    "class C[A]\n"
    "  fun f(): C[this->(val->(ref->(box->A)))] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(true,
    "class D\n"
    "class C[A, B: D #read]\n"
    "  fun f(): C[B->A, B] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, D], b: I)\n");

  // A check doesn't shorten these, unlike the ones through `ref`, `val`, `box`
  // and `this`.
  for(const char* cap : {"iso", "trn"})
  {
    SCOPED_TRACE(cap);
    TearDown();
    SetUp();
    std::string src =
      "class C[A]\n"
      "  fun f(): C[" + std::string(cap) + "->A] => f()\n"
      "interface I\n"
      "  fun f(): I\n"
      "interface Test[T]\n"
      "  fun z(a: C[T], b: I)\n";
    ASSERT_GROWTH(true, src.c_str());
  }
}

TEST_F(TypeGrowthTest, DeclaredBoundsDontGrow)
{
  ASSERT_GROWTH(false,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f[B: Wrap[A]](): C[B] => f[B]()\n"
    "interface I[A]\n"
    "  fun f[B: Wrap[A]](): I[B]\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I[U8])\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(false,
    "class Wrap[A]\n"
    "class C[A, B: Wrap[A]]\n"
    "  fun f(): C[A, B] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8, Wrap[U8]], b: I)\n");
}

TEST_F(TypeGrowthTest, DeclaredBoundsCanGrowWithAGuard)
{
  // To compare the two methods with a guard, a check tries Wrap[A] for B.
  ASSERT_GROWTH(true,
    "interface val Get[T: Any val]\n"
    "  fun get(): T\n"
    "class val Wrap[X: Any val]\n"
    "  fun get(): U8 => 0\n"
    "interface Loops[A: Any val]\n"
    "  fun f[B: (Wrap[A] val | None)](): Any box\n"
    "  fun f[B: (Wrap[A] val | None)](): Loops[B] box\n"
    "    iftype B <: Get[U8] val\n"
    "class C[A: Any val]\n"
    "  fun f[B: (Wrap[A] val | None)](): Any box => None\n"
    "  fun f[B: (Wrap[A] val | None)](): C[B] box iftype B <: Get[U8] val =>\n"
    "    f[B]()\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: Loops[U8])\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(false,
    "interface val Get[T: Any val]\n"
    "  fun get(): T\n"
    "class val Wrap[X: Any val]\n"
    "  fun get(): U8 => 0\n"
    "interface Loops[A: Any val]\n"
    "  fun f[B: (Wrap[U8] val | None)](): Any box\n"
    "  fun f[B: (Wrap[U8] val | None)](): Loops[B] box\n"
    "    iftype B <: Get[U8] val\n"
    "class C[A: Any val]\n"
    "  fun f[B: (Wrap[U8] val | None)](): Any box => None\n"
    "  fun f[B: (Wrap[U8] val | None)](): C[B] box iftype B <: Get[U8] val =>\n"
    "    f[B]()\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: Loops[U8])\n");
}

TEST_F(TypeGrowthTest, ConstraintFromAnIftypeCounts)
{
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[Wrap[A]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "primitive P\n"
    "  fun get[T](): T => get[T]()\n"
    "  fun m[T](b: I) =>\n"
    "    iftype T <: C[U8] then\n"
    "      let a: T = get[T]()\n"
    "    end\n");
}

TEST_F(TypeGrowthTest, BoundsOfGuardsCanGrow)
{
  // Each step adds a bound with the type parameter of the step before.
  ASSERT_GROWTH(true,
    "interface val Get[A: Any val]\n"
    "  fun get(): A\n"
    "class C[A: Any val]\n"
    "  fun f[B: Any val](): Any box => None\n"
    "  fun f[B: Any val](): C[B] box iftype B <: Get[A] val =>\n"
    "    f[B]()\n"
    "interface I\n"
    "  fun f[B: Any val](): Any box\n"
    "  fun f[B: Any val](): I box iftype B <: Get[U8] val\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(false,
    "interface val Get[A: Any val]\n"
    "  fun get(): A\n"
    "class C[A: Any val]\n"
    "  fun f[B: Any val](): Any box => None\n"
    "  fun f[B: Any val](): C[B] box iftype B <: Get[U8] val =>\n"
    "    f[B]()\n"
    "interface I\n"
    "  fun f[B: Any val](): Any box\n"
    "  fun f[B: Any val](): I box iftype B <: Get[U8] val\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(true,
    "interface val Get[A: Any val]\n"
    "  fun get(): A\n"
    "class C[A: Any val]\n"
    "  fun f[B: Any val](): Any box => None\n"
    "  fun f[B: Any val](): C[B] box\n"
    "    iftype B <: Get[U8] val and B <: Get[A] val =>\n"
    "    f[B]()\n"
    "interface I\n"
    "  fun f[B: Any val](): Any box\n"
    "  fun f[B: Any val](): I box iftype B <: Get[U8] val\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");
}

TEST_F(TypeGrowthTest, EachKindOfMethodAndTypeCanGrow)
{
  for(const char* types : {
    // A trait.
    "trait I\n"
    "  fun f(): I\n"
    "class C[A] is I\n"
    "  fun f(): C[Wrap[A]] => f()\n",
    // A behaviour.
    "interface tag I\n"
    "  be f(x: C[U8])\n"
    "actor C[A]\n"
    "  be f(x: C[Wrap[A]]) => None\n",
    // A constructor.
    "interface I\n"
    "  new make(x: C[U8])\n"
    "class C[A]\n"
    "  new make(x: C[Wrap[A]]) => None\n",
    // A member of a union.
    "interface I\n"
    "  fun f(): (I | None)\n"
    "class C[A]\n"
    "  fun f(): (C[Wrap[A]] | None) => None\n",
    // A specialized method. Its A is the one that the guard narrows.
    "interface I\n"
    "  fun f(): I\n"
    "class C[A]\n"
    "  fun f(): C[Wrap[A]] iftype A <: U8 => C[Wrap[A]]\n"
    "  fun f(): C[A] => C[A]\n",
    // Only the list after `is` leads to T, and I has no method g.
    "interface I\n"
    "  fun f(): I\n"
    "trait T[X]\n"
    "  fun g(): T[Wrap[X]]\n"
    "class C[A] is T[A]\n"
    "  fun f(): C[A] => f()\n"
    "  fun g(): T[Wrap[A]] => g()\n"})
  {
    SCOPED_TRACE(types);
    TearDown();
    SetUp();
    std::string src = "class Wrap[A]\n" + std::string(types) +
      "interface Test\n"
      "  fun z(a: C[U8], b: I)\n";
    ASSERT_GROWTH(true, src.c_str());
  }
}

TEST_F(TypeGrowthTest, AliasesThatAddNothingDontGrow)
{
  ASSERT_GROWTH(false,
    "type Id[A] is A\n"
    "class C[A]\n"
    "  fun f(): C[Id[A]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  // The body of First has no B.
  ASSERT_GROWTH(false,
    "class Wrap[A]\n"
    "type First[A, B] is Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[First[U8, A]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  // The check never gets to C[Wrap[A]].
  ASSERT_GROWTH(false,
    "class Wrap[A]\n"
    "type First[A, B] is (A | None)\n"
    "class C[A]\n"
    "  fun f(x: First[U8, C[Wrap[A]]]): C[A] => f(x)\n"
    "interface I\n"
    "  fun f(x: U8): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");
}

TEST_F(TypeGrowthTest, UnionOnlyGrowsIfAMemberDoes)
{
  for(const char* arg : {"(A | None)", "(None | A)", "(A | B | Wrap[U8])",
    "(this->A | None)", "(A | (B | None))"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    ASSERT_GROWTH(false, ("class Wrap[A]\n"
      "class C[A, B]\n"
      "  fun f(): C[" + std::string(arg) + ", A] => f()\n"
      "interface I\n"
      "  fun f(): I\n"
      "interface Test\n"
      "  fun z(a: C[U8, U16], b: I)\n").c_str());
  }

  for(const char* arg : {"(Wrap[A] | None)", "(None | (A, U8))",
    "(Wrap[A] & Other)", "(None | (Wrap[A] & Other))", "Wrap[(A | None)]"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    ASSERT_GROWTH(true, ("interface Wrap[A]\n"
      "interface Other\n"
      "class C[A, B]\n"
      "  fun f(): C[" + std::string(arg) + ", A] => f()\n"
      "interface I\n"
      "  fun f(): I\n"
      "interface Test\n"
      "  fun z(a: C[U8, U16], b: I)\n").c_str());
  }
}

TEST_F(TypeGrowthTest, TypeAliasesAndCompoundTypesCanGrow)
{
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "type W[A] is Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[W[A]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(true,
    "class C[A]\n"
    "  fun f(): C[(A, U8)] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");

  TearDown();
  SetUp();

  // The growth is in the body of the type alias.
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "type Next[A] is C[Wrap[A]]\n"
    "class C[A]\n"
    "  fun f(): Next[A] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z(a: C[U8], b: I)\n");
}

TEST_F(TypeGrowthTest, TypeArgumentsAndConstraintsOfTheTypesCount)
{
  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[Wrap[A]] => f()\n"
    "class Holder[A]\n"
    "  fun get(): A => get()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Get\n"
    "  fun get(): I\n"
    "interface Test\n"
    "  fun z(a: Holder[C[U8]], b: Get)\n");

  TearDown();
  SetUp();

  ASSERT_GROWTH(true,
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[Wrap[A]] => f()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface Test\n"
    "  fun z[T: C[U8]](a: T, b: I)\n");
}

TEST_F(TypeGrowthTest, GuardThatACheckCanGetToIsFound)
{
  const char* src =
    "interface HasGuard\n"
    "  fun g[X: Any val](): (U8 | None)\n"
    "  fun g[X: Any val](): U8 iftype X <: U8\n"
    "class Wrap[A]\n"
    "class C[A]\n"
    "  fun f(): C[A] => f()\n"
    "  fun h(): HasGuard => h()\n"
    "  fun grow(): C[Wrap[A]] => grow()\n"
    "interface I\n"
    "  fun f(): I\n"
    "interface J\n"
    "  fun f(): J\n"
    "  fun h(): HasGuard\n"
    "interface K\n"
    "  fun h(): HasGuard\n"
    "  fun grow(): K\n"
    "trait T is HasGuard\n"
    "  fun f(): T\n"
    "interface Test\n"
    "  fun z(a: C[U8], i: I, j: J, k: K, t: T)\n";

  TEST_COMPILE(src);
  ASSERT_EQ(TYPE_GROWTH_FINITE, types_growth(type_of("a"), type_of("i")));
  ASSERT_EQ(TYPE_GROWTH_FINITE_GUARDED,
    types_growth(type_of("a"), type_of("j")));
  ASSERT_EQ(TYPE_GROWTH_FOREVER, types_growth(type_of("a"), type_of("k")));
  // The guard is in what T lists after `is`.
  ASSERT_EQ(TYPE_GROWTH_FINITE_GUARDED,
    types_growth(type_of("t"), type_of("i")));
}
