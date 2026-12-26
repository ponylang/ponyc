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

// For a merged method, whose message shows every constraint it was declared
// with.
#define MERGE_DISAGREES \
  "is constructable, but the supertype's method doesn't need one for this " \
  "type parameter"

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
  // T2's f needs a concrete type argument for A, so D's f does too.
  // T1[Make val]'s f accepts Make val for A.
  std::string src = std::string(
    MAKE
    "trait T1[X: Any val]\n"
    "  fun f[A: X](a: A): A\n"
    "trait T2\n"
    "  fun f[A: Make val](a: A): A => A.create()\n"
    "trait D is ") + GetParam() + "\n"
    MAIN
    "    None\n";

  TEST_PROVIDES_ERROR(src.c_str(),
    MERGE_DISAGREES);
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

  TEST_PROVIDES_ERROR(src.c_str(),
    MERGE_DISAGREES);
}


INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableMergeTest,
  ::testing::Values("(T1[Make val] & T2)", "(T2 & T1[Make val])"));


TEST_F(ConstructableTest, MergeIsAcceptedWhereBothLeaveOnlyConcrete)
{
  const char* provides[] = {"(T1[U8] & T2)", "(T2 & T1[U8])"};

  for(const char* p : provides)
  {
    SCOPED_TRACE(p);
    std::string src = std::string(
      "trait T1[X: Any val]\n"
      "  fun f[A: X, B: (A & Any val)](a: A, b: B): B\n"
      "trait T2\n"
      "  fun f[P: U8, Q: (P & Any val)](a: P, b: Q): Q\n"
      "trait M is ") + p + "\n"
      "class D is M\n"
      "  fun f[A: U8, B: (A & Any val)](a: A, b: B): B => b\n"
      MAIN
      "    let m: M = D\n"
      "    m.f[U8, U8](1, 1)\n";

    TEST_COMPILE(src.c_str());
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
    "DefaultMake[Any val]"));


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


TEST_F(ConstructableTest, OverrideIsRejectedWhereAnOriginCanBeAUnion)
{
  // X can be (C ref | C val), and then so is X->C ref.
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "interface I[Z: Any #read]\n"
    "  fun f[A: Z]()\n"
    "class D\n"
    "  fun f[A: C #read]() => A.create()\n"
    "class W[X: Any #read]\n"
    "  fun h(d: D): I[X->C ref] => d\n"
    MAIN
    "    None\n";

  DO(test_expected_error_with_frame(src, "ir",
    "function body isn't the result type",
    OVERRIDE_DISAGREES("C #read")));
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
  for(const char* provides: {"(T1[U8] & T2)", "(T2 & T1[U8])"})
  {
    SCOPED_TRACE(provides);
    std::string src = std::string(
      "trait T1[X: Any val]\n"
      "  fun f[A: X, B: A](a: A, b: B): B\n"
      "trait T2\n"
      "  fun f[P: U8, Q: P](a: P, b: Q): Q\n"
      "trait M is ") + provides + "\n"
      "class D is M\n"
      "  fun f[A: U8, B: A](a: A, b: B): B => B.create(3)\n"
      MAIN
      "    let m: M = D\n"
      "    m.f[U8, U8](1, 2)\n";

    TEST_COMPILE(src.c_str());
  }
}


TEST_F(ConstructableTest, AliasToGenericLambdaTypeDoesntNeedConcrete)
{
  // Y's constraint is written as Z.
  const char* src =
    MAKE
    IMPL
    "type Lam[Z: Any val] is {[Y: Z](Y): Y} val\n"
    "class D\n"
    "  fun go(l: Lam[Make val], m: Make val): Make val => l[Make val](m)\n"
    MAIN
    "    D.go({[Y: Any val](y: Y): Y => y}, Impl)\n";

  TEST_COMPILE(src);
}


TEST_F(ConstructableTest, LambdaThatNeedsConcreteDoesntFitTheAlias)
{
  const char* src =
    MAKE
    "type Lam[Z: Any val] is {[Y: Z](Y): Y} val\n"
    MAIN
    "    let l: Lam[Make val] = {[Y: Make val](y: Y): Y => Y.create()}\n";

  DO(test_expected_error_with_frame(src, "ir",
    "right side must be a subtype of left side",
    OVERRIDE_DISAGREES("Make val")));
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
  // in U[Make val] is written as a union. So T1's f accepts Make val for A.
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

  TEST_PROVIDES_ERROR(src.c_str(), MERGE_DISAGREES);
}


INSTANTIATE_TEST_SUITE_P(BothOrders, ConstructableDefaultMergeTest,
  ::testing::Values("(T1 & T2)", "(T2 & T1)"));


TEST_P(ConstructableSameNameMergeTest, NeedsConcrete)
{
  // Both traits write A's constraint as X. T2's X is constructable.
  std::string src = std::string(
    MAKE
    CLASS_C
    "trait val T1[X: Any val]\n"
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


TEST_F(ConstructableTest, RedundantUnionConstraintIsOneTypeOtherwise)
{
  // Literal inference, field access and named arguments use the member that is
  // left, also when the union is in a guard.
  const char* src =
    "class val C\n"
    "  let x: U8 = 3\n"
    "  new val create() => None\n"
    "  fun f(a: U8, b: U8): U8 => a\n"
    "class D[A: (C val | C val)]\n"
    "  fun field(a: A): U8 => a.x\n"
    "  fun named(a: A): U8 => a.f(where b = 1, a = 2)\n"
    "class L[A: (U8 | U8)]\n"
    "  fun lit(): A => 3\n"
    "primitive P\n"
    "  fun k[A: Any val](x: A): U8 => 0\n"
    "  fun k[A: Any val](x: A): U8 iftype A <: (U8 | U8) =>\n"
    "    let y: A = 1\n"
    "    x + 1\n"
    MAIN
    "    D[C].field(C)\n"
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
