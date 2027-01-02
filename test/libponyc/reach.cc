#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/genname.h>
#include <pkg/package.h>
#include <reach/reach.h>
#include <type/subtype.h>

#include "util.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>


#define TEST_COMPILE(src, pass) DO(test_compile(src, pass))


class ReachTest : public PassTest
{
protected:
  // Whether reach records an instantiation of the class `name` as a subtype
  // of the type of the local `local`, in both directions.
  void expect_class_subtype(const char* local, const char* name)
  {
    ast_t* local_type = type_of(local);
    ASSERT_NE(local_type, (void*)NULL);

    reach_type_t* t = reach_type(compile->reach, local_type, &opt);
    ASSERT_NE(t, (void*)NULL);

    size_t i = HASHMAP_BEGIN;
    reach_type_t* sub;

    while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
    {
      if((ast_id(sub->ast) == TK_NOMINAL) &&
        (ast_name(ast_childidx(sub->ast, 1)) == stringtab(opt.strtab, name)))
      {
        size_t index = HASHMAP_UNKNOWN;
        ASSERT_NE(reach_type_cache_get(&sub->subtypes, t, &index),
          (void*)NULL);
        return;
      }
    }

    FAIL() << name << " is not a reached subtype of " << local;
  }

  // Whether each reached subtype of the type `name` has every mangled method
  // name that `name` has, except those of internal methods. The type must have
  // at least one reached subtype and at least one such name.
  void expect_subtypes_have_methods(const std::string& name)
  {
    reach_type_t* t = reach_type_name(compile->reach, name.c_str(), &opt);
    ASSERT_NE(t, (void*)NULL) << name;

    size_t checked = 0;
    size_t i = HASHMAP_BEGIN;
    reach_type_t* sub;

    while((sub = reach_type_cache_next(&t->subtypes, &i)) != NULL)
    {
      size_t j = HASHMAP_BEGIN;
      reach_method_name_t* n;

      while((n = reach_method_names_next(&t->methods, &j)) != NULL)
      {
        reach_method_name_t* sub_n = reach_method_name(sub, n->name);
        size_t k = HASHMAP_BEGIN;
        reach_method_t* m;

        while((m = reach_mangled_next(&n->r_mangled, &k)) != NULL)
        {
          if(m->internal)
            continue;

          ASSERT_NE(sub_n, (void*)NULL) << sub->name << "." << n->name;
          size_t index = HASHMAP_UNKNOWN;
          EXPECT_NE(reach_mangled_get(&sub_n->r_mangled, m, &index),
            (void*)NULL) << sub->name << " has no " << m->mangled_name;
          checked++;
        }
      }
    }

    EXPECT_GT(checked, (size_t)0) << name;
  }
};

// The direct check Q[P1] <: I stops at the recursion-divergence guard,
// because Q.f's result wraps its type argument in another W at each level. A
// Q[P1] value flows to I through A, so reach must still record Q as a subtype
// of I.
static const char* const growing_through_trait_src =
  "primitive P1\n"
  "class W[X]\n"

  "interface I\n"
  "  fun f(): I\n"
  "  fun o(): U32\n"

  "trait A\n"
  "  fun f(): A\n"
  "  fun o(): U32\n"

  "class Q[X] is A\n"
  "  let _n: U32\n"
  "  new create(n: U32) => _n = n\n"
  "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
  "  fun o(): U32 => _n\n"

  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    let a: A = Q[P1](1)\n"
  "    let i: I = a\n"
  "    i.o()\n";

TEST_F(ReachTest, SubtypeThroughTraitPastDivergenceGuard)
{
  set_builtin(nullptr);
  TEST_COMPILE(growing_through_trait_src, "reach");
  DO(expect_class_subtype("i", "Q"));
}

TEST_F(ReachTest, SubtypeThroughTraitPastDivergenceGuardInUnion)
{
  // The guard stops Q[P1] <: I, and Q[P1] <: J fails because Q has no z.
  // Reach must still try Q[P1] against (I | J) again through A.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"

    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"

    "interface J\n"
    "  fun z(): None\n"
    "  fun o(): U32\n"

    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"

    "class Q[X] is A\n"
    "  let _n: U32\n"
    "  new create(n: U32) => _n = n\n"
    "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
    "  fun o(): U32 => _n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = Q[P1](1)\n"
    "    let x: (I | J) = a\n"
    "    x.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");
  DO(expect_class_subtype("x", "Q"));
}

// `count` different types.
static std::string numbered_types(int count)
{
  std::string types = "U8";
  std::string type = "U8";

  for(int i = 1; i < count; i++)
  {
    type = "(" + type + ", U8)";
    types += ", " + type;
  }

  return types;
}

// A type with `count` type parameters, whose method f returns the type with
// its type arguments moved by one place.
static std::string rotating_type(const char* kind, const char* name, int count,
  const char* f_body, const char* o_body)
{
  std::string params;
  std::string rotated;

  for(int i = 0; i < count; i++)
  {
    std::string comma = (i > 0) ? ", " : "";
    params += comma + "X" + std::to_string(i);
    rotated += comma + "X" + std::to_string((i + 1) % count);
  }

  return std::string(kind) + " " + name + "[" + params + "]\n"
    "  fun f(): " + name + "[" + rotated + "]" + f_body + "\n"
    "  fun o(): U32" + o_body + "\n";
}

TEST_F(ReachTest, SubtypeThroughInterfacePastDivergenceGuard)
{
  // Q <: J and J <: I each go through as many pairs as Q or I has type
  // parameters. A direct check of Q <: I goes through 19 * 17 pairs, which is
  // more than the recursion-divergence guard allows. The iftype guard of
  // TwoGuard rules out a finite check.
  std::string q = rotating_type("class", "Q", 19, " => f()", " => 1");
  std::string i = rotating_type("interface", "I", 17, "", "");
  std::string src = std::string(TWO_GUARD_TYPE) + q +
    TWO_GUARD_IN_CLASS
    "  new create() => None\n" + i +
    TWO_GUARD_IN_INTERFACE
    "interface J\n"
    "  fun f(): J\n"
    "  fun o(): U32\n"
    TWO_GUARD_IN_INTERFACE

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let q = Q[" + numbered_types(19) + "]\n"
    "    let j: J = q\n"
    "    let i: I[" + numbered_types(17) + "] = j\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src.c_str(), "reach");

  bool stopped = false;
  ASSERT_FALSE(is_subtype_noting_guard(type_of("q"), type_of("i"), &stopped,
    &opt));
  ASSERT_TRUE(stopped);
  DO(expect_class_subtype("i", "Q"));
}

TEST_F(ReachTest, SubtypeThroughIntersectionPastDivergenceGuard)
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
    "  let _n: U32\n"
    "  new create(n: U32) => _n = n\n"
    "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
    "  fun o(): U32 => _n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A & B) = Q[P1](1)\n"
    "    let i: I = ab\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");
  DO(expect_class_subtype("i", "Q"));
}

static const char* const growing_types_src =
  "primitive P1\n"
  "class W[X]\n"

  "interface I\n"
  "  fun f(): I\n"
  "  fun o(): U32\n"

  "trait A\n"
  "  fun f(): A\n"
  "  fun o(): U32\n"
  "  fun as_i(): I box => this\n"

  "class Q[X] is A\n"
  "  let _n: U32\n"
  "  new create(n: U32) => _n = n\n"
  "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
  "  fun o(): U32 => _n\n";

TEST_F(ReachTest, SubtypeThroughConstraintPastDivergenceGuard)
{
  // The program never reaches A: the value passes to I through T's
  // constraint.
  std::string src = std::string(growing_types_src) +
    "primitive G\n"
    "  fun g[T: A](t: T): I => t\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I = G.g[Q[P1]](Q[P1](1))\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src.c_str(), "reach");
  DO(expect_class_subtype("i", "Q"));
}

TEST_F(ReachTest, SubtypeThroughTraitDefaultMethodPastDivergenceGuard)
{
  // A's as_i is checked in A, so the value passes to I through A, which the
  // program never reaches.
  std::string src = std::string(growing_types_src) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i = Q[P1](1).as_i()\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src.c_str(), "reach");
  DO(expect_class_subtype("i", "Q"));
}

TEST_F(ReachTest, SubtypeThroughIntersectionConstraintPastDivergenceGuard)
{
  // Neither A nor B is a subtype of I on its own, and the program reaches
  // neither.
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
    "  let _n: U32\n"
    "  new create(n: U32) => _n = n\n"
    "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
    "  fun o(): U32 => _n\n"

    "primitive G\n"
    "  fun g[T: (A & B)](t: T): I => t\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I = G.g[Q[P1]](Q[P1](1))\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");
  DO(expect_class_subtype("i", "Q"));
}

TEST_F(ReachTest, SubtypeThroughTransitiveGenericProvidesPastDivergenceGuard)
{
  // Q[P1] lists A2[P1], whose own check against I also stops at the guard,
  // and A2 lists A, which the program reaches only through T's constraint.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"

    "interface I\n"
    "  fun f(): I\n"
    "  fun o(): U32\n"

    "trait A\n"
    "  fun f(): A\n"
    "  fun o(): U32\n"

    "trait A2[X] is A\n"
    "  fun f(): A2[W[X]]\n"

    "class Q[X] is A2[X]\n"
    "  let _n: U32\n"
    "  new create(n: U32) => _n = n\n"
    "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
    "  fun o(): U32 => _n\n"

    "primitive G\n"
    "  fun g[T: A](t: T): I => t\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I = G.g[Q[P1]](Q[P1](1))\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");
  DO(expect_class_subtype("i", "Q"));
}

TEST_F(ReachTest, SubtypePastDivergenceGuardFoundInALaterRound)
{
  // Q.o is reached only once Q is a subtype of I. Its body reaches R[P1],
  // whose own check against I stops at the guard, so a second round must
  // resolve it.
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
    "  let _n: U32\n"
    "  new create(n: U32) => _n = n\n"
    "  fun f(): R[W[X]] => R[W[X]](_n + 1)\n"
    "  fun o(): U32 => _n\n"

    "class Q[X] is A\n"
    "  let _n: U32\n"
    "  new create(n: U32) => _n = n\n"
    "  fun f(): Q[W[X]] => Q[W[X]](_n + 1)\n"
    "  fun o(): U32 =>\n"
    "    let a: A = R[P1](_n)\n"
    "    let i2: I = a\n"
    "    i2.o()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = Q[P1](1)\n"
    "    let i: I = a\n"
    "    i.o()\n";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");
  DO(expect_class_subtype("i", "Q"));
  DO(expect_class_subtype("i", "R"));
}

TEST_F(ReachTest, SubtypeThroughTraitCallingGrowingMethodHitsDepthLimit)
{
  // Once Q[P1] is a subtype of I, reaching I.f on it needs Q[W[P1]].f, then
  // Q[W[W[P1]]].f, without end. The depth error is the intended result for
  // that unbounded instantiation.
  std::string src = std::string(growing_through_trait_src) + "    i.f()\n";

  set_builtin(nullptr);
  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(src.c_str(), "reach", errs));
}


TEST_F(ReachTest, IsectHasSubtypes)
{
  const char* src =
    "trait TA\n"
    "  fun a()\n"

    "trait TB\n"
    "  fun b()\n"

    "actor Main is (TA & TB)\n"
    "  new create(env: Env) =>\n"
    "    let ab: (TA & TB) = this\n"
    "    ab.a()\n"
    "    ab.b()\n"

    "  fun a() => None\n"
    "  fun b() => None";

  TEST_COMPILE(src, "reach");

  ast_t* ab_ast = type_of("ab");
  ASSERT_NE(ab_ast, (void*)NULL);

  reach_t* reach = compile->reach;
  reach_type_t* ab_reach = reach_type(reach, ab_ast, &opt);
  ASSERT_NE(ab_reach, (void*)NULL);

  size_t i = HASHMAP_BEGIN;
  reach_type_t* subtype;

  bool found = false;
  while((subtype = reach_type_cache_next(&ab_reach->subtypes, &i)) != NULL)
  {
    if(subtype->name == stringtab(opt.strtab, "Main"))
    {
      found = true;
      break;
    }
  }

  ASSERT_TRUE(found);
}

// Reaching a method on an intersection reaches it on the types that implement
// each member. Half implements only one, so the call can't run its method.
TEST_F(ReachTest, IsectMethodReachedOnlyOnItsSubtypes)
{
  const char* src =
    "trait T1\n"
    "  fun foo()\n"

    "trait T2\n"
    "  fun foo()\n"

    "trait Other\n"
    "  fun bar()\n"

    "class C is (T1 & T2 & Other)\n"
    "  fun foo() => None\n"
    "  fun bar() => None\n"

    "class Half is T1\n"
    "  fun foo() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (T1 & T2 & Other) = C\n"
    "    let c: C ref = C\n"
    "    let half: Half ref = Half\n"
    "    let t1: T1 = half\n"
    "    x.foo()";

  TEST_COMPILE(src, "reach");

  auto foo_reached = [&](const char* name) -> bool
  {
    ast_t* ast = type_of(name);
    EXPECT_NE(ast, (void*)NULL);

    if(ast == NULL)
      return false;

    reach_type_t* t = reach_type(compile->reach, ast, &opt);
    EXPECT_NE(t, (void*)NULL);

    if(t == NULL)
      return false;

    return reach_method_name(t, stringtab(opt.strtab, "foo")) != NULL;
  };

  ASSERT_TRUE(foo_reached("x"));
  ASSERT_TRUE(foo_reached("c"));
  ASSERT_FALSE(foo_reached("half"));
  ASSERT_FALSE(foo_reached("t1"));
}

// No member's method fits the others, so the union's method takes what they all
// take and returns what any of them returns.
TEST_F(ReachTest, UnionMethodCombinesMembersMethods)
{
  const char* src =
    "class A\n"
    "  fun foo(a: (U32 | None)): U8 => 1\n"

    "class B\n"
    "  fun foo(a: (U32 | String)): (U8 | String) ? => error\n"

    "interface I\n"
    "  fun foo(a: U32): (U8 | String) ?\n"

    "primitive P\n"
    "  fun apply[X: I ref](x: X) => try x.foo(1)? end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A | B) = A\n"
    "    let ba: (B | A) = A\n"
    "    P[(A | B)](ab)\n"
    "    P[(B | A)](ba)";

  TEST_COMPILE(src, "reach");

  const char* names[] = {"ab", "ba"};
  const char* results[] = {"(U8 ref | String ref)", "(U8 ref | String ref)"};

  for(size_t i = 0; i < 2; i++)
  {
    const char* name = names[i];
    SCOPED_TRACE(name);
    ast_t* ast = type_of(name);
    ASSERT_NE(ast, (void*)NULL);
    reach_type_t* t = reach_type(compile->reach, ast, &opt);
    ASSERT_NE(t, (void*)NULL);
    reach_method_t* m = reach_method(t, TK_REF, stringtab(opt.strtab, "foo"),
      NULL, &opt);
    ASSERT_NE(m, (void*)NULL);
    ASSERT_EQ(m->param_count, (size_t)1);
    ASSERT_STREQ("U32 val", ast_print_type(m->params[0].ast, opt.strtab));
    ASSERT_STREQ(results[i], ast_print_type(m->result->ast, opt.strtab));
    ASSERT_TRUE(m->partial);
  }
}

// A generic function that instantiates itself with an ever-deeper type
// argument (Bar.apply[A] calls Bar.apply[Pair[A]]) requires an unbounded number
// of reachable types/methods. Reachability used to chase this until it ran out
// of memory; it must now stop at the instantiation-depth limit and report an
// error rather than diverging. With the limit in place the compile aborts at a
// bounded depth — fast — so this test is safe to run in CI.
TEST_F(ReachTest, InfinitelyRecursiveGenericInstantiation)
{
  const char* src =
    "interface IFoo\n"
    "  new create()\n"
    "  fun depth(): USize\n"

    "class Foo is IFoo\n"
    "  new create() => None\n"
    "  fun depth(): USize => 0\n"

    "class Pair[A: IFoo] is IFoo\n"
    "  new create() => None\n"
    "  fun depth(): USize => A.depth() + 1\n"

    "primitive Bar\n"
    "  fun apply[A: IFoo](n: USize): IFoo =>\n"
    "    if n == 0 then\n"
    "      A\n"
    "    else\n"
    "      Bar.apply[Pair[A]](n - 1)\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(Bar.apply[Foo](0).depth().string())";

  // Needs the real builtin: the recursion runs through USize arithmetic, and
  // the divergence only happens once reachability traces the method bodies.
  set_builtin(nullptr);

  // Assert the depth-specific message: this linear shape trips the depth limit.
  // Asserting the distinguishing text (not the shared tail) means a regression
  // that broke only the depth check would fail here instead of being masked by
  // the size check catching the same runaway.
  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// A generic type whose field is an ever-larger instantiation of itself
// (Wrap[A] has a field of type Wrap[Wrap[A]]) makes an unbounded number of
// types reachable through field expansion alone — no recursive method call
// needed. This diverges synchronously inside add_type rather than through the
// method worklist, exercising the add_nominal depth check (the error points at
// the type definition, not a method). It too must abort at the depth limit.
TEST_F(ReachTest, InfinitelyRecursiveGenericType)
{
  const char* src =
    "class Wrap[A]\n"
    "  let next: (Wrap[Wrap[A]] | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8]";

  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// The type argument grows by one alias each time, and the type that the alias
// stands for is one level deeper each time. It has to abort at the depth limit,
// as it does without the alias.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeThroughAnAlias)
{
  const char* src =
    "type Batch[X] is Array[X]\n"
    "interface HasBatched\n"
    "  fun batched(): Any ref\n"
    "class Stream[A]\n"
    "  fun batched(): Stream[Batch[A]] => Stream[Batch[A]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: HasBatched = Stream[U8]\n"
    "    s.batched()";

  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// The type argument grows by one alias each time, and the type that the alias
// stands for doubles in size, because the alias has two uses of its parameter.
// It has to abort at the size limit, long before the depth limit.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeDoublesThroughAnAlias)
{
  const char* src =
    "type OrArray[X] is (X | Array[X])\n"
    "class Wrap[A]\n"
    "  let next: (Wrap[OrArray[A]] | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8]";

  const char* errs[] = {"grew too large", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// As above, but the alias has one use of its parameter, and the alias in its
// body has two. The inner alias has another alias as its type argument.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeDoublesThroughTwoAliases)
{
  const char* src =
    "type Pair[X] is (X, X)\n"
    "type Two[Y] is Pair[Same[Y]]\n"
    "type Same[Z] is Z\n"
    "class Wrap[A]\n"
    "  let next: (Wrap[Two[A]] | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8]";

  const char* errs[] = {"grew too large", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// A generic type whose fields fan out into several distinct, ever-larger
// instantiations of itself (Wrap[A] has fields of type Wrap[L[A]] and
// Wrap[R[A]]) makes an exponential number of types reachable. The depth check
// trips on the first over-deep chain, but detection must also HALT the
// remaining sibling branches — otherwise every branch that hasn't yet reached
// the limit keeps expanding, an exponential blow-up that still exhausts memory.
// This guards that the limit flag stops all type-creation recursion, not just
// the chain that tripped it.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeFanOut)
{
  const char* src =
    "class L[A]\n"
    "class R[A]\n"
    "class Wrap[A]\n"
    "  let a: (Wrap[L[A]] | None) = None\n"
    "  let b: (Wrap[R[A]] | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8]";

  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// A generic function whose type argument *doubles* in size each step
// (Bar.apply[A] calls Bar.apply[(A, A)]) grows the type's node count
// exponentially while its nesting depth grows only linearly. A nesting-depth
// limit would let this consume ~2^depth memory before tripping; the node-count
// (size) limit catches it while the type is still small. This is the shape that
// a depth-based check could not catch.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeArgumentDoubles)
{
  const char* src =
    "primitive Bar\n"
    "  fun apply[A: Any val](n: USize): None =>\n"
    "    if n == 0 then None else Bar.apply[(A, A)](n - 1) end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Bar.apply[U8](4)";

  set_builtin(nullptr);

  // Assert the size-specific message: this branching shape trips the size limit
  // (not depth), which is the case a depth-only check could not catch.
  const char* errs[] = {"grew too large", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// The alias doesn't use the type argument that doubles in size, so reification
// replaces it and the remaining linear Array[A] growth hits the depth limit.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeDoublesInAnUnusedTypeArgument)
{
  const char* src =
    "type Keep[X, Y] is Array[X]\n"
    "class Wrap[A]\n"
    "  let next: (Wrap[Keep[A, (A, A)]] | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8]";

  const char* errs[] = {"maximum type instantiation depth", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

// Only the second type argument of the alias grows.
TEST_F(ReachTest, InfinitelyRecursiveGenericTypeDoublesInTheSecondTypeArgument)
{
  const char* src =
    "type Second[X, Y] is (Y, Y)\n"
    "class Wrap[A]\n"
    "  let next: (Wrap[Second[U8, A]] | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrap[U8]";

  const char* errs[] = {"grew too large", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

TEST_F(ReachTest, InfinitelyRecursiveGenericMethodDoublesThroughAnAlias)
{
  const char* src =
    "type OrArray[X] is (X | Array[X])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    grow[U8]()\n"
    "  fun grow[A]() => grow[OrArray[A]]()";

  const char* errs[] = {"grew too large", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

static std::string box_of_nested_aliases(const char* alias, int depth,
  const char* innermost)
{
  std::string type = innermost;

  for(int i = 0; i < depth; i++)
    type = std::string(alias) + "[" + type + "]";

  return "type Byte is U8\n"
    "type Id[X] is X\n"
    "type OrArray[X] is (X | Array[X])\n"
    "class Box[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box[" + type + "]";
}

// A type that doesn't grow can have aliases nested in it, up to the limits. An
// alias with no type arguments counts as one level, like any other type.
TEST_F(ReachTest, NestedAliasesUpToTheLimitsCompile)
{
  std::string deep = box_of_nested_aliases("Id", 31, "U8");
  std::string deep_alias = box_of_nested_aliases("Id", 31, "Byte");
  std::string big = box_of_nested_aliases("OrArray", 9, "U8");

  TEST_COMPILE(deep.c_str(), "reach");
  TEST_COMPILE(deep_alias.c_str(), "reach");
  TEST_COMPILE(big.c_str(), "reach");
}

// A few aliases that use their type parameter many times can make a big type.
TEST_F(ReachTest, WideAliasesCompile)
{
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "primitive P4\n"
    "type Row[X] is (X, X, X, X, X, X, X, X)\n"
    "type Board[X] is Row[Row[X]]\n"
    "class Box[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box[Board[(P1 | P2 | P3 | P4 | None)]]";

  TEST_COMPILE(src, "reach");
}

TEST_F(ReachTest, AliasesNestedTooDeeplyAreAnError)
{
  std::string src = box_of_nested_aliases("Id", 32, "U8");

  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(src.c_str(), "reach", errs));
}

TEST_F(ReachTest, NestedAliasesThatMakeATypeTooBigAreAnError)
{
  std::string src = box_of_nested_aliases("OrArray", 10, "U8");

  const char* errs[] = {"grew too large", NULL};
  DO(test_expected_errors(src.c_str(), "reach", errs));
}

// A recursive type alias is finite and legal: `Tree` is `None` or an array of
// `Tree`. Measuring a type that has one in it must end, and the limits must not
// reject it.
TEST_F(ReachTest, RecursiveTypeAliasCompiles)
{
  const char* src =
    "use \"collections\"\n"
    "type Tree is (None | Array[Tree])\n"
    "type TreeOf[X] is (X | Array[TreeOf[X]])\n"
    "class Box[X]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Tree = None\n"
    "    let b = Box[TreeOf[TreeOf[U8]]]\n"
    "    env.out.print(\"ok\")";

  set_builtin(nullptr);

  TEST_COMPILE(src, "reach");
}

struct reach_deleter
{
  void operator()(reach_t* r)
  {
    reach_free(r);
  }
};

// Whether Box[A] and Box[B] are one type at run time. type_identity.h lists the
// equivalent types that stay apart.
TEST_F(ReachTest, SameTypesAreOneRunTimeType)
{
  struct pair_t
  {
    const char* a;
    const char* b;
    bool same;
  };

  static const pair_t pairs[] =
  {
    // The order of the members
    { "(U8 | None)", "(None | U8)", true },
    { "(U8 | U16 | None)", "(None | U8 | U16)", true },
    { "(T1 & T2)", "(T2 & T1)", true },
    { "Array[(U8 | None)]", "Array[(None | U8)]", true },
    { "((U8 | None), U8)", "((None | U8), U8)", true },

    // One has all the members of the other, and more.
    { "(U8 | None)", "(U8 | U16 | None)", false },
    { "(U16 | U32 | None)", "(U32 | None)", false },
    { "(T1 & T2)", "(T1 & T2 & T3)", false },
    { "(T2 & T3 & T4)", "(T2 & T3)", false },

    // Aliases
    { "Opt[U8]", "(None | U8)", true },
    { "Opt[Opt[U8]]", "(None | U8)", true },
    { "List", "(None | Array[List])", true },
    { "List", "(Array[(Array[List] | None)] | None)", true },
    { "Ignores[U8]", "Ignores[U16]", true },
    { "Swap[U8, U16]", "Swap[U16, U8]", false },
    { "Swap[U8, U16]", "(U8 | Array[Swap[U16, U8]])", true },
    { "Nest[Nest[U8]]", "Nest[Nest[U16]]", false },
    { "List", "Opt[Array[Opt[Array[U8]]]]", false },

    // Capabilities of aliases and of their type arguments
    { "Str ref", "Str val", false },
    { "OrNone!", "OrNone", false },
    { "Aliased[String iso^]", "Aliased[String iso]", false },
    { "Maybe[String] iso^", "Maybe[String] iso", false },
    // The two types in each of these have the same name.
    { "Aliased[String iso^]", "Array[String iso]", true },
    { "Aliased[String iso]", "Array[String iso!]", true },
    { "Array[Turn[U8, String iso^]]", "Array[Turn[U8, String iso]]", false },
    { "OrTag[C1 iso]", "OrTag[C1 iso!]", false },
    { "G1[List]", "G2[List]", true },
    { "G1[StrIso!]", "G1[String tag]", true },
    { "G1[StrAlias]", "G1[String tag]", true },
    { "G1[Aliased[String iso^]]", "G2[Array[String tag]]", false },
    { "G1[Aliased[String iso]]", "G2[Array[String tag]]", true },

    // Interfaces and traits
    { "I1", "I2", true },
    { "I1", "I3", false },
    { "Open", "Closed", true },
    { "OpenPrimitive", "ClosedPrimitive", false },
    { "(I1 | U8)", "(U8 | I2)", true },
    { "T1", "(T1 & Empty)", true },
    { "T1", "T2", false },
    { "{(U8): U8}", "{(U8): U8}", true },
    { "{(U8): U8}", "{(U16): U8}", false },

    // Members that another member covers
    { "OrT1[C1]", "T1", true },
    { "OrT1[C2]", "T1", false },
    { "OrT1Box[C1 box]", "T1 box", true },
    { "OrT1Box[C1 ref]", "T1 box", false },
    { "(Opt[C1 ref] | C1 box)", "(C1 box | None)", false },

    { "U8 box", "OrBox[U8]", false },
    { "(U8 box, U8)", "(OrBox[U8], U8)", false },
    { "(U8, U8)", "(U8, U8, U8)", false },

    // Capabilities
    { "String iso", "String iso^", false },
    { "InClass1[String iso^]", "InClass2[String iso]", false },
    { "String iso", "String val", false },
    { "String iso", "String iso!", false },
    { "String trn", "String trn!", false },
    { "String iso!", "String box", false },
    { "String iso!", "String tag", true },
    { "String trn!", "String box", true },
    { "(C1 iso! | None)", "(None | C1 tag)", true },
    { "T1 iso!", "T1 tag", true },
    { "I1 iso!", "I2 tag", true },
    { "I1 iso!", "I2 iso!", true },
    { "(T1 iso! | U8)", "(U8 | T1 tag)", true },
    { "(T1 iso! & T2 iso!)", "(T1 tag & T2 tag)", true },
    { "(C1 iso! | None)", "(None | C1 iso!)", true },
    { "(T1 iso! & T2 iso!)", "(T2 iso! & T1 iso!)", true },
    { "(T1 iso! & T2 iso!)", "(T1 iso! & T2 iso! & Empty iso!)", true },
    { "(T1 iso! & T2 iso! & Empty iso!)", "(T1 iso! & T2 iso!)", true },
    { "Array[C1 iso!]", "Array[C1 tag]", true }
  };

  std::string src =
    "interface I1\n"
    "  fun f(): U8\n"
    "interface I2\n"
    "  fun f(): U8\n"
    "interface I3\n"
    "  fun f(): U16\n"
    "interface Empty\n"
    "interface Open\n"
    "interface Closed\n"
    "primitive OpenPrimitive\n"
    "primitive ClosedPrimitive\n"
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"
    "trait T4\n"
    "interface G1[X]\n"
    "  fun g(x: X)\n"
    "interface G2[X]\n"
    "  fun g(x: X)\n"
    "interface InClass1[X: #any*]\n"
    "  fun g(x: Holds[X])\n"
    "interface InClass2[X: #any*]\n"
    "  fun g(x: Holds[X])\n"
    "class Holds[X: #any*]\n"
    "class C1 is T1\n"
    "class C2\n"
    "type OrT1[X] is (X | T1)\n"
    "type OrT1Box[X] is (X | T1 box)\n"
    "type Opt[X] is (X | None)\n"
    "type List is (None | Array[List])\n"
    "type Ignores[X] is (None | Array[Ignores[X]])\n"
    "type Swap[X, Y] is (X | Array[Swap[Y, X]])\n"
    "type Nest[X] is (X | Array[Nest[X]])\n"
    "type OrBox[X] is (X | U8 box)\n"
    "type OrTag[X] is (X | C1 tag)\n"
    "type Str is String\n"
    "type StrIso is String iso\n"
    "type StrAlias is String iso!\n"
    "type OrNone is (C1 iso | None)\n"
    "type Aliased[X: #any*] is Array[X!]\n"
    "type Maybe[X] is (X! | None)\n"
    "type Turn[X: #any*, Y: #any*] is (None | X! | Array[Turn[Y, X]])\n"
    "class Box[X: #any*]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  size_t count = sizeof(pairs) / sizeof(pairs[0]);

  for(size_t i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    src += "    let a" + n + " = Box[" + pairs[i].a + "]\n";
    src += "    let b" + n + " = Box[" + pairs[i].b + "]\n";
  }

  TEST_COMPILE(src.c_str(), "reach");

  for(size_t i = 0; i < count; i++)
  {
    std::string n = std::to_string(i);
    ast_t* a_type = type_of(("a" + n).c_str());
    ast_t* b_type = type_of(("b" + n).c_str());
    ASSERT_NE(a_type, (void*)NULL);
    ASSERT_NE(b_type, (void*)NULL);

    reach_type_t* a = reach_type(compile->reach, a_type, &opt);
    reach_type_t* b = reach_type(compile->reach, b_type, &opt);
    ASSERT_NE(a, (void*)NULL);
    ASSERT_NE(b, (void*)NULL);
    EXPECT_EQ(reach_same_type(a, b), pairs[i].same) << pairs[i].a
      << " and " << pairs[i].b;
  }
}

// The type of Main's call is copied from Z before ponyc simplifies the types in
// Z, so the union in it still has two members. Both are the same machine word,
// so a Box of that union is a Box[U8].
TEST_F(ReachTest, UnionOfOneMachineWordIsThatMachineWord)
{
  const char* src =
    "class Box[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let word = Box[U8]\n"
    "    let union = Z.box_of_union()\n"
    "    let word_in_tuple = Box[(U8, U8)]\n"
    "    let union_in_tuple = Z.box_of_tuple()\n"
    "primitive Z\n"
    "  fun box_of_union(): Box[(U8 | U8)] => Box[(U8 | U8)]\n"
    "  fun box_of_tuple(): Box[((U8 | U8), U8)] => Box[((U8 | U8), U8)]";

  TEST_COMPILE(src, "reach");

  for(const char* name : {"word", "union", "word_in_tuple", "union_in_tuple"})
    ASSERT_NE(reach_type(compile->reach, type_of(name), &opt), (void*)NULL)
      << name;

  EXPECT_TRUE(reach_same_type(
    reach_type(compile->reach, type_of("word"), &opt),
    reach_type(compile->reach, type_of("union"), &opt)));
  EXPECT_TRUE(reach_same_type(
    reach_type(compile->reach, type_of("word_in_tuple"), &opt),
    reach_type(compile->reach, type_of("union_in_tuple"), &opt)));
}

// A type with a ^ in it is a different type from the one without. Whichever
// reach finds first, the one without has to be the same type as another way of
// writing it. Reach goes over the local variables from the last to the first.
TEST_F(ReachTest, TypeWithAnEphemeralMemberIsNotTheSameType)
{
  const char* src =
    "class First[X: #any*]\n"
    "class Second[X: #any*]\n"
    "class Third[X: #any*]\n"
    "class Fourth[X: #any*]\n"
    "class Fifth[X: #any*]\n"
    "class Sixth[X: #any*]\n"
    "actor Main\n"
    "  var _a: ((Sixth[(String iso^ | None)], U8) | None) = None\n"
    "  var _b: ((Sixth[(String iso | None)], U8) | None) = None\n"
    "  var _c: ((Sixth[(None | String iso)], U8) | None) = None\n"
    "  new create(env: Env) =>\n"
    "    let c = First[(None | String iso)]\n"
    "    let b = First[(String iso | None)]\n"
    "    let a = First[(String iso^ | None)]\n"
    "    let f = Second[(String iso | None)]\n"
    "    let e = Second[(String iso^ | None)]\n"
    "    let d = Second[(None | String iso)]\n"
    "    let i = (Third[(None | String iso)], U8(0))\n"
    "    let h = (Third[(String iso | None)], U8(0))\n"
    "    let g = (Third[(String iso^ | None)], U8(0))\n"
    "    let l = (Fourth[(String iso | None)], U8(0))\n"
    "    let k = (Fourth[(String iso^ | None)], U8(0))\n"
    "    let j = (Fourth[(None | String iso)], U8(0))\n"
    "    let o = ((Fifth[(None | String iso)], U8(0)), U8(0))\n"
    "    let n = ((Fifth[(String iso | None)], U8(0)), U8(0))\n"
    "    let m = ((Fifth[(String iso^ | None)], U8(0)), U8(0))";

  TEST_COMPILE(src, "reach");

  reach_type_t* t[15];

  for(int i = 0; i < 15; i++)
  {
    std::string name(1, (char)('a' + i));
    t[i] = reach_type(compile->reach, type_of(name.c_str()), &opt);
    ASSERT_NE(t[i], (void*)NULL) << name;
  }

  EXPECT_FALSE(reach_same_type(t[0], t[1]));
  EXPECT_TRUE(reach_same_type(t[1], t[2]));
  EXPECT_FALSE(reach_same_type(t[4], t[5]));
  EXPECT_TRUE(reach_same_type(t[3], t[5]));

  // Tuples
  EXPECT_FALSE(reach_same_type(t[6], t[7]));
  EXPECT_TRUE(reach_same_type(t[7], t[8]));
  EXPECT_FALSE(reach_same_type(t[10], t[11]));
  EXPECT_TRUE(reach_same_type(t[9], t[11]));

  // Tuples in tuples
  EXPECT_FALSE(reach_same_type(t[12], t[13]));
  EXPECT_TRUE(reach_same_type(t[13], t[14]));
  EXPECT_TRUE(reach_same_type(t[13]->fields[0].type, t[14]->fields[0].type));

  // Tuples that are only members of a union
  reach_type_t* in_b =
    reach_type(compile->reach, ast_child(type_of("_b")), &opt);
  reach_type_t* in_c =
    reach_type(compile->reach, ast_child(type_of("_c")), &opt);
  ASSERT_NE(in_b, (void*)NULL);
  ASSERT_NE(in_c, (void*)NULL);
  ASSERT_NE(in_b, in_c);
  EXPECT_TRUE(reach_same_type(in_b, in_c));
}

// A recursive alias whose definition nests `depth` levels of `box`, each in a
// union of the members in `before` and `after`.
static std::string nested_alias(const char* name, int depth, const char* before,
  const char* box, const char* after)
{
  std::string type = name;

  for(int i = 0; i < depth; i++)
    type = std::string("(") + before + box + "[" + type + "]" + after + ")";

  return std::string("type ") + name + " is " + type + "\n";
}

// One, Two and Three are one type, written with different numbers of levels, so
// the classes that have them as type arguments are one type too, whichever
// order reach finds them in.
TEST_F(ReachTest, AliasesWithDifferentNumbersOfLevelsAreTheSame)
{
  std::string src =
    nested_alias("One", 1, "None | ", "Array", "") +
    nested_alias("Two", 2, "None | ", "Array", "") +
    nested_alias("Three", 3, "None | ", "Array", "") +
    "class Without[X]\n"
    "class First[X]\n"
    "class Last[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Without[Two]\n"
    "    let b = Without[Three]\n"
    "    let c = First[One]\n"
    "    let d = First[Two]\n"
    "    let e = First[Three]\n"
    "    let f = Last[Two]\n"
    "    let g = Last[Three]\n"
    "    let h = Last[One]";

  TEST_COMPILE(src.c_str(), "reach");

  reach_type_t* t[8];

  for(int i = 0; i < 8; i++)
  {
    std::string name(1, (char)('a' + i));
    t[i] = reach_type(compile->reach, type_of(name.c_str()), &opt);
    ASSERT_NE(t[i], (void*)NULL) << name;
  }

  EXPECT_TRUE(reach_same_type(t[0], t[1]));
  EXPECT_TRUE(reach_same_type(t[3], t[4]));
  EXPECT_TRUE(reach_same_type(t[2], t[4]));
  EXPECT_TRUE(reach_same_type(t[5], t[6]));
  EXPECT_TRUE(reach_same_type(t[6], t[7]));
}

// Each actor type here has its own name for the message of `run`, because the
// parameter types are written differently. An actor of each type has to handle
// the messages of all three, whichever order reach finds the types in.
TEST_F(ReachTest, ActorsOfEquivalentTypesShareTheirMessages)
{
  std::string src =
    nested_alias("One", 1, "A | None | ", "Box", "") +
    nested_alias("Two", 2, "None | A | ", "Box", "") +
    nested_alias("Three", 3, "", "Box", " | A | None") +
    "class val A\n"
    "class val Box[X]\n"
    "actor First[X: Any #send]\n"
    "  be run(x: X) => None\n"
    "actor Middle[X: Any #send]\n"
    "  be run(x: X) => None\n"
    "actor Last[X: Any #send]\n"
    "  be run(x: X) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = First[Two]\n"
    "    let b = First[Three]\n"
    "    let c = First[One]\n"
    "    let d = Middle[Two]\n"
    "    let e = Middle[One]\n"
    "    let f = Middle[Three]\n"
    "    let g = Last[One]\n"
    "    let h = Last[Two]\n"
    "    let i = Last[Three]\n"
    "    a.run(None)\n"
    "    b.run(None)\n"
    "    c.run(None)\n"
    "    d.run(None)\n"
    "    e.run(None)\n"
    "    f.run(None)\n"
    "    g.run(None)\n"
    "    h.run(None)\n"
    "    i.run(None)";

  TEST_COMPILE(src.c_str(), "reach");

  const char* run = stringtab(opt.strtab, "run");

  for(const char* names : {"abc", "def", "ghi"})
  {
    reach_method_name_t* n[3];

    for(int i = 0; i < 3; i++)
    {
      std::string name(1, names[i]);
      reach_type_t* t =
        reach_type(compile->reach, type_of(name.c_str()), &opt);
      ASSERT_NE(t, (void*)NULL) << name;
      n[i] = reach_method_name(t, run);
      ASSERT_NE(n[i], (void*)NULL) << name;
    }

    for(int i = 0; i < 3; i++)
    {
      EXPECT_EQ(reach_mangled_size(&n[i]->r_mangled), (size_t)3) << names[i];

      size_t j = HASHMAP_BEGIN;
      reach_method_t* m;

      while((m = reach_mangled_next(&n[i]->r_mangled, &j)) != NULL)
      {
        for(int k = 0; k < 3; k++)
        {
          size_t index = HASHMAP_UNKNOWN;
          EXPECT_NE(reach_mangled_get(&n[k]->r_mangled, m, &index),
            (void*)NULL) << names[k] << " " << m->mangled_name;
        }
      }
    }
  }
}

// C1 is compared with C2 by comparing A1 with A2, and that compares G[C1] with
// G[C2], which are the same if C1 is assumed to be the same as C2. A1 and A2
// differ, so nothing that rested on that can be kept.
TEST_F(ReachTest, AssumptionsOfAFailedComparisonAreDropped)
{
  const char* src =
    "type A1 is (G[C1] | D ref | D box)\n"
    "type C1 is (None | G[A1])\n"
    "type A2 is (G[C2] | D box)\n"
    "type C2 is (None | G[A2])\n"
    "class D\n"
    "class G[X]\n"
    "class Box[X]\n"
    "class Other[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1 = Box[C1]\n"
    "    let c2 = Box[C2]\n"
    "    let other_c2 = Other[C2]\n"
    "    let other_c1 = Other[C1]\n"
    "    let g1 = Box[G[C1]]\n"
    "    let g2 = Box[G[C2]]\n"
    "    let other_g2 = Other[G[C2]]\n"
    "    let other_g1 = Other[G[C1]]";

  TEST_COMPILE(src, "reach");

  // Each pair is compared in one order for Box, and in the other for Other.
  static const char* const pairs[][2] = {{"c1", "c2"}, {"other_c1", "other_c2"},
    {"g1", "g2"}, {"other_g1", "other_g2"}};

  for(const auto& pair : pairs)
  {
    reach_type_t* first = reach_type(compile->reach, type_of(pair[0]), &opt);
    reach_type_t* second = reach_type(compile->reach, type_of(pair[1]), &opt);
    ASSERT_NE(first, (void*)NULL) << pair[0];
    ASSERT_NE(second, (void*)NULL) << pair[1];
    EXPECT_FALSE(reach_same_type(first, second)) << pair[0];
  }
}

// Three ways to write one type are one type at run time, whichever of them
// reach finds first.
TEST_F(ReachTest, SameTypesAreOneRunTimeTypeInAnyOrder)
{
  static const char* const types[][3] =
  {
    { "G1[Array[U8]]", "G2[Array[U8]]", "G1[Aliased[U8]]" },
    { "G1[String iso]", "G2[String iso]", "G1[StrIso]" },
    { "(None | U8)", "(U8 | None)", "Opt[U8]" },
    { "G1[(U8 | None)]", "G2[(None | U8)]", "G2[Opt[U8]]" }
  };

  static const int orders[][3] =
    {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};

  std::string src =
    "interface G1[X]\n"
    "  fun g(x: X)\n"
    "interface G2[X]\n"
    "  fun g(x: X)\n"
    "type Opt[X] is (X | None)\n"
    "type Aliased[X] is Array[X!]\n"
    "type StrIso is String iso\n";
  std::string body =
    "actor Main\n"
    "  new create(env: Env) =>\n";

  for(int order = 0; order < 6; order++)
  {
    std::string box = "Box" + std::to_string(order);
    src += "class " + box + "[X]\n";

    for(int row = 0; row < 4; row++)
    {
      for(int i : orders[order])
        body += "    let v" + std::to_string(row) + std::to_string(order) +
          std::to_string(i) + " = " + box + "[" + types[row][i] + "]\n";
    }
  }

  src += body;
  TEST_COMPILE(src.c_str(), "reach");

  for(int row = 0; row < 4; row++)
  {
    for(int order = 0; order < 6; order++)
    {
      std::string v = "v" + std::to_string(row) + std::to_string(order);
      reach_type_t* t[3];

      for(int i = 0; i < 3; i++)
      {
        t[i] = reach_type(compile->reach,
          type_of((v + std::to_string(i)).c_str()), &opt);
        ASSERT_NE(t[i], (void*)NULL);
      }

      EXPECT_TRUE(reach_same_type(t[0], t[1])) << types[row][0] << " and "
        << types[row][1] << " in order " << order;
      EXPECT_TRUE(reach_same_type(t[0], t[2])) << types[row][0] << " and "
        << types[row][2] << " in order " << order;
    }
  }
}

// The aliases nest deeper than a type's name unfolds, so the names have
// references to the innermost ones.
TEST_F(ReachTest, SameTypesThroughManyAliasesAreOneRunTimeType)
{
  const int depth = GENNAME_MAX_ALIAS_DEPTH + 2;

  std::string src =
    "type A0 is U8\n"
    "type B0 is U8\n"
    "type C0 is U16\n";

  for(int i = 1; i <= depth; i++)
  {
    std::string n = std::to_string(i);
    std::string inner = std::to_string(i - 1);

    for(std::string alias : {"A", "B", "C"})
      src += "type " + alias + n + " is (None | (U8, " + alias + inner +
        "))\n";
  }

  std::string outer = std::to_string(depth);

  src +=
    "class Box[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Box[A" + outer + "]\n"
    "    let b = Box[B" + outer + "]\n"
    "    let c = Box[C" + outer + "]";

  TEST_COMPILE(src.c_str(), "reach");

  reach_type_t* a = reach_type(compile->reach, type_of("a"), &opt);
  reach_type_t* b = reach_type(compile->reach, type_of("b"), &opt);
  reach_type_t* c = reach_type(compile->reach, type_of("c"), &opt);
  ASSERT_NE(a, (void*)NULL);
  ASSERT_NE(b, (void*)NULL);
  ASSERT_NE(c, (void*)NULL);
  ASSERT_NE(a, b);
  EXPECT_TRUE(reach_same_type(a, b));
  EXPECT_FALSE(reach_same_type(a, c));
}

TEST_F(ReachTest, Determinism)
{
  const char* src =
    "interface I1\n"
    "  fun f1()\n"
    "interface I2\n"
    "  fun f2()\n"
    "interface I3\n"
    "  fun f3()\n"
    "interface I4\n"
    "  fun f4()\n"

    "class C1 is (I1 & I2)\n"
    "  fun f1() => None\n"
    "  fun f2() => None\n"
    "class C2 is (I2 & I3)\n"
    "  fun f2() => None\n"
    "  fun f3() => None\n"
    "class C3 is (I3 & I4)\n"
    "  fun f3() => None\n"
    "  fun f4() => None\n"
    "class C4 is (I4 & I1)\n"
    "  fun f4() => None\n"
    "  fun f1() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    env.out.print(\"\")\n"

    "    U8(0) ; I8(0) ; U16(0) ; I16(0) ; U32(0) ; I32(0)\n"

    "    (C1, C2)\n"
    "    (C2, C3)\n"
    "    (C3, C4)\n"
    "    (C4, C1)\n"

    "    let i1: I1 = C1\n"
    "    let i2: I2 = C2\n"
    "    let i3: I3 = C3\n"
    "    let i4: I4 = C4\n"

    "    i1.f1()\n"
    "    i2.f2()\n"
    "    i3.f3()\n"
    "    i4.f4()";

  set_builtin(nullptr);

  TEST_COMPILE(src, "paint");

  std::unique_ptr<reach_t, reach_deleter> reach_guard{compile->reach};
  compile->reach = nullptr;

  TEST_COMPILE(src, "paint");

  reach_t* r1 = reach_guard.get();
  reach_t* r2 = compile->reach;

  ASSERT_EQ(r1->object_type_count, r2->object_type_count);
  ASSERT_EQ(r1->numeric_type_count, r2->numeric_type_count);
  ASSERT_EQ(r1->tuple_type_count, r2->tuple_type_count);
  ASSERT_EQ(r1->total_type_count, r2->total_type_count);
  ASSERT_EQ(r1->trait_type_count, r2->trait_type_count);

  reach_type_t* t1;
  size_t i = HASHMAP_BEGIN;

  while((t1 = reach_types_next(&r1->types, &i)) != nullptr)
  {
    size_t j = HASHMAP_UNKNOWN;
    reach_type_t* t2 = reach_types_get(&r2->types, t1, &j);

    ASSERT_NE(t2, nullptr);
    ASSERT_EQ(t1->type_id, t2->type_id);

    reach_method_name_t* n1;
    j = HASHMAP_BEGIN;

    while((n1 = reach_method_names_next(&t1->methods, &j)) != nullptr)
    {
      size_t k = HASHMAP_UNKNOWN;
      reach_method_name_t* n2 = reach_method_names_get(&t2->methods, n1, &j);

      ASSERT_NE(n2, nullptr);

      reach_method_t* m1;
      k = HASHMAP_BEGIN;

      while((m1 = reach_mangled_next(&n1->r_mangled, &k)) != nullptr)
      {
        size_t l = HASHMAP_UNKNOWN;
        reach_method_t* m2 = reach_mangled_get(&n2->r_mangled, m1, &l);

        ASSERT_NE(m2, nullptr);
        ASSERT_EQ(m1->vtable_index, m2->vtable_index);
      }
    }
  }
}

TEST_F(ReachTest, UnionReachedMethod)
{
  const char* src =
    "trait val TA\n"
    "  fun example()\n"

    "trait val TB\n"
    "  fun example()\n"

    "primitive P is TA"
    "  fun example() => None\n"

    "primitive Indirection\n"
    "  fun apply(): (TA | TB) => P\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Indirection().example()\n"
    "    let p = P";

  TEST_COMPILE(src, "reach");

  ast_t* p_ast = type_of("p");
  ASSERT_NE(p_ast, (void*)NULL);

  reach_t* reach = compile->reach;
  reach_type_t* p_reach = reach_type(reach, p_ast, &opt);
  ASSERT_NE(p_reach, (void*)NULL);

  bool found = false;
  size_t i = HASHMAP_BEGIN;
  reach_method_name_t* n;
  while((n = reach_method_names_next(&p_reach->methods, &i)) != NULL)
  {
    if(n->name == stringtab(opt.strtab, "example"))
    {
      found = true;
      break;
    }
  }

  ASSERT_TRUE(found);
}

// Return the representation name of one reached method called `method_name` on
// the reached type `type_name`, or NULL if the type or method wasn't reached.
//
// A `box`/`tag` fun is reached under several receiver caps (box/ref/val), each
// a distinct entry in `r_mangled` with a cap-PREFIXED name (`box_f_...` vs
// `val_f_...`) — so the entries do NOT share a full name and the one
// `reach_mangled_next` returns first is an arbitrary pick among them. That is
// fine for the mangling tests below, which only inspect the SUFFIX (the `_p`
// marker, the trailing result-type character) and cross-method relationships,
// both invariant across the cap variants. Do not use this to assert the full
// name of a method that isn't bare.
static const char* any_representation_name(reach_t* r, const char* type_name,
  const char* method_name, pass_opt_t* opt)
{
  reach_type_t* t = reach_type_name(r, type_name, opt);

  if(t == NULL)
    return NULL;

  reach_method_name_t* n = reach_method_name(t, stringtab(opt->strtab,
    method_name));

  if(n == NULL)
    return NULL;

  size_t i = HASHMAP_BEGIN;
  reach_method_t* m = reach_mangled_next(&n->r_mangled, &i);

  if(m == NULL)
    return NULL;

  return m->representation_name;
}

static bool ends_with(const char* s, const char* suffix)
{
  size_t s_len = strlen(s);
  size_t suffix_len = strlen(suffix);

  return (s_len >= suffix_len) &&
    (strcmp(s + (s_len - suffix_len), suffix) == 0);
}

// The painter gives methods with one mangled name one vtable slot, so no two
// methods of a type may share a mangled name. These methods would share one if
// the parts of a mangled name weren't kept apart. The bare ones return None,
// because a bare method that returns a value has a marker of its own.
TEST_F(ReachTest, MethodsOfOneTypeHaveDifferentMangledNames)
{
  const char* src =
    "class Q\n"
    "  new create() => None\n"
    "  new iso i() => None\n"
    "  fun @iso_i() => None\n"
    "  new trn t() => None\n"
    "  fun @trn_t() => None\n"
    "  fun ref r() => None\n"
    "  fun @ref_r() => None\n"
    "  fun box b() => None\n"
    "  fun @box_b() => None\n"
    "  fun tag g() => None\n"
    "  fun @tag_g() => None\n"

    "primitive P\n"
    "  fun generic[A](x: U8): U8 => x\n"
    "  fun generic_U8_val(x: U8): U8 => x\n"
    "  fun val f(x: U8) => None\n"
    "  fun @val_f(x: U8) => None\n"
    "  fun @at_val_f(x: U8) => None\n"
    "  fun send(): (P, U8) => (P, 0)\n"
    "  fun send_2(a: P): U8 => 0\n"
    "  fun send_2T(a: P): U8 => 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.generic[U8](0)\n"
    "    P.generic_U8_val(0)\n"
    "    P.f(0)\n"
    "    P.val_f(0)\n"
    "    P.at_val_f(0)\n"
    "    P.send()\n"
    "    P.send_2(P)\n"
    "    P.send_2T(P)\n"
    "    Q.i()\n"
    "    Q.t()\n"
    "    let q = Q\n"
    "    q.iso_i()\n"
    "    q.trn_t()\n"
    "    q.r()\n"
    "    q.ref_r()\n"
    "    q.b()\n"
    "    q.box_b()\n"
    "    q.g()\n"
    "    q.tag_g()";

  TEST_COMPILE(src, "reach");

  const std::map<const char*, std::set<std::string>> expected = {
    {"P", {"generic", "generic_U8_val", "f", "val_f", "at_val_f", "send",
      "send_2", "send_2T"}},
    {"Q", {"i", "iso_i", "t", "trn_t", "r", "ref_r", "b", "box_b", "g",
      "tag_g"}}};

  for(const auto& type : expected)
  {
    reach_type_t* t = reach_type_name(compile->reach, type.first, &opt);
    ASSERT_NE(t, (void*)NULL) << type.first;

    std::map<std::string, const char*> names;
    std::set<std::string> methods;
    size_t i = HASHMAP_BEGIN;
    reach_method_name_t* n;

    while((n = reach_method_names_next(&t->methods, &i)) != NULL)
    {
      size_t j = HASHMAP_BEGIN;
      reach_method_t* m;

      while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
      {
        auto added = names.insert({m->mangled_name, n->name});
        EXPECT_TRUE(added.second) << n->name << " and "
          << added.first->second << " are both " << m->mangled_name;
        methods.insert(n->name);
      }
    }

    for(const auto& name : type.second)
      EXPECT_EQ(methods.count(name), (size_t)1) << name;
  }
}

// A class or actor that implements both traits gets one forwarding method for
// each different name, so parameters that are passed differently must give
// different names.
TEST_F(ReachTest, DifferentParametersGiveDifferentMangledNames)
{
  // Without the 'T' after an element count, both tuples would be 22oo22 and 22
  // o's.
  std::string c19, c22;

  for(int i = 0; i < 22; i++)
  {
    c22 += (i > 0) ? ", C" : "C";

    if(i < 19)
      c19 += ", C";
  }

  // If a val object's trace kind were 'i', the mangle of I32, both parameter
  // lists of b would be piiopiio.
  std::string src =
    "class val C\n"

    "trait tag T1\n"
    "  fun tag f(p: (C, C, ((C, C), C)" + c19 + ")) => None\n"
    "  be b(x: (None | C | String), y: I32, z: C) => None\n"

    "trait tag T2\n"
    "  fun tag f(p: ((C, C), (" + c22 + "))) => None\n"
    "  be b(x: I32, y: C, z: (None | C | String)) => None\n"

    "actor A1 is T1\n"
    "actor A2 is T2\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t1: T1 = A1\n"
    "    let t2: T2 = A2\n"
    "    t1.b(None, 0, C)\n"
    "    t2.b(0, C, None)\n"
    "    t1.f((C, C, ((C, C), C)" + c19 + "))\n"
    "    t2.f(((C, C), (" + c22 + ")))";

  TEST_COMPILE(src.c_str(), "reach");

  reach_type_t* t1 = reach_type_name(compile->reach, "T1", &opt);
  reach_type_t* t2 = reach_type_name(compile->reach, "T2", &opt);
  ASSERT_NE(t1, (void*)NULL);
  ASSERT_NE(t2, (void*)NULL);

  for(const char* name : {"f", "b"})
  {
    name = stringtab(opt.strtab, name);
    reach_method_t* m1 = reach_method(t1, TK_TAG, name, NULL, &opt);
    reach_method_t* m2 = reach_method(t2, TK_TAG, name, NULL, &opt);
    ASSERT_NE(m1, (void*)NULL) << name;
    ASSERT_NE(m2, (void*)NULL) << name;
    // The mangled names of f also have the names of the tuple types, which
    // differ even if the mangles don't.
    EXPECT_STRNE(m1->representation_name, m2->representation_name);
  }
}

// A forwarding method boxes a tuple as the type of its own parameter. So
// methods that take different tuples must not share one, though the tuples are
// passed the same way.
TEST_F(ReachTest, DifferentTupleParametersGiveDifferentMangledNames)
{
  const char* src =
    "class val A\n"
    "class val B\n"
    "type TupleB is (B, U8)\n"

    "trait val T1\n"
    "  fun tuple(p: (A, U8)) => None\n"
    "  fun alias(p: (A, U8)) => None\n"
    "  fun second(x: A, p: (A, U8)) => None\n"
    "  fun nested(p: (U8, (A, U8))) => None\n"
    "  fun two(p: (A, U8), x: A, q: (B, U8)) => None\n"
    "  fun number(p: (U8 val | U8 ref)) => None\n"
    "  fun plain(x: A) => None\n"
    "  fun union(x: ((A, U8) | None)) => None\n"

    "trait val T2\n"
    "  fun tuple(p: (B, U8)) => None\n"
    "  fun alias(p: TupleB) => None\n"
    "  fun second(x: A, p: (B, U8)) => None\n"
    "  fun nested(p: (U8, (B, U8))) => None\n"
    "  fun two(p: (B, U8), x: A, q: (A, U8)) => None\n"
    "  fun number(p: (U16 val | U16 ref)) => None\n"
    "  fun plain(x: B) => None\n"
    "  fun union(x: (B | None)) => None\n"

    "class val D1 is T1\n"
    "class val D2 is T2\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t1: T1 = D1\n"
    "    t1.tuple((A, 0))\n"
    "    t1.alias((A, 0))\n"
    "    t1.second(A, (A, 0))\n"
    "    t1.nested((0, (A, 0)))\n"
    "    t1.two((A, 0), A, (B, 0))\n"
    "    t1.number(U8(0))\n"
    "    t1.plain(A)\n"
    "    t1.union(None)\n"
    "    let t2: T2 = D2\n"
    "    t2.tuple((B, 0))\n"
    "    t2.alias((B, 0))\n"
    "    t2.second(A, (B, 0))\n"
    "    t2.nested((0, (B, 0)))\n"
    "    t2.two((B, 0), A, (A, 0))\n"
    "    t2.number(U16(0))\n"
    "    t2.plain(B)\n"
    "    t2.union(None)";

  TEST_COMPILE(src, "reach");

  reach_type_t* t1 = reach_type_name(compile->reach, "T1", &opt);
  reach_type_t* t2 = reach_type_name(compile->reach, "T2", &opt);
  ASSERT_NE(t1, (void*)NULL);
  ASSERT_NE(t2, (void*)NULL);

  auto method = [&](reach_type_t* t, const char* name) -> reach_method_t*
  {
    return reach_method(t, TK_VAL, stringtab(opt.strtab, name), NULL, &opt);
  };

  auto mangled = [&](reach_type_t* t, const char* name) -> std::string
  {
    reach_method_t* m = method(t, name);
    return (m != NULL) ? m->mangled_name : "";
  };

  for(const char* name : {"tuple", "alias", "second", "nested", "two"})
  {
    reach_method_t* m1 = method(t1, name);
    reach_method_t* m2 = method(t2, name);
    ASSERT_NE(m1, (void*)NULL) << name;
    ASSERT_NE(m2, (void*)NULL) << name;
    EXPECT_STRNE(m1->mangled_name, m2->mangled_name) << name;
    EXPECT_STREQ(m1->representation_name, m2->representation_name) << name;
  }

  EXPECT_EQ(mangled(t1, "second"), "val_second_o2ToCo.t2_A_val_U8_val.");
  EXPECT_EQ(mangled(t2, "alias"), "val_alias_2ToCo.t2_B_val_U8_val.");
  EXPECT_EQ(mangled(t1, "two"),
    "val_two_2ToCo2ToCo.t2_A_val_U8_val..t2_B_val_U8_val.");

  // A union of one machine word is passed as the word. A forwarding method
  // doesn't box the others.
  EXPECT_EQ(mangled(t1, "number"), "val_number_Co");
  EXPECT_EQ(mangled(t2, "number"), "val_number_So");
  EXPECT_EQ(mangled(t1, "plain"), "val_plain_oo");
  EXPECT_EQ(mangled(t2, "plain"), "val_plain_oo");
  EXPECT_EQ(mangled(t1, "union"), "val_union_oo");
  EXPECT_EQ(mangled(t2, "union"), "val_union_oo");
}

// Checks the rules for type mangles that make_mangled_name gives.
TEST_F(ReachTest, TypeManglesStayApartFromOtherPartsOfAName)
{
  const char* src =
    "primitive R\n"
    "  fun signed(): (I8, I16, I32, I64, I128, ILong, ISize) =>\n"
    "    (0, 0, 0, 0, 0, 0, 0)\n"
    "  fun unsigned(): (U8, U16, U32, U64, U128, ULong, USize) =>\n"
    "    (0, 0, 0, 0, 0, 0, 0)\n"
    "  fun others(): (F32, (F64, Bool), (R | None)) => (0, (0, true), R)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    R.signed()\n"
    "    R.unsigned()\n"
    "    R.others()";

  TEST_COMPILE(src, "reach");

  std::set<std::string> single;
  size_t tuples = 0;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
  {
    std::string mangle = t->mangle;

    if(t->underlying == TK_TUPLETYPE)
    {
      std::string count = std::to_string(t->field_count) + "T";
      EXPECT_EQ(mangle.compare(0, count.size(), count), 0)
        << t->name << " mangled as " << mangle;
      EXPECT_EQ(mangle.find('_'), std::string::npos)
        << t->name << " mangled as " << mangle;
      tuples++;
      continue;
    }

    ASSERT_EQ(mangle.size(), (size_t)1) << t->name << " mangled as " << mangle;

    // The trace kinds, the mark after an element count, the separator and the
    // digits of an element count.
    EXPECT_EQ(std::string("tpamxT_0123456789").find(mangle), std::string::npos)
      << t->name << " mangled as " << mangle;
    single.insert(mangle);
  }

  // One for each number type and Bool, and one for pointers.
  EXPECT_EQ(single.size(), (size_t)18);
  EXPECT_GE(tuples, (size_t)4);
}

// Reach loops over maps of types and of method names, and the body of such a
// loop can add to the same map. A loop over the map itself can then miss an
// item, depending on the hashes of the names in it. The names in the
// ReachedWhileAdding tests make such a loop miss one in a 64-bit ponyc, with
// its hash function and map sizes. If those change, these tests can pass
// without meeting that case, and they need other names.

// Adding T.f adds an f to each subtype of T, and the result of each of those is
// a new subtype of T. Only a few sets of names in a hundred make a loop over
// the subtypes miss one, so this tries 60. Some of them do in a 32-bit ponyc
// too.
TEST_F(ReachTest, SubtypesReachedWhileAddingAMethodToSubtypes)
{
  for(int seed = 0; seed < 60; seed++)
  {
    std::string prefix = "C" + std::to_string(seed * 7919) + "x";
    std::string src = "trait val T\n  fun val f(): T\n";
    std::string uses;

    for(int i = 0; i < 4; i++)
    {
      std::string a = prefix + "a" + std::to_string(i);
      std::string b = prefix + "b" + std::to_string(i);
      std::string f = " is T\n  fun val f(): " + b + " => " + b + "\n";
      src += "class val " + a + f + "class val " + b + f;
      uses += "    t = " + a + "\n";
    }

    // Reach goes over a body from its end. So when it adds T.f, it has the four
    // `a` classes, but not Z or the `b` classes. Four subtypes fill the map, so
    // it grows in the loop. With a fifth it would grow before the loop.
    src += "class val Z is T\n  fun val f(): Z => Z\n"
      "actor Main\n  new create(env: Env) =>\n    var t: T = Z\n"
      "    t.f()\n" + uses;

    TEST_COMPILE(src.c_str(), "reach");
    DO(expect_subtypes_have_methods("T"));
    reach_type_t* t = reach_type_name(compile->reach, "T", &opt);
    EXPECT_EQ(reach_type_cache_size(&t->subtypes), (size_t)9);

    if(HasFailure())
      return;
  }
}

// Adding C gives it the methods of each trait that it implements. In C, the
// results of some of those methods are traits that reach doesn't have yet, and
// C implements those too. reach_new makes room for 128 traits, and `count` is a
// little less, so the map grows on the way. Each of the prefixes makes a loop
// over the map miss a trait.
TEST_F(ReachTest, TraitsReachedWhileAddingAType)
{
  const int count = 120;

  for(std::string prefix : {"T372193x", "T1148255x", "T3492279x"})
  {
    std::string src;
    std::string provides;
    std::string added;
    std::string methods;
    std::string other_methods;
    std::string calls;

    for(int i = 0; i < count; i++)
    {
      std::string n = std::to_string(i);
      std::string trait = prefix + n;
      std::string result = "None";

      if((i % 8) == 0)
      {
        result = "R" + trait;
        src += "trait val " + result + "\nclass val P" + trait + " is " +
          result + "\n";
        added += " & " + result;
      }

      src += "trait val " + trait + "\n  fun val f" + n + "(): Any val\n";
      provides += ((i > 0) ? " & " : "") + trait;
      methods += "  fun val f" + n + "(): " + result + " => " +
        (((i % 8) == 0) ? "P" + trait : "None") + "\n";
      other_methods += "  fun val f" + n + "(): Any val => None\n";
      calls += "    let d" + n + ": " + trait + " = d\n    d" + n + ".f" + n +
        "()\n";
    }

    // Reach goes over a body from its end, and over the newest method's body
    // first. So it goes over `go`, which has the traits and their methods,
    // before Make.apply, which adds C.
    src += "type All is (" + provides + ")\n"
      "class val C is (All" + added + ")\n" + methods +
      "class val D is All\n" + other_methods +
      "primitive Make\n  fun apply(): Any val => C\n"
      "actor Main\n  new create(env: Env) =>\n    go(D)\n    Make()\n"
      "  fun go(d: All) =>\n" + calls;

    TEST_COMPILE(src.c_str(), "reach");

    for(int i = 0; i < count; i++)
    {
      std::string trait = prefix + std::to_string(i);
      reach_type_t* t = reach_type_name(compile->reach, trait.c_str(), &opt);
      ASSERT_NE(t, (void*)NULL) << trait;
      reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
      ASSERT_NE(c, (void*)NULL);
      size_t index = HASHMAP_UNKNOWN;
      EXPECT_NE(reach_type_cache_get(&t->subtypes, c, &index), (void*)NULL)
        << "C is not a reached subtype of " << trait;
      DO(expect_subtypes_have_methods(trait));

      if((i % 8) == 0)
      {
        t = reach_type_name(compile->reach, ("R" + trait).c_str(), &opt);
        ASSERT_NE(t, (void*)NULL) << "R" << trait;
        index = HASHMAP_UNKNOWN;
        EXPECT_NE(reach_type_cache_get(&t->subtypes, c, &index), (void*)NULL)
          << "C is not a reached subtype of R" << trait;
      }
    }

    EXPECT_GT(reach_type_cache_size(&compile->reach->traits), (size_t)128);

    if(HasFailure())
      return;
  }
}

// Adding C gives it the methods of I. Their results in C are F64, a new subtype
// of I. F64 can be boxed, so reach also adds __digestof to the methods of I.
TEST_F(ReachTest, MethodNamesReachedWhileAddingAType)
{
  const char* src =
    "interface val I\n"
    "  fun val asin(): Any val\n"
    "  fun val sinh(): Any val\n"
    "  fun val sin(): Any val\n"
    "  fun val log2(): Any val\n"

    "class val C\n"
    "  fun val asin(): F64 => 1\n"
    "  fun val sinh(): F64 => 2\n"
    "  fun val sin(): F64 => 3\n"
    "  fun val log2(): F64 => 4\n"

    "primitive N\n"
    "  fun val asin(): Any val => None\n"
    "  fun val sinh(): Any val => None\n"
    "  fun val sin(): Any val => None\n"
    "  fun val log2(): Any val => None\n"

    "primitive Make\n"
    "  fun apply(): I => C\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    go(N)\n"
    "    Make()\n"

    "  fun go(x: I) =>\n"
    "    x.asin()\n"
    "    x.sinh()\n"
    "    x.sin()\n"
    "    x.log2()";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");
  DO(expect_subtypes_have_methods("I"));

  reach_type_t* t = reach_type_name(compile->reach, "I", &opt);

  for(const char* name : {"C", "F64"})
  {
    reach_type_t* sub = reach_type_name(compile->reach, name, &opt);
    ASSERT_NE(sub, (void*)NULL) << name;
    size_t index = HASHMAP_UNKNOWN;
    EXPECT_NE(reach_type_cache_get(&t->subtypes, sub, &index), (void*)NULL)
      << name;
  }

  for(const char* name : {"asin", "sinh", "sin", "log2"})
    EXPECT_NE(reach_method_name(t, stringtab(opt.strtab, name)), (void*)NULL)
      << name;
}

// While reach adds a type, it can add methods that use that type. Here it adds
// T.f, then the tuple type, then the tuple's element type C, then C.f, which
// returns the tuple type. C.f's name must still say that it returns a tuple.
// T.f returns a pointer, so C also needs a forwarding method with T.f's name.
// The order of the calls in Main.create puts T.f first.
TEST_F(ReachTest, MethodReachedWhileAddingItsResultTypeIsNamedForThatType)
{
  const char* src =
    "trait T\n"
    "  fun f(): Any val\n"

    "class val C is T\n"
    "  fun f(): (C val, U8) => (C, 7)\n"

    "class val D is T\n"
    "  fun f(): U64 => 3\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    go((C, 7))\n"
    "    let d: T val = D\n"
    "    d.f()\n"

    "  fun go(p: (C val, U8)) =>\n"
    "    let c: T val = p._1\n"
    "    c.f()";

  TEST_COMPILE(src, "reach");

  reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
  ASSERT_NE(c, (void*)NULL);

  const char* f = stringtab(opt.strtab, "f");
  reach_method_t* m = reach_method(c, TK_VAL, f, NULL, &opt);
  ASSERT_NE(m, (void*)NULL);
  ASSERT_STREQ(m->mangled_name, "val_f_2ToC");

  reach_method_name_t* n = reach_method_name(c, f);
  ASSERT_NE(n, (void*)NULL);

  size_t i = HASHMAP_BEGIN;
  reach_method_t* forward;

  while((forward = reach_mangled_next(&n->r_mangled, &i)) != NULL)
  {
    if(!strcmp(forward->mangled_name, "val_f_o"))
      break;
  }

  ASSERT_NE(forward, (void*)NULL);
  ASSERT_TRUE(forward->forwarding);
}

// Every function's name must be built from the mangles of its parameter and
// result types, and a tuple's mangle from the mangles of its elements, whatever
// order reach adds the types in. In this source, reach adds methods with a
// tuple result, a tuple parameter and number results while it adds that tuple
// or number type. It also adds the tuple `(F64, I32)` while it adds `F64`.
TEST_F(ReachTest, MethodNamesUseTheirTypesMangles)
{
  const char* src =
    "trait Result\n"
    "  fun f(): Any val\n"

    "class val R1 is Result\n"
    "  fun f(): (R1 val, U8) => (R1, 7)\n"

    "class val R2 is Result\n"
    "  fun f(): U64 => 3\n"

    "trait Partial\n"
    "  fun h(): Any val ?\n"

    "class val H1 is Partial\n"
    "  fun h(): (H1 val, U8) ? => error\n"

    "class val H2 is Partial\n"
    "  fun h(): U64 ? => error\n"

    "trait Param\n"
    "  fun g(p: ((None, U8) | (String, U8)))\n"

    "class val P1 is Param\n"
    "  fun g(p: ((P1 val | None | String), U8)) => None\n"

    "class val P2 is Param\n"
    "  fun g(p: ((None, U8) | (String, U8))) => None\n"

    "interface val HasBswap\n"
    "  fun bswap(): Any val\n"

    "primitive N1\n"
    "  fun bswap(): Any val => None\n"

    "primitive N2\n"
    "  fun apply(): HasBswap => U128(1)\n"

    "trait Bare\n"
    "  fun @b(): Any val\n"

    "class val B1 is Bare\n"
    "  fun @b(): (B1 val, U8) => (B1, 7)\n"

    "class val B2 is Bare\n"
    "  fun @b(): U64 => 3\n"

    "interface val HasFrexp\n"
    "  fun frexp(): Any val\n"

    "primitive N3\n"
    "  fun frexp(): Any val => None\n"

    "primitive N4\n"
    "  fun apply(): HasFrexp => F64(8)\n"

    "trait Pair\n"
    "  fun q(): (Any val, I32)\n"

    "class val Q1 is Pair\n"
    "  fun q(): (F64, I32) => (6, 7)\n"

    "class val Q2 is Pair\n"
    "  fun q(): (Any val, I32) => (None, 1)\n"

    "primitive Q3\n"
    "  fun apply(): Pair val => Q1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    result((R1, 7))\n"
    "    let r: Result val = R2\n"
    "    r.f()\n"
    "    partial((H1, 7))\n"
    "    let h: Partial val = H2\n"
    "    try h.h()? end\n"
    "    param((P1, 7))\n"
    "    let p: Param val = P2\n"
    "    p.g((None, 1))\n"
    "    let n: HasBswap = N1\n"
    "    n.bswap()\n"
    "    N2().bswap()\n"
    "    bare((B1, 7))\n"
    "    let b: Bare val = B2\n"
    "    b.b()\n"
    "    let e: HasFrexp = N3\n"
    "    e.frexp()\n"
    "    let q: Pair val = Q2\n"
    "    q.q()\n"
    "    N4().frexp()\n"
    "    Q3().q()\n"

    "  fun bare(p: (B1 val, U8)) =>\n"
    "    let b: Bare val = p._1\n"
    "    b.b()\n"

    "  fun result(p: (R1 val, U8)) =>\n"
    "    let r: Result val = p._1\n"
    "    r.f()\n"

    "  fun partial(p: (H1 val, U8)) =>\n"
    "    let h: Partial val = p._1\n"
    "    try h.h()? end\n"

    "  fun param(p: ((P1 val | None | String), U8)) =>\n"
    "    match p._1\n"
    "    | let p1: P1 val =>\n"
    "      let q: Param val = p1\n"
    "      q.g((None, 5))\n"
    "    end";

  set_builtin(nullptr);
  TEST_COMPILE(src, "reach");

  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
  {
    if(t->underlying == TK_TUPLETYPE)
    {
      std::string expected = std::to_string(t->field_count) + "T";

      for(uint32_t f = 0; f < t->field_count; f++)
        expected += t->fields[f].type->mangle;

      EXPECT_STREQ(t->mangle, expected.c_str()) << t->name;
    }

    size_t j = HASHMAP_BEGIN;
    reach_method_name_t* n;

    while((n = reach_method_names_next(&t->methods, &j)) != NULL)
    {
      size_t k = HASHMAP_BEGIN;
      reach_method_t* m;

      while((m = reach_mangled_next(&n->r_mangled, &k)) != NULL)
      {
        // The names of constructors and behaviours also have characters that
        // don't come from the mangles.
        if(m->internal || (ast_id(m->fun->ast) != TK_FUN))
          continue;

        std::string expected = std::string(m->name) + "_";

        for(size_t p = 0; p < m->param_count; p++)
          expected += m->params[p].type->mangle;

        expected += m->result->mangle;

        if(reach_method_is_partial(m))
          expected += "_p";
        else if((m->cap == TK_AT) && !reach_method_is_bare_void(m))
          expected += "_v";

        EXPECT_STREQ(m->representation_name, expected.c_str())
          << "in " << t->name;
      }
    }
  }

  struct
  {
    const char* type;
    token_id cap;
    const char* method;
    const char* name;
  } cases[] = {
    {"R1", TK_VAL, "f", "val_f_2ToC"}, {"H1", TK_VAL, "h", "val_h_2ToC_p"},
    {"P1", TK_VAL, "g",
      "val_g_2ToCo.t2_u3_P1_val_None_val_String_val_U8_val."},
    {"U128", TK_VAL, "bswap", "val_bswap_Q"},
    {"B1", TK_AT, "b", "b_2ToC_v"}, {"Q1", TK_VAL, "q", "val_q_2Tdi"}
  };

  for(size_t c = 0; c < (sizeof(cases) / sizeof(cases[0])); c++)
  {
    t = reach_type_name(compile->reach, cases[c].type, &opt);
    ASSERT_NE(t, (void*)NULL) << cases[c].type;

    reach_method_t* m = reach_method(t, cases[c].cap,
      stringtab(opt.strtab, cases[c].method), NULL, &opt);
    ASSERT_NE(m, (void*)NULL) << cases[c].type;
    EXPECT_STREQ(m->mangled_name, cases[c].name);
  }
}

// A tuple's mangle contains the mangles of its elements, including elements
// that are type aliases or tuples. A tuple written with an alias and the same
// tuple written without it share one reach type, so each case needs a different
// tuple type.
TEST_F(ReachTest, TupleMangleUnfoldsAliasesAndNestedTuples)
{
  const char* src =
    "type Byte is U8\n"
    "type Pair is (R, U16)\n"
    "type Either is (U32 | U64)\n"

    "primitive R\n"
    "  fun aliased(): (R, Byte) => (R, 0)\n"
    "  fun nested(): (R, (R, U32)) => (R, (R, 0))\n"
    "  fun aliased_nested(): (R, Pair) => (R, (R, 0))\n"
    "  fun union(): (R, (U8 | U16)) => (R, U8(0))\n"
    "  fun aliased_union(): (R, Either) => (R, U32(0))\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    R.aliased()\n"
    "    R.nested()\n"
    "    R.aliased_nested()\n"
    "    R.union()\n"
    "    R.aliased_union()";

  TEST_COMPILE(src, "reach");

  reach_type_t* r = reach_type_name(compile->reach, "R", &opt);
  ASSERT_NE(r, (void*)NULL);

  struct { const char* method; const char* mangle; } cases[] = {
    {"aliased", "2ToC"}, {"nested", "2To2ToI"}, {"aliased_nested", "2To2ToS"},
    {"union", "2Too"}, {"aliased_union", "2Too"}
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    reach_method_t* m = reach_method(r, TK_VAL,
      stringtab(opt.strtab, cases[i].method), NULL, &opt);
    ASSERT_NE(m, (void*)NULL) << cases[i].method;
    EXPECT_STREQ(m->result->mangle, cases[i].mangle) << cases[i].method;
  }
}

// Partiality is part of a method's calling convention (a partial method returns
// `{T, i1}`, a non-partial one returns `T`), so make_mangled_name encodes it: a
// partial method's representation name ends in `_p`, so it mangles distinctly,
// lands in its own vtable slot, and never shares a slot's calling convention
// with a non-partial method. This guards that encoding directly rather than
// only through the dispatch behaviour observed by full-program tests.
TEST_F(ReachTest, PartialAndNonPartialMangleDistinctly)
{
  const char* src =
    "class C1\n"
    "  fun f() ? => error\n"

    "class C2\n"
    "  fun f() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1: C1 = C1\n"
    "    let c2: C2 = C2\n"
    "    try c1.f()? end\n"
    "    c2.f()";

  TEST_COMPILE(src, "reach");

  reach_t* reach = compile->reach;

  const char* partial = any_representation_name(reach, "C1", "f", &opt);
  const char* non_partial = any_representation_name(reach, "C2", "f", &opt);

  ASSERT_NE(partial, (void*)NULL);
  ASSERT_NE(non_partial, (void*)NULL);

  // Same signature, distinct mangle: the whole point of the encoding.
  ASSERT_STRNE(partial, non_partial);

  // The partial method carries the marker; the non-partial one does not.
  ASSERT_TRUE(ends_with(partial, "_p"));
  ASSERT_FALSE(ends_with(non_partial, "_p"));
}

// A bare method whose result is None returns void, and None has the same result
// mangle as (U64 | None). The void one has no marker, because the runtime calls
// Main_runtime_override_defaults_oo by that symbol.
TEST_F(ReachTest, BareVoidAndBareValueMangleDistinctly)
{
  const char* src =
    "class C1\n"
    "  fun @f(): (U64 | None) => None\n"

    "class C2\n"
    "  fun @f(): None => None\n"

    "class C3\n"
    "  fun f(): (U64 | None) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C1.f()\n"
    "    C2.f()\n"
    "    C3.f()";

  TEST_COMPILE(src, "reach");

  reach_t* reach = compile->reach;

  EXPECT_STREQ("f_o_v", any_representation_name(reach, "C1", "f", &opt));
  EXPECT_STREQ("f_o", any_representation_name(reach, "C2", "f", &opt));

  const char* ordinary = any_representation_name(reach, "C3", "f", &opt);
  ASSERT_NE(ordinary, (void*)NULL);
  EXPECT_FALSE(ends_with(ordinary, "_v"));
}

// An unmarked representation name must not end in 'p' or 'v', or it could equal
// a marked one. A non-internal method's ends in its result type's mangle, so
// each numeric type, Bool and an object type must have the character listed
// here.
// See the collision-free note in make_mangled_name.
TEST_F(ReachTest, UnmarkedMangleNeverEndsInMarker)
{
  const char* src =
    "primitive R\n"
    "  fun i8(): I8 => 0\n"
    "  fun i16(): I16 => 0\n"
    "  fun i32(): I32 => 0\n"
    "  fun i64(): I64 => 0\n"
    "  fun i128(): I128 => 0\n"
    "  fun ilong(): ILong => 0\n"
    "  fun isize(): ISize => 0\n"
    "  fun u8(): U8 => 0\n"
    "  fun u16(): U16 => 0\n"
    "  fun u32(): U32 => 0\n"
    "  fun u64(): U64 => 0\n"
    "  fun u128(): U128 => 0\n"
    "  fun ulong(): ULong => 0\n"
    "  fun usize(): USize => 0\n"
    "  fun f32(): F32 => 0\n"
    "  fun f64(): F64 => 0\n"
    "  fun bool(): Bool => true\n"
    "  fun obj(): R => R\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    R.i8() ; R.i16() ; R.i32() ; R.i64() ; R.i128()\n"
    "    R.ilong() ; R.isize()\n"
    "    R.u8() ; R.u16() ; R.u32() ; R.u64() ; R.u128()\n"
    "    R.ulong() ; R.usize()\n"
    "    R.f32() ; R.f64() ; R.bool() ; R.obj()";

  TEST_COMPILE(src, "reach");

  reach_t* reach = compile->reach;

  struct { const char* method; char terminal; } cases[] = {
    {"i8", 'c'}, {"i16", 's'}, {"i32", 'i'}, {"i64", 'w'}, {"i128", 'q'},
    {"ilong", 'l'}, {"isize", 'z'},
    {"u8", 'C'}, {"u16", 'S'}, {"u32", 'I'}, {"u64", 'W'}, {"u128", 'Q'},
    {"ulong", 'L'}, {"usize", 'Z'},
    {"f32", 'f'}, {"f64", 'd'},
    {"bool", 'b'}, {"obj", 'o'}
  };

  for(size_t i = 0; i < (sizeof(cases) / sizeof(cases[0])); i++)
  {
    const char* mangled = any_representation_name(reach, "R",
      cases[i].method, &opt);
    ASSERT_NE(mangled, (void*)NULL) << "method " << cases[i].method;

    size_t len = strlen(mangled);
    ASSERT_GT(len, (size_t)0) << "method " << cases[i].method;

    char terminal = mangled[len - 1];

    // Pins the documented type-mangle character...
    EXPECT_EQ(terminal, cases[i].terminal)
      << "method " << cases[i].method << " mangled as " << mangled;

    // ...which, in particular, is never a marker character.
    EXPECT_NE(terminal, 'p')
      << "method " << cases[i].method << " mangled as " << mangled;
    EXPECT_NE(terminal, 'v')
      << "method " << cases[i].method << " mangled as " << mangled;
  }
}

// No reached type's mangle may end in 'p' or 'v', because an unmarked method's
// representation name ends in its result type's mangle. See primitive_mangles
// in reach.c. The tuple result forces a reached tuple type, whose mangle is
// built from its elements' mangles.
TEST_F(ReachTest, NoReachedTypeMangleEndsInMarker)
{
  const char* src =
    "primitive R\n"
    "  fun pair(): (I8, R) => (0, R)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    R.pair()";

  TEST_COMPILE(src, "reach");

  reach_t* reach = compile->reach;

  // A tuple type must actually be reached, else the recursive-mangle path this
  // test exists to cover wouldn't be exercised.
  bool saw_tuple = false;

  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;
  while((t = reach_types_next(&reach->types, &i)) != NULL)
  {
    ASSERT_NE(t->mangle, (void*)NULL) << "type " << t->name;

    size_t len = strlen(t->mangle);

    if(len > 0)
    {
      EXPECT_NE(t->mangle[len - 1], 'p')
        << "type " << t->name << " mangled as " << t->mangle;
      EXPECT_NE(t->mangle[len - 1], 'v')
        << "type " << t->name << " mangled as " << t->mangle;
    }

    if(t->underlying == TK_TUPLETYPE)
      saw_tuple = true;
  }

  ASSERT_TRUE(saw_tuple);
}

// make_mangled_name notes that 'p' can appear EARLIER in a mangle without
// breaking the marker: trace_kind_append emits 'p' for a primitive parameter
// (constructors and behaviors carry trace-kind characters), always just before
// that parameter's own type mangle and never as the final character. Only the
// terminal character decides partiality, so an interior 'p' is harmless. This
// exercises that rule: a constructor with a primitive parameter mangles with an
// interior 'p', yet the non-partial one does not end in 'p' (so it can't
// collide with a partial mangle) and the partial one is still kept distinct by
// the trailing marker.
TEST_F(ReachTest, InteriorTraceKindMarkerDoesNotCollide)
{
  const char* src =
    "class C\n"
    "  new safe(x: U8) => None\n"
    "  new risky(x: U8) ? => error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.safe(0)\n"
    "    try C.risky(0)? end";

  TEST_COMPILE(src, "reach");

  reach_t* reach = compile->reach;

  const char* non_partial = any_representation_name(reach, "C", "safe", &opt);
  const char* partial = any_representation_name(reach, "C", "risky", &opt);

  ASSERT_NE(non_partial, (void*)NULL);
  ASSERT_NE(partial, (void*)NULL);

  // trace_kind emitted 'p' for the U8 parameter, sitting before the terminal
  // character (the method names and the U8/result mangles contain no 'p', so
  // this 'p' can only be the trace-kind character).
  const char* np_p = strchr(non_partial, 'p');
  ASSERT_NE(np_p, (void*)NULL);
  ASSERT_LT(np_p, non_partial + (strlen(non_partial) - 1));

  ASSERT_NE(strchr(partial, 'p'), (void*)NULL);

  // The non-partial mangle carries an interior 'p' yet does not end in 'p', so
  // it can never collide with a partial mangle...
  ASSERT_FALSE(ends_with(non_partial, "_p"));

  // ...while the partial one is still marked, despite also carrying the
  // interior trace-kind 'p'.
  ASSERT_TRUE(ends_with(partial, "_p"));
}

// GrowBare's type argument grows each time that its method is compared with
// LoopI's, so whether it's a subtype of LoopI has no answer.
static const char* undecided_types =
  "class W[X]\n"
  "interface LoopI\n"
  "  fun f(): LoopI\n"
  "class GrowBare[X]\n"
  "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
  "class Loop\n"
  "  fun f(): LoopI => Loop\n"
  "class C[X]\n";

TEST_F(ReachTest, SubtypeCheckThatTakesTooManyStepsIsAnError)
{
  // The types only change places, so the check ends, but only after it goes
  // deeper than the limit. Without the iftype guard, there's an answer.
  for(bool guarded : {true, false})
  {
    SCOPED_TRACE(guarded);
    TearDown();
    SetUp();
    std::string guard = guarded ? TWO_GUARD_IN_INTERFACE : "";
    std::string guard_body = guarded ? TWO_GUARD_IN_CLASS : "";
    std::string src = std::string(TWO_GUARD_TYPE) +
      "interface I[A, B, C, D, E]\n"
      "  fun swap(): I[B, A, C, D, E]\n"
      "  fun turn(): I[B, C, D, E, A]\n" + guard +
      "class Cx[A, B, C]\n"
      "  fun swap(): Cx[B, A, C] => Cx[B, A, C]\n"
      "  fun turn(): Cx[B, C, A] => Cx[B, C, A]\n" + guard_body +
      "class Other\n"
      "  fun swap(): Other => Other\n"
      "  fun turn(): Other => Other\n" + guard_body +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c: Any ref = Cx[U8, U16, U32]\n"
      "    let i: I[U8, U16, U32, U64, String] = Other\n";

    const char* errs[] = {"cannot decide whether Cx[U8 val, U16 val, U32 val] "
      "is a subtype of I[U8 val, U16 val, U32 val, U64 val, String val]", NULL};

    if(guarded)
    {
      DO(test_expected_errors(src.c_str(), "reach", errs));
    } else {
      TEST_COMPILE(src.c_str(), "reach");
      DO(expect_class_subtype("i", "Cx"));
    }
  }
}

TEST_F(ReachTest, SubtypeCheckHasTheSameAnswerInAnyOrder)
{
  // Builder[No, ...] goes through 2,048 types, and that takes more checks than
  // SUBTYPE_LONG_RUN_CHECKS. So there's no answer with an iftype guard, and a
  // finite check has one without it. Half of them are also in the check of
  // Builder[Yes, No, ...], and it doesn't matter whether the program uses that
  // one first.
  const size_t count = 11;
  std::string params;
  std::string all_no;
  std::string one_yes;

  for(size_t i = 0; i < count; i++)
  {
    std::string comma = (i == 0) ? "" : ", ";
    params += comma + "T" + std::to_string(i);
    all_no += comma + "No";
    one_yes += comma + ((i == 0) ? "Yes" : "No");
  }

  std::string step = std::string(TWO_GUARD_TYPE) + "interface Step\n";
  std::string builder = "class Builder[" + params + "]\n";

  for(size_t i = 0; i < count; i++)
  {
    std::string name = "  fun set" + std::to_string(i) + "(): ";
    std::string type = "Builder[";

    for(size_t j = 0; j < count; j++)
      type += std::string((j == 0) ? "" : ", ") +
        ((i == j) ? "Yes" : ("T" + std::to_string(j)));

    type += "]";
    step += name + "Step\n";
    builder += name + type + " => " + type + "\n";
  }

  std::string yes_first = "    let a: Any ref = Builder[" + one_yes + "]\n";
  std::string no_first = "    let b: Any ref = Builder[" + all_no + "]\n";
  std::string start = "class Other is Step\n";
  const char* guard = TWO_GUARD_IN_INTERFACE;
  const char* guard_body = TWO_GUARD_IN_CLASS;

  for(size_t i = 0; i < count; i++)
    start += "  fun set" + std::to_string(i) + "(): Step => Other\n";

  std::string types = "primitive Yes\nprimitive No\n" + step;
  std::string main = "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: Step = Other\n";

  const char* errs[] = {"cannot decide whether Builder[No val, No val, No val, "
    "No val, No val, No val, No val, No val, No val, No val, No val] is a "
    "subtype of Step", NULL};

  for(const std::string& body : {yes_first + no_first, no_first + yes_first})
  {
    TearDown();
    SetUp();
    std::string src = types + guard + builder + guard_body + start +
      guard_body + main + body;
    SCOPED_TRACE(src);
    DO(test_expected_errors(src.c_str(), "reach", errs));

    TearDown();
    SetUp();
    src = types + builder + start + main + body;
    TEST_COMPILE(src.c_str(), "reach");
  }
}

TEST_F(ReachTest, UndecidedSubtypeOfTwoUsedTypesIsAnError)
{
  struct use_t
  {
    const char* what;
    const char* decls;
    const char* body;
    const char* super;
  };

  static const use_t uses[] =
  {
    { "local", "", "    let l: LoopI = Loop\n", "LoopI" },
    { "tuple element", "", "    let l: (LoopI, U8) = (Loop, 1)\n", "LoopI" },
    { "tuple in a union", "", "    let l: ((LoopI, U8) | None) = None\n",
      "LoopI" },
    { "tuple in a tuple in a union", "",
      "    let l: ((U8, (U8, LoopI)) | None) = None\n", "LoopI" },
    { "alias of a tuple in a union", "type LoopAndU8 is (LoopI, U8)\n",
      "    let l: (LoopAndU8 | None) = None\n", "LoopI" },
    { "tuple in an alias of a union in a union",
      "type MaybeLoop is ((LoopI, U8) | None)\n",
      "    let l: (MaybeLoop | U8) = None\n", "LoopI" },
    { "field", "class H\n  let l: LoopI = Loop\n", "    H\n", "LoopI" },
    { "field of a field", "class H\n  let l: LoopI = Loop\n"
      "class H2\n  let h: H = H\n", "    H2\n", "LoopI" },
    { "parameter", "", "    m(None)\n"
      "  fun m(l: (LoopI | None)) => None\n", "(LoopI" },
    { "result", "", "    m()\n  fun m(): LoopI => Loop\n", "LoopI" },
    { "pattern", "", "    let a: Any ref = Loop\n"
      "    match a | let l: LoopI => None end\n", "LoopI" },
    { "parameter of a bare lambda", "",
      "    let l: @{(LoopI)} = @{(l: LoopI) => None}\n", "LoopI" },
    { "union", "", "    let l: (LoopI | None) = None\n", "(LoopI" },
    { NULL, NULL, NULL, NULL }
  };

  for(const use_t* use = uses; use->what != NULL; use++)
  {
    // The order in which reach finds the two types makes no difference.
    for(bool swap : {false, true})
    {
      SCOPED_TRACE(use->what);
      SCOPED_TRACE(swap);
      std::string grow = "    let g = GrowBare[U8]\n";
      std::string decls = std::string(undecided_types) + use->decls;
      std::string start = "actor Main\n  new create(env: Env) =>\n";
      std::string src = decls + start;

      // A body comes before the finalizer.
      if(swap)
        src += use->body + std::string("  fun _final() =>\n") + grow;
      else
        src += grow + use->body;

      TearDown();
      SetUp();
      std::string sub = "cannot decide whether GrowBare[U8 val] is a "
        "subtype of " + std::string(use->super);
      const char* errs[] = {sub.c_str(), NULL};
      DO(test_expected_errors(src.c_str(), "reach", errs));
    }
  }
}

TEST_F(ReachTest, SubtypeCheckThatDependsOnAnIftypeGuardIsAnError)
{
  // Whether Flip's first f applies to FlipI's A depends on whether Flip is a
  // FlipI.
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "class Other\n"
    "  fun f[A: Flip](): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let any: Any ref = Flip\n"
    "    let o: FlipI = Other\n"
    "    match any | let x: FlipI => None end\n";

  const char* errs[] = {"cannot decide whether Flip is a subtype of FlipI, and "
    "the program uses both", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

TEST_F(ReachTest, OnlyTheFirstUndecidedSubtypeByNameIsReported)
{
  for(bool swap : {false, true})
  {
    SCOPED_TRACE(swap);
    std::string a = "    let a: Any ref = GrowA[U8]\n";
    std::string b = "    let b: Any ref = GrowBare[U8]\n";
    std::string src = std::string(undecided_types) +
      "class GrowA[X]\n"
      "  fun f(): GrowA[W[X]] => GrowA[W[X]]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let l: LoopI = Loop\n" + (swap ? b + a : a + b);

    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide whether GrowA[U8 val] is a subtype of "
      "LoopI, and the program uses both", NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

TEST_F(ReachTest, UndecidedSubtypeForAnEphemeralTypeArgumentIsAnError)
{
  const char* src =
    "class val Wrap[X: #any*]\n"
    "class W[X]\n"
    "interface LoopE[X: #any*]\n"
    "  fun f(): LoopE[X]\n"
    "  fun g(): (Wrap[X] | None)\n"
    "class Grow[A, X: #any*]\n"
    "  fun f(): Grow[W[A], X] => Grow[W[A], X]\n"
    "  fun g(): (Wrap[X] | None) => None\n"
    "class Loop[X: #any*]\n"
    "  fun f(): LoopE[X] => Loop[X]\n"
    "  fun g(): (Wrap[X] | None) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: LoopE[String iso^] = Loop[String iso^]\n"
    "    let g = Grow[U8, String iso^]\n";

  const char* errs[] = {"cannot decide whether Grow[U8 val, String iso^] is a "
    "subtype of LoopE[String iso^]", NULL};
  DO(test_expected_errors(src, "reach", errs));
}

static const char* undecided_guard_types =
  "interface HasG\n"
  "  fun box g(): Any val\n"
  "interface GivesG[X: Any val]\n"
  "  fun box g(): X\n"
  "interface GetsG\n"
  "  fun box get(): HasG val\n"
  "interface Lacks\n"
  "  fun box other(): U8\n"
  "class TagG\n"
  "  fun box g(): String tag => \"\"\n"
  "class Box[T: Any val]\n"
  "  let _t: T\n"
  "  new create(t: T) => _t = t\n"
  "  fun box get(): T => _t\n"
  "class val HG\n"
  "  new val create() => None\n"
  "  fun box g(): U8 => 1\n";

// The constraint of G, Target's guard, J1's guard, and the guard of a method
// that returns the wrong type for Target. The compiler can't tell whether any
// type satisfies both that last guard and Target's.
static const char* const undecided_guards[][4] =
{
  {"Any val", "GivesG[G] val", "HasG val", "TagG val"},
  {"HasG val", "Box[G] val", "GetsG val", "Box[Lacks val] val"},
  {"Any val", "Box[GivesG[G] val] val", "GetsG val", "Box[Lacks val] val"}
};

static std::string undecided_guard_method(const char* const* guards,
  const char* result, const char* guard, const char* body)
{
  return std::string("  fun box m[M: Any val, G: ") + guards[0] + "](): " +
    result + ((guard != NULL) ? (std::string(" iftype M <: ") + guard) : "") +
    body + "\n";
}

static std::string undecided_guard_program(const char* const* guards)
{
  return std::string(undecided_guard_types) +
    "interface Target\n" +
    undecided_guard_method(guards, "(U8 | String)", NULL, "") +
    undecided_guard_method(guards, "U8", guards[1], "") +
    "interface J1\n" +
    undecided_guard_method(guards, "(U8 | String)", NULL, "") +
    undecided_guard_method(guards, "U8", guards[2], "");
}

TEST_F(ReachTest, UndecidedGuardsOfTwoUsedTypesAreAnError)
{
  // Impl is a J1 and J1 is a Target, so the program can use an Impl as a
  // Target. If the compiler took Impl not to be a Target, the call would find
  // no method in Impl's descriptor.
  for(const char* const* guards : undecided_guards)
  {
    SCOPED_TRACE(guards[1]);
    std::string src = undecided_guard_program(guards) +
      "class val Impl\n"
      "  new val create() => None\n" +
      undecided_guard_method(guards, "(U8 | String)", NULL, " => 0") +
      undecided_guard_method(guards, "(U8 | String)", guards[3], " => 1") +
      undecided_guard_method(guards, "U8", guards[2], " => 7") +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: J1 val = Impl\n"
      "    let b: Target val = a\n"
      "    b.m[Box[HG] val, HG]()\n";

    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide whether Impl is a subtype of Target, "
      "and the program uses both", NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

TEST_F(ReachTest, UndecidedGuardsInAnIftypeGuardAreAnError)
{
  // J1 and J2 are subtypes of each other, so Get[J2] is a Get[J1]. If J2
  // weren't a Target, C could be a Get[J2] and give a String where Get[J1]
  // gives a U8.
  for(const char* const* guards : undecided_guards)
  {
    SCOPED_TRACE(guards[1]);
    std::string src = undecided_guard_program(guards) +
      "interface J2\n" +
      undecided_guard_method(guards, "(U8 | String)", NULL, "") +
      undecided_guard_method(guards, "(U8 | String)", guards[3], "") +
      undecided_guard_method(guards, "U8", guards[2], "") +
      "interface Get[X: Any val]\n"
      "  fun box h(): (U8 | String)\n"
      "  fun box h(): U8 iftype X <: Target val\n"
      "class C\n"
      "  fun box h(): (U8 | String) => \"text\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: Get[J2 val] val = recover val C end\n"
      "    let b: Get[J1 val] val = a\n";

    TearDown();
    SetUp();
    const char* errs[] = {"right side must be a subtype of left side", NULL};
    const char* frame0[] = {
      "C val^ is not a subtype of Get[J2 val] val^: cannot decide iftype "
        "specialization guard for method 'h'",
      NULL
    };
    const char** frames[] = {frame0, NULL};
    DO(test_expected_error_frames(src.c_str(), "reach", errs, frames));
  }
}

TEST_F(ReachTest, UndecidedInheritedGuardIsAnError)
{
  for(const char* const* guards : undecided_guards)
  {
    SCOPED_TRACE(guards[1]);
    std::string src = undecided_guard_program(guards) +
      "interface J2\n" +
      undecided_guard_method(guards, "(U8 | String)", NULL, "") +
      undecided_guard_method(guards, "(U8 | String)", guards[3], "") +
      undecided_guard_method(guards, "U8", guards[2], "") +
      "trait val GetT[X: Any val]\n"
      "  fun box h(): (U8 | String)\n"
      "  fun box h(): U8 iftype X <: Target val\n"
      "class val C is GetT[J2 val]\n"
      "  fun box h(): (U8 | String) => \"text\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: GetT[J1 val] = C\n";

    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide iftype specialization guard for "
      "inherited method 'h'", NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

// Each Impl is a J and each J is a Target. Impl is a Target too, because there
// are no type arguments for which its method doesn't override Target's. That
// follows from the constraints of the type parameters.
static const char* const impls_decided_by_constraints[][2] =
{
  // X is a U8, because it fits M.
  {
    "interface val Target\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): Any val\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): U8 iftype N <: U8\n"
    "interface val J\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): Any val\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): U8 iftype M <: U8 and N <: "
      "U8\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): U8 iftype N <: U8\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): Any val => x\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): X iftype M <: U8 => x\n"
    "  fun f[M: Any val, X: M, N: Any val](x: X): U8 iftype N <: U8 => 1\n",
    "Target"
  },
  // The constraint of Target's G comes from the type argument.
  {
    "interface val HasG\n"
    "  fun box g(): Any val\n"
    "class val TagG\n"
    "  new val create() => None\n"
    "class val HG\n"
    "  new val create() => None\n"
    "  fun box g(): U8 => 1\n"
    "interface val J\n"
    "  fun box m[M: Any val, G: HasG](): (U8 | String)\n"
    "  fun box m[M: Any val, G: HasG](): U8 iftype M <: HasG\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "  fun box m[M: Any val, G: HasG](): (U8 | String) => 0\n"
    "  fun box m[M: Any val, G: HasG](): (U8 | String) iftype M <: TagG => 1\n"
    "  fun box m[M: Any val, G: HasG](): U8 iftype M <: HasG => 7\n"
    "interface val Target[X: Any val]\n"
    "  fun box m[M: Any val, G: X](): (U8 | String)\n"
    "  fun box m[M: Any val, G: X](): U8 iftype M <: G\n",
    "Target[HasG]"
  },
  // X would be a D and an E.
  {
    "class val D\n"
    "  new val create() => None\n"
    "class val E\n"
    "  new val create() => None\n"
    "interface val Target\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): (U8 | String)\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): U8 iftype M <: D or M <: "
      "E\n"
    "interface val J\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): (U8 | String)\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): U8 iftype M <: D\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): U8 iftype M <: E\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): (U8 | String) => "
      "\"default\"\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): U8 iftype M <: E => 8\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): String iftype N <: E and "
      "X <: E => \"e\"\n"
    "  fun f[M: Any val, N: Any val, X: (M & N)](): U8 iftype M <: D => 7\n",
    "Target"
  }
};

TEST_F(ReachTest, SubtypeThatDependsOnConstraintsIsDecided)
{
  for(const char* const* program : impls_decided_by_constraints)
  {
    SCOPED_TRACE(program[0]);
    std::string src = std::string(program[0]) +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: J = Impl\n"
      "    let b: " + program[1] + " = a\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "reach"));
  }
}

TEST_F(ReachTest, UndecidedSubtypeWithoutAConflictingCallIsAnError)
{
  // If the compiler took Impl not to be a Target, a call through b would crash.
  for(const char* const* guards : undecided_guards)
  {
    SCOPED_TRACE(guards[1]);
    std::string src = undecided_guard_program(guards) +
      "class val Impl\n"
      "  new val create() => None\n" +
      undecided_guard_method(guards, "(U8 | String)", NULL, " => 0") +
      undecided_guard_method(guards, "(U8 | String)", guards[3], " => 1") +
      undecided_guard_method(guards, "U8", guards[2], " => 7") +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: J1 val = Impl\n"
      "    let b: Target val = a\n";

    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide whether Impl is a subtype of Target",
      NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

// Each C is a subtype of the type next to it: the methods that don't seem to
// fit are never chosen for the same types, or they do fit for the types that
// satisfy both guards. The compiler doesn't show that.
static const char* const undecided_subtypes[][2] =
{
  // X would be a D and an E.
  {
    "class val D\n"
    "class val E\n"
    "interface val T\n"
    "  fun f[M: Any val, X: (M & E val)](): (U8 | String)\n"
    "  fun f[M: Any val, X: (M & E val)](): U8 iftype M <: D\n"
    "primitive C\n"
    "  fun f[M: Any val, X: (M & E val)](): (U8 | String) => 0\n",
    "T"
  },
  // The same with a second type parameter.
  {
    "trait val I\n"
    "class val D is I\n"
    "class val E is I\n"
    "interface val T\n"
    "  fun f[M: Any val, N: Any val, X: (M & E val)](): U8 iftype M <: D and "
      "N <: Array[D] val\n"
    "  fun f[M: Any val, N: Any val, X: (M & E val)](): (U8 | String)\n"
    "primitive C\n"
    "  fun f[M: Any val, N: Any val, X: (M & E val)](): String\n"
    "    iftype M <: D and N <: Array[M] val\n"
    "  =>\n"
    "    \"s\"\n"
    "  fun f[M: Any val, N: Any val, X: (M & E val)](): U8 iftype N <: "
      "Array[D] val => 1\n"
    "  fun f[M: Any val, N: Any val, X: (M & E val)](): (U8 | String) => 0\n",
    "T"
  },
  // Whether nothing can call f depends on whether a Text is a Compared. That
  // depends on itself.
  {
    "interface Compared\n"
    "  fun max[A: (Text ref & Compared ref)](): None\n"
    "interface Named\n"
    "  fun name(): U8\n"
    "class Text\n"
    "  fun max[A: Named ref](): None => None\n"
    "interface val T\n"
    "  fun f[A: (Text ref & Compared ref)](): None\n"
    "primitive C\n"
    "  fun f[A: (Text ref & Compared ref)](): U8 => 0\n",
    "T"
  },
  // No type is a K and a Tr[X] if X is a K.
  {
    "trait val Tr[X]\n"
    "class val K is Tr[U8]\n"
    "interface val T\n"
    "  fun f[X: (K & Tr[X] val), M: Any val](): (U8 | String)\n"
    "  fun f[X: (K & Tr[X] val), M: Any val](): U8 iftype M <: U8\n"
    "primitive C\n"
    "  fun f[X: (K & Tr[X] val), M: Any val](): (U8 | String) => 0\n",
    "T"
  },
  // C's guards have the types of T's guard for each capability of `this`.
  {
    "class Foo\n"
    "interface T\n"
    "  fun f[A: Any ref](): (U8 | String)\n"
    "  fun f[A: Any ref](): U8 iftype A <: Array[this->Foo]\n"
    "primitive C\n"
    "  fun f[A: Any ref](): (U8 | String) => 0\n"
    "  fun f[A: Any ref](): U8 iftype A <: Array[Foo ref] => 1\n"
    "  fun f[A: Any ref](): U8 iftype A <: Array[Foo val] => 2\n"
    "  fun f[A: Any ref](): U8 iftype A <: Array[Foo box] => 3\n",
    "T"
  },
  // Only a struct fits, and a struct can't be a type argument.
  {
    "struct S\n"
    "interface val T\n"
    "  fun f[A](): (U8 | String)\n"
    "  fun f[A](): U8 iftype A <: S ref\n"
    "primitive C\n"
    "  fun f[A](): (U8 | String) => 0\n",
    "T"
  },
  // Only a bare type fits, and it can't be a type argument.
  {
    "interface val T\n"
    "  fun f[A, M: Any val](): (U8 | String)\n"
    "  fun f[A, M: Any val](): U8 iftype A <: @{(M): U8} val and M <: U8\n"
    "primitive C\n"
    "  fun f[A, M: Any val](): (U8 | String) => 0\n",
    "T"
  },
  // Only a struct fits the constraint of A.
  {
    "struct S\n"
    "interface val T\n"
    "  fun f[A: S, M: Any val](): (U8 | String)\n"
    "  fun f[A: S, M: Any val](): U8 iftype M <: U8\n"
    "primitive C\n"
    "  fun f[A: S, M: Any val](): (U8 | String) => 0\n",
    "T"
  },
  // Only a bare type fits the constraint of A.
  {
    "interface val T\n"
    "  fun f[A: @{(): U8} val, M: Any val](): (U8 | String)\n"
    "  fun f[A: @{(): U8} val, M: Any val](): U8 iftype M <: U8\n"
    "primitive C\n"
    "  fun f[A: @{(): U8} val, M: Any val](): (U8 | String) => 0\n",
    "T"
  },
  // The compiler can't tell whether an Array[J2 val] fits C's guard.
  {
    "interface HasG\n"
    "  fun box g(): Any val\n"
    "interface GivesG[X: Any val]\n"
    "  fun box g(): X\n"
    "class TagG\n"
    "  fun box g(): String tag => \"\"\n"
    "interface Target\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
    "interface J2\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "interface val T\n"
    "  fun f[B: J2 val, A: Array[B] val, N: Any val](): (U8 | String)\n"
    "  fun f[B: J2 val, A: Array[B] val, N: Any val](): U8 iftype N <: U8\n"
    "primitive C\n"
    "  fun f[B: J2 val, A: Array[B] val, N: Any val](): U8 iftype A <: "
      "Array[Target val] val => 1\n"
    "  fun f[B: J2 val, A: Array[B] val, N: Any val](): (U8 | String) => "
      "\"no\"\n",
    "T"
  },
  // N is a Named val, because Array[N] is an Array[Named val].
  {
    "interface Named\n"
    "  fun name(): U8\n"
    "class val Dog\n"
    "  new val create() => None\n"
    "  fun name(): U8 => 1\n"
    "interface T\n"
    "  fun m[M: Any val, N: Named val](a: M, b: N): Any val\n"
    "  fun m[M: Any val, N: Named val](a: M, b: N): N\n"
    "    iftype M <: Array[N] val and M <: Array[Named val] val\n"
    "primitive C\n"
    "  fun m[M: Any val, N: Named val](a: M, b: N): Any val => a\n"
    "  fun m[M: Any val, N: Named val](a: M, b: N): Named val\n"
    "    iftype M <: Array[N] val and M <: Array[Named val] val => Dog\n",
    "T"
  },
  // C's method without a guard is never chosen, because each M fits the union.
  {
    "interface I\n"
    "  fun i(): U8\n"
    "interface T\n"
    "  fun m[M: (I #read | None), N: Any val](): (U8 | String)\n"
    "  fun m[M: (I #read | None), N: Any val](): U8 iftype N <: U8\n"
    "primitive C\n"
    "  fun m[M: (I #read | None), N: Any val](): (U8 | String) => 0\n"
    "  fun m[M: (I #read | None), N: Any val](): U8 iftype M <: (I ref | I "
      "val | I box | None) => 1\n",
    "T"
  },
  // The compiler can't tell whether a J2 satisfies C's first guard.
  {
    "interface HasG\n"
    "  fun box g(): Any val\n"
    "interface GivesG[X: Any val]\n"
    "  fun box g(): X\n"
    "class TagG\n"
    "  fun box g(): String tag => \"\"\n"
    "interface Target\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
    "interface J2\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "actor Other\n"
    "  be go() => None\n"
    "interface val T\n"
    "  fun f[A: J2 val, N: Any val](): (U8 | String)\n"
    "  fun f[A: J2 val, N: Any val](): U8 iftype N <: U8\n"
    "primitive C\n"
    "  fun f[A: J2 val, N: Any val](): U8 iftype A <: Target val => 1\n"
    "  fun f[A: J2 val, N: Any val](): (U8 | String) => \"no\"\n",
    "T"
  }
};

TEST_F(ReachTest, UndecidedIftypeConditionWithoutAConflictingCallIsAnError)
{
  for(const char* const* program : undecided_subtypes)
  {
    SCOPED_TRACE(program[0]);
    std::string src = std::string(program[0]) +
      "primitive Q\n"
      "  fun g[Z: Any val](): U8 => iftype Z <: " + program[1] +
      " val then 1 else 2 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q.g[C val]()\n";

    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide whether C val is a subtype of T",
      NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

// A program that needs to know whether `sub` is a subtype of `super`.
static std::string subtype_question(const std::string& types, const char* sub,
  const char* super)
{
  return types +
    "primitive Q\n"
    "  fun g[Z: Any val](): U8 => iftype Z <: " + super +
    " then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.g[" + sub + "]()\n";
}

TEST_F(ReachTest, GuardWithAClassAndAnInterfaceItNeverFitsIsDecided)
{
  // C is a T[Dog val] if the method with the guard is never chosen. M is a Dog,
  // so that depends on whether a Sink[Dog] is a PutsAny.
  static const struct
  {
    const char* puts;
    bool never;
  } cases[] =
  {
    {"Named", true},
    {"Dog", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.puts);
    TearDown();
    SetUp();
    std::string src = std::string(
      "interface Named\n"
      "  fun name(): U8\n"
      "class val Dog\n"
      "  new val create() => None\n"
      "  fun name(): U8 => 1\n"
      "interface val PutsAny\n"
      "  fun box put(t: ") + c.puts + " val)\n"
      "class val Sink[X: Named val]\n"
      "  fun box put(t: X) => None\n"
      "interface val T[P: Named val]\n"
      "  fun f[M: P, N: Any val](): (U8 | String)\n"
      "  fun f[M: P, N: Any val](): U8 iftype N <: Sink[M] val and N <: "
        "PutsAny val\n"
      "primitive C\n"
      "  fun f[M: Dog val, N: Any val](): (U8 | String) => \"s\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: T[Dog val] = C\n";

    if(c.never)
    {
      DO(test_compile(src.c_str(), "reach"));
    } else {
      const char* errs[] = {"right side must be a subtype of left side", NULL};
      DO(test_expected_errors(src.c_str(), "reach", errs));
    }
  }
}

TEST_F(ReachTest, TypeParametersThatNameEachOtherHaveNoAnswer)
{
  // No type arguments for A and B are found, so there's no answer, and the
  // search doesn't put one into the other without end.
  const char* src =
    "interface val P[X: Any val, Y: Any val]\n"
    "  fun p(): (X | Y)\n"
    "interface val T\n"
    "  fun f[A: P[B, B], B: P[A, A], C: Any val, D: Any val, E: Any val,\n"
    "    F: Any val, G: Any val, H: Any val](): (U8 | String)\n"
    "  fun f[A: P[B, B], B: P[A, A], C: Any val, D: Any val, E: Any val,\n"
    "    F: Any val, G: Any val, H: Any val](): U8 iftype C <: U8\n"
    "primitive K\n"
    "  fun f[A: P[B, B], B: P[A, A], C: Any val, D: Any val, E: Any val,\n"
    "    F: Any val, G: Any val, H: Any val](): (U8 | String) => 0\n"
    "primitive Q\n"
    "  fun g[Z: Any val](): U8 => iftype Z <: T then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.g[K]()\n";

  const char* errs[] = {"cannot decide whether K val is a subtype of T val",
    NULL};
  DO(test_expected_errors(src, "reach", errs));
}

TEST_F(ReachTest, OrderOfMethodsMakesNoDifferenceForASearch)
{
  // The search for method a finds nothing and takes all the work that it can.
  // K's b definitely doesn't override T's.
  std::string tps;

  for(int n = 0; n < 6; n++)
    tps += "P" + std::to_string(n) + ": Any #any, ";

  std::string m = "  fun a[N: Any val, " + tps + "X: (K1 & Str val)](): ";
  std::string a = m + "(U8 | String)\n" + m + "U8 iftype N <: U8\n";
  std::string b =
    "  fun b[M: Any val](): (U8 | String)\n"
    "  fun b[M: Any val](): U8 iftype M <: U8\n";

  for(bool swap : {false, true})
  {
    SCOPED_TRACE(swap);
    std::string src =
      "interface val Str\n"
      "  fun str(): U8\n"
      "class val K1\n"
      "interface val T\n" + (swap ? b + a : a + b) +
      "primitive K\n" +
      m + "(U8 | String) => 0\n"
      "  fun b[M: Any val](): (U8 | String) => 0\n"
      "primitive Q\n"
      "  fun g[Z: Any val](): U8 => iftype Z <: T then 1 else 2 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Q.g[K]()\n";

    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "reach"));

    // The same for an intersection.
    std::string members =
      "interface val Ia\n" + m + "(U8 | String)\n"
      "interface val Ib\n"
      "  fun b[M: Any val](): (U8 | String)\n";
    size_t question = src.find("Q.g[K]");
    src.replace(question, 6, "Q.g[(Ia & Ib)]");
    src = members + src;
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "reach"));
  }
}

TEST_F(ReachTest, SearchLeavesOutVeryLargeTypeArguments)
{
  // The type argument for each X has the one for the next X four times. With one
  // more level, the type arguments would be too large to work with.
  std::string tps;
  std::string guard;
  const int count = 5;

  for(int n = 0; n < count; n++)
  {
    std::string next = "X" + std::to_string(n + 1);
    tps += "X" + std::to_string(n) + ": Any val, ";
    guard += "X" + std::to_string(n) + " <: P[" + next + ", " + next + ", " +
      next + ", " + next + "] and ";
  }

  std::string last = "X" + std::to_string(count);
  std::string m = "  fun f[" + tps + last + ": Any val](): ";
  std::string types =
    "class val P[A: Any val, B: Any val, C: Any val, D: Any val]\n"
    "interface val T\n" +
    m + "(U8 | String)\n" +
    m + "U8 iftype " + guard + last + " <: U8\n"
    "primitive K\n" +
    m + "(U8 | String) => 0\n";

  const char* errs[] = {"cannot decide whether K val is a subtype of T val",
    NULL};
  DO(test_expected_errors(subtype_question(types, "K", "T").c_str(), "reach",
    errs));
}

TEST_F(ReachTest, SearchGoesIntoAliasesWithoutAnEnd)
{
  // T isn't in the guard, so the type arguments inside Json are types to try
  // for it.
  std::string recursive =
    "type Json is (String | None | Array[Json] val)\n"
    "interface val E\n"
    "  fun f[T: Any val, S: Any val](): (U8 | String)\n"
    "  fun f[T: Any val, S: Any val](): U8 iftype S <: Json\n"
    "primitive K\n"
    "  fun f[T: Any val, S: Any val](): (U8 | String) => 0\n";

  DO(test_compile(subtype_question(recursive, "K", "E").c_str(), "reach"));

  // Each alias has the one before it twice.
  std::string doubling =
    "class val Box[X: Any val]\n"
    "type P0 is U8\n";

  for(int n = 1; n <= 30; n++)
  {
    std::string before = "P" + std::to_string(n - 1);
    doubling += "type P" + std::to_string(n) + " is Array[(" + before +
      " | Box[" + before + "] val)] val\n";
  }

  doubling +=
    "interface val E\n"
    "  fun f[T: Any val, S: Any val](): (U8 | String)\n"
    "  fun f[T: Any val, S: Any val](): U8 iftype S <: P30\n"
    "primitive K\n"
    "  fun f[T: Any val, S: Any val](): (U8 | String) => 0\n";

  TearDown();
  SetUp();
  DO(test_compile(subtype_question(doubling, "K", "E").c_str(), "reach"));
}

// The methods don't fit only where nothing can call them. So each C is a T.
TEST_F(ReachTest, SubtypeWithAMethodThatNothingCanCall)
{
  for(const char* program : {
    // No type is a K and a Tr[X].
    "class val K\n"
    "trait val Tr[X]\n"
    "interface val T\n"
    "  fun f[X: (K & Tr[X] val), M: Any val](): (U8 | String)\n"
    "  fun f[X: (K & Tr[X] val), M: Any val](): U8 iftype M <: U8\n"
    "primitive C\n"
    "  fun f[X: (K & Tr[X] val), M: Any val](): (U8 | String) => 0\n"})
  {
    SCOPED_TRACE(program);
    TearDown();
    SetUp();
    TEST_COMPILE(subtype_question(program, "C", "T").c_str(), "reach");
  }
}

TEST_F(ReachTest, SearchInAProvidesCheckHasALimit)
{
  // Each P has six capabilities, and no type fits X if N is a U8.
  std::string tps;

  for(int n = 0; n < 9; n++)
    tps += "P" + std::to_string(n) + ": Any #any, ";

  std::string m = "  fun f[N: Any val, " + tps + "X: (Array[N] val & "
    "Array[K1] val)](): ";
  std::string src =
    "interface val Str\n"
    "  fun str(): U8\n"
    "class val K1\n"
    "trait val T\n" +
    m + "(U8 | String)\n" +
    m + "U8 iftype N <: U8\n"
    "primitive K is T\n" +
    m + "(U8 | String) => 0\n" +
    m + "U8 iftype N <: U8 and N <: Str val => 1\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_expected_error_with_frame(src.c_str(), "reach",
    "type does not implement its provides list",
    "ponyc can't tell whether this method 'f' and the supertype's method below "
    "are ever chosen for the same types"));
}

TEST_F(ReachTest, SearchTriesTypesForUnnamedTypeParametersLast)
{
  // No type fits N in the first specialization, so K isn't a T because of the
  // second one. With each of the six capabilities for each A first, the search
  // for the first one would take all the work that it can.
  std::string tps;

  for(int n = 0; n < 8; n++)
    tps += "A" + std::to_string(n) + ": Any #any, ";

  std::string m = "  fun f[" + tps + "M: ";
  std::string types =
    "interface Named\n"
    "  fun name(): U8\n"
    "class val Dog\n"
    "  new val create() => None\n"
    "  fun name(): U8 => 1\n"
    "interface val PutsAny\n"
    "  fun box put(t: Named val)\n"
    "class val Sink[X: Named val]\n"
    "  fun box put(t: X) => None\n"
    "interface val T[P: Named val]\n" +
    m + "P, N: Any val](): (U8 | String)\n" +
    m + "P, N: Any val](): U8 iftype N <: Sink[M] val and N <: PutsAny val\n" +
    m + "P, N: Any val](): U8 iftype N <: U8\n"
    "primitive K\n" +
    m + "Dog val, N: Any val](): (U8 | String) => 0\n";

  DO(test_compile(subtype_question(types, "K", "T[Dog val]").c_str(),
    "reach"));
}

TEST_F(ReachTest, SearchTriesTypesForAConstraintOnANamedTypeParameterEarly)
{
  // X rules out D for M, and the second specialization holds for E.
  std::string tps;

  for(int n = 0; n < 8; n++)
    tps += "A" + std::to_string(n) + ": Any #any, ";

  std::string m = "  fun f[" + tps + "M: Any val, X: (M & E val)](): ";
  std::string types =
    "class val D\n"
    "class val E\n"
    "interface val T\n" +
    m + "(U8 | String)\n" +
    m + "U8 iftype M <: D\n" +
    m + "U8 iftype M <: E\n"
    "primitive K\n" +
    m + "(U8 | String) => 0\n";

  DO(test_compile(subtype_question(types, "K", "T").c_str(), "reach"));
}

TEST_F(ReachTest, SearchForTypeArgumentsHasALimit)
{
  // Each A fits K's guard with each of its six capabilities, so no type
  // arguments fail it.
  std::string tps;
  std::string all;
  std::string caps;

  for(int n = 0; n < 12; n++)
  {
    std::string a = "A" + std::to_string(n);
    tps += a + ": F #any, ";
    all += ((n > 0) ? ", " : "") + a;
    caps += (n > 0) ? ", " : "";
    caps += "(F val | F ref | F iso | F tag | F box | F trn)";
  }

  std::string m = "  fun f[" + tps + "M: Any val](): ";
  std::string types =
    "class F\n"
    "interface val T\n" +
    m + "(U8 | String)\n" +
    m + "U8 iftype M <: U8\n"
    "primitive K\n" +
    m + "(U8 | String) => 0\n" +
    m + "U8 iftype (" + all + ") <: (" + caps + ") => 1\n";

  const char* errs[] = {"cannot decide whether K val is a subtype of T val",
    NULL};
  DO(test_expected_errors(subtype_question(types, "K", "T").c_str(), "reach",
    errs));
}

// The compiler can't tell whether C0 is a subtype of J0.
static const char* undecided_base =
  "class val D\n"
  "class val E\n"
  "interface J0\n"
  "  fun box m[M: Any val, X: (M & E val)](): (U8 | String)\n"
  "  fun box m[M: Any val, X: (M & E val)](): U8 iftype M <: D val\n"
  "class C0\n"
  "  fun box m[M: Any val, X: (M & E val)](): (U8 | String) => 0\n";

TEST_F(ReachTest, UndecidedChainOfInterfacesTakesLittleWork)
{
  // The guard of each m names the interface and the class one level below.
  // Twice as many levels take less than four times the work.
  size_t work[2];

  for(int i = 0; i < 2; i++)
  {
    int levels = 6 * (i + 1);
    std::string types = undecided_base;

    for(int n = 1; n <= levels; n++)
    {
      std::string to = std::to_string(n);
      std::string from = std::to_string(n - 1);
      std::string m = "  fun box m[M: J" + from + " val](): ";
      std::string guard = " iftype M <: C" + from + " val";
      types += "interface J" + to + "\n" +
        m + "(U8 | String)\n" +
        m + "U8" + guard + "\n" +
        "class C" + to + "\n" +
        m + "(U8 | String) => 0\n" +
        m + "(U8 | String)" + guard + " => 0\n";
    }

    std::string last = std::to_string(levels);
    std::string src = subtype_question(types, ("C" + last + " val").c_str(),
      ("J" + last + " val").c_str());
    TearDown();
    SetUp();
    subtype_count_work(true);
    size_t before = subtype_work_count();
    const char* errs[] = {"cannot decide whether C", NULL};
    test_expected_errors(src.c_str(), "reach", errs);
    work[i] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());
  }

  ASSERT_LT(work[1], work[0] * 4);
}

TEST_F(ReachTest, NoAnswerInOnePlaceIsNotReusedInAnother)
{
  const char* programs[] =
  {
    // The search for a takes all the work that it can, so it has no answer for
    // C2 and Inner. The search for b has one.
    "interface val Str\n"
    "  fun str(): U8\n"
    "class val K1\n"
    "class val C2\n"
    "  fun m[M: Any val](): (U8 | String) => 0\n"
    "interface val Inner\n"
    "  fun m[M: Any val](): (U8 | String)\n"
    "  fun m[M: Any val](): U8 iftype M <: U8\n"
    "interface val T\n"
    "  fun a[N: Any val, A: Any val, P0: Any #any, P1: Any #any, P2: Any "
      "#any, P3: Any #any, P4: Any #any, P5: Any #any, P6: Any #any, P7: Any "
      "#any, X: (K1 & Str val)](): (U8 | String)\n"
    "  fun a[N: Any val, A: Any val, P0: Any #any, P1: Any #any, P2: Any "
      "#any, P3: Any #any, P4: Any #any, P5: Any #any, P6: Any #any, P7: Any "
      "#any, X: (K1 & Str val)](): U8 iftype N <: U8\n"
    "  fun a[N: Any val, A: Any val, P0: Any #any, P1: Any #any, P2: Any "
      "#any, P3: Any #any, P4: Any #any, P5: Any #any, P6: Any #any, P7: Any "
      "#any, X: (K1 & Str val)](): U8 iftype A <: C2\n"
    "  fun b[A: Any val](): (U8 | String)\n"
    "  fun b[A: Any val](): U8 iftype A <: C2\n"
    "primitive K\n"
    "  fun a[N: Any val, A: Any val, P0: Any #any, P1: Any #any, P2: Any "
      "#any, P3: Any #any, P4: Any #any, P5: Any #any, P6: Any #any, P7: Any "
      "#any, X: (K1 & Str val)](): U8 iftype A <: Inner => 1\n"
    "  fun a[N: Any val, A: Any val, P0: Any #any, P1: Any #any, P2: Any "
      "#any, P3: Any #any, P4: Any #any, P5: Any #any, P6: Any #any, P7: Any "
      "#any, X: (K1 & Str val)](): (U8 | String) => 0\n"
    "  fun b[A: Any val](): U8 iftype A <: Inner => 1\n"
    "  fun b[A: Any val](): (U8 | String) => 0\n"
    "primitive Q\n"
    "  fun g[Z: Any val](): U8 => iftype Z <: T then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.g[K]()\n",

    // While X is compared with Y, U and V have no answer, because the answer
    // for u1 depends on X and Y, and u2 definitely doesn't fit.
    "class val D\n"
    "class val E\n"
    "class val U\n"
    "  fun u1(): X => X\n"
    "  fun u2(): String => \"\"\n"
    "interface val V\n"
    "  fun u1(): Y\n"
    "  fun u2(): U8\n"
    "class val X\n"
    "  new val create() => None\n"
    "  fun p1[M: Any val, Z: (M & E val)](): (U8 | String) => 0\n"
    "  fun p2(): U => U\n"
    "interface val Y\n"
    "  fun p1[M: Any val, Z: (M & E val)](): (U8 | String)\n"
    "  fun p1[M: Any val, Z: (M & E val)](): U8 iftype M <: D val\n"
    "  fun p2(): V\n"
    "interface val T\n"
    "  fun a[A: Any val](): (U8 | String)\n"
    "  fun a[A: Any val](): U8 iftype A <: V\n"
    "  fun b[B: Any val](): (Y | None)\n"
    "  fun b[B: Any val](): Y iftype B <: U8\n"
    "primitive K\n"
    "  fun a[A: Any val](): U8 iftype A <: U => 0\n"
    "  fun a[A: Any val](): U8 => 0\n"
    "  fun b[B: Any val](): (X | None) => None\n"
    "  fun b[B: Any val](): X iftype B <: U8 => X\n"
    "primitive Q\n"
    "  fun g[Z: Any val](): U8 => iftype Z <: T then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.g[K]()\n",

    // The limit starts again for the second member of the union.
    "interface val Str\n"
    "  fun str(): U8\n"
    "class val K1\n"
    "interface val TA\n"
    "  fun a[N: Any val, P0: Any #any, P1: Any #any, P2: Any #any, P3: Any "
      "#any, P4: Any #any, P5: Any #any, X: (K1 & Str val)](): (U8 | String)\n"
    "  fun a[N: Any val, P0: Any #any, P1: Any #any, P2: Any #any, P3: Any "
      "#any, P4: Any #any, P5: Any #any, X: (K1 & Str val)](): U8 iftype N "
      "<: U8\n"
    "  fun c(): U8\n"
    "interface val TB\n"
    "  fun b[M: Any val](): (U8 | String)\n"
    "  fun b[M: Any val](): U8 iftype M <: U8\n"
    "interface val HasA\n"
    "  fun a[N: Any val, P0: Any #any, P1: Any #any, P2: Any #any, P3: Any "
      "#any, P4: Any #any, P5: Any #any, X: (K1 & Str val)](): (U8 | String)\n"
    "  fun c(): String\n"
    "interface val HasB\n"
    "  fun b[M: Any val](): (U8 | String)\n"
    "primitive Q\n"
    "  fun g[Z: Any val](): U8 => iftype Z <: (TA | TB) then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Q.g[(HasA & HasB)]()\n"
  };

  for(const char* src : programs)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "reach"));
  }
}

TEST_F(ReachTest, OneMethodThatFailsDecidesASubtypeCheck)
{
  // f has no answer, but g definitely doesn't fit.
  std::string types = std::string(undecided_base) +
    "interface val T\n"
    "  fun box m[M: Any val, X: (M & E val)](): (U8 | String)\n"
    "  fun box m[M: Any val, X: (M & E val)](): U8 iftype M <: D val\n"
    "  fun g(): U8\n"
    "primitive K\n"
    "  fun box m[M: Any val, X: (M & E val)](): (U8 | String) => 0\n"
    "  fun g(): String => \"\"\n"
    "interface val P1\n"
    "  fun box m[M: Any val, X: (M & E val)](): (U8 | String)\n"
    "interface val P2\n"
    "  fun g(): String\n";

  for(const char* sub : {"K", "(P1 & P2)"})
  {
    SCOPED_TRACE(sub);
    TearDown();
    SetUp();
    DO(test_compile(subtype_question(types, sub, "T").c_str(), "reach"));
  }
}

// The type argument of each of the two interfaces grows each time that one is
// compared with the other, so whether they're the same type has no answer.
static const char* undecided_identity_types =
  "class W[X]\n"
  "interface M1[X]\n"
  "  fun f(): M1[W[X]]\n"
  "interface M2[X]\n"
  "  fun f(): M2[W[X]]\n";

TEST_F(ReachTest, UndecidedIdentityOfTwoUsedTypesIsAnError)
{
  for(const char* kind : {"class", "actor", "struct", "primitive"})
  {
    for(bool swap : {false, true})
    {
      SCOPED_TRACE(kind);
      SCOPED_TRACE(swap);
      std::string a = "    let a = K[M1[U8]]\n";
      std::string b = "    let b = K[M2[U8]]\n";
      std::string src = std::string(undecided_identity_types) + kind +
        " K[X]\n" + ((strcmp(kind, "primitive") == 0) ? "" :
        "  new create() => None\n") +
        "actor Main\n"
        "  new create(env: Env) =>\n" + (swap ? b + a : a + b);

      TearDown();
      SetUp();
      const char* errs[] = {"cannot decide whether K[M1[U8 val] ref] and "
        "K[M2[U8 val] ref] are the same type, and the program uses both", NULL};
      DO(test_expected_errors(src.c_str(), "reach", errs));
      size_t first_let_line = (strcmp(kind, "primitive") == 0) ? 9u : 10u;
      size_t err_line = first_let_line + (swap ? 1u : 0u);
      size_t info_line = first_let_line + (swap ? 0u : 1u);
      DO(check_error_line(0, err_line));
      errormsg_t* frame = nth_error(0)->frame;
      ASSERT_NE((errormsg_t*)NULL, frame);
      EXPECT_EQ(info_line, frame->line);
      EXPECT_NE(nullptr,
        strstr(frame->msg,
          "K[M2[U8 val] ref] is here. The comparison never ends"));
    }
  }
}

TEST_F(ReachTest, UndecidedIdentityInsideATypeArgumentIsAnError)
{
  static const char* const args[][2] =
  {
    { "(M1[U8] | None)", "(M2[U8] | None)" },
    { "(M1[U8] & Has)", "(M2[U8] & Has)" },
    { "(M1[U8], U8)", "(M2[U8], U8)" },
    { "K[M1[U8]]", "K[M2[U8]]" },
    { "Maybe[M1[U8]]", "Maybe[M2[U8]]" },
    { NULL, NULL }
  };

  for(int i = 0; args[i][0] != NULL; i++)
  {
    SCOPED_TRACE(args[i][0]);
    std::string src = std::string(undecided_identity_types) +
      "interface Has\n"
      "  fun has(): U8\n"
      "type Maybe[X] is (None | X)\n"
      "class K[X]\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a = K[" + args[i][0] + "]\n"
      "    let b = K[" + args[i][1] + "]\n";

    TearDown();
    SetUp();
    const char* errs[] = {"are the same type, and the program uses both", NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

TEST_F(ReachTest, UndecidedIdentityThatMakesNoDifferenceIsNoError)
{
  static const char* const uses[] =
  {
    // One of the two is only a type argument.
    "    let a = K[M1[U8], U8]\n"
    "    let b = K[K[M2[U8], U8], U8]\n",
    // Another type argument is different.
    "    let a = K[M1[U8], U8]\n"
    "    let b = K[M2[U8], U16]\n",
    "    let a = K[U8, M1[U8]]\n"
    "    let b = K[U16, M2[U8]]\n",
    // Another member of the union or the intersection is different.
    "    let a = K[(M1[U8] | U8), U8]\n"
    "    let b = K[(M2[U8] | U16), U8]\n",
    "    let a = K[(M1[U8] & Has), U8]\n"
    "    let b = K[(M2[U8] & HasNot), U8]\n",
    // RA and RB are different, because (C0 ref | C0 box) isn't C0 box at run
    // time. That's found after the comparison of their other members has
    // started over with RA and RB.
    "    let a = K[D[M1[U8], RA], U8]\n"
    "    let b = K[D[M2[U8], RB], U8]\n",
    // A match compares the elements of a tuple.
    "    let a = m()\n"
    "    let b = n()\n"
    "  fun m(): (M1[U8], U8) => m()\n"
    "  fun n(): (M2[U8], U8) => n()\n",
    NULL
  };

  for(int i = 0; uses[i] != NULL; i++)
  {
    SCOPED_TRACE(uses[i]);
    std::string src = std::string(undecided_identity_types) +
      "class K[X, Y]\n"
      "class D[X, Y]\n"
      "class Box[X]\n"
      "class C0\n"
      "type RA is (None | D[M1[U8], RA] | Box[(C0 ref | C0 box)])\n"
      "type RB is (None | D[M2[U8], RB] | Box[C0 box])\n"
      "interface Has\n"
      "  fun has(): U8\n"
      "interface HasNot\n"
      "  fun has_not(): U8\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + uses[i];

    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str(), "reach");
  }
}

TEST_F(ReachTest, TypesThatAThirdOneConnectsAreTheSameWithoutAnAnswer)
{
  // Comparing Two with Three goes through more pairs of types than the guard
  // allows. Two and Three are each the same type as Mid.
  std::string types = std::string(uncompared_types) +
    "class S[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = S[Two]\n"
    "    let b = S[Three]\n";

  const char* errs[] = {"are the same type, and the program uses both", NULL};
  DO(test_expected_errors(types.c_str(), "reach", errs));

  TearDown();
  SetUp();
  std::string src = types + "    let c = S[Mid]\n";
  TEST_COMPILE(src.c_str(), "reach");

  reach_type_t* a = reach_type(compile->reach, type_of("a"), &opt);
  reach_type_t* b = reach_type(compile->reach, type_of("b"), &opt);
  ASSERT_NE(a, (void*)NULL);
  ASSERT_NE(b, (void*)NULL);
  EXPECT_TRUE(reach_same_type(a, b));
}

TEST_F(ReachTest, TypesThatTakeManyStepsToCompareAreTheSame)
{
  // Comparing R5 with R3 goes through 360 pairs of types in each direction.
  const char* src =
    "interface R5[A, B, C, D, E]\n"
    "  fun turn(): R5[B, C, D, E, A]\n"
    "  fun swap(): R5[B, A, C, D, E]\n"
    "interface R3[A, B, C]\n"
    "  fun turn(): R3[B, C, A]\n"
    "  fun swap(): R3[B, A, C]\n"
    "class S[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = S[R5[U8, U16, U32, U64, U128]]\n"
    "    let b = S[R3[U8, U16, U32]]\n";

  TEST_COMPILE(src, "reach");

  reach_type_t* a = reach_type(compile->reach, type_of("a"), &opt);
  reach_type_t* b = reach_type(compile->reach, type_of("b"), &opt);
  ASSERT_NE(a, (void*)NULL);
  ASSERT_NE(b, (void*)NULL);
  EXPECT_TRUE(reach_same_type(a, b));
}

TEST_F(ReachTest, UndecidedSubtypeOfATypeThatIsntUsedIsNoError)
{
  static const char* const uses[] =
  {
    // A type argument, for each of the two types
    "    let g = GrowBare[U8]\n"
    "    let l = C[LoopI]\n",
    "    let g = C[GrowBare[U8]]\n"
    "    let l: LoopI = Loop\n",
    // A member of an intersection. GrowBare has no `has`.
    "    let g = GrowBare[U8]\n"
    "    let l: (LoopI & Has) = Both\n"
    "    l.has()\n",
    // A member of a union in a union. Every GrowBare is a HasF.
    "    let u: (MaybeLoop | HasF) = None\n"
    "    let g = GrowBare[U8]\n",
    "    let u: (LoopI | None | HasF) = None\n"
    "    let g = GrowBare[U8]\n",
    // The parameter and the result of a bare lambda type without a bare lambda
    "    let g = GrowBare[U8]\n"
    "    if env.args.size() > 90 then m() end\n"
    "  fun m(): @{(LoopI)} => m()\n",
    "    let g = GrowBare[U8]\n"
    "    if env.args.size() > 90 then m() end\n"
    "  fun m(): @{(): LoopI} => m()\n",
    NULL
  };

  for(int i = 0; uses[i] != NULL; i++)
  {
    SCOPED_TRACE(uses[i]);
    std::string src = std::string(undecided_types) +
      "interface Has\n"
      "  fun has(): U8\n"
      "interface HasF\n"
      "  fun f(): Any\n"
      "type MaybeLoop is (LoopI | None)\n"
      "class Both\n"
      "  fun f(): LoopI => Loop\n"
      "  fun has(): U8 => 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + uses[i];

    TearDown();
    SetUp();
    set_builtin(nullptr);
    TEST_COMPILE(src.c_str(), "reach");
  }
}

TEST_F(ReachTest, UndecidedSubtypeThroughAProvidedTypeIsNoError)
{
  std::string src = std::string(undecided_types) +
    "interface NeedBar\n"
    "  fun f(): LoopI\n"
    "  fun bar(): U8\n"
    "trait Lists\n"
    "  fun f(): Lists\n"
    "class GrowLists[X] is Lists\n"
    "  fun f(): GrowLists[W[X]] => GrowLists[W[X]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g = GrowLists[U8]\n"
    "    let l: LoopI = Loop\n"
    "    let n: (NeedBar | None) = None\n";

  TEST_COMPILE(src.c_str(), "reach");
}

TEST_F(ReachTest, TypeArgumentSeenThroughThisIsDecided)
{
  const char* src =
    "class C\n"
    "class Bag[X]\n"
    "  new create() => None\n"
    "  fun copy(): Bag[this->X!] => Bag[this->X!]\n"
    "class Other\n"
    "  new create() => None\n"
    "  fun copy(): Other => Other\n"
    "interface Copy\n"
    "  fun copy(): Copy\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let bag: Bag[C] = Bag[C]\n"
    "    let c: Copy = Other\n"
    "    c.copy()\n";

  TEST_COMPILE(src, "reach");

  reach_type_t* bag = reach_type(compile->reach, type_of("bag"), &opt);
  reach_type_t* copy = reach_type_name(compile->reach, "Copy", &opt);
  ASSERT_NE(bag, (void*)NULL);
  ASSERT_NE(copy, (void*)NULL);
  size_t index = HASHMAP_UNKNOWN;
  ASSERT_NE(reach_type_cache_get(&copy->subtypes, bag, &index), (void*)NULL);
}

TEST_F(ReachTest, UndecidedIftypeConditionIsAnError)
{
  struct UseCase
  {
    const char* body;
    size_t expected_line;
  } const uses[] =
  {
    {"  fun m[A](): U8 => iftype A <: LoopI then 1 else 2 end\n", 12},
    {"  fun m[A](): U8 iftype A <: LoopI => 1\n"
     "  fun m[A](): U8 => 2\n", 12},
    {"  fun m[A](): U8 iftype A <: LoopI and A <: Has => 1\n"
     "  fun m[A](): U8 => 2\n", 12},
    {"  fun m[A](): U8 iftype A <: U8 or A <: LoopI => 1\n"
     "  fun m[A](): U8 => 2\n", 12},
    // Only one condition is reported; reach visits statements LIFO (line 14).
    {"  fun m[A](): U8 =>\n"
     "    let x: U8 = iftype A <: LoopI then 1 else 2 end\n"
     "    let y: U8 = iftype A <: LoopI then 1 else 2 end\n"
     "    x\n", 14},
    {"  fun m[A](): U8 => Guarded[A].g()\n"
     "primitive Guarded[A]\n"
     "  fun g(): U8 iftype A <: LoopI => 1\n"
     "  fun g(): U8 => 2\n", 14}
  };

  for(const UseCase& u : uses)
  {
    SCOPED_TRACE(u.body);
    std::string src =
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "interface Has\n"
      "  fun has(): U8\n"
      "class GrowBare[X]\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "  fun has(): U8 => 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    m[GrowBare[U8]]()\n" + std::string(u.body);

    TearDown();
    SetUp();
    const char* errs[] = {"cannot decide whether GrowBare[U8 val] ref is a "
      "subtype of LoopI ref in this iftype condition", NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
    DO(check_error_line(0, u.expected_line));
    ASSERT_TRUE(has_info(
      "the comparison never ends, takes too many steps, or depends on its own "
      "result, or ponyc can't tell whether a method of the one and a method "
      "of the other are ever chosen for the same types"));
  }
}

TEST_F(ReachTest, IftypeConditionThatAnotherClauseDecidesIsNoError)
{
  const char* const uses[] =
  {
    // The condition is false or true, whatever A <: LoopI is, in each order.
    "  fun m[A](): U8 iftype A <: LoopI and A <: Lacks => 1\n"
    "  fun m[A](): U8 => 2\n",
    "  fun m[A](): U8 iftype A <: Lacks and A <: LoopI => 1\n"
    "  fun m[A](): U8 => 2\n",
    "  fun m[A](): U8 iftype A <: LoopI or A <: Has => 1\n"
    "  fun m[A](): U8 => 2\n",
    "  fun m[A](): U8 iftype A <: Has or A <: LoopI => 1\n"
    "  fun m[A](): U8 => 2\n",
    // The first specialization that holds is the one to use.
    "  fun m[A](): U8 iftype A <: Has => 1\n"
    "  fun m[A](): U8 iftype A <: LoopI => 2\n"
    "  fun m[A](): U8 => 3\n",
    NULL
  };

  for(int i = 0; uses[i] != NULL; i++)
  {
    SCOPED_TRACE(uses[i]);
    std::string src =
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "interface Has\n"
      "  fun has(): U8\n"
      "interface Lacks\n"
      "  fun lacks(): U8\n"
      "class GrowBare[X]\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "  fun has(): U8 => 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    m[GrowBare[U8]]()\n" + std::string(uses[i]);

    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str(), "reach");
  }
}

TEST_F(ReachTest, RecursiveUnionOfManyOrdersOfTypeArguments)
{
  // The program never converts an N to an I, but reach compares the two. Each
  // step has two more pairs to compare, and there are 24 orders of the type
  // arguments of each. Without a limit on the number of checks, this takes
  // minutes.
  const char* src =
    "interface I[A, B, C, D]\n"
    "  fun a(): (I[B, A, C, D] | I[B, C, D, A] | None) => None\n"
    "class K[A, B, C, D] is I[A, B, C, D]\n"
    "class N[A, B, C, D]\n"
    "  fun a(): (N[A, C, D, B] | None) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I[U8, U16, U32, U64] = K[U8, U16, U32, U64]\n"
    "    let n: N[U8, U16, U32, U64] ref = N[U8, U16, U32, U64]\n"
    "    i.a()\n"
    "    n.a()";

  TEST_COMPILE(src, "reach");
}


TEST_F(ReachTest, MethodThatNeedsTheFFIIsReachedIfACallNeedsIt)
{
  // Without the FFI, no primitive is a ref and no actor is a val. In each
  // program, the match gives such a P. The only methods called on it are called
  // and called_tag.
  struct
  {
    const char* def;
    const char* cap;
    token_id needs_ffi;
    token_id other;
  } programs[] =
  {
    {"primitive P is T\n", "ref", TK_REF, TK_VAL},
    {"actor P is T\n"
     "  new create() =>\n"
     "    called(); not_called(); called_tag(); not_called_tag()\n",
     "val", TK_VAL, TK_REF}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.def);
    std::string cap = program.cap;
    std::string src =
      "trait T\n" +
      std::string(program.def) +
      "  fun called() => None\n"
      "  fun not_called() => None\n"
      "  fun tag called_tag() => None\n"
      "  fun tag not_called_tag() => None\n"

      "class C is T\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let t: T " + cap + " = recover C end\n"
      "    match t\n"
      "    | let p: P " + cap + " => p.called(); p.called_tag()\n"
      "    end\n" +
      (program.needs_ffi == TK_REF ?
        "    P.called(); P.not_called(); P.called_tag(); P.not_called_tag()" :
        "    P");

    TEST_COMPILE(src.c_str(), "ir");

    reach_type_t* p = reach_type_name(compile->reach, "P", &opt);
    ASSERT_NE((void*)NULL, p);

    for(const char* name : {"called", "not_called", "called_tag",
      "not_called_tag"})
    {
      SCOPED_TRACE(name);
      const char* method = stringtab(opt.strtab, name);
      reach_method_t* m = reach_method(p, program.needs_ffi, method, NULL,
        &opt);
      EXPECT_NE((void*)NULL,
        reach_method(p, program.other, method, NULL, &opt));

      if(strncmp(name, "not_", 4) == 0)
      {
        EXPECT_EQ((void*)NULL, m);
      } else {
        // The function has PONY_ATTR_NEEDS_FFI, so it can't be the function for
        // the other capabilities.
        ASSERT_NE((void*)NULL, m);
        EXPECT_EQ((void*)NULL, m->subordinate_of);
      }
    }
  }
}


TEST_F(ReachTest, VersionsOfFunTagHaveOneHead)
{
  // A call through an interface's `fun box` adds only the ref, val and box
  // versions. Only the head's body is traced, so only the head has callees.
  struct { const char* name; const char* calls; } programs[] =
  {
    {"direct", "d.f()"},
    {"interface", "i.f()"},
    {"fun box interface", "b.f()"},
    {"direct and interface", "d.f(); i.f()"},
    {"interface and direct", "i.f(); d.f()"}
  };

  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.name);
    std::string src = std::string(
      "interface I\n"
      "  fun tag f()\n"

      "interface B\n"
      "  fun f()\n"

      "class D is (I & B)\n"
      "  fun tag f() => g()\n"
      "  fun tag g() => None\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let d: D ref = D\n"
      "    let i: I ref = d\n"
      "    let b: B ref = d\n"
      "    ") + program.calls;

    TEST_COMPILE(src.c_str(), "reach");

    reach_type_t* d = reach_type_name(compile->reach, "D", &opt);
    ASSERT_NE((void*)NULL, d);

    const char* f = stringtab(opt.strtab, "f");
    reach_method_t* head = reach_method(d, TK_TAG, f, NULL, &opt);
    ASSERT_NE((void*)NULL, head);
    EXPECT_EQ((void*)NULL, head->subordinate_of);
    EXPECT_NE((void*)NULL, head->gc_callees);

    for(token_id cap : {TK_REF, TK_VAL, TK_BOX})
    {
      SCOPED_TRACE(token_id_desc(cap));
      reach_method_t* m = reach_method(d, cap, f, NULL, &opt);
      ASSERT_NE((void*)NULL, m);
      EXPECT_EQ(head, m->subordinate_of);
      EXPECT_EQ((void*)NULL, m->gc_callees);

      size_t in_list = 0;

      for(reach_method_t* s = head->subordinate; s != NULL; s = s->subordinate)
        in_list += (s == m) ? 1 : 0;

      EXPECT_EQ(1u, in_list);
    }
  }
}


TEST_F(ReachTest, MethodWhoseTypesAddItAgain)
{
  // D[Q1] and D[Q2] are the same type. Reach adds f to D[Q1] for one trait, and
  // that adds f's result type, D[Q2]. Adding D[Q2] gives D[Q1] the methods of
  // the other trait, which include f. The traits omit f's argument, so each D
  // needs one method for the default argument.
  for(const char* cap : {"tag", "box"})
  {
    for(const char* calls : {"a.f()\n    b.f()", "b.f()\n    a.f()"})
    {
      SCOPED_TRACE(std::string(cap) + " " + calls);
      std::string src = std::string(
        "interface Q1\n"
        "  fun q(): U32\n"
        "interface Q2\n"
        "  fun q(): U32\n"
        "trait T1\n"
        "  fun ") + cap + " f(): Any tag\n"
        "trait T2\n"
        "  fun " + cap + " f(): Any tag\n"
        "class D[X] is (T1 & T2)\n"
        "  fun " + cap + " f(n: U64 = 4): D[Q2] tag => D[Q2]\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let d: D[Q1] ref = D[Q1]\n"
        "    let a: T1 = d\n"
        "    let b: T2 = d\n"
        "    " + calls;

      TEST_COMPILE(src.c_str(), "ir");

      const char* f = stringtab(opt.strtab, "f");
      size_t classes = 0;
      size_t i = HASHMAP_BEGIN;
      reach_type_t* t;

      while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
      {
        if((t->underlying != TK_CLASS) || (reach_method_name(t, f) == NULL))
          continue;

        classes++;

        for(token_id c : {TK_REF, TK_VAL, TK_BOX})
        {
          reach_method_t* m = reach_method(t, c, f, NULL, &opt);
          ASSERT_NE((void*)NULL, m);
          reach_method_t* head = reach_method_canonical(m);
          EXPECT_EQ(strcmp(cap, "tag") == 0, head != m);
          EXPECT_EQ(head, reach_method(t, head->cap, f, NULL, &opt));
          EXPECT_NE((void*)NULL, head->default_args);
        }
      }

      EXPECT_EQ(2u, classes);
    }
  }
}


TEST_F(ReachTest, OperatorResultIsReachedWhenNeeded)
{
  // A result that is converted to an Empty has to be boxed, and that needs its
  // type. Nothing else in these programs reaches USize or Bool. A generated
  // constructor returns true, which reaches Bool, so every constructor that is
  // called here has a body.
  const char* builtin =
    "primitive U8\n"
    "  new create(a: U8) => a\n"
    "primitive U32\n"
    "  new create(a: U32) => a\n"
    "primitive USize\n"
    "  new create(a: USize) => a\n"
    "primitive Bool\n"
    "  new create(a: Bool) => a\n"
    "primitive None\n"
    "  new create() => None\n"
    "interface tag Any\n"
    "class val String\n"
    "struct Pointer[A]\n"
    "  new create() => compile_intrinsic\n"
    "class val Env\n"
    "  new _create(argc: U32, argv: Pointer[Pointer[U8]] val,\n"
    "    envp: Pointer[Pointer[U8]] val)\n"
    "  => None\n"
    "struct RuntimeOptions\n";

  struct
  {
    const char* expr;
    const char* type;
  } ops[] =
  {
    {"digestof f", "USize"},
    {"(f is f)", "Bool"},
    {"(f isnt f)", "Bool"},
  };

  struct
  {
    const char* before;
    const char* after;
    bool needed;
  } places[] =
  {
    {"let x: Empty val = ", "\n    f", true},
    {"take(", ")", true},
    {"", "", true},
    {"either(env).take(iftype A <: Foo val then ",
      " else Bar(env) end)", true},
    {"", "\n    f", false},
  };

  set_builtin(builtin);

  for(auto& op : ops)
  {
    for(auto& place : places)
    {
      std::string line = std::string(place.before) + op.expr + place.after;
      SCOPED_TRACE(line);

      std::string src =
        "interface val Empty\n"

        "class val Foo\n"
        "  new val create(env: Env) => env\n"

        "class ref Bar\n"
        "  new ref create(env: Env) => env\n"

        "interface val I1\n"
        "  fun take(x: Empty val): Empty val\n"
        "interface val I2\n"
        "  fun take(x: (Empty val | Bar ref)): Empty val\n"

        "class val C1 is I1\n"
        "  new val create(env: Env) => env\n"
        "  fun take(x: Empty val): Empty val => x\n"

        "class val G[A: Any val]\n"
        "  new val create(env: Env) => env\n"
        "  fun take(x: Empty val): Empty val => x\n"
        "  fun either(env: Env): (I1 | I2) => C1(env)\n"
        "  fun run(env: Env, f: Foo val): Empty val =>\n"
        "    " + line + "\n"

        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    G[Foo val](env).run(env, Foo(env))";

      TEST_COMPILE(src.c_str(), "ir");

      reach_type_t* t = reach_type_name(compile->reach, op.type, &opt);
      ASSERT_EQ(place.needed, t != NULL);
    }
  }
}


TEST_F(ReachTest, UnreachedRepeatConditionIsSkipped)
{
  const char* src =
    "class InBody\n"
    "  fun check(): Bool => true\n"

    "class InCondition\n"
    "  fun check(): Bool => true\n"

    "class InElse\n"
    "  fun check(): Bool => true\n"

    "class AfterContinue\n"
    "  fun check(): Bool => true\n"

    "class AfterBody\n"
    "  fun check(): Bool => true\n"

    "class InOuterCondition\n"
    "  fun check(): Bool => true\n"

    "class InInnerCondition\n"
    "  fun check(): Bool => true\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      InBody.check()\n"
    "      break\n"
    "    until InCondition.check() else InElse.check() end\n"

    "    repeat\n"
    "      if again() then continue end\n"
    "      break\n"
    "    until AfterContinue.check() end\n"

    "    repeat None until AfterBody.check() end\n"

    // The inner condition can be reached from the outer one only.
    "    repeat break until\n"
    "      repeat None until InInnerCondition.check() end\n"
    "      InOuterCondition.check()\n"
    "    end\n"

    "  fun again(): Bool => false\n";

  TEST_COMPILE(src, "reach");

  for(const char* name : {"InBody", "InElse", "AfterContinue",
    "AfterBody"})
  {
    ASSERT_NE((void*)NULL, reach_type_name(compile->reach, name, &opt))
      << name;
  }

  for(const char* name : {"InCondition", "InOuterCondition",
    "InInnerCondition"})
  {
    ASSERT_EQ((void*)NULL, reach_type_name(compile->reach, name, &opt))
      << name;
  }
}


TEST_F(ReachTest, UnreachedRepeatConditionInGenericMethodIsSkipped)
{
  // Each Grow.apply calls another one with a new type argument. That's an error
  // if reach finds the first call.
  const std::string src =
    "class C[A]\n"

    "primitive Grow\n"
    "  fun apply[A](): Bool => Grow.apply[C[A]]()\n"

    "primitive Loop\n"
    "  fun apply[A](stop: Bool) =>\n"
    "    repeat\n"
    "      BODY\n"
    "    until Grow.apply[A]() end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Loop.apply[U8](true)\n";

  std::string unreached = src;
  unreached.replace(unreached.find("BODY"), 4,
    "if stop then break else return end");
  TEST_COMPILE(unreached.c_str(), "reach");
  TearDown();
  SetUp();

  std::string reached = src;
  reached.replace(reached.find("BODY"), 4, "if stop then break end");
  const char* errs[] = {"type instantiation depth", NULL};
  DO(test_expected_errors(reached.c_str(), "reach", errs));
}


TEST_F(ReachTest, UndecidedCheckInUnreachedRepeatConditionIsSkipped)
{
  struct {const char* condition; const char* err;} const uses[] =
  {
    {"m[GrowBare[U8]]()", "cannot decide whether GrowBare[U8 val] ref is a "
      "subtype of LoopI ref in this iftype condition"},
    {"let l: LoopI = Loop; true", "cannot decide whether GrowBare[U8 val] is a "
      "subtype of LoopI, and the program uses both"}
  };

  for(auto& use : uses)
  {
    for(const char* body : {"break", "None"})
    {
      SCOPED_TRACE(std::string(use.condition) + " after " + body);
      std::string src = std::string(undecided_types) +
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let g = GrowBare[U8]\n"
        "    repeat " + body + " until " + use.condition + " end\n"
        "  fun m[A](): Bool => iftype A <: LoopI then true else false end\n";

      TearDown();
      SetUp();

      if(std::string(body) == "break")
      {
        TEST_COMPILE(src.c_str(), "reach");
      } else {
        const char* errs[] = {use.err, NULL};
        DO(test_expected_errors(src.c_str(), "reach", errs));
      }
    }
  }
}

TEST_F(ReachTest, PrimitiveInitAndFinalAreReachedForValOnly)
{
  // The runtime calls the _init and the _final of a primitive with a val
  // receiver, and nothing else calls them here. It calls the _final of a class
  // with a box one.
  const char* src =
    "trait T\n"
    "  fun _final() => None\n"

    "primitive P is T\n"
    "  fun _init() => None\n"

    "class C\n"
    "  fun _final() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C";

  TEST_COMPILE(src, "ir");

  reach_type_t* p = reach_type_name(compile->reach, "P", &opt);
  ASSERT_NE((void*)NULL, p);

  for(const char* name : {"_init", "_final"})
  {
    SCOPED_TRACE(name);
    const char* method = stringtab(opt.strtab, name);
    ASSERT_NE((void*)NULL, reach_method(p, TK_VAL, method, NULL, &opt));
    ASSERT_EQ((void*)NULL, reach_method(p, TK_BOX, method, NULL, &opt));
    ASSERT_EQ((void*)NULL, reach_method(p, TK_REF, method, NULL, &opt));
  }

  reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
  ASSERT_NE((void*)NULL, c);
  const char* finaliser = stringtab(opt.strtab, "_final");
  ASSERT_NE((void*)NULL, reach_method(c, TK_BOX, finaliser, NULL, &opt));
  ASSERT_EQ((void*)NULL, reach_method(c, TK_VAL, finaliser, NULL, &opt));
  ASSERT_EQ((void*)NULL, reach_method(c, TK_REF, finaliser, NULL, &opt));
}


TEST_F(ReachTest, UnionsOfTuplesWithUndecidedStorage)
{
  const char* unions[] =
  {
    // The interfaces get bigger at each level. Grow1 isn't a subtype of Grow2,
    // so the tuples aren't equivalent, but Grow2 could be a subtype of Grow1.
    "((U8, Grow1[U8]) | (U8, Grow2[U8]))",
    "((Array[Grow1[U8]] val, String) | (Array[Grow3[U8]] val, Any val))",
    // To check whether Flip is a FlipI, the compiler has to know whether it is.
    "((FlipI, U8) | (Flip, U8))",
    // The first elements only differ in their type arguments, which aren't
    // equal: a method of GiveEphemeral has a ^ that the one of GivePlain
    // doesn't have. Because of the last elements, the tuples aren't equivalent.
    "((Grow1[GivePlain], GivePlain) | (Grow1[GiveEphemeral], GiveEphemeral))",
    // The undecided union is a type argument of a member.
    "(Array[((Grow1[U8], U8) | (Grow2[U8], U8))] | None)",
    NULL
  };

  for(size_t i = 0; unions[i] != NULL; i++)
  {
    std::string src = std::string(
      "interface val Grow1[A]\n"
      "  fun f(): Grow1[Array[A]]\n"
      "interface val Grow2[A]\n"
      "  fun f(): Grow2[Array[A]]\n"
      "  fun more()\n"
      "interface val Grow3[A]\n"
      "  fun f(): Grow3[Array[A]]\n"
      "interface val GivePlain\n"
      "  fun give(): Flip iso\n"
      "interface val GiveEphemeral\n"
      "  fun give(): Flip iso^\n"
      "interface FlipI\n"
      "  fun f[A: Flip](): U8\n"
      "class Flip\n"
      "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
      "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
      "primitive P\n"
      "  fun g(x: Array[") + unions[i] + "]): U8 => 1\n"
      "actor Main\n"
      "  new create(env: Env) => P.g(Array[" + unions[i] + "])";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't compile this type: the compiler can't decide "
      "whether one of the tuples in the union includes all the others", NULL};
    DO(test_expected_errors(src.c_str(), "reach", errs));
  }
}

// The compiler copies a field initialiser into each constructor. Each
// instantiation of the class can still have a mistake of its own in it.
TEST_F(ReachTest, UndecidedStorageInFieldInitialiserReportedForEachType)
{
  const char* src =
    "interface FlipI\n"
    "  fun f[A: Flip](): U8\n"
    "class Flip\n"
    "  fun f[A: Any ref](): U8 iftype A <: FlipI => 1\n"
    "  fun f[A: Any ref](): (U8 | String) => \"no\"\n"
    "class Box[T]\n"
    "class C[X: Any val]\n"
    "  let y: Any = Box[((FlipI, X) | (Flip, X))]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Any = C[U8]\n"
    "    let b: Any = C[U16]\n";

  const char* error = "can't compile this type: the compiler can't decide";
  const char* errs[] = {error, error, NULL};
  DO(test_expected_errors(src, "reach", errs));
  EXPECT_TRUE(has_info("the type is ((FlipI ref, U8 val) | (Flip ref, U8 val))"));
  DO(check_info_at(1, "the type is ((FlipI ref, U16 val) | (Flip ref, U16 val))",
    8, 32));
}

static void test_union_storage(reach_t* reach, pass_opt_t* opt,
  token_id underlying)
{
  reach_type_t* hold = reach_type_name(reach, "Hold", opt);
  ASSERT_NE(hold, nullptr);
  ASSERT_EQ(hold->field_count, 1u);
  EXPECT_EQ(hold->fields[0].type->underlying, underlying);
}

// A union of tuples is stored in place if one of the tuples includes all the
// others. The capabilities of the elements don't count, and neither does a ^ in
// the signature of a method. A ^ in a type argument makes another type, also
// behind an alias.
TEST_F(ReachTest, StorageOfUnionsOfTuples)
{
  static const struct { const char* type; bool in_place; } unions[] =
  {
    {"((C ref, U8) | (C val, U8))", true},
    {"((C, U8) | (I1, U8))", true},
    {"((I1, U8) | (C, U8))", true},
    {"((I1, U8) | (I2, U8))", true},
    {"((C, U8) | ((C | D), U8))", true},
    {"((C, U8) | (D, U8) | ((I1 | D), U8))", true},
    {"((U8, (C, D)) | (U8, (I1, D)))", true},
    {"((Give[C iso], U8) | (GivePlain, U8))", true},
    {"((Give[C iso], U8) | (GiveEphemeral, U8))", true},
    {"((GivePlain, U8) | (GiveEphemeral, U8))", true},
    {"((Give[C iso^], G[C iso], U8) | (GivePlain, G[C iso], U8))", true},
    {"((Deep[I1], U8) | (Deep[I2], U8))", true},
    // The guard of Fits never holds for Ref: an iso receiver doesn't fit the ref
    // method. So Fits[Ref] and Fits8[Ref] are equal.
    {"((@{(Fits8[Ref])}, U8) | (@{(Fits[Ref])}, U8))", true},
    {"((S1 ref, U8) | (S1 val, U8))", true},

    {"((C, U8) | (D, U8))", false},
    {"((C, U8) | (None, U8))", false},
    {"((D, U8) | (I1, U8))", false},
    {"((I1, U8) | (I3, U8))", false},
    {"((G[C], U8) | (G[D], U8))", false},
    {"((G[C ref], U8) | (G[C val], U8))", false},
    {"((G[C iso], U8) | (G[C iso^], U8))", false},
    {"((G[Iso3], U8) | (G[Eph3], U8))", false},
    {"((G[GivePlain], U8) | (G[GiveEphemeral], U8))", false},
    // The guard of Pick holds for only one of the two type arguments.
    {"((Pick[GivePlain], U8) | (Pick[GiveEphemeral], U8))", false},
    {"((Pick[GivePlain], U8) | (HasU8, U8))", true},
    {"((Pick[GiveEphemeral], U8) | (HasU8, U8))", false},
    {"((Give[C iso^], G[C iso], U8) | (GivePlain, G[C iso^], U8))", false},
    {"((Deep[C], U8) | (Deep[D], U8))", false},
    {"((C, I1) | (I1, C))", false},
    {"((C, U8) | (I1, U16))", false},
    {"((Grow1[U8], U8) | (Grow2[U8], U16))", false},
    {"((U8, U8) | (U8, U8, U8))", false},
    {"((U8, (C, D)) | (I1, (D, D)))", false},
    {"((C, U8) | (I1, U8) | None)", false},
    {"(InPlace | None)", false},
    {"(Undecided | None)", false},
    {"((Grow1[U8], U8) | (Grow2[U8], U8) | None)", false},
    {"((S1, U8) | (S2, U8))", false}
  };

  for(const auto& u : unions)
  {
    std::string src = std::string(
      "interface I1\n"
      "  fun f(a: U8): U8\n"
      "interface I2\n"
      "  fun f(b: U8): U8\n"
      "interface I3\n"
      "  fun g(): U8\n"
      "interface val Give[A: #any*]\n"
      "  fun give(): A\n"
      "interface val GivePlain\n"
      "  fun give(): C iso\n"
      "interface val GiveEphemeral\n"
      "  fun give(): C iso^\n"
      "interface val Pick[A: Any val]\n"
      "  fun number(): String iftype A <: GiveEphemeral\n"
      "  fun number(): U8 iftype A <: Any val\n"
      "  fun number(): (U8 | String)\n"
      "interface val HasU8\n"
      "  fun number(): U8\n"
      "class Ref\n"
      "  fun ref m(d: U8) => None\n"
      "interface TakesIso[A]\n"
      "  fun iso m(a: A)\n"
      "interface val Fits[A]\n"
      "  fun p[B: A, X: Any val](): String iftype B <: TakesIso[X]\n"
      "  fun p[B: A, X: Any val](): (U8 | String)\n"
      "interface val Fits8[A]\n"
      "  fun p[B: A, X: Any val](): (U8 | String)\n"
      "interface val Grow1[A]\n"
      "  fun f(): Grow1[G[A]]\n"
      "interface val Grow2[A]\n"
      "  fun f(): Grow2[G[A]]\n"
      "  fun more()\n"
      "class C\n"
      "  fun f(a: U8): U8 => a\n"
      "class D\n"
      "class G[A: #any*]\n"
      "struct S1\n"
      "struct S2\n"
      "type Deep[A] is G[G[G[G[G[G[A]]]]]]\n"
      "type Iso1 is G[C iso]\n"
      "type Iso2 is G[Iso1]\n"
      "type Iso3 is G[Iso2]\n"
      "type Eph1 is G[C iso^]\n"
      "type Eph2 is G[Eph1]\n"
      "type Eph3 is G[Eph2]\n"
      "type InPlace is ((C, U8) | (I1, U8))\n"
      "type Undecided is ((Grow1[U8], U8) | (Grow2[U8], U8))\n"
      "class Hold\n"
      "  let x: ") + u.type + "\n"
      "  new create(x': " + u.type + ") => x = x'\n"
      "actor Main\n"
      "  new create(env: Env) => f(None)\n"
      "  fun f(h: (Hold | None)) => None";

    SCOPED_TRACE(u.type);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str(), "reach");
    DO(test_union_storage(compile->reach, &opt,
      u.in_place ? TK_TUPLETYPE : TK_UNIONTYPE));
  }
}

// Counts the reach types of the class Hold whose only field has `underlying`.
static size_t count_holders(reach_t* reach, pass_opt_t* opt,
  token_id underlying)
{
  size_t count = 0;
  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&reach->types, &i)) != NULL)
  {
    if((ast_id(t->ast) == TK_NOMINAL) && (t->field_count == 1) &&
      (ast_name(ast_childidx(t->ast, 1)) == stringtab(opt->strtab, "Hold")) &&
      (t->fields[0].type->underlying == underlying))
      count++;
  }

  return count;
}

// Only one of K[C iso] and K[C iso^] is a Need. So one of the two unions below
// is stored in place, and the other one as a pointer. They need two reach
// types.
TEST_F(ReachTest, UnionsOfTuplesThatDifferInEphemeralityAreStoredInTwoWays)
{
  static const char* const types[] =
  {
    "interface val Need\n"
    "  fun f(): C iso\n"
    "class val K[A: Con #any*]\n"
    "  fun f(): A! => f()\n",

    "trait val T[A: Any #any]\n"
    "  fun f(): A\n"
    "interface val Need\n"
    "  fun f(): C iso\n"
    "class val K[A: Con #any*] is T[A!]\n"
    "  fun f(): A! => f()\n"
  };

  static const char* const uses[] =
  {
    "a: (Hold[(K[C iso], U32), (Need, U32)] | None),\n"
    "    b: (Hold[(K[C iso^], U32), (Need, U32)] | None)",
    "a: (Hold[(K[C iso^], U32), (Need, U32)] | None),\n"
    "    b: (Hold[(K[C iso], U32), (Need, U32)] | None)"
  };

  for(const char* t : types)
  {
    for(const char* u : uses)
    {
      std::string src = std::string(
        "class C\n") + t +
        "class Hold[X: Any val, Y: Any val]\n"
        "  let x: (X | Y)\n"
        "  new create(x': (X | Y)) => x = x'\n"
        "actor Main\n"
        "  new create(env: Env) => f(None, None)\n"
        "  fun f(" + u + ") => None\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str(), "ir");
      EXPECT_EQ(count_holders(compile->reach, &opt, TK_TUPLETYPE), 1u);
      EXPECT_EQ(count_holders(compile->reach, &opt, TK_UNIONTYPE), 1u);
    }
  }
}

TEST_F(ReachTest, FinalizerDoesNotMarkUninstantiatedTypeUsed)
{
  // Grow[U8] has a _final method, but nothing creates a Grow[U8], so undecided
  // subtyping against Loop must not fail reachability (#8674).
  const char* src =
    "class Wrap[A]\n"
    "class Grow[A]\n"
    "  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]\n"
    "  fun _final() => None\n"
    "interface Loop\n"
    "  fun next(): Loop\n"
    "class Ring\n"
    "  fun next(): Loop => Ring\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let unused = Array[Grow[U8]]\n"
    "    let l: Loop = Ring\n"
    "    l.next()\n";

  TEST_COMPILE(src, "reach");
}

// Grow's method returns Grow with ever larger type arguments, so the check of
// whether U8 is a Grow[U8] stops before it decides. The error is reported at
// Grow[U8] in main.pony because U8's first use is in builtin.
TEST_F(ReachTest, UndecidedOverlapCheckMachineWord)
{
  std::string dir = make_test_dir(
    testing::TempDir() + "ponyc_reach_machine_word");

  struct DirGuard
  {
    std::string path;
    ~DirGuard()
    {
      std::error_code ec;
      std::filesystem::remove_all(path, ec);
      EXPECT_FALSE(ec) << ec.message();
    }
  } guard{dir};

  const char* src =
    "class W[X]\n"
    "interface Grow[A]\n"
    "  fun min(y: U8): Grow[W[A]] box\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = 3\n"
    "    match x\n"
    "    | let g: Grow[U8] box => None\n"
    "    else\n"
    "      None\n"
    "    end\n";

  {
    std::ofstream file(dir + "/main.pony", std::ios::binary);
    file << src;
    file.close();
    ASSERT_TRUE(file.good());
  }

  char builtin_path[FILENAME_MAX];
  path_cat(PONY_PACKAGES_DIR, "builtin", builtin_path);
  add_module_path("builtin", builtin_path);

  ASSERT_TRUE(limit_passes(&opt, "final"));
  program = program_load(stringtab(opt.strtab, dir.c_str()), &opt);
  ASSERT_NE((ast_t*)NULL, program);

  const char* errs[] = {
    "cannot decide whether U8 is a subtype of Grow[U8 val], and the program "
    "uses both",
    NULL
  };
  DO(test_expected_errors_resume("reach", errs));
  errormsg_t* e = nth_error(0);
  ASSERT_NE((errormsg_t*)NULL, e);
  EXPECT_EQ(8u, e->line);
  ASSERT_NE((const char*)NULL, e->file);
  EXPECT_NE(nullptr, strstr(e->file, "main.pony"));
  ASSERT_NE((errormsg_t*)NULL, e->frame);
  ASSERT_NE((const char*)NULL, e->frame->file);
  EXPECT_EQ(nullptr, strstr(e->frame->file, "main.pony"));
  ASSERT_TRUE(has_info(
    "U8 is here. The comparison never ends, takes too many steps, or depends "
    "on its own result, or ponyc can't tell whether a method of the one and a "
    "method of the other are ever chosen for the same types"));
}

// An X iso! is an X tag in a type argument. ponyc can't decide whether
// Nest[X iso] and Nest[X tag] are one type, so a program can't have a G of
// each.
TEST_F(ReachTest, UndecidedTypeArgumentsWithAliasedTypeArgument)
{
  const char* src =
    "class X\n"
    "interface Nest[A]\n"
    "  fun f(): Nest[Array[A]]\n"
    "class G[A]\n"
    "class Holder[A]\n"
    "  let a: G[Nest[A]] = G[Nest[A]]\n"
    "  let b: G[Nest[A!]] = G[Nest[A!]]\n"
    "actor Main\n"
    "  new create(env: Env) => Holder[X iso]\n";

  const char* errs[] = {
    "cannot decide whether G[Nest[X iso] ref] and G[Nest[X iso!] ref] are "
    "the same type, and the program uses both",
    NULL
  };
  DO(test_expected_errors(src, "reach", errs));
  ASSERT_EQ(errors_get_first(opt.check.errors)->line, 6u);
  ASSERT_TRUE(has_info(
    "G[Nest[X iso!] ref] is here. The comparison never ends, takes too many "
    "steps, or depends on its own result, or ponyc can't tell whether a "
    "method of the one and a method of the other are ever chosen for the same "
    "types"));
}

TEST_F(ReachTest, GrowingTraitLiteralAndGenericClassDepthLimit)
{
  struct Case
  {
    const char* name;
    const char* src;
    size_t err_line;
  } const cases[] = {
    {"bounded_recursion_trait_literal",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "  fun d(k: U64): U64 => if k == 0 then 0 else m().d(k - 1) + 1 end\n"
      "primitive K\n"
      "  fun mk(): T[U8] val => object val is T[U8] end\n"
      "actor Main\n"
      "  new create(env: Env) => K.mk().d(3)\n",
      1},
    {"generic_class_control",
      "class A[T: Any val]\n"
      "  new create() => None\n"
      "  fun f(n: U64): U64 =>\n"
      "    if n == 0 then 0 else A[Array[T] val].f(n - 1) + 1 end\n"
      "actor Main\n"
      "  new create(env: Env) => A[U8].f(3)\n",
      1},
    {"unbounded_recursion_trait_literal",
      "trait T[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end\n"
      "  fun deep(): String => m().deep()\n"
      "class C is T[U8]\n"
      "actor Main\n"
      "  new create(env: Env) => C.deep()\n",
      1}
  };

  const char* errs[] = {
    "reached the maximum type instantiation depth of 128 during reachability "
    "analysis. This usually means a generic function or type instantiates "
    "itself with an ever-growing type argument; infinitely recursive generic "
    "types are not supported. A generic type alias counts as 4 levels",
    NULL
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    DO(test_expected_errors(c.src, "reach", errs));
    DO(check_error_line(0, c.err_line));
    DO(check_no_frame_contains(0, "inherited by"));
  }
}

TEST_F(ReachTest, GrowingInterfaceLiteralUndecidedSubtype)
{
  struct Case
  {
    const char* name;
    const char* src;
    const char* err;
    size_t err_line;
    const char* info;
    size_t info_line;
  } const cases[] = {
    {"class_assigned",
      "interface I[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): I[Array[A] val] val => object val is I[Array[A] val] end\n"
      "class val C\n"
      "  new val create() => None\n"
      "  fun n(): String => \"C\"\n"
      "  fun m(): I[Array[None] val] val =>\n"
      "    object val is I[Array[None] val] end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let i: I[None] val = C\n"
      "    i.m().n()\n",
      "cannot decide whether object literal[None val] is a subtype of "
      "I[None val], and the program uses both",
      3,
      "I[None val] is here. The comparison never ends, takes too many steps, "
      "or depends on its own result, or ponyc can't tell whether a method of "
      "the one and a method of the other are ever chosen for the same types",
      11},
    {"overridden_by_named_class",
      "interface I[A: Any val]\n"
      "  fun n(): String => \"n\"\n"
      "  fun m(): I[Array[A] val] val => object val is I[Array[A] val] end\n"
      "class val G[A: Any val] is I[A]\n"
      "  new val create() => None\n"
      "  fun m(): I[Array[A] val] val => G[Array[A] val]\n"
      "  fun n(): String => \"G\"\n"
      "actor Main\n"
      "  new create(env: Env) => G[U8].m().m().n()\n",
      "cannot decide whether object literal[Array[U8 val] val] is a subtype "
      "of I[Array[U8 val] val], and the program uses both",
      3,
      "I[Array[U8 val] val] is here. The comparison never ends, takes too many "
      "steps, or depends on its own result, or ponyc can't tell whether a "
      "method of the one and a method of the other are ever chosen for the "
      "same types",
      6},
    {"val_class_with_own_literal",
      "interface I[A: Any val]\n"
      "  fun n(): String => \"I\"\n"
      "  fun m(): I[Array[A] val] val => object val is I[Array[A] val] end\n"
      "class val C\n"
      "  new val create() => None\n"
      "  fun n(): String => \"C\"\n"
      "  fun m(): I[Array[U8] val] val => object val is I[Array[U8] val] end\n"
      "actor Main\n"
      "  new create(env: Env) => C.m().m().n()\n",
      "cannot decide whether object literal[Array[U8 val] val] is a subtype "
      "of I[Array[U8 val] val], and the program uses both",
      3,
      "I[Array[U8 val] val] is here. The comparison never ends, takes too many "
      "steps, or depends on its own result, or ponyc can't tell whether a "
      "method of the one and a method of the other are ever chosen for the "
      "same types",
      7}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, "reach", errs));
    DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, 1));
    DO(check_frame_at_line(0, c.info_line, c.info));
  }
}
