#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include <type/assemble.h>
#include <type/typealias.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "ir"))
#define TEST_ERROR(src) DO(test_error(src, "expr"))


class RecursiveTypeAliasTest : public PassTest
{
protected:
  // Whether an `if` with a branch for each of the two members of the union that
  // `name` has as its type has one of them as its type.
  bool joins_to_one(const char* name)
  {
    ast_t* type = type_of(name);
    EXPECT_EQ(TK_UNIONTYPE, ast_id(type));
    ast_t* first = ast_child(type);
    ast_t* second = ast_sibling(first);
    ast_t* joined = type_union_complete(&opt,
      type_union_gather(&opt, first, second));
    bool one = ast_id(joined) == TK_NOMINAL;
    ast_free_unattached(joined);
    return one;
  }
};


TEST_F(RecursiveTypeAliasTest, MutualWithUnionBaseCase)
{
  // Mutual recursion through type parameters with a union base case in
  // the second alias.
  const char* src =
    "type B is Array[C]\n"
    "type C is (Array[B] | None)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, JsonLikePatternWithoutCollections)
{
  // The JSON-pattern shape using only Array (in builtin). Map needs
  // collections which the test fixture doesn't fully load.
  const char* src =
    "type JsonValue is (String | F64 | Bool | None | JsonArray)\n"
    "type JsonArray is Array[JsonValue]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasUsedAsParameterType)
{
  // A recursive alias as a method parameter type forces the type
  // through subtype, alias, viewpoint, and matchtype paths during
  // expression typechecking. Exercises the cycle-protection wrappers
  // beyond the legality pass.
  const char* src =
    "type Tree is (None | Array[Tree])\n"

    "class Walker\n"
    "  fun walk(t: Tree): None =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: Tree = None\n"
    "    Walker.walk(t)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasInClassField)
{
  // A recursive alias used as a class field type. Drives reach to
  // build a descriptor for Holder containing a Tree-typed field, and
  // drives codegen for the field's read into a local. The receiver
  // here is a concrete class (Holder) — for the alias-typed-receiver
  // path through gen_fieldptr, see FieldAccessOnAliasTypedReceiver.
  const char* src =
    "type Tree is (None | Array[Tree])\n"

    "class Holder\n"
    "  var t: Tree\n"
    "  new create() =>\n"
    "    t = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder = Holder\n"
    "    let value: Tree = h.t";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ChainedAliasToTuple)
{
  // type Pair is OtherPair; type OtherPair is (U64, U64). A two-level
  // alias chain resolving to a tuple. Several callers used to do a
  // single-level unfold and check ast_id == TK_NOMINAL or treat the
  // result as a tuple — chained aliases would silently miscompile.
  // Regression coverage for the unfold-chain fix.
  const char* src =
    "type Pair is OtherPair\n"
    "type OtherPair is (U64, U64)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Pair = (1, 2)\n"
    "    (let a, let b) = p\n"
    "    let other: Pair = (a, b)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ChainedAliasToClassConstructorCall)
{
  // type Foo is Bar; type Bar is C. Calling Foo.create() must resolve
  // through the chain to C.
  const char* src =
    "class C\n"
    "  new create() =>\n"
    "    None\n"

    "type Foo is Bar\n"
    "type Bar is C\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: Foo = Foo";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, AliasUsedAsTypeparamConstraintCompiles)
{
  // A type parameter constraint isn't part of an alias's body, so an alias
  // used as one forms no cycle.
  const char* src =
    "type ConstraintHelper is (String | None)\n"

    "class Box[A: ConstraintHelper]\n"
    "  new create() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, AliasReferencedFromArrowMethodReturnCompiles)
{
  // An alias on the right side of a viewpoint in a method signature.
  const char* src =
    "type ArrowAlias is (None | String)\n"

    "class C\n"
    "  fun ref viewof(): ArrowAlias =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ThreeAliasMutualRecursion)
{
  // Three-alias mutual recursion (size-3 SCC). Exercises Tarjan
  // bookkeeping that singletons and pairs don't.
  const char* src =
    "type A is (Array[B] | None)\n"
    "type B is (Array[C] | None)\n"
    "type C is (Array[A] | None)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, NonRecursiveAliasNotFalseFlagged)
{
  // Smoke: a trivial non-recursive alias must compile (legality pass
  // must not false-positive).
  const char* src =
    "type Plain is U64\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: Plain = 42";

  TEST_COMPILE(src);
}


// The next three tests pin the suggested fixes from the legality-pass
// error messages. The illegal forms live in badpony.cc; if the rule
// changes such that the suggested fix no longer compiles, the error
// text in pass/typealias_recursion.c::report_illegal_cycle has gone
// stale and these tests will catch it.

TEST_F(RecursiveTypeAliasTest, FixForDirectUnionSelfReference)
{
  // Illegal form: type A is (A | None).
  // Error suggests threading the recursion through a class's
  // type argument, e.g., 'Array[A]'.
  const char* src =
    "type A is (Array[A] | None)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(RecursiveTypeAliasTest, FixForRecursionThroughTuple)
{
  // Illegal form: type IntList is (None | (U32, IntList)).
  // Error suggests the same fix: thread through a class's type
  // argument. Replacing the tuple with Array[IntList] gives a finite
  // layout (different data structure than a list, but legal).
  const char* src =
    "type IntList is (None | Array[IntList])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(RecursiveTypeAliasTest, FixForRecursionWithoutBaseCase)
{
  // Illegal form: type A is Array[A].
  // Error suggests adding a non-recursive alternative in a union,
  // e.g., 'type A is (None | <body>)'.
  const char* src =
    "type A is (None | Array[A])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}

// In the next tests, the recursive alias's base case is in the body of a
// helper alias outside the group. The checks apply to the body with that
// helper expanded.

TEST_F(RecursiveTypeAliasTest, BaseCaseAcrossWrapAlias)
{
  // X expands to (None | Array[X]): None is a base case.
  const char* src =
    "type Wrap[T] is (None | Array[T])\n"
    "type X is Wrap[X]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(RecursiveTypeAliasTest, BaseCaseInUnionMembersThroughWrap)
{
  // X expands to ((None | Array[X]) | (String | Array[X])): None and String
  // are base cases.
  const char* src =
    "type WrapA[T] is (None | Array[T])\n"
    "type WrapB[T] is (String | Array[T])\n"
    "type X is (WrapA[X] | WrapB[X])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(RecursiveTypeAliasTest, MutualSccThroughWrapWithBaseCase)
{
  // A expands to (None | Array[B]) and B to (None | Array[A]): the group
  // {A, B} has None as a base case in either body.
  const char* src =
    "type Wrap[T] is (None | Array[T])\n"
    "type A is Wrap[B]\n"
    "type B is Wrap[A]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, PhantomTypeargInWrapAlias)
{
  // Wrap doesn't use T, so X expands to (None | Array[U64]): no
  // recursion.
  const char* src =
    "type Wrap[T] is (None | Array[U64])\n"
    "type X is Wrap[X]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, NestedWrapAliasesProvideBaseCase)
{
  // X expands through two helpers to (None | Array[X]).
  const char* src =
    "type Inner[T] is (None | Array[T])\n"
    "type Outer[T] is Inner[T]\n"
    "type X is Outer[X]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasUnderArrowViewpoint)
{
  // type A is (None | Array[box->A]). A appears as the RHS of an
  // arrow viewpoint inside Array's typearg. The legality pass accepts
  // this (A -> A constructive via Array, base case None in the
  // union). Two identical 'box -> A' assumptions must match, arrow
  // LHS cap leaves (TK_BOX, TK_ISO, TK_REF, etc.) included, or the
  // cycle in viewpoint_type recurses until stack exhaustion.
  const char* src =
    "type A is (None | Array[box->A])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasInMatchExpression)
{
  // type A is (None | Array[A] val). Pattern matching on a value of A
  // forces matchtype to compare the recursive union operand against
  // each pattern, many times per match. Coverage test: confirms
  // matchtype handles recursive unions without falling into infinite
  // recursion or rejecting correctly-typed pattern arms.
  const char* src =
    "type A is (None | Array[A] val)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A = None\n"
    "    match x\n"
    "    | None => None\n"
    "    | let arr: Array[A] val => None\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasUnderArrowViewpointAllCaps)
{
  // Same shape as RecursiveAliasUnderArrowViewpoint, broadened across every cap
  // leaf that can be a viewpoint: iso, trn, ref, val, box. Each leaf appears
  // once as an arrow LHS in a recursive alias. If type_assume_same drops a cap
  // kind, the co-inductive cycle in viewpoint_type fails to find a match and
  // recurses until stack exhaustion.
  const char* src =
    "type A1 is (None | Array[iso->A1])\n"
    "type A2 is (None | Array[trn->A2])\n"
    "type A3 is (None | Array[ref->A3])\n"
    "type A4 is (None | Array[val->A4])\n"
    "type A5 is (None | Array[box->A5])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, FieldAccessOnAliasTypedReceiver)
{
  // codegen/genreference.c::make_fieldptr asserts the receiver type
  // is TK_NOMINAL. deferred_reify reifies typeparams but doesn't
  // unfold typealiasrefs, so an alias-typed receiver (e.g.,
  // `let x: AliasInner = ...; x.value`) carried the TK_TYPEALIASREF
  // through to make_fieldptr and crashed. Regression test for the
  // assertion fire.
  const char* src =
    "class Inner\n"
    "  let value: U32 = 42\n"

    "type AliasInner is Inner\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: AliasInner = Inner\n"
    "    let v = x.value";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, FieldAssignmentOnAliasTypedReceiver)
{
  // A field can only be written through a receiver whose type is a class,
  // struct or actor. The receiver's type here is an alias for a class, so
  // field_receiver_cap in type/safeto.c has to unfold it.
  const char* src =
    "class Foo\n"
    "  var x: U32 = 0\n"

    "type AliasFoo is Foo\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f: AliasFoo = Foo\n"
    "    f.x = 42";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, EmbedFieldWithChainedAliasType)
{
  // The struct check in verify follows a two-link alias chain
  // (AliasA -> AliasB -> InnerStruct) to reach the embedded struct.
  const char* src =
    "struct InnerStruct\n"
    "  var x: U32 = 0\n"

    "type AliasA is AliasB\n"
    "type AliasB is InnerStruct\n"

    "struct Outer\n"
    "  embed inner: AliasA\n"
    "  new create() =>\n"
    "    inner = InnerStruct\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = Outer";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, JsonLikePatternWithNamedLeafAliases)
{
  // The canonical JSON-shape recursive alias, with each leaf type
  // given its own name. JsonEntity, JsonArray, and the leaves form a
  // 2-node SCC (JsonEntity, JsonArray) with non-recursive arms in the
  // entity union providing the base case. The named leaf aliases each
  // get their own graph node with no out-edges, exercising the SCC
  // analysis for non-recursive aliases mixed with a recursive cluster.
  // Map is omitted because the test fixture doesn't load collections.
  const char* src =
    "type JsonNull    is None\n"
    "type JsonBoolean is Bool\n"
    "type JsonString  is String\n"
    "type JsonNumber  is F64\n"
    "type JsonArray   is Array[JsonEntity]\n"

    "type JsonEntity is\n"
    "  ( JsonNull\n"
    "  | JsonBoolean\n"
    "  | JsonString\n"
    "  | JsonNumber\n"
    "  | JsonArray)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}




TEST_F(RecursiveTypeAliasTest, CompatTypeOnRecursiveAlias)
{
  // Forces is_compat_type to walk a recursive alias. Compatible/
  // incompatible cap pairing on a value typed by a recursive alias
  // recurses through the type's union members; the cycle base case
  // (return true) lets the analysis terminate.
  const char* src =
    "type R is (None | Array[R] val)\n"

    "primitive Probe\n"
    "  fun take(x: R val): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: R val = recover val None end\n"
    "    Probe.take(r)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, SafeAutorecoverOnRecursiveAlias)
{
  // Forces safe_to_autorecover to walk a recursive alias. The
  // autorecover check applies during method-call typecheck on an
  // iso receiver whose method takes a recursive-alias arg; cycle
  // protection (return true on cycle) keeps the recursion finite.
  const char* src =
    "type R is (None | Array[R])\n"

    "class Holder\n"
    "  fun ref take(x: R): None => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover iso Holder end\n"
    "    h.take(None)\n"
    "    consume h";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ApplyCapOnRecursiveAlias)
{
  // Forces apply_cap to walk a recursive alias. apply_cap is invoked
  // during typeparam capability rewriting; using a recursive alias
  // as a typearg routes through it. Cycle base case (return true) on
  // re-entry keeps the cap rewrite finite.
  const char* src =
    "type R is (None | Array[R])\n"

    "class Box[T: Any #read]\n"
    "  let value: T\n"
    "  new create(v: T) => value = v\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: R = None\n"
    "    let b: Box[R] = Box[R](r)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ConstraintCheckTerminatesOnRecursiveAlias)
{
  const char* src =
    "type R is (None | Array[R])\n"

    "class Holder[T: R #read]\n"
    "  let value: T\n"
    "  new create(v: T) => value = v\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder[R] = Holder[R](None)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, LongNonRecursiveAliasChainCompiles)
{
  // A bare alias chain of N links is legal Pony — there's no cycle,
  // PASS_TYPEALIAS_RECURSION accepts it. typealias_unfold must follow
  // the chain to its concrete tail without spurious failure regardless
  // of N.
  //
  // Regression coverage for two distinct bugs:
  // (1) A previous depth-counter implementation in typealias_unfold
  //     treated long non-cyclic chains as if they were cycles and
  //     aborted via pony_assert past 1024 hops.
  // (2) The iterative Tarjan in pass/typealias_recursion.c replaced a
  //     recursive form that blew the C stack at ~130k links on Linux
  //     with default 8 MB. 50k links exercises the iterative form well
  //     past the 1024 threshold and far enough into the recursive
  //     form's danger zone that a regression there would either crash
  //     here or come close enough that a modest bump would catch it.
  const size_t chain_len = 50000;

  std::string src;
  src.reserve(chain_len * 24);
  for(size_t i = 0; i < chain_len - 1; i++)
  {
    src += "type A";
    src += std::to_string(i);
    src += " is A";
    src += std::to_string(i + 1);
    src += "\n";
  }
  src += "type A";
  src += std::to_string(chain_len - 1);
  src += " is U64\n";

  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A0 = 5\n"
    "    None";

  TEST_COMPILE(src.c_str());
}


static std::string modified_alias_chain(size_t chain_len, const char* mod,
  const char* tail)
{
  std::string src;
  src.reserve(chain_len * 24);
  for(size_t i = 0; i < chain_len - 1; i++)
  {
    src += "type A";
    src += std::to_string(i);
    src += " is A";
    src += std::to_string(i + 1);
    src += mod;
    src += "\n";
  }
  src += "type A";
  src += std::to_string(chain_len - 1);
  src += " is ";
  src += tail;
  src += "\n";
  return src;
}

TEST_F(RecursiveTypeAliasTest, LongAliasedAliasChainCompiles)
{
  // Each link applies `!` to the next one's expansion: the innermost gives
  // String iso and the rest String iso!. The unfold follows the chain without
  // recursing once per link, so the C stack doesn't grow with the chain.
  std::string src = modified_alias_chain(50000, "!", "String iso^");
  src +=
    "primitive P\n"
    "  fun f(x: A0): String tag => x\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecursiveTypeAliasTest, LongEphemeralAliasChainCompiles)
{
  std::string src = modified_alias_chain(50000, "^", "String iso!");
  src +=
    "primitive P\n"
    "  fun f(x: A0): String tag => x\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src.c_str());
}


TEST_F(RecursiveTypeAliasTest, LongAliasedAliasChainWithCapabilityCompiles)
{
  // A capability on the chain's head goes on each link in turn, and each
  // link's kept ! then applies, without recursing once per link.
  std::string src = modified_alias_chain(50000, "!", "String iso^");
  src +=
    "primitive P\n"
    "  fun f(x: A0 iso): String tag => x\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecursiveTypeAliasTest, LongEphemeralAliasChainWithCapabilityCompiles)
{
  std::string src = modified_alias_chain(50000, "^", "String iso!");
  src +=
    "primitive P\n"
    "  fun f(x: A0 iso): String tag => x\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src.c_str());
}


TEST_F(RecursiveTypeAliasTest, DenseForwardDagInSccCompilesInBoundedTime)
{
  // Regression test for exponential-time DFS in the legality pass'
  // non-constructive cycle check (check_groups). Without 3-color
  // marking — a `done` set marked on pop, so already-explored subtrees
  // are skipped — the gray-only DFS re-explores every path from every
  // start, giving 2^V time on forward DAGs.
  //
  // Shape: a single SCC of N aliases. Each Ai has non-constructive
  // forward edges to A(i+1)..AN (an upper-triangular DAG of non-cons
  // edges) plus a constructive Array[A1] edge that pulls everything
  // into one SCC. The non-cons subgraph is acyclic, so the check must
  // accept — at N=32 the pre-fix DFS took ~52s standalone in the
  // legality pass alone, doubling every +2 increment in N. At N=60 a
  // regression would not finish.
  //
  // Bounded to PASS_TYPEALIAS_RECURSION because downstream passes
  // (expr in particular) do their own deep work on this many mutually-
  // recursive aliases that's unrelated to this regression.
  const size_t scc_size = 60;

  std::string src;
  for(size_t i = 1; i <= scc_size; i++)
  {
    src += "type A";
    src += std::to_string(i);
    src += " is (None | Array[A1]";
    for(size_t j = i + 1; j <= scc_size; j++)
    {
      src += " | A";
      src += std::to_string(j);
    }
    src += ")\n";
  }
  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  DO(test_compile(src.c_str(), "typealias_recursion"));
}


TEST_F(RecursiveTypeAliasTest, MutualSccCompilesInBoundedTime)
{
  // Regression test for compile-time DoS on small mutually-recursive
  // alias SCCs. A ring `type Ai is (None | Array[A((i+1) mod N)])`
  // forces the type checker to walk the SCC repeatedly while proving
  // is_subtype on the resulting Array nominals. An assumption matcher
  // (type_assume_same in `src/libponyc/type/type_assume.c`) that
  // re-entered the full subtype machinery via `is_eqtype` on every
  // typearg comparison made the cost grow exponentially in N.
  //
  // Before the fix, N=3 took about 35 s in this test framework, and
  // standalone ponyc did not finish N=4 in 90 s. At N=12 a regression
  // would not finish. `let x: A0 = None` makes the reach pass walk the
  // SCC.
  //
  // For the related bounded-time regression on recursive *generic
  // interfaces* (drifting same-def chains, ponylang/ponyc#1216), see
  // BadPonyTest.RecursiveGenericInterfaceDoesNotHang in badpony.cc.
  // That shape is bounded by the divergence guard in guard_stops_pair
  // rather than by structural cycle detection in type_assume_same.
  const size_t scc_size = 12;

  std::string src;
  for(size_t i = 0; i < scc_size; i++)
  {
    src += "type A";
    src += std::to_string(i);
    src += " is (None | Array[A";
    src += std::to_string((i + 1) % scc_size);
    src += "])\n";
  }
  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A0 = None\n"
    "    None";

  TEST_COMPILE(src.c_str());
}


// Smoke coverage of cap-correct subtype outcomes on recursive aliases: these
// tests pin the user-visible compile outcomes for a few cap pairs against a
// recursive alias. The assumption stack rarely sees the same nominal queried
// at different cap pairs on these shapes, so they don't test whether
// assumptions compare capabilities.

TEST_F(RecursiveTypeAliasTest, RecursiveAliasValToBoxCompiles)
{
  // val <: box. Passing a `Tree val` where `Tree box` is expected
  // must compile.
  const char* src =
    "type Tree is (None | Array[Tree])\n"

    "class Sink\n"
    "  fun take(t: Tree box) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: Tree val = None\n"
    "    Sink.take(v)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasValToIsoRejected)
{
  // val is not <: iso. Passing a `Tree val` where `Tree iso` is
  // expected must reject.
  const char* src =
    "type Tree is (None | Array[Tree])\n"

    "class Sink\n"
    "  fun take(t: Tree iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: Tree val = None\n"
    "    Sink.take(v)";

  TEST_ERROR(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasIsoToValRejected)
{
  // Aliasing an iso doesn't yield a val. Passing an aliased `Tree iso`
  // where `Tree val` is expected must reject.
  const char* src =
    "type Tree is (None | Array[Tree])\n"

    "class Sink\n"
    "  fun take(t: Tree val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: Tree iso = recover iso Array[Tree] end\n"
    "    Sink.take(i)";

  TEST_ERROR(src);
}


TEST_F(RecursiveTypeAliasTest, RecursiveAliasRefToBoxCompiles)
{
  // ref <: box. Passing a `Tree ref` where `Tree box` is expected
  // must compile.
  const char* src =
    "type Tree is (None | Array[Tree])\n"

    "class Sink\n"
    "  fun take(t: Tree box) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Tree ref = Array[Tree]\n"
    "    Sink.take(r)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ChainedRecursiveAliasValToBoxCompiles)
{
  // Deeper shape: the recursion threads through a chained alias to a
  // generic. Exercises the cycle stack across more frames than the
  // single-level Tree shape.
  const char* src =
    "type Wrap[A] is Array[A]\n"
    "type R is (None | Wrap[R])\n"

    "class Sink\n"
    "  fun take(t: R box) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: R val = None\n"
    "    Sink.take(v)";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, ChainedRecursiveAliasValToIsoRejected)
{
  // Same chained shape, cap-incompatible direction.
  const char* src =
    "type Wrap[A] is Array[A]\n"
    "type R is (None | Wrap[R])\n"

    "class Sink\n"
    "  fun take(t: R iso) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: R val = None\n"
    "    Sink.take(v)";

  TEST_ERROR(src);
}


TEST_F(RecursiveTypeAliasTest, GenericAliasWithNumberLiteralCompiles)
{
  // Keep the number literals: the compiler infers each one's type from the
  // type the generic aliases stand for.
  const char* sources[] =
  {
    "type Q1[X] is X\n"
    "type Q2[X] is X\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Q2[Q1[U32]] = 42\n"
    "    let y: U32 = x",

    "type B[Y] is Y\n"
    "type A[X] is B[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A[U32] = 42\n"
    "    let y: U32 = x",

    "type P[A, B] is (A | B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: P[U32, U32] = 42\n"
    "    let y: U32 = x",

    "type W[X] is (X | U8)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: W[U8] = 42\n"
    "    let y: U8 = x",

    "type Q1[X] is X\n"
    "type P[A, B] is (A | B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: P[Q1[U32], Q1[U32]] = 42\n"
    "    let y: U32 = x",

    "type Q2[X] is X\n"
    "type P[A, B] is (A | B)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Q2[P[U32, U32]] = 42\n"
    "    let y: U32 = x",

    "type V[A] is box->A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: V[U32] = 42\n"
    "    let y: U32 = x",

    "type Q[X] is X\n"
    "type E[A] is A^\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Q[E[Q[U32]]] = 42\n"
    "    let y: U32 = x",

    "type Q[X] is X\n"
    "type E[A] is A!\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Q[E[Q[U32]]] = 42\n"
    "    let y: U32 = x",
  };

  for(auto src : sources)
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src);
  }
}


// The recursion rules apply to an alias's body as if every alias outside
// the recursive group were expanded. A helper alias's type parameter is
// replaced by its argument before the checks apply.

#define TEST_NO_TYPEARG_ERROR(src) \
  { const char* errs[] = {"can't be infinitely recursive", NULL}; \
    const char* frame_strs[] = {"must thread through a class's type argument", \
      NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "expr", errs, frames)); }

#define TEST_NO_BASE_CASE_ERROR(src) \
  { const char* errs[] = {"can't be infinitely recursive", NULL}; \
    const char* frame_strs[] = {"add a non-recursive alternative", NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "expr", errs, frames)); }

#define TEST_GROWING_ERROR(src, alias) \
  { const char* errs[] = {"type alias '" alias "' can't be infinitely " \
      "recursive: its type arguments grow at each level of the recursion", \
      NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define MAIN_SRC \
  "actor Main\n" \
  "  new create(env: Env) =>\n" \
  "    None"

TEST_F(RecursiveTypeAliasTest, HelperWithBareUseInsideClassTypeArgument)
{
  // T expands to (None | Array[(T | U32)]). W uses X bare, but G passes X
  // inside Array's type argument, so the recursion is behind a pointer.
  TEST_COMPILE(
    "type W[X] is (X | U32)\n"
    "type G[X] is Array[W[X]]\n"
    "type T is (None | G[T])\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, ClassTypeArgumentPassedToHelperWithBareUse)
{
  // T expands to (None | (Array[T] | U32)).
  TEST_COMPILE(
    "type W[X] is (X | U32)\n"
    "type F[X] is W[Array[X]]\n"
    "type T is (None | F[T])\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, NestedApplicationsOfOneHelper)
{
  // T expands to (None | Array[((T | U32) | U32)]) and Node to
  // (Array[(Node | None)] | None). Both have a base case on the cycle.
  TEST_COMPILE(
    "type W[X] is (X | U32)\n"
    "type G[X] is Array[W[W[X]]]\n"
    "type T is (None | G[T])\n"
    "type Opt[X] is (X | None)\n"
    "type Tree[X] is Opt[Array[Opt[X]]]\n"
    "type Node is Tree[Node]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, RecursiveHelperThatSwapsItsTypeArguments)
{
  // R passes its type arguments in swapped order. T expands to
  // (None | U32 | Array[R[T, U32]]), and R[T, U32] to
  // (None | T | Array[R[U32, T]]).
  TEST_COMPILE(
    "type R[X, Y] is (None | X | Array[R[Y, X]])\n"
    "type T is R[U32, T]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, HelperUsedTwiceWithDifferentArguments)
{
  // Choose[T, U32] expands to (T | U32), which is a base case on the cycle.
  TEST_COMPILE(
    "type Choose[A, B] is (A | B)\n"
    "type T is Array[(Choose[T, T] | Choose[T, U32])]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, ArgumentForUnusedTypeParameterIsNotRecursion)
{
  // Phantom[T] expands to U32, so it is the base case of T.
  TEST_COMPILE(
    "type Phantom[X] is U32\n"
    "type T is (Phantom[T] | Array[T])\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, RecursiveAliasWithUnionInClassTypeArgument)
{
  // T expands to Array[(None | T | Array[T])].
  TEST_COMPILE(
    "type G[X] is Array[(None | X | Array[X])]\n"
    "type T is G[T]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = Array[(None | T | Array[T])]\n"
    "    t.push(None)");
}

TEST_F(RecursiveTypeAliasTest, HelperTypeParameterIsNotABaseCase)
{
  // T expands to Array[(T | Array[T])]. W's X is replaced by T, so the
  // union in W has no member that doesn't refer to T.
  TEST_NO_BASE_CASE_ERROR(
    "type W[X] is (X | Array[X])\n"
    "type T is Array[W[T]]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, HelperTypeParameterIsNotABaseCaseAfterTwoHops)
{
  // T expands to Array[(T | Array[T])].
  TEST_NO_BASE_CASE_ERROR(
    "type W[X] is (X | Array[X])\n"
    "type G[X] is Array[W[X]]\n"
    "type T is G[T]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, NoBaseCaseInsideHelperClassTypeArgument)
{
  // T expands to Array[(T | Array[T])].
  TEST_NO_BASE_CASE_ERROR(
    "type G[X] is Array[(X | Array[X])]\n"
    "type T is G[T]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, UnionInArgumentForUnusedTypeParameter)
{
  // T expands to Array[T]. The union is an argument that Drop discards.
  TEST_NO_BASE_CASE_ERROR(
    "type Drop[X, Y] is Array[X]\n"
    "type T is Drop[T, (None | U32)]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, UnionBesideTheCycleIsNotABaseCase)
{
  // (U8 | None) is not on the cycle through Array[Bad].
  TEST_NO_BASE_CASE_ERROR(
    "type Bad is (Array[Bad], (U8 | None))\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, BaseCaseOnAnyCycleOfTheAlias)
{
  // The union (None | T) is on a cycle of T, so T has a base case even
  // though the first tuple element is a cycle without one.
  TEST_COMPILE(
    "type T is (Array[T], Array[(None | T)])\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, GroupMemberTypeParameterCountsAsWritten)
{
  // A is in the group, so the check reads its type parameter X as written,
  // and (X | B) is a base case, even though B's argument for X is B. The
  // recursion passes through Array's type argument.
  TEST_COMPILE(
    "type A[X] is Array[(X | B)]\n"
    "type B is A[B]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, GroupBoundTypeParameterBesideABaseCase)
{
  TEST_COMPILE(
    "type A[X] is Array[(X | None | B)]\n"
    "type B is A[B]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, CycleThroughViewpointLeftSide)
{
  // V[T] expands to T->U32. A cycle through a viewpoint never passes
  // through a class's type argument.
  TEST_NO_TYPEARG_ERROR(
    "type V[X] is X->U32\n"
    "type T is (V[T] | Array[T])\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, CycleThroughViewpointLeftSideBesideABaseCase)
{
  TEST_NO_TYPEARG_ERROR(
    "type V[X] is X->Array[U8] ref\n"
    "type L is (None | Array[U8] | V[L])\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, GrowingCycleThroughViewpointLeftSide)
{
  // L[U8] contains L[Array[U8]]->U32, which contains L[Array[Array[U8]]],
  // and so on. The cycle through the viewpoint is reported, and the check
  // doesn't unfold L to find it.
  TEST_NO_TYPEARG_ERROR(
    "type L[X] is (None | X | Array[L[X]] | L[Array[X]]->U32)\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, ViewpointLeftSideHelperIsNotUnfoldedEarly)
{
  // U isn't a type parameter, so V's body U->X is not a valid viewpoint. The
  // flatten pass reports that after the recursion check, and the recursion
  // check must not unfold V first.
  const char* errs[] = {"only 'this', refcaps, and type parameters can be "
    "viewpoints", NULL};
  DO(test_expected_errors(
    "type U is (String ref | None)\n"
    "type V[X] is U->X\n"
    MAIN_SRC, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, RenamingHelperInsideGroupMemberTypeArgument)
{
  // Id[X] is X, so L[Id[X]] is L[X]: the type argument doesn't grow.
  // Reification replaces Id[...] by the type it renames, so instantiating L
  // reaches L[U8] again instead of L[Id[U8]], L[Id[Id[U8]]], and so on.
  const char* srcs[] = {
    "type Id[X] is X\n"
    "type L[X] is (None | X | Array[L[Id[X]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[U8] = Array[L[U8]]\n"
    "    match l\n"
    "    | let a: Array[L[U8]] => a.push(U8(1))\n"
    "    end",

    "type Id[X] is X\n"
    "type L[X] is (None | Array[Id[L[Id[X]]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[U8] = Array[L[U8]]\n"
    "    match l\n"
    "    | let a: Array[L[U8]] => a.push(None)\n"
    "    end",

    "type Id1[X] is Id2[X]\n"
    "type Id2[X] is X\n"
    "type L[X] is (None | X | Array[L[Id1[X]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[U8] = Array[L[U8]]\n"
    "    match l\n"
    "    | let a: Array[L[U8]] => a.push(U8(1))\n"
    "    end",

    "type Id[X] is X\n"
    "type Id1[X] is Id[Id[X]]\n"
    "type L[X] is (None | X | Array[L[Id1[X]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[U8] = Array[L[U8]]\n"
    "    match l\n"
    "    | let a: Array[L[U8]] => a.push(U8(1))\n"
    "    end",

    "type Id[X] is X\n"
    "type L[X] is (None | X | Array[L[Id[Id[X]]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[U8] = Array[L[U8]]\n"
    "    match l\n"
    "    | let a: Array[L[U8]] => a.push(U8(1))\n"
    "    end",

    "type Snd[A, B] is B\n"
    "type L[X] is (None | X | Array[L[Snd[U8, X]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[String] = None\n"
    "    match l\n"
    "    | let a: Array[L[String]] => a.push(\"x\")\n"
    "    end"
  };

  for(auto src : srcs)
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src);
  }
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentsThatCirculateUnchanged)
{
  // Permutations, concrete types, and a larger type that never feeds back
  // into the type parameter it came from give finitely many types.
  TEST_COMPILE(
    "type R[X, Y] is (None | X | Y | Array[R[Y, X]])\n"
    "type C[X] is (None | X | Array[C[U8]])\n"
    "type P[X, Y] is (None | X | Y | Array[P[X, Array[X]]])\n"
    "type A[X] is (None | X | Array[B[Array[X]]])\n"
    "type B[Y] is (None | Y | Array[A[U8]])\n"
    "type N[X] is (X | Array[N[N[None]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: R[U8, String] = None\n"
    "    let c: C[String] = None\n"
    "    let p: P[U8, String] = None\n"
    "    let a: A[U8] = None\n"
    "    let n: N[U8] = U8(1)");
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentGrowsInAClass)
{
  // L[U8] contains L[Array[U8]], which contains L[Array[Array[U8]]], ...
  TEST_GROWING_ERROR(
    "type L[X] is (None | X | Array[L[Array[X]]])\n"
    MAIN_SRC, "L");
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentGrowsInAUnion)
{
  TEST_GROWING_ERROR(
    "type L[X] is (None | X | Array[L[(X | U8)]])\n"
    MAIN_SRC, "L");
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentGrowsInsideAGroupMember)
{
  // M isn't expanded, so its type arguments count as written: M[U8] contains
  // M[M[U8]], which contains M[M[M[U8]]], ...
  TEST_GROWING_ERROR(
    "type M[X] is (None | Array[M[M[X]]])\n"
    MAIN_SRC, "M");
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentGrowsAcrossTheGroup)
{
  // A[U8] contains B[Array[U8]], which contains A[Array[U8]], ...
  TEST_GROWING_ERROR(
    "type A[X] is (None | X | Array[B[Array[X]]])\n"
    "type B[Y] is (None | Y | Array[A[Y]])\n"
    MAIN_SRC, "A");
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentGrowsThroughAHelper)
{
  // W[X] expands to Array[X], so L[W[X]] is L[Array[X]].
  TEST_GROWING_ERROR(
    "type W[X] is Array[X]\n"
    "type L[X] is (None | X | Array[L[W[X]]])\n"
    MAIN_SRC, "L");
}

TEST_F(RecursiveTypeAliasTest, ManyHelperLevelsCheckInBoundedTime)
{
  // Each level refers to the level below twice: 2^50 paths from the top
  // alias to the bottom one. A check that followed every path would not
  // finish.
  std::string src = "type V0[X] is (None | Array[X])\n";
  for(int i = 1; i <= 50; i++)
  {
    src += "type V" + std::to_string(i) + "[X] is (V" + std::to_string(i - 1)
      + "[X] | V" + std::to_string(i - 1) + "[X])\n";
  }
  src += "type T is V50[T]\n";
  src += MAIN_SRC;

  DO(test_compile(src.c_str(), "typealias_recursion"));
}

TEST_F(RecursiveTypeAliasTest, SelfReferenceInsideConstructiveWrapArgCompiles)
{
  // L refers to itself only inside Array, so it is legal.
  const char* src =
    "type H[Y] is (None | Array[Y])\n"
    "type L[X] is H[L[X]]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[U8] = None\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, NestedSameAliasInUnusedSlotCompiles)
{
  // Sel ignores its second type parameter, so Ok does not refer to
  // itself.
  const char* src =
    "type Sel[X, Y] is (X | U32)\n"
    "type F[X] is Sel[U8, Sel[X, U8]]\n"
    "type Ok is F[Ok]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: Ok = U8(1)\n"
    "    None";

  TEST_COMPILE(src);
}


TEST_F(RecursiveTypeAliasTest, NestedSameAliasInsideClassTypeargCompiles)
{
  const char* src =
    "type W[X] is (X | U32)\n"
    "type F[X] is W[W[X]]\n"
    "type T is (None | Array[F[T]])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = None\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(RecursiveTypeAliasTest, TypeParameterWithCapabilityCirculatesUnchanged)
{
  // A capability or ^/! on the type parameter doesn't grow the type.
  TEST_COMPILE(
    "type L1[X: Any val] is (None | X | Array[L1[X val]])\n"
    "type L2[X: Any val] is (None | X | Array[L2[X^]])\n"
    "type L3[X] is (None | X | Array[L3[X!]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: L1[String] = None\n"
    "    let b: L2[String] = None\n"
    "    let c: L3[String ref] = None\n"
    "    match a\n"
    "    | let x: Array[L1[String val]] => x.push(None)\n"
    "    end");
}

TEST_F(RecursiveTypeAliasTest, UnusedHelperArgumentDoesNotGrow)
{
  // Drop[U8, Array[X]] is U8, so L's type argument doesn't contain X.
  TEST_COMPILE(
    "type Drop[A, B] is A\n"
    "type L[X] is (None | X | Array[L[Drop[U8, Array[X]]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l: L[String] = None");
}

TEST_F(RecursiveTypeAliasTest, ModifiedRenamingReferenceGrows)
{
  // Id[X] val isn't replaced by X val as the group is instantiated: a
  // capability on an alias reference applies to the body before the type
  // arguments are substituted. So L's type argument grows as written:
  // L[Id[Id[U8] val] val], and so on.
  TEST_GROWING_ERROR(
    "type Id[X] is X\n"
    "type L[X: Any val] is (None | X | Array[L[Id[X] val]])\n"
    MAIN_SRC, "L");
}

TEST_F(RecursiveTypeAliasTest, RenamingChainWithCapabilityIsNotARenaming)
{
  // Id2[X] is Id[X] val, which has a capability, so Id2 isn't a renaming
  // and L's type argument grows: L[Id2[Id2[U8]]], and so on.
  TEST_GROWING_ERROR(
    "type Id[X] is X\n"
    "type Id2[X] is Id[X] val\n"
    "type L[X] is (None | X | Array[L[Id2[X]]])\n"
    MAIN_SRC, "L");
}

TEST_F(RecursiveTypeAliasTest, CollapsingHelperIsNotARenaming)
{
  // F[X, X] expands to (X | X), a union, not X on its own.
  TEST_GROWING_ERROR(
    "type F[A, B] is (A | B)\n"
    "type L[X] is (None | X | Array[L[F[X, X]]])\n"
    MAIN_SRC, "L");
}

TEST_F(RecursiveTypeAliasTest, GrowthErrorNamesTheTypeParameter)
{
  // B passes Array[Y] to A, which passes it back to B as Y.
  const char* errs[] = {"type alias 'A' can't be infinitely recursive: its "
    "type arguments grow at each level of the recursion", NULL};
  const char* frame_strs[] = {
    "this type argument contains 'Y', and the recursion passes it back as "
    "'Y'",
    "pass a type parameter unchanged, or a type that doesn't contain one",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  DO(test_expected_error_frames(
    "type A[X] is (None | X | Array[B[X]])\n"
    "type B[Y] is (None | Y | Array[A[Array[Y]]])\n"
    MAIN_SRC, "expr", errs, frames));
}

TEST_F(RecursiveTypeAliasTest, GrowthThroughADefaultTypeArgument)
{
  // L[Y] is L[Y, Array[Y]]: the default grows the second type argument.
  const char* errs[] = {"type alias 'L' can't be infinitely recursive: its "
    "type arguments grow at each level of the recursion", NULL};
  const char* frame_strs[] = {
    "this type argument contains 'Y', and the recursion passes it back as "
    "'Y'",
    "this reference uses that type argument as a default",
    "pass a type parameter unchanged, or a type that doesn't contain one",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  DO(test_expected_error_frames(
    "type L[X, Y = Array[X]] is (None | X | Array[L[Y]])\n"
    MAIN_SRC, "expr", errs, frames));
}

TEST_F(RecursiveTypeAliasTest, HelperPathsFoundAfterTheHelperIsWalked)
{
  // T is D[T], which expands to Array[(T | Array[D[T]])]: no base case. D's
  // use of Y is known only once E's body is walked.
  TEST_NO_BASE_CASE_ERROR(
    "type D[Y] is Array[E[Y]]\n"
    "type E[Z] is (Z | Array[D[Z]])\n"
    "type T is D[T]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, UnionBesideTheCycleInAHelper)
{
  // T expands to (Array[T], (U8 | None)), and (U8 | None) is not a union
  // with a member that depends on T.
  TEST_NO_BASE_CASE_ERROR(
    "type H[X] is (Array[X], (U8 | None))\n"
    "type T is H[T]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, UnfoldInsideAnUnfoldOfTheSameReferences)
{
  // Unfolding T reaches G[T]. Reifying G's body compares V[T] with None,
  // which unfolds V[T] to T!, then G[T] again, inside the first unfold. Each
  // unfold looks for a cycle in its own chain only.
  TEST_COMPILE(
    "type V[X] is X!\n"
    "type G[X] is Array[(None | V[X] | X)]\n"
    "type T is G[T]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = Array[(None | V[T] | T)]\n"
    "    t.push(None)");
}

TEST_F(RecursiveTypeAliasTest, ViewpointLeftSideDependsOnTheGroup)
{
  // V[T] is T->U32, which depends on T, so (T | V[T]) has no member that
  // doesn't depend on T.
  TEST_NO_BASE_CASE_ERROR(
    "type V[X] is X->U32\n"
    "type T is Array[(T | V[T])]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, UnionOnViewpointLeftSideIsNotABaseCase)
{
  // V[(None | T)] is (None | T)->U32. A union on the left side of a
  // viewpoint only contributes a capability.
  TEST_NO_BASE_CASE_ERROR(
    "type V[X] is X->U32\n"
    "type T is Array[V[(None | T)]]\n"
    MAIN_SRC);
}

TEST_F(RecursiveTypeAliasTest, GrowingArgumentOffTheCycleBesideACycle)
{
  // Y has a cycle of its own through P[X, Y], but the larger argument
  // Array[X] for Y never comes back to X.
  TEST_COMPILE(
    "type P[X, Y] is (None | X | Y | Array[P[X, Y]] | Array[P[X, Array[X]]])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: P[U8, String] = None");
}

TEST_F(RecursiveTypeAliasTest, RenamingInsideAUnionDoesNotGrow)
{
  // Each level instantiates C with (None | Id[A]), which is (None | A), so
  // the union reaches the same type instead of nesting deeper.
  TEST_COMPILE(
    "type Id[X] is X\n"
    "class C[A]\n"
    "  new create() => None\n"
    "  fun f(again: Bool) =>\n"
    "    if again then C[(None | Id[A])].f(false) end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[U8].f(true)");
}

TEST_F(RecursiveTypeAliasTest, LongRenamingChainCompiles)
{
  // A0[X] renames X through 20,000 aliases. Replacing a renaming reference
  // takes the renamed type argument directly, without unfolding the chain.
  const size_t chain_len = 20000;
  std::string src;

  for(size_t i = 0; i < chain_len - 1; i++)
  {
    src += "type A" + std::to_string(i) + "[X] is A" + std::to_string(i + 1)
      + "[X]\n";
  }

  src += "type A" + std::to_string(chain_len - 1) + "[X] is X\n";
  src +=
    "class C[T]\n"
    "  fun f(x: A0[T]): T => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: A0[U64] = C[U64].f(5)";

  TEST_COMPILE(src.c_str());
}

TEST_F(RecursiveTypeAliasTest, GrowthCheckOnALongGroupInBoundedTime)
{
  // A ring of 2,000 aliases whose larger type arguments never come back to
  // the type parameter they came from. Finding which arguments are on a
  // cycle takes one pass over the ring.
  const int n = 2000;
  std::string src;

  for(int i = 0; i < n; i++)
  {
    std::string next = std::to_string((i + 1) % n);
    src += "type A" + std::to_string(i) + "[X, Y] is (None | X | Y | Array[A"
      + next + "[X, Y]] | Array[A" + next + "[U8, Array[X]]])\n";
  }

  src += MAIN_SRC;

  DO(test_compile(src.c_str(), "typealias_recursion"));
}

TEST_F(RecursiveTypeAliasTest, ChainThroughRepeatingUnionCompilesInBoundedTime)
{
  // G repeats X in a union, so each link reaches the next through more than
  // one member of the union: 2^28 paths from T0 to T28. A compile that
  // followed every path would not finish.
  std::string src = "type G[X] is (X | None | Array[X])\n";

  for(int i = 0; i < 28; i++)
  {
    src += "type T" + std::to_string(i) + " is G[T" + std::to_string(i + 1)
      + "]\n";
  }

  src += "type T28 is U8\n";
  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: T0 = None";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(RecursiveTypeAliasTest,
  RecursiveInterfaceWithTypeArgumentCapabilitiesCompilesInBoundedTime)
{
  // Each method's result is C at another capability of one type argument,
  // so checking C[String tag, String tag] <: I[String tag, String tag]
  // reaches 36 pairs, and a search that checked each pair again on every
  // path to it would take time factorial in the number of methods.
  std::string iface = "interface I[P0, P1]\n";
  std::string cls = "class C[P0, P1]\n  new create() => None\n";
  const char* caps[] = {"iso", "trn", "ref", "val", "box", "tag"};

  for(const char* cap : caps)
  {
    std::string c(cap);
    iface += "  fun m0_" + c + "(): I[String " + c + ", P1]\n";
    iface += "  fun m1_" + c + "(): I[P0, String " + c + "]\n";
    cls += "  fun m0_" + c + "(): C[String " + c + ", P1] => C[String " + c
      + ", P1]\n";
    cls += "  fun m1_" + c + "(): C[P0, String " + c + "] => C[P0, String "
      + c + "]\n";
  }

  std::string src = iface + cls +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I[String tag, String tag] = C[String tag, String tag]";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(RecursiveTypeAliasTest, TwoChainsThroughOneUnionCompileInBoundedTime)
{
  // Each link's union holds the next link of both chains, so the two chains
  // reach each other at every link: 2^12 paths from T0 to the end.
  // At 12 links, a compile that unfolds each reference once per path still
  // finishes, so this test checks only the result. The test
  // ChainThroughRepeatingUnionCompilesInBoundedTime covers that cost.
  // TODO: compile time still doubles with each link of this shape
  // (ponylang/ponyc#7457). Once that is fixed, add links until a compile
  // that followed every path would not finish.
  std::string src = "type G[X, Y] is (X | Y | None)\n";

  for(int i = 0; i < 12; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    src += "type T" + n + " is G[T" + next + ", V" + next + "]\n";
    src += "type V" + n + " is G[V" + next + ", T" + next + "]\n";
  }

  src += "type T12 is U8\ntype V12 is U16\n";
  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: T0 = None";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(RecursiveTypeAliasTest, UnionMembersThroughOneAliasStayDistinct)
{
  // W[U8] and W[String], and W[U8] val and W[U8] ref, unfold to different
  // types, so each union keeps both members. Two references written the same
  // unfold to the same type, so (W[U8] | W[U8] | None) has one of them.
  TEST_COMPILE(
    "type W[X] is Array[X]\n"
    "type G[X, Y] is (X | Y | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: G[W[U8], W[String]] = Array[String]\n"
    "    let b: G[W[U8], W[String]] = Array[U8]\n"
    "    let c: G[W[U8] val, W[U8] ref] = recover val Array[U8] end\n"
    "    let d: G[W[U8] val, W[U8] ref] = Array[U8]\n"
    "    let e: G[W[U8], W[U8]] = Array[U8]");
}

TEST_F(RecursiveTypeAliasTest, UnionOfThreeInATypeArgument)
{
  // The flatten pass expands J while it's still working on the inner union.
  const char* members[] =
  {
    "J | U8 | String", "U8 | J | String", "U8 | String | J",
    "J | U8 | String | Bool", "(J | U8) | (String | Bool)",
    "U8 | (String | J)"
  };

  for(const char* m : members)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(m);

    std::string src =
      "type J is (None | Array[(" + std::string(m) + ")])\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let j: J = Array[(" + std::string(m) + ")]\n"
      "    match j\n"
      "    | None => None\n"
      "    | let a: Array[(" + std::string(m) + ")] => a.push(U8(1))\n"
      "    end\n";

    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(RecursiveTypeAliasTest, IntersectionOfThreeInATypeArgument)
{
  const char* src =
    "interface I\n"
    "interface I2\n"
    "interface G[T: Any #any]\n"
    "type J is (I & G[((J & I & I2) | None)])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let j: (J | None) = None";

  const char* errs[] =
    {"type alias 'J' can't contain itself inside an intersection type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, StructInAUnionOfThreeInATypeArgument)
{
  const char* src =
    "struct S\n"
    "type J is (None | Array[(J | U8 | S)])\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] =
    {"S ref is a struct, so it can't be a member of a union type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, TwoViewsOfATypeWithARecursiveAliasInAUnion)
{
  TEST_COMPILE(
    "type L is (String iso | K[(None | L)])\n"
    "type A is K[(None | L)]\n"
    "class val K[T: Any #any]\n"
    "class C\n"
    "  fun f(a: (box->A | A)): A => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None");
}

TEST_F(RecursiveTypeAliasTest, UnionOfViewsFromADefaultTypeArgument)
{
  TEST_COMPILE(
    "class C\n"
    "  fun f(a: P[A]) => None\n"
    "class val K[T: Any #any = (None | L)]\n"
    "class P[X: Any #any, Y: Any #any = (box->X | X)]\n"
    "type L is (String iso | K)\n"
    "type A is K\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None");
}

TEST_F(RecursiveTypeAliasTest, EqualRecursiveAliasesInAUnion)
{
  // L and M name equal types, with the members in another order. So the two
  // members of the union are equal.
  TEST_COMPILE(
    "type L is (String iso | K[(None | L)])\n"
    "type M is (K[(M | None)] | String iso)\n"
    "class val K[T: Any #any]\n"
    "class C\n"
    "  fun f(a: (box->K[(None | L)] | K[(None | M)])): K[(M | None)] => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None");
  EXPECT_TRUE(joins_to_one("a"));
}

TEST_F(RecursiveTypeAliasTest, DifferentRecursiveAliasesInAUnion)
{
  // K's method doesn't use T, so all of K's types are equivalent, and only the
  // type arguments can keep two members apart. Those of L and M differ below
  // the first level. Those of L and N don't differ.
  const char* src =
    "type L is (String iso | K[(None | L)])\n"
    "type M is (String iso | K[(None | K[(U8 | M)])])\n"
    "type N is (K[(N | None)] | String iso)\n"
    "interface val K[T: Any #any]\n"
    "  fun k(): U8\n"
    "class C\n"
    "  fun f(two: (box->K[(None | L)] | K[(None | M)]),\n"
    "    one: (box->K[(None | L)] | K[(None | N)])) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
  EXPECT_FALSE(joins_to_one("two"));
  EXPECT_TRUE(joins_to_one("one"));
}

TEST_F(RecursiveTypeAliasTest, IntersectionsOfEqualRecursiveAliasesInAUnion)
{
  TEST_COMPILE(
    "interface I\n"
    "interface G[T: Any #any]\n"
    "type L is G[(L | None)]\n"
    "type M is G[(None | M)]\n"
    "class val K[T: Any #any]\n"
    "class C\n"
    "  fun f(a: (box->K[(I & L)] | K[(I & M)])): K[(M & I)] => a\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None");
  EXPECT_TRUE(joins_to_one("a"));
}

TEST_F(RecursiveTypeAliasTest, EqualRecursiveAliasesOfLambdaTypesInAUnion)
{
  // The recursion goes through the signature of a lambda type. The generic
  // lambda types name their own type parameters.
  TEST_COMPILE(
    "type L is (None | {[X: Any #any]((L | U8), X)} val)\n"
    "type M is ({[X: Any #any]((U8 | M), X)} val | None)\n"
    "interface val K[T: Any #any]\n"
    "  fun k(): U8\n"
    "class C\n"
    "  fun f(a: (box->K[(None | L)] | K[(None | M)])) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None");
  EXPECT_TRUE(joins_to_one("a"));
}

TEST_F(RecursiveTypeAliasTest, LargeUnionsWithAnAliasInEachMember)
{
  // A isn't recursive, so opening it in each member costs nothing extra, and
  // the comparison stays below the limit for its work.
  std::string forward;
  std::string backward;
  std::string src = "type A is (U8 | String)\n";

  for(int i = 0; i < 60; i++)
  {
    std::string p = "P" + std::to_string(i);
    std::string member = "K[(A | (U16, U16, " + p + "))]";
    std::string sep = (i > 0) ? " | " : "";
    src += "primitive " + p + "\n";
    forward = forward + sep + member;
    backward = member + sep + backward;
  }

  src +=
    "class val K[T: Any #any]\n"
    "class val W[T: Any #any]\n"
    "primitive G\n"
    "  fun g[T: Any val](x: T, y: T): T => x\n"
    "class C\n"
    "  fun f(a: W[(" + forward + ")], b: W[(" + backward + ")]) =>\n"
    "    G.g(a, b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(RecursiveTypeAliasTest, LargeTupleWithAnAliasInEachElement)
{
  // The comparison of two elements costs the same however many elements it has
  // already compared, so the whole comparison stays below the limit for its
  // work.
  std::string a;
  std::string b;
  std::string src;

  for(int i = 0; i < 250; i++)
  {
    std::string n = std::to_string(i);
    std::string sep = (i > 0) ? ", " : "";
    src += "primitive P" + n + "\n"
      "type A" + n + " is (U8 | P" + n + ")\n"
      "type B" + n + " is (P" + n + " | U8)\n";
    a += sep + "K[A" + n + "]";
    b += sep + "K[B" + n + "]";
  }

  src +=
    "class val K[T: Any #any]\n"
    "class val W[T: Any #any]\n"
    "primitive G\n"
    "  fun g[T: Any val](x: T, y: T): T => x\n"
    "class C\n"
    "  fun f(a: W[(" + a + ")], b: W[(" + b + ")]) =>\n"
    "    G.g(a, b)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(RecursiveTypeAliasTest, InheritedGuardsWithLargeUnionsInBoundedTime)
{
  // The number of pairs of members to compare is the square of the number of
  // members. The time to look up a pair must not grow with it.
  std::string forward;
  std::string backward;
  std::string src;

  for(int i = 0; i < 150; i++)
  {
    std::string p = "P" + std::to_string(i);
    std::string member = "K[(U8 | " + p + ")]";
    std::string sep = (i > 0) ? " | " : "";
    src += "primitive " + p + "\n";
    forward = forward + sep + member;
    backward = member + sep + backward;
  }

  src +=
    "class val K[T: Any #any]\n"
    "trait T1\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: (" + forward + ")\n"
    "trait T2\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: (" + backward + ")\n"
    "trait T3 is (T1 & T2)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  DO(test_compile(src.c_str(), "expr"));
}

TEST_F(RecursiveTypeAliasTest, InheritedGuardWithARecursiveAlias)
{
  // Both traits inherit the same specialization, so C gets it once.
  const char* guards[] =
    {"Array[(None | J)] val", "(None | J)", "J", "W[J]", "G[(N & I)]"};

  for(const char* g : guards)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(g);

    std::string src =
      "interface val I\n"
      "interface val G[X: Any #any]\n"
      "type J is (String | Array[(None | J)] val)\n"
      "type W[X: Any #any] is (Array[(X | W[X])] val | None)\n"
      "type N is G[(N | None)]\n"
      "trait T\n"
      "  fun f[A: Any val](): U8 => 0\n"
      "  fun f[A: Any val](): U8 iftype A <: " + std::string(g) + " => 1\n"
      "trait T1 is T\n"
      "trait T2 is T\n"
      "class C is (T1 & T2)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    None";

    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(RecursiveTypeAliasTest, InheritedGuardsWithEqualRecursiveAliases)
{
  // J and L name equal types, so T3 inherits one specialization.
  TEST_COMPILE(
    "type J is (String | Array[(None | J)] val)\n"
    "type L is (Array[(L | None)] val | String)\n"
    "trait T1\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: Array[(None | J)] val\n"
    "trait T2\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: Array[(None | L)] val\n"
    "trait T3 is (T1 & T2)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None");
}

TEST_F(RecursiveTypeAliasTest, InheritedGuardsWithDifferentRecursiveAliases)
{
  // J and L differ below the first level.
  const char* src =
    "type J is (String | Array[(None | J)] val)\n"
    "type L is (Array[((L | U8) | None)] val | String)\n"
    "trait T1\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: Array[(None | J)] val\n"
    "trait T2\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: Array[(None | L)] val\n"
    "trait T3 is (T1 & T2)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  const char* errs[] =
    {"provided types have different iftype specializations of method 'f', "
      "local unguarded method and specialization required", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfIsTheSameTypeAsItsBody)
{
  // Declared before and after its use.
  const std::string alias = "type S is (Array[Array[box->S]] | String)\n";
  const std::string rest =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: S): (Array[Array[box->S]] | String) => a\n"
    "  fun g(a: (Array[Array[box->S]] | String)): S => a\n"
    "  fun h(a: Array[Array[(Array[Array[box->S]] box | String)]]): S => a\n";

  const std::string sources[] = {alias + rest, rest + alias};

  for(const std::string& src : sources)
  {
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "ir"));
  }
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfIsNotDropped)
{
  // The innermost type is S where it has to be box->S.
  const char* src =
    "type S is (None | Array[Array[box->S]])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: Array[Array[(None | Array[Array[S]] box)]]): S =>\n"
    "    a\n"
    "  fun g(a: S): (None | Array[Array[(None | Array[Array[S]] box)]]) =>\n"
    "    a\n";

  const char* errs[] =
    {"function body isn't the result type",
      "function body isn't the result type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInMatchPattern)
{
  TEST_COMPILE(
    "type S is (Array[Array[box->S]] | String)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    f(\"\")\n"
    "    try g(Array[box->S])? end\n"
    "  fun f(a: S): U8 =>\n"
    "    match \\exhaustive\\ a\n"
    "    | let x: Array[Array[box->S]] => 1\n"
    "    | let s: String => 2\n"
    "    end\n"
    "  fun g(a: Array[box->S]): U8 ? =>\n"
    "    match \\exhaustive\\ a(0)?\n"
    "    | let x: Array[Array[box->S]] box => 1\n"
    "    | let s: String => 2\n"
    "    end");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfAsATypeArgument)
{
  // A type argument that has the viewpoint is the type of a field, a result and
  // an array element.
  TEST_COMPILE(
    "type S is (W[val->S] | None)\n"
    "class W[X: Any #any]\n"
    "  let x: X\n"
    "  new create(x': X) => x = consume x'\n"
    "  fun get(): this->X => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let w = W[val->S](None)\n"
    "    let r: val->S = w.get()\n"
    "    let v: val->S = w.x\n"
    "    let s: Array[val->S] = [None; r; v]\n"
    "    for e in s.values() do\n"
    "      let t: val->S = e\n"
    "    end");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInInheritedGuards)
{
  // The guards write one type in two ways. With S in place of `box->S`, they
  // are two types.
  const std::string before =
    "type S is (None | Array[box->S])\n"
    "class W[X: Any #any]\n"
    "trait T1\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: W[box->S] val\n"
    "trait T2\n"
    "  fun f[A: Any val](): U8\n"
    "  fun f[A: Any val](): U8 iftype A <: W[(None | Array[";
  const std::string after =
    "] box)] val\n"
    "trait T3 is (T1 & T2)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  DO(test_compile((before + "box->S" + after).c_str(), "expr"));

  TearDown();
  SetUp();
  const char* errs[] =
    {"provided types have different iftype specializations of method 'f', "
      "local unguarded method and specialization required", NULL};
  DO(test_expected_errors((before + "S" + after).c_str(), "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInInferredTypeArguments)
{
  // The arguments have one type, written in two ways. In the last function, a
  // member of a union is a viewpoint that leads back to the same union.
  TEST_COMPILE(
    "type S is (None | Array[box->S])\n"
    "type M is (String | W[(box->M | C)] box)\n"
    "class C\n"
    "class W[X: Any #any]\n"
    "primitive H\n"
    "  fun two[A: Any #any](x: A, y: A): None => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: W[box->S], b: W[(Array[box->S] box | None)]) =>\n"
    "    H.two(a, b)\n"
    "  fun g(a: W[(box->S | String)],\n"
    "    b: W[(None | Array[box->S] box | String)])\n"
    "  =>\n"
    "    H.two(b, a)\n"
    "  fun h(a: W[box->(W[(C | box->M)] box | String)],\n"
    "    b: W[(String | W[(box->M | C)] box)])\n"
    "  =>\n"
    "    H.two(a, b)");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfThroughGenericAlias)
{
  // L puts its type argument into the type arguments of Array.
  TEST_COMPILE(
    "type L[X: Any #any] is Array[X]\n"
    "type S is (U8 | L[box->S])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[box->S] = [U8(1)]\n"
    "    let b: Array[box->S] = Array[box->S]\n"
    "    b.push(a)\n"
    "  fun f(a: box->S): (U8 | L[box->S] box) => a");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOfTypeParameterOnRecursiveAlias)
{
  // In g and h, the types are the same once the viewpoints are opened.
  TEST_COMPILE(
    "type S is (U8 | Array[S])\n"
    "class C[A: String #read]\n"
    "  fun f() =>\n"
    "    let b: Array[A->S] = Array[A->S]\n"
    "  fun g(a: Array[A->S] ref): Array[A->(U8 | Array[S])] ref => a\n"
    "  fun h(a: Array[A->(U8 | Array[S])] ref): Array[A->S] ref => a\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOfTupleWithRecursiveAlias)
{
  // T is a recursive alias of a tuple, so `box->T` stays as written. A
  // viewpoint of a tuple that is written out applies to each element.
  TEST_COMPILE(
    "type S is (U8 | Array[box->T])\n"
    "type T is (S, U8)\n"
    "class W[X: Any #any]\n"
    "class V[X: Any #any]\n"
    "  fun ref f(w: (W[box->(S, X)] | None)): U8 =>\n"
    "    match w\n"
    "    | let x: W[((U8 | Array[box->T] box), U16)] => 1\n"
    "    else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Array[box->T]\n"
    "    a.push((a, 1))\n"
    "    g(W[box->T])\n"
    "    h(W[box->T])\n"
    "    V[U16].f(None)\n"
    "  fun f(a: Array[box->(S, S)], b: Array[(None | val->(S, U8))]) => None\n"
    "  fun g[A: Any #any](w: W[(A, U8)]) => None\n"
    "  fun h(w: W[(box->S, U8)]) => None");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInPatternThatNeverMatches)
{
  const char* src =
    "type S is (U8 | Array[box->S])\n"
    "class W[X: Any #any]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: S) =>\n"
    "    match a\n"
    "    | let x: Array[S] => None\n"
    "    end\n"
    "  fun g(a: (W[box->S] | None)) =>\n"
    "    match a\n"
    "    | let x: W[S] => None\n"
    "    end\n";

  const char* errs[] =
    {"this pattern can never match", "this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfAfterViewpointOfTypeParameter)
{
  // `A->S` is `A->box->S` in the type arguments of the union that it gives.
  TEST_COMPILE(
    "type S is (U8 | Array[box->S])\n"
    "type G[T: Any #any] is (U8 | Array[T->G[T]])\n"
    "class C[A: String #read]\n"
    "  fun f(a: Array[A->S]): Array[A->(U8 | Array[box->S])] => a\n"
    "  fun g(p: G[A]): (U8 | Array[A->G[A]]) => p\n"
    "  fun h(p: Array[A->G[A]] ref): Array[(A->U8 | A->Array[A->G[A]])] => p\n"
    "  fun i(p: Array[A->G[A]] ref): Array[A->(U8 | Array[A->G[A]])] => p\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, ViewpointsOnAliasesThatNameEachOtherInTuples)
{
  // Each alias names all three through a viewpoint, so expanding every
  // viewpoint as far as it goes triples the number of types at each level.
  TEST_COMPILE(
    "type S0 is (U8 | Array[(box->S0, box->S1, box->S2)])\n"
    "type S1 is (U8 | Array[(box->S1, box->S2, box->S0)])\n"
    "type S2 is (U8 | Array[(box->S2, box->S0, box->S1)])\n"
    "class W[X: Any #any]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: W[box->S0] = W[box->S1]\n"
    "    let b: W[S0] = W[S1]\n"
    "    let o: Any ref = a\n"
    "    match o | let x: W[S1] => None end");
}

// The parameters have the same type, so the error is about the body, which only
// A has.
TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInMethodsOfTwoTraits)
{
  const char* src =
    "type S is (U8 | Array[box->S])\n"
    "class W[X: Any #any]\n"
    "trait A\n"
    "  fun f(x: W[box->S]): U8 => 1\n"
    "trait B\n"
    "  fun f(x: W[(U8 | Array[box->S] box)]): U8\n"
    "class C is (A & B)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] =
    {"method 'f' is provided both with and without a body, local "
    "disambiguation required", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInDefaultTypeArgument)
{
  // The default type argument of Df is filled in before the names in M are
  // resolved if M comes later.
  const std::string use =
    "class C\n"
    "  fun f(a: Df[box->M]): Df[box->M, W[box->M]] => a\n"
    "class W[X: Any #any]\n"
    "class Df[X: Any #any, Y: Any #any = W[X]]\n";
  const std::string alias =
    "type M is (String iso | Array[box->M] ref)\n";
  const std::string main =
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE((use + alias + main).c_str());
  TearDown();
  SetUp();
  TEST_COMPILE((alias + use + main).c_str());
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInUnionOrTupleTypeArgument)
{
  // An element or a field is stored and traced by what each member is.
  TEST_COMPILE(
    "type S is (U8 | Array[box->S])\n"
    "class W[X: Any #any]\n"
    "class F[X: Any #any]\n"
    "  var x: X\n"
    "  new create(x': X) => x = consume x'\n"
    "  fun ref f(y: X): Array[(X | None)] => [consume y; None]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Array[(box->S | None)]\n"
    "    a.push(None)\n"
    "    let b = Array[(String, (val->S | None))]\n"
    "    b.push((\"\", None))\n"
    "    let c = W[((box->S | None), U8)]\n"
    "    let d = F[box->S](U8(1))\n"
    "    d.f(U8(2))\n"
    "    let e: Iterator[(box->S | None)] = [None; U8(1)].values()");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnTupleAsArrayElement)
{
  // The literal needs the members of the tuple.
  TEST_COMPILE(
    "type S is (U8 | Array[T])\n"
    "type T is (box->S, U8)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[(box->S, U8)] = [(1, 2)]\n"
    "    let b: Array[box->(box->S, U8)] = [([(1, 3)], 2)]");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnTupleIsInferred)
{
  // W's type argument is the same viewpoint in the argument and the parameter.
  TEST_COMPILE(
    "type S is (U8 | Array[S])\n"
    "class W[X: Any #any]\n"
    "class C\n"
    "  fun f(w: W[(U16, box->(S, U16))]) => g(w)\n"
    "  fun g[A: Any #any](w: W[(U16, (A, U16))] box) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnTupleIsNotAnFFIResult)
{
  const char* src =
    "use @foo[box->T]()\n"
    "type S is (U8 | Array[box->T])\n"
    "type T is (S, U8)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = @foo()";

  const char* errs[] = {"an FFI function cannot return a tuple", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnUnionAsArrayElement)
{
  // The interface isn't generic, so nothing fills in the Iterator's type
  // argument.
  TEST_COMPILE(
    "type S is (U8 | Array[box->S])\n"
    "interface I\n"
    "  fun values(): Iterator[box->(S, U8)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[box->(S | String)] = [1; \"\"]\n"
    "    let b: Iterator[box->(S | String)] = [1].values()\n"
    "    let c: I = [(U8(1), 1)]");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnUnionOfTwoArrayElements)
{
  const char* src =
    "type S is (U8 | Array[S])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Array[box->(S | String)] | Array[(U8, U8)]) = [1]";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnUnionAfterRedundantMember)
{
  // Dropping a redundant member compares `C box` with the viewpoint.
  TEST_COMPILE(
    "type S is (U8 | Array[S])\n"
    "class W[X: Any #any]\n"
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: W[(C box | box->(S | C))] = W[box->(S | C)]");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnGenericAliasInInferredParameter)
{
  TEST_COMPILE(
    "class P[X: Any #any, Y: Any #any]\n"
    "type N[X: Any #any] is P[X, (None | N[X])]\n"
    "primitive H\n"
    "  fun f[A: Any val](w: Array[box->N[A]]) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    H.f(Array[box->N[U16]])");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnStructInNullablePointer)
{
  TEST_COMPILE(
    "struct St[X: Any #any]\n"
    "  var x: USize = 0\n"
    "type R is St[(None | Array[box->R])]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Array[NullablePointer[box->R]]\n"
    "    a.push(NullablePointer[box->R].none())\n"
    "    let b =\n"
    "      recover val\n"
    "        let s = recover val St[(None | Array[box->R])] end\n"
    "        NullablePointer[val->R](s)\n"
    "      end\n"
    "    f(b)\n"
    "  be f(x: NullablePointer[val->R] val) => None");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnStructIsNotATypeArgument)
{
  const char* src =
    "struct St[X: Any #any]\n"
    "type R is St[(None | Array[box->R])]\n"
    "class W[X: Any #any]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = W[box->R]";

  const char* errs[] = {"a struct cannot be used as a type argument", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnGenericAliasNeverMatches)
{
  const char* src =
    "type N[X: Any #any] is Array[(X | box->N[X])]\n"
    "class W[X: Any #any]\n"
    "class V[X: Any #any]\n"
    "  fun ref f(w: (W[box->N[X]] | None)): U8 =>\n"
    "    match w\n"
    "    | let x: W[Array[(X | box->N[X])]] => 1\n"
    "    else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {"this pattern can never match", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnGenericAliasInGuardThatNeverHolds)
{
  // W's type arguments in the guard and in K are different classes, so K gets
  // the body without a guard.
  const std::string start =
    "type N[X: Any #any] is Array[(X | box->N[X])]\n"
    "class O[X: Any #any]\n"
    "class W[X: Any #any]\n"
    "trait T[X: Any #any, Y: Any #any]\n"
    "  fun d(): U8 => 1\n";
  const std::string end =
    "actor Main\n"
    "  new create(env: Env) => K[U8].d()";

  TEST_COMPILE((start +
    "  fun d(): U8 iftype X <: W[O[Y] box]\n"
    "class K[Y: Any #any] is T[W[box->N[Y]], Y]\n" + end).c_str());
  TearDown();
  SetUp();
  TEST_COMPILE((start +
    "  fun d(): U8 iftype X <: W[box->N[Y]]\n"
    "class K[Y: Any #any] is T[W[O[Y] box], Y]\n" + end).c_str());
}

TEST_F(RecursiveTypeAliasTest, ViewpointOfViewpointAsArrayElement)
{
  TEST_COMPILE(
    "type S is (None | Array[box->val->S])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[box->val->S] = [None]\n"
    "    let b: Iterator[box->val->S] = [None].values()");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnConstructableMembersInDeadBranch)
{
  // The branch never runs, so S can be a union there. Each member still has to
  // be a class that can be constructed.
  TEST_COMPILE(
    "interface I\n"
    "  new ref create()\n"
    "class K[X: Any #any]\n"
    "  new ref create() => None\n"
    "class L\n"
    "  new ref create() => None\n"
    "type S[X: Any #any] is (K[(X | Array[ref->S[X]])] | L)\n"
    "class W[X: I ref]\n"
    "class C\n"
    "class B[A: C box]\n"
    "  fun f() =>\n"
    "    iftype A <: C tag then\n"
    "      let x: (W[ref->S[A]] | None) = None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInUniqueCapture)
{
  // Capturing an iso needs a check that no other type in the operand matches.
  // `box->` is the same in every instantiation, so the check can be sure.
  TEST_COMPILE(
    "type S is (U8 | Array[box->S])\n"
    "class W[X: Any #any]\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: (W[box->S] iso | W[U16])): U8 =>\n"
    "    match consume a\n"
    "    | let x: W[box->S] iso => 1\n"
    "    | let y: W[U16] => 2\n"
    "    end\n"
    "  fun g(a: (W[S] iso | W[U16])): U8 =>\n"
    "    match consume a\n"
    "    | let x: W[S] iso => 1\n"
    "    | let y: W[U16] => 2\n"
    "    end\n"
    "  fun h(a: Any iso): U8 =>\n"
    "    match consume a\n"
    "    | let x: W[box->S] iso if i(x) => 1\n"
    "    | let y: W[U16] iso => 2\n"
    "    else 3 end\n"
    "  fun i(x: W[box->S] tag): Bool => false");
}

TEST_F(RecursiveTypeAliasTest, ViewpointOnItselfInBareLambdaBranches)
{
  // The branches have one type only if the parameters are stored the same way.
  TEST_COMPILE(
    "type S is (U8 | Array[S])\n"
    "class W[X: Any #any]\n"
    "actor Main\n"
    "  new create(env: Env) => g(true)\n"
    "  fun g(c: Bool) =>\n"
    "    let f =\n"
    "      if c then\n"
    "        @{(x: W[box->S]): U8 => 1}\n"
    "      else\n"
    "        @{(x: W[(U8 | Array[S] box)]): U8 => 2}\n"
    "      end\n"
    "    f(W[box->S])");
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentFromLaterAlias)
{
  // Late leads to Node, which has a default to fill in too.
  const char* defaults[] = {"X!", "iso->X", "ref->X"};

  for(const char* pair : defaults)
  {
    for(const char* node : defaults)
    {
      TearDown();
      SetUp();
      std::string src =
        std::string("class Pair[X: Any #any, Y: Any #any = ") + pair + "]\n"
        "class C\n"
        "  fun f(a: Pair[Late]) => None\n"
        "type Late is (None | Node[Late])\n"
        "class Node[X: Any #any, Y: Any #any = " + node + "]\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentFromLaterAliasIsChecked)
{
  // `(iso->Late)^` can be ephemeral, so `Any #any` doesn't accept it.
  const char* alias = "type Late is (None | Array[Late])\n";
  const char* rest =
    "class Pair[X: Any #any, Y: Any #any = X^]\n"
    "class C\n"
    "  fun f(a: Pair[iso->Late]) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";
  const char* errs[] = {"type argument is outside its constraint", NULL};
  std::string first = std::string(alias) + rest;
  std::string last = std::string(rest) + alias;

  DO(test_expected_errors(first.c_str(), "expr", errs));
  TearDown();
  SetUp();
  DO(test_expected_errors(last.c_str(), "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentIsViewpointFromLaterViewpoint)
{
  TEST_COMPILE(
    "class C\n"
    "  fun f(a: P[box->J]): P[box->J, iso->(box->J)] => a\n"
    "  fun g(a: P[ref->J]) => let b: P[J] = a\n"
    "class P[X: Any #any, Y: Any #any = iso->X]\n"
    "class Node[X: Any #any, Y: Any #any = X!]\n"
    "type J is (Node[J] | U8)\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentIsTheWrittenType)
{
  // The names pass can't reduce `trn->J` yet when it fills in Z. The `!` is for
  // all of that viewpoint: `trn->(J!)` is another type.
  TEST_COMPILE(
    "class C\n"
    "  fun f(a: P[J]): P[J, trn->J, Alias[trn->J]] => a\n"
    "  fun g(a: P[J, trn->J, Alias[trn->J]]): P[J] => a\n"
    "class P[X: Any #any, Y: Any #any = trn->X, Z: Any #any = Y!]\n"
    "type J is (U8 | String iso | Array[J])\n"
    "type Alias[X: Any #any] is X!\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentsStackModifiers)
{
  // An alias reference holds only one `!` or `^`, and none after a capability.
  const char* alias = "type Late is (None | Node[Late])\n";
  const char* args[] = {"Late", "Late!", "Late ref", "(Late ref | None)",
    "(Late ref, Late!)", "iso->Late"};
  const char* defaults[] =
    {"X!, Z: Any #any = Y^", "Array[X!], Z: Any #any = X!"};

  for(const char* arg : args)
  {
    for(const char* def : defaults)
    {
      std::string rest = std::string("class P[X: Any #any, Y: Any #any = ") +
        def + "]\n"
        "class Node[X: Any #any, Y: Any #any = " + def + "]\n"
        "class C\n"
        "  fun f(a: P[" + arg + "]) => None\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(rest);
      TearDown();
      SetUp();
      TEST_COMPILE((alias + rest).c_str());
      TearDown();
      SetUp();
      TEST_COMPILE((rest + alias).c_str());
    }
  }
}

TEST_F(RecursiveTypeAliasTest, ModifiedRenamingInDefaultTypeArgumentDoesNotGrow)
{
  // Each level passes on `A!`, and `(A!)!` is `A!`.
  const char* bodies[] = {
    "type L[A: Any #any, B: Any #any = A!] is (None | Array[L[Id[B]]])\n",
    "type L[A: Any #any, B: Any #any = A!] is (None | Array[L[Id[Id[B]]]])\n",
    "type L[A: Any #any, B: Any #any = A!, D: Any #any = A!] is\n"
    "  (None | Array[L[Id[D]]])\n",
    "type L[A: Any #any, B: Any #any = A!, D: Any #any = B!] is\n"
    "  (None | Array[L[Id[D]]])\n",
    "type L[A: Any #any, B: Any #any = A!] is (None | Array[L[Id[B] box]])\n",
    "type L[A: Any #any, B: Any #any = A!] is\n"
    "  (None | Array[L[Id[Id[B] ref]]])\n",
    "type L[A: Any #any, B: Any #any = A!] is (None | Array[L[Al[B] ref]])\n",
    "type L[A: Any #any, B: Any #any = A!] is (None | Array[L[Drop[B]]])\n"};

  for(const char* body : bodies)
  {
    SCOPED_TRACE(body);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string(body) +
      "type Id[X: Any #any] is X\n"
      "type Al[X: Any #any] is X!\n"
      "type Drop[X: Any #any] is String iso\n"
      "class C\n"
      "  fun f(a: L[String]) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str());
  }
}

TEST_F(RecursiveTypeAliasTest, WrittenModifierUnderADefaultStepDoesNotGrow)
{
  // `(Id[X]!)!` is `X!`, so the type arguments stay the same after one level.
  const char* args[] = {"Aliased[Id[X]!]", "Aliased[Id[Id[X]]!]",
    "Aliased[Id[X!]!]", "Aliased[Aliased[Id[X]!]]"};

  for(const char* arg : args)
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    TEST_COMPILE((std::string("type R[X: Any #any] is (X | Array[R[") + arg +
      "]])\n"
      "type Id[X: Any #any] is X\n"
      "type Aliased[X: Any #any, Y: Any #any = X!] is Y\n"
      "class C\n"
      "  fun f(a: R[String]) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str());
  }
}

TEST_F(RecursiveTypeAliasTest, IllegalAliasUnderAModifiedRenaming)
{
  const char* args[] = {"Late", "Late!", "Late ref", "(Late ref | None)"};
  const char* errs[] =
    {"type alias 'Late' can't be infinitely recursive (cycle: Late -> Late)",
    NULL};

  for(const char* arg : args)
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    DO(test_expected_errors((std::string("type U is P[Id[") + arg + "]]\n"
      "class P[X: Any #any, Y: Any #any = X!]\n"
      "type Id[X: Any #any] is X\n"
      "type Late is (Late | None)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str(), "expr", errs));
  }
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentUsesEarlierDefault)
{
  TEST_COMPILE(
    "class E\n"
    "  fun f(a: P[K]) => None\n"
    "class P[X: Any #any, Y: Any #any = G[X!], Z: Any #any = ref->Y]\n"
    "type K is (D iso | Array[K] iso)\n"
    "type G[Y: Any #any] is (Y | D)\n"
    "class D\n"
    "actor Main\n"
    "  new create(env: Env) => None");
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentThatNeedsItselfInAlias)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any = Array[Late]]\n"
    "type Late is G\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] =
    {"type alias 'Late' can't be infinitely recursive (cycle: Late -> Late)",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentThatNeedsItself)
{
  const char* src =
    "class C\n"
    "  fun f(a: P[Late]) => None\n"
    "class P[X: Any #any, Y: Any #any = X->String]\n"
    "class G[T: Any #any = G]\n"
    "type Late is G\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"default type argument for 'T' depends on itself",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentLeadsBackToItsAlias)
{
  // Each `T!` that unfolds Late in the names pass gives a K without type
  // arguments, which needs the defaults again.
  const char* src =
    "class K[T: Any #any = Late, S: Any #any = T!]\n"
    "class C\n"
    "  fun f(a: K) => None\n"
    "type Late is K\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] =
    {"type alias 'Late' can't be infinitely recursive (cycle: Late -> Late)",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentsInAChainOfAliases)
{
  // Each level has the level below three times. A walk that visits all of them
  // doesn't end.
  for(bool reverse : {false, true})
  {
    SCOPED_TRACE(reverse ? "reversed" : "in order");
    std::string aliases = "type T0 is (None | Array[T0])\n";

    for(int i = 1; i <= 24; i++)
    {
      std::string alias = "type T" + std::to_string(i) + " is (None | P[T" +
        std::to_string(i - 1) + " ref])\n";
      aliases = reverse ? (alias + aliases) : (aliases + alias);
    }

    TearDown();
    SetUp();
    TEST_COMPILE((aliases +
      "class P[X: Any #any, Y: Any #any = X!, Z: Any #any = Y!]\n"
      "class C\n"
      "  fun f(a: P[T24]) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str());
  }
}


TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentsInTheDefinitionsOfAChain)
{
  // Each alias uses the next one twice. The compiler runs out of memory if it
  // opens a definition that already has the next ones in it. The code for a
  // tuple with this many elements would need too much memory too, so stop
  // before that.
  for(const char* member : {"T", "Id[T]"})
  {
    for(bool reverse : {false, true})
    {
      SCOPED_TRACE(std::string(member) + (reverse ? " reversed" : ""));
      std::string aliases = "type T24 is String iso\n";

      for(int i = 23; i >= 0; i--)
      {
        std::string next = member;
        next.insert(next.find('T') + 1, std::to_string(i + 1));
        std::string alias = "type T" + std::to_string(i) + " is (" + next +
          ", P[" + next + "])\n";
        aliases = reverse ? (aliases + alias) : (alias + aliases);
      }

      TearDown();
      SetUp();
      DO(test_compile((aliases +
        "type Id[X: Any #any] is X\n"
        "class P[X: Any #any, Y: Any #any = X!]\n"
        "class C\n"
        "  fun f(a: P[T0]) => None\n"
        "actor Main\n"
        "  new create(env: Env) => None\n").c_str(), "expr"));
    }
  }
}


TEST_F(RecursiveTypeAliasTest, ErrorShowsADefaultTypeArgumentAsItsType)
{
  // The compiler records the `!` of a default on `ref->(Late ref)` for a while.
  const char* src =
    "class P[X: Any #any, Y: Any #any = X!]\n"
    "class C\n"
    "  fun f(a: P[Late ref]): U8 => a\n"
    "type Late is (None | Array[Late])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  const char* frame[] = {"function return type: U8 val",
    "function body type: P[Late ref, Late ref] ref^",
    "P[Late ref, Late ref] ref^ is not a subtype of U8 val", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}


TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentGivesNoWayOutOfARecursion)
{
  const char* errs[] =
    {"type alias 'Late' can't be infinitely recursive (cycle: Late -> Late)",
    NULL};

  for(const char* def : {"X!", "Array[X]", "Array[X!]"})
  {
    SCOPED_TRACE(def);
    std::string rest = std::string("class Foo[X: Any #any, Y: Any #any = ") +
      def + "]\n"
      "class C\n"
      "  fun f(a: Late) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    TearDown();
    SetUp();
    DO(test_expected_errors(
      (rest + "type Late is (Foo[Late] | Array[Late])\n").c_str(), "expr",
      errs));
    TearDown();
    SetUp();
    TEST_COMPILE(
      (rest + "type Late is (None | Foo[Late] | Array[Late])\n").c_str());
  }
}


TEST_F(RecursiveTypeAliasTest, DefaultTypeArgumentLeadsBackThroughACapability)
{
  const char* defaults[] = {"Late ref", "Late!"};
  const char* errs[] =
    {"type alias 'Late' can't be infinitely recursive (cycle: Late -> Late)",
    NULL};

  for(const char* def : defaults)
  {
    SCOPED_TRACE(def);
    TearDown();
    SetUp();
    DO(test_expected_errors((std::string("class K[T: Any #any = ") + def +
      ", S: Any #any = T!]\n"
      "class C\n"
      "  fun f(a: K) => None\n"
      "type Late is K\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str(), "expr", errs));
  }
}

TEST_F(RecursiveTypeAliasTest, WrittenUnionIsNotAViewpointInDefaultTypeArgument)
{
  // The compiler can put a union on the left side of a viewpoint when it fills
  // in a default, but a program can't.
  const char* src =
    "class C\n"
    "  fun f(a: P[U8]) => None\n"
    "class P[X: Any #any, Y: Any #any = J->String]\n"
    "type J is (None | Array[J])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] =
    {"only 'this', refcaps, and type parameters can be viewpoints", NULL};
  DO(test_expected_errors(src, "expr", errs));
}


// Aliases that don't use a type argument.
#define UNUSED_ARG_ALIASES \
  "type D[X, Y] is (Y | None)\n" \
  "type Second[X, Y] is Y\n" \
  "type A1[X] is (None | Array[A1[X]])\n" \
  "type Drop[X] is None\n"

static size_t count_nodes(ast_t* ast)
{
  size_t count = 1;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    count += count_nodes(child);

  return count;
}

TEST_F(RecursiveTypeAliasTest, UnfoldingDoesNotGrow)
{
  // The compiler can't finish the later passes if these get larger each time.
  // So this unfolds them itself.
  const char* defs[] =
  {
    "type T[X] is Array[(T[D[X, U8]] | None)]\n",
    "type T[X] is Array[(T[D[X, U8]] | X)]\n",
    "type T[X] is Array[(T[A1[X]] | None)]\n",
    "type T[X] is Array[(S[D[X, U8]] | None)]\n"
    "type S[X] is Array[(T[D[X, U16]] | None)]\n",
    "type T[X: (T1 | U8)] is Array[(S[E[X]] | None)]\n"
    "type S[X: (T1 | U16)] is Array[(T[E[X]] | None)]\n"
    "type E[X: (T1 | U8 | U16)] is T1\n"
  };

  for(const char* def : defs)
  {
    SCOPED_TRACE(def);
    TearDown();
    SetUp();
    DO(test_compile((std::string(UNUSED_ARG_ALIASES "trait T1\n") + def +
      "type Start is T[U8]\n").c_str(), "typealias_recursion"));

    // The first member of the union in the Array is the next reference.
    ast_t* type = ast_dup(typealias_body(lookup_type("Start")));
    size_t largest = 0;

    for(int i = 0; i < 20; i++)
    {
      ASSERT_ID(TK_TYPEALIASREF, type);
      ast_t* unfolded = typealias_unfold(type);
      ast_free_unattached(type);
      ASSERT_ID(TK_NOMINAL, unfolded);
      type = ast_dup(ast_child(ast_child(ast_childidx(unfolded, 2))));
      ast_free_unattached(unfolded);

      if(i < 4)
        largest = (count_nodes(type) > largest) ? count_nodes(type) : largest;
      else
        ASSERT_LE(count_nodes(type), largest);
    }

    ast_free_unattached(type);
  }
}


// An alias that changes the capability of its type parameter keeps a recursive
// alias as a reference. If it opened that, the type would double with each
// level, and comparing two of the types would never end.
TEST_F(RecursiveTypeAliasTest, ChangedTypeArgumentDoesNotGrow)
{
  static const struct
  {
    int levels;
    const char* body;
    const char* arg;
  } cases[] =
  {
    {2, "(X | Box[Y!])", "R"},
    {3, "(X | Box[Y!])", "R"},
    {3, "(X | Box[Y^])", "R"},
    {3, "(X | Box[Y tag])", "R"},
    {3, "(X | (Box[Y!], U8))", "R"},
    {3, "(X | Box[Y!] | Box[Box[Y!]])", "R"},
    {3, "(X | Box[Y!] iso)", "R"},
    // The type argument has a modifier or a capability already.
    {3, "(X | Box[Y!])", "R!"},
    {3, "(X | Box[Y!])", "R iso"},
    {3, "(X | Box[Y!])", "R iso^"},
    {3, "(X | Box[Y^])", "R!"},
    // The recursive alias is only a part of the type argument.
    {3, "(X | Box[Y!])", "(R | U8)"},
    {3, "(X | Box[Y!])", "(R, U8)"},
    {3, "(X | Box[Y!])", "Id[R]"},
    {3, "(X | Box[Y!])", "Or[R]"},
    {3, "(X | Box[Y tag])", "Id[R]"},
    {3, "(X | Box[Y tag])", "(R | U8)"},
    {3, "(X | Box[Y!])", "Doc"},
    {3, "(X | Box[Y!])", "Id[R!]!"},
    {3, "(X | Box[Y!])", "Id[R iso]!"},
    // An alias with a tuple and another type in a union can have a capability.
    {3, "(X | (Box[Y tag], U8))", "R"},
    {3, "(X | (Box[Y tag], U8) | (Box[Y tag], U16))", "R"},
    {5, "(X | Box[Y!])", "(R, U8)"},
    {7, "(X | Box[Y!])", "R"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Box[X: Any #any*]\n"
      "type Id[X: Any #any*] is X\n"
      "type Or[X: Any #any*] is (X | U8)\n"
      "type W0[X, Y: Any #any*] is " + std::string(c.body) + "\n";

    for(int i = 1; i <= c.levels; i++)
    {
      std::string inner = "W" + std::to_string(i - 1);
      src += "type W" + std::to_string(i) + "[X, Y: Any #any*] is " + inner +
        "[" + inner + "[X, Y], Y]\n";
    }

    src += "type Doc is R\n"
      "type R is W" + std::to_string(c.levels) + "[None, " + c.arg + "]\n"
      "primitive P\n"
      "  fun f(x: R) => None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// `Y iso^` makes the argument `R iso^`, and then the compiler puts the `^` on
// that reference again. The alias can't be opened yet.
TEST_F(RecursiveTypeAliasTest, SecondModifierBeforeAliasesAreChecked)
{
  for(const char* cap : {"iso^", "trn^"})
  {
    std::string src = std::string("class Box[X: Any #any*]\n"
      "type W[X, Y: Any #any*] is (X | Box[Y ") + cap + "])\n"
      "type R is W[None, R]\n"
      "primitive P\n"
      "  fun f(x: R) => None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// The six states that `!` and `^` can give. Two of them are the same type for
// an alias if they do the same to each of its parts.
TEST_F(RecursiveTypeAliasTest, ModifierStatesThatAreTheSameType)
{
  static const char* const states[] =
  {
    "Box[Tree]", "Aliased[Tree]", "Consumed[Tree]", "Aliased2[Tree]",
    "ConsumedAlias[Tree]", "Aliased[Tree^]"
  };

  // States with the same letter are the same type. They are in the order above:
  // none, `!`, `^`, `!!`, `!^` and `^!`.
  static const char* const trees[][2] =
  {
    {"(None | Box[Tree])", "aaaaaa"},
    {"(None | Box[Tree] iso)", "abcbba"},
    {"(None | Box[Tree] trn)", "abcbba"},
    {"(None | Box[Tree] iso^)", "abacab"},
    {"(None | Box[Tree] trn^)", "abacab"},
    {"(None | Box[Tree] iso | C iso^)", "abcdef"}
  };

  for(const auto& tree : trees)
  {
    for(size_t i = 0; i < 6; i++)
    {
      for(size_t j = i + 1; j < 6; j++)
      {
        std::string src =
          "class Box[X: Any #any*]\n"
          "class C\n"
          "type Tree is " + std::string(tree[0]) + "\n"
          "type Aliased[X: Any #any*] is Box[X!]\n"
          "type Consumed[X: Any #any*] is Box[X^]\n"
          "type Aliased2[X: Any #any*] is Aliased[X!]\n"
          "type ConsumedAlias[X: Any #any*] is Consumed[X!]\n"
          "primitive P\n"
          "  fun two[T: Any #any*](x: Box[T], y: Box[T]) => None\n"
          "  fun f(x: " + states[i] + ", y: " + states[j] + ") => two(x, y)";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(tree[1][i] == tree[1][j])
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          const char* errs[] =
            {"conflicting types for type parameter 'T'", NULL};
          DO(test_expected_errors(src.c_str(), "expr", errs));
        }
      }
    }
  }
}


// Two arguments have to give exactly the same type for `T`. A modifier that
// changes no part of the alias is the same as none, whether the program writes
// it or an alias adds it. An `iso^` takes two `!` to become a tag.
TEST_F(RecursiveTypeAliasTest, ChangedTypeArgumentIsOneType)
{
  static const char* const plain = "(None | Box[Tree])";
  static const char* const unique = "(None | Box[Tree] iso)";
  static const char* const ephemeral = "(None | Box[Tree] iso^)";

  static const struct
  {
    const char* tree;
    const char* x;
    const char* y;
    bool same;
  } cases[] =
  {
    {plain, "Box[Tree]", "Aliased[Tree]", true},
    {plain, "Box[Tree]", "Box[Tree!]", true},
    {plain, "Box[Tree!]", "Box[Tree^]", true},
    {"(None | (U8, Box[Tree]))", "Box[Tree]", "Box[Tree!]", true},
    {"(None | Box[Other])", "Box[Tree]", "Aliased[Tree]", true},
    {"(None | Aliased[Tree])", "Box[Tree]", "Aliased[Tree]", true},

    {unique, "Box[Tree!]", "Aliased[Tree]", true},
    {unique, "Box[Tree^]", "Consumed[Tree]", true},
    {"(None | (U8, Box[Tree] iso))", "Box[Tree!]", "Aliased[Tree]", true},
    {"(None | (U8, Box[Tree] iso))", "Box[Tree]", "Aliased[Tree]", false},
    {"(None | Box[Other] trn)", "Box[Tree]", "Aliased[Tree]", false},

    {ephemeral, "Box[Tree!]", "Aliased[Tree]", true},
    {ephemeral, "Box[Tree!]", "Aliased[Tree^]", true},
    {ephemeral, "Box[Tree!]", "Aliased2[Tree]", false},
    {ephemeral, "Box[Tree!]", "Aliased[Tree!]", false},

    // A capability replaces each `!` and `^` inside it.
    {"(None | Id[Box[Tree]!] iso)", "Box[Tree]", "Aliased[Tree]", false},
    {"(None | Id[Box[Tree]!] iso)", "Box[Tree!]", "Aliased[Tree]", true},
    {"(None | Not[Box[Tree]] iso)", "Box[Tree]", "Aliased[Tree]", false},
    {"(None | Not[Box[Tree]] iso^)", "Box[Tree!]", "Aliased2[Tree]", false},
    {"(None | Not[Box[Tree] iso] trn)", "Box[Tree]", "Aliased[Tree]", false},
    {"(None | Not[Box[Tree] iso])", "Box[Tree]", "Aliased[Tree]", true},
    {"(None | Box[Tree] iso!)", "Box[Tree]", "Box[Tree!]", true},
    {"(None | Id[(Box[Tree] iso | C iso)] val)", "Box[Tree]", "Box[Tree!]",
      true},
    {"(None | Id[(Box[Tree] ref | C ref)] iso)", "Box[Tree]", "Box[Tree!]",
      false},

    // The one further inside comes first: `(iso!)^` is a tag, and `(iso^)!` is
    // an iso.
    {"(None | HatNot[Box[Tree] iso])", "Box[Tree]", "Box[Tree!]", true},
    {"(None | NotHat[Box[Tree] iso])", "Box[Tree]", "Box[Tree!]", false},
    {"(None | NotHat[Box[Tree] iso])", "Box[Tree!]", "Aliased2[Tree]", true},

    // The same alias with a `!` and without one.
    {"(None | Not[Part] | Part)", "Box[Tree]", "Aliased[Tree]", false},
    {"(None | Part | Not[Part])", "Box[Tree]", "Aliased[Tree]", false},

    // The part is a type argument of the alias.
    {plain, "Box[Gen[C iso]]", "Aliased[Gen[C iso]]", false},
    {plain, "Box[Gen[C iso]]", "Aliased[Gen[C iso]^]", true},
    {plain, "Box[Gen[C iso^]]", "Consumed[Gen[C iso^]]", true},
    {plain, "Box[Gen[C]]", "Box[Gen[C]!]", true},
    {plain, "Box[GenAlias[C iso]]", "Aliased[GenAlias[C iso]]", true},
    {plain, "Box[GenAlias[C iso^]]", "Aliased[GenAlias[C iso^]]", false},
    {plain, "Box[GenConsume[C iso]]", "Consumed[GenConsume[C iso]]", true},
    {plain, "Box[GenVal[C iso]]", "Aliased[GenVal[C iso]]", true},
    {plain, "Box[View[C box, C iso]]", "Box[View[C box, C iso]!]", true},
    {plain, "Box[View[C ref, C iso]]", "Box[View[C ref, C iso]!]", false},

    // With an alias at the left.
    {plain, "Box[View[CBox, C iso]]", "Box[View[CBox, C iso]!]", true},
    {plain, "Box[View[CRef, C iso]]", "Box[View[CRef, C iso]!]", false},
    {plain, "Box[View[CRef, C iso]!]", "Aliased[View[CRef, C iso]]", true},
    {plain, "Box[View[Id[CRef], C iso]!]", "Aliased[View[Id[CRef], C iso]]",
      true},

    // With the recursive alias in a type argument at the left.
    {plain, "Box[View[Box[Tree], C iso]!]", "Aliased[View[Box[Tree], C iso]]",
      true},
    {plain, "Box[View[Box[Tree], C iso]]", "Aliased[View[Box[Tree], C iso]]",
      false},

    {plain, "Box[View2[C box, C iso]]", "Box[View2[C box, C iso]!]", true},
    {plain, "Box[View2[C ref, C iso]]", "Box[View2[C ref, C iso]!]", false},
    {plain, "Box[Gen[Read]]", "Box[Gen[Read]!]", true},
    {plain, "Box[Gen[Read]^]", "Box[Gen[Read]!]", true},
    {plain, "Box[Gen[Any1]]", "Box[Gen[Any1]!]", false},
    {plain, "Box[Gen[Iso]]", "Box[Gen[Iso]!]", false},
    {plain, "Box[Gen[Iso]]", "Aliased[Gen[Iso]]", false},

    // The recursive alias is only a part of the type argument.
    {unique, "Box[Tree!]", "Aliased[Doc]", true},
    {unique, "Box[Doc!]", "Aliased[Doc]", true},
    {unique, "Box[Doc!]", "Aliased[Tree]", true},
    {unique, "Box[(Tree! | U8)]", "Aliased[Maybe]", true},
    {unique, "Box[Tree!]", "Aliased[Id[Tree!]!]", true},
    {plain, "Box[Tree tag]", "Box[Id[Tree iso]!]", true},
    {plain, "Box[Tree]", "Aliased[Id[Tree]]", true},
    {unique, "Box[Tree!]", "Aliased[Id[Tree]]", true},
    {unique, "Box[(Tree! | U8)]", "Aliased[(Tree | U8)]", true},
    {unique, "Box[(Tree!, U8)]", "Aliased[(Tree, U8)]", true},

    // If the reference has a capability, a modifier changes that one.
    {plain, "Box[Tree tag]", "Aliased[Tree iso]", true},
    {plain, "Box[Tree box]", "Aliased[Tree trn]", true},
    {plain, "Box[Tree val]", "Aliased[Tree val]", true},
    {plain, "Box[Tree iso^]", "Consumed[Tree iso]", true},
    {plain, "Box[Tree iso]", "Aliased[Tree iso^]", true},
    {plain, "Box[Tree tag]", "Consumed[Tree iso!]", true},
    {plain, "Box[Tree tag]", "Box[Tree iso!]", true},

    // Two tuples that don't become one.
    {"((U8, (None | Box[Tree])) | (U16, (None | Box[Tree])))", "Box[Tree val]",
      "Box[((U8, (None | Box[Tree] val)) | (U16, (None | Box[Tree] val)))]",
      false},
    {plain, "Box[Tree box]", "Box[Tree trn!]", true},
    {plain, "Box[Tree val]", "Box[Tree val^]", true},
    {plain, "Box[Tree val]", "Aliased[Tree val^]", true},
    {plain, "Box[Tree iso]", "Box[Tree iso!]", false},
    {plain, "Box[Tree iso]", "Box[Tree iso^]", false},
    {plain, "Box[Tree box]", "Consumed[Tree trn!]", true},
    {plain, "Box[Tree tag]", "Aliased2[Tree iso^]", true},
    {plain, "Box[Tree iso]", "Aliased[Tree iso]", false},

    // A reference isn't the same as the union that it stands for.
    {plain, "Box[Tree]", "Box[(None | Box[Tree])]", false},
    {unique, "Box[(None | Box[Tree] tag)]", "Aliased[Tree]", false}
  };

  for(const auto& c : cases)
  {
    for(bool swap : {false, true})
    {
      std::string src =
        "class Box[X: Any #any*]\n"
        "class C\n"
        "type Tree is " + std::string(c.tree) + "\n"
        "type Other is (U8 | Box[Tree])\n"
        "type Doc is Tree\n"
        "type Maybe is (Tree | U8)\n"
        "type Id[X: Any #any*] is X\n"
        "type Not[X: Any #any*] is X!\n"
        "type Gen[X: Any #any*] is (None | X | Box[Gen[X]])\n"
        "type Part is Box[Tree] iso\n"
        "type HatNot[X: Any #any*] is Hat[X!]\n"
        "type NotHat[X: Any #any*] is Not[X^]\n"
        "type Hat[X: Any #any*] is X^\n"
        "type GenAlias[X: Any #any*] is (None | X! | Box[GenAlias[X]])\n"
        "type GenConsume[X: Any #any*] is (None | X^ | Box[GenConsume[X]])\n"
        "type GenVal[X: Any #any*] is (None | X val | Box[GenVal[X]])\n"
        "type View[L: Any #any, X: Any #any*] is\n"
        "  (None | L->X | Box[View[L, X]])\n"
        "type CRef is C ref\n"
        "type CBox is C box\n"
        "type In2[L: Any #any, X: Any #any*] is L->X\n"
        "type View2[L: Any #any, X: Any #any*] is\n"
        "  (None | In2[L, X] | Box[View2[L, X]])\n"
        "type Aliased[X: Any #any*] is Box[X!]\n"
        "type Consumed[X: Any #any*] is Box[X^]\n"
        "type Aliased2[X: Any #any*] is Aliased[X!]\n"
        "type ConsumedAlias[X: Any #any*] is Consumed[X!]\n"
        "primitive P\n"
        "  fun two[T: Any #any*](x: Box[T], y: Box[T]) => None\n"
        "  fun f[Any1: Any #any, Read: Any #read, Iso: C iso](\n"
        "    x: " + (swap ? c.y : c.x) + ", y: " + (swap ? c.x : c.y) +
        ") => two(x, y)";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.same)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] =
          {"conflicting types for type parameter 'T'", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}


// An `iso!` is a `tag`, and the error says so.
TEST_F(RecursiveTypeAliasTest, CapabilityWithAModifierIsResolved)
{
  const char* src =
    "class Box[X]\n"
    "type Tree is (None | Box[Tree])\n"
    "class G[X: Any #any]\n"
    "  fun v(): Box[X iso!] => v()\n"
    "primitive P\n"
    "  fun two[T](x: Box[T], y: Box[T]) => None\n"
    "  fun f(x: Box[U8], g: G[Tree]) => two(x, g.v())";

  const char* errs[] = {"conflicting types for type parameter 'T'", NULL};
  const char* frame[] = {"this argument gives U8 val",
    "this argument gives Tree tag", "the types must be exactly the same",
    "write the type argument", NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}


// The capability of a type parameter goes on the reference. But a recursive
// alias for a tuple, or with an intersection, has to be opened first.
TEST_F(RecursiveTypeAliasTest, CapabilityOfTypeArgument)
{
  static const struct
  {
    const char* tree;
    const char* x;
    bool same;
  } cases[] =
  {
    {"(None | Box[Tree])", "Box[Tree val]", true},
    {"(None | (U8, Box[Tree]))", "Box[Tree val]", true},
    {"(None | (U8, Box[Tree]))", "Box[(None | (U8, Box[Tree] val))]", false},
    {"(None | (U8, Box[Tree]) | (C ref, Box[Tree]))",
      "Box[(None | (U8, Box[Tree] val) | (C val, Box[Tree] val))]", false},
    {"((U8, (None | Box[Tree])) | (U8, U8, (None | Box[Tree])))",
      "Box[((U8, (None | Box[Tree] val)) | (U8, U8, (None | Box[Tree] val)))]",
      false},
    // The same alias in a tuple and outside of it.
    {"((U8, Part) | Part)", "Box[Tree val]", true},
    {"((U8, Part) | Part)", "Box[((U8, Part val) | Part val)]", false},
    {"(None | Box[Tree])", "Box[Tree]", false},
    {"(None | Box[Tree])", "Box[(None | Box[Tree] val)]", false},
    {"((None | Box[Tree]), String ref)",
      "Box[((None | Box[Tree] val), String val)]", true},
    {"(None | (T1 ref & T2 ref) | Box[Tree])",
      "Box[(None | (T1 val & T2 val) | Box[Tree] val)]", true},
    {"(None | (T1 ref & T2 ref) | Box[Tree])", "Box[Tree val]", true},
    {"(None | (U8, Box[Tree]) | (U8, U8, Box[Tree]))", "Box[Tree val]", true},
    {"(None | (U8, Box[Tree]) | (C ref, Box[Tree]))", "Box[Tree val]", true},
    // The two tuples become the same one. A union of one tuple twice isn't the
    // same type as the tuple.
    {"((C ref, (None | Box[Tree])) | (C box, (None | Box[Tree])))",
      "Box[((C val, (None | Box[Tree] val)) | (C val, (None | Box[Tree] val)))]",
      true},
    {"((C ref, (None | Box[Tree])) | (C box, (None | Box[Tree])))",
      "Box[(C val, (None | Box[Tree] val))]", false}
  };

  for(const auto& c : cases)
  {
    // `Doc` is an alias for `Tree`.
    for(const char* arg : {"Tree", "Doc"})
    {
      std::string src =
        "class Box[X]\n"
        "class C\n"
        "trait T1\n"
        "trait T2\n"
        "type Tree is " + std::string(c.tree) + "\n"
        "type Doc is Tree\n"
        "type Part is (U16 | Box[Tree])\n"
        "class G[X: Any #any]\n"
        "  fun v(): Box[X val] => v()\n"
        "primitive P\n"
        "  fun two[T](x: Box[T], y: Box[T]) => None\n"
        "  fun f(x: " + c.x + ", g: G[" + arg + "]) => two(x, g.v())";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.same)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] = {"conflicting types for type parameter 'T'", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}


// An intersection under a viewpoint counts too. The type argument gives the
// left side.
TEST_F(RecursiveTypeAliasTest, CapabilityOfAViewpointWithAnIntersection)
{
  for(const char* part : {"O->(T1 ref & T2 ref)", "O->Both",
    "View[(T1 ref & T2 ref), O]"})
  {
    std::string src =
      "class Box[X: Any #any*]\n"
      "class C\n"
      "trait T1\n"
      "trait T2\n"
      "type Both is (T1 ref & T2 ref)\n"
      "type View[X: Any #any, O: Any #any] is O->X\n"
      "type Tags[X: Any #any*] is Box[X tag]\n"
      "type Tree[O: Any #any] is (None | Box[Tree[O]] | " +
      std::string(part) + ")\n"
      "primitive P\n"
      "  fun two[T: Any #any*](x: Box[T], y: Box[T]) => None\n"
      "  fun f(x: Tags[Tree[C ref]],\n"
      "    y: Box[(None tag | Box[Tree[C ref]] tag | (T1 tag & T2 tag))]) =>\n"
      "    two(x, y)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// The left side of the viewpoint has the recursive alias in a type argument,
// with a modifier. Only the capability of the left side matters.
TEST_F(RecursiveTypeAliasTest, ViewpointWithTheAliasInATypeArgument)
{
  for(const char* view : {"L->X", "(None | L->X)"})
  {
    std::string src =
      "class Box[X: Any #any]\n"
      "class C\n"
      "type View[L: Any #any, X: Any #any] is " + std::string(view) + "\n"
      "type V[Y: Any #any] is View[Box[Y!] ref, C iso]\n"
      "type Aliased[X: Any #any] is Box[X!]\n"
      "type R is (None | V[R])\n"
      "primitive P\n"
      "  fun f(x: R, y: Aliased[R]) => None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// The search for the parts of an alias doesn't go through the same alias again.
// So it finds them all, although this one has the same part 2^20 times.
TEST_F(RecursiveTypeAliasTest, AliasWithTheSamePartManyTimes)
{
  std::string src =
    "class Box[X: Any #any*]\n"
    "type D0 is Box[Tree] iso\n";

  for(int i = 1; i <= 20; i++)
  {
    std::string inner = "D" + std::to_string(i - 1);
    src += "type D" + std::to_string(i) + " is (" + inner + " | " + inner +
      ")\n";
  }

  src +=
    "type Tree is (None | D20)\n"
    "type Aliased[X: Any #any*] is Box[X!]\n"
    "primitive P\n"
    "  fun two[T: Any #any*](x: Box[T], y: Box[T]) => None\n"
    "  fun f(x: Box[Tree!], y: Aliased[Tree]) => two(x, y)";
  SCOPED_TRACE(src);
  DO(test_compile(src.c_str(), "expr"));
}


// The search for the parts of an alias has a limit, and here the `iso` comes
// after it. So ponyc can't tell if the `!` changes something, and then it must
// not take `Tree!` for the same type as `Tree`.
TEST_F(RecursiveTypeAliasTest, IsolatedPartAfterTheSearchLimit)
{
  std::string src =
    "class Box[X: Any #any*]\n"
    "type D0[X: Any #any*] is (X | X)\n";

  for(int i = 1; i <= 16; i++)
  {
    std::string inner = "D" + std::to_string(i - 1) + "[X]";
    src += "type D" + std::to_string(i) + "[X: Any #any*] is (" + inner +
      " | " + inner + ")\n";
  }

  src +=
    "type Tree is (None | D16[Box[Tree]] | Box[Tree] iso)\n"
    "type Aliased[X: Any #any*] is Box[X!]\n"
    "primitive P\n"
    "  fun f(x: Aliased[Tree]): Box[Tree] => x";
  SCOPED_TRACE(src);
  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}


// An intersection makes these aliases open to get their capability. They're in
// a union in their own type argument, so comparing the two gets back to the
// same two unions.
TEST_F(RecursiveTypeAliasTest, TwoAliasesThatOpenInTheirOwnTypeArgument)
{
  static const struct
  {
    const char* other;
    const char* x;
    const char* y;
    bool same;
  } cases[] =
  {
    {"", "Box[Tree val]", "Box[Other val]", true},
    {"", "Box[(Tree val | U8)]", "Box[(Other val | U8)]", true},
    {" | Box[U16]", "Box[(Tree val | U8)]", "Box[(Other val | U8)]", false}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Box[X: Any #any*]\n"
      "interface I1\n"
      "  fun one() => None\n"
      "interface I2\n"
      "  fun two() => None\n"
      "type Tree is (None | (I1 ref & I2 ref) | Box[(Tree val | U8)])\n"
      "type Other is\n"
      "  (None | (I1 ref & I2 ref) | Box[(Other val | U8)]" +
      std::string(c.other) + ")\n"
      "primitive P\n"
      "  fun same[T: Any #any*](x: Box[T], y: Box[T]) => None\n"
      "  fun f(x: " + c.x + ", y: " + c.y + ") => same(x, y)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.same)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* errs[] =
        {"conflicting types for type parameter 'T'", NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}


// This isn't valid, and that has to be an error and not a crash.
TEST_F(RecursiveTypeAliasTest, ViewpointWithTheAliasInAClassAtTheLeft)
{
  const char* src =
    "class Box[X: Any #any]\n"
    "class C\n"
    "type V[Y: Any #any] is (None | (Box[Y!] box)->C)\n"
    "type Tree is V[Tree]\n"
    "type Aliased[X: Any #any] is Box[X!]\n"
    "primitive P\n"
    "  fun f(x: Aliased[Tree]) => None";

  const char* errs[] = {"only 'this', refcaps, and type parameters can be "
    "viewpoints", NULL};
  DO(test_expected_errors(src, "expr", errs));
}


// Each trait puts another modifier on the type argument of the method's result.
TEST_F(RecursiveTypeAliasTest, ModifiersFromTwoTraits)
{
  static const struct
  {
    const char* cap;
    const char* outer;
    const char* y;
  } cases[] =
  {
    {"iso", "X!", "Box[Tree!]"},
    {"iso", "X^", "Box[Tree]"},
    {"trn", "X!", "Box[Tree!]"},
    {"iso^", "X^", "Box[Tree!]"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Box[X: Any #any*]\n"
      "type Tree is (None | Box[Tree] " + std::string(c.cap) + ")\n"
      "trait A[X: Any #any*]\n"
      "  fun v(): Box[X!] => v()\n"
      "trait B[X: Any #any*] is A[" + c.outer + "]\n"
      "primitive P\n"
      "  fun two[T: Any #any*](x: Box[T], y: Box[T]) => None\n"
      "  fun f(x: B[Tree], y: " + c.y + ") => two(x.v(), y)";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// A capability replaces a `!` inside it, so this alias has an `iso` in it. If
// the compiler took `R!` for the same type as `R`, two actors could write to
// the same object.
TEST_F(RecursiveTypeAliasTest, AliasDoesNotCopyAnIsolatedPart)
{
  for(const char* part : {"Not[C] iso", "Not[C] trn", "Not[Not[C] iso] trn",
    "Id[C!] iso", "Part iso"})
  {
    std::string src =
      "class Store[X: Any #any]\n"
      "class C\n"
      "type Id[X: Any #any] is X\n"
      "type Not[X: Any #any] is X!\n"
      "type Part is Not[C]\n"
      "type R is (None | " + std::string(part) + " | Array[R])\n"
      "type Aliased[X: Any #any] is Store[X!]\n"
      "primitive P\n"
      "  fun f(x: Aliased[R]): Store[R] => x";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}


// The alias of an `iso^` is an `iso`, and the alias of that is a `tag`. If the
// second `!` got lost, two actors could write to the same object.
TEST_F(RecursiveTypeAliasTest, AliasOfAnAliasOfAnEphemeralType)
{
  static const char* const from[] = {"Aliased2[Tree]", "Aliased[Tree!]"};

  for(const char* type : from)
  {
    for(const char* cap : {"tag", "iso"})
    {
      std::string src =
        "class Box[X: Any #any*]\n"
        "type Tree is (None | Box[Tree] iso^)\n"
        "type Aliased[X: Any #any*] is Box[X!]\n"
        "type Aliased2[X: Any #any*] is Aliased[X!]\n"
        "primitive P\n"
        "  fun f(x: " + std::string(type) + "): Box[(None | Box[Tree] " + cap +
        ")] => x";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(cap[0] == 't')
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        const char* errs[] = {"function body isn't the result type", NULL};
        DO(test_expected_errors(src.c_str(), "expr", errs));
      }
    }
  }
}

TEST_F(RecursiveTypeAliasTest, UnusedTypeArgumentThatGrows)
{
  // Each time T is unfolded, a type argument that no alias uses would get
  // larger. The compiler has to stop.
  const char* defs[] =
  {
    // Another alias doesn't use it.
    "type T[X, Y] is (None | Array[T[D[X, U8], Y]])\n",
    "type T[X, Y] is (Y | None | Array[T[D[X, U8], Y]])\n",
    "type T[X, Y] is (X | None | Array[T[D[X, Y], Y]])\n",
    "type E[X] is Array[D[X, U8]]\n"
    "type T[X, Y] is (None | Array[T[E[X], Y]])\n",

    // Drop ignores the whole reference to T.
    "type T[X, Y] is (None | Array[Drop[T[Array[X], Y]]])\n",
    "type T[X, Y] is (None | Array[Drop[Array[T[(X, X), Y]]]])\n",

    // Reification replaces the reference to Second by U8.
    "type T[X, Y] is (None | Array[Second[T[Array[X], Y], U8]])\n",
    "type T[X, Y] is (None | Array[Second[T2[X, Y], U8]])\n"
    "type T2[X, Y] is (None | Array[Second[T[Array[X], Y], U8]])\n",

    // Another recursive alias passes it only to itself.
    "type T[X, Y] is (None | Array[T[A1[X], Y]])\n",
    "type T[X, Y] is (None | Array[A1[T[Array[X], Y]]])\n",
    "type E[X] is Array[A1[X]]\n"
    "type T[X, Y] is (None | Array[T[E[X], Y]])\n",

    // The type parameters change places.
    "type T[X, Y] is (None | Array[T[D[Y, U8], D[X, U16]]])\n",

    // Two aliases use each other.
    "type T[X, Y] is (None | Array[T2[D[X, U8], Y]])\n"
    "type T2[X, Y] is (None | Array[T[D[X, U16], Y]])\n",

    // Reification replaces a reference to Second by its type argument.
    "type T[X, Y] is (None | Array[T[A1[Second[Y, X]], Y]])\n",

    // The type argument for Y puts a union into a union.
    "type T[X, Y] is (Y | None | Array[T[(Y | D[X, U8]), Y]])\n",

    // Reification can reduce the union `(Y | None)` and the viewpoint
    // `Y->Array[X]`.
    "type T[X, Y] is (None | Array[T[D[(X, (Y | None)), U8], Y]])\n",
    "type V[X, Y: Any #any] is (None | Array[V[D[Y->Array[X], U8], Y]])\n"
    "type T[X, Y] is (V[X, String] | Y)\n",

    // T refers to itself with eight different type arguments.
    "type T[X, Y] is (None | Array[T[D[X, U8], Y]] | Array[T[D[X, U16], Y]] |"
    "  Array[T[D[X, U32], Y]] | Array[T[D[X, U64], Y]] |"
    "  Array[T[D[X, I8], Y]] | Array[T[D[X, I16], Y]] |"
    "  Array[T[D[X, I32], Y]] | Array[T[D[X, I64], Y]])\n",

    // T uses X, but not where it gets larger.
    "type T[X, Y] is (X | None | Array[Drop[T[Array[X], Y]]])\n",

    // The type argument is a default one.
    "type T3[X, Y = D[X, U8]] is (None | Array[T3[Y]])\n"
    "type T[X, Y] is (T3[X] | Y)\n"
  };

  for(const char* def : defs)
  {
    for(const char* cap : {"", " val", "!"})
    {
      std::string src = std::string(UNUSED_ARG_ALIASES) + def +
        "class C[A]\n"
        "  fun f(a: T[String, U32]" + cap + ") => None\n"
        "  fun g(a: T[A, (U32 | String)]" + cap + ") => None\n"
        "  fun h[B: Any val](a: Array[T[Array[B], B]" + cap + "]) => None\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(RecursiveTypeAliasTest, UnusedTypeArgumentDoesNotChangeTheType)
{
  const char* src =
    UNUSED_ARG_ALIASES
    "type T[X] is (None | Array[T[D[X, U8]]])\n"
    "type S[X] is (None | Array[S[A1[X]]])\n"
    "type Tree is (None | Array[Tree])\n"
    "type V[X, Y] is (Y | Array[V[D[X, U8], Y]])\n"

    "class C[A]\n"
    "  fun t1(a: Array[T[U8]]): Array[T[A]] => a\n"
    "  fun t2(a: Array[T[A]]): Array[Tree] => a\n"
    "  fun t3(a: Array[Tree]): Array[T[String]] => a\n"
    "  fun s1(a: Array[S[A]]): Array[Tree] => a\n"
    "  fun s2(a: Array[Tree]): Array[S[U8]] => a\n"
    "  fun v(a: Array[V[A, U16]]): Array[V[String, U16]] => a\n"

    // Unfolding gives a type that a program can write.
    "  fun u1(a: Array[T[A]]): Array[(None | Array[T[D[A, U8]]])] => a\n"
    "  fun u2(a: Array[(None | Array[T[D[A, U8]]])]): Array[T[A]] => a\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  DO(test_compile(src, "verify"));

  // A type argument that is used still matters.
  TearDown();
  SetUp();
  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(
    UNUSED_ARG_ALIASES
    "type V[X, Y] is (Y | Array[V[D[X, U8], Y]])\n"
    "class C\n"
    "  fun v(a: Array[V[U8, U16]]): Array[V[U8, U32]] => a\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, UnusedTypeArgumentInAnInferredType)
{
  // The compiler checks the types of a partial application and of a capture
  // again, also the type arguments that nothing uses.
  struct
  {
    const char* constraint;
    const char* arg;
  } cases[] =
  {
    {"T1 #any", "K ref"},
    {"T1 ref", "K ref"},
    {"(K ref | K2 ref)", "K ref"},
    {"(K #any | None)", "K val"},
    {"(T1 #any & T2 ref)", "K ref"},

    // Only a concrete type fits a constraint with a constructor.
    {"WithCreate ref", "K ref"},

    // The constraint names its own type parameter.
    {"Same[X] #read", "K val"},
    {"(Same[X] #read & T1 #read)", "K box"}
  };

  // S and T can refer to themselves or to each other. In some of them, X is
  // used, or is the left side of a viewpoint that Drop ignores.
  struct
  {
    const char* t;
    const char* s;

    // The alias in the array that the match looks for.
    const char* next;
  } bodies[] =
  {
    {"(None | Array[T[E[X]]])", "None", "T"},
    {"(None | Array[T[E[X]]] | Array[Drop[X->String]])", "None", "T"},
    {"(None | X | Array[T[E[X]]])", "None", "T"},
    {"(None | Array[T[E[X]]] | Array[S[E[X]]])",
      "(None | Array[Drop[X->String]])", "T"},
    {"(None | Array[S[E[X]]])", "(None | Array[T[E[X]]])", "S"},
    {"(None | Array[S[E[X]]])",
      "(None | Array[T[E[X]]] | Array[Drop[X->String]])", "S"},
    {"(None | X | Array[S[E[X]]])", "(None | X | Array[T[E[X]]])", "S"}
  };

  for(const auto& c : cases)
  {
    for(const auto& body : bodies)
    {
      std::string x = std::string("[X: ") + c.constraint;
      std::string src = std::string(
        "trait T1\n"
        "trait T2\n"
        "interface Same[A]\n"
        "  fun same(that: box->A): Bool\n"
        "interface WithCreate\n"
        "  new create()\n"
        "class K is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun same(that: box->K): Bool => true\n"
        "class K2\n"
        "type Drop[X] is None\n"
        "type E") + x + "] is " + c.arg + "\n"
        "type T" + x + "] is " + body.t + "\n"
        "type S" + x + "] is " + body.s + "\n"
        "class G\n"
        "  fun get(a: T[" + c.arg + "]) => None\n"
        "  fun each(a: Array[T[" + c.arg + "]]) =>\n"
        "    for x in a.values() do\n"
        "      let get' = this~get(x)\n"
        "      get'()\n"
        "      let l = {ref()(x) => match x | None => None end}\n"
        "      l()\n"
        "      match x\n"
        "      | let b: Array[" + body.next + "[" + c.arg + "]] =>\n"
        "        for y in b.values() do\n"
        "          let l' = {ref()(y) => match y | None => None end}\n"
        "          l'()\n"
        "        end\n"
        "      end\n"
        "    end\n"
        "actor Main\n"
        "  new create(env: Env) => None\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(RecursiveTypeAliasTest, TypeArgumentThatDependsOnAnotherOne)
{
  // The type argument for X is made from another type parameter, and nothing
  // grows. So it has to stay as it is.
  const char* src =
    "interface Box2[A: Any #share]\n"
    "  fun get(): A\n"
    "class val BU[A: Any #share] is Box2[A]\n"
    "  let _a: A\n"
    "  new val create(a: A) => _a = a\n"
    "  fun get(): A => _a\n"
    "class val L[A: Any #share]\n"
    "  let _a: A\n"
    "  new val create(a: A) => _a = a\n"
    "  fun val next(): A => _a\n"
    "type T[X: Box2[Y] #any, Y: Any #share, Z: Any #share] is\n"
    "  (None | L[T[BU[Z], Z, Y]])\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(t: L[T[BU[U8], U8, U16]]) =>\n"
    "    let x = t.next()\n"
    "    match x\n"
    "    | let y: L[T[BU[U16], U16, U8]] =>\n"
    "      let z = y.next()\n"
    "      let l = {ref()(z) => match z | None => None end}\n"
    "      l()\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

TEST_F(RecursiveTypeAliasTest, ReplacementFitsTheConstraint)
{
  // The compiler replaces the type arguments that would get larger. It checks
  // the new ones again in the type of a capture.
  struct
  {
    const char* aliases;
    const char* type;

    // What the array in the type can have, or NULL.
    const char* next;
  } cases[] =
  {
    // T and S have different constraints. So the new type argument comes from
    // the constraint.
    {"type T[X: T1 #any] is (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])"
      "\n"
      "type S[X: (T1 #any | U8)] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},
    {"type T[X: (K ref | B[None] ref | T1 ref)] is\n"
      "  (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])\n"
      "type S[X: (T1 ref | K2 ref)] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},
    {"type T[X: (T1 #any & T2 ref)] is\n"
      "  (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])\n"
      "type S[X: (T1 ref & T2 #any)] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},
    {"type T[X: (T1 #any & T2 #any)] is\n"
      "  (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])\n"
      "type S[X: T1 #any] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},
    {"type T[X: (T1 ref | U8)] is\n"
      "  (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])\n"
      "type S[X: T1 ref] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},

    // They have the same one, and no type in the constraint fits it.
    {"type T[X: WithCreate ref] is\n"
      "  (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])\n"
      "type S[X: WithCreate ref] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},
    {"type T[X: Same[X] #any] is\n"
      "  (None | Array[Drop[S[B[X] ref]]] | Array[S[K ref]])\n"
      "type S[X: Same[X] #any] is\n"
      "  (None | Array[Drop[T[B[X] ref]]] | Array[T[K ref]])",
      "T[K ref]", "S[K ref]"},

    // X and Y change places, and have different constraints.
    {"type T[X: WithCreate ref, Y: (WithCreate ref & T1 ref)] is\n"
      "  (None | Array[Drop[T[B[Y] ref, B[X] ref]]])",
      "T[K ref, K ref]", NULL},

    // The compiler puts what W stands for in the place of W, as the whole body
    // and in a type argument of an alias that stands for it.
    {"type W[X: WithCreate ref, R] is (None | Array[R])\n"
      "type T[X: WithCreate ref] is W[B[X] ref, (X | Drop[T[B[X] ref]])]",
      "T[K ref]", NULL},
    {"type W[X: WithCreate ref, R] is (None | Array[R])\n"
      "type T[X: WithCreate ref] is\n"
      "  Second[U8, W[B[X] ref, (X | Drop[T[B[X] ref]])]]",
      "T[K ref]", NULL},
    {"type W[X: WithCreate ref, R] is (None | Array[R])\n"
      "type T[X: WithCreate ref] is\n"
      "  (None | Array[Second[U8, W[B[X] ref, (X | Drop[T[B[X] ref]])]]])",
      "T[K ref]", NULL}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "trait T1\n"
      "trait T2\n"
      "interface Same[A]\n"
      "  fun same(that: box->A): Bool\n"
      "interface WithCreate\n"
      "  new create()\n"
      "class K is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun same(that: box->K): Bool => true\n"
      "class K2\n"
      "class B[A] is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun same(that: box->B[A]): Bool => true\n"
      "type Drop[X] is None\n"
      "type Second[X, Y] is Y\n") + c.aliases + "\n"
      "class G\n"
      "  fun get(a: " + c.type + ") => None\n"
      "  fun each(a: Array[" + c.type + "]) =>\n"
      "    for x in a.values() do\n"
      "      let get' = this~get(x)\n"
      "      get'()\n"
      "      let l = {ref()(x) => match x | None => None end}\n"
      "      l()\n";

    if(c.next != NULL)
    {
      src += std::string("      match x\n"
        "      | let b: Array[") + c.next + "] =>\n"
        "        for y in b.values() do\n"
        "          let l' = {ref()(y) => match y | None => None end}\n"
        "          l'()\n"
        "        end\n"
        "      end\n";
    }

    src += "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(RecursiveTypeAliasTest, ReplacementOfAnAliasThatForwards)
{
  // The compiler puts what Forward stands for in its place, and that's another
  // reference that it replaces the same way.
  const char* defs[] =
  {
    "type U[Y: S val] is (K | Y | L[D[T[K, Forward[Y, Last[Y, Y]]]]])\n"
    "type T[X: S val, Y: S val] is (K | X | L[U[Y]])\n",

    "type U[X: S val, Y: S val] is\n"
    "  (K | Y | L[D[T[U[Y, K], Forward[Y, Last[X, X]]]]])\n"
    "type T[X: S val, Y: S val] is (K | X | L[U[Y, Y]])\n",

    "type U[X: S val, Y: S val] is\n"
    "  (K | Y | L[D[T[X, Forward[Y, Last[X, X]]]]])\n"
    "type T[X: S val, Y: S val] is (K | X | L[U[Y, Y]])\n",

    "type U[X: S val, Y: S val] is\n"
    "  (K | Y | L[D[T[U[Y, K], Forward[Y, Last[X, X]]]]])\n"
    "type T[X: S val, Y: S val] is (K | L[U[Y, Y]])\n",

    // The type argument after it grows too.
    "type T[X: S val, Y: S val] is\n"
    "  (X | None | L[T[Forward[X, K], Forward[Y, K]]])\n",
    "type T[X: S val, Y: S val] is\n"
    "  (X | None | Array[T[Forward[X, K], Last[Y, K]]])\n"
  };

  for(const char* def : defs)
  {
    SCOPED_TRACE(def);
    TearDown();
    SetUp();
    DO(test_compile((std::string(
      "trait val S\n"
      "class val K is S\n"
      "class val L[A: Any #any] is S\n"
      "type D[A: S val] is K\n"
      "type Last[A: S val, B: S val] is (B | K)\n"
      "type Forward[A: S val, B: S val] is Last[A, B]\n") + def +
      "class C\n"
      "  fun f(a: T[K, K]) => None\n"
      "  fun g[A: S val](a: Array[T[A, K]]): Array[T[A, K]] => a\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str(), "verify"));
  }
}

TEST_F(RecursiveTypeAliasTest, ReplacementBesideAReferenceToTheAliasItself)
{
  // H ignores a type argument with T in it, and uses another one. What H stands
  // for changes the capability of T or compares it, and that unfolds T.
  const char* defs[] =
  {
    "type H[A: S val, B] is (B | None)\n"
    "type T[X] is (None | Array[T[D[X, U8]]] | Array[H[L[T[X]], T[X]]!])\n",
    "type H[A: S val, B] is (B | None)\n"
    "type T[X] is (None | Array[T[D[X, U8]]] | Array[H[L[T[X]], T[X]] box])\n",
    "type H[A: S val, B] is Array[B!]\n"
    "type T[X] is (None | Array[T[D[X, U8]]] | Array[H[L[T[X]], T[X]]])\n",
    "type H[A: S val, B] is Array[B box]\n"
    "type T[X] is (None | Array[T[D[X, U8]]] | Array[H[L[T[X]], T[X]]])\n",

    // The type argument that H ignores grows too.
    "type H[A: S val, B] is (B | None)\n"
    "type T[X] is\n"
    "  (None | Array[T[D[X, U8]]] | Array[H[L[T[D[X, U8]]], T[X]]!])\n",
    "type H[A: S val, B] is Array[B!]\n"
    "type T[X] is\n"
    "  (None | Array[T[D[X, U8]]] | Array[H[L[T[Array[X]]], T[X]]])\n"
  };

  for(const char* def : defs)
  {
    SCOPED_TRACE(def);
    TearDown();
    SetUp();
    DO(test_compile((std::string(
      "trait val S\n"
      "class val K is S\n"
      "class val L[A: Any #any] is S\n"
      "type D[X, Y] is (Y | None)\n") + def +
      "class C\n"
      "  fun f(a: T[U8]) => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: T[U8] = None\n").c_str(), "verify"));
  }
}

// The type arguments that D ignores would get six times or four times as large
// with each step, for each of the references.
TEST_F(RecursiveTypeAliasTest, UnusedTypeArgumentsThatGrowFastDontUseAllMemory)
{
  std::string arg = "D[(Array[X] | Array[Y] | Array[Z] | Array[P] | Array[Q] | "
    "Array[R]), U8]";
  std::string args = arg;

  for(int i = 1; i < 6; i++)
    args += ", " + arg;

  std::string aliases[] =
  {
    // The check of the capabilities in an alias takes these steps too.
    "type T[X, Y, Z, P, Q, R] is (None | Array[T[" + args + "] val] | "
      "D[X, U8])\n"
    "type V is T[U8, U8, U8, U8, U8, U8]\n",

    "type T[X, Y, Z] is (None\n"
    "  | Array[T[D[(X, Y, Z), U8], X, Y]] | Array[T[D[(X, Y, Z), U16], X, Y]]\n"
    "  | Array[T[D[(X, Y, Z), U32], X, Y]]\n"
    "  | Array[T[D[(X, Y, Z), U64], X, Y]])\n"
    "type V is T[U8, U8, U8]\n"
  };

  for(const std::string& def : aliases)
  {
    SCOPED_TRACE(def);
    TearDown();
    SetUp();
    DO(test_compile(("type D[X, Y] is (Y | None)\n" + def +
      "class C\n"
      "  fun f(a: V) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n").c_str(), "verify"));
  }
}

TEST_F(RecursiveTypeAliasTest, UnusedTypeArgumentWithADependentConstraint)
{
  // The type arguments have to fit each other each time.
  struct
  {
    const char* alias;
    const char* use;
  } cases[] =
  {
    // Y and Z change places, so the type argument for X can't stay the same.
    {"type T[X: Box2[Y] #any, Y, Z] is (None | Array[T[D[X, Box2[Z]], Z, Y]])",
      "T[Box8, U8, U16]"},

    // The constraint of Y depends on the type parameter that grows.
    {"type T[X, Y: Box2[X] #any] is (None | Array[T[D[X, U8], Box8]])",
      "T[U16, Box2[U16]]"},
    {"type T[X, Y: Box2[X] #any] is\n"
      "  (None | Array[T[D[X, U8], Box2[D[X, U8]]]])",
      "T[U16, Box2[U16]]"},

    // Two aliases.
    {"type T[X, Y: Box2[X] #any] is (None | Array[S[D[X, U8], Box8]])\n"
      "type S[X, Y: Box2[X] #any] is (None | Array[T[D[X, U8], Box8]])",
      "T[U16, Box2[U16]]"}
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "interface Box2[A]\n"
      "  fun get(): A\n"
      "class Box8 is Box2[U8]\n"
      "  fun get(): U8 => 0\n"
      "type D[X, Y] is (Y | Y)\n") + c.alias + "\n"
      "class G\n"
      "  fun get(a: " + c.use + ") => None\n"
      "  fun each(a: Array[" + c.use + "]) =>\n"
      "    for x in a.values() do\n"
      "      let l = {ref()(x) => match x | None => None end}\n"
      "      l()\n"
      "      match x\n"
      "      | let b: Array[" + c.use + "] => None\n"
      "      else\n"
      "        None\n"
      "      end\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(RecursiveTypeAliasTest, ErrorInAnUnusedTypeArgumentThatGrows)
{
  // The type argument for T is a (U8 | None), so it isn't a T1.
  const char* constraint[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(
    "trait T1\n"
    "type D[X: T1, Y] is (Y | None)\n"
    "type T[X: T1] is (None | Array[T[D[X, U8]]])\n"
    "class K is T1\n"
    "class C\n"
    "  fun f(a: T[K]) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", "expr", constraint));

  // The type argument that T passes to itself is a union, so it can't be a
  // viewpoint. The one that the program writes can.
  const char* later[] = {"can't be a viewpoint", NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(
    "type D[X, Y] is (Y | None)\n"
    "type Drop[X] is None\n"
    "type T[X] is\n"
    "  (None | Array[Drop[X->U8]] | Array[T[D[X, (U8, U8)]]])\n"
    "class C\n"
    "  fun f(a: T[String]) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", "expr", later));

  const char* viewpoint[] = {"(U8 val, U8 val) can't be a viewpoint", NULL};
  TearDown();
  SetUp();
  DO(test_expected_errors(
    "type D[X, Y] is (Y | None)\n"
    "type T[X] is (None | Array[T[D[X->U8, U8]]])\n"
    "class C\n"
    "  fun f(a: T[(U8, U8)]) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n", "expr", viewpoint));
}

// The capability in the type argument that D ignores can't go on the type
// parameter of the method. The error is there although no unfold shows it.
TEST_F(RecursiveTypeAliasTest, RefusedCapabilityInAnUnusedTypeArgumentThatGrows)
{
  struct
  {
    const char* alias;
    const char* use;
  } forms[] =
  {
    {"type T[X] is (None | Array[T[D[X ref, U8]]])\n", "T[A]"},
    {"type T[X] is (None | Array[T[D[X ref, U8]]] | D[X, U8])\n", "T[A]"},
    {"type T[X] is (None | Array[T[D[Array[X ref], U8]]] | D[X, U8])\n",
      "T[A]"},
    {"type T[X] is (None | Array[T[D[{(X ref)}, U8]]] | D[X, U8])\n", "T[A]"},
    {"type T[X] is (None | Array[T[D[T[D[X ref, U8]], U8]]])\n", "T[A]"},

    // X is A only in the second step.
    {"type T[X, Y] is (None | Array[T[Y, D[X ref, U8]]] | Array[X])\n",
      "T[K, A]"}
  };

  for(auto& form : forms)
  {
    std::string src = std::string(
      "class K\n"
      "type D[X, Y] is (Y | None)\n") + form.alias +
      "class C\n"
      "  fun f[A](a: " + form.use + ") => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't apply capability 'ref' to type parameter 'A' "
      "because its constraint allows bare types; only 'val' is allowed here",
      NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

// An alias passes itself to an alias that puts a capability, a `^` or a `!` on
// its type parameter. Each `T` is the same type as `written`.
TEST_F(RecursiveTypeAliasTest, PassesItselfToATypeParameterWithACapability)
{
  struct
  {
    const char* aliases;
    const char* written;
  } forms[] =
  {
    {"type E[X] is Array[X val]\n"
     "type T is (None | E[T])\n", "(None | Array[T val])"},
    {"type E[X] is Array[X tag]\n"
     "type T is (None | E[T])\n", "(None | Array[T tag])"},
    {"type E[X] is Array[X val]\n"
     "type T is (None | E[T ref])\n", "(None | Array[T val])"},
    {"type E[X] is Array[X!]\n"
     "type T is (None | E[T])\n", "(None | Array[T!])"},
    {"type E[X] is Array[X val!]\n"
     "type T is (None | E[T])\n", "(None | Array[T val!])"},
    {"type E[X] is Array[X iso]\n"
     "type T is (None | E[T])\n", "(None | Array[T iso])"},
    {"type E[X] is Array[X iso!]\n"
     "type T is (None | E[T])\n", "(None | Array[T iso!])"},
    {"type E[X: Any val] is Array[X^]\n"
     "type T is (None | E[T val])\n", "(None | Array[T val^])"},
    {"type E[X: Any val] is Array[X val]\n"
     "type T is (None | E[T val])\n", "(None | Array[T val])"},
    {"type V[X] is box->X\n"
     "type E[X] is Array[V[X!]]\n"
     "type T is (None | E[T])\n", "(None | Array[box->(T!)])"},

    // The names pass fills in a default type argument before it has resolved T.
    {"type E[X: Any val, Y: Any val = X val] is Array[Y]\n"
     "type T is (None | E[T val])\n", "(None | Array[T val])"},
    {"type E[X, Y = X val] is Array[Y]\n"
     "type T is (None | E[T])\n", "(None | Array[T val])"},
    {"type E[X, Y = X tag] is Array[X]\n"
     "type T is (None | E[T])\n", "(None | Array[T])"},
    {"type E[X] is Array[X val]\n"
     "type T is (None | E[(T | String)])\n",
     "(None | Array[(T val | String val)])"},
    {"type E[X] is Array[X val]\n"
     "type F[X] is E[X ref]\n"
     "type T is (None | F[T])\n", "(None | Array[T val])"},
    {"type E[X] is Array[X val]\n"
     "type T is (None | E[U])\n"
     "type U is (String | E[T])\n", "(None | Array[U val])"},
    {"class val K\n"
     "type D[X] is K val\n"
     "type E[X] is D[X val]\n"
     "type T is E[T]\n", "K val"}
  };

  for(auto& form : forms)
  {
    std::string src = std::string(form.aliases) +
      "class C\n"
      "  fun f(t: T): " + form.written + " => t\n"
      "  fun g(t: " + form.written + "): T => t\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// `T` isn't a `val`, so it can't be the type argument.
TEST_F(RecursiveTypeAliasTest, PassesItselfOutsideTheConstraint)
{
  const char* src =
    "type E[X: Any val] is Array[X val]\n"
    "type T is (None | E[T])\n"
    "class C\n"
    "  fun f(t: T) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"type argument is outside its constraint", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// The error has no viewpoint, because the program has none.
TEST_F(RecursiveTypeAliasTest, PassesItselfAndTheErrorShowsTheModifier)
{
  const char* src =
    "type E[X] is Array[X!]\n"
    "type T is (None | E[T])\n"
    "class C\n"
    "  fun f(t: T): String => t\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_no_frame_contains(0, "ref->"));
}

// An interface passing itself a type argument that an alias ignores reaches a
// fixed point instead of growing forever in subtype checks (#9294).
TEST_F(RecursiveTypeAliasTest, InterfacePassesItselfIgnoredAliasTypeArg)
{
  const char* cases[] =
  {
    // Non-recursive alias ignoring X (#9294).
    "type D[X, Y] is (Y | None)\n"
    "interface I[X]\n"
    "  fun f(): I[D[X, U8]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Recursive alias ignoring X.
    "type A1[X] is (None | Array[A1[X]])\n"
    "interface I[X]\n"
    "  fun f(): I[A1[X]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Wrapped unused type argument.
    "type D[X, Y] is (Y | None)\n"
    "interface I[X]\n"
    "  fun f(): I[D[Array[X], U8]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Mutually recursive interfaces passing ignored alias type arguments.
    "type D[X, Y] is (Y | None)\n"
    "interface I[X]\n"
    "  fun f(): K[D[X, U8]]\n"
    "interface K[X]\n"
    "  fun f(): I[X]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Concrete nominal constraint on unused parameter.
    "type D[X: U8, Y] is U8\n"
    "interface I[X: U8]\n"
    "  fun f(): I[D[X, U8]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Omitted default unused type argument (AST_FLAG_DEFAULT_TYPEARG set).
    "type D[Y, X = Y] is (U8 | None)\n"
    "interface I[T]\n"
    "  fun f(): I[D[T]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Lambda type inside a type alias passing ignored alias type arguments.
    "type D[X, Y] is U8\n"
    "type Fn[A] is {(): (A | Fn[D[A, U8]])}\n"
    "interface I\n"
    "  fun apply(): (U8 | I)\n"
    "primitive P\n"
    "  fun g(x: Fn[U8]): I => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "reach"));
  }
}

// A class or generic method passing itself a recursive alias that ignores its
// type argument reaches a fixed point in reachability analysis (#9294).
TEST_F(RecursiveTypeAliasTest, ClassAndMethodPassIgnoredRecursiveAliasTypeArg)
{
  const char* cases[] =
  {
    // Class passing itself a recursive alias that ignores X (#9294).
    "type A1[X] is (None | Array[A1[X]])\n"
    "class Node[X]\n"
    "  let next: (None | Node[A1[X]]) = None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Node[String]\n",

    // Generic method passing itself a recursive alias that ignores X.
    "type A1[X] is (None | Array[A1[X]])\n"
    "primitive P\n"
    "  fun f[X](b: Bool) =>\n"
    "    if b then f[A1[X]](false) end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[String](true)\n",

    // Wrapped unused type argument in a class field.
    "type A1[X] is (None | Array[A1[X]])\n"
    "class Node[X]\n"
    "  let next: (None | Node[A1[Array[X]]]) = None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Node[String]\n",

    // Interoperability between written Node[A1[String]] and reified field type.
    "type A1[X] is (None | Array[A1[X]])\n"
    "class Node[X]\n"
    "  var next: (None | Node[A1[X]]) = None\n"
    "  fun ref set(n: Node[A1[X]]) => next = n\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n1: Node[String] ref = Node[String]\n"
    "    let n2: Node[A1[String]] ref = Node[A1[String]]\n"
    "    n1.set(n2)\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "reach"));
  }
}

// Constructable and linked constraints on unused alias parameters stay valid
// across reification, including lambda captures and self-recursion.
TEST_F(RecursiveTypeAliasTest, IgnoredAliasArgConstructableOrLinkedConstraint)
{
  const char* cases[] =
  {
    // Constructable constraint on recursive alias reified in PASS_EXPR and
    // captured in a lambda (which re-checks constraints on the reified type).
    "interface val Make\n"
    "  new val create()\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "type R[X: Make val] is (None | Array[R[X]])\n"
    "class Holder[P: Make val]\n"
    "  fun foo(): R[P] => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Holder[Impl].foo()\n"
    "    let f = {() => x }\n"
    "    f()\n",

    // Constructable constraint on self-recursive interface via non-recursive
    // concrete alias (peels inner D[Impl, U8] -> Impl).
    "interface val Make\n"
    "  new val create()\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "type D[X: Make val, Y] is Impl\n"
    "interface I[X: Make val]\n"
    "  fun f(): I[D[X, U8]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[Impl]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Linked constraint X: Y where inner and outer sibling args differ:
    // D[D[String, String], U8] must not peel String into D[String, U8].
    "type D[X: Y, Y] is U8\n"
    "class Holder[T: U8]\n"
    "  fun make(): D[T, U8] => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Holder[D[String, String]].make()\n"
    "    let f = {() => x }\n"
    "    f()\n",

    // Linked constraint on recursive alias reified in PASS_EXPR and captured
    // in a lambda (exercises both directions of typealias_param_is_linked).
    "type R[X: Y, Y] is (None | Array[R[X, Y]])\n"
    "class Holder[A: B, B]\n"
    "  fun foo(): R[A, B] => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Holder[U8, U8].foo()\n"
    "    let f = {() => x }\n"
    "    f()\n",

    // Reverse linked constraint: unused X is unconstrained while used Y
    // depends on X.
    "class Box[T]\n"
    "type D[X, Y: Box[X]] is (Y | None)\n"
    "class Holder[A, B: Box[A]]\n"
    "  fun foo(): D[A, B] => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Holder[U8, Box[U8]].foo()\n"
    "    let f = {() => x }\n"
    "    f()\n",

    // Linked constraint on self-recursive interface with matching sibling Y.
    "type D[X: (Y | None), Y] is (Y | None)\n"
    "interface I[X: (Y | None), Y]\n"
    "  fun f(): I[D[X, Y], Y]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[None, U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Self-referential constraint on an unlinked unused parameter (X: Box[X])
    // must not be replaced by None.
    "interface Box[T]\n"
    "class C is Box[C]\n"
    "type D[X: Box[X], Y] is (Y | None)\n"
    "class Holder[P: Box[P]]\n"
    "  fun foo(): D[P, U8] => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Holder[C].foo()\n"
    "    let f = {() => x }\n"
    "    f()\n",

    // Wrapped inner alias inside a compound arg exercises recursive
    // find_same_alias_args traversal.
    "type D[X: (Y | None), Y] is (Y | None)\n"
    "interface I[X: (Y | None), Y]\n"
    "  fun f(): I[D[(X | None), Y], Y]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[None, U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Mutually linked unused parameters growing together (#9539).
    "type D[X: Y, Y] is U8\n"
    "interface I[X: Y, Y]\n"
    "  fun f(): I[D[X, Y], D[X, Y]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8, U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Mutually linked unused parameters alongside a used parameter (#9539).
    "type D[X: Y, Y, Z] is (Z | None)\n"
    "interface I[X: Y, Y, Z]\n"
    "  fun f(): I[D[X, Y, Z], D[X, Y, Z], Z]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8, U8, String]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Recursive alias with mutually linked unused parameters in reach (#9539).
    "type R[X: Y, Y] is (None | Array[R[X, Y]])\n"
    "class Node[X: Y, Y]\n"
    "  let next: (None | Node[R[X, Y], R[X, Y]]) = None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Node[None, (U8 | None)]\n",

    // Heterogeneous inner instances in a linked pair peel together from one
    // inner instance and keep constraints valid in lambda capture (#9539).
    "type D[X: Y, Y] is U8\n"
    "class Holder[A: B, B]\n"
    "  fun make(): D[A, B] => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Holder[D[String, String], D[U8, U8]].make()\n"
    "    let f = {() => x }\n"
    "    f()\n",

    // Only a later linked slot grows, so the linked-peel search must continue
    // past an earlier linked slot that returns NULL (#9539).
    "type D[X: Y, Y: Any val] is Any val\n"
    "interface I[X: Y, Y: Any val]\n"
    "  fun f(): I[X, D[X, Y]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[U8, U8]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n",

    // Linked pair before an unlinked constructable parameter on the same alias
    // exercises unlinked-before-linked pass ordering (#9539).
    "interface val Make\n"
    "  new val create()\n"
    "class val Impl\n"
    "  new val create() => None\n"
    "type D[X: Y, Y, W: Make val] is Impl\n"
    "interface I[X: Y, Y, W: Make val]\n"
    "  fun f(): I[D[X, Y, W], D[X, Y, W], D[X, Y, W]]\n"
    "interface J\n"
    "  fun f(): J\n"
    "primitive P\n"
    "  fun g(x: I[Impl, Impl, Impl]): J => x\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "reach"));
  }
}

// Unused alias type arguments are still validated in PASS_TRAITS, PASS_FLATTEN,
// and PASS_EXPR, and genuinely growing used arguments are still rejected.
TEST_F(RecursiveTypeAliasTest, IgnoredAliasArgStillChecksErrors)
{
  {
    // Constructable constraint violation in a copied trait method is still
    // rejected.
    const char* src =
      "interface Bar\n"
      "  new create()\n"
      "type D[X: Bar, Y] is (Y | None)\n"
      "trait T[P: Bar]\n"
      "  fun foo(): D[P, U8] => 0\n"
      "class C is T[Bar]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    const char* errs[] = {
      "a constructable constraint can only be fulfilled by a concrete "
      "type argument",
      NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Invalid viewpoint in an unconstrained unused arg of a copied trait method
    // is still rejected (isolates PASS_TRAITS guard).
    const char* src =
      "class Foo\n"
      "type D[X, Y] is (Y | None)\n"
      "trait T[P]\n"
      "  fun foo(): D[P->U8, U8] => 0\n"
      "class C is T[Foo tag]\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't be a viewpoint", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Invalid viewpoint in alias body's unused arg inside a method body is
    // still rejected (isolates TK_TYPE guard after PASS_TRAITS).
    const char* src =
      "class Foo\n"
      "type D[X, Y] is (Y | None)\n"
      "type Bad[A] is D[A->U8, U8]\n"
      "class C\n"
      "  fun f() =>\n"
      "    let x: Bad[Foo tag] = None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't be a viewpoint", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Invalid viewpoint in a lambda type inside an alias is still rejected.
    const char* src =
      "class Foo\n"
      "type D[X, Y] is (Y | None)\n"
      "type Bad[A] is {(): D[A->U8, U8]}\n"
      "class C\n"
      "  fun f() =>\n"
      "    let x: (Bad[Foo tag] | None) = None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't be a viewpoint", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Invalid viewpoint in an alias default type argument is still rejected
    // (isolates reify_alias_default / reify_default).
    const char* src =
      "class Foo\n"
      "type D[X, Y] is (Y | None)\n"
      "type Outer[A, B = D[A->U8, U8]] is B\n"
      "class C\n"
      "  fun f() =>\n"
      "    let x: Outer[Foo tag] = None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't be a viewpoint", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Invalid viewpoint in a class default type argument is still rejected
    // (isolates reify_default with non-TK_TYPE parent after PASS_TRAITS).
    const char* src =
      "class Foo\n"
      "type D[X, Y] is (Y | None)\n"
      "class Outer[A, B = D[A->U8, U8]]\n"
      "class C\n"
      "  fun f() =>\n"
      "    let x: (Outer[Foo tag] | None) = None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't be a viewpoint", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Refused capability in an unused alias arg inside a lambda type of an
    // alias is still rejected inside a deferred lambda literal (PASS_EXPR).
    const char* src =
      "type D[X, Y] is (Y | None)\n"
      "type Bad[A] is {(): D[A ref, U8]}\n"
      "class C[T]\n"
      "  fun f() =>\n"
      "    let g = {() =>\n"
      "      let x: (Bad[T] | None) = None\n"
      "      x\n"
      "    }\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"can't apply capability 'ref'", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }

  {
    // Genuinely growing used alias type argument is still rejected.
    const char* src =
      "type Keep[X] is (Array[X] | None)\n"
      "interface I[X]\n"
      "  fun f(): I[Keep[X]]\n"
      "interface J\n"
      "  fun f(): J\n"
      "primitive P\n"
      "  fun g(x: I[U8]): J => x\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"function body isn't the result type", NULL};
    DO(test_expected_errors(src, "verify", errs));
  }
}

static const char* const isect_cycle_defs =
  "trait T1\n"
  "interface val RecIface[X]\n"
  "  fun r(): (X | None)\n"
  "class NomDef[X, Y = (Seq[X] val & Any val)]\n"
  "type Rec1[Q] is (None | Array[(Q & Any val)] val | Array[Rec1[Q]])\n"
  "type RecDef[X, Y = (X & Any val)] is\n"
  "  (None | Array[Y] | Array[RecDef[X, Y]])\n"
  "type Wrap[X] is NomDef[X]\n"
  "type Drop[X] is None\n"
  "type Id[X] is X\n"
  "type MyCon[X] is (X & Any val)\n"
  "type AV[X, Z = Seq[X] val, Y = (Seq[X] val & Z)] is Array[Y]\n"
  "type Lam[X] is {((X & Any val)): None} val\n"
  "type ConSeq[X] is Seq[(X & Any val)] val\n";

static const char* const isect_cycle_error =
  "type alias 'R' can't contain itself inside an intersection type";

TEST_F(RecursiveTypeAliasTest, CycleThroughAnIntersection)
{
  static const char* const aliases[] =
  {
    "type R is (None | Array[(R & Any val)] val)\n",
    "type R is (None | Array[((T1 val | R) & Any val)] val)\n",
    "type R is (T1 val & RecIface[((R & T1 val) | None)] val)\n",

    // The recursion is inside a type argument, a lambda type or a tuple.
    "type R is (None | (Seq[R] val & RecIface[R] val))\n",
    "type R is (None | (T1 val & {(): R} val))\n",
    "type R is (None | {((R & T1 val)): None} val)\n",
    "type R is (None | {(): {((R & T1 val)): None} val} val)\n",
    "type R is (None | Array[(T1 val, (R & Any val))])\n",

    // Through type parameters of other aliases and their defaults.
    "type R is (None | Array[Rec1[R]])\n",
    "type R is (None | Array[RecDef[R]])\n",
    "type R is (None | NomDef[R])\n",
    "type R is (None | Wrap[R])\n",
    "type R is (None | Wrap[Id[R]])\n",
    "type R is (None | AV[R])\n",
    "type R is (None | {(): AV[R]} val)\n",
    "type R is (None | Array[R] | {[A: AV[R]](A): None} val)\n",
    "type Other[X, Z = Seq[X] val, Y = (Seq[X] val & Z)] is Y\n"
    "type R is (None | Array[R] | Array[{[A: Other[R]](A): None} val])\n",
    "type Other[X, Z = Seq[X] val, Y = (Seq[X] val & Z)] is None\n"
    "type R is (None | Array[R] | Other[R])\n",
    "type Other[Q] is {[A: AV[Q]](A): None} val\n"
    "type R is (None | Array[Other[R]])\n",
    "type Other[X, Y = Seq[X] val] is Array[(Y & Any val)]\n"
    "type R is (None | Other[R])\n",
    "class C[X, Y = (Seq[X] val & Any val)]\n"
    "type R is (None | C[R])\n",
    "type Other is (String val | Array[Other])\n"
    "type D[A: Any #any, B: Other = B->String val] is Array[(A & T1 val)]\n"
    "type R is (None | Array[R] | D[R])\n",
    "class C[X, Y = (X & X)]\n"
    "type R is (None | C[R])\n",
    "type R is (None | Lam[R])\n",
    "type R[X = (R[U8] & Any val)] is (None | Array[R] | Array[X])\n",

    // Drop doesn't use its type argument.
    "type R is (None | Array[R] | Drop[(R & Any val)])\n",
    "type R is (None | Array[Other])\n"
    "type Other is (U8 | Array[R] | Drop[(Other & Any val)])\n",
    "type R is (None | {(): R} val | Drop[(R & Any val)])\n",
    "type R is (None | Array[Other] | Drop[(R & Any val)])\n"
    "type Other is (None | Array[R])\n",
    "type R is (None | Array[R] |\n"
    "  {(Drop[(RecIface[R] val & T1 val)]): None} val)\n",

    "type R is (None | Array[R] | Drop[(Other & Any val)])\n"
    "type Other is Array[R]\n",
    "type R is (None | Array[R] | Drop[{(): (R & Any val)} val])\n",
    "type R is (None | Array[R] | Drop[Other] | Drop[(Other & Any val)])\n"
    "type Other is Array[R]\n",
    "type R is (None | Array[R] |\n"
    "  Drop[{[A: Id[(R & Any val)]](A): None} val])\n",

    // The intersection is in another alias, which isn't recursive.
    "type R is (None | Array[R] | Drop[Other])\n"
    "type Other is (RecIface[R] val & T1 val)\n",
    "type R is (None | Array[R] | Array[Other])\n"
    "type Other is Drop[(RecIface[R] val & T1 val)]\n",
    "type R is (None | Array[R] | Other)\n"
    "type Other is Drop[(R & Any val)]\n",

    // Rec2 is recursive, so a type argument that it doesn't use stays in place.
    "type Rec2[Q] is (T1 val | Array[Rec2[Q]] val)\n"
    "type R is (None | Array[R] | Array[(Rec2[R] & RecIface[U8] val)])\n",
    "type Rec2[Q] is (T1 val | Array[Rec2[Q]] val)\n"
    "type Other[Q] is Rec2[Q]\n"
    "type R is (None | Array[R] | Array[(Other[R] & RecIface[U8] val)])\n",
    "type Rec2[Q] is (T1 val | Array[Rec2[Q]] val)\n"
    "type Rec3[Q] is\n"
    "  (None | Array[Rec3[Q]] | Array[(Rec2[Q] & RecIface[U8] val)])\n"
    "type R is (None | Array[R] | Array[Rec3[R]])\n",

    // The intersection is a value type in the definition of Rec2, wherever a
    // reference to Rec2 is.
    "type Rec2[Q] is (None | (RecIface[Q] val & Any val) | Array[Rec2[U8]])\n"
    "type R is (None | Array[{[A: Rec2[R]](A): None} val])\n",
    "type Rec2[Q] is (None | (RecIface[Q] val & Any val) | Array[Rec2[U8]])\n"
    "type Other[X] is Array[{[A: Rec2[X]](A): None} val]\n"
    "type R is (None | Other[R])\n",

    // A type argument in a constraint isn't a type constraint, and neither is a
    // default.
    "type R is (None | Array[{[A: Id[(R & Any val)]](A): None} val])\n",
    "type R is (None | Array[R] | Array[{[A: ConSeq[R]](A): None} val])\n",
    "type R is (None | Array[R] |\n"
    "  Array[{[A: T1 val = (R & T1 val)](A): None} val])\n"
  };

  for(const char* alias : aliases)
  {
    for(bool first : {false, true})
    {
      std::string src = std::string(first ? alias : "") + isect_cycle_defs +
        (first ? "" : alias);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      const char* errs[] = {isect_cycle_error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }
  }
}

TEST_F(RecursiveTypeAliasTest, CycleOfTwoAliasesThroughAnIntersection)
{
  const char* src =
    "trait T\n"
    "type R is (None | Array[S])\n"
    "type S is (U8 | Array[(R & T val)])\n";

  // The error is for the first alias, and it names the intersection in the
  // other one.
  const char* errs[] = {isect_cycle_error, NULL};
  DO(test_expected_errors(src, "expr", errs));
  errormsg_t* frame = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, frame);
  EXPECT_STREQ("this is the intersection type", frame->msg);
  EXPECT_EQ((size_t)3, frame->line);
}

TEST_F(RecursiveTypeAliasTest, PositionOfACycleThroughAnIntersection)
{
  // The error names the first intersection.
  const char* two =
    "trait T\n"
    "type R is (None |\n"
    "  Array[(R & T val)] |\n"
    "  Array[(R & Any val)])\n";
  const char* errs[] = {isect_cycle_error, NULL};
  DO(test_expected_errors(two, "expr", errs));
  errormsg_t* frame = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, frame);
  EXPECT_EQ((size_t)3, frame->line);

  // The outer one of two intersections, and the alias that has it in a type
  // argument.
  TearDown();
  SetUp();
  const char* outer =
    "type Drop[X] is None\n"
    "type R is (None | Array[R] |\n"
    "  Drop[\n"
    "    (Seq[(R & Any val)] val\n"
    "      & Any val)])\n";
  DO(test_expected_errors(outer, "expr", errs));
  frame = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, frame);
  EXPECT_STREQ("this is the intersection type", frame->msg);
  EXPECT_EQ((size_t)5, frame->line);
  ASSERT_NE((void*)NULL, frame->frame);
  EXPECT_STREQ("it's in a type argument of 'Drop', so it counts even in a "
    "constraint, and even if 'Drop' doesn't use the argument",
    frame->frame->msg);
  EXPECT_EQ((size_t)3, frame->frame->line);

  // The intersection is in Rec1, and R is in the type argument.
  TearDown();
  SetUp();
  const char* arg =
    "type Rec1[Q] is (None | Array[(Q & Any val)] val)\n"
    "type R is (None |\n"
    "  Array[Rec1[R]])\n";
  DO(test_expected_errors(arg, "expr", errs));
  frame = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, frame);
  EXPECT_STREQ("'Rec1' uses this type argument in an intersection type",
    frame->msg);
  EXPECT_EQ((size_t)3, frame->line);
}

TEST_F(RecursiveTypeAliasTest, EachCycleThroughAnIntersectionIsAnError)
{
  const char* src =
    "trait T\n"
    "type A is (None | Array[(A & T val)])\n"
    "type B is (None | Array[(B & T val)] | Array[(B & Any val)])\n"
    "type Good is (None | Array[Good])\n";

  const char* errs[] = {
    "type alias 'A' can't contain itself inside an intersection type",
    "type alias 'B' can't contain itself inside an intersection type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(RecursiveTypeAliasTest, IntersectionInALongChainOfAliases)
{
  // The last alias has the intersection, and each other alias passes its type
  // parameter to the next one. The steps declare the aliases in forward, mixed
  // and backward order.
  const char* errs[] = {isect_cycle_error, NULL};

  for(int step : {1, 1009, 3999})
  {
    std::string src;

    for(int i = 0; i < 4000; i++)
    {
      int n = (i * step) % 4000;
      src += "type A" + std::to_string(n) + "[X] is A" +
        std::to_string(n + 1) + "[X]\n";
    }

    src += "type A4000[X] is Array[(X & Any val)]\n"
      "type R is (None | A0[R])\n";
    TearDown();
    SetUp();
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(RecursiveTypeAliasTest, IntersectionsThatNoCycleGoesThrough)
{
  static const char* const aliases[] =
  {
    "type R is (None | Array[R])\n",
    "type R is (None | {(R): None} val)\n",

    // Tree doesn't name R, so no cycle goes through the intersection.
    "type Tree is (T1 val | RecIface[Tree] val)\ntype R is (Tree & Any val)\n",
    "type Tree is (T1 val | RecIface[Tree] val)\n"
    "type R is (None | Array[(Tree & Any val)] | Array[R])\n",

    // Other is recursive, and the intersection is in its definition only.
    "type Other[X] is (None | Array[Other[X]])\n"
    "type R is (None | Array[R] | Array[(T1 val & RecIface[Other[U8]] val)])\n",

    // Drop doesn't use its type argument, so Other doesn't lead back to R.
    "type Other is (None | Array[Other] | Drop[(R & Any val)])\n"
    "type R is (None | Array[R] | Array[Other])\n",

    // DropT doesn't use R, so only a T1 is left in the intersection.
    "type DropT[X] is T1 val\n"
    "type Other is DropT[R]\n"
    "type R is (None | Array[R] | Array[(Other & RecIface[U8] val)])\n",
    "type DropT[X] is T1 val\n"
    "type Other is DropT[Id[R]]\n"
    "type R is (None | Array[R] | Array[(Other & RecIface[U8] val)])\n",
    "type DropT[X] is T1 val\n"
    "type Other[X, Y = DropT[X]] is Array[(Y & RecIface[U8] val)]\n"
    "type R is (None | Array[R] | Other[R])\n",
    "type DropT[X] is T1 val\n"
    "type R is (None | Array[R] |\n"
    "  Array[(RecIface[U8] val & {(DropT[R]): None} val)])\n",
    "type DropT[X] is T1 val\n"
    "type R is (None | Array[R] | Array[(DropT[R] & RecIface[U8] val)])\n",
    "type DropT[X] is T1 val\n"
    "type F[X] is Array[(X & Any val)]\n"
    "type R is (None | Array[R] | F[DropT[R]])\n",

    "type R is (None | Array[R] | {(): AV[U8]} val)\n",

    // The check first runs before B's default is filled in.
    "type Other is (String val | Array[Other])\n"
    "type D[A: Any #any, B: Other = B->String val] is Array[A]\n"
    "type R is (None | Array[R] | D[U8])\n",

    // These are type constraints.
    "type R is (None | Array[R] | Array[{[A: (R & Any val)](A): None} val])\n",
    "type R is (None | Array[{[A: MyCon[R]](A): None} val])\n",
    "type R is (None | Array[R] |\n"
    "  Array[{[A: (T1 val | (R & Any val))](A): None} val])\n",

    // Drop doesn't use Other, so Other isn't recursive, and its intersection is
    // a type constraint there.
    "type Other is (R & Any val)\n"
    "type R is (None | Array[R] | Drop[{[A: Other](A): None} val])\n",

    // Drop doesn't use its type argument, so R isn't recursive.
    "type R is (None | Drop[(R & Any val)])\n",
    "type R is (None | Drop[Id[(R & Any val)]])\n",

    // R doesn't refer to Rec1 with itself as the type argument.
    "type R is (None | Array[Rec1[T1 val]] | Array[R])\n",
    "type R is (None | Array[R])\ntype S is (None | Array[Rec1[R]])\n"
  };

  for(const char* alias : aliases)
  {
    std::string src = std::string(isect_cycle_defs) + alias;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(RecursiveTypeAliasTest, CycleThroughAnIntersectionInBoundedTime)
{
  // Each level names the one below it twice. The check has to come before the
  // passes that expand the aliases.
  std::string src =
    "class Box[X: Any #any*]\n"
    "type W0[X, Y: Any #any*] is (X | Box[Y!])\n";

  for(int i = 1; i <= 4; i++)
  {
    std::string below = "W" + std::to_string(i - 1) + "[";
    src += "type W" + std::to_string(i) + "[X, Y: Any #any*] is " + below +
      below + "X, Y], Y]\n";
  }

  src += "type R is W4[None, (R & Any tag)]\n"
    "primitive P\n  fun f(x: R) => None\n";
  const char* errs[] = {isect_cycle_error, NULL};
  DO(test_expected_errors(src.c_str(), "expr", errs));
}

// `Other` is only another name for `Rec`, so the two arguments have the same
// type. The lambda type in `Rec` leads back to `Rec`, and the element of the
// array has a viewpoint.
TEST_F(RecursiveTypeAliasTest, OtherNameForAnAliasWithALambdaAndAViewpoint)
{
  for(const char* body : {"(None | {(Rec!)} | Array[box->(Rec! | U8)] iso)",
    "(Array[box->(U8 | Rec!)] iso | None | {(Rec!)})",
    "(None | {(Rec)} | Array[box->(Rec | U8)])"})
  {
    for(const char* other : {"Rec", "Id[Rec]"})
    {
      for(const char* args : {"x, y", "y, x"})
      {
        std::string src = std::string("class Cell[A]\n"
          "type Id[X] is X\n"
          "type Rec is ") + body + "\n"
          "type Other is " + other + "\n"
          "primitive P\n"
          "  fun two[A](x: A, y: A) => None\n"
          "  fun f(x: Cell[(Rec | U8)], y: Cell[(U8 | Other)]) =>\n"
          "    two(" + args + ")\n"
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

// Each lambda type that is written has its own definition. That makes no
// difference, unless nothing satisfies the constraint of a type parameter of
// its method. Then a viewpoint through it can't be compared with another one.
TEST_F(RecursiveTypeAliasTest, LambdaTypesWithAnAliasWithALambdaAndAViewpoint)
{
  struct { const char* typeparams; const char* x; const char* y; bool fits; }
    rows[] = {
    {"", "{(Rec)}", "{(Rec)}", true},
    {"", "{(Rec): U8}", "{(Other): U8}", true},
    {"", "{[M](Rec, M)}", "{[N](Other, N)}", true},
    {"", "{[M: C1 val](Rec): M->Foo ref}", "{[N: C1 val](Other): N->Foo ref}",
      true},
    {"[U: C1 val]", "{[M: U](Rec): M->Foo ref}", "{[N: U](Other): N->Foo ref}",
      true},
    {"", "{[M: (C1 val & C2 val)](Rec): M->Foo ref}",
      "{[N: (C1 val & C2 val)](Other): N->Foo ref}", false},
    {"[U: (C1 val & C2 val)]", "{[M: U](Rec): M->Foo ref}",
      "{[N: U](Other): N->Foo ref}", false}};

  for(auto& row : rows)
  {
    std::string src = std::string("class Cell[A]\n"
      "class val C1\n"
      "class val C2\n"
      "class ref Foo\n"
      "type Rec is (None | {(Rec!)} | Array[box->(Rec! | U8)] iso)\n"
      "type Other is Rec\n"
      "primitive P\n"
      "  fun two[A](x: A, y: A) => None\n"
      "  fun f") + row.typeparams + "(x: Cell[" + row.x + "], y: Cell[" +
      row.y + "]) =>\n"
      "    two(x, y)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(row.fits)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERROR(src.c_str());
    }
  }
}

// The viewpoint changes nothing in `Rec`, so it gives `Rec`, also if it's
// written with another name.
TEST_F(RecursiveTypeAliasTest, ViewpointOfAnotherNameForAnAlias)
{
  for(const char* other : {"Rec", "Id[Rec]", "Id[Id[Rec]]"})
  {
    for(const char* view : {"this->", "box->"})
    {
      for(const char* args : {"x, y", "y, x"})
      {
        std::string src = std::string("class Cell[A]\n"
          "type Id[X] is X\n"
          "type Rec is (None | Array[Rec] val)\n"
          "type Other is ") + other + "\n"
          "primitive P\n"
          "  fun two[A](x: A, y: A) => None\n"
          "  fun f(x: Cell[" + view + "Rec], y: Cell[" + view + "Other]) =>\n"
          "    two(" + args + ")\n"
          "  fun g(x: Cell[" + view + "(Rec | U8)],\n"
          "    y: Cell[" + view + "(U8 | Other)])\n"
          "  =>\n"
          "    two(" + args + ")\n"
          "actor Main\n"
          "  new create(env: Env) => None\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        TEST_COMPILE(src.c_str());
      }
    }
  }
}
