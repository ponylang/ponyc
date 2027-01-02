#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include <string>
#include <tuple>
#include <vector>


// Whether a type parameter is constructable depends only on the constraint it
// was declared with.

#define NEEDS_CONCRETE \
  "a constructable constraint can only be fulfilled by a concrete type " \
  "argument"

#define NO_CONSTRUCTOR(param) \
  "can't call a constructor on type parameter " param ", because its " \
  "constraint isn't constructable"

#define GROUP_DISAGREES(param) \
  "type parameter " param " must have a constructable constraint in both the " \
  "specialization and the default, or in neither"

#define BREAKS_PROVIDES "type does not implement its provides list"

#define OVERRIDE_DISAGREES(sub) \
  "needs a concrete type argument, because its constraint, " sub ", is " \
  "constructable, but the supertype's method doesn't need one for this type " \
  "parameter"

#define CLASHING_DEFS(name) \
  "clashing definitions for method '" name "' provided, local disambiguation " \
  "required"

#define CLASHING_CONSTRUCTABLE_NOTE \
  "a method type parameter has a constructable constraint in one definition " \
  "and not the other"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERROR(src, err) \
  { const char* errs[] = {err, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_PROVIDES_ERROR(src, info) \
  DO(test_expected_error_with_frame(src, "ir", BREAKS_PROVIDES, info))

#define MAKE \
  "interface val Make\n" \
  "  new val create()\n"

#define IMPL \
  "class val Impl is Make\n" \
  "  new val create() => None\n"

#define CLASS_C \
  "class val C\n" \
  "  new val create() => None\n"

#define MAKER \
  "class Maker[T: Make val]\n" \
  "  fun make(): T => T.create()\n"

#define MAIN \
  "actor Main\n" \
  "  new create(env: Env) =>\n"


class ConstructableTest : public PassTest
{
protected:
  // The declarations of a program in the order given, and in reverse.
  std::vector<std::string> both_orders(const std::vector<std::string>& decls)
  {
    std::string forward;
    std::string reverse;

    for(size_t i = 0; i < decls.size(); i++)
    {
      forward += decls[i];
      reverse += decls[decls.size() - 1 - i];
    }

    return {forward, reverse};
  }
};

// Each program is its own test, because errors accumulate across the programs
// that one test compiles.
typedef struct constructable_rejected_t
{
  const char* decl;
  const char* error;
} constructable_rejected_t;

class ConstructableRejectedTest : public ConstructableTest,
  public ::testing::WithParamInterface<constructable_rejected_t>
{};

class ConstructableMergeTest : public ConstructableTest,
  public ::testing::WithParamInterface<const char*>
{};

class ConstructableDefaultMergeTest : public ConstructableMergeTest {};
class ConstructableSameNameMergeTest : public ConstructableMergeTest {};
class ConstructableTypeArgTest : public ConstructableMergeTest {};

class ConstructableUnionTest : public ConstructableTest,
  public ::testing::WithParamInterface<
    std::tuple<const char*, const char*, bool>>
{};


TEST_F(ConstructableTest, SubstitutedConstraintDoesntNeedConcrete)
{
  // make's A is declared as X, so it isn't constructable, also when X is
  // Make val.
  const char* src =
    MAKE
    IMPL
    "class Container[X: Any val]\n"
    "  fun make[A: X](x: A): A => x\n"
    MAIN
    "    let m: Make val = Impl\n"
    "    Container[Make val].make[Make val](m)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, InheritedSubstitutedConstraintDoesntNeedConcrete)
{
  const char* src =
    MAKE
    IMPL
    "trait T1[X: Any val]\n"
    "  fun make[A: X](x: A): A => x\n"
    "class D is T1[Make val]\n"
    "trait T2 is T1[Make val]\n"
    "class E is T2\n"
    MAIN
    "    let m: Make val = Impl\n"
    "    D.make[Make val](m)\n"
    "    E.make[Make val](m)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, InheritedConstraintThatIsASiblingDoesntNeedConcrete)
{
  const char* src =
    MAKE
    IMPL
    "trait T1[X: Any val]\n"
    "  fun make[A: X, B: A](b: B): B => b\n"
    "class D is T1[Make val]\n"
    MAIN
    "    let m: Make val = Impl\n"
    "    D.make[Make val, Make val](m)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, InheritedGuardedMethodDoesntNeedConcrete)
{
  // B is declared with A, so the guard's narrowing of A doesn't make B
  // constructable.
  const char* src =
    MAKE
    IMPL
    "trait T[A: Any val]\n"
    "  fun f[B: A](b: B): None => None\n"
    "  fun f[B: A](b: B): None iftype A <: Make val => None\n"
    "class D[Q: Any val] is T[Q]\n"
    "class E is T[Make val]\n"
    MAIN
    "    let m: Make val = Impl\n"
    "    D[Make val].f[Make val](m)\n"
    "    E.f[Make val](m)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, LiteralKeepsARedundantUnionOfIntersections)
{
  // The passes that run on the literal's class merge the member that is left
  // of the union into the intersection around it.
  const char* src =
    MAKE
    IMPL
    "primitive P\n"
    "  fun f[A: (((Make val & Any val) | (Make val & Any val)) & Any val)](\n"
    "    a: A)\n"
    "  =>\n"
    "    {() => let x = a }()\n"
    "class G[A: (((Make val & Any val) | (Make val & Any val)) & Any val)]\n"
    "  fun f(a: A) => (object fun z() => let x = a end).z()\n"
    MAIN
    "    P.f[Impl](Impl)\n"
    "    G[Impl].f(Impl)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, LiteralUnderALambdaTypeConstraintIsAccepted)
{
  const char* src =
    "class C\n"
    "  fun f[A: {(U8): U8} val, B: @{(U8): U8}](a: A, b: B) =>\n"
    "    {() => let x = a }()\n"
    "    (object fun z() => let x = a end).z()\n"
    "  fun g[A: ({(U8): U8} val & Any val)](a: A) =>\n"
    "    {() => let x = a }()\n"
    MAIN
    "    C.g[{(U8): U8} val]({(x: U8): U8 => x})\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, LiteralInInheritedMethodDoesntNeedConcrete)
{
  const char* src =
    MAKE
    IMPL
    "trait T1[X: Any val]\n"
    "  fun make[A: X](x: A): A =>\n"
    "    let o = object\n"
    "      fun g(y: A): A => y\n"
    "      fun h[B: A](z: B): B => z\n"
    "    end\n"
    "    o.h[A](o.g(x))\n"
    "class D is T1[Make val]\n"
    MAIN
    "    let m: Make val = Impl\n"
    "    D.make[Make val](m)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, WrittenConstructableConstraintNeedsConcrete)
{
  const char* src =
    MAKE
    IMPL
    MAKER
    MAIN
    "    Maker[Make val].make()\n";

  TEST_ERROR(src, NEEDS_CONCRETE);
}


TEST_F(ConstructableTest, ConstraintsThatNameEachOtherAreAccepted)
{
  const char* src =
    "class D\n"
    "  fun f[A: B, B: A]() => None\n"
    MAIN
    "    D.f[U8, U8]()\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, OverrideThatNeedsConcreteIsRejected)
{
  const char* src =
    MAKE
    "interface Container[X: Any val]\n"
    "  fun make[A: X](x: A): A\n"
    "class BadSub is Container[Make val]\n"
    "  fun make[A: Make val](x: A): A => A.create()\n"
    MAIN
    "    None\n";

  TEST_PROVIDES_ERROR(src, OVERRIDE_DISAGREES("Make val"));
}


TEST_F(ConstructableTest, OverrideOfUnionWithCapSetIsRejected)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface Super\n"
    "  fun f[A: (C ref | C val)]()\n"
    "class Sub is Super\n"
    "  fun f[A: C #read]() => A.create()\n"
    MAIN
    "    None\n";

  TEST_PROVIDES_ERROR(src,
    OVERRIDE_DISAGREES("C #read"));
}


TEST_F(ConstructableTest, OverrideIsAcceptedWhereSuperLeavesOnlyConcrete)
{
  // S: B's constraint is A, which T[U8] makes U8. S2: through an alias and an
  // intersection.
  const char* src =
    CLASS_C
    "type Byte is U8\n"
    "trait T[X: Any val]\n"
    "  fun f[A: X, B: A](b: B): B\n"
    "trait T2[X: Any val]\n"
    "  fun g[A: (X & Any val)](x: A): A\n"
    "class S is T[U8]\n"
    "  fun f[A: U8, B: A](b: B): B => B.create(1)\n"
    "class S2 is T2[Byte]\n"
    "  fun g[A: U8](x: A): A => A.create(1)\n"
    MAIN
    "    S.f[U8, U8](1)\n"
    "    S2.g[U8](1)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, NarrowingInScopeCountsWhenComparingWithAnInterface)
{
  // In the branch, I[X] leaves only U8 for A.
  const char* src =
    "interface val I[X: Any val]\n"
    "  fun make[A: X](x: A): A\n"
    "primitive SubU8\n"
    "  fun make[A: U8](x: A): A => A.create(1)\n"
    "primitive P\n"
    "  fun go[X: Any val](x: X): X =>\n"
    "    iftype X <: U8 then\n"
    "      let c: I[X] = SubU8\n"
    "      c.make[X](x)\n"
    "    else\n"
    "      x\n"
    "    end\n"
    MAIN
    "    P.go[U8](3)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, DisagreementDecidesWhereTheGuardIsIndeterminate)
{
  // The compiler can't decide whether Flip ref satisfies S's guard. S[Flip ref]
  // still can't be an I[Make val], so T's guard is false.
  const char* src =
    MAKE
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "interface I[X: Any val]\n"
    "  fun g[A: X](): U8\n"
    "class S[Q: Any #any]\n"
    "  fun g[A: Make val](): U8 iftype Q <: FlipI ref => 1\n"
    "  fun g[A: Make val](): U8 => 2\n"
    "trait T[Z: Any #any]\n"
    "  fun k(): U8 => 0\n"
    "  fun k(): U8 iftype Z <: I[Make val] ref => 1\n"
    "class C is T[S[Flip ref] ref]\n"
    MAIN
    "    C.k()\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, DisagreementIsReportedWhereTheGuardIsIndeterminate)
{
  const char* src =
    MAKE
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "interface I[X: Any val]\n"
    "  fun g[A: X](): U8\n"
    "class S[Q: Any #any]\n"
    "  fun g[A: Make val](): U8 iftype Q <: FlipI ref => 1\n"
    "  fun g[A: Make val](): U8 => 2\n"
    MAIN
    "    let x: I[Make val] = S[Flip ref]\n";

  DO(test_expected_error_with_frame(src, "ir",
    "right side must be a subtype of left side",
    OVERRIDE_DISAGREES("Make val")));
}


TEST_P(ConstructableMergeTest, ConstructableDeclarationIsRejected)
{
  // T2's f needs a concrete type argument for A, while T1[Make val]'s does not.
  std::string src = std::string(
    MAKE
    "trait T1[X: Any val]\n"
    "  fun f[A: X](a: A): A\n"
    "trait T2\n"
    "  fun f[A: Make val](a: A): A => A.create()\n"
    "trait D is ") + GetParam() + "\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src.c_str(), "traits", CLASHING_DEFS("f"),
    CLASHING_CONSTRUCTABLE_NOTE));
}


TEST_P(ConstructableMergeTest, DefaultAndSpecializationAreRejected)
{
  std::string src = std::string(
    MAKE
    "interface val HasOther\n"
    "  fun other() => None\n"
    "trait T1[X: Any val]\n"
    "  fun f[A: X](a: A): A => a\n"
    "  fun f[A: X](a: A): A iftype A <: HasOther val\n"
    "trait T2\n"
    "  fun f[A: Make val](a: A): A\n"
    "  fun f[A: Make val](a: A): A iftype A <: HasOther val => A.create()\n"
    "trait D is ") + GetParam() + "\n"
    MAIN
    "    None\n";

  const char* errs[] = {
    "provided types have different iftype specializations of method 'f', "
    "local unguarded method and specialization required",
    NULL};
  DO(test_expected_errors(src.c_str(), "traits", errs));
}


INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableMergeTest,
  ::testing::Values("(T1[Make val] & T2)", "(T2 & T1[Make val])"));


TEST_F(ConstructableTest, MergeIsRejectedEvenWhenBothLeaveOnlyConcrete)
{
  const char* provides[] = {"(T1[U8] & T2)", "(T2 & T1[U8])"};

  for(const char* p : provides)
  {
    SCOPED_TRACE(p);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T1[X: Any val]\n"
      "  fun f[A: X, B: (A & Any val)](a: A, b: B): B\n"
      "trait T2\n"
      "  fun f[P: U8, Q: (P & Any val)](a: P, b: Q): Q\n"
      "trait M is ") + p + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, SpecializationThatNarrowsAnEnclosingParamIsAccepted)
{
  const char* src =
    CLASS_C
    "class G[A: Any val]\n"
    "  fun f[B: A](b: B): None => None\n"
    "  fun f[B: A](b: B): None iftype A <: C val => None\n"
    MAIN
    "    G[C].f[C](C)\n"
    "    G[U8].f[U8](1)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, SpecializationOfInheritedDefaultIsAccepted)
{
  const char* src =
    "trait T1[X: Any val]\n"
    "  fun make[A: X](x: A): A => x\n"
    "class E is T1[U8]\n"
    "  fun make[A: U8](x: A): A iftype A <: U8 => A.create(1)\n"
    MAIN
    "    E.make[U8](1)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, SpecializationThatReplacesInheritedDefaultIsRejected)
{
  // The guard holds for every A, so the specialization replaces T1's method.
  const char* src =
    "interface val HasOther\n"
    "  fun other() => None\n"
    "interface val Make\n"
    "  new val create()\n"
    "  fun other() => None\n"
    "trait T1[X: Any val]\n"
    "  fun make[A: X](x: A): A => x\n"
    "class D is T1[Make val]\n"
    "  fun make[A: Make val](x: A): A iftype A <: HasOther val =>\n"
    "    A.create()\n"
    MAIN
    "    None\n";

  TEST_PROVIDES_ERROR(src, OVERRIDE_DISAGREES("Make val"));
}


TEST_F(ConstructableTest, NarrowedParamInGuardedMethodIsntConcrete)
{
  const char* src =
    MAKE
    IMPL
    MAKER
    "class G[A: Any val]\n"
    "  fun go[B: A](b: B): None => None\n"
    "  fun go[B: A](b: B): None iftype A <: Make val => Maker[B].make()\n"
    MAIN
    "    None\n";

  TEST_ERROR(src, NEEDS_CONCRETE);
}


TEST_F(ConstructableTest, NarrowedTypeArgumentIsExplained)
{
  const char* src =
    MAKE
    MAKER
    "class G[A: Any val]\n"
    "  fun f() => iftype A <: Make val then Maker[A].make() end\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src, "ir", NEEDS_CONCRETE,
    "a union doesn't count, and neither does narrowing"));
}


TEST_F(ConstructableTest, ConcreteTypeReplacesNarrowedParam)
{
  const char* src =
    "class val Inc[B: U8 val]\n"
    "  new val create(b: B) => None\n"
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B) =>\n"
    "    iftype B <: U8 then Inc[U8](b) end\n"
    "    None\n"
    MAIN
    "    P.make[U8](4)\n"
    "    P.make[U16](4)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, RejectedConstructorCallIsExplained)
{
  const char* src =
    MAKE
    "class G[A: (Make val | Make val)]\n"
    "  fun f() => A.create()\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src, "ir", NO_CONSTRUCTOR("A"),
    "a union doesn't count, and neither does narrowing"));
}


TEST_P(ConstructableTypeArgTest, TypeThatStandsForParamIsExplained)
{
  std::string src = std::string(
    "type Id[X: Any val] is X\n"
    MAKE
    MAKER
    "class G[A: Any val]\n"
    "  fun f() => iftype A <: Make val then Maker[") + GetParam() +
    "].make() end\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src.c_str(), "ir", NEEDS_CONCRETE,
    "a union doesn't count, and neither does narrowing"));
}


INSTANTIATE_TEST_SUITE_P(TypeArg, ConstructableTypeArgTest,
  ::testing::Values("Id[A]", "val->A"));


TEST_F(ConstructableTest, SpecializationDisagreementIsExplained)
{
  const char* src =
    MAKE
    "interface val HasOther\n"
    "  fun other() => None\n"
    "class D\n"
    "  fun f[A: Make val](x: A): A => A.create()\n"
    "  fun f[A: (Make val | Make val)](x: A): A iftype A <: HasOther val =>\n"
    "    x\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src, "ir", GROUP_DISAGREES("A"),
    "a union doesn't count, and neither does narrowing"));
}


TEST_P(ConstructableRejectedTest, Declaration)
{
  std::string src = std::string(
    "class K\n"
    "  new create() => None\n"
    "type Id[X: Any val] is X\n"
    "interface val HasOther\n"
    "  fun other() => None\n"
    MAKE
    IMPL
    MAKER) + GetParam().decl +
    MAIN
    "    None\n";

  SCOPED_TRACE(src);
  TEST_ERROR(src.c_str(), GetParam().error);
}


INSTANTIATE_TEST_SUITE_P(ConstructorCall, ConstructableRejectedTest,
  ::testing::Values(
    constructable_rejected_t{
      "class G[A: Any val]\n"
      "  fun f(): None => None\n"
      "  fun f(): None iftype A <: Impl => A.create()\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: (K ref | K val)]\n"
      "  fun f() => A.create()\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: (K ref | K val)]\n"
      "  fun f() => A\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: (K ref | K val)]\n"
      "  fun f() => A~create()\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: (K ref | K val)]\n"
      "  fun f(a: A) => a.create()\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: (K ref | K val)]\n"
      "  fun f(a: A) => a.>create()\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: Any #read]\n"
      "  fun f() => iftype A <: K #read then A.create() end\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: Any val]\n"
      "  fun f() => iftype A <: Make val then A.create() end\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: Any val]\n"
      "  fun f() => iftype A <: Impl then A.create() end\n",
      NO_CONSTRUCTOR("A")},
    constructable_rejected_t{
      "class G[A: Any val]\n"
      "  fun f() => iftype A <: Make val then Id[A].create() end\n",
      NO_CONSTRUCTOR("A")}));


// Narrowing never makes a type parameter concrete, even to a concrete type.
INSTANTIATE_TEST_SUITE_P(NarrowedTypeArgument, ConstructableRejectedTest,
  ::testing::Values(
    constructable_rejected_t{
      "class G[A: Any val]\n"
      "  fun f() => iftype A <: Make val then Maker[A].make() end\n",
      NEEDS_CONCRETE},
    constructable_rejected_t{
      "primitive Infer\n"
      "  fun make[T: Make val](x: T): T => T.create()\n"
      "class G[A: Any val]\n"
      "  fun f(a: A) => iftype A <: Make val then Infer.make(a) end\n",
      NEEDS_CONCRETE},
    constructable_rejected_t{
      "class G[A: Any val]\n"
      "  fun f() => iftype A <: Impl then Maker[A].make() end\n",
      NEEDS_CONCRETE},
    constructable_rejected_t{
      "class G[A: Any val, B: Any val]\n"
      "  fun f() =>\n"
      "    iftype B <: Impl then iftype A <: B then Maker[A].make() end end\n",
      NEEDS_CONCRETE},
    constructable_rejected_t{
      "class G[A: Any #read]\n"
      "  fun f() => iftype A <: K #read then KMaker[A].make() end\n"
      "class KMaker[T: K #read]\n"
      "  fun make() => T.create()\n",
      NEEDS_CONCRETE}));


// A specialization and its default must agree, also where the guard leaves only
// one concrete type.
INSTANTIATE_TEST_SUITE_P(Specialization, ConstructableRejectedTest,
  ::testing::Values(
    constructable_rejected_t{
      "class D[X: Any val]\n"
      "  fun f[A: X](a: A): A => a\n"
      "  fun f[A: U8](a: A): A iftype X <: U8 => A.create(1)\n",
      GROUP_DISAGREES("A")},
    constructable_rejected_t{
      "class D[X: Any val]\n"
      "  fun f[A: U8](a: A): U8 => 0\n"
      "  fun f[A: X](a: A): U8 iftype X <: U8 => 1\n",
      GROUP_DISAGREES("A")},
    constructable_rejected_t{
      "class D[X: Any val]\n"
      "  fun f[Z: U8, A: U8](a: A): U8 => 0\n"
      "  fun f[Z: U8, A: X](a: A): U8 iftype X <: U8 => 1\n",
      GROUP_DISAGREES("A")},
    constructable_rejected_t{
      "class D\n"
      "  fun f[A: Make val](x: A): A => A.create()\n"
      "  fun f[A: (Make val | Make val)](x: A): A iftype A <: HasOther val =>\n"
      "    x\n",
      GROUP_DISAGREES("A")},
    constructable_rejected_t{
      "trait T1[X: Any val]\n"
      "  fun f[A: X](x: A): A => x\n"
      "class D is T1[Make val]\n"
      "  fun f[A: Make val](x: A): A iftype A <: HasOther val =>\n"
      "    A.create()\n",
      GROUP_DISAGREES("A")}));


TEST_F(ConstructableTest, ConstructorOfConstructableParamInBranchIsAccepted)
{
  const char* src =
    MAKE
    IMPL
    "class G[A: Make val]\n"
    "  fun f(): A => iftype A <: Impl then A.create() else A.create() end\n"
    MAIN
    "    G[Impl].f()\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, LiteralInGuardedMethodIsAccepted)
{
  // The literal's class gets the guard's constraint for A, C val.
  const char* src =
    "class val C\n"
    "  new val create() => None\n"
    "  fun v(): U8 => 1\n"
    "class G[A: Any val]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun f(): A => _a\n"
    "  fun f(): A iftype A <: C val =>\n"
    "    let o = object\n"
    "      let x: A = _a\n"
    "      fun g(): A => x\n"
    "    end\n"
    "    let l = {(h: {(A)}) => None}\n"
    "    let p = _a~v()\n"
    "    p()\n"
    "    o.g()\n"
    MAIN
    "    G[C](C).f()\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, ConstructorCallInLiteralInGuardedMethodIsRejected)
{
  const char* src =
    MAKE
    "class G[A: Any val]\n"
    "  fun f(): None => None\n"
    "  fun f(): None iftype A <: Make val =>\n"
    "    let o = object\n"
    "      fun g(): A => A.create()\n"
    "    end\n"
    "    None\n"
    MAIN
    "    None\n";

  TEST_ERROR(src, NO_CONSTRUCTOR("A"));
}


TEST_F(ConstructableTest, RedundantUnionConstraintDoesntNeedConcrete)
{
  const char* constraints[] = {
    "(Make val | Make val)",
    "(Make val | Impl)",
    "(Any val & (Make val | Make val))",
    "M",
    "(N & Any val)",
    "OfAlias",
    "Id[(Make val | Make val)]",
    "Twice[Make val]",
    "Either[Make val, Make val]"
  };

  for(const char* c : constraints)
  {
    std::vector<std::string> decls = {
      MAKE,
      IMPL,
      "type M is (Make val | Make val)\n",
      "type N is M\n",
      "type OfAlias is (Plain | Plain)\n",
      "type Plain is Make val\n",
      "type Id[X: Any val] is X\n",
      "type Twice[X: Any val] is (X | X)\n",
      "type Either[X: Any val, Y: Any val] is (X | Y)\n",
      std::string("class D[A: ") + c + "]\n"
      "  fun go(a: A): A =>\n"
      "    let l = {(): A => a}\n"
      "    l()\n",
      std::string("trait T\n"
      "  fun make[A: ") + c + "](x: A): A => x\n",
      "class E is T\n",
      MAIN
      "    let m: Make val = Impl\n"
      "    D[Make val].go(m)\n"
      "    E.make[Make val](m)\n"
    };

    for(auto& src : both_orders(decls))
    {
      SCOPED_TRACE(src);
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_P(ConstructableUnionTest, HasNoConstructorCalls)
{
  std::vector<std::string> decls = {
    MAKE,
    "type M is (Make val | Make val)\n",
    "type OfAlias is (N | N)\n",
    "type N is Make val\n",
    "type Id[X: Any val] is X\n",
    "type Twice[X: Any val] is (X | X)\n",
    "type TwiceId[X: Any val] is (Id[X] | Id[X])\n",
    "type Default[X: Any val, Y: Any val = (X | X)] is Y\n",
    "type DefaultOther[X: Any val, Y: Any val = (X | Make val)] is Y\n",
    "type DefaultMember[X: Any val, Y: Any val = ((X | X) & Any val)] is Y\n",
    "type InnerDefault[X: Any val] is Default[X]\n",
    "type Either[X: Any val, Y: Any val] is (X | Y)\n",
    std::string("class D[A: ") + std::get<0>(GetParam()) + "]\n" +
    std::get<1>(GetParam()),
    MAIN
    "    D[Make val].go()\n"
  };

  size_t order = std::get<2>(GetParam()) ? 1 : 0;
  TEST_ERROR(both_orders(decls)[order].c_str(), NO_CONSTRUCTOR("A"));
}


INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableUnionTest,
  ::testing::Combine(
    ::testing::Values(
      "(Make val | Make val)",
      "M",
      "(M & Any val)",
      "OfAlias",
      "Id[(Make val | Make val)]",
      "Twice[Make val]",
      "TwiceId[Make val]",
      "Default[Make val]",
      "Default[Make val, (Make val | Make val)]",
      "DefaultOther[Make val]",
      "DefaultMember[Make val]",
      "InnerDefault[Make val]",
      "Either[Make val, Make val]"),
    ::testing::Values(
      "  fun go(): A => A.create()\n",
      "  fun go(): A =>\n"
      "    let l = {(): A => A.create()}\n"
      "    l()\n"),
    ::testing::Bool()));


// Each alias stands for Make val alone or in an intersection, so a constructor
// can be called on A.
class ConstructableAliasTest : public ConstructableTest,
  public ::testing::WithParamInterface<const char*>
{};

TEST_P(ConstructableAliasTest, HasConstructorCalls)
{
  std::vector<std::string> decls = {
    MAKE,
    IMPL,
    "type Id[X: Any val] is X\n",
    "type Two[X: Any val] is Id[Id[X]]\n",
    "type Second[X: Any val, Y: Any val] is Y\n",
    "type First[X: Any val, Y: Any val] is Second[Y, X]\n",
    "type Default[X: Any val, Y: Any val = X] is Y\n",
    "type InnerDefault[X: Any val, Y: Any val = Id[X]] is Default[Y]\n",
    "type Both[X: Any val, Y: Any val] is (X & Y)\n",
    "type BothIds[X: Any val, Y: Any val] is (Id[X] & Id[Y])\n",
    "type DefaultBoth[X: Any val, Y: Any val, Z: Any val = (X & Y)] is Z\n",
    "type DefaultMake[X: Any val, Y: Any val = Make val] is Y\n",
    "type BesideDefault[X: Any val, Y: Any val, Z: Any val = X] is (Y & Z)\n",
    "type DefaultBeside[X: Any val, Y: Any val, Z: Any val = X] is (Z & Y)\n",
    "type TwoDefaults[X: Any val, Y: Any val, Z: Any val = X,\n"
    "  W: Any val = (Y & Z)] is W\n",
    "type SwappedDefaults[X: Any val, Y: Any val, Z: Any val = X,\n"
    "  W: Any val = (Z & Y)] is W\n",
    std::string("class D\n"
    "  fun make[A: ") + GetParam() + "](x: A): A => A.create()\n",
    MAIN
    "    D.make[Impl](Impl)\n"
  };

  for(auto& src : both_orders(decls))
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}


INSTANTIATE_TEST_SUITE_P(Aliases, ConstructableAliasTest,
  ::testing::Values(
    "Id[Make val]",
    "Two[Make val]",
    "First[Make val, Any val]",
    "Default[Make val]",
    "Default[(Make val | Make val), Make val]",
    "InnerDefault[Make val]",
    "Both[Make val, Any val]",
    "Both[Any val, Make val]",
    "(Id[Any val] & Id[Make val])",
    "(Id[Make val] & Id[Any val])",
    "BothIds[Make val, Any val]",
    "BothIds[Any val, Make val]",
    "DefaultBoth[Make val, Any val]",
    "DefaultBoth[Any val, Make val]",
    "DefaultMake[Any val]",
    "BesideDefault[Make val, Any val]",
    "BesideDefault[Any val, Make val]",
    "DefaultBeside[Make val, Any val]",
    "DefaultBeside[Any val, Make val]",
    "TwoDefaults[Make val, Any val]",
    "TwoDefaults[Any val, Make val]",
    "SwappedDefaults[Make val, Any val]",
    "SwappedDefaults[Any val, Make val]"));


TEST_F(ConstructableTest, DefaultsThatRepeatAnAliasTakeBoundedTime)
{
  // Each default uses the alias before it twice.
  std::string src =
    MAKE
    IMPL
    "type D0[X: Any val, Y: Any val = X] is Y\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string before = "D" + std::to_string(i - 1);
    src += "type D" + std::to_string(i) + "[X: Any val, Y: Any val = " +
      before + "[" + before + "[X]]] is Y\n";
  }

  src +=
    "class N[A: D40[Make]]\n"
    "  fun f(): A => A.create()\n"
    MAIN
    "    N[Impl].f()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(ConstructableTest, DefaultsThatRepeatTypeParametersTakeBoundedTime)
{
  // Each default names the two type parameters before it.
  std::string src =
    "interface val I\n"
    "type D[P0: Any val, P1: Any val = P0";

  for(int i = 2; i <= 60; i++)
  {
    src += ", P" + std::to_string(i) + ": Any val = (P" +
      std::to_string(i - 2) + " & P" + std::to_string(i - 1) + ")";
  }

  // I isn't concrete, so the check of the type argument looks for a
  // constructor in the constraint.
  src +=
    "] is P60\n"
    "class N[A: D[I]]\n"
    MAIN
    "    N[I]\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(ConstructableTest, EachUseOfADefaultHasItsOwnTypeArguments)
{
  // Only D[Make] has a constructor. It has to be the second one, because the
  // search would end before D[I] if it was the first.
  TEST_COMPILE(
    "interface val I\n"
    MAKE
    IMPL
    "type D[X: Any val, Y: Any val = X] is Y\n"
    "class N[A: (D[I] & D[Make])]\n"
    "  fun f(): A => A.create()\n"
    MAIN
    "    N[Impl].f()\n");
}

TEST_F(ConstructableTest, DefaultUnionInLiteralDoesntNeedConcrete)
{
  // Default[Make val] is written as a union, also in an object literal.
  std::vector<std::string> decls = {
    MAKE,
    IMPL,
    "type Default[X: Any val, Y: Any val = (X | X)] is Y\n",
    "class D\n"
    "  fun go(m: Make val) =>\n"
    "    let o = object\n"
    "      fun h[A: Default[Make val]](a: A): A => a\n"
    "    end\n"
    "    o.h[Make val](m)\n",
    MAIN
    "    D.go(Impl)\n"
  };

  for(auto& src : both_orders(decls))
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}


class ConstructableOverrideTest : public ConstructableTest,
  public ::testing::WithParamInterface<std::tuple<const char*, bool>>
{};

TEST_P(ConstructableOverrideTest, OfRedundantUnionIsRejected)
{
  std::string type = std::get<0>(GetParam());
  std::vector<std::string> decls = {
    MAKE,
    CLASS_C,
    "trait T1\n"
    "  fun f[A: (" + type + " | " + type + ")]()\n",
    "class D is T1\n"
    "  fun f[A: " + type + "]() => A.create()\n",
    MAIN
    "    None\n"
  };

  std::string info = "because its constraint, " + type +
    ", is constructable, but the supertype's method doesn't need one";
  size_t order = std::get<1>(GetParam()) ? 1 : 0;
  TEST_PROVIDES_ERROR(both_orders(decls)[order].c_str(), info.c_str());
}


// (C #read | C #read) admits (C ref | C val), which isn't concrete.
INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableOverrideTest,
  ::testing::Combine(::testing::Values("Make val", "C #read"),
    ::testing::Bool()));


TEST_F(ConstructableTest, OverrideIsAcceptedWhereSuperLeavesOneViewpoint)
{
  // this->C ref and X->C ref are one concrete type for each origin.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface I[Z: Any #read]\n"
    "  fun f[A: Z]()\n"
    "class D[Y: C #read]\n"
    "  fun f[A: Y]() => A.create()\n"
    "class W[X: C #read]\n"
    "  fun g(d: D[this->C ref]): I[this->C ref] => d\n"
    "  fun h(d: D[X->C ref]): I[X->C ref] => d\n"
    MAIN
    "    W[C ref].h(D[C ref])\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, OverrideWithAnOriginThatIsOneType)
{
  // X has one capability, so X->C ref is one type.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface I[Z: Any #read]\n"
    "  fun f[A: Z]()\n"
    "class D\n"
    "  fun f[A: C #read]() => A.create()\n"
    "class W[X: Con #read]\n"
    "  fun h(d: D): I[X->C ref] => d\n"
    MAIN
    "    None\n";

  TEST_COMPILE(src);
}


TEST_P(ConstructableOverrideTest, ComparedWithAnInterfaceIsRejected)
{
  // The interface's constraint can be reduced to one type by now.
  std::string type = std::get<0>(GetParam());
  std::vector<std::string> decls = {
    MAKE,
    CLASS_C,
    "interface I\n"
    "  fun f[A: (" + type + " | " + type + ")]()\n",
    "class D\n"
    "  fun f[A: " + type + "]() => A.create()\n",
    MAIN
    "    let x: I = D\n"
  };

  std::string info = "because its constraint, " + type +
    ", is constructable, but the supertype's method doesn't need one";
  size_t order = std::get<1>(GetParam()) ? 1 : 0;
  DO(test_expected_error_with_frame(both_orders(decls)[order].c_str(), "ir",
    "right side must be a subtype of left side", info.c_str()));
}


TEST_F(ConstructableTest, OverrideOfOneConcreteTypeTwiceIsAccepted)
{
  std::vector<std::string> decls = {
    CLASS_C,
    "trait T1\n"
    "  fun f[A: (C val | C val)](): A\n",
    "class D is T1\n"
    "  fun f[A: C val](): A => A.create()\n",
    MAIN
    "    D.f[C]()\n"
  };

  for(auto& src : both_orders(decls))
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(ConstructableTest, OverrideIsAcceptedBesideConstraintsThatNameEachOther)
{
  // The search for a concrete type in X's constraint comes back to X.
  const char* src =
    CLASS_C
    "interface I[Z: Any val]\n"
    "  fun f[A: Z]()\n"
    "class D\n"
    "  fun f[A: C val]() => A.create()\n"
    "class W[X: Y, Y: X, V: (X & C val),\n"
    "  U: ((X & C val) | (X & C val))]\n"
    "  fun h(d: D): I[V] => d\n"
    "  fun k(d: D): I[U] => d\n"
    MAIN
    "    None\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, NarrowingToACapSetDoesntLeaveOneConcreteType)
{
  // X can be (C ref | C val), which isn't concrete.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface I[Z: Any #read]\n"
    "  fun f[A: Z]()\n"
    "class D\n"
    "  fun f[A: C #read]() => A.create()\n"
    "class W[X: Any #read]\n"
    "  fun h(d: D) =>\n"
    "    iftype X <: C #read then\n"
    "      let i: I[X] = d\n"
    "    end\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src, "ir",
    "right side must be a subtype of left side",
    OVERRIDE_DISAGREES("C #read")));
}


TEST_F(ConstructableTest, MergedMethodConstructsSiblingOfAnotherName)
{
  // Q's constraint in T2 names P, which is A in the merged method.
  for(const char* provides: {"(T1[Impl] & T2)", "(T2 & T1[Impl])"})
  {
    SCOPED_TRACE(provides);
    std::string src = std::string(
      MAKE
      IMPL
      "trait T1[X: Make val]\n"
      "  fun f[A: X, B: A](a: A, b: B): B\n"
      "trait T2\n"
      "  fun f[P: Impl, Q: P](a: P, b: Q): Q\n"
      "trait M is ") + provides + "\n"
      "class D is M\n"
      "  fun f[A: Impl, B: A](a: A, b: B): B => B.create()\n"
      MAIN
      "    let m: M = D\n"
      "    m.f[Impl, Impl](Impl, Impl)\n";

    TEST_COMPILE(src.c_str());
  }

  for(const char* provides: {"(T1[U8] & T2)", "(T2 & T1[U8])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T1[X: Any val]\n"
      "  fun f[A: X, B: A](a: A, b: B): B\n"
      "trait T2\n"
      "  fun f[P: U8, Q: P](a: P, b: Q): Q\n"
      "trait M is ") + provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, AliasToGenericLambdaTypeNeedsConcrete)
{
  // Y's constraint is written as Z, and Lam's type argument Make val makes Y
  // constructable.
  const char* src =
    MAKE
    IMPL
    "type Lam[Z: Any val] is {[Y: Z](Y): Y} val\n"
    "class D\n"
    "  fun go(l: Lam[Make val], m: Make val): Make val => l[Make val](m)\n"
    MAIN
    "    D.go({[Y: Any val](y: Y): Y => y}, Impl)\n";

  TEST_ERROR(src, NEEDS_CONCRETE);
}


TEST_F(ConstructableTest, LambdaThatNeedsConcreteFitsTheAlias)
{
  const char* src =
    MAKE
    "type Lam[Z: Any val] is {[Y: Z](Y): Y} val\n"
    MAIN
    "    let l: Lam[Make val] = {[Y: Make val](y: Y): Y => Y.create()}\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, ConstraintMismatchInAMethodGroupIsReportedFirst)
{
  const char* src =
    "class D\n"
    "  fun f[A: Any val](): None => None\n"
    "  fun f[A: U16](): None iftype A <: U8 => None\n"
    MAIN
    "    None\n";

  TEST_ERROR(src,
    "specialization type parameter constraint does not match the default");
}


TEST_F(ConstructableTest, MergedMethodWithoutConstructorNamesItsOwnParams)
{
  for(const char* provides: {"(T1[Any val] & T2)", "(T2 & T1[Any val])"})
  {
    SCOPED_TRACE(provides);
    std::string src = std::string(
      "trait T1[X: Any val]\n"
      "  fun f[A: X, B: A](b: B): B\n"
      "trait T2\n"
      "  fun f[P: Any val, Q: P](b: Q): Q\n"
      "trait M is ") + provides + "\n"
      "class D is M\n"
      "  fun f[A: Any val, B: A](b: B): B => b\n"
      MAIN
      "    let m: M = D\n"
      "    m.f[Any val, U8](1)\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(ConstructableTest, RepeatedMergesRecordEachConstraintOnce)
{
  // P0 and Q0 write one constraint in two ways, and both are constructable.
  const char* src =
    MAKE
    "type U[X: Any val, Y: Any val = X] is Y\n"
    "trait val P0\n"
    "  fun f[A: U[Make val]](a: A): A\n"
    "trait val Q0\n"
    "  fun f[A: U[Make val, Make val]](a: A): A\n"
    "trait val P1 is (P0 & Q0)\n"
    "trait val Q1 is (Q0 & P0)\n"
    "trait val D is (P1 & Q1)\n"
    "interface val I[X: Any val]\n"
    "  fun f[A: X](a: A): A\n"
    "primitive P\n"
    "  fun g(d: D) =>\n"
    "    let x: I[Make val] = d\n";

  DO(test_expected_error_with_frame(src, "ir",
    "right side must be a subtype of left side",
    OVERRIDE_DISAGREES("(U[Make val, Make val] & U[Make val, Make val])")));
}


TEST_P(ConstructableDefaultMergeTest, UnionInADefaultTypeArgumentIsRejected)
{
  // U[Make val] and U[Make val, Make val] name the same type, but Y's default
  // in U[Make val] is written as a union, so only T2's f is constructable.
  std::string src = std::string(
    MAKE
    "type U[X: Any val, Y: Any val = (X | X)] is Y\n"
    "trait val T1\n"
    "  fun f[A: U[Make val]](): Any val\n"
    "trait val T2\n"
    "  fun f[A: U[Make val, Make val]](): Any val => A.create()\n"
    "trait val D is ") + GetParam() + "\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src.c_str(), "traits", CLASHING_DEFS("f"),
    CLASHING_CONSTRUCTABLE_NOTE));
}


INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableDefaultMergeTest,
  ::testing::Values("(T1 & T2)", "(T2 & T1)"));


TEST_P(ConstructableSameNameMergeTest, ClashesWhenOnlyOneIsConstructable)
{
  // Both traits write A's constraint as X, but only T2's X is constructable.
  std::string src = std::string(
    MAKE
    "trait val T1[X: Any val]\n"
    "  fun f[A: X](): Any val\n"
    "trait val T2[X: Make val]\n"
    "  fun f[A: X](): Any val => A.create()\n"
    "trait val T3[Y: Make val] is ") + GetParam() + "\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src.c_str(), "traits", CLASHING_DEFS("f"),
    CLASHING_CONSTRUCTABLE_NOTE));
}


TEST_P(ConstructableSameNameMergeTest, NeedsConcreteWhenBothConstructable)
{
  std::string src = std::string(
    MAKE
    CLASS_C
    "trait val T1[X: Make val]\n"
    "  fun f[A: X](): Any val\n"
    "trait val T2[X: Make val]\n"
    "  fun f[A: X](): Any val => A.create()\n"
    "trait val T3[Y: Make val] is ") + GetParam() + "\n"
    "primitive P\n"
    "  fun f[B: Any val](t: T3[C]) => iftype B <: C then t.f[B]() end\n"
    MAIN
    "    None\n";

  TEST_ERROR(src.c_str(), NEEDS_CONCRETE);
}


INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableSameNameMergeTest,
  ::testing::Values("(T1[Y] & T2[Y])", "(T2[Y] & T1[Y])"));


TEST_F(ConstructableTest, ForwardDeclaredSubtraitConstructableMerge)
{
  // Valid merge: SubMake inherits Make.create() after D is visited during
  // pass_traits, so both T1[Y] and T2[Y] have constructable A.
  for(const char* provides: {"(T1[Y] & T2[Y])", "(T2[Y] & T1[Y])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T1[X: Make val]\n"
      "  fun f[A: X](): Any val\n"
      "trait T2[X: SubMake val]\n"
      "  fun f[A: X](): Any val\n"
      "trait D[Y: SubMake val] is ") + provides + "\n"
      "trait SubMake is Make\n"
      MAKE
      MAIN
      "    None\n";

    TEST_COMPILE(src.c_str());
  }

  // Forward-declared SubMake: for concrete classes, the compiler must report
  // the deferred signature clash rather than an earlier body error.
  const char* inheritors[] = {
    "trait D is %s\n",
    "class C is %s\n",
    "trait D is %s\nclass K is D\n"
  };

  for(const char* provides: {"(T1[SubMake val] & T2)",
    "(T2 & T1[SubMake val])"})
  {
    for(const char* inheritor : inheritors)
    {
      SCOPED_TRACE(provides);
      SCOPED_TRACE(inheritor);
      TearDown();
      SetUp();
      char decl[128];
      snprintf(decl, sizeof(decl), inheritor, provides);
      std::string src = std::string(
        "trait T1[X: Any val]\n"
        "  fun f[A: X](): Any val\n"
        "trait T2\n"
        "  fun f[A: SubMake val](): Any val => A.create()\n") +
        decl +
        "trait SubMake is Make\n"
        MAKE
        MAIN
        "    None\n";

      DO(test_expected_error_with_frame(src.c_str(), "traits",
        CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
    }
  }
}


TEST_F(ConstructableTest, LocalDeclarationResolvesConstructableClash)
{
  for(const char* provides: {"(T1[Make val] & T2)", "(T2 & T1[Make val])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      MAKE
      IMPL
      "trait val T1[X: Any val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait val T2\n"
      "  fun f[A: Make val](a: A): A => A.create()\n"
      "class val D is ") + provides + "\n"
      "  fun f[A: Any val](a: A): A => a\n"
      MAIN
      "    D.f[Impl](Impl)\n";

    TEST_COMPILE(src.c_str());

    // A local iftype specialization alone does not resolve clashing defaults.
    TearDown();
    SetUp();
    std::string spec_only = std::string(
      MAKE
      "trait val T1[X: Any val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait val T2\n"
      "  fun f[A: Make val](a: A): A => A.create()\n"
      "trait val D[Z: Any val] is ") + provides + "\n"
      "  fun f[A: Make val](a: A): A iftype Z <: U8 => A.create()\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(spec_only.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }

  for(const char* provides: {"(T1[U8] & T2)", "(T2 & T1[U8])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T1[X: Any val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait T2\n"
      "  fun f[A: U8](a: A): A => A.create(0)\n"
      "trait M is ") + provides + "\n"
      "  fun f[A: U8](a: A): A => A.create(0)\n"
      MAIN
      "    None\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(ConstructableTest, ValidGenericMergeAndDiamondConcreteBodies)
{
  // Matching generic merges defer concrete body checks; missing and ambiguous
  // bodies must still be rejected.
  for(const char* provides: {"(T1[Make val] & T2)", "(T2 & T1[Make val])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string no_body = std::string(
      MAKE
      "trait T1[X: Make val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait T2\n"
      "  fun f[A: Make val](a: A): A\n"
      "class C is ") + provides + "\n"
      MAIN
      "    None\n";

    TEST_ERROR(no_body.c_str(), "no body found for method 'f'");

    TearDown();
    SetUp();
    std::string ambig_body = std::string(
      MAKE
      "trait T1[X: Make val]\n"
      "  fun f[A: X](a: A): A => a\n"
      "trait T2\n"
      "  fun f[A: Make val](a: A): A => A.create()\n"
      "class C is ") + provides + "\n"
      MAIN
      "    None\n";

    TEST_ERROR(ambig_body.c_str(),
      "multiple possible bodies for method f, local disambiguation required");
  }

  // Pure diamond of one written generic method compiles with a body and
  // reports a missing body without one.
  {
    TearDown();
    SetUp();
    const char* diamond_ok =
      "trait Base[X: Any val]\n"
      "  fun f[A: X](a: A): A => a\n"
      "trait L is Base[U8]\n"
      "trait R is Base[U8]\n"
      "class C is (L & R)\n"
      MAIN
      "    C.f[U8](0)\n";

    TEST_COMPILE(diamond_ok);

    TearDown();
    SetUp();
    const char* diamond_no_body =
      "trait Base[X: Any val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait L is Base[U8]\n"
      "trait R is Base[U8]\n"
      "class C is (L & R)\n"
      MAIN
      "    None\n";

    TEST_ERROR(diamond_no_body, "no body found for method 'f'");
  }

  // Three direct traits: T1 and T2 agree, T3 mismatches.
  for(const char* provides: {"(T1[Make val] & T2[Make val] & T3)",
    "(T3 & T1[Make val] & T2[Make val])",
    "(T1[Make val] & T3 & T2[Make val])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string three_src = std::string(
      MAKE
      "trait T1[X: Any val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait T2[X: Any val]\n"
      "  fun f[A: X](a: A): A\n"
      "trait T3\n"
      "  fun f[A: Make val](a: A): A => A.create()\n"
      "trait D is ") + provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(three_src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }

  // Inheriting both a clashing intermediate trait M and one of M's own
  // providers still rejects M.
  for(const char* d_provides: {"(M & T1[Make val])", "(T1[Make val] & M)"})
  {
    SCOPED_TRACE(d_provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      MAKE
      "trait T1[X: Any val]\n"
      "  fun f[A: X](a: A): A => a\n"
      "trait T2\n"
      "  fun f[A: Make val](a: A): A => A.create()\n"
      "trait M is (T1[Make val] & T2)\n"
      "trait D is ") + d_provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, PromotedIftypeTrueSpecConstructableMismatchClashes)
{
  for(const char* provides: {"(T1[U8, Make val] & T2[U8])",
    "(T2[U8] & T1[U8, Make val])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      MAKE
      "trait T1[Z: Any val, X: Any val]\n"
      "  fun f[A: X](a: A): A => a\n"
      "  fun f[A: X](a: A): A iftype Z <: U8 => a\n"
      "trait T2[Z: Any val]\n"
      "  fun f[A: Make val](a: A): A => A.create()\n"
      "  fun f[A: Make val](a: A): A iftype Z <: U8 => A.create()\n"
      "trait D is ") + provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, SecondTypeParamConstructableMismatchClashes)
{
  const char* first_param[] = {"A: U8", "A: Any val"};
  const char* entity_kind[] = {"trait", "interface"};

  for(const char* first : first_param)
  {
    for(const char* kind : entity_kind)
    {
      for(const char* provides: {"(T1[Make val] & T2)",
        "(T2 & T1[Make val])"})
      {
        SCOPED_TRACE(first);
        SCOPED_TRACE(kind);
        SCOPED_TRACE(provides);
        TearDown();
        SetUp();
        std::string src = std::string(MAKE) +
          kind + " T1[X: Any val]\n"
          "  fun f[" + first + ", B: X](a: A, b: B): B\n" +
          kind + " T2\n"
          "  fun f[" + first + ", B: Make val](a: A, b: B): B\n" +
          kind + " D is " + provides + "\n"
          MAIN
          "    None\n";

        DO(test_expected_error_with_frame(src.c_str(), "traits",
          CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
      }
    }
  }
}


TEST_F(ConstructableTest, OverriddenDefaultConstructableMismatchClashes)
{
  // Overridden defaults remain the static signature for undecided calls, so
  // constructability mismatches on them must clash in both orders.
  for(const char* provides: {"(T1[Z, U8] & T2[Z, U8])",
    "(T2[Z, U8] & T1[Z, U8])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait val I1\n"
      "type U[X: Any val, Y: Any val = (X | X)] is Y\n"
      "trait T1[Z: Any val, W: Any val]\n"
      "  fun f[A: U[U8]](a: A): (String | U8) => 0\n"
      "  fun f[A: U8](a: A): String iftype Z <: I1 => \"\"\n"
      "  fun f[A: U8](a: A): U8 iftype W <: U8 => A.create(0)\n"
      "trait T2[Z: Any val, W: Any val]\n"
      "  fun f[A: U[U8, U8]](a: A): (String | U8) => A.create(0)\n"
      "  fun f[A: U8](a: A): String iftype Z <: I1 => \"\"\n"
      "  fun f[A: U8](a: A): U8 iftype W <: U8 => A.create(0)\n"
      "trait D[Z: Any val] is ") + provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, TrailingIftypeTrueSpecConstructableMismatchClashes)
{
  // Matching non-constructable overridden defaults, but trailing IFTYPE_TRUE
  // specializations disagree on constructability.
  for(const char* provides: {"(T1[Z, U8] & T2[Z, U8])",
    "(T2[Z, U8] & T1[Z, U8])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait val I1\n"
      "type U[X: Any val, Y: Any val = (X | X)] is Y\n"
      "trait T1[Z: Any val, W: Any val]\n"
      "  fun f[A: U[U8]](a: A): (String | U8) => 0\n"
      "  fun f[A: U[U8]](a: A): String iftype Z <: I1 => \"\"\n"
      "  fun f[A: U[U8]](a: A): U8 iftype W <: U8 => 0\n"
      "trait T2[Z: Any val, W: Any val]\n"
      "  fun f[A: U[U8]](a: A): (String | U8) => 0\n"
      "  fun f[A: U[U8]](a: A): String iftype Z <: I1 => \"\"\n"
      "  fun f[A: U[U8, U8]](a: A): U8 iftype W <: U8 => A.create(0)\n"
      "trait D[Z: Any val] is ") + provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, AsymmetricOverriddenAndNormalDefaultMerge)
{
  // T1[Z, U8] has an overridden default (A: U[U8]) replaced by a constructable
  // trailing IFTYPE_TRUE spec (A: U[U8, U8]). T2's normal default merges
  // against that trailing spec regardless of provides order.
  for(const char* provides: {"(T1[Z, U8] & T2[Z])", "(T2[Z] & T1[Z, U8])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string match_src = std::string(
      "trait val I1\n"
      "type U[X: Any val, Y: Any val = (X | X)] is Y\n"
      "trait T1[Z: Any val, W: Any val]\n"
      "  fun f[A: U[U8]](a: A): (String | U8) => 0\n"
      "  fun f[A: U[U8, U8]](a: A): String iftype Z <: I1 => \"\"\n"
      "  fun f[A: U[U8, U8]](a: A): (String | U8) iftype W <: U8 => "
      "A.create(0)\n"
      "trait T2[Z: Any val]\n"
      "  fun f[A: U[U8, U8]](a: A): (String | U8) => A.create(0)\n"
      "  fun f[A: U[U8, U8]](a: A): String iftype Z <: I1 => \"\"\n"
      "trait D[Z: Any val] is ") + provides + "\n"
      MAIN
      "    None\n";

    TEST_COMPILE(match_src.c_str());

    TearDown();
    SetUp();
    std::string clash_src = std::string(
      "trait val I1\n"
      "type U[X: Any val, Y: Any val = (X | X)] is Y\n"
      "trait T1[Z: Any val, W: Any val]\n"
      "  fun f[A: U[U8]](a: A): (String | U8) => 0\n"
      "  fun f[A: U[U8, U8]](a: A): String iftype Z <: I1 => \"\"\n"
      "  fun f[A: U[U8, U8]](a: A): (String | U8) iftype W <: U8 => "
      "A.create(0)\n"
      "trait T2[Z: Any val]\n"
      "  fun f[A: U[U8]](a: A): (String | U8) => 0\n"
      "  fun f[A: U[U8, U8]](a: A): String iftype Z <: I1 => \"\"\n"
      "trait D[Z: Any val] is ") + provides + "\n"
      MAIN
      "    None\n";

    DO(test_expected_error_with_frame(clash_src.c_str(), "traits",
      CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, DeferredConstructableClashBlamesIntermediateTrait)
{
  for(const char* m_provides: {"(T1[Make val] & T2)", "(T2 & T1[Make val])"})
  {
    for(const char* d_provides: {"(M & T3[String, Make val])",
      "(T3[String, Make val] & M)"})
    {
      for(bool d_first : {false, true})
      {
        SCOPED_TRACE(m_provides);
        SCOPED_TRACE(d_provides);
        SCOPED_TRACE(d_first ? "D before M" : "M before D");
        TearDown();
        SetUp();
        std::string m_decl = std::string("trait M is ") + m_provides + "\n";
        std::string d_decl = std::string("trait D is ") + d_provides + "\n";
        std::string src = std::string(
          MAKE
          "trait T1[X: Any val]\n"
          "  fun f[A: X](a: A): A => a\n"
          "trait T2\n"
          "  fun f[A: Make val](a: A): A => A.create()\n"
          "trait T3[Z: Any val, X: Any val]\n"
          "  fun f[A: X](a: A): A => a\n"
          "  fun f[A: X](a: A): A iftype Z <: U8 => a\n") +
          (d_first ? (d_decl + m_decl) : (m_decl + d_decl)) +
          MAIN
          "    None\n";

        DO(test_expected_error_with_frame(src.c_str(), "traits",
          CLASHING_DEFS("f"), CLASHING_CONSTRUCTABLE_NOTE));

        errormsg_t* err = errors_get_first(opt.check.errors);
        ASSERT_NE(err, nullptr);
        ASSERT_NE(err->source, nullptr);
        EXPECT_NE(strstr(err->source, "trait M is"), nullptr);
      }
    }
  }
}


TEST_F(ConstructableTest, NonConstructableClashDoesNotEmitConstructableNote)
{
  // T1's iftype group defers merging until after pass_traits, when
  // constructability checks are enabled.
  const char* t2_decls[] = {
    "fun f(): None\n",
    "fun f[A: U8, B: U8](): None\n",
    "fun f[A: U8](): U8\n",
    "fun f[A: Any val](): U8\n"
  };

  for(const char* t2_decl : t2_decls)
  {
    for(const char* provides: {"(T1[U8] & T2)", "(T2 & T1[U8])"})
    {
      SCOPED_TRACE(t2_decl);
      SCOPED_TRACE(provides);
      TearDown();
      SetUp();
      std::string src = std::string(
        "trait T1[Z: Any val]\n"
        "  fun f[A: U8](): None => None\n"
        "  fun f[A: U8](): None iftype Z <: U8 => None\n"
        "trait T2\n"
        "  ") + t2_decl +
        "trait D is " + provides + "\n"
        MAIN
        "    None\n";

      const char* errs[] = {CLASHING_DEFS("f"), NULL};
      DO(test_expected_errors(src.c_str(), "traits", errs));
      DO(check_no_frame_contains(0, CLASHING_CONSTRUCTABLE_NOTE));
    }
  }

  for(const char* provides: {"(T1[Y] & T2[Y])", "(T2[Y] & T1[Y])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T1[X: Any #any]\n"
      "  fun f[A: U8](x: X iso)\n"
      "trait T2[X: Any #any]\n"
      "  fun f[A: U8](x: X val)\n"
      "trait D[Y: Any iso] is ") + provides + "\n"
      MAIN
      "    None\n";

    const char* errs[] = {CLASHING_DEFS("f"), NULL};
    DO(test_expected_errors(src.c_str(), "traits", errs));
    DO(check_no_frame_contains(0, CLASHING_CONSTRUCTABLE_NOTE));
  }

  for(const char* provides: {"(T1[Y, U8] & T2[Y])", "(T2[Y] & T1[Y, U8])"})
  {
    SCOPED_TRACE(provides);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T1[X: Any #any, W: Any val]\n"
      "  fun f[A: W](x: X iso)\n"
      "trait T2[X: Any #any]\n"
      "  fun f[A: U8](x: X val)\n"
      "trait D[Y: Any iso] is ") + provides + "\n"
      MAIN
      "    None\n";

    const char* errs[] = {CLASHING_DEFS("f"), NULL};
    DO(test_expected_errors(src.c_str(), "traits", errs));
    DO(check_no_frame_contains(0, CLASHING_CONSTRUCTABLE_NOTE));
  }
}


TEST_F(ConstructableTest, OverrideDisagreementIsExplained)
{
  const char* src =
    MAKE
    "interface I\n"
    "  fun f[A: ((Make val | Make val) & Any val)]()\n"
    "class D\n"
    "  fun f[A: Make val]() => A.create()\n"
    MAIN
    "    let x: I = D\n";

  DO(test_expected_error_with_frame(src, "ir",
    "right side must be a subtype of left side",
    "a union doesn't count, and neither does narrowing"));
}


TEST_F(ConstructableTest, NonConstructableSpecializationIsAccepted)
{
  // Only C val fits (C val | C val), so the default can take every type
  // argument that the specialization takes.
  const char* src =
    CLASS_C
    "interface val HasOther\n"
    "  fun other() => None\n"
    "class D\n"
    "  fun f[A: C val](a: A): A => A.create()\n"
    "  fun f[A: (C val | C val)](a: A): A iftype A <: HasOther => a\n"
    MAIN
    "    D.f[C val](C)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, MergeOfEqualConstraintsIsReportedAsWritten)
{
  const char* src =
    MAKE
    "trait T1\n"
    "  fun f[A: Make val]()\n"
    "trait T2\n"
    "  fun f[A: Make val]()\n"
    "trait D is (T1 & T2)\n"
    "interface I[X: Any val]\n"
    "  fun f[A: X]()\n"
    "primitive P\n"
    "  fun g(d: D) =>\n"
    "    let x: I[Make val] = d\n";

  DO(test_expected_error_with_frame(src, "ir",
    "right side must be a subtype of left side",
    OVERRIDE_DISAGREES("Make val")));
}


TEST_F(ConstructableTest, UnionBesideAConstructableMemberIsAccepted)
{
  // Al[Make val] has a member that isn't a union.
  std::vector<std::string> decls = {
    MAKE,
    IMPL,
    "type Al[X: Any val] is ((Make val | Make val) & X)\n",
    "class D\n"
    "  fun make[A: Al[Make val]](x: A): A => A.create()\n",
    MAIN
    "    D.make[Impl](Impl)\n"
  };

  for(auto& src : both_orders(decls))
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(ConstructableTest, RedundantUnionOfConstructableParamIsConcrete)
{
  // A redundant union makes a type parameter non-constructable only in its
  // constraint. P is concrete, so (P | P) as a type argument or as a value's
  // type is too.
  std::vector<std::string> decls = {
    MAKE,
    IMPL,
    "type OrSame[X: Any val, Y: Any val] is (X | Y)\n",
    "primitive Mk\n"
    "  fun make[T: Make val](x: T): T => T.create()\n",
    "class Pair[X: Any val, Y: Any val]\n"
    "  let v: (X | Y)\n"
    "  new create(x: X) => v = x\n",
    "trait T1[X: Any val]\n"
    "  fun f[A: X](x: A): A => x\n",
    "class W[P: Make val] is T1[(P | P)]\n"
    "  fun f[A: P](x: A): A => A.create()\n"
    "  fun g(p: P) =>\n"
    "    let q = Pair[P, P](p)\n"
    "    let same: (P | P) = p\n"
    "    Mk.make(q.v)\n"
    "    Mk.make(same)\n"
    "    Mk.make[(P | P)](p)\n"
    "    Mk.make[OrSame[P, P]](p)\n",
    MAIN
    "    W[Impl].g(Impl)\n"
  };

  for(auto& src : both_orders(decls))
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}


// The type before the dot can't be a union, even one that comes down to a
// single type. A type argument that the alias doesn't use, or a union in a type
// argument of a class, doesn't make it one.
TEST_F(ConstructableTest, RedundantUnionCantBeAReceiver)
{
  static const struct { const char* type; bool ok; } receivers[] =
  {
    {"Same", false},
    {"OfSame", false},
    {"OfPlain", false},
    {"Nested", false},
    {"Covered", false},
    {"Id[(C | C)]", false},
    {"Id[Id[Same]]", false},
    {"Twice[C]", false},
    {"Either[C, C]", false},
    {"Second[C, (C | C)]", false},
    {"Second[C, Second[C, Same]]", false},
    {"InClass[(C | C)]", false},
    {"Defaulted[C]", false},
    {"Defaulted[Same, (C | C)]", false},
    {"DefaultedTwice[C]", false},
    {"DefaultId[C]", false},
    {"Through", false},
    {"WithCap", false},

    {"C", true},
    {"Plain", true},
    {"Id[C]", true},
    {"Id[Id[Plain]]", true},
    {"Second[(C | C), C]", true},
    {"Second[Same, Id[C]]", true},
    {"Defaulted[C, C]", true},
    {"Defaulted[Same, C]", true},
    {"DefaultPlain[C]", true},
    {"G[(C | C)]", true},
    {"OfG[Same]", true}
  };

  for(const auto& r : receivers)
  {
    std::string t = std::string("    ") + r.type;

    std::vector<std::string> decls = {
      "class val C\n"
      "  new val create() => None\n"
      "  fun apply(): U64 => 1\n"
      "  fun fn(): U64 => 1\n"
      "  fun @code(): U64 => 1\n",
      "class val G[A: Any val]\n"
      "  new val create() => None\n"
      "  fun apply(): U64 => 1\n"
      "  fun fn(): U64 => 1\n"
      "  fun @code(): U64 => 1\n",
      "type Same is (C | C)\n",
      "type OfSame is Same\n",
      "type Plain is C\n",
      "type OfPlain is (Plain | C)\n",
      "type Nested is (C | (C | C))\n",
      "interface val CreateAndFn\n"
      "  new val create()\n"
      "  fun fn(): U64\n",
      "type Covered is (C | CreateAndFn)\n",
      "type Id[X: Any val] is X\n",
      "type Twice[X: Any val] is (X | X)\n",
      "type Either[X: Any val, Y: Any val] is (X | Y)\n",
      "type Second[X: Any val, Y: Any val] is Y\n",
      "type InClass[X: Any val] is Id[X]\n",
      "type OfG[X: Any val] is G[X]\n",
      "type Defaulted[X: Any val, Y: Any val = (X | X)] is Y\n",
      "type DefaultedTwice[X: Any val, Y: Any val = (X | X),\n"
      "  Z: Any val = Y] is Z\n",
      "type DefaultId[X: Any val, Y: Any val = Id[(X | X)]] is Y\n",
      "type DefaultPlain[X: Any val, Y: Any val = X] is Y\n",
      "type Through is val->(C | C)\n",
      "type WithCap is Id[Same] val\n",
      std::string(MAIN) +
        t + ".create()\n" +
        t + "()\n" +
        t + "\n" +
        t + ".fn()\n" +
        t + ".code()\n" +
        t + "~code()\n" +
        "    @take(addressof" + t + ".code)\n"
    };

    for(auto& src : both_orders(decls))
    {
      std::string program = "use @take[None](f: @{(): U64} val)\n" + src;
      SCOPED_TRACE(program);
      TearDown();
      SetUp();

      if(r.ok)
      {
        DO(test_compile(program.c_str(), "expr"));
      } else {
        // An operand of addressof that has an error gets a second one.
        const char* err = "it stands for a union type";
        const char* errs[] = {err, err, err, err, err, err, err,
          "can only take the address of a local, field or method", NULL};
        DO(test_expected_errors(program.c_str(), "expr", errs));
      }
    }
  }
}

// A generic type can have a union as its type argument, and use its type
// parameter as a receiver.
TEST_F(ConstructableTest, TypeParameterThatIsARedundantUnionIsAReceiver)
{
  TEST_COMPILE(
    MAKE
    IMPL
    "type Same is (Impl | Impl)\n"
    "type Id[X: Any val] is X\n"
    "class Gen[A: Make val]\n"
    "  fun f() =>\n"
    "    A.create()\n"
    "    Id[A].create()\n"
    MAIN
    "    Gen[Same].f()\n"
    "    Gen[(Impl | Impl)].f()\n");
}

// A constructable type parameter can take a union if each member of it is the
// same concrete type.
TEST_F(ConstructableTest, UnionTypeArgumentForAConstructableParameter)
{
  struct arg_case_t
  {
    const char* params;
    const char* arg;
    bool ok;
  };

  static const arg_case_t cases[] =
  {
    {"", "(C ref | C ref)", true},
    {"", "Same", true},
    {"", "(Same | C ref)", true},
    {"[A: C tag, B: C tag]", "(A | B)", true},
    {"", "(C ref | C box)", false},
    {"", "(C val | C ref)", false},
    {"[A: C #read, B: C #read]", "(A | B)", false},

    // B is the same class as A, with the same capability.
    {"[A: C ref, B: A]", "(A | B)", true},
    {"[A: C ref, B: A]", "(B | A)", true},
    {"[A: C #read, B: A]", "(A | B)", true},
    {"[A: C #read, B: A]", "(B | A)", true},
    {"[A: C #read, B: A]", "(box->A | box->B)", true},
    {"[A: C #read, B: (A | C ref)]", "(A | B)", false},
    {"[A: C ref, B: A]", "(this->A | this->B)", true},

    // An alias is only a name.
    {"[A: C ref, B: A]", "(Id[A] | B)", true},
    {"[A: C ref, B: A]", "(B | Id[A])", true},
    {"[A: C ref, B: A]", "(A | Id[B])", true},
    {"[A: C ref, B: A]", "(Twice[A] | B)", true},
    {"[A: C ref, B: A]", "(B | Twice[A])", true},

    // A `^` makes a difference for an iso and a trn.
    {"", "(C iso | C iso^)", false},
    {"", "(C trn^ | C trn)", false},
    {"[A: C iso, B: A]", "(A | B)", true},
    {"[A: C iso, B: A]", "(A | B^)", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.arg);
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "type Same is (C ref | C ref)\n"
      "type Id[X: C #any] is X\n"
      "type Twice[X: C #any] is (X | X)\n"
      "class Takes[X: C #any*]\n"
      "primitive P\n"
      "  fun f") + c.params + "(x: Takes[" + c.arg + "]) => None\n"
      MAIN
      "    None\n";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str(), "a constructable constraint can only be "
        "fulfilled by a concrete type argument");
    }
  }
}

TEST_F(ConstructableTest, UnionTypeArgumentWithAnIntersectionOfATypeParameter)
{
  static const char* const args[] = { "((A & T) | A)", "(A | (A & T))" };

  for(const char* arg : args)
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    std::string src = std::string(
      "trait T\n"
      "interface Makes\n"
      "  new create()\n"
      "class Takes[X: Makes ref]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[A: Makes ref]() => let w = Takes[") + arg + "]\n"
      MAIN
      "    None\n";
    const char* errs[] = {"can't be a member of an intersection type",
      "a constructable constraint can only be fulfilled by a concrete type "
      "argument", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// Each alias uses the one before it twice.
TEST_F(ConstructableTest, DoublingAliasIsAReceiver)
{
  std::string src =
    CLASS_C
    "type A0[X: Any val] is X\n"
    "type D0[X: Any val, Y: Any val = X] is Y\n";

  for(int i = 1; i <= 24; i++)
  {
    std::string n = std::to_string(i);
    std::string a = "A" + std::to_string(i - 1);
    std::string d = "D" + std::to_string(i - 1);
    src += "type A" + n + "[X: Any val] is " + a + "[" + a + "[X]]\n";
    src += "type D" + n + "[X: Any val, Y: Any val = " + d + "[" + d +
      "[X]]] is Y\n";
  }

  src += MAIN
    "    A24[C].create()\n"
    "    D24[C].create()\n";

  DO(test_compile(src.c_str(), "expr"));
}


TEST_F(ConstructableTest, RedundantUnionConstraintIsOneTypeOtherwise)
{
  // Literal inference and named arguments use the member that is left, also
  // when the union is in a guard.
  const char* src =
    "class val C\n"
    "  new val create() => None\n"
    "  fun f(a: U8, b: U8): U8 => a\n"
    "class D[A: (C val | C val)]\n"
    "  fun named(a: A): U8 => a.f(where b = 1, a = 2)\n"
    "class L[A: (U8 | U8)]\n"
    "  fun lit(): A => 3\n"
    "primitive P\n"
    "  fun k[A: Any val](x: A): U8 => 0\n"
    "  fun k[A: Any val](x: A): U8 iftype A <: (U8 | U8) =>\n"
    "    let y: A = 1\n"
    "    x + 1\n"
    MAIN
    "    D[C].named(C)\n"
    "    L[U8].lit()\n"
    "    P.k[U8](4)\n";

  TEST_COMPILE(src);
}


// C.g needs a concrete type argument and M.g doesn't. C can still implement
// M[Point], because M[Point] leaves only Point.
#define ONLY_POINT \
    "interface val I1\n" \
    "  fun one(): U8\n" \
    "interface val I2\n" \
    "  fun two(): U8\n" \
    "class val Point\n" \
    "  new val create() => None\n" \
    "trait M[Z: Any val]\n" \
    "  fun g[V: Z](): Any val\n" \
    "class C is M[Point]\n" \
    "  fun g[V: Point](): Any val => V.create()\n"


TEST_F(ConstructableTest, TypeArgumentHasToKeepAConstraintConcrete)
{
  // Each of these fits Point, but it isn't concrete, so C.g can't take it.
  const char* src =
    "type Al is ((Point & I1) | (Point & I2))\n"
    ONLY_POINT
    "primitive P\n"
    "  fun f[X: ((Point & I1) | (Point & I2)),\n"
    "    Y: (((Point & I1) | (Point & I2)) & Any val), Z: Al](m: M[Point])\n"
    "  =>\n"
    "    m.g[X]()\n"
    "    m.g[Y]()\n"
    "    m.g[Z]()\n"
    MAIN
    "    None\n";

  const char* err = "a constructable constraint can only be fulfilled by a "
    "concrete type argument";
  const char* errs[] = {err, err, err, NULL};
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(ConstructableTest, IntersectionMemberHasToTakeTheTypeArgument)
{
  // In the union, IG's method can take Mk. IA's needs a concrete type and Mk
  // doesn't fit IB's constraint, so the intersection has no method for it.
  const char* src =
    "interface val Mk\n"
    "  new val create()\n"
    "class val P1 is Mk\n"
    "  new val create() => None\n"
    "class val P2 is Mk\n"
    "  new val create() => None\n"
    "interface IA\n"
    "  fun ref m[T: Mk val](a: U32): U32\n"
    "  fun fa(): U32\n"
    "interface IB\n"
    "  fun ref m[T: (P1 val | P2 val)](a: U32): (U32 | None)\n"
    "  fun fb(): U32\n"
    "interface IG[Z: Any val]\n"
    "  fun ref m[T: Z](a: U32): U32\n"
    "  fun fg(): U32\n"
    "primitive P\n"
    "  fun f(x: (IG[Mk val] | (IA & IB))) =>\n"
    "    x.m[Mk val](8)\n"
    MAIN
    "    None\n";

  const char* errs[] = {"a constructable constraint can only be fulfilled by "
    "a concrete type argument", "type argument is outside its constraint",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(ConstructableTest, TypeArgumentThatKeepsAConstraintConcrete)
{
  // T isn't constructable, but it can only be Point. M[Make val] admits more
  // than concrete types, so its g can take one that isn't concrete.
  const char* src =
    ONLY_POINT
    "interface val Make\n"
    "  new val create()\n"
    "class O[Z: Any val] is M[Z]\n"
    "  fun g[V: Z](): Any val => None\n"
    "primitive P\n"
    "  fun f[T: (Point | Point)](m: M[Point]) => m.g[T]()\n"
    MAIN
    "    P.f[Point](C)\n"
    "    let o: M[Make val] = O[Make val]\n"
    "    o.g[Make val]()\n"
    "    o.g[(Point | Make val)]()\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, TypeArgumentForASiblingConstraintNeedNotBeConcrete)
{
  // W's constraint is V, which is declared with a constraint that isn't
  // constructable. That V stands for a concrete type in these calls doesn't
  // mean that W has to.
  const char* src =
    ONLY_POINT
    "interface val Make\n"
    "  new val create()\n"
    "trait T[Z: Any val]\n"
    "  fun g[V: Z, W: V](): Any val\n"
    "class D is T[Point]\n"
    "  fun g[V: Point, W: V](): Any val => None\n"
    "class Pairs[Z: Any val]\n"
    "  fun g[V: Z, W: V](w: W): W => consume w\n"
    "primitive P\n"
    "  fun f[X: Make val, Y: ((X & I1) | (X & I2))](x: Y) =>\n"
    "    Pairs[X].g[X, Y](x)\n"
    "  fun k[X: ((Point & I1) | (Point & I2))](d: T[Point]) =>\n"
    "    d.g[Point, X]()\n"
    MAIN
    "    None\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, IntersectionCallDoesNotDependOnMemberOrder)
{
  // IA's method takes more types than IB's and returns less, so the calls use
  // it, although it needs a concrete type argument and IB's doesn't.
  std::string src =
    "interface val Mk\n"
    "  new val create()\n"
    "class val P1 is Mk\n"
    "  new val create() => None\n"
    "class val P2 is Mk\n"
    "  new val create() => None\n"
    "class val P3 is Mk\n"
    "  new val create() => None\n"
    "interface IA\n"
    "  fun ref m[T: Mk val](): U32\n"
    "  fun a(): U32\n"
    "interface IB\n"
    "  fun ref m[T: (P1 val | P2 val)](): (U32 | None)\n"
    "  fun b(): U32\n"
    "interface IK\n"
    "  fun ref m[T: Mk val](): U32\n"
    "  fun k(): U32\n"
    "class Q\n"
    "  fun ref m[T: Any val](): U32 => 30\n"
    "  fun a(): U32 => 1\n"
    "  fun b(): U32 => 2\n"
    "  fun k(): U32 => 3\n"
    "primitive P\n";
  std::string calls;
  int id = 0;

  for(std::string type : {"(IA & IB)", "(IB & IA)", "(IB & IA & IK)",
    "(IK & IB & IA)", "((IA & IB) | IK)", "((IB & IA) | IK)"})
  {
    std::string name = "f" + std::to_string(id++);
    src += "  fun " + name + "(x: " + type + "): U32 =>\n"
      "    let r: U32 = x.m[P1]()\n"
      "    x.m[P3]()\n";
    calls += "    P." + name + "(Q)\n";
  }

  // Only a constraint can have a union as a member of an intersection.
  for(std::string type : {"((IB | IA) & IK)", "((IA | IB) & IK)",
    "(IK & (IB | IA))"})
  {
    std::string name = "f" + std::to_string(id++);
    src += "  fun " + name + "[S: " + type + "](x: S): U32 =>\n"
      "    let r: U32 = x.m[P1]()\n"
      "    x.m[P3]()\n";
    calls += "    P." + name + "[Q](Q)\n";
  }

  src += MAIN + calls;
  TEST_COMPILE(src.c_str());
}
