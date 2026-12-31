#include <gtest/gtest.h>
#include <platform.h>
#include <type/implements.h>
#include <string>
#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

class ImplementsTest : public PassTest
{
protected:
  // `types` declares `I`, a trait or an interface, and `C`, the type to check
  // against it.
  void check(bool expected, const char* types)
  {
    std::string src = std::string(types) +
      "\nactor Main\n  new create(env: Env) => None\n";
    TEST_COMPILE(src.c_str());
    ASSERT_EQ(expected, implements_some_instance(lookup_type("C"),
      lookup_type("I"), &opt)) << types;
  }
};

#define PAIR(name, yes, no) \
  TEST_F(ImplementsTest, name##_Match) { check(true, yes); } \
  TEST_F(ImplementsTest, name##_NoMatch) { check(false, no); }

PAIR(Result,
  "interface I[A]\n  fun value(): A\n"
  "class C\n  fun value(): U32 => 3",
  "interface I[A]\n  fun value(): A\n"
  "class C\n  fun value(x: U8): U32 => 3")

PAIR(NotGeneric,
  "interface I\n  fun value(): U32\n"
  "class C\n  fun value(): U32 => 3",
  "interface I\n  fun value(): U32\n"
  "class C\n  fun value(): U64 => 3")

PAIR(DefaultArgument,
  "interface I[A]\n  fun value(): A\n"
  "class C\n  fun value(x: U8 = 1): U32 => 3",
  "interface I[A]\n  fun value(x: U8 = 1): A\n"
  "class C\n  fun value(x: U8): U32 => 3")

PAIR(SecondMember,
  "interface I[A]\n  fun value(): A\n  fun other(): U8\n"
  "class C\n  fun value(): U32 => 3\n  fun other(): U8 => 1",
  "interface I[A]\n  fun value(): A\n  fun other(): U8\n"
  "class C\n  fun value(): U32 => 3")

PAIR(GetSet,
  "interface I[A]\n  fun get(): A\n  fun set(a: A)\n"
  "class C\n  fun get(): U32 => 3\n  fun set(a: U32) => None",
  "interface I[A]\n  fun get(): A\n  fun set(a: A)\n"
  "class C\n  fun get(): U32 => 3\n  fun set(a: String) => None")

PAIR(GetSetWider,
  "interface I[A]\n  fun get(): A\n  fun set(a: A)\n"
  "class C\n  fun get(): U32 => 3\n  fun set(a: (U32 | String)) => None",
  "interface I[A]\n  fun get(): A\n  fun set(a: A)\n"
  "class C\n  fun get(): (U32 | String) => 3\n  fun set(a: U32) => None")

PAIR(TwoResults,
  "interface I[A]\n  fun a(): A\n  fun b(): A\n"
  "class C\n  fun a(): U32 => 3\n  fun b(): String => \"\"",
  "interface I[A: U32]\n  fun a(): A\n  fun b(): A\n"
  "class C\n  fun a(): U32 => 3\n  fun b(): String => \"\"")

PAIR(TypeArgument,
  "interface I[A]\n  fun a(): Array[A]\n  fun b(): Array[A]\n"
  "class C\n  fun a(): Array[U8] => []\n  fun b(): Array[U8] => []",
  "interface I[A]\n  fun a(): Array[A]\n  fun b(): Array[A]\n"
  "class C\n  fun a(): Array[U8] => []\n  fun b(): Array[U16] => []")

PAIR(Constraint,
  "interface Named\n  fun name(): String\n"
  "interface I[A: Named val]\n  fun value(): A\n"
  "class val K is Named\n  fun name(): String => \"\"\n"
  "class C\n  fun value(): K => K",
  "interface Named\n  fun name(): String\n"
  "interface I[A: Named val]\n  fun value(): A\n"
  "class val K\n"
  "class C\n  fun value(): K => K")

PAIR(SelfConstraint,
  "interface Same[A]\n  fun same(that: A): Bool\n"
  "interface I[A: Same[A] val]\n  fun value(): A\n"
  "class val K\n  fun same(that: K): Bool => true\n"
  "class C\n  fun value(): K => K",
  "interface Same[A]\n  fun same(that: A): Bool\n"
  "interface I[A: Same[A] val]\n  fun value(): A\n"
  "class val K\n  fun same(that: String): Bool => true\n"
  "class C\n  fun value(): K => K")

PAIR(Partial,
  "interface I[A]\n  fun value(): A ?\n"
  "class C\n  fun value(): U32 => 3",
  "interface I[A]\n  fun value(): A\n"
  "class C\n  fun value(): U32 ? => error")

PAIR(Receiver,
  "interface I[A]\n  fun ref value(): A\n"
  "class C\n  fun box value(): U32 => 3",
  "interface I[A]\n  fun box value(): A\n"
  "class C\n  fun ref value(): U32 => 3")

PAIR(Capability,
  "interface I[A]\n  fun get(): A\n  fun set(a: A)\n"
  "class C\n  fun get(): String val => \"\"\n  fun set(a: String box) => None",
  "interface I[A]\n  fun get(): A\n  fun set(a: A)\n"
  "class C\n  fun get(): String box => \"\"\n  fun set(a: String val) => None")

PAIR(Union,
  "interface I[A]\n  fun value(): (A | None)\n  fun set(a: A)\n"
  "class C\n  fun value(): (U32 | None) => 3\n  fun set(a: U32) => None",
  "interface I[A]\n  fun value(): (A | None)\n  fun set(a: A)\n"
  "class C\n  fun value(): (U32 | String) => 3\n  fun set(a: U32) => None")

PAIR(Tuple,
  "interface I[A]\n  fun value(): (A, U8)\n"
  "class C\n  fun value(): (U32, U8) => (3, 1)",
  "interface I[A]\n  fun value(): (A, U8)\n"
  "class C\n  fun value(): (U32, U16) => (3, 1)")

PAIR(StructuralInside,
  "class Items\n  fun ref next(): U32 => 1\n"
  "interface Next[A]\n  fun ref next(): A\n"
  "interface I[A]\n  fun value(): Next[A]\n"
  "class C\n  fun value(): Items => Items",
  "class Items\n  fun ref next(): U32 => 1\n"
  "interface Next[A]\n  fun ref next(): A\n"
  "interface I[A: String]\n  fun value(): Next[A]\n"
  "class C\n  fun value(): Items => Items")

PAIR(Unbound,
  "interface I[A: U8]\n  fun value(): U32\n"
  "class C\n  fun value(): U32 => 3",
  "interface I[A: U8]\n  fun value(): U32\n"
  "class C\n  fun value(): U64 => 3")

PAIR(GenericMethod,
  "interface I[A]\n  fun map[B: Any val](b: B): A\n"
  "class C\n  fun map[X: Any val](b: X): U32 => 3",
  "interface I[A]\n  fun map[B: Any val](b: B): A\n"
  "class C\n  fun map[X: U8](b: X): U32 => 3")

PAIR(GenericClass,
  "interface I[A]\n  fun value(): A\n"
  "class C[X: Any val]\n  let _x: X\n  new create(x: X) => _x = x\n"
  "  fun value(): X => _x",
  "interface I[A: U8]\n  fun value(): A\n"
  "class C[X: String]\n  let _x: X\n  new create(x: X) => _x = x\n"
  "  fun value(): X => _x")

PAIR(GenericClassOneInstance,
  "interface I\n  fun value(): U32\n"
  "class C[X: Any val]\n  let _x: X\n  new create(x: X) => _x = x\n"
  "  fun value(): X => _x",
  "interface I\n  fun value(): U32\n"
  "class C[X: String]\n  let _x: X\n  new create(x: X) => _x = x\n"
  "  fun value(): X => _x")

PAIR(Recursive,
  "interface I[A]\n  fun next(): I[A]\n  fun value(): A\n"
  "class C\n  fun next(): C => C\n  fun value(): U32 => 3",
  "interface I[A]\n  fun next(): I[A]\n  fun value(): A\n"
  "class C\n  fun next(): U8 => 1\n  fun value(): U32 => 3")

PAIR(GenericClassUnconstrained,
  "interface I[A]\n  fun ref value(): A\n"
  "class C[X]\n  var _x: X\n  new create(x: X) => _x = consume x\n"
  "  fun ref value(): X => value()",
  "interface I[A: U8]\n  fun ref value(): A\n"
  "class C[X: String]\n  var _x: X\n  new create(x: X) => _x = consume x\n"
  "  fun ref value(): X => value()")

PAIR(GenericClassSelfConstraint,
  "interface Same[A]\n  fun same(that: A): Bool\n"
  "interface I[A]\n  fun value(): A\n"
  "class C[X: Same[X] val]\n  let _x: X\n  new create(x: X) => _x = x\n"
  "  fun value(): X => _x",
  "interface Same[A]\n  fun same(that: A): Bool\n"
  "interface I[A: U8]\n  fun value(): A\n"
  "class C[X: Same[X] val]\n  let _x: X\n  new create(x: X) => _x = x\n"
  "  fun value(): X => _x")

PAIR(ViewedResult,
  "interface I[A]\n  fun ref value(): A\n"
  "class C[X, Y: Array[X] #read]\n  let _y: Y\n"
  "  new create(y: Y) => _y = y\n  fun ref value(): Y->X => value()",
  "interface I[A: U8]\n  fun ref value(): A\n"
  "class C[X: String, Y: Array[X] #read]\n  let _y: Y\n"
  "  new create(y: Y) => _y = y\n  fun ref value(): Y->X => value()")

PAIR(NoSupertype,
  "interface I[A]\n  fun value(): A\n"
  "class C\n  fun value(): U32 => 3",
  "interface I[A]\n  fun value(): A\n"
  "class \\nosupertype\\ C\n  fun value(): U32 => 3")

PAIR(InheritedDefault,
  "trait T\n  fun value(): U32 => 3\n"
  "interface I[A]\n  fun value(): A\n"
  "class C is T",
  "trait T\n  fun other(): U32 => 3\n"
  "interface I[A]\n  fun value(): A\n"
  "class C is T")

PAIR(ViewedThroughThis,
  "interface I[A]\n  fun value(): A\n"
  "class C[X]\n  let _x: X\n  new create(x: X) => _x = consume x\n"
  "  fun value(): this->X => _x",
  "interface I[A: U8]\n  fun value(): A\n"
  "class C[X: String]\n  let _x: X\n  new create(x: X) => _x = consume x\n"
  "  fun value(): this->X => _x")

PAIR(AliasedTypeParameter,
  "interface I[A]\n  fun ref value(): A\n"
  "class C[X]\n  fun ref value(): X! => value()",
  "interface I[A: U8]\n  fun ref value(): A\n"
  "class C[X: String]\n  fun ref value(): X! => value()")

PAIR(ViewedTypeArgument,
  "interface Next[A]\n  fun ref next(): A\n"
  "interface I[A]\n  fun value(): Next[this->A]\n"
  "class C[X]\n  fun value(): Next[this->X] => value()",
  "interface Next[A]\n  fun ref next(): A\n"
  "interface I[A: U8]\n  fun value(): Next[this->A]\n"
  "class C[X: String]\n  fun value(): Next[this->X] => value()")

PAIR(DeclaredTrait,
  "trait I\n  fun value(): U32\n"
  "trait T is I\n"
  "class C is T\n  fun value(): U32 => 3",
  "trait I\n  fun value(): U32\n"
  "trait T\n"
  "class C is T\n  fun value(): U32 => 3")

PAIR(DeclaredGenericTrait,
  "trait I[A]\n"
  "class C is I[U8]",
  "trait I[A]\n"
  "class C")

TEST_F(ImplementsTest, AfterTraitsPass)
{
  const char* src =
    "interface I[A]\n  fun value(): A\n"
    "interface J[A: U8]\n  fun value(): A\n"
    "class C[X]\n  fun value(): X => value()\n"
    "class D\n  fun value(): U32 => 3\n"
    "class E\n  fun value(x: U8): U32 => 3\n"
    "actor Main\n  new create(env: Env) => None\n";
  DO(test_compile(src, "traits"));
  implements_t* checks = implements_begin(program, opt.strtab);
  bool c = implements_check(checks, lookup_type("C"), lookup_type("I"));
  bool d = implements_check(checks, lookup_type("D"), lookup_type("I"));
  bool e = implements_check(checks, lookup_type("E"), lookup_type("I"));
  bool d_j = implements_check(checks, lookup_type("D"), lookup_type("J"));
  implements_end(checks);
  ASSERT_TRUE(c);
  ASSERT_TRUE(d);
  ASSERT_FALSE(e);
  ASSERT_FALSE(d_j);
}

PAIR(SubInterface,
  "interface I[A]\n  fun value(): A\n"
  "interface C\n  fun value(): U32\n  fun other(): U8",
  "interface I[A]\n  fun value(): A\n  fun other(): U8\n"
  "interface C\n  fun value(): U32")

PAIR(SubTrait,
  "interface I[A]\n  fun value(): A\n"
  "trait C\n  fun value(): U32",
  "trait I[A]\n  fun value(): A\n"
  "trait C\n  fun value(): U32")

PAIR(SubTraitDeclared,
  "trait I\ntrait T is I\ntrait C is T",
  "trait I\ntrait T is I\ntrait C")

PAIR(ThisView,
  "interface I[A]\n  fun value(): this->A\n  fun ref set(a: A)\n"
  "class C\n  fun value(): this->String ref => String\n"
  "  fun ref set(a: String ref) => None",
  "interface I[A]\n  fun value(): this->A\n  fun ref set(a: A)\n"
  "class C\n  fun value(): this->String ref => String\n"
  "  fun ref set(a: U8) => None")

PAIR(NestedInterface,
  "interface I[A]\n  fun a(): Iterator[A]\n  fun b(x: A)\n"
  "class C\n  fun a(): Iterator[U32] => a()\n  fun b(x: U32) => None",
  "interface I[A]\n  fun a(): Iterator[A]\n  fun b(x: A)\n"
  "class C\n  fun a(): Iterator[U32] => a()\n  fun b(x: U8) => None")

PAIR(NestedGenericResult,
  "interface NextU32\n  fun ref next(): U32\n"
  "interface Next[A]\n  fun ref next(): A\n"
  "interface I\n  fun value(): NextU32\n"
  "class C[X: Any val]\n  fun value(): Next[X] => value()",
  "interface NextU32\n  fun ref next(): U32\n"
  "interface Next[A]\n  fun ref next(): A\n"
  "interface I\n  fun value(): NextU32\n"
  "class C[X: U8]\n  fun value(): Next[X] => value()")

PAIR(SpecializedMethod,
  "interface I[A]\n  fun value(): A\n  fun set(a: A)\n"
  "class C[X]\n  fun value(): U32 => 3\n"
  "  fun value(): U32 iftype X <: U8 => 4\n  fun set(a: U32) => None",
  "interface I[A]\n  fun value(): A\n  fun set(a: A)\n"
  "class C[X]\n  fun value(): U32 => 3\n"
  "  fun value(): U32 iftype X <: U8 => 4\n  fun set(a: U8) => None")

PAIR(Primitive,
  "interface I[A]\n  fun value(): A\nprimitive C\n  fun value(): U32 => 3",
  "interface I[A]\n  fun value(): A\nprimitive C\n  fun other(): U32 => 3")

// A struct has no supertypes, but can have an `is` clause.
PAIR(Struct,
  "trait I\n  fun value(): U32\nstruct C is I\n  fun value(): U32 => 3",
  "interface I\n  fun value(): U32\nstruct C\n  fun value(): U32 => 3")

PAIR(EphemeralResult,
  "interface I[A: String val]\n  fun value(): A\n"
  "class C\n  fun value(): String iso^ => recover String end",
  "interface I[A: String val]\n  fun value(): A\n"
  "class C\n  fun value(): String ref^ => String")

PAIR(UnusedTypeParameter,
  "interface I[A]\n  fun value(): U32\n"
  "class C\n  fun value(): U32 => 3",
  "interface I[A]\n  fun value(): U32\n"
  "class C\n  fun value(): U64 => 3")

PAIR(ConstraintNamesOther,
  "interface I[A, B: Array[A] val]\n  fun value(): A\n"
  "class C\n  fun value(): U32 => 3",
  "interface I[A, B: Array[A] val]\n  fun value(): A\n  fun b(): B\n"
  "class C\n  fun value(): U32 => 3\n"
  "  fun b(): Array[U8] val => recover [] end")

PAIR(ParameterAcceptsMore,
  "interface I[A]\n  fun put(x: Array[A])\n"
  "class C\n  fun put(x: (Array[U32] | None)) => None",
  "interface I[A: U8]\n  fun put(x: Array[A])\n"
  "class C\n  fun put(x: (Array[U32] | None)) => None")

PAIR(TwoTypeParameters,
  "interface I[K, V]\n  fun get(k: K): V\n  fun key(): K\n"
  "class C\n  fun get(k: String): U32 => 3\n  fun key(): String => \"\"",
  "interface I[K, V]\n  fun get(k: K): V\n  fun key(): K\n"
  "class C\n  fun get(k: String): U32 => 3\n  fun key(): U32 => 3")

// Each of the interface's type parameters needs the union of two results.
PAIR(TwoTypeParametersWider,
  "interface I[A, B]\n  fun a(): A\n  fun a2(): A\n  fun b(): B\n"
  "  fun b2(): B\n"
  "class C\n  fun a(): U8 => 1\n  fun a2(): U16 => 1\n  fun b(): U32 => 1\n"
  "  fun b2(): U64 => 1",
  "interface I[A, B: (U32 | U8)]\n  fun a(): A\n  fun a2(): A\n"
  "  fun b(): B\n  fun b2(): B\n"
  "class C\n  fun a(): U8 => 1\n  fun a2(): U16 => 1\n  fun b(): U32 => 1\n"
  "  fun b2(): U64 => 1")

PAIR(BothGeneric,
  "interface I[A]\n  fun value(): A\n  fun other(): U32\n"
  "class C[X: Any val]\n  fun value(): X => value()\n"
  "  fun other(): X => other()",
  "interface I[A]\n  fun value(): A\n  fun other(): U32\n"
  "class C[X: String]\n  fun value(): X => value()\n"
  "  fun other(): X => other()")

PAIR(Alias,
  "type P is (U32, U8)\ninterface I[A]\n  fun value(): (A, U8)\n"
  "class C\n  fun value(): P => (3, 1)",
  "type P is (U32, U16)\ninterface I[A]\n  fun value(): (A, U8)\n"
  "class C\n  fun value(): P => (3, 1)")

PAIR(DeclaredWithOther,
  "trait I\ntrait T\nclass C is (T & I)",
  "trait I\ntrait T\ntrait U\nclass C is (T & U)")

// The interface and the other type can have eight type parameters together.
PAIR(TypeParameterLimit,
  "interface I[A, B, D, E]\n  fun value(): A\n"
  "class C[F, G, H, J]\n  fun value(): U32 => 3",
  "interface I[A, B, D, E, K]\n  fun value(): A\n"
  "class C[F, G, H, J]\n  fun value(): U32 => 3")

// `I` has five type parameters, so two of it have more than the limit.
TEST_F(ImplementsTest, InterfaceImplementsItself)
{
  TEST_COMPILE("interface I[A, B, D, E, F]\n  fun value(): A\n"
    "actor Main\n  new create(env: Env) => None\n");
  ASSERT_TRUE(implements_some_instance(lookup_type("I"), lookup_type("I"),
    &opt));
}

TEST_F(ImplementsTest, UnionOfSixResults)
{
  check(true,
    "interface I[A]\n  fun a(): A\n  fun b(): A\n  fun c(): A\n"
    "  fun d(): A\n  fun e(): A\n  fun f(): A\n"
    "class C\n  fun a(): U8 => 1\n  fun b(): U16 => 1\n  fun c(): U32 => 1\n"
    "  fun d(): U64 => 1\n  fun e(): I8 => 1\n  fun f(): I16 => 1");
}

// There are 2^40 ways through the `is` clauses from C to A0.
TEST_F(ImplementsTest, ManyWaysThroughIsClauses)
{
  std::string src = "trait A0\ntrait B0\ninterface I\n  fun value(): U32\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string n = std::to_string(i);
    std::string o = std::to_string(i - 1);
    src += "trait A" + n + " is (A" + o + " & B" + o + ")\n";
    src += "trait B" + n + " is (A" + o + " & B" + o + ")\n";
  }

  src += "class C is (A40 & B40)";
  check(false, src.c_str());
}

// Each comparison of `next` leads to one of larger types. The answer is false
// when the check stops, and that must not change later answers.
TEST_F(ImplementsTest, EndlessComparison)
{
  TEST_COMPILE(
    "interface I[A]\n  fun next(): I[(A, A)]\n  fun value(): A\n"
    "class D[X: Any val]\n  fun next(): D[(X, X)] => next()\n"
    "  fun value(): X => value()\n"
    "class C\n  fun next(): D[(U8, U8)] => next()\n"
    "  fun value(): U8 => 3\n"
    "interface J[A]\n  fun value(): A\n"
    "actor Main\n  new create(env: Env) => None\n");

  for(int i = 0; i < 2; i++)
  {
    ASSERT_FALSE(implements_some_instance(lookup_type("C"), lookup_type("I"),
      &opt));
    ASSERT_TRUE(implements_some_instance(lookup_type("C"), lookup_type("J"),
      &opt));
  }
}

PAIR(ConstrainedByInterface,
  "interface I[A: U8]\n  fun ref value(): A\n"
  "class C[X]\n  fun ref value(): X => value()",
  "interface I[A: U8]\n  fun ref value(): A\n  fun ref other(): U16\n"
  "class C[X]\n  fun ref value(): X => value()\n"
  "  fun ref other(): X => other()")

PAIR(AliasOfTypeParameter,
  "type Id[T] is T\ninterface I[A]\n  fun value(): Id[A]\n"
  "class C\n  fun value(): U32 => 3",
  "type Id[T] is T\ninterface I[A: U8]\n  fun value(): Id[A]\n"
  "class C\n  fun value(): U32 => 3")

PAIR(Behavior,
  "interface tag I[A: Any val]\n  be send(a: A)\n  be other(a: A)\n"
  "actor C\n  be send(a: U32) => None\n  be other(a: U32) => None",
  "interface tag I[A: Any val]\n  be send(a: A)\n  fun tag other(): A\n"
  "actor C\n  be send(a: U32) => None\n  fun tag other(): U8 => 1")

PAIR(Constructor,
  "interface I[A]\n  new create(a: A)\n  fun value(): A\n"
  "class C\n  new create(a: U32) => None\n  fun value(): U32 => 3",
  "interface I[A]\n  new create(a: A)\n  fun value(): A\n"
  "class C\n  new create(a: U32) => None\n  fun value(): U8 => 3")

PAIR(Intersection,
  "trait val S\ntrait val N[A: Any val]\n  fun n(): A\n"
  "interface I[A: Any val]\n  fun value(): (N[A] & S)\n"
  "class C\n  fun value(): (N[U32] & S) => value()",
  "trait val S\ntrait val N[A: Any val]\n  fun n(): A\n"
  "interface I[A: U8]\n  fun value(): (N[A] & S)\n"
  "class C\n  fun value(): (N[U32] & S) => value()")

PAIR(SpecializedInterfaceMethod,
  "interface I[A]\n  fun value[B](): A\n"
  "  fun value[B](): A iftype B <: U8\n"
  "class C\n  fun value[B](): U32 => 3",
  "interface I[A]\n  fun value[B](): A\n"
  "  fun value[B](): A iftype B <: U8\n  fun set(a: A)\n"
  "class C\n  fun value[B](): U32 => 3\n  fun set(a: U8) => None")
