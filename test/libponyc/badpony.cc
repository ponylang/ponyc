#include <gtest/gtest.h>
#include <platform.h>

#include <cstring>

#include "util.h"


/** Pony code that parses, but is erroneous. Typically type check errors and
 * things used in invalid contexts.
 *
 * We build all the way up to and including code gen and check that we do not
 * assert, segfault, etc but that the build fails and at least one error is
 * reported.
 *
 * There is definite potential for overlap with other tests but this is also a
 * suitable location for tests which don't obviously belong anywhere else.
 */

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

// Single error with its primary message plus a continuation frame.
// 'primary' and 'note' are matched as substrings.
#define TEST_ERROR_WITH_NOTE(src, primary, note) \
  { const char* errs[] = {primary, NULL}; \
    const char* frame_strs[] = {note, NULL}; \
    const char** frames[] = {frame_strs, NULL}; \
    DO(test_expected_error_frames(src, "ir", errs, frames)); }


class BadPonyTest : public PassTest
{};


// Cases from reported issues

TEST_F(BadPonyTest, ClassInOtherClassProvidesList)
{
  // From issue #218
  const char* src =
    "class Named\n"
    "class Dog is Named\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "invalid provides type. Can only be interfaces, traits and intersects of those.");
}

TEST_F(BadPonyTest, TypeParamMissingForTypeInProvidesList)
{
  // From issue #219
  const char* src =
    "trait Bar[A]\n"
    "  fun bar(a: A) =>\n"
    "    None\n"

    "trait Foo is Bar // here also should be a type argument, like Bar[U8]\n"
    "  fun foo() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "not enough type arguments");
}

TEST_F(BadPonyTest, TupleIndexIsZero)
{
  // From issue #397
  const char* src =
    "primitive Foo\n"
    "  fun bar(): None =>\n"
    "    (None, None)._0";

  TEST_ERRORS_1(src, "Did you mean _1?");
}

TEST_F(BadPonyTest, TupleIndexIsOutOfRange)
{
  // From issue #397
  const char* src =
    "primitive Foo\n"
    "  fun bar(): None =>\n"
    "    (None, None)._3";

  TEST_ERRORS_1(src, "Valid range is [1, 2]");
}

TEST_F(BadPonyTest, InvalidLambdaReturnType)
{
  // From issue #828
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    {(): tag => this }\n";

  TEST_ERRORS_1(src, "lambda return type: tag");
}

TEST_F(BadPonyTest, InvalidMethodReturnType)
{
  // From issue #828
  const char* src =
    "primitive Foo\n"
    "  fun bar(): iso =>\n"
    "    U32(1)\n";

  TEST_ERRORS_1(src, "function return type: iso");
}

TEST_F(BadPonyTest, TypeErrorInFFIArguments)
{
  // From issue #2114
  const char *src =
    "use @foo[None](i: Pointer[U32])\n"
    "actor Main\n"
    "  fun create(env: Env) =>\n"
    "    @foo(addressof U32(0))";

  TEST_ERRORS_1(src, "can only take the address of a local, field or method");
}

TEST_F(BadPonyTest, ObjectLiteralUninitializedField)
{
  // From issue #879
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object\n"
    "      let x: I32\n"
    "    end";

  TEST_ERRORS_1(src, "object literal fields must be initialized");
}

TEST_F(BadPonyTest, LambdaCaptureVariableBeforeDeclarationWithTypeInferenceExpressionFail)
{
  // From issue #1018
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {()(x) => None }\n"
    "    let x = 0";

   TEST_ERRORS_1(src, "declaration of 'x' appears after use");
}

TEST_F(BadPonyTest, TypeAliasRecursionThroughTypeParameterInTuple)
{
  // From issue #901. The recursion has a constructive edge (Foo
  // appears inside Array's typearg position). The body is a tuple
  // around a union-free shape — there is no union anywhere reachable
  // from Foo's body to provide a non-recursive alternative, so the
  // legality pass rejects it for lack of a base case.
  const char* src =
    "type Foo is (Array[Foo], None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "add a non-recursive alternative");
}


TEST_F(BadPonyTest, TypeAliasDirectUnionSelfReference)
{
  // type A is (A | None) — A appears directly as a union member of its
  // own body. The recursive arm has no constructor wrapping it (no
  // class, no nominal typearg position), so there's no constructive
  // edge in the cycle and the legality pass rejects.
  const char* src =
    "type A is (A | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't be infinitely recursive");
}


TEST_F(BadPonyTest, TypeAliasMutualThroughUnionMembers)
{
  // X and Y mutually recurse through union members only. Each cycle
  // edge is a bare alias reference inside a union — no constructor
  // wraps the recursion, so it's unproductive even though each union
  // has a non-recursive member. Pin the multi-alias variant of the
  // hint so a refactor that changes the wording is caught.
  const char* src =
    "type X is (Y | String)\n"
    "type Y is (X | U32)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  const char* errs[] = {"can't be infinitely recursive", NULL};
  const char* frame_strs[] = {
    "alias 'Y' is part of the same cycle",
    "the recursion must thread through a class's type argument "
    "(e.g., 'Array[<typearg>]'); recursion that never passes through one "
    "has no finite layout",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  test_expected_error_frames(src, "ir", errs, frames);
}


TEST_F(BadPonyTest, TypeAliasLargeCycleTruncatesPerAliasFramesSingular)
{
  // Smallest cycle that hides exactly one alias behind the cap.
  // scc_size = 5 with cap = 3 leaves 1 alias hidden, so the summary
  // frame must read "alias is" not "aliases are". Pins the singular
  // form so a future refactor that drops the singular branch is caught.
  const char* src =
    "type A1 is (None | A2)\n"
    "type A2 is (None | A3)\n"
    "type A3 is (None | A4)\n"
    "type A4 is (None | A5)\n"
    "type A5 is (None | A1)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  const char* errs[] = {"can't be infinitely recursive", NULL};
  const char* frame_strs[] = {
    "alias 'A2' is part of the same cycle",
    "alias 'A3' is part of the same cycle",
    "alias 'A4' is part of the same cycle",
    "(and 1 more alias is part of this cycle)",
    "the recursion must thread through a class's type argument "
    "(e.g., 'Array[<typearg>]'); recursion that never passes through one "
    "has no finite layout",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  test_expected_error_frames(src, "ir", errs, frames);
}


TEST_F(BadPonyTest, TypeAliasLargeCycleTruncatesPerAliasFrames)
{
  // Ten aliases in a cycle. Caps the per-alias "is part of the same
  // cycle" fan-out at three frames plus a summary frame counting the
  // remaining aliases. Beyond a handful, source pointers stop helping
  // the user diagnose the cycle, and ast_error_frame's tail-walking
  // append makes the unbounded loop O(N^2) — at scc_size = 50000 the
  // pre-cap loop took ~22s walking the frame chain. The cycle path in
  // the headline names every alias in order, so the per-alias frames
  // are redundant detail past the first few.
  //
  // Pin: A2..A4 each get a frame, A5..A9 do NOT, the summary frame
  // names the remaining count, and the suggestion frame still emits
  // last. Counterfactual: removing the cap restores the unbounded
  // fan-out and the frame count below would fail (10 aliases would
  // produce 9 alias frames + 1 suggestion = 10, not 4 + summary +
  // suggestion = 5).
  const char* src =
    "type A1 is (None | A2)\n"
    "type A2 is (None | A3)\n"
    "type A3 is (None | A4)\n"
    "type A4 is (None | A5)\n"
    "type A5 is (None | A6)\n"
    "type A6 is (None | A7)\n"
    "type A7 is (None | A8)\n"
    "type A8 is (None | A9)\n"
    "type A9 is (None | A10)\n"
    "type A10 is (None | A1)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  const char* errs[] = {"can't be infinitely recursive", NULL};
  const char* frame_strs[] = {
    "alias 'A2' is part of the same cycle",
    "alias 'A3' is part of the same cycle",
    "alias 'A4' is part of the same cycle",
    "(and 6 more aliases are part of this cycle)",
    "the recursion must thread through a class's type argument "
    "(e.g., 'Array[<typearg>]'); recursion that never passes through one "
    "has no finite layout",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  test_expected_error_frames(src, "ir", errs, frames);
}


TEST_F(BadPonyTest, TypeAliasRecursionThroughTuple)
{
  // type IntList is (None | (U32, IntList)) — IntList recurs through
  // a tuple element. Tuples are inline value types in Pony, so the
  // tuple's layout would have to inline another IntList, which would
  // have to inline another tuple, and so on without bound. There is
  // no finite layout. Recursion through a nominal's typeargs (Array[T]
  // etc.) is legal because nominal classes break the recursion at the
  // heap pointer.
  //
  // Pin the headline cycle suffix and the suggestion text with the
  // alias name interpolated so a reword of report_illegal_cycle is
  // caught.
  const char* src =
    "type IntList is (None | (U32, IntList))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: IntList -> IntList)",
    "the recursion must thread through a class's type argument, "
    "e.g., 'Array[IntList]'");
}

TEST_F(BadPonyTest, TypeAliasRecursionWithoutBaseCase)
{
  // type A is Array[A] — the cycle has a constructive edge (A appears
  // inside Array's typearg position, which is sound), but the alias
  // body is a bare nominal with no union to provide a non-recursive
  // alternative. Without a base case in any reachable union, the type
  // has no constructible inhabitant, so the legality pass rejects it.
  // Pin the suggestion text so a refactor that changes the hint
  // silently is caught.
  const char* src =
    "type A is Array[A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "add a non-recursive alternative in a union, e.g., "
    "'type A is (None | <body>)'");
}

TEST_F(BadPonyTest, TypeAliasWrapWithoutBaseCase)
{
  // X expands to Array[X], which has no union, so no base case.
  const char* src =
    "type Wrap[T] is Array[T]\n"
    "type X is Wrap[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't be infinitely recursive");
}

TEST_F(BadPonyTest, TypeAliasMutualThroughWrapWithoutBaseCase)
{
  // SCC {A, B} mutually recursive through a non-recursive Wrap that
  // has no union. Cross-SCC ref to Wrap, followed into Wrap's body,
  // finds Array[T] — no union, no base case. Should be rejected.
  // Pin the multi-alias base-case hint so a refactor that changes the
  // wording is caught.
  const char* src =
    "type Wrap[T] is Array[T]\n"
    "type A is Wrap[B]\n"
    "type B is Wrap[A]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  const char* errs[] = {"can't be infinitely recursive", NULL};
  const char* frame_strs[] = {
    "alias 'B' is part of the same cycle",
    "add a non-recursive alternative in a union somewhere in the "
    "cycle (e.g., '(None | ...)') so the type has a base case",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  test_expected_error_frames(src, "ir", errs, frames);
}

TEST_F(BadPonyTest, TypeAliasDirectSelfReference)
{
  // type A is A — bare self-reference at the alias body's top level.
  // No constructor, no union, no class wraps the recursion. The
  // legality pass rejects: there's no constructive edge in the
  // cycle. From the Phase 3 plan's TypeAliasDirectPositionSelfRecursion
  // case. Pin the suggestion text too so a refactor that changes the
  // hint silently is caught.
  const char* src =
    "type A is A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "the recursion must thread through a class's type argument, "
    "e.g., 'Array[A]'");
}

TEST_F(BadPonyTest, TypeAliasIntersectionNotBaseCase)
{
  // type A is Array[(A & Any)] — A appears inside an intersection
  // inside Array's typearg position. The cycle has a constructive
  // edge (Array breaks the recursion at the heap), but no union is
  // reachable from A's body, so no base case exists. Confirms D1:
  // intersections don't offer a base-case escape.
  const char* src =
    "type A is Array[(A & Any)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "add a non-recursive alternative");
}

TEST_F(BadPonyTest, TypeAliasTupleInsideTypeargWithoutUnion)
{
  // type A is Array[(A, None)] — A appears inside a tuple inside
  // Array's typearg. The cycle has a constructive edge through
  // Array's typearg position (preserved through the tuple). But no
  // union is reachable, so no base case. Distinct from the
  // TypeAliasRecursionThroughTuple case where the tuple is at the
  // alias body's top level (no constructive edge).
  const char* src =
    "type A is Array[(A, None)]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "add a non-recursive alternative");
}

TEST_F(BadPonyTest, TypeAliasConservativeRuleChangingTypeargs)
{
  // type A[T] is (T | B[T]); type B[T] is A[Array[T]].
  // A refers to B as a union member and B refers to A at the top of its
  // body. Array wraps only T, not a reference to A or B, so the cycle
  // A -> B -> A never passes through a class's type argument.
  const char* src =
    "type A[T] is (T | B[T])\n"
    "type B[T] is A[Array[T]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  const char* errs[] = {"can't be infinitely recursive", NULL};
  const char* frame_strs[] = {
    "alias 'B' is part of the same cycle",
    "recursion must thread through",
    NULL};
  const char** frames[] = {frame_strs, NULL};
  test_expected_error_frames(src, "ir", errs, frames);
}

TEST_F(BadPonyTest, TypeAliasWrapLaundersMixedTypeparamUse)
{
  // type Wrap[T] is (T | Array[T] | None); type X is Wrap[X].
  // X expands to (X | Array[X] | None). X is a union member of its own
  // expansion, so one cycle never passes through a class's type
  // argument, even though another goes through Array.
  const char* src =
    "type Wrap[T] is (T | Array[T] | None)\n"
    "type X is Wrap[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasWrapLaundersBareTypeparamRecursion)
{
  // type Wrap[T] is (T | None); type X is Wrap[X]. The unfolded form
  // is (X | None) — bare X in a union with no constructor wrapping
  // it, semantically the same as type A is (A | None) which is
  // illegal. Without checking that the wrap alias actually uses its
  // typeparam at a constructive position, the legality pass would
  // accept this (the graph-level X -> X via Wrap's typearg looks
  // constructive). The fix walks Wrap's body to confirm T appears
  // inside a TK_NOMINAL's typeargs; here it doesn't, so X -> X is
  // reclassified as non-constructive and the cycle is rejected.
  const char* src =
    "type Wrap[T] is (T | None)\n"
    "type X is Wrap[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasWrapLaundersBareTypeparamUnderArrow)
{
  // type Wrap[T] is (None | (box->T)); type X is Wrap[X].
  // X expands to (None | box->X): the cycle stays in a viewpoint, so it
  // never passes through a class's type argument.
  const char* src =
    "type Wrap[T] is (None | (box->T))\n"
    "type X is Wrap[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasWrapLaundersBareTypeparamInIntersection)
{
  // type Wrap[T] is (None | (T & Any tag)); type X is Wrap[X].
  // X expands to (None | (X & Any tag)): the cycle stays in an
  // intersection, so it never passes through a class's type argument.
  const char* src =
    "type Wrap[T] is (None | (T & Any tag))\n"
    "type X is Wrap[X]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasWrapMultipleTypeparamsBareSlot)
{
  // type Wrap[T, U] is (T | Array[U] | None); type X is Wrap[X, U64].
  // U is used constructively (Array[U]); T is used non-constructively
  // (bare in union). Substituting X into T's slot threads X through a
  // bare position, so the cycle is non-constructive even though
  // another slot in Wrap is constructive.
  const char* src =
    "type Wrap[T, U] is (T | Array[U] | None)\n"
    "type X is Wrap[X, U64]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasWrapBaseCaseFalsePositiveTypeparamUnion)
{
  // type Wrap[T] is (T | T); type X is (Array[X] | Wrap[X]).
  // X expands to (Array[X] | (X | X)). Both members of Wrap's union are
  // X, so that union isn't a base case.
  const char* src =
    "type Wrap[T] is (T | T)\n"
    "type X is (Array[X] | Wrap[X])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasMixedConstructiveAndBareSelfReference)
{
  // type X is (X | None | Array[X]). The cycle has both a constructive
  // arm (Array[X], heap-broken) and a non-constructive arm (bare X at
  // top of union, no constructor). The bare arm makes typealias_unfold
  // loop downstream — picking that branch reproduces X with X still at
  // top. Pre-fix, the legality pass accepted because there was at
  // least one constructive intra-SCC edge; post-fix, it rejects
  // because the non-constructive intra-SCC subgraph contains a self-
  // loop X -> X. Other shapes that should still pass: 'type Y is
  // (None | Array[Y])' (no bare arm), and the cross-alias wrap shape
  // 'type J is (S | A); type A is Array[J]' (J -> A non-constructively,
  // but A -> J only constructively, so the non-constructive subgraph
  // has no cycle).
  const char* src =
    "type X is (X | None | Array[X])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: X = None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasArrowRhsRecursion)
{
  // type A is (box->A): the cycle stays in a viewpoint, so it never
  // passes through a class's type argument.
  const char* src =
    "type A is (box->A)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasUnrelatedSiblingMasksNonConstructive)
{
  // A expands to ((I32 | None2) | ((A | None2) | None2)): A is a union
  // member of its own expansion, so the cycle never passes through a
  // class's type argument. Foo is used twice, once without A, and the
  // check must still see the use with A.
  const char* src =
    "primitive None2\n"
    "type Foo[X] is (X | None2)\n"
    "type Bar[Y] is (Y | None2)\n"
    "type Outer[T] is (Foo[I32] | Bar[Foo[T]])\n"
    "type A is Outer[A]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasIllegalCycleBadHint)
{
  // Bare self-reference under a union: type Bad is (Bad | None). The
  // recursive arm has no constructor wrapping it, so every value
  // would just be None. Pin the cycle suffix and the suggestion text
  // so a reword of report_illegal_cycle is caught.
  const char* src =
    "type Bad is (Bad | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "the recursion must thread through a class's type argument, "
    "e.g., 'Array[Bad]'");
}

TEST_F(BadPonyTest, TypeAliasIllegalCycleParametricNoConstructiveEdge)
{
  // Parametric variant of TypeAliasDirectSelfReference / the 'Bad'
  // shape: Bad[T] = (Bad[T] | None). The bare-name suggestion
  // 'Array[Bad]' wouldn't compile if pasted because Bad is parametric
  // — it needs T. Pin the parameterized form so a regression that
  // drops the typeparams again is caught.
  const char* src =
    "type Bad[T] is (Bad[T] | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad[T] -> Bad[T])",
    "the recursion must thread through a class's type argument, "
    "e.g., 'Array[Bad[T]]'");
}

TEST_F(BadPonyTest, TypeAliasIllegalCycleParametricNoBaseCase)
{
  // Parametric variant of TypeAliasRecursionWithoutBaseCase: Wrap[T]
  // is Array[Wrap[T]]. The bare-name suggestion 'type Wrap is ...'
  // wouldn't compile if pasted because Wrap is parametric — the
  // suggestion needs to include the [T] declaration. Pin the
  // parameterized form so a regression that drops the typeparams
  // again is caught.
  const char* src =
    "type Wrap[T] is Array[Wrap[T]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Wrap[T] -> Wrap[T])",
    "add a non-recursive alternative in a union, e.g., "
    "'type Wrap[T] is (None | <body>)'");
}

// The TypeAliasNestedSame* tests nest an application of an alias inside a
// type argument of the same alias. Nesting must not change the result:
// each error is the one the same program gets when the two applications
// are of differently named but identical aliases.

TEST_F(BadPonyTest, TypeAliasNestedSameWrap)
{
  const char* src =
    "type Wrap[X] is (X | U32)\n"
    "type F[X] is Wrap[Wrap[X]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameBareAlias)
{
  const char* src =
    "type Id[X] is X\n"
    "type F[X] is Id[Id[X]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameBareAliasThreeDeep)
{
  const char* src =
    "type Id[X] is X\n"
    "type F[X] is Id[Id[Id[X]]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameWrapThreeDeep)
{
  const char* src =
    "type Wrap[X] is (X | U32)\n"
    "type F[X] is Wrap[Wrap[Wrap[X]]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameAliasInLaterTypearg)
{
  const char* src =
    "type P[X, Y] is (X | Y)\n"
    "type F[X] is P[U8, P[X, U16]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameAliasThroughAnotherAlias)
{
  const char* src =
    "type Id[X] is X\n"
    "type Wrap[X] is (X | U32)\n"
    "type F[X] is Wrap[Id[Wrap[X]]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameBareAliasInUnion)
{
  const char* src =
    "type Id[X] is X\n"
    "type G[X] is (None | Id[Id[X]])\n"
    "type Bad is G[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameWrapInUnion)
{
  const char* src =
    "type Wrap[X] is (X | U32)\n"
    "type G[X] is (None | Wrap[Wrap[X]])\n"
    "type Bad is G[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasNestedSameConstructiveWrapWithoutBaseCase)
{
  // A recursive alias needs a union alternative that does not recurse.
  // This one has none, the same as 'type Bad is Array[Array[Bad]]'.
  const char* src =
    "type Box[X] is Array[X]\n"
    "type F[X] is Box[Box[X]]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "add a non-recursive alternative");
}

TEST_F(BadPonyTest, TypeAliasNestedSameAliasInUsedSlot)
{
  // Sel ignores its second type parameter. Bad expands to
  // ((Bad | U32) | U32): the cycle never passes through a class's type
  // argument.
  const char* src =
    "type Sel[X, Y] is (X | U32)\n"
    "type F[X] is Sel[Sel[X, U8], U8]\n"
    "type Bad is F[Bad]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: Bad -> Bad)",
    "recursion must thread through");
}

TEST_F(BadPonyTest, TypeAliasSelfReferenceInsideWrapArg)
{
  // L expands to (L[X] | U32): the cycle never passes through a class's
  // type argument.
  const char* src =
    "type W[Y] is (Y | U32)\n"
    "type L[X] is W[L[X]]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERROR_WITH_NOTE(src,
    "can't be infinitely recursive (cycle: L[X] -> L[X])",
    "recursion must thread through");
}

TEST_F(BadPonyTest, ParenthesisedReturn)
{
  // From issue #1050
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (return)";

  TEST_ERRORS_1(src, "use return only to exit early from a method");
}

TEST_F(BadPonyTest, ParenthesisedReturnInFunction)
{
  // The sugar pass appends a None to the body of a function that returns
  // None. The return still ends the function.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  fun foo() =>\n"
    "    (return)";

  TEST_ERRORS_1(src, "use return only to exit early from a method");
}

TEST_F(BadPonyTest, ReturnError)
{
  // From issue #4934
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    _foo(true)\n"
    "\n"
    "  fun tag _foo(x: Bool): Bool =>\n"
    "    if x then return error end\n"
    "    x";

  TEST_ERRORS_1(src, "return value cannot be a control statement");
}

TEST_F(BadPonyTest, ParenthesisedReturn2)
{
  // From issue #1050
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    foo()\n"

    "  fun foo(): U64 =>\n"
    "    (return 0)\n"
    "    2";

  TEST_ERRORS_1(src, "Unreachable code");
}

TEST_F(BadPonyTest, MatchUncalledMethod)
{
  // From issue #903
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match foo\n"
    "    | None => None\n"
    "    end\n"

    "  fun foo() =>\n"
    "    None";

  TEST_ERRORS_2(src, "can't reference a method without calling it",
                     "this pattern can never match");
}

TEST_F(BadPonyTest, TupleFieldReassign)
{
  // From issue #1101
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var foo: (U64, String) = (42, \"foo\")\n"
    "    foo._2 = \"bar\"";

  TEST_ERRORS_1(src, "can't assign to an element of a tuple");
}

TEST_F(BadPonyTest, WithBlockTypeInference)
{
  // From issue #1135
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with x = 1 do None end";

  TEST_ERRORS_3(src, "could not infer literal type, no valid types found",
                     "cannot infer type of $1$0",
                     "cannot infer type of x");
}

TEST_F(BadPonyTest, EmbedNestedTuple)
{
  // From issue #1136
  const char* src =
    "class Foo\n"
    "  fun get_foo(): Foo => Foo\n"

    "actor Main\n"
    "  embed foo: Foo\n"
    "  let x: U64\n"

    "  new create(env: Env) =>\n"
    "    (foo, x) = (Foo.get_foo(), 42)";

  TEST_ERRORS_1(src, "an embedded field must be assigned using a constructor");
}

// An embedded field is constructed in place, so it can't be constructed by a
// loop body, which can run more than once, or a try expression, whose body
// can construct it and then raise an error. See ponylang/ponyc#7386.

static const char* const embed_item_src =
  "class Item\n"
  "  new create() => None\n"
  "class PartialItem\n"
  "  new create(saved: Array[PartialItem box], fail: Bool) ? =>\n"
  "    saved.push(this)\n"
  "    if fail then error end\n";

TEST_F(BadPonyTest, EmbedFromWhileBody)
{
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create() =>\n"
    "    var i: U64 = 0\n"
    "    item = while i < 2 do\n"
    "      i = i + 1\n"
    "      Item\n"
    "    else\n"
    "      Item\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a loop body can run more than once, so it can't construct an embedded "
    "field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromRepeatBody)
{
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create() =>\n"
    "    var i: U64 = 0\n"
    "    item = repeat\n"
    "      i = i + 1\n"
    "      Item\n"
    "    until i >= 2 else\n"
    "      Item\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a loop body can run more than once, so it can't construct an embedded "
    "field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromForBody)
{
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create(a: Array[U8] box) =>\n"
    "    item = for x in a.values() do\n"
    "      Item\n"
    "    else\n"
    "      Item\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a loop body can run more than once, so it can't construct an embedded "
    "field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromTry)
{
  // The try body constructs item in place, stores it and raises, and the
  // else clause constructs item again.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: PartialItem\n"
    "  new create(saved: Array[PartialItem box]) ? =>\n"
    "    item = try\n"
    "      PartialItem(saved, true)?\n"
    "    else\n"
    "      PartialItem(saved, false)?\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a try expression can't construct an embedded field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromBreakInTry)
{
  // The break value constructs item in place, stores it and raises inside
  // the try, and the next break constructs item again.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: PartialItem\n"
    "  new create(saved: Array[PartialItem box]) ? =>\n"
    "    item = while true do\n"
    "      try break PartialItem(saved, true)? end\n"
    "      break PartialItem(saved, false)?\n"
    "    else\n"
    "      PartialItem(saved, false)?\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a break value inside a try can't construct an embedded field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromNestedLoopElseInTry)
{
  // The inner loop's else clause breaks the outer loop from inside the try.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create(a: Bool, b: Bool) =>\n"
    "    item = while a do\n"
    "      try (while b do None else break Item end) end\n"
    "      continue\n"
    "    else\n"
    "      Item\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a break value inside a try can't construct an embedded field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromForBreak)
{
  // The for desugar's own try wraps only next(), not the body.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create(a: Array[U8] box) =>\n"
    "    item = for x in a.values() do\n"
    "      break Item\n"
    "    else\n"
    "      Item\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => Holder(Array[U8])";

  TEST_COMPILE(src.c_str());
}

TEST_F(BadPonyTest, EmbedInTupleFromWhileBody)
{
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  let n: U64\n"
    "  new create(c: Bool) =>\n"
    "    (item, n) = while c do\n"
    "      (Item, 0)\n"
    "    else\n"
    "      (Item, 1)\n"
    "    end";

  const char* errs[] = {
    "an embedded field must be assigned using a constructor", NULL};
  const char* frame0[] = {
    "a loop body can run more than once, so it can't construct an embedded "
    "field", NULL};
  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
}

TEST_F(BadPonyTest, EmbedFromLoopBodyEndingInContinue)
{
  // A body that ends in continue produces no value.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create(c: Bool) =>\n"
    "    item = while c do\n"
    "      if c then break Item end\n"
    "      continue\n"
    "    else\n"
    "      Item\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => Holder(true)";

  TEST_COMPILE(src.c_str());
}

TEST_F(BadPonyTest, EmbedFromLoopBreakAndElse)
{
  // A break value and the else clause each run at most once.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create(c: Bool) =>\n"
    "    item = while c do\n"
    "      break Item\n"
    "    else\n"
    "      Item\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => Holder(true)";

  TEST_COMPILE(src.c_str());
}

TEST_F(BadPonyTest, EmbedFromRepeatBreaksWithoutElse)
{
  // From issue #7410
  // Nothing runs the else None written for the missing else clause, so only
  // the break values construct the field.
  std::string src = std::string(embed_item_src) +
    "class Holder\n"
    "  embed item: Item\n"
    "  new create(c: Bool) =>\n"
    "    item = repeat\n"
    "      if c then break Item end\n"
    "      break Item\n"
    "    until true end\n"
    "actor Main\n"
    "  new create(env: Env) => Holder(true)";

  TEST_COMPILE(src.c_str());
}

TEST_F(BadPonyTest, CircularTypeInfer)
{
  // From issue #1334
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let x = x.create()\n"
        "let y = y.create()";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "can't use an undefined variable in an expression");
}

TEST_F(BadPonyTest, CallConstructorOnTypeIntersection)
{
  // From issue #1398
  const char* src =
    "interface Foo\n"

    "type Isect is (None & Foo)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Isect.create()";

  TEST_ERRORS_1(src, "can't call a constructor on a type intersection");
}

TEST_F(BadPonyTest, AssignToFieldOfIso)
{
  // From issue #1469
  const char* src =
    "class Foo\n"
    "  var x: String ref = String\n"
    "  fun iso bar(): String iso^ =>\n"
    "    let s = recover String end\n"
    "    x = s\n"
    "   consume s\n"

    "  fun ref foo(): String iso^ =>\n"
    "    let s = recover String end\n"
    "    let y: Foo iso = Foo\n"
    "    y.x = s\n"
    "    consume s";

  TEST_ERRORS_2(src,
    "right side must be a subtype of left side",
    "right side must be a subtype of left side"
    );
}

TEST_F(BadPonyTest, IndexArrayWithBrackets)
{
  // From issue #1493
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let xs = [as I64: 1; 2; 3]\n"
        "xs[1]";

  TEST_ERRORS_1(src, "Value formal parameters not yet supported");
}

TEST_F(BadPonyTest, ShadowingBuiltinTypeParameter)
{
  const char* src =
    "class A[I8]\n"
      "let b: U8 = 0";

  TEST_ERRORS_1(src, "type parameter shadows existing type");
}

TEST_F(BadPonyTest, ShadowingTypeParameterInSameFile)
{
  const char* src =
    "trait B\n"
    "class A[B]";

  TEST_ERRORS_1(src, "can't reuse name 'B'");
}

TEST_F(BadPonyTest, TupleToUnionGentrace)
{
  // From issue #1561
  const char* src =
    "primitive X\n"
    "primitive Y\n"

    "class iso T\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    this((T, Y))\n"

    "  be apply(m: (X | (T, Y))) => None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RefCapViolationViaCapReadTypeParameter)
{
  // From issue #1328
  const char* src =
    "class Foo\n"
      "var i: USize = 0\n"
      "fun ref boom() => i = 3\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let a: Foo val = Foo\n"
        "call_boom[Foo val](a)\n"

      "fun call_boom[A: Foo #read](x: A) =>\n"
        "x.boom()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, RefCapViolationViaCapAnyTypeParameter)
{
  // From issue #1328
  const char* src =
    "class Foo\n"
      "var i: USize = 0\n"
      "fun ref boom() => i = 3\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let a: Foo val = Foo\n"
        "call_boom[Foo val](a)\n"

      "fun call_boom[A: Foo #any](x: A) =>\n"
        "x.boom()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AliasAny)
{
  // Safeguard ensuring #alias <= #any not allowed by
  // is_cap_sub_cap_bound, related to PR #3643
  const char* src =
    "class Foo\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let a: Foo val = Foo\n"
        "alias_bound[Foo val](a)\n"

      "fun alias_bound[A](x: A) =>\n"
        "let x': A = x";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(BadPonyTest, ReturnUnmovedIso)
{
  // Issue #1964
  const char* src =
    "class Bar\n"
    "class Foo\n"
      "let x: Bar iso = Bar\n"
      "fun get_bad(): Bar val =>\n"
        "x\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, TypeParamArrowClass)
{
  // From issue #1687
  const char* src =
    "class C1\n"

    "trait Test[A]\n"
    "  fun foo(a: A): A->C1\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, ArrowTypeParamInTypeConstraint)
{
  // From issue #1694
  const char* src =
    "trait T1[A: B->A, B]\n"
    "trait T2[A: box->B, B]";

  TEST_ERRORS_2(src,
    "arrow types can't be used as type constraints",
    "arrow types can't be used as type constraints");
}

TEST_F(BadPonyTest, ArrowTypeParamInMethodConstraint)
{
  // From issue #1809
  const char* src =
    "class Foo\n"
    "  fun foo[X: box->Y, Y](x: X) => None";

  TEST_ERRORS_1(src,
    "arrow types can't be used as type constraints");
}

TEST_F(BadPonyTest, AnnotatedIfClause)
{
  // From issue #1751
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if \\likely\\ U32(1) == 1 then\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CapSubtypeInConstrainSubtyping)
{
  // From PR #1816
  const char* src =
    "trait T\n"
    "  fun alias[X: Any iso](x: X!): X^\n"
    "class C is T\n"
    "  fun alias[X: Any tag](x: X!): X^ => x\n";

  TEST_ERRORS_1(src,
    "type does not implement its provides list");
}

TEST_F(BadPonyTest, AliasedTypeParamNotSubtypeOfUnaliased)
{
  // From issue #1798
  // X! should not be a subtype of ref->X: this would allow duplicating iso
  // references by taking an aliased (tag) reference and returning it as iso.
  const char* src =
    "class Foo\n"
    "  fun alias[X](x: X!) : X^ =>\n"
    "    let y : ref->X = consume x\n"
    "    consume y\n";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

TEST_F(BadPonyTest, ObjectInheritsLaterTraitMethodWithParameter)
{
  // From issue #1715
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    object is T end\n"

    "trait T\n"
    "  fun apply(n: I32): Bool =>\n"
    "    n == 0\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressofMissingTypearg)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(addressof fn)\n"

    "  fun fn[A]() => None";

  TEST_ERRORS_1(src,
    "not enough type arguments");
}

TEST_F(BadPonyTest, ThisDotFieldRef)
{
  // From issue #1865
  const char* src =
    "actor Main\n"
    "  let f: U8\n"
    "  new create(env: Env) =>\n"
    "    this.f = 1\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CapSetInConstraintTypeParam)
{
  const char* src =
    "class A[X]\n"
    "class B[X: A[Any #read]]\n";

  TEST_ERRORS_1(src,
    "a capability set can only appear in a type constraint");
}

TEST_F(BadPonyTest, MatchCasePatternConstructorTooFewArguments)
{
  const char* src =
    "class C\n"
    "  new create(key: String) => None\n"

    "primitive Foo\n"
    "  fun apply(c: (C | None)) =>\n"
    "    match c\n"
    "    | C => None\n"
    "    end";

  TEST_ERRORS_1(src, "not enough arguments");
}

TEST_F(BadPonyTest, ThisDotWhereDefIsntInTheTrait)
{
  // From issue #1878
  const char* src =
    "trait T\n"
    "  fun foo(): USize => this.u\n"

    "class C is T\n"
    "  var u: USize = 0\n";

  TEST_ERRORS_1(src,
    "can't find declaration of 'u'");
}

TEST_F(BadPonyTest, DontCareTypeInTupleTypeOfIfBlockValueUnused)
{
  // From issue #1896
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if true then\n"
    "      (var a, let _) = test()\n"
    "    end\n"
    "  fun test(): (U32, U32) =>\n"
    "    (1, 2)\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, ExhaustiveMatchCasesJumpAway)
{
  // From issue #1898
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if true then\n"
    "      match env\n"
    "      | let env': Env => return\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CallArgTypeErrorInsideTuple)
{
  // From issue #1895
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (\"\", foo([\"\"]))\n"
    "  fun foo(x: Array[USize]) => None";

  TEST_ERRORS_1(src, "array element not a subtype of specified array type");
}

TEST_F(BadPonyTest, NonExistFieldReferenceInConstructor)
{
  // From issue #1932
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    this.x = None";

  TEST_ERRORS_2(src,
    "can't find declaration of 'x'",
    "left side must be something that can be assigned to");
}

TEST_F(BadPonyTest, TypeArgErrorInsideReturn)
{
  const char* src =
    "primitive P[A]\n"

    "primitive Foo\n"
    "  fun apply(): (P[None], U8) =>\n"
    "    if true then\n"
    "      return (P, 0)\n"
    "    end\n"
    "    (P[None], 1)";

  TEST_ERRORS_1(src, "not enough type arguments");
}

TEST_F(BadPonyTest, FieldReferenceInDefaultArgument)
{
  const char* src =
    "actor Main\n"
    "  let _env: Env\n"
    "  new create(env: Env) =>\n"
    "    _env = env\n"
    "    foo()\n"
    "  fun foo(env: Env = _env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "can't reference 'this' in a default argument");
}

TEST_F(BadPonyTest, DefaultArgScope)
{
  const char* src =
    "actor A\n"
    "  fun foo(x: None = (let y = None; y)) =>\n"
    "    y";

  TEST_ERRORS_1(src, "can't find declaration of 'y'");
}

TEST_F(BadPonyTest, GenericMain)
{
  const char* src =
    "actor Main[X]\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "the Main actor cannot have type parameters");
}

TEST_F(BadPonyTest, LambdaParamNoType)
{
  // From issue #2010
  const char* src =
    "actor Main\n"
    "  new create(e: Env) =>\n"
    "    {(x: USize, y): USize => x }";

  TEST_ERRORS_1(src, "a lambda parameter must specify a type");
}

TEST_F(BadPonyTest, AsBadCap)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v: I64 = 3\n"
    "    try (v as I64 iso) end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, AsUnaliased)
{
  const char* src =
    "class trn Foo\n"

    "actor Main\n"
    "  let foo: (Foo|None) = Foo\n"

    "  new create(env: Env) => None\n"

    "  fun ref apply() ? =>\n"
    "    (foo as Foo trn)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CodegenMangledFunptr)
{
  // Test that we don't crash in codegen when generating the function pointer.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "interface I\n"
    "  fun foo(x: U32)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I = this\n"
    "    @foo(addressof i.foo)\n"

    "  fun foo(x: Any) => None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AsFromUninferredReference)
{
  // From issue #2035
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b = apply(true)\n"
    "    b as Bool\n"

    "  fun ref apply(s: String): (Bool | None) =>\n"
    "    true";

  TEST_ERRORS_2(src,
    "argument not assignable to parameter",
    "cannot infer type of b");
}

TEST_F(BadPonyTest, FFIDeclaredTupleArgument)
{
  const char* src =
    "use @foo[None](x: (U8, U8))\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo((0, 0))";

  TEST_ERRORS_1(src, "cannot pass tuples as FFI arguments");
}

TEST_F(BadPonyTest, FFIDeclaredTupleReturn)
{
  const char* src =
    "use @foo[(U8, U8)]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()";

  TEST_ERRORS_1(src, "an FFI function cannot return a tuple");
}

TEST_F(BadPonyTest, FFICallInDefaultInterfaceFun)
{
  const char* src =
    "use @foo[None]()\n"

    "interface Foo\n"
    "  fun apply() =>\n"
    "    @foo()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "Can't call an FFI function in a default method or behavior");
}

TEST_F(BadPonyTest, FFICallInDefaultInterfaceBe)
{
  const char* src =
    "use @foo[None]()\n"

    "interface Foo\n"
    "  be apply() =>\n"
    "    @foo()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "Can't call an FFI function in a default method or behavior");
}

TEST_F(BadPonyTest, FFICallInDefaultTraitFun)
{
  const char* src =
    "use @foo[None]()\n"

    "trait Foo\n"
    "  fun apply() =>\n"
    "    @foo()\n"

    "actor Main is Foo\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "Can't call an FFI function in a default method or behavior");
}

TEST_F(BadPonyTest, FFICallInDefaultTraitBe)
{
  const char* src =
    "use @foo[None]()\n"

    "trait Foo\n"
    "  be apply() =>\n"
    "    @foo()\n"

    "actor Main is Foo\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "Can't call an FFI function in a default method or behavior");
}

TEST_F(BadPonyTest, FFIDeclaredTupleReturnAtCallSite)
{
  const char* src =
    "use @foo[None]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo[(U8, U8)]()";

  TEST_ERRORS_1(src, "an FFI function cannot return a tuple");
}

TEST_F(BadPonyTest, MatchExhaustiveLastCaseUnionSubset)
{
  // From issue #2048
  const char* src =
    "primitive P1\n"
    "primitive P2\n"

    "actor Main\n"
    "  new create(env: Env) => apply(None)\n"

    "  fun apply(p': (P1 | P2 | None)) =>\n"
    "    match p'\n"
    "    | None => None\n"
    "    | let p: (P1 | P2) => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, QuoteCommentsEmptyLine)
{
  // From issue #2027
  const char* src =
    "\"\"\"\n"
    "\"\"\"\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AsUninferredNumericLiteral)
{
  // From issue #2037
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    0 as I64\n"
    "    0.0 as F64";

  TEST_ERRORS_2(src,
    "Cannot cast uninferred numeric literal",
    "Cannot cast uninferred numeric literal");
}

TEST_F(BadPonyTest, AsNestedUninferredNumericLiteral)
{
  // From issue #2037
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (0, 1) as (I64, I64)";

  TEST_ERRORS_1(src, "Cannot cast uninferred literal");
}

TEST_F(BadPonyTest, DontCareUnusedBranchValue)
{
  // From issue #2073
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if false then\n"
    "      None\n"
    "    else\n"
    "      _\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, ForwardTuple)
{
  // From issue #2097
  const char* src =
    "class val X\n"

    "trait T\n"
    "  fun f(): Any val\n"

    "class C is T\n"
    "  fun f(): (X, USize) => (X, 0)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = C\n"
    "    t.f()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CoerceUninferredNumericLiteralThroughTypeArgWithViewpoint)
{
  // From issue #2181
  const char* src =
    "class A[T]\n"
    "  new create(x: T) => None\n"

    "primitive B[T]\n"
    "  fun apply(): A[T] =>\n"
    "    A[this->T](1)\n";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, UnionTypeMethodsWithDifferentParamNamesNamedParams)
{
  // From issue #394
  // disallow calling a method on a union with named arguments
  // when the parameter names differ
  const char* src =
    "primitive A\n"
    "  fun foo(a: U64, b: U64): U64 => a\n"
    "  fun bar(x: U64, y: U64): U64 => x\n\n"

    "primitive B\n"
    "  fun foo(b: U64, c: U64): U64 => b\n"
    "  fun bar(x: U64, y: U64): U64 => x\n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let aba = add_ab(A)\n"
    "    let abb = add_ab(B)\n"
    "    let bca = add_bc(A)\n"
    "    let bcb = add_bc(B)\n"
    "    let xya = add_xy(A)\n"
    "    let xyb = add_xy(B)\n\n"

    "  fun add_ab(uni: (A | B)): U64 =>\n"
    "    uni.foo(where a = 80, b = 8)\n\n"

    "  fun add_bc(uni: (A | B)): U64 =>\n"
    "    uni.foo(where b = 80, c = 8)\n\n"

    "  fun add_xy(uni: (A | B)): U64 =>\n"
    "    uni.bar(where x = 80, y = 8)\n\n";

    TEST_ERRORS_2(src,
      "methods of this union type have different parameter names",
      "methods of this union type have different parameter names");
}

TEST_F(BadPonyTest, UnionTypeMethodsWithDifferentParamNamesPositional)
{
  // From issue #394
  // allow calling a method on a union with positional arguments
  // when the parameter names differ
  const char* src =
  "primitive A\n"
  "  fun foo(a: U64, b: U64): U64 => a\n"
  "  fun bar(x: U64, y: U64): U64 => x\n\n"

  "primitive B\n"
  "  fun foo(b: U64, c: U64): U64 => b\n"
  "  fun bar(x: U64, y: U64): U64 => x\n\n"

  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    let aba = add_ab(A)\n"
  "    let abb = add_ab(B)\n"
  "    let bca = add_bc(A)\n"
  "    let bcb = add_bc(B)\n"
  "    let xya = add_xy(A)\n"
  "    let xyb = add_xy(B)\n\n"

  "  fun add_ab(uni: (A | B)): U64 =>\n"
  "    uni.foo(80, 8)\n\n"

  "  fun add_bc(uni: (A | B)): U64 =>\n"
  "    uni.foo(80, 8)\n\n"

  "  fun add_xy(uni: (A | B)): U64 =>\n"
  "    uni.bar(80, 8)\n\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, ApplySugarInferredLambdaArgument)
{
  // From issue #2233
  const char* src =
    "primitive Callable\n"
    "  fun apply(x: U64, fn: {(U64): U64} val): U64 => fn(x)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let callable = Callable\n"
    "    callable(0, {(x) => x + 1 })";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsComparingCreateSugar)
{
  // From issue #2024
  const char* src =
    "primitive P\n"
    "class C\n"
    "actor A\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    // invalid
    "    C is C\n"
    "    A is A\n"
    "    C is P\n"
    "    P is C\n"
    "    P is (P, C, P)\n"
    "    P is (P; C)\n"
    "    P is (P, ((C), P))\n"
    "    C isnt C\n"
    "    C isnt P\n"
    "    P isnt C\n"
    "    P isnt (P, C, P)\n"
    "    P isnt (P; C)\n"
    "    P isnt (P, ((C), P))\n"
    // valid
    "    P is P\n"
    "    P is (C; P)\n"
    "    P isnt P\n"
    "    P isnt (C; P)";
  {
    const char* err = "identity comparison with a new object will always be false";
    const char* errs[] = {err, err, err, err, err, err, err, err, err, err, err, err, err, NULL};
    DO(test_expected_errors(src, "verify", errs));
  }
}

TEST_F(BadPonyTest, IsComparingCreate)
{
  // From issue #4162, this is just the desugared
  // version of the previous test.
  const char* src =
    "primitive P\n"
    "class C\n"
    "actor A\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    // invalid
    "    C.create() is C.create()\n"
    "    A.create() is A.create()\n"
    "    C.create() is P.create()\n"
    "    P.create() is C.create()\n"
    "    P.create() is (P.create(), C.create(), P.create())\n"
    "    P.create() is (P.create(); C.create())\n"
    "    P.create() is (P.create(), ((C.create()), P.create()))\n"
    "    C.create() isnt C.create()\n"
    "    C.create() isnt P.create()\n"
    "    P.create() isnt C.create()\n"
    "    P.create() isnt (P.create(), C.create(), P.create())\n"
    "    P.create() isnt (P.create(); C.create())\n"
    "    P.create() isnt (P.create(), ((C.create()), P.create()))\n"
    // valid
    "    P.create() is P.create()\n"
    "    P.create() is (C.create(); P.create())\n"
    "    P.create() isnt P.create()\n"
    "    P.create() isnt (C.create(); P.create())";
  {
    const char* err = "identity comparison with a new object will always be false";
    const char* errs[] = {err, err, err, err, err, err, err, err, err, err, err, err, err, NULL};
    DO(test_expected_errors(src, "verify", errs));
  }
}

TEST_F(BadPonyTest, IsComparingConstructorWithMethodTypeArguments)
{
  // Exercises both operand positions, isnt, and inside a tuple.
  const char* src =
    "class Foo[A]\n"
    "  new create[B](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = Foo[String].create[U8](\"x\", U8(1))\n"
    "    Foo[String].create[U8](\"x\", U8(1)) is y\n"
    "    y isnt Foo[String].create[U8](\"x\", U8(1))\n"
    "    y is (y, Foo[String].create[U8](\"x\", U8(1)))";

  const char* err = "identity comparison with a new object will always be false";
  const char* errs[] = {err, err, err, NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingConstructorCalledOnValue)
{
  const char* src =
    "class Foo\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Foo\n"
    "    let y = x.create()\n"
    "    x.create() is y";

  const char* errs[] =
    {"identity comparison with a new object will always be false", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingPrimitiveConstructorCalledOnValue)
{
  const char* src =
    "primitive P\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = P\n"
    "    let y = x.create()\n"
    "    x.create() is y";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsComparingConstructorOnTypeParameter)
{
  // The constraint does not determine whether the argument is a primitive.
  const char* src =
    "class Foo\n"

    "class Maker[A: Foo ref]\n"
    "  fun make(y: A) =>\n"
    "    A.create() is y";

  const char* errs[] =
    {"identity comparison with a new object will always be false", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingConstructorThroughAliasToClass)
{
  const char* src =
    "class Foo\n"
    "type FA is Foo\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = FA.create()\n"
    "    FA.create() is y";

  const char* errs[] =
    {"identity comparison with a new object will always be false", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingConstructorWithDefaultedMethodTypeArguments)
{
  const char* src =
    "class Foo[A]\n"
    "  new create[B: Any val = U8](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = Foo[String].create(\"x\", U8(1))\n"
    "    Foo[String].create(\"x\", U8(1)) is y";

  const char* errs[] =
    {"identity comparison with a new object will always be false", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingActorConstructorWithMethodTypeArguments)
{
  const char* src =
    "actor Act[A: Any val]\n"
    "  new create[B: Any val](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = Act[String].create[U8](\"x\", U8(1))\n"
    "    Act[String].create[U8](\"x\", U8(1)) is y";

  const char* errs[] =
    {"identity comparison with a new object will always be false", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingActorConstructorWithDefaultedMethodTypeArguments)
{
  const char* src =
    "actor Act[A: Any val]\n"
    "  new create[B: Any val = U8](a: A, b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = Act[String].create(\"x\", U8(1))\n"
    "    Act[String].create(\"x\", U8(1)) is y";

  const char* errs[] =
    {"identity comparison with a new object will always be false", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, IsComparingPrimitiveConstructorWithMethodTypeArguments)
{
  const char* src =
    "primitive P\n"
    "  new create[B: Any val](b: B) => None\n"

    "primitive Q\n"
    "  new create[B: Any val = U8](b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = P.create[U8](U8(1))\n"
    "    P.create[U8](U8(1)) is y\n"
    "    let z = Q.create(U8(1))\n"
    "    Q.create(U8(1)) is z";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsComparingPrimitiveConstructorThroughAlias)
{
  const char* src =
    "primitive P\n"
    "type PA is P\n"
    "type PV is P val\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y = PA.create()\n"
    "    PA.create() is y\n"
    "    let z = PV.create()\n"
    "    PV.create() is z";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsComparingNamedConstructor)
{
  // From issue #4162, this is about testing named
  // constructors, and not just the default one.
  const char* src =
    "primitive P\n"
    "\n"
    "class C\n"
    "  new create() => None\n"
    "  new testing() => None\n"
    "\n"
    "actor A\n"
    "  new create() => None\n"
    "  new testing() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    // invalid
    "    C.create() is C.testing()\n"
    "    A.create() is A.testing()\n"
    "    C.create() is P.create()\n"
    "    P.create() is C.testing()\n"
    "    P.create() is (P.create(), C.testing(), P.create())\n"
    "    P.create() is (P.create(); C.testing())\n"
    "    P.create() is (P.create(), ((C.testing()), P.create()))\n"
    "    C.create() isnt C.testing()\n"
    "    C.create() isnt P.create()\n"
    "    P.create() isnt C.testing()\n"
    "    P.create() isnt (P.create(), C.testing(), P.create())\n"
    "    P.create() isnt (P.create(); C.testing())\n"
    "    P.create() isnt (P.create(), ((C.testing()), P.create()))\n"
    // valid
    "    P.create() is P.create()\n"
    "    P.create() is (C.testing(); P.create())\n"
    "    P.create() isnt P.create()\n"
    "    P.create() isnt (C.testing(); P.create())";
  {
    const char* err = "identity comparison with a new object will always be false";
    const char* errs[] = {err, err, err, err, err, err, err, err, err, err, err, err, err, NULL};
    DO(test_expected_errors(src, "verify", errs));
  }
}

TEST_F(BadPonyTest, IsComparingPointerConstructor)
{
  // A Pointer constructor returns an address, and identity on pointers
  // compares addresses, so the comparison can be true.
  const char* src =
    "type PA is Pointer[U8]\n"
    "type PG[A] is Pointer[A]\n"

    "class Gen[T]\n"
    "  fun f(x: Pointer[T] tag): Bool => x is Pointer[T]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = Pointer[U8]\n"
    "    p is Pointer[U8]\n"
    "    p isnt Pointer[U8].create()\n"
    "    Pointer[U8] is p\n"
    "    p is PA\n"
    "    p is PA.create()\n"
    "    p.create() is p\n"
    "    p is PG[U8]\n"
    "    p is (None; Pointer[U8])\n"
    "    (p, U8(1)) is (Pointer[U8], U8(1))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsComparingNullablePointerConstructor)
{
  // `none` returns a null address and `create` returns the address of its
  // argument. Neither creates an object.
  const char* src =
    "struct S\n"
    "  new ref create() => None\n"

    "type NA is NullablePointer[S]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    let n = NullablePointer[S].none()\n"
    "    n is NullablePointer[S].none()\n"
    "    n isnt NullablePointer[S](s)\n"
    "    NullablePointer[S].create(s) is n\n"
    "    n is NA.none()\n"
    "    n isnt NA(s)\n"
    "    n.none() is n\n"
    "    (n, U8(1)) is (NullablePointer[S].none(), U8(1))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsComparingStructConstructor)
{
  // A constructor call on a struct other than Pointer and NullablePointer
  // creates a new object.
  const char* src =
    "struct S\n"
    "  new ref create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    s is S\n"
    "    S.create() isnt s";

  const char* err = "identity comparison with a new object will always be false";
  const char* errs[] = {err, err, NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(BadPonyTest, DigestofAnyExpression)
{
  const char* src =
    "use @getpid[I32]()\n"

    "class C\n"
    "  new ref create() => None\n"
    "  fun get(): C box => this\n"
    "  fun part(): C box ? => error\n"

    "struct S\n"
    "  new ref create() => None\n"

    "primitive P\n"
    "  fun id[A](a: A): A => consume a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    let k = C\n"
    "    digestof (consume k)\n"
    "    digestof S\n"
    "    digestof @getpid()\n"
    "    digestof P.id[(U64 | None)](None)\n"
    "    digestof (match c | let c': C => c' end)\n"
    "    digestof (if true then c else return end)\n"
    "    digestof (if true then 1 else U8(2) end)\n"
    "    digestof (1 + U8(2))\n"
    "    digestof true\n"
    "    try digestof c.part()? end\n"
    "    digestof c.get()\n"
    "    digestof (U64(1), c)\n"
    "    digestof (c; \"s\")\n"
    "    digestof U64(1)\n"
    "    digestof (U64(1) + 2)\n"
    "    digestof \"s\"\n"
    "    digestof P\n"
    "    digestof C\n"
    "    digestof [as U8: 1]\n"
    "    digestof {(): U8 => 1}\n"
    "    digestof @{(): U8 => 1}\n"
    "    digestof (this)\n"
    "    digestof if true then c else C end\n"
    "    digestof (try c.part()? else c end)\n"
    "    digestof (recover val C end)\n"
    "    digestof digestof c";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, DigestofUntypedLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    digestof 1\n"
    "    digestof 1.5\n"
    "    digestof (1, U8(2))\n"
    "    digestof (U8(1), (2, U8(3)))\n"
    "    digestof [1; 2]\n"
    "    digestof (if true then 1 else 2 end)";

  const char* err =
    "can't infer the type of a literal in the operand of digestof";
  const char* errs[] = {err, err, err, err, err, err, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, DigestofOperandFailsInCodegen)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    digestof (ifdef not \"no_such_flag\" then\n"
    "      compile_error \"stop\"\n"
    "    else\n"
    "      U8(1)\n"
    "    end)";

  const char* errs[] = {"compile error: stop", NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(BadPonyTest, DigestofJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    digestof (error)\n"
    "    digestof (if true then return else error end)\n"
    "    digestof (return)";

  const char* err =
    "the operand of digestof can't be an expression that jumps away with no "
    "value";
  const char* errs[] = {err, err, err, NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, TypeErrorDuringArrayLiteralInference)
{
  // From issue 2602
  const char* src =
    "class C\n"
    "trait X\n"
    "class ExpectX[T: X]\n"
    "  fun trigger(arg: Iterator[T]) =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ExpectX[C].trigger([C; C].values())";
  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

// From issue #1977. Identity comparisons between two distinct concrete
// entity types can never be true, so reject them at compile time. Scope is
// deliberately limited to TK_NOMINAL operands bound to concrete entity
// definitions (class, actor, primitive, struct); unions, tuples, type
// parameters, and trait/interface operands are intentionally not flagged.
TEST_F(BadPonyTest, IsBetweenDifferentClasses)
{
  const char* src =
    "class C\n"
    "class D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let d: D = D\n"
    "    if c is d then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsntBetweenDifferentClasses)
{
  const char* src =
    "class C\n"
    "class D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let d: D = D\n"
    "    if c isnt d then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenClassAndActor)
{
  const char* src =
    "class C\n"
    "actor A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let a: A = A\n"
    "    if c is a then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenClassAndPrimitive)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let n: None = None\n"
    "    if c is n then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenDifferentPrimitives)
{
  const char* src =
    "primitive P\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: P = P\n"
    "    let n: None = None\n"
    "    if p is n then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenClassAndStruct)
{
  const char* src =
    "class C\n"
    "struct S\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C = C\n"
    "    let s: S = S\n"
    "    if c is s then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenDifferentNumericPrimitives)
{
  // Machine-word numeric types (U8/U16/.../F64) are concrete primitives, so
  // cross-width identity comparison is statically disjoint and rejected.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if U32(0) isnt U64(0) then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenDifferentActors)
{
  const char* src =
    "actor A\n"
    "actor B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A = A\n"
    "    let b: B = B\n"
    "    if a is b then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenDisjointConcreteTypesViaAlias)
{
  // Both operands have alias types. The check must unwrap the aliases
  // before comparing definitions; otherwise the error would not fire.
  const char* src =
    "class C\n"
    "class D\n"
    "type CA is C\n"
    "type DA is D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ca: CA = C\n"
    "    let da: DA = D\n"
    "    if ca is da then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenDisjointFieldsThroughThisArrow)
{
  // Field reads inside a method body produce viewpoint-adapted types like
  // `this->C`. The check must unwrap the arrow before classifying the
  // nominal underneath.
  const char* src =
    "class C\n"
    "class D\n"
    "class Holder\n"
    "  let c: C = C\n"
    "  let d: D = D\n"
    "  fun ref check(): Bool => c is d\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, IsBetweenDisjointClassesViaSugar)
{
  // Pony desugars a bare type name in expression position to a default
  // constructor call (`C` -> `C.create()`). The existing "new object"
  // diagnostic in verify_is_comparand fires first; the && short-circuit in
  // verify_is suppresses the new disjoint-concrete check so the user sees
  // exactly one error per identity comparison, not two.
  const char* src =
    "class C\n"
    "class D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if C is D then None end";

  TEST_ERRORS_1(src,
    "identity comparison with a new object will always be false");
}

TEST_F(BadPonyTest, IsBetweenDistinctObjectLiterals)
{
  // Per the design decision in #1977: each `object end` literal synthesizes
  // a distinct anonymous class, so two literals are statically disjoint
  // concrete types. The comparison can never be true and is rejected.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object end\n"
    "    let b = object end\n"
    "    if a is b then None end";

  TEST_ERRORS_1(src,
    "identity comparison between disjoint concrete types");
}

TEST_F(BadPonyTest, NosupertypeAnnotationProvides)
{
  const char* src =
    "trait T\n"

    "primitive \\nosupertype\\ P is T";

  TEST_ERRORS_1(src, "a 'nosupertype' type cannot specify a provides list");
}

TEST_F(BadPonyTest, ThisViewpointWithIsoReceiver)
{
  // From issue #1887
  const char* src =
    "class A\n"
    "class Revealer\n"
    "  fun box reveal(x: this->A ref): A box => x\n"

    "actor Main\n"
    "new create(env: Env) =>\n"
    "  let revealer : Revealer iso = Revealer.create()\n"
    "  let opaque : A tag = A.create()\n"
    "  let not_opaque : A box = (consume revealer).reveal(opaque)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, DisallowPointerAndMaybePointerInEmbeddedType)
{
  // From issue #2596
  const char* src =
    "struct Ok\n"

    "class Whoops\n"
    "  embed ok: Ok = Ok\n"
    "  embed not_ok: Pointer[None] = Pointer[None]\n"
    "  embed also_not_ok: NullablePointer[Ok] = NullablePointer[Ok](Ok)\n"

    "actor Main\n"
    "new create(env: Env) =>\n"
    "  Whoops";

  TEST_ERRORS_2(src,
    "embedded fields must be classes or structs",
    "embedded fields must be classes or structs")
}

TEST_F(BadPonyTest, AllowAliasForNonEphemeralReturn)
{
  // Direct field reads return the viewpoint-adapted type (this->A)
  // without auto-aliasing, so the return type matches.
  const char* src =
    "class iso Inner\n"
    "  new iso create() => None\n"

    "class Container[A: Inner #any]\n"
    "  var inner: A\n"
    "  new create(inner': A) => inner = consume inner'\n"
    "  fun get_1(): this->A => inner\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = Container[Inner iso](Inner)\n"
    "    let i_1 : Inner tag = o.get_1()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AliasedFieldReadNotSubtypeOfViewpointReturn)
{
  // Reading a field into a local auto-aliases: the local has type this->A!.
  // Consuming the local doesn't strip the alias marker. The resulting
  // this->A! is not a subtype of this->A because for some instantiations
  // (e.g. A=iso, receiver=ref) the aliased cap (tag) is not a subcap of
  // the original (iso). See #1798.
  const char* src =
    "class iso Inner\n"
    "  new iso create() => None\n"

    "class Container[A: Inner #any]\n"
    "  var inner: A\n"
    "  new create(inner': A) => inner = consume inner'\n"
    "  fun get_2(): this->A => let tmp = inner; consume tmp\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = Container[Inner iso](Inner)\n"
    "    let i_2 : Inner tag = o.get_2()";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, AllowNestedTupleAccess)
{
  // From issue #3354
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "        let x = (1, (2, 3))._2._1";

  TEST_ERRORS_1(src,
    "Cannot look up member _2 on a literal")
}

TEST_F(BadPonyTest, InterfacesCantHavePrivateMethods)
{
  // From issue #2287
  const char* src =
    "interface Foo\n"
    "  fun ref _set(i: USize, value: U8): U8";

  TEST_ERRORS_1(src,
    "interfaces can't have private methods, only traits can")
}

TEST_F(BadPonyTest, InterfacesCantHavePrivateConstructors)
{
  // From issue #7307
  const char* src =
    "interface Maker\n"
    "  new _make()";

  TEST_ERRORS_1(src,
    "interfaces can't have private methods, only traits can")
}

TEST_F(BadPonyTest, InterfacesCantInheritPrivateConstructors)
{
  const char* src =
    "trait T\n"
    "  new _make()\n"
    "\n"
    "interface I is T";

  TEST_ERRORS_1(src,
    "interfaces can't have private methods, only traits can")
}

TEST_F(BadPonyTest, CantAssignErrorExpression)
{
  // From issue #3823
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let x: String = (error)";

  TEST_ERRORS_1(src,
    "right side must be something that can be assigned")
}

TEST_F(BadPonyTest, NotSafeToWrite)
{
  // From issue #4290
  const char* src =
    "class Foo\n"
    "class X\n"
      "var foo: Foo ref = Foo\n"

    "actor Main\n"
      "new create(env: Env) =>\n"
        "let x = X\n"
        "let foo: Foo ref = Foo\n"
        "x.foo = foo";

  {
      const char* errs[] =
        {"not safe to write right side to left side", NULL};
      const char* frame1[] = {
        "right side type: Foo ref",
        "left side type: X iso", NULL};
      const char** frames[] = {frame1, NULL};
      DO(test_expected_error_frames(src, "badpony", errs, frames));

      errormsg_t* err = errors_get_first(opt.check.errors);
      ASSERT_NE(err, nullptr);
      ASSERT_NE(err->frame, nullptr);
      ASSERT_STREQ("right side type: Foo ref", err->frame->msg);
      EXPECT_EQ(8u, err->frame->line);
  }
}

TEST_F(BadPonyTest, MatchIsoFieldWithoutConsume)
{
  // From issue #4579
  const char* src =
    "class Bad\n"
    "  var _s: String iso\n"

    "  new iso create(s: String iso) =>\n"
    "    _s = consume s\n"

    "  fun ref take(): String iso^ =>\n"
    "    match _s\n"
    "    | let s': String iso => consume s'\n"
    "    end";

    TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchIsoLetWithoutConsume)
{
  // From issue #4579
  const char* src =
    "class Bad\n"
    "  fun bad() =>\n"
    "    let a: String iso = recover iso String end\n"

    "    match a\n"
    "    | let a': String iso => None\n"
    "    end";

    TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, AssignToEphemeralCapability)
{
  // From issue #4344
  // Assigning to a variable with an ephemeral capability like iso^ should
  // produce a clear error message rather than crash the compiler.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: String iso^ = String";

  TEST_ERRORS_1(src, "Invalid type for field of assignment");
}

TEST_F(BadPonyTest, EphemeralParamWithDefaultArg)
{
  // From issue #4089
  const char* src =
    "class Foo\n"

    "actor Main\n"
    "  fun apply(x: Foo iso^ = Foo) => None\n"

    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "invalid parameter type for a parameter with a default argument");
}
  
TEST_F(BadPonyTest, MatchArrayPatternWithBareIntegerLiterals)
{
  // From issue #4554
  // Using bare integer literals in array match patterns used to crash
  // the compiler. Now it should produce a proper error message.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let arr: Array[U8 val] = [4; 5]\n"
    "    match arr\n"
    "    | [2; 3] => None\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "couldn't find 'eq' in 'Array'",
    "this pattern element doesn't support structural equality");
}

TEST_F(BadPonyTest, MatchViewpointIsoCaptureWithoutConsume)
{
  // From issue #3596
  // Viewpoint-adapted iso capture from non-ephemeral field bypasses
  // the is_matchtype_with_consumed_pattern check.
  const char* src =
    "class B\n"
    "  var data: U64 = 99\n"

    "class Holder\n"
    "  let b: B iso = B\n"

    "  fun get(): this->B iso =>\n"
    "    match b\n"
    "    | let b': this->B iso => b'\n"
    "    end";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchGenericCaptureWithoutConsume)
{
  // From issue #3596
  // Generic this->T capture where T could be iso bypasses
  // the is_matchtype_with_consumed_pattern check.
  const char* src =
    "class UsesNoConsume[T]\n"
    "  var value: (T | None) = None\n"

    "  fun ref set(t: T) =>\n"
    "    value = consume t\n"

    "  fun get(): this->T ? =>\n"
    "    match value\n"
    "    | let none: None => error\n"
    "    | let t: this->T => t\n"
    "    end";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchViewpointIsoCaptureNoReturn)
{
  // From issue #3596
  // Even when the capture isn't returned, binding an iso from a
  // non-ephemeral field is unsound.
  const char* src =
    "class Holder2\n"
    "  let b: String iso = String\n"

    "  fun box bad() =>\n"
    "    match b\n"
    "    | let b': this->String iso => None\n"
    "    end";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchIsoCaptureWithConsume)
{
  // From issue #3596
  // Consuming the match expression makes the discriminee ephemeral,
  // so iso captures are sound.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: String iso = recover iso String end\n"
    "    match consume x\n"
    "    | let y: String iso => None\n"
    "    end";

  // Soundness check is in the expr pass; stop before codegen.
  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchNonIsoCaptureFromUnion)
{
  // From issue #3596
  // Non-iso captures (ref, val, box) from non-ephemeral discriminees are safe
  // and should not trigger the new soundness check.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (String | U32) = \"hello\"\n"
    "    match x\n"
    "    | let s: String => None\n"
    "    end";

  // Soundness check is in the expr pass; stop before codegen.
  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchViewpointRefCaptureFromField)
{
  // From issue #3596
  // Viewpoint-adapted captures with ref/val/box caps should not trigger
  // the new soundness check — only iso/trn/cap_any are dangerous.
  const char* src =
    "class Holder\n"
    "  let _s: (String | None) = \"hello\"\n"

    "  fun box get(): (this->String | None) =>\n"
    "    match _s\n"
    "    | let s: this->String => s\n"
    "    else\n"
    "      None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  // Soundness check is in the expr pass; stop before codegen.
  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchValConstraintCapture)
{
  // From issue #3596
  // Generic captures with val constraint don't need ephemeral since
  // val is safe to alias.
  const char* src =
    "class Container[K: Any val]\n"
    "  var _data: (K | None) = None\n"

    "  fun box lookup(): (this->K | None) =>\n"
    "    match _data\n"
    "    | let k: this->K => k\n"
    "    else\n"
    "      None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  // Soundness check is in the expr pass; stop before codegen.
  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchAliasedViewpointCapture)
{
  // From issue #3596
  // Already-aliased viewpoint captures (this->K!) should be accepted
  // because this->K! only adapts to {ref, val, box, tag}, none of which
  // change under aliasing.
  const char* src =
    "class Container[K: Any #any]\n"
    "  var _data: (K | U32) = U32(0)\n"

    "  fun box lookup(): (this->K! | None) =>\n"
    "    match _data\n"
    "    | let k: this->K! => k\n"
    "    else\n"
    "      None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  // Soundness check is in the expr pass; stop before codegen.
  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchTupleViewpointIsoCaptureWithoutConsume)
{
  // Joe's review comment on PR #4975:
  // Viewpoint-adapted iso captures in tuple patterns must be checked
  // position by position. Both captures here need ephemeral but the
  // fields aren't consumed.
  const char* src =
    "class Foo\n"
    "  var data: U64 = 0\n"

    "class Holder\n"
    "  let a: Foo iso = Foo\n"
    "  let b: Foo iso = Foo\n"

    "  fun box bad() =>\n"
    "    match (a, b)\n"
    "    | (let x: this->Foo iso, let y: this->Foo iso) => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture is unsound",
    "this capture is unsound");
}

TEST_F(BadPonyTest, MatchUnionGenericIsoCaptureWithoutConsume)
{
  // Joe's review comment on PR #4975:
  // Generic iso capture from a non-ephemeral union is correctly rejected
  // by the new check_capture_soundness check.
  const char* src =
    "class Holder[T: Any #any]\n"
    "  var _a: (T | None) = None\n"

    "  fun box get(): (this->T | None) =>\n"
    "    match _a\n"
    "    | let t: this->T => t\n"
    "    else\n"
    "      None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchGenericCaptureFromAliasedUnion)
{
  // Regression test for the interaction with PR #5145, which stopped
  // expanding type aliases during name resolution. The discriminee's
  // type is now seen as a TK_TYPEALIASREF rather than its expanded form,
  // and the soundness check must unfold the alias to find the ephemeral
  // member that makes the generic capture sound. Use a non-empty trait
  // constraint so the tuple member (T^, U32) cannot match T (with Any #any,
  // instantiating T with Any iso would let (T^, U32) violate capabilities).
  const char* src =
    "trait NonEmpty\n"
    "  fun f()\n"

    "type AliasedResult[T2] is (T2^ | (T2^, U32))\n"

    "class Container[T: NonEmpty #any]\n"
    "  fun pick(): AliasedResult[T] ? => error\n"

    "  fun take() ? =>\n"
    "    match pick()?\n"
    "    | let v: T => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  // Soundness check is in the expr pass; stop before codegen.
  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchAliasedCaptureTypeIsUnsound)
{
  // Regression test for the TK_TYPEALIASREF case in capture_needs_ephemeral.
  // When the capture's written type is itself a type alias whose underlying
  // form has a capability that changes under aliasing (iso/trn/#any/#send),
  // the check must unfold the alias to determine this. Without the unfold,
  // the soundness check silently accepts an unsound capture.
  const char* src =
    "type AnyT[T] is T\n"

    "class Holder[T: Any #any]\n"
    "  fun pick(): T ? => error\n"

    "  fun take() ? =>\n"
    "    match pick()?\n"
    "    | let v: AnyT[T] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchTuplePatternFromAliasedTupleUnsound)
{
  // Regression test for the interaction with PR #5145. When an alias
  // unfolds directly to a tuple type, the tuple-pattern walk in
  // check_capture_soundness must unfold the alias to see the underlying
  // TK_TUPLETYPE. Without the unfold, the tuple branch would silently
  // skip the check on alias-bearing tuple types — a false negative that
  // lets unsound generic captures through.
  const char* src =
    "type AliasedPair[T] is (T, T)\n"

    "class Container[T: Any #any]\n"
    "  fun pick(): AliasedPair[T] ? => error\n"

    "  fun take() ? =>\n"
    "    match pick()?\n"
    "    | (let a: T, let b: T) => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture is unsound",
    "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowIsoLeftRefParamCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun dup[A: Inner ref](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: iso->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowTrnLeftRefParamCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun dup[A: Inner ref](x: Inner trn) =>\n"
    "    match x\n"
    "    | let y: trn->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowGenericIsoLeftRefParamCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun dup[B: Any iso, A: Inner ref](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: B->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowIsoLeftAliasedAnyParamCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun dup[A: Inner #any](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: iso->A! => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowUnionWrappedUnreadableLeftCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f1[T: Any #alias, A: Inner ref](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (iso->T->A | None) => None\n"
    "    end\n"
    "  fun f2[T: Any #alias, A: Inner ref](x: (Inner trn | None)) =>\n"
    "    match x\n"
    "    | let y: (trn->T->A | None) => None\n"
    "    end\n"
    "  fun f3[B: Any #send, A: Inner ref](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_3(src,
    "this capture is unsound",
    "this capture is unsound",
    "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowUnreadableLeftRightIsolatedCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f1[B: Any #alias, A: Inner iso](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  fun f2[B: Any #alias, A: Inner #send](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A^ | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture is unsound",
    "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowUnreadableLeftNonIsolatedCapturesAllowed)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f1[B: Any #share, A: Inner iso](x: (Inner val | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  fun f2[B: Any #send, A: Inner val](x: (Inner val | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  fun f3[T: Any #any, A: Inner iso](x: (Inner val | None)) =>\n"
    "    match x\n"
    "    | let y: (val->T->A | None) => None\n"
    "    end\n"
    "  fun f4[B: Any #alias, A: Inner ref](x: (Inner ref | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchArrowNonEphemeralIsoLeftTrnRightOperandRejected)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun get[A: Inner trn](): iso->A^ ? => error\n"
    "  fun f[A: Inner trn]() ? =>\n"
    "    match get[A]()?\n"
    "    | let y: iso->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowMixedEphemeralOperandRejected)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun get_iso[A: Inner #any](): iso->A^ ? => error\n"
    "  fun f_iso[A: Inner #any]() ? =>\n"
    "    match get_iso[A]()?\n"
    "    | let y: iso->A => None\n"
    "    end\n"
    "  fun get_trn[A: Inner #any](): trn->A^ ? => error\n"
    "  fun f_trn[A: Inner #any]() ? =>\n"
    "    match get_trn[A]()?\n"
    "    | let y: trn->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture is unsound",
    "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowNonEphemeralIsoLeftOperandRejected)
{
  const char* src =
    "class Inner\n"
    "class Outer[A: Inner ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "actor Main\n"
    "  fun f[A: Inner ref](o: Outer[A] iso) =>\n"
    "    match o.inner\n"
    "    | let y: iso->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowNonEphemeralNonIsolatedUnionOperandRejected)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "actor Main\n"
    "  fun get[A: Foo iso](): (val->A^ | Bar iso) ? => error\n"
    "  fun f[A: Foo iso, B: Bar ref]() ? =>\n"
    "    match get[A]()?\n"
    "    | let y: iso->B => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowEphValCaptureAllowed)
{
  const char* src =
    "actor Main\n"
    "  fun f_send[O: Any #send, A: Any ref](x: (U8 | None)) =>\n"
    "    match x\n"
    "    | let y: (O^->A | None) => None\n"
    "    end\n"
    "  fun f_any[O: Any #any, A: Any ref](x: (U8 | None)) =>\n"
    "    match x\n"
    "    | let y: (O^->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchArrowEphValCaptureNonEphLeftRejected)
{
  const char* src =
    "actor Main\n"
    "  fun f[O: Any #any, A: Any #any](x: (U8 | None)) =>\n"
    "    match x\n"
    "    | let y: (O^->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture is unsound");
}

TEST_F(BadPonyTest, MatchArrowEphemeralIsoLeftRefParamIsoCaptureAllowed)
{
  const char* src =
    "class Inner\n"
    "class Outer[A: Inner ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "actor Main\n"
    "  fun f[A: Inner ref](o: Outer[A] iso): Inner iso^ =>\n"
    "    match (consume o).inner\n"
    "    | let y: Inner iso => consume y\n"
    "    end\n"
    "  new create(env: Env) =>\n"
    "    let o: Outer[Inner ref] iso =\n"
    "      recover iso Outer[Inner ref](Inner) end\n"
    "    let x: Inner iso = f[Inner ref](consume o)";

  DO(test_compile(src, "ir"));
}

TEST_F(BadPonyTest, MatchArrowEphemeralTrnLeftRefParamTrnCaptureAllowed)
{
  const char* src =
    "class Inner\n"
    "class Outer[A: Inner ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "actor Main\n"
    "  fun f[A: Inner ref](o: Outer[A] trn): Inner trn^ =>\n"
    "    match (consume o).inner\n"
    "    | let y: Inner trn => consume y\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchArrowEphemeralIsoAndTrnLeftAllowed)
{
  const char* src =
    "class Inner\n"
    "class OuterTrn[A: Inner trn]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "class OuterIso[A: Inner iso]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = consume a\n"
    "actor Main\n"
    "  fun iso_trn[A: Inner trn](o: OuterTrn[A] iso): Inner iso^ =>\n"
    "    match (consume o).inner\n"
    "    | let y: Inner iso => consume y\n"
    "    end\n"
    "  fun iso_iso[A: Inner iso](o: OuterIso[A] iso): Inner iso^ =>\n"
    "    match (consume o).inner\n"
    "    | let y: Inner iso => consume y\n"
    "    end\n"
    "  fun trn_iso[A: Inner iso](o: OuterIso[A] trn): Inner iso^ =>\n"
    "    match (consume o).inner\n"
    "    | let y: Inner iso => consume y\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchArrowEphemeralUnionAndTupleFieldIsoCaptureAllowed)
{
  const char* src =
    "class Inner\n"
    "class Outer[A: Inner ref]\n"
    "  var maybe: (A | None)\n"
    "  var pair: (A, U8)\n"
    "  new create(a: A) =>\n"
    "    maybe = a\n"
    "    pair = (a, 1)\n"
    "actor Main\n"
    "  fun from_union[A: Inner ref](o: Outer[A] iso): (Inner iso^ | None) =>\n"
    "    match (consume o).maybe\n"
    "    | let y: Inner iso => consume y\n"
    "    | None => None\n"
    "    end\n"
    "  fun from_tuple[A: Inner ref](o: Outer[A] iso): Inner iso^ =>\n"
    "    match (consume o).pair\n"
    "    | (let y: Inner iso, _) => consume y\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchArrowThisLeftEphemeralIsoRightAllowed)
{
  const char* src =
    "class Inner\n"
    "class Holder[A: Inner iso]\n"
    "  fun box get(a: A): this->A^ => consume a\n"
    "  fun box f(a: A): this->A^ =>\n"
    "    match get(consume a)\n"
    "    | let y: this->A => consume y\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchArrowBoxAndValLeftIsoRightCaptureAllowed)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun box_iso[A: Inner iso](x: Inner tag) =>\n"
    "    match x\n"
    "    | let y: box->A => None\n"
    "    end\n"
    "  fun val_iso[A: Inner iso](x: Inner val) =>\n"
    "    match x\n"
    "    | let y: val->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, IfLiteralBranchWithTypecheckError)
{
  // Exercises the error path in expr_if where the first branch
  // produces a literal type (unparented TK_LITERAL accumulator)
  // and the second branch has a type error (#5214).
  const char* src =
    "primitive Foo\n"
    "  fun bar(x: U32): U32 => x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if true then 1 else Foo.bar(true) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, IftypeLiteralBranchWithTypecheckError)
{
  // Same pattern for iftype (#5214).
  const char* src =
    "trait T\n"
    "class C is T\n"

    "primitive Foo\n"
    "  fun bar(x: U32): U32 => x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    _test[C]()\n"

    "  fun _test[A: T]() =>\n"
    "    iftype A <: C then 1\n"
    "    else Foo.bar(true) end";

  TEST_ERRORS_1(src,
    "argument not assignable to parameter");
}

TEST_F(BadPonyTest, TryLiteralBodyWithTypecheckErrorElse)
{
  // Same pattern for try (#5214).
  const char* src =
    "primitive Foo\n"
    "  fun bar(x: U32): U32 => x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try 1 else Foo.bar(true) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, WhileLiteralBodyWithTypecheckErrorElse)
{
  // Same pattern for while: the body produces a literal type,
  // then the else clause has a type error (#5214).
  const char* src =
    "primitive Foo\n"
    "  fun bar(x: U32): U32 => x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while true do 1\n"
    "    else Foo.bar(true) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, RepeatLiteralBodyWithTypecheckErrorElse)
{
  // Same pattern for repeat (#5214).
  const char* src =
    "primitive Foo\n"
    "  fun bar(x: U32): U32 => x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    repeat 1 until true\n"
    "    else Foo.bar(true) end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, RepeatWithoutElseContinueKeepsNone)
{
  // From issue #7410
  // A continue runs the else None, so None is part of the loop's type.
  const char* src =
    "actor Main\n"
    "  fun f(c: Bool): U32 =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      U32(1)\n"
    "    until true end\n"
    "  new create(env: Env) =>\n"
    "    f(true)";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, RepeatWithoutElseBreakKeepsNone)
{
  // A break without a value runs the else None.
  const char* src =
    "actor Main\n"
    "  fun f(c: Bool): U32 =>\n"
    "    repeat\n"
    "      if c then break end\n"
    "      U32(1)\n"
    "    until true end\n"
    "  new create(env: Env) =>\n"
    "    f(true)";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, RepeatWithWrittenElseNoneKeepsNone)
{
  // This fix leaves an else clause the program writes in the loop's type.
  const char* src =
    "actor Main\n"
    "  fun f(): U32 =>\n"
    "    repeat U32(1) until true else None end\n"
    "  new create(env: Env) =>\n"
    "    f()";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, RepeatWithoutElseNoneCaseCanNeverMatch)
{
  // The loop can't give None, so a None case can't match.
  const char* src =
    "actor Main\n"
    "  fun f(): U32 =>\n"
    "    match repeat U32(1) until true end\n"
    "    | let v: U32 => v\n"
    "    | None => 0\n"
    "    end\n"
    "  new create(env: Env) =>\n"
    "    f()";

  TEST_ERRORS_2(src, "this pattern can never match",
    "match contains unreachable cases");
}

TEST_F(BadPonyTest, RepeatWithoutElseCastToSameType)
{
  const char* src =
    "actor Main\n"
    "  fun f(): U32 ? =>\n"
    "    (repeat U32(1) until true end) as U32\n"
    "  new create(env: Env) =>\n"
    "    try f()? end";

  TEST_ERRORS_1(src, "Cannot cast to same type");
}

TEST_F(BadPonyTest, MatchLiteralCaseWithTypecheckErrorElse)
{
  // Same pattern for match: case body is a literal, else clause
  // has a type error. Non-exhaustive match so the else clause
  // is reached during type checking (#5214).
  const char* src =
    "primitive Foo\n"
    "  fun bar(x: U32): U32 => x\n"

    "class Bar\n"
    "class Baz\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: (Bar | Baz) = Bar\n"
    "    match b\n"
    "    | let _: Bar => 1\n"
    "    else\n"
    "      Foo.bar(true)\n"
    "    end";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, RecursiveGenericInterfaceDoesNotHang)
{
  // Regression test for ponylang/ponyc#1216. A recursive generic
  // interface whose method return type references the same interface
  // with strictly larger type arguments hangs the structural subtype
  // check: each level has the same def pointer (Iter) but drifting
  // typeargs (Iter[A], Iter[(B, A)], Iter[(B, (B, A))], ...). The
  // structural cycle-detection in type_assume_same
  // (src/libponyc/type/type_assume.c) requires exact structural
  // equality of typeargs and never matches drifting chains.
  //
  // The divergence guard in is_x_sub_x bounds the chain at
  // SAME_DEF_LIMIT same-def ancestors and bails with a diagnostic.
  //
  // The specific message matched below is incidental — the critical
  // property under test is that compilation terminates with a
  // diagnostic rather than hanging.
  const char* src =
    "interface Iter[A]\n"
    "  fun enum[B](): Iter[(B, A)] => this\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

// Whether some frame of some error has `text` in its message.
static bool error_frame_has(pass_opt_t* opt, const char* text)
{
  for(errormsg_t* e = errors_get_first(opt->check.errors); e != NULL;
    e = e->next)
  {
    for(errormsg_t* ef = e->frame; ef != NULL; ef = ef->frame)
    {
      if(strstr(ef->msg, text) != NULL)
        return true;
    }
  }

  return false;
}


TEST_F(BadPonyTest, RecursiveGenericInterfaceEmitsGuardDiagnostic)
{
  // Companion to RecursiveGenericInterfaceDoesNotHang: when the
  // divergence guard in is_x_sub_x bails on a drifting recursion it
  // must write an ast_error_frame naming the guard, so a user who
  // trips it knows they hit a compiler safeguard rather than a real
  // subtype error. Without this diagnostic breadcrumb, bug reports
  // from guard-tripping stdlib authors would be incomprehensible —
  // they would see only a generic "not a subtype" error with no
  // indication it came from SAME_DEF_LIMIT.
  const char* src =
    "interface Iter[A]\n"
    "  fun enum[B](): Iter[(B, A)] => this\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));

  // Walk all error frames looking for the guard's diagnostic text.
  // The exact count and ordering of frames is incidental — what
  // matters is that somewhere in the error tree the guard's message
  // is visible. If the text below is refactored in subtype.c, update
  // this match too; the two are deliberately coupled.
  ASSERT_TRUE(error_frame_has(&opt, "recursion-divergence guard"))
    << "Expected the divergence guard diagnostic frame to be present in "
    << "the error output, but it was not found. The guard in "
    << "is_x_sub_x (src/libponyc/type/subtype.c) must call "
    << "ast_error_frame when it bails so users know they hit "
    << "SAME_DEF_LIMIT rather than a real subtype error.";
}

TEST_F(BadPonyTest, RecursiveGenericInterfaceNestedWrappingDoesNotHang)
{
  // Companion regression for ponylang/ponyc#5198. The original issue
  // describes a hang on a recursive generic that drifts by wrapping
  // the interface around itself (I[A] -> I[I[A]]) rather than via
  // tuple typeargs as in #1216. Same divergence shape (drifting
  // same-def chain), same cause, same fix — the divergence guard in
  // is_x_sub_x bounds it.
  //
  // The specific error messages below are incidental — the critical
  // property under test is bounded-time failure with diagnostics.
  // Unlike the tupling-drift shape, the nested-wrapping shape also
  // fails the typearg-constraint check on the wrapped I[A], so two
  // errors are emitted.
  const char* src =
    "interface I[A]\n"
    "  fun f(): I[I[A]] => this\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_2(src,
    "type argument is outside its constraint",
    "function body isn't the result type");
}

TEST_F(BadPonyTest, RecursiveTypeParameterConstraintCompiles)
{
  // Regression test for ponylang/ponyc#3930. A type parameter whose
  // constraint references the parameter itself
  // (`A: Array[Array[A]]`) previously caused a stack overflow in the
  // subtype checker's semantic typearg equality, crashing the
  // compiler.
  //
  // This test lives alongside the recursive-interface regression
  // tests because the underlying fix is shared: both symptoms come
  // from typearg equality re-entering the subtype checker, which
  // eventually re-enters the coinductive assume machinery
  // (type_assume) for the same pair — unbounded at depth for
  // recursive type parameter constraints, and exponentially at each
  // guard-capped chain for nested-wrapping interfaces.
  //
  // Unlike the other recursive-shape tests in this file, this source
  // is well-formed and must compile successfully.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"

    "  fun flatten[A: Array[Array[A]] #read](arrayin: Array[Array[A]])\n"
    "    : Array[A]\n"
    "  =>\n"
    "    let rv: Array[A] = Array[A]\n"
    "    for f in arrayin.values() do\n"
    "      for g in f.values() do\n"
    "        rv.push(g)\n"
    "      end\n"
    "    end\n"
    "    rv";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, FBoundedInterfaceWithIntersectionCompiles)
{
  // Project-level regression guard for ponylang/ponyc#2399. The
  // original issue report describes a segfault on this program, but
  // the program already compiles cleanly on the parent of this PR's
  // first commit — some earlier change incidentally fixed it. This
  // test is kept as a guard against the shape regressing in future
  // work, not as proof that this PR is what fixes #2399.
  //
  // The program is well-formed and must compile successfully.
  const char* src =
    "interface val X[Y: X[Y]]\n"
    "  fun apply(y: X[Y])\n"

    "type C is ((A | B) & X[(A | B)])\n"

    "primitive A is X[C]\n"
    "  fun apply(y: X[C]) => None\n"

    "primitive B is X[C]\n"
    "  fun apply(y: X[C]) => None\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, FBoundedTraitWithSelfApplyEmitsConstraintError)
{
  // Project-level regression guard for ponylang/ponyc#2562. The
  // original issue report describes a segfault on this program, but
  // the program already produces clean type errors on the parent of
  // this PR's first commit — some earlier change incidentally fixed
  // it. This test is kept as a guard against the shape regressing in
  // future work, not as proof that this PR is what fixes #2562.
  //
  // The program is ill-formed: the `apply[X[A]](this)` call produces
  // a cap mismatch between the inferred argument type and the method
  // type parameter's constraint. The critical property under test is
  // bounded-time failure with a diagnostic — the exact wording is
  // incidental.
  const char* src =
    "trait X[A: X[A] box]\n"
    "  fun apply[B: X[B] box](a: B) =>\n"
    "    None\n"
    "  fun f() =>\n"
    "    apply[X[A]](this)\n"

    "class C is X[C box]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(BadPonyTest, SelfReferentialConstraintInUnionErrors)
{
  // Regression test for ponylang/ponyc#2497. A type parameter that
  // references itself as a member of a union in its own constraint used
  // to crash the compiler with a stack overflow: the subtype checker
  // replaces the parameter with its constraint and re-decomposes the
  // union back into the parameter forever (is_typeparam_sub_x in
  // src/libponyc/type/subtype.c, which has no cycle guard for
  // typeparamref pairs). It must now be a clean compile error.
  const char* src =
    "class C\n"
    "class A[B: (B | C)]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter 'B' can't appear directly in its own constraint",
    "constraint is here");
}

TEST_F(BadPonyTest, SelfReferentialConstraintInUnionReversedErrors)
{
  // The same illegal shape as SelfReferentialConstraintInUnionErrors with
  // the union members reversed. This order happened to compile before the
  // fix (the crash was evaluation-order dependent), so it guards against
  // the order-sensitive half-fix.
  const char* src =
    "class C\n"
    "class A[B: (C | B)]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter 'B' can't appear directly in its own constraint",
    "constraint is here");
}

TEST_F(BadPonyTest, SelfReferentialConstraintInIntersectionErrors)
{
  // The self-reference sits in an intersection member rather than a union
  // member. The intersection is itself a union member so the constraint
  // resolves a capability (otherwise the "no valid capability" check fires
  // first); this exercises the intersection arm of the cycle walk.
  const char* src =
    "trait T\n"
    "class A[B: (None | (B & T))]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter 'B' can't appear directly in its own constraint",
    "constraint is here");
}

TEST_F(BadPonyTest, MutuallyRecursiveConstraintInUnionErrors)
{
  // Mutual recursion through compound constraints (Praetonus's example in
  // ponylang/ponyc#2497): A's constraint names B, B's names A. Each is
  // self-referential as a cycle, so it must be rejected. Bare mutual
  // chains (`[A: B, B: A]`) collapse to "unconstrained" and stay legal;
  // this case does not, because the references are union members.
  const char* src =
    "class C\n"
    "  fun foo[A: (B | None), B: (A | None)]() =>\n"
    "    None\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  // Both A and B sit in the cycle, so each is flagged at its own definition.
  TEST_ERRORS_2(src,
    "type parameter 'A' can't appear directly in its own constraint",
    "type parameter 'B' can't appear directly in its own constraint");
}

TEST_F(BadPonyTest, TransitiveSelfReferentialConstraintErrors)
{
  // The self-reference is reached transitively: X is constrained by Y,
  // and Y's constraint names X as a union member. typeparam_constraint
  // resolves X's effective constraint to Y's `(X | None)`, which contains
  // X, so the cycle must be rejected.
  const char* src =
    "class A[X: Y, Y: (X | None)]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "can't appear directly in its own constraint",
    "constraint is here");
}

TEST_F(BadPonyTest, NestedSelfReferentialConstraintInUnionErrors)
{
  // The self-reference is nested one level deeper than
  // SelfReferentialConstraintInUnionErrors. Reaching it depends on the
  // constraint-tuple scan in the flatten pass terminating on nested
  // unions (it previously recursed forever on the inner union, crashing
  // before this check could run). It must produce the same clean error.
  const char* src =
    "class C\n"
    "class A[B: (B | (C | B))]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter 'B' can't appear directly in its own constraint",
    "constraint is here");
}

TEST_F(BadPonyTest, SelfReferentialConstraintViaParameterizedAliasErrors)
{
  // The self-reference is revealed by unfolding a parameterized type
  // alias: `MyU[B]` expands to `(B | None)`, so B appears as a bare union
  // member of its own constraint. This exercises the alias-unfold arm of
  // the cycle walk and must be rejected.
  const char* src =
    "type MyU[X] is (X | None)\n"
    "class A[B: MyU[B]]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERROR_WITH_NOTE(src,
    "type parameter 'B' can't appear directly in its own constraint",
    "constraint is here");
}

TEST_F(BadPonyTest, SelfReferenceBehindNominalConstraintCompiles)
{
  // The carve-out for ponylang/ponyc#2497: a type parameter may reference
  // itself when the reference is behind a constructor (a nominal typearg).
  // Here B appears only inside `Array[B]`, a union member, so the subtype
  // checker terminates via its nominal cycle guard. This is well-formed
  // and must compile.
  const char* src =
    "class A[B: (None | Array[B])]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, UnconstrainedTypeParameterCompiles)
{
  // Guard against the #2497 fix over-reaching. An unconstrained type
  // parameter `[A]` is sugared to `A: A` and resolves to a self-
  // referential typeparamref, which typeparam_constraint collapses to
  // "no constraint". This must not be mistaken for an illegal self-
  // referential constraint.
  const char* src =
    "class A[B]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, WhileBodyAndElseJumpAwayInSeparateFunction)
{
  // From issue #2792. A while loop whose body and else both jump away
  // produces no value and never resumes past the loop. The only sibling is
  // the implicit None the sugar pass appends; that is not user-written code,
  // so no "unreachable code" error should be reported.
  const char* src =
    "actor Main\n"
    "  fun a() =>\n"
    "    while true do\n"
    "      break\n"
    "    else\n"
    "      return\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RepeatBodyAndElseJumpAwayInSeparateFunction)
{
  // Same shape as WhileBodyAndElseJumpAwayInSeparateFunction but for repeat.
  const char* src =
    "actor Main\n"
    "  fun a() =>\n"
    "    repeat\n"
    "      break\n"
    "    until true\n"
    "    else\n"
    "      return\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, WhileWithLiteralBreakValueAndJumpsAwayElse)
{
  // Regression test for the literal-break-value variant of #2792. A while
  // whose body breaks with a literal value and whose else jumps away
  // gives the loop a literal type. The fix for #2792 must not skip the
  // unused-literal check on jumps-away children, otherwise the literal
  // type propagates to codegen and trips a reach.c assertion.
  const char* src =
    "actor Main\n"
    "  fun a(): U32 =>\n"
    "    while true do\n"
    "      break 5\n"
    "    else\n"
    "      return 6\n"
    "    end\n"
    "    7\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_ERRORS_1(src, "Cannot infer type of unused literal");
}

TEST_F(BadPonyTest, RepeatWithLiteralBreakValueAndJumpsAwayElse)
{
  // Same shape as WhileWithLiteralBreakValueAndJumpsAwayElse but for
  // repeat.
  const char* src =
    "actor Main\n"
    "  fun a(): U32 =>\n"
    "    repeat\n"
    "      break 5\n"
    "    until true\n"
    "    else\n"
    "      return 6\n"
    "    end\n"
    "    7\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_ERRORS_1(src, "Cannot infer type of unused literal");
}

// Issue #4565: when all branches of a control construct jump away and the
// function returns None, the sugar-appended implicit None is the only
// unreachable sibling. Since the user never wrote it, no error is reported.

TEST_F(BadPonyTest, IfAllBranchesJumpAwayInNoneFunction)
{
  const char* src =
    "actor Main\n"
    "  fun maybe_error(dont_err: Bool = false) ? =>\n"
    "    if dont_err then\n"
    "      return\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    try maybe_error()? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, TryAllBranchesJumpAwayInNoneFunction)
{
  const char* src =
    "actor Main\n"
    "  fun a() ? =>\n"
    "    try\n"
    "      error\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    try a()? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, MatchAllCasesJumpAwayInNoneFunction)
{
  const char* src =
    "actor Main\n"
    "  fun a(x: (U32 | String)) ? =>\n"
    "    match x\n"
    "    | let _: U32 => return\n"
    "    | let _: String => error\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    try a(U32(1))? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IftypeAllBranchesJumpAwayInNoneFunction)
{
  const char* src =
    "trait T\n"
    "class C is T\n"

    "actor Main\n"
    "  fun a[A: T]() ? =>\n"
    "    iftype A <: C then\n"
    "      return\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    try a[C]()? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, WithBodyJumpsAwayInNoneFunction)
{
  const char* src =
    "class Disposable\n"
    "  new create() => None\n"
    "  fun ref dispose() => None\n"

    "actor Main\n"
    "  fun a() ? =>\n"
    "    with d = Disposable do\n"
    "      error\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    try a()? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IfAllBranchesJumpAwayWithRealUnreachable)
{
  // Real user code after a fully-jumping if is still an error.
  const char* src =
    "actor Main\n"
    "  fun a() ? =>\n"
    "    if true then\n"
    "      return\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    let x: U32 = 42\n"

    "  new create(env: Env) =>\n"
    "    try a()? end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(BadPonyTest, ParenthesisedSequenceJumpsAwayWithRealUnreachable)
{
  // Real user code after a parenthesized sequence that always jumps away is
  // an error, as it is after the same if without the parentheses.
  const char* src =
    "actor Main\n"
    "  fun a(c: Bool) ? =>\n"
    "    (c; if c then return else error end)\n"
    "    let x: U32 = 42\n"

    "  new create(env: Env) =>\n"
    "    try a(true)? end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(BadPonyTest, ParenthesisedIfJumpsAwayWithRealUnreachable)
{
  const char* src =
    "actor Main\n"
    "  fun a(c: Bool) ? =>\n"
    "    (if c then return else error end)\n"
    "    let x: U32 = 42\n"

    "  new create(env: Env) =>\n"
    "    try a(true)? end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(BadPonyTest, ForBodyAndElseJumpAwayWithRealUnreachable)
{
  // The sugar pass puts a for loop in a sequence of its own, so the code
  // after the loop is not the next sibling of the loop.
  const char* src =
    "actor Main\n"
    "  fun a(xs: Array[U8] box) ? =>\n"
    "    for x in xs.values() do\n"
    "      return\n"
    "    else\n"
    "      error\n"
    "    end\n"
    "    let x: U32 = 42\n"

    "  new create(env: Env) =>\n"
    "    try a([])? end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(BadPonyTest, ForBodyAndElseJumpAwayAtMethodEnd)
{
  const char* src =
    "actor Main\n"
    "  fun a(xs: Array[U8] box) ? =>\n"
    "    for x in xs.values() do\n"
    "      return\n"
    "    else\n"
    "      error\n"
    "    end\n"

    "  new create(env: Env) =>\n"
    "    try a([])? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, ParenthesisedSequenceJumpsAwayAtMethodEnd)
{
  // The only sibling is the implicit None the sugar pass appends.
  const char* src =
    "actor Main\n"
    "  fun a(c: Bool) ? =>\n"
    "    (c; if c then return else error end)\n"

    "  new create(env: Env) =>\n"
    "    try a(true)? end";

  TEST_COMPILE(src);
}

// A control expression that jumps away with no value (`error`, `return`,
// `break`, `continue`) has no type. Used in a value-operand position it must
// produce a clean error, not crash the compiler. These were all assertion
// crashes in the expr pass; uncovered while investigating issue #3326.

TEST_F(BadPonyTest, IfConditionJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = if error then U8(1) else U8(2) end end";

  TEST_ERRORS_1(src,
    "a condition can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, WhileConditionJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = while error do U8(1) else U8(2) end end";

  TEST_ERRORS_1(src,
    "a condition can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, RepeatConditionJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = repeat U8(1) until error else U8(2) end end";

  TEST_ERRORS_1(src,
    "a condition can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, RecoverOperandJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = recover error end end";

  TEST_ERRORS_1(src,
    "a recover operand can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, MatchOperandJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = match error | let y: U8 => y else U8(0) end end";

  TEST_ERRORS_1(src,
    "a match operand can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, MatchOperandJumpsAwayMultipleCases)
{
  // The operand is checked per-case and once at the match; with multiple cases
  // the error must be reported exactly once (TEST_ERRORS_1 enforces the count).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let x: U8 = match error\n"
    "      | let y: U8 => y\n"
    "      | let z: U16 => U8(0)\n"
    "      else U8(0) end\n"
    "    end";

  TEST_ERRORS_1(src,
    "a match operand can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, MatchGuardJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = match U8(1) | let y: U8 if error => y else U8(0) end "
    "end";

  TEST_ERRORS_1(src,
    "a match guard can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, FunctionArgumentJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  fun f(n: U8): U8 => n\n"
    "  new create(env: Env) =>\n"
    "    try let x: U8 = f(error) end";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, ArgumentReturnsAway)
{
  // The guard keys on AST_FLAG_JUMPS_AWAY, which `return` sets just like
  // `error`; confirm a non-error jump is rejected the same way.
  const char* src =
    "actor Main\n"
    "  fun f(n: U8): U8 => n\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = f(return)";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, ConstructorArgumentJumpsAway)
{
  const char* src =
    "class C\n"
    "  new create(n: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: C = C(error) end";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, MethodReceiverJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: String = (error).string() end";

  TEST_ERRORS_1(src,
    "a receiver can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, QualifiedReceiverJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x = (error)[U8] end";

  TEST_ERRORS_1(src,
    "a receiver can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, AsOperandJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x = (error) as U8 end";

  TEST_ERRORS_1(src,
    "a cast operand can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, IsOperandJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: Bool = (error) is U8(1) end";

  TEST_ERRORS_1(src,
    "an operand of an identity comparison can't be an expression that jumps "
    "away with no value");
}

TEST_F(BadPonyTest, IsntRightOperandJumpsAway)
{
  // Jump-away on the right operand, exercising the second `||` clause that the
  // left-operand tests above can't reach.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x: Bool = U8(1) isnt (error) end";

  TEST_ERRORS_1(src,
    "an operand of an identity comparison can't be an expression that jumps "
    "away with no value");
}

TEST_F(BadPonyTest, FFIArgumentJumpsAway)
{
  const char* src =
    "use @exit[None](code: I32)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try @exit(error) end";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, FFIVariadicArgumentJumpsAway)
{
  // Exercises the second FFI argument loop (variadic args past the declared
  // parameters), a separate guard from the declared-parameter loop above.
  const char* src =
    "use @f[None](a: U8, ...)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try @f(U8(1), error) end";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, CallReceiverJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let x = (error)(U8(1)) end";

  TEST_ERRORS_1(src,
    "a receiver can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, DefaultArgumentJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  fun f(a: U8 = (error)): U8 => a\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "a default argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LambdaCaptureJumpsAway)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = {()(x = (error)) => x}";

  TEST_ERRORS_1(src,
    "a lambda capture can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LambdaDontcareCaptureJumpsAway)
{
  // A typed capture into `_` takes a different branch (a subtype check) than
  // the untyped capture above; both must reject a jump-away value.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = {()(_: U8 = (error)) => None}";

  TEST_ERRORS_1(src,
    "a lambda capture can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, TupleElementJumpsAwayAfterLiteral)
{
  // The jumps-away element follows a literal element, which used to take a
  // short-circuit that skipped the later element's check.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let t: (U8, U8) = (1, (error)) end";

  TEST_ERRORS_1(src,
    "a tuple can't contain an expression that jumps away with no value");
}

TEST_F(BadPonyTest, TuplePatternElementJumpsAwayAfterLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try match (U8(1), U8(2)) | (1, (error)) => None end end";

  TEST_ERRORS_1(src,
    "a tuple can't contain an expression that jumps away with no value");
}

TEST_F(BadPonyTest, PartialApplicationOfMethodWithUninferableLiteralCallDefault)
{
  // From issue #5342. Partially applying a method whose default argument is a
  // method call on a literal whose type cannot be inferred (`(-1).abs()` -- the
  // literal never gets a type because `abs` is not a literal operator) used to
  // crash the compiler in `uifset`. It must instead report the same error a
  // direct use of the construct reports, rather than asserting.
  const char* src =
    "primitive Foo\n"
    "  fun apply(prec: USize = (-1).abs()): USize => prec\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo~apply()";

  TEST_ERRORS_1(src, "Cannot look up member abs on a literal");
}

TEST_F(BadPonyTest, RepeatLoopJumpsAwayWithLiteralElse)
{
  // From issue #5407. A repeat loop whose body always jumps away (here `error`)
  // produces no value, so the refer pass flags it jumps-away and its else
  // clause's value is discarded. A bare integer literal in that else can never
  // be inferred -- there is nothing to unify it against -- and it used to slip
  // through the expr pass and crash the reach pass. It must instead be rejected
  // with an inference error, as an uninferable literal is anywhere else.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat error until false else 2 end end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, RepeatLoopJumpsAwayWithConcreteElse)
{
  // Companion to RepeatLoopJumpsAwayWithLiteralElse. The else clause of a
  // jumps-away repeat has its value discarded, but a concretely-typed else
  // needs no inference, so it must still compile -- only an uninferable literal
  // is an error.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat error until false else U8(2) end end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RepeatLoopJumpsAwayViaContinueWithLiteralElse)
{
  // Variant of RepeatLoopJumpsAwayWithLiteralElse where the body jumps away via
  // `continue` rather than `error`. The loop is still flagged jumps-away and the
  // bare literal else is likewise uninferable, so it must hit the same
  // inference error. (This particular input did not crash before the fix -- the
  // enclosing try shielded it -- but pins that the continue route reaches the
  // guard and reports the same error as the error-body form.)
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat continue until false else 2 end end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, RepeatLoopJumpsAwayConcreteElseResultUsed)
{
  // From issue #5407 (codegen variant). A repeat whose body always jumps away
  // is flagged jumps-away even though its else clause produces a value; that
  // else is dead (no break, no continue reaches it). When the loop's result was
  // needed, gen_repeat dereferenced a NULL phi_type casting the dead else value.
  // It must compile: the loop produces no value, so the enclosing try falls back
  // to its own else. The function return type makes the loop's result needed,
  // which is what drove the NULL phi_type deref.
  const char* src =
    "actor Main\n"
    "  fun a(): U8 =>\n"
    "    try repeat error until false else U8(2) end else U8(0) end\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RepeatLoopBreakValueElseJumpsAway)
{
  // A repeat whose body breaks with a value and whose else jumps away. The break
  // gives the loop a value and an exit, so the loop does not jump away -- but
  // refer used to flag it jumps-away from its branch count alone (body and else
  // both jump away), and codegen then crashed with nowhere to put the break
  // value. It must compile.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat break U8(3) until false else error end end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RepeatLoopBreakValueElseJumpsAwayResultUsed)
{
  // As RepeatLoopBreakValueElseJumpsAway, but the loop's result is needed (the
  // function return type), so codegen must build a result phi for the break
  // value rather than treating the loop as valueless.
  const char* src =
    "actor Main\n"
    "  fun a(): U8 =>\n"
    "    try repeat break U8(3) until false else error end else U8(0) end\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, WhileLoopBreakValueElseJumpsAway)
{
  // Same shape as RepeatLoopBreakValueElseJumpsAway but for while -- the bug and
  // fix are shared by both loops.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try while true do break U8(3) else error end end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, WhileLoopBreakValueElseJumpsAwayResultUsed)
{
  // While counterpart of RepeatLoopBreakValueElseJumpsAwayResultUsed.
  const char* src =
    "actor Main\n"
    "  fun a(): U8 =>\n"
    "    try while true do break U8(3) else error end else U8(0) end\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RepeatLoopBreakLiteralElseJumpsAway)
{
  // A repeat that breaks with a bare literal while its else jumps away. The loop
  // no longer jumps away (the break is a value-producing exit), so the literal
  // flows through normal inference -- and, with nothing to anchor it and its
  // value unused, is rejected as uninferable rather than crashing the reach pass.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat break 3 until false else error end end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, WhileLoopBreakLiteralElseJumpsAway)
{
  // While counterpart of RepeatLoopBreakLiteralElseJumpsAway.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try while true do break 3 else error end end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, ExportAnnotationOnTrait)
{
  const char* src =
    "trait \\c_api\\ Foo\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "traits and interfaces cannot be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnInterface)
{
  const char* src =
    "interface \\c_api\\ Foo\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "traits and interfaces cannot be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnGenericClass)
{
  const char* src =
    "class \\c_api\\ val Foo[A]\n"
    "  let _x: A\n"
    "  new val create(x: A) => _x = x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "generic types cannot be exported directly");
}

TEST_F(BadPonyTest, ExportAnnotationOnPrivateClass)
{
  const char* src =
    "class \\c_api\\ val _Foo\n"
    "  new val create() => None\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "only public types can be exported");
}

TEST_F(BadPonyTest, ExportAnnotationEmptyExports)
{
  const char* src =
    "class \\c_api\\ val Foo\n"
    "  new val create() => None\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "exported type 'Foo' has no exportable methods");
}

TEST_F(BadPonyTest, ExportAnnotationOnFunction)
{
  const char* src =
    "class val Foo\n"
    "  fun \\c_api\\ val get(): I64 => 42\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "'c_api' annotation isn't valid here");
}

TEST_F(BadPonyTest, ExportAnnotationOnUnionTypeAlias)
{
  const char* src =
    "class val Foo\n"
    "  fun val get(): I64 => 42\n"

    "class val Bar\n"
    "  fun val get(): I64 => 43\n"

    "type \\c_api\\ Either is (Foo | Bar)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "only type aliases for a single concrete type can be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnIntersectionTypeAlias)
{
  const char* src =
    "trait val Foo\n"
    "  fun val get(): I64\n"

    "trait val Bar\n"
    "  fun val get(): I64\n"

    "type \\c_api\\ Both is (Foo & Bar)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "only type aliases for a single concrete type can be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnBareTypeAlias)
{
  const char* src =
    "type \\c_api\\ Bare\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "a type alias must specify a type",
    "exported type alias must have a target type");
}

TEST_F(BadPonyTest, ExportAnnotationOnTraitTypeAlias)
{
  const char* src =
    "trait val Addable\n"
    "  fun val add(y: I64): I64\n"

    "type \\c_api\\ MyAddable is Addable\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "must refer to a class, primitive, struct, or actor, not a trait");
}

TEST_F(BadPonyTest, ExportAnnotationOnInterfaceTypeAlias)
{
  const char* src =
    "interface val Gettable\n"
    "  fun val get(): I64\n"

    "type \\c_api\\ MyGettable is Gettable\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "must refer to a class, primitive, struct, or actor, not an interface");
}

TEST_F(BadPonyTest, AliasedConstraintOnTypeParamRef)
{
  // From issue #1889
  // The ! modifier in X: Y! should alias Y's capability. When Y is A iso,
  // Y! is A tag, so X can only be A tag — not A iso.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let opaque : A tag = A\n"
    "    let not_opaque : A iso = reveal[A tag, A iso](opaque)\n"
    "  fun reveal[X: Y!, Y: A iso](x: X) : A iso^ =>\n"
    "    consume x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, AliasedConstraintOnTypeParamRefChain)
{
  // From issue #1889 — 3-type-param chain
  // X: Y!, Y: Z, Z: A iso should give X the capability A tag because ! aliases
  // the terminal constraint's iso to tag.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun reveal[X: Y!, Y: Z, Z: A iso](x: X) : A iso^ =>\n"
    "    consume x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, EphemeralOnTypeParamConstraint)
{
  // ^ on a type parameter constraint has no defined semantics and is rejected.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun reveal[X: A iso^](x: X): None =>\n"
    "    None\n";

  TEST_ERRORS_1(src,
    "can't specify ephemeral (^) in a type parameter constraint");
}

TEST_F(BadPonyTest, EphemeralOnTypeParamConstraintChain)
{
  // ^ on a constraint in a chain would allow ^ and ! to cancel, bypassing
  // the aliased constraint. The syntax pass rejects ^ on any constraint.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun reveal[X: Y^, Y: Z!, Z: A iso](x: X): A iso^ =>\n"
    "    consume x\n";

  TEST_ERRORS_1(src,
    "can't specify ephemeral (^) in a type parameter constraint");
}

TEST_F(BadPonyTest, EphemeralOnTypeParamConstraintExploit)
{
  // Regression test for the soundness exploit: without the ^ rejection,
  // X: Y^, Y: Z!, Z: A iso would allow converting A tag to A iso^.
  const char* src =
    "class A\n"
    "  var data: String = \"hello\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let opaque: A tag = A\n"
    "    let stolen: A iso = reveal[A tag, A tag, A iso](opaque)\n"
    "    stolen.data = \"pwned\"\n"
    "  fun reveal[X: Y^, Y: Z!, Z: A iso](x: X): A iso^ =>\n"
    "    consume x\n";

  TEST_ERRORS_1(src,
    "can't specify ephemeral (^) in a type parameter constraint");
}

TEST_F(BadPonyTest, AliasedConstraintOnTypeParamRefTrn)
{
  // From issue #1889 — trn variant
  // Y! where Y is A trn gives A box, so consuming X should not satisfy A trn^.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun reveal[X: Y!, Y: A trn](x: X) : A trn^ =>\n"
    "    consume x\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(BadPonyTest, LiteralArgumentToOperatorOnIntegerLiteralIsAnError)
{
  // An integer literal has a literal type, which cannot have members.
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let x = 1 + [as U8: 2]";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, LiteralArgumentToCallOnIntegerLiteralIsAnError)
{
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let x = 1([as U8: 2])";

  TEST_ERRORS_1(src, "Cannot call a literal");
}

TEST_F(BadPonyTest, CallOnTupleWithLiteralArgumentReportsOnce)
{
  // One error, from the call itself. The antecedent lookup returns NULL for
  // the tuple rather than producing a duplicate.
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let t = (U8(1), U8(2))\n"
    "    t([as U8: 1])";

  TEST_ERRORS_1(src, "lookup on a tuple must take the form _X");
}

TEST_F(BadPonyTest, CallOnObjectWithoutApplyReportsOnce)
{
  // One error, from the call itself. The antecedent lookup returns NULL for
  // the missing apply rather than producing a duplicate.
  const char* src =
    "class NoApply\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let f = NoApply\n"
    "    f([as U8: 1])";

  TEST_ERRORS_1(src, "couldn't find 'apply' in 'NoApply'");
}

TEST_F(BadPonyTest, NamedLiteralArgumentToCallOnIntegerLiteralIsAnError)
{
  // Named path: a literal receiver produces the call's own error, not an
  // abort.
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let x = 1(where x = [as U8: 2])";

  TEST_ERRORS_1(src, "Cannot call a literal");
}

TEST_F(BadPonyTest, NamedLiteralArgumentToCallOnTupleReportsOnce)
{
  // As for the positional argument: one error, from the call itself.
  const char* src =
    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let t = (U8(1), U8(2))\n"
    "    t(where x = [as U8: 1])";

  TEST_ERRORS_1(src, "lookup on a tuple must take the form _X");
}

TEST_F(BadPonyTest, NamedLiteralArgumentToObjectWithoutApplyReportsOnce)
{
  // As for the positional argument: one error, from the call itself.
  const char* src =
    "class NoApply\n"

    "primitive Foo\n"
    "  fun apply() =>\n"
    "    let f = NoApply\n"
    "    f(where x = [as U8: 1])";

  TEST_ERRORS_1(src, "couldn't find 'apply' in 'NoApply'");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsGenericCallOnPrimitive)
{
  const char* src =
    "primitive P\n"
    "  fun @get[B: Any val](b: B): U32 => 4\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.get[U8](U8(1))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsGenericConstructorOnPrimitive)
{
  const char* src =
    "primitive P\n"
    "  new create[B: Any val](b: B) => None\n"
    "  fun @result(): U32 => 4\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.create[U8](U8(1)).result()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsGenericCallOnNonPrimitive)
{
  const char* src =
    "class Foo\n"
    "  var x: U32 = 0\n"
    "  fun @get[B: Any val](b: B): U32 => 4\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Foo.get[U8](U8(1))";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsGenericConstructorOnNonPrimitive)
{
  const char* src =
    "class Foo\n"
    "  new create[B: Any val](b: B) => None\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Foo.create[U8](U8(1))";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsDefaultedTypeParamsOnPrimitive)
{
  const char* src =
    "primitive P\n"
    "  fun @get[B: Any val = U8](b: B): U32 => 4\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.get(U8(1))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsOperatorOnNumber)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    U64(1) == 1\n"
    "    U64(1) < 2\n"
    "    U64(1) + 1";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsSelfRecursivePrimitiveFunction)
{
  const char* src =
    "primitive P\n"
    "  fun f(n: U64): U64 => f(n)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(3)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsMutuallyRecursivePrimitiveFunctions)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: U64): U64 => Q.g(x)\n"

    "primitive Q\n"
    "  fun g(x: U64): U64 => P.f(x)\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(0)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsNonPrimitiveCallAfterCycle)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: U64): U64 =>\n"
    "    f(x)\n"
    "    Foo.get()\n"

    "class Foo\n"
    "  fun get(): U64 => 0\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(0)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsNonPrimitiveReceiverOfRevisitedCall)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: U64): U64 => f(x)\n"

    "class Foo\n"
    "  fun get_p(): P => P\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(0)\n"
    "    Foo.get_p().f(0)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsNonPrimitiveArgumentOfRevisitedCall)
{
  const char* src =
    "primitive P\n"
    "  fun f(x: U64): U64 => f(x)\n"

    "class Foo\n"
    "  fun get(): U64 => 0\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(0)\n"
    "    P.f(Foo.get())";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsSameNameOnAnotherPrimitive)
{
  const char* src =
    "primitive P\n"
    "  fun f(): U64 => Q.f()\n"

    "primitive Q\n"
    "  fun f(): U64 => Foo.get()\n"

    "class Foo\n"
    "  fun get(): U64 => 0\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsAnotherMethodOnVisitedPrimitive)
{
  const char* src =
    "primitive P\n"
    "  fun ok(x: U64): U64 => ok(x)\n"
    "  fun bad(): U64 => Foo.get()\n"

    "class Foo\n"
    "  fun get(): U64 => 0\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.ok(0)\n"
    "    P.bad()";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsPrivateTypeInCalleePackage)
{
  const char* pkg =
    "primitive Pub\n"
    "  fun g(): U64 => _Priv.f()\n"

    "primitive _Priv\n"
    "  fun f(): U64 => 0";

  const char* src =
    "use \"pkg\"\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Pub.g()";

  add_module("pkg", pkg);
  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsPrivateMethodAndConstructorInCalleePackage)
{
  const char* pkg =
    "primitive Pub\n"
    "  fun g(): U64 => _h() + Make._create().f()\n"
    "  fun _h(): U64 => 0\n"

    "primitive Make\n"
    "  new _create() => None\n"
    "  fun f(): U64 => 0";

  const char* src =
    "use \"pkg\"\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Pub.g()";

  add_module("pkg", pkg);
  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsNonPrimitiveBehindPrivateCallee)
{
  const char* pkg =
    "primitive Pub\n"
    "  fun g(): U64 => _h()\n"
    "  fun _h(): U64 => _Priv.f()\n"

    "primitive _Priv\n"
    "  fun f(): U64 => _Foo.get()\n"

    "class _Foo\n"
    "  fun get(): U64 => 0";

  const char* src =
    "use \"pkg\"\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Pub.g()";

  add_module("pkg", pkg);
  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  // The error must come from the `_Foo.get()` call in `_Priv.f`. The
  // runtime_override_defaults check reaches that call only by following both
  // private callees.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(5u, e->line);
  EXPECT_EQ(23u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsTypeParamCallBehindPrivateCallee)
{
  const char* pkg =
    "primitive Pub\n"
    "  fun g(): U64 => _Helper.f[_Impl](_Impl)\n"

    "trait val _Get\n"
    "  fun get(): U64\n"

    "primitive _Impl is _Get\n"
    "  fun get(): U64 => 0\n"

    "primitive _Helper\n"
    "  fun f[T: _Get val](x: T): U64 => x.get()";

  const char* src =
    "use \"pkg\"\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    Pub.g()";

  add_module("pkg", pkg);
  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsChainFollowsIntoCallee)
{
  const char* src =
    "class Foo\n"
    "  fun get(): U32 => 4\n"

    "primitive P\n"
    "  fun f(): U32 => Foo.get()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.>f()";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  // The error must come from the `Foo.get()` call in `P.f`. The check
  // reaches that call only by following the chained call `P.>f()`.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(4u, e->line);
  EXPECT_EQ(22u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsBeChainInChainedCallee)
{
  // The receiver `a` is not a call, so only the check of the chained
  // behavior call can reject this, and the check reaches it only by
  // following the chained call `P.>f(None)`.
  const char* src =
    "actor A\n"
    "  be b() => None\n"

    "primitive P\n"
    "  fun f(x: (A | None)) =>\n"
    "    match x\n"
    "    | let a: A => a.>b()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.>f(None)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(6u, e->line);
  EXPECT_EQ(20u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsChainInCalleeBody)
{
  const char* src =
    "class Foo\n"
    "  fun get(): U32 => 4\n"

    "primitive P\n"
    "  fun f() => Q.>g()\n"

    "primitive Q\n"
    "  fun g(): U32 => Foo.get()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(6u, e->line);
  EXPECT_EQ(22u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsFunChainOnNonPrimitive)
{
  // The receiver `foo` is not a call, so only the check of the chained
  // call itself can reject this.
  const char* src =
    "class Foo\n"
    "  fun get(): U32 => 4\n"

    "primitive P\n"
    "  fun f(x: (Foo | None)) =>\n"
    "    match x\n"
    "    | let foo: Foo => foo.>get()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(None)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(6u, e->line);
  EXPECT_EQ(26u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsBeChainOnActor)
{
  // The receiver `a` is not a call, so only the check of the chained
  // behavior call itself can reject this.
  const char* src =
    "actor A\n"
    "  be b() => None\n"

    "primitive P\n"
    "  fun f(x: (A | None)) =>\n"
    "    match x\n"
    "    | let a: A => a.>b()\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.f(None)";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(6u, e->line);
  EXPECT_EQ(20u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsChainsOnPrimitive)
{
  const char* src =
    "primitive P\n"
    "  fun f(): U32 => 4\n"
    "  fun g(): U32 => 5\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.>f().>g()\n"
    "    U64(1).>add(1)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsGenericChainOnPrimitive)
{
  const char* src =
    "primitive P\n"
    "  fun g[B: Any val](b: B): U32 => 4\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.>g[U8](U8(1))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsGenericChainFollowsIntoCallee)
{
  const char* src =
    "class Foo\n"
    "  fun get(): U32 => 4\n"

    "primitive P\n"
    "  fun g[B: Any val](b: B): U32 => Foo.get()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.>g[U8](U8(1))";

  TEST_ERRORS_1(src,
    "the runtime_override_defaults method of the Main actor can only call "
    "functions on primitives");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(4u, e->line);
  EXPECT_EQ(38u, e->pos);
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsSelfRecursiveChain)
{
  const char* src =
    "primitive P\n"
    "  fun f() => P.>f()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    P.>f()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, UnresolvedTypeParamInObjectLiteralBody)
{
  const char* src =
    "class HashFunction[H]\n"

    "class AnyMap[K, V]\n"
    "  fun values(): Iterator[V] =>\n"
    "    object ref is Iterator[V]\n"
    "      fun ref has_next(): Bool =>\n"
    "        let x: HashFunction[box->A!] = HashFunction[box->A!]\n"
    "        false\n"
    "      fun ref next(): V ? => error\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "can't find definition of 'A'");
}

TEST_F(BadPonyTest, WriteFieldInBoxFunction)
{
  const char* src =
    "class Foo\n"
    "  var x: U32 = 0\n"
    "  fun foo() =>\n"
    "    x = 42";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(BadPonyTest, WriteFieldInValFunction)
{
  const char* src =
    "class Foo\n"
    "  var x: U32 = 0\n"
    "  fun val foo() =>\n"
    "    x = 42";

  TEST_ERRORS_1(src, "cannot write to a field in a val function");
}

TEST_F(BadPonyTest, WriteNestedFieldInBoxFunction)
{
  const char* src =
    "class Inner\n"
    "  var x: USize = 0\n"

    "class Outer\n"
    "  let inner: Inner = Inner\n"

    "actor Main\n"
    "  let my_outer: Outer = Outer\n"
    "  new create(env: Env) => None\n"
    "  fun test() =>\n"
    "    my_outer.inner.x = 1";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(BadPonyTest, WriteFieldOfFieldInBoxFunction)
{
  const char* src =
    "class TestClass\n"
    "  var x: USize = 0\n"

    "actor Main\n"
    "  let my_test_class: TestClass = TestClass\n"
    "  new create(env: Env) => None\n"
    "  fun test() =>\n"
    "    my_test_class.x = 1";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(BadPonyTest, WriteNestedFieldInValFunction)
{
  const char* src =
    "class Inner\n"
    "  var x: USize = 0\n"

    "class Outer\n"
    "  let inner: Inner = Inner\n"
    "  fun val test() =>\n"
    "    inner.x = 1";

  TEST_ERRORS_1(src, "cannot write to a field in a val function");
}

TEST_F(BadPonyTest, WriteNestedEmbedFieldInBoxFunction)
{
  const char* src =
    "class Inner\n"
    "  var x: USize = 0\n"

    "class Outer\n"
    "  embed inner: Inner = Inner\n"
    "  fun test() =>\n"
    "    inner.x = 1";

  TEST_ERRORS_1(src, "cannot write to a field in a box function");
}

TEST_F(BadPonyTest, LambdaLookupShowsAnonymousType)
{
  // From issue #4015
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {() => None}\n"
    "    f.string()";

  const char* errs[] = {
    "couldn't find 'string' in anonymous type", NULL};
  const char* frames[] = {
    "it has a method named 'apply'",
    "it has a method named 'eq'",
    "it has a method named 'ne'", NULL};
  const char** all_frames[] = {frames, NULL};
  DO(test_expected_error_frames(src, "ir", errs, all_frames));
}

TEST_F(BadPonyTest, ObjectLiteralLookupShowsAnonymousType)
{
  // From issue #4015
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let obj = object\n"
    "      fun hello(): String => \"hi\"\n"
    "    end\n"
    "    obj.string()";

  const char* errs[] = {
    "couldn't find 'string' in anonymous type", NULL};
  const char* frames[] = {
    "it has a method named 'hello'",
    "it has a method named 'eq'",
    "it has a method named 'ne'", NULL};
  const char** all_frames[] = {frames, NULL};
  DO(test_expected_error_frames(src, "ir", errs, all_frames));
}

TEST_F(BadPonyTest, PartialApplicationLookupShowsAnonymousType)
{
  // From issue #4015
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = this~create()\n"
    "    f.string()";

  TEST_ERROR_WITH_NOTE(src,
    "couldn't find 'string' in anonymous type",
    "it has a method named 'apply'");
}

TEST_F(BadPonyTest, ReturnParamOfIncompatibleIntersection)
{
  // From issue #6848
  const char* src =
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Other val & M ref)): M ref => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnParamOfIncompatibleIntersectionFromLambda)
{
  // A variant of issue #6848.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: (Other val & M ref)): M ref => x}";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnParamOfIncompatibleThreeMemberIntersection)
{
  // A variant of issue #6848.
  const char* src =
    "trait Q\n"
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Q ref & M val & Other ref)): M val => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnParamOfIncompatibleIntersectionAsIso)
{
  // A variant of issue #6848. The unconsumed parameter type isn't a subtype
  // of `M iso`, so the expr pass reports the mismatch and verify doesn't run.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Other val & M ref)): M iso => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, ExplicitReturnParamOfIncompatibleIntersection)
{
  // A variant of issue #6848.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Other val & M ref), y: M ref, b: Bool): M ref =>\n"
    "    if b then return x end\n"
    "    y\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnEphemeralIsoParam)
{
  // A variant of issue #6848.
  const char* src =
    "primitive P\n"
    "  fun g(x: String iso^): String iso^ => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnNarrowedParamThatCantBeConsumed)
{
  // A variant of issue #6848. The declared type `A^` can be consumed, but
  // the iftype narrows it to `A iso^`, which can't.
  const char* src =
    "primitive P\n"
    "  fun g[A: Any #any](x: A^): A^ =>\n"
    "    iftype A <: Any iso then\n"
    "      return x\n"
    "    end\n"
    "    x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "can't return this value: its type A iso ^ can't be "
    "consumed");
}

TEST_F(BadPonyTest, ReturnLocalOfIncompatibleIntersection)
{
  // A variant of issue #6848, through a local instead of a parameter.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(y: Any val): M val ? =>\n"
    "    match y\n"
    "    | let x: (Other val & M ref) => return x\n"
    "    else error end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src, "returned value isn't the return type",
    "this pattern can never match");
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberIsRejected)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "  fun ref set(n: U64)\n"
    "trait TO\n"
    "trait TM\n"
    "  fun val get(): U64\n"
    "class C is (TQ & TO & TM)\n"
    "  var _n: U64 = 0\n"
    "  fun ref set(n: U64) => _n = n\n"
    "  fun val get(): U64 => _n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    g(recover C end)\n"
    "  fun g(x: (TQ ref & TO ref & TM val)) =>\n"
    "    let v: TM val = x\n"
    "    let r: TQ ref = x\n"
    "    r.set(42)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, IncompatibleIsectThroughAliasMemberIsRejected)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "  fun ref set(n: U64)\n"
    "trait TO\n"
    "trait TM\n"
    "  fun val get(): U64\n"
    "class C is (TQ & TO & TM)\n"
    "  var _n: U64 = 0\n"
    "  fun ref set(n: U64) => _n = n\n"
    "  fun val get(): U64 => _n\n"
    "type QV is (TQ ref & TM val)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    g(recover C end)\n"
    "  fun g(x: (QV & TO box)) =>\n"
    "    let v: TM val = x\n"
    "    let r: TQ ref = x\n"
    "    r.set(42)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberTypeArgIsRejected)
{
  // From issue #6880.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[(A ref & A box & A val)] =\n"
    "      Array[(A ref & A box & A val)]\n"
    "    a.push(recover A end)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberLambdaParamIsRejected)
{
  // From issue #6880.
  const char* src =
    "class A\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(a: (A ref & A box & A val)) => None}\n"
    "    f(recover A end)\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberMatchPatternIsRejected)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "  fun ref set(n: U64)\n"
    "trait TO\n"
    "trait TM\n"
    "  fun val get(): U64\n"
    "class C is (TQ & TO & TM)\n"
    "  var _n: U64 = 0\n"
    "  fun ref set(n: U64) => _n = n\n"
    "  fun val get(): U64 => _n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var a: Any iso = recover iso C end\n"
    "    match (consume a)\n"
    "    | let y: (TQ ref & TO ref & TM val) =>\n"
    "      let r: TQ ref = y\n"
    "      r.set(42)\n"
    "    end\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(BadPonyTest, IncompatibleIsectThroughAliasMatchPatternIsRejected)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "  fun ref set(n: U64)\n"
    "trait TO\n"
    "trait TM\n"
    "  fun val get(): U64\n"
    "class C is (TQ & TO & TM)\n"
    "  var _n: U64 = 0\n"
    "  fun ref set(n: U64) => _n = n\n"
    "  fun val get(): U64 => _n\n"
    "type QV is (TQ ref & TM val)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var a: Any iso = recover iso C end\n"
    "    match (consume a)\n"
    "    | let y: (TO box & QV) => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(BadPonyTest, NosupertypeIsectTypeArgPatternCanNeverMatch)
{
  const char* src =
    "class \\nosupertype\\ N1\n"
    "class \\nosupertype\\ N2\n"
    "type TN1 is N1\n"
    "type TN2 is N2\n"
    "interface Empty\n"
    "class Box[A]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    test[U32](Box[U32])\n"

    "  fun test[X: Empty #any](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(TN1 & TN2)] => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(BadPonyTest, IsectOfTypeParamsTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "class C\n"

    "primitive P\n"
    "  fun test[X: Empty #any, A, B](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(A & B)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, UnionOfTypeParamsTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "class C\n"

    "primitive P\n"
    "  fun test[X: Empty #any, A, B](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(A | B)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, NestedCompoundOfTypeParamsTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "class C\n"

    "primitive P\n"
    "  fun test[X: Empty #any, A, B](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[((A | B) & (B | A))] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsectOfArrowTypeParamsTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "class C\n"

    "primitive P\n"
    "  fun test[X: Empty #any, A, B](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(this->A & this->B)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, ArrowOfTypeParamTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "class C\n"

    "primitive P\n"
    "  fun test[X: Empty #any, A](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[this->A] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, TypeParamPatternAgainstIsectOfTypeParamsCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "class C\n"

    "primitive P\n"
    "  fun test[A, B, X: Empty #any](b: Box[(A & B)]) =>\n"
    "    match b\n"
    "    | let x: Box[X] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, UnionOfConstrainedTypeParamsTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "class C\n"
    "  fun m(): U32 => 1\n"

    "primitive P\n"
    "  fun test[X: HasM, A: Empty, B: Empty](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(A | B)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, UnionWithAliasOfTypeParamTypeArgPatternCanMatch)
{
  const char* src =
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "class C\n"
    "  fun m(): U32 => 1\n"
    "type W[Y] is Y\n"

    "primitive P\n"
    "  fun test[X: HasM, A](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(W[A] | C)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsectWithTypeParamTypeArgPatternCanMeetConstraint)
{
  const char* src =
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "class C\n"
    "  fun m(): U32 => 1\n"
    "class D\n"

    "primitive P\n"
    "  fun test[X: HasM, A](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(A & D)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C](Box[C])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, UnionWithMemberOutsideConstraintPatternCanNeverMatch)
{
  const char* src =
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "class C\n"
    "  fun m(): U32 => 1\n"
    "class D\n"

    "primitive P\n"
    "  fun test[X: HasM, A](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(A | D)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C, C](Box[C])\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(BadPonyTest, ArrowPatternOutsideConstraintCanNeverMatch)
{
  const char* src =
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "class C\n"
    "  fun m(): U32 => 1\n"
    "class D\n"

    "primitive P\n"
    "  fun test[X: HasM](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[this->D] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C](Box[C])\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(BadPonyTest, AliasUnionPatternOutsideConstraintCanNeverMatch)
{
  const char* src =
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "class C\n"
    "  fun m(): U32 => 1\n"
    "class D\n"
    "type W[Y] is Y\n"

    "primitive P\n"
    "  fun test[X: HasM](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(W[D] | C)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[C](Box[C])\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberMatchNonIsoOperand)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "trait TO\n"
    "trait TM\n"
    "class C is (TQ & TO & TM)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Any ref = C\n"
    "    match a\n"
    "    | let y: (TQ ref & TO ref & TM val) => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "this pattern can never match");
}

// A default argument that doesn't type-check makes the lookup of its method
// fail. That error is the only one: the method exists.

TEST_F(BadPonyTest, BadDefaultArgOnUnionReceiverIsTheOnlyError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A | B) = A\n"
    "    ab.m()\n"
    "\n"
    "class A\n"
    "  fun m(x: U8 = \"str\"): None => None\n"
    "\n"
    "class B\n"
    "  fun m(x: U8 = 0): None => None";

  TEST_ERRORS_1(src, "default argument is not a subtype of the parameter type");
}

TEST_F(BadPonyTest, BadDefaultArgOnIntersectionReceiverIsTheOnlyError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A & Named) = A\n"
    "    ab.m()\n"
    "\n"
    "interface Named\n"
    "  fun name(): None\n"
    "\n"
    "class A is Named\n"
    "  fun m(x: U8 = \"str\"): None => None\n"
    "  fun name(): None => None";

  TEST_ERRORS_1(src, "default argument is not a subtype of the parameter type");
}

TEST_F(BadPonyTest, BadDefaultArgOnStructuralEqualityEqIsTheOnlyError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match A\n"
    "    | A => None\n"
    "    end\n"
    "\n"
    "class A\n"
    "  new create() => None\n"
    "  fun eq(that: A, x: U8 = \"str\"): Bool => true";

  TEST_ERRORS_1(src, "default argument is not a subtype of the parameter type");
}

TEST_F(BadPonyTest, BadDefaultArgOnEmptyArrayLiteralAntecedentIsTheOnlyError)
{
  const char* src =
    "class U\n"
    "  fun m(f: F) => f([])\n"
    "\n"
    "class F\n"
    "  fun apply(a: Array[String], x: Any val = U8(1) + \"x\"): None => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(BadPonyTest, BadDefaultArgOnLambdaParamAntecedentIsTheOnlyError)
{
  const char* src =
    "trait U\n"
    "  fun m(f: F) => f({(a) => a})\n"
    "\n"
    "class F\n"
    "  fun apply(g: {(U8): U8} val, x: U8 = \"str\"): None => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "default argument is not a subtype of the parameter type");
}

TEST_F(BadPonyTest, BadDefaultArgOnEmptyArrayLiteralValuesIsTheOnlyError)
{
  const char* src =
    "class U\n"
    "  fun m(f: F) => f([].values())\n"
    "\n"
    "class F\n"
    "  fun apply(it: Iterator[String], x: U8 = \"str\"): None => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "default argument is not a subtype of the parameter type");
}

TEST_F(BadPonyTest, FieldOnIntersectionReceiverIsNotFound)
{
  // A field on an intersection receiver is still not found.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A & Named) = A\n"
    "    ab.f\n"
    "\n"
    "interface Named\n"
    "  fun name(): None\n"
    "\n"
    "class A is Named\n"
    "  let f: U8 = 0\n"
    "  fun name(): None => None";

  TEST_ERRORS_1(src, "couldn't find 'f'");
}

TEST_F(BadPonyTest, BadDefaultArgOnUnionReceiverStillReportsMissingMember)
{
  // A has m with a bad default and B has no m: both are reported, B's as it
  // is without the bad default.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A | B) = A\n"
    "    ab.m()\n"
    "\n"
    "class A\n"
    "  fun m(x: U8 = \"str\"): None => None\n"
    "\n"
    "class B";

  TEST_ERRORS_3(src,
    "default argument is not a subtype of the parameter type",
    "couldn't find 'm' in 'B'",
    "couldn't find m in B");
}

TEST_F(BadPonyTest, BadDefaultArgOnUnionReceiverCalledTwiceIsTheOnlyError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ab: (A | B) = A\n"
    "    ab.m()\n"
    "    ab.m()\n"
    "\n"
    "class A\n"
    "  fun m(x: U8 = \"str\"): None => None\n"
    "\n"
    "class B\n"
    "  fun m(x: U8 = 0): None => None";

  TEST_ERRORS_1(src, "default argument is not a subtype of the parameter type");
}

TEST_F(BadPonyTest, AddressOfBehaviourOnThisInBoxMethod)
{
  // In a box method, `this` has a type that views through `this`.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    g()\n"

    "  be f() => None\n"

    "  fun g() =>\n"
    "    @foo(addressof this.f)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodOnUnionFieldInBoxMethod)
{
  // Each member of the field's type views through `this`.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class X\n"
    "  fun h() => None\n"

    "class Y\n"
    "  fun h() => None\n"

    "actor Main\n"
    "  var x: (X | Y) = X\n"

    "  new create(env: Env) =>\n"
    "    g()\n"

    "  fun g() =>\n"
    "    @foo(addressof this.x.h)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodOnIntersectionFieldInBoxMethod)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "interface I\n"
    "  fun h()\n"

    "class X\n"
    "  fun h() => None\n"

    "actor Main\n"
    "  var x: (I & X) = X\n"

    "  new create(env: Env) =>\n"
    "    g()\n"

    "  fun g() =>\n"
    "    @foo(addressof this.x.h)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfRefMethodThroughValReceiver)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref bump() => y = y + 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = recover val C end\n"
    "    @foo(addressof c.bump)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfPartialMethod)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "primitive P\n"
    "  fun f() ? => error\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(addressof P.f)";

  TEST_ERROR_WITH_NOTE(src, "can't take the address of a partial method",
    "the method is partial here");
}

TEST_F(BadPonyTest, AddressOfPartialMethodWithTypeArgs)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(addressof fn[U32])\n"

    "  fun fn[A: Any val]() ? => error";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfMethodOnUnionWithAPartialMember)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class A\n"
    "  fun f() ? => error\n"

    "class B\n"
    "  fun f() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A | B) = B\n"
    "    @foo(addressof x.f)";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfPartialInterfaceMethod)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "interface I\n"
    "  fun f() ?\n"

    "class B\n"
    "  fun f() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: I = B\n"
    "    @foo(addressof x.f)";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfPartialMethodThroughTypeParam)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "interface I\n"
    "  fun f() ?\n"

    "primitive P\n"
    "  fun apply[A: I ref](x: A) =>\n"
    "    @foo(addressof x.f)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfPartialLambdaApply)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = {() ? => error}\n"
    "    @foo(addressof l.apply)";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfMethodOnIntersectionWithANonPartialMember)
{
  // A type that is both an `I` and a `J` has an `f` that isn't partial.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "interface I\n"
    "  fun f() ?\n"

    "interface J\n"
    "  fun f()\n"

    "class B\n"
    "  fun f() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (I & J) = B\n"
    "    @foo(addressof x.f)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfPartialDefaultWhenAnEnclosingIftypeSelects)
{
  // Inside the `iftype`, `addressof` uses the default method's signature, the
  // same as a call.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C[A]\n"
    "  fun f() ? => error\n"
    "  fun f() iftype A <: U8 => None\n"
    "  fun h() =>\n"
    "    iftype A <: U8 then @foo(addressof this.f) end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfPartialDefaultWhenMethodTypeArgsSelect)
{
  // When the guard tests a method type parameter, `addressof` uses the default
  // method's signature, the same as a call.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class M\n"
    "  fun m[B: Any val]() ? => error\n"
    "  fun m[B: Any val]() iftype B <: U8 => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: M box = M\n"
    "    @foo(addressof m.m[U8])";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfPartialDefaultOfAnIftypeSpecialization)
{
  // `A` isn't known to be a `U8`, so the address is of the partial default.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C[A]\n"
    "  fun f() ? => error\n"
    "  fun f() iftype A <: U8 => None\n"
    "  fun g() => @foo(addressof this.f)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfNonPartialIftypeSpecializationOfAPartialDefault)
{
  const char* src =
    "use @foo[None](fn: @{(C[U8] box)})\n"

    "class C[A]\n"
    "  fun f() ? => error\n"
    "  fun f() iftype A <: U8 => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[U8] box = C[U8]\n"
    "    @foo(addressof c.f)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodTypeHasNoPartialMarkFromAnIftypeGuard)
{
  // The parameter type is wrong on purpose, so that the error prints the
  // argument's type. That type must have no `?`, although the method has an
  // `iftype` guard.
  const char* src =
    "use @foo[None](fn: U8)\n"

    "class C[A]\n"
    "  fun f() => None\n"
    "  fun f() iftype A <: U8 => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C[U8] box = C[U8]\n"
    "    @foo(addressof c.f)";

  const char* err = "argument not a assignable to parameter";
  const char* frame[] = {
    "argument type is @{(C[U8 val] box): None val} val",
    "parameter type requires",
    "@{(C[U8 val] box): None val} val is not a subtype of U8 val",
    NULL};
  const char* errs[] = {err, NULL};
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(BadPonyTest, AddressOfRefMethodOnThisInBoxMethod)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref bump() => y = y + 1\n"
    "  fun g() =>\n"
    "    @foo(addressof this.bump)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.g()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfRefMethodThroughRefReceiver)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref bump() => y = y + 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    @foo(addressof c.bump)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfBehaviourThroughTagReceiver)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "actor A\n"
    "  be f() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A tag = A\n"
    "    @foo(addressof a.f)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfRefMethodThroughIsoReceiver)
{
  // As for a call, an iso receiver is recovered.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref bump(n: U8) => y = y + n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = C\n"
    "    @foo(addressof c.bump)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfRefMethodWithRefParamThroughIsoReceiver)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref set(s': String ref) => s = s'\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = C\n"
    "    @foo(addressof c.set)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfRefMethodThroughBoxTypeParam)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref bump() => y = y + 1\n"

    "class G[A: C box]\n"
    "  fun g(x: A) =>\n"
    "    @foo(addressof x.bump)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[C box].g(C)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfRefMethodOnThisBeforeFieldsAreSet)
{
  const char* src =
    "use @reg[USize](fn: Pointer[None] tag, obj: Any tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  let h: USize\n"
    "  new create() =>\n"
    "    h = @reg(addressof this.cb, this)\n"
    "  fun ref cb() => y = y + 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfRefMethodWithRefResultThroughIsoReceiver)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var s: String ref = String\n"
    "  fun ref get(): String ref => s\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = C\n"
    "    @foo(addressof c.get)";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfRefMethodThroughTrnReceiver)
{
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref bump(n: U8) => y = y + n\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C trn = C\n"
    "    @foo(addressof c.bump)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfBareMethodThroughValReceiver)
{
  // A bare method has no receiver to check.
  const char* src =
    "use @foo[None](fn: Pointer[None] tag)\n"

    "class C\n"
    "  fun @cb() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = recover val C end\n"
    "    @foo(addressof c.cb)";

  TEST_COMPILE(src);
}

static const char* partial_app_question_msg =
  "a partial application can't raise an error, so it can't be marked with "
  "'?'; remove it";

TEST_F(BadPonyTest, QuestionOnPartialApplicationOfFunction)
{
  const char* src =
    "class C\n"
    "  fun h(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let k = c~h()?";

  TEST_ERRORS_1(src, partial_app_question_msg);

  // The error is at the `?` that marks the partial application.
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, e);
  EXPECT_EQ(6u, e->line);
  EXPECT_EQ(18u, e->pos);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationOfPartialFunction)
{
  const char* src =
    "class C\n"
    "  fun p(x: U8): U8 ? => if x == 0 then error end; x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let k = c~p(1)?";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationOfBehaviour)
{
  const char* src =
    "actor A\n"
    "  be b(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k = A~b()?";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationOfConstructor)
{
  const char* src =
    "class C\n"
    "  new create(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k = C~create()?";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationOfBareMethod)
{
  const char* src =
    "primitive P\n"
    "  fun @bare(x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k = P~bare()?";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, PartialApplicationOfPartialFunctionCalledWithQuestion)
{
  // The result of applying a partial method is partial; its calls are marked.
  const char* src =
    "class C\n"
    "  fun p(x: U8): U8 ? => if x == 0 then error end; x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let k = c~p()\n"
    "    try k(1)? end\n"
    "    try c~p()(1)? end";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationThenCalled)
{
  const char* src =
    "class C\n"
    "  fun p(x: U8): U8 ? => if x == 0 then error end; x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    try c~p()?(1)? end";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationInTryWithConsume)
{
  // The mark isn't an error point, so the else clause's use of x isn't what
  // the compiler reports.
  const char* src =
    "class C\n"
    "  fun h(x: U8) => None\n"
    "  fun p(x: U8): U8 ? => if x == 0 then error end; x\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let x: String iso = recover String end\n"
    "    try\n"
    "      c.p(1)?\n"
    "      let y: String iso = consume x\n"
    "      let k = c~h()?\n"
    "    else\n"
    "      x.size()\n"
    "    end";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, QuestionOnPartialApplicationWithTypeArgs)
{
  const char* src =
    "class C\n"
    "  fun f[A](x: U8) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let k = c~f[U8]()?";

  TEST_ERRORS_1(src, partial_app_question_msg);
}

TEST_F(BadPonyTest, UntypedLambdaAssignedToUnconstrainedTypeParam)
{
  // An unconstrained type parameter gives the lambda nothing to infer from.
  const char* src =
    "class C[X]\n"
    "  fun f() =>\n"
    "    let l: X = {(x) => x}";

  TEST_ERRORS_1(src,
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(BadPonyTest, ArrayLiteralAssignedToUnconstrainedTypeParam)
{
  const char* src =
    "class C[X]\n"
    "  fun f() =>\n"
    "    let a: X = [1; 2]";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, ArrayLiteralValuesAssignedToUnconstrainedTypeParam)
{
  const char* src =
    "class C[X]\n"
    "  fun f() =>\n"
    "    let a: X = [1; 2].values()";

  TEST_ERRORS_1(src, "Cannot look up member values on a literal");
}

TEST_F(BadPonyTest, ArrayLiteralAssignedToMutuallyConstrainedTypeParams)
{
  const char* src =
    "class C[X: Y, Y: X]\n"
    "  fun f() =>\n"
    "    let a: X = [1; 2]";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, UntypedLambdaPassedToUnconstrainedTypeParam)
{
  const char* src =
    "class C[X]\n"
    "  fun g(a: X) => None\n"
    "  fun f() =>\n"
    "    g({(x) => x})";

  TEST_ERRORS_1(src,
    "a lambda parameter must specify a type or be inferable from context");
}

TEST_F(BadPonyTest, EmbedFieldThroughAliasCannotBeRecursive)
{
  const char* src =
    "type SelfAlias is Node\n"

    "class Node\n"
    "  embed next: SelfAlias = Node\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Node";

  TEST_ERRORS_1(src, "embedded fields can't be recursive");
}

TEST_F(BadPonyTest, EmbedFieldThroughAliasCannotBeTag)
{
  const char* src =
    "class C\n"
    "  new tag create() => None\n"

    "type TagC is C tag\n"

    "class Holder\n"
    "  embed c: TagC = C\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder";

  TEST_ERRORS_1(src, "embedded fields cannot be tag");
}

TEST_F(BadPonyTest, EmbedFieldThroughAliasChainCannotBeTag)
{
  const char* src =
    "class C\n"
    "  new tag create() => None\n"

    "type TagC is C tag\n"
    "type TagC2 is TagC\n"

    "class Holder\n"
    "  embed c: TagC2 = C\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder";

  TEST_ERRORS_1(src, "embedded fields cannot be tag");
}

TEST_F(BadPonyTest, EmbedFieldThroughAliasCannotBeIndirectlyRecursive)
{
  // The alias is declared after the classes that use it.
  const char* src =
    "class A\n"
    "  embed b: BAlias[U8] = B[U8]\n"
    "  new create() => None\n"

    "class B[T]\n"
    "  embed a: A = A\n"
    "  new create() => None\n"

    "type BAlias[T] is B[T]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    A";

  TEST_ERRORS_2(src,
    "embedded fields can't be recursive",
    "embedded fields can't be recursive");
}

TEST_F(BadPonyTest, EmbedFieldThroughAliasChecksAliasConstraints)
{
  // Box accepts any type argument, but the alias only accepts a Named.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"

    "class Box[A]\n"
    "  new create() => None\n"

    "type StrBox[A: Named] is Box[A]\n"

    "class Foo\n"

    "class Holder\n"
    "  embed b: StrBox[Foo] = Box[Foo]\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Holder";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(BadPonyTest, DestructureUnionOfTuplesThroughAlias)
{
  const char* src =
    "type Inner is ((U8, U8) | (U16, U16))\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (Inner | (I32, I32)) = (U8(1), U8(2))\n"
    "    (let a, let b) = x";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, DestructureNestedUnionOfTuplesThroughAlias)
{
  const char* src =
    "type Inner is ((U8, U8) | (U16, U16))\n"
    "type Mid is (Inner | (I32, I32))\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: ((U32, Inner) | (I32, (I32, I32))) = (U32(1), (U8(2), U8(3)))\n"
    "    (let c, (let d, let e)) = y\n"
    "    let z: (U32, Mid) = (U32(1), (U8(2), U8(3)))\n"
    "    ((let f, ((let g, let h)))) = z";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, DestructureNestedUnionOfTuplesThroughViewpoint)
{
  // Reading the field in a box method gives a union with a nested union.
  const char* src =
    "type Inner is ((U8, U8) | (U16, U16))\n"

    "class C\n"
    "  var _x: (U32, (Inner | (I32, I32))) = (U32(1), (U8(2), U8(3)))\n"
    "  fun get(): U32 =>\n"
    "    (let a, (let b, let c)) = _x\n"
    "    a\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.get()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, DestructureNestedIntersectionOfTuples)
{
  const char* src =
    "actor Main\n"
    "  fun foo(x: (U32, ((U8, U8) & (U8, U8)))) =>\n"
    "    (let a, (let b, let c)) = x\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't destructure an intersection using assignment, use pattern matching "
    "instead");
}

TEST_F(BadPonyTest, DestructureNestedIntersectionOfTuplesInParentheses)
{
  const char* src =
    "actor Main\n"
    "  fun foo(x: (U32, ((U8, U8) & (U8, U8)))) =>\n"
    "    (let a, ((let b, let c))) = x\n"
    "  fun bar(x: (U32, ((U8, U8) & (U8, U8)))) =>\n"
    "    ((let a, (let b, let c))) = x\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_2(src,
    "can't destructure an intersection using assignment, use pattern matching "
    "instead",
    "can't destructure an intersection using assignment, use pattern matching "
    "instead");
}

TEST_F(BadPonyTest, DestructureNestedIntersectionOfTuplesThroughAlias)
{
  const char* src =
    "type Inner is ((U8, U8) & (U8, U8))\n"

    "actor Main\n"
    "  fun foo(x: (U32, Inner)) =>\n"
    "    (let a, (let b, let c)) = x\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't destructure an intersection using assignment, use pattern matching "
    "instead");
}

TEST_F(BadPonyTest, DestructureNestedIntersectionOfTuplesInUnion)
{
  const char* src =
    "actor Main\n"
    "  fun foo(x: ((U32, ((U8, U8) & (U8, U8))) | (I32, (I32, I32)))) =>\n"
    "    (let a, (let b, let c)) = x\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't destructure an intersection using assignment, use pattern matching "
    "instead");
}

TEST_F(BadPonyTest, DestructureUnionWithIntersectionMember)
{
  const char* src =
    "actor Main\n"
    "  fun foo(x: (((U8, U8) & (U8, U8)) | (I32, I32))) =>\n"
    "    (let a, let b) = x\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't destructure an intersection using assignment, use pattern matching "
    "instead");
}


TEST_F(BadPonyTest, RecursiveInterfaceConstraintChecksMethodCapability)
{
  // The constraint check of C ref against I ref compares f's results, C ref
  // <: I iso^, while C ref <: I ref is assumed for the constraint check.
  const char* src =
    "interface I\n"
    "  fun ref f(): I iso^\n"
    "class C\n"
    "  fun ref f(): C ref => this\n"
    "class Box[A: I ref]\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Box[C ref]";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}


TEST_F(BadPonyTest, RecursiveInterfaceCacheDropsAnswerRestingOnFailedCheck)
{
  // The J and D chain puts the check of CR <: IR deep enough for the subtype
  // cache. Checking one's result tries CM <: IM, and inside it CX <: IX holds
  // while CM <: IM is assumed. CM <: IM fails on z, and IZ lets one's result
  // check succeed anyway. Then two's result checks CX <: IX again, and it
  // must fail: it rests on CM <: IM.
  const char* src =
    "interface IZ\n"
    "  fun zz(): None\n"
    "interface IM\n"
    "  fun a(): IA\n"
    "  fun b(): IX\n"
    "  fun z(): U8\n"
    "interface IA\n"
    "  fun p(): IP\n"
    "  fun m(): IM\n"
    "interface IP\n"
    "  fun back(): IA\n"
    "interface IX\n"
    "  fun p(): IP\n"
    "class CM\n"
    "  fun a(): CA => CA\n"
    "  fun b(): CX => CX\n"
    "  fun z(): String => \"not a U8\"\n"
    "  fun zz(): None => None\n"
    "class CA\n"
    "  fun p(): CP => CP\n"
    "  fun m(): CM => CM\n"
    "class CP\n"
    "  fun back(): CA => CA\n"
    "class CX\n"
    "  fun p(): CP => CP\n"
    "interface IR\n"
    "  fun one(): (IM | IZ)\n"
    "  fun two(): IX\n"
    "class CR\n"
    "  fun one(): CM => CM\n"
    "  fun two(): CX => CX\n"
    "interface J0\n"
    "  fun n(): J1\n"
    "interface J1\n"
    "  fun n(): J2\n"
    "interface J2\n"
    "  fun n(): J3\n"
    "interface J3\n"
    "  fun n(): J4\n"
    "interface J4\n"
    "  fun n(): J5\n"
    "interface J5\n"
    "  fun n(): J6\n"
    "interface J6\n"
    "  fun n(): IR\n"
    "class D0\n"
    "  fun n(): D1 => D1\n"
    "class D1\n"
    "  fun n(): D2 => D2\n"
    "class D2\n"
    "  fun n(): D3 => D3\n"
    "class D3\n"
    "  fun n(): D4 => D4\n"
    "class D4\n"
    "  fun n(): D5 => D5\n"
    "class D5\n"
    "  fun n(): D6 => D6\n"
    "class D6\n"
    "  fun n(): CR => CR\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (J0 | None) = D0";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(BadPonyTest, RecursiveInterfaceCacheDropsAnswerRestingOnTopAndFailedCheck)
{
  // As RecursiveInterfaceCacheDropsAnswerRestingOnFailedCheck, but CX's top
  // leads back to the top-level check, so CX <: IX rests on it as well as on
  // CM <: IM.
  const char* src =
    "interface IZ\n"
    "  fun zz(): None\n"
    "interface IM\n"
    "  fun a(): IA\n"
    "  fun b(): IX\n"
    "  fun z(): U8\n"
    "interface IA\n"
    "  fun p(): IP\n"
    "  fun m(): IM\n"
    "interface IP\n"
    "  fun back(): IA\n"
    "interface IX\n"
    "  fun p(): IP\n"
    "  fun top(): J0\n"
    "class CM\n"
    "  fun a(): CA => CA\n"
    "  fun b(): CX => CX\n"
    "  fun z(): String => \"not a U8\"\n"
    "  fun zz(): None => None\n"
    "class CA\n"
    "  fun p(): CP => CP\n"
    "  fun m(): CM => CM\n"
    "class CP\n"
    "  fun back(): CA => CA\n"
    "class CX\n"
    "  fun p(): CP => CP\n"
    "  fun top(): D0 => D0\n"
    "interface IR\n"
    "  fun one(): (IM | IZ)\n"
    "  fun two(): IX\n"
    "class CR\n"
    "  fun one(): CM => CM\n"
    "  fun two(): CX => CX\n"
    "interface J0\n"
    "  fun n(): J1\n"
    "interface J1\n"
    "  fun n(): J2\n"
    "interface J2\n"
    "  fun n(): J3\n"
    "interface J3\n"
    "  fun n(): J4\n"
    "interface J4\n"
    "  fun n(): J5\n"
    "interface J5\n"
    "  fun n(): J6\n"
    "interface J6\n"
    "  fun n(): IR\n"
    "class D0\n"
    "  fun n(): D1 => D1\n"
    "class D1\n"
    "  fun n(): D2 => D2\n"
    "class D2\n"
    "  fun n(): D3 => D3\n"
    "class D3\n"
    "  fun n(): D4 => D4\n"
    "class D4\n"
    "  fun n(): D5 => D5\n"
    "class D5\n"
    "  fun n(): D6 => D6\n"
    "class D6\n"
    "  fun n(): CR => CR\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (J0 | None) = D0";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(BadPonyTest, IntersectionInterfaceChecksDeepInChainCompile)
{
  // A chain of nine checks from C0 <: J0 reaches (A & D) <: I, which checks
  // (E & F) <: L and (P1 & P2) <: K. A check of an intersection against an
  // interface deep in the chain gives the same answer as near its start.
  const char* src =
    "interface I\n"
    "  fun r(): L\n"
    "  fun q(): K\n"
    "trait A\n"
    "  fun r(): (E & F)\n"
    "  fun q(): (P1 & P2)\n"
    "trait D\n"
    "  fun r(): Z\n"
    "interface L\n"
    "  fun l(): L\n"
    "  fun e()\n"
    "  fun q(): K\n"
    "trait E\n"
    "  fun l(): (E & F)\n"
    "  fun q(): (P1 & P2)\n"
    "trait F\n"
    "  fun e()\n"
    "class Z\n"
    "  fun l(): Z => Z\n"
    "  fun e() => None\n"
    "  fun q(): Y => Y\n"
    "interface K\n"
    "  fun k()\n"
    "  fun m()\n"
    "trait P1\n"
    "  fun k()\n"
    "trait P2\n"
    "  fun m()\n"
    "class Y is (P1 & P2)\n"
    "  fun k() => None\n"
    "  fun m() => None\n"
    "interface J0\n"
    "  fun g(): J1\n"
    "trait C0\n"
    "  fun g(): C1\n"
    "interface J1\n"
    "  fun g(): J2\n"
    "trait C1\n"
    "  fun g(): C2\n"
    "interface J2\n"
    "  fun g(): J3\n"
    "trait C2\n"
    "  fun g(): C3\n"
    "interface J3\n"
    "  fun g(): J4\n"
    "trait C3\n"
    "  fun g(): C4\n"
    "interface J4\n"
    "  fun g(): J5\n"
    "trait C4\n"
    "  fun g(): C5\n"
    "interface J5\n"
    "  fun g(): J6\n"
    "trait C5\n"
    "  fun g(): C6\n"
    "interface J6\n"
    "  fun g(): J7\n"
    "trait C6\n"
    "  fun g(): C7\n"
    "interface J7\n"
    "  fun g(): J8\n"
    "trait C7\n"
    "  fun g(): C8\n"
    "interface J8\n"
    "  fun g(): I\n"
    "trait C8\n"
    "  fun g(): (A & D)\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun x(c: C0): J0 => c";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, IntersectionWithArrowMemberMeetsConstraint)
{
  // Under a constraint check, the aggregate check gives the arrow member no
  // methods, but X->Y alone has I's f, so the intersection meets T's
  // constraint.
  const char* src =
    "interface box I\n"
    "  fun f(): None\n"
    "class A\n"
    "  fun f(): None => None\n"
    "trait box B\n"
    "  fun g(): None\n"
    "class Foo[T: I #read]\n"
    "class D[X: Any box, Y: A box]\n"
    "  fun h(): Foo[(X->Y & B)] => Foo[(X->Y & B)]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, RefutedConstraintCheckDoesNotAnswerSubtypeCheck)
{
  // Checking D <: O compares f's results, C <: (I1 | I2). Trying C <: I1
  // checks m's constraints, which fails A ref <: J box as a constraint. Then
  // C <: I2 checks b's results, A ref <: J box as a subtype, which holds.
  const char* src =
    "interface J\n"
    "  fun g(): None\n"
    "class A\n"
    "  fun g(): None => None\n"
    "interface I1\n"
    "  fun m[T: A ref](): None\n"
    "interface I2\n"
    "  fun b(): J box\n"
    "class C\n"
    "  fun m[T: J box](): None => None\n"
    "  fun b(): A ref => A\n"
    "interface O\n"
    "  fun f(): (I1 | I2)\n"
    "class D\n"
    "  fun f(): C => C\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun z(x: D): O => x";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, ProvenSubtypeCheckDoesNotAnswerConstraintCheck)
{
  // Checking D against O compares f's results, C <: (I2 & I1). C <: I2
  // proves A ref <: J box as a subtype, through b. C <: I1 then checks m's
  // constraints, which needs A ref <: J box as a constraint, and that fails.
  const char* src =
    "interface J\n"
    "  fun g(): None\n"
    "class A\n"
    "  fun g(): None => None\n"
    "interface I1\n"
    "  fun m[T: A ref](): None\n"
    "interface I2\n"
    "  fun b(): J box\n"
    "class C\n"
    "  fun m[T: J box](): None => None\n"
    "  fun b(): A ref => A\n"
    "interface O\n"
    "  fun f(): (I2 & I1)\n"
    "class D\n"
    "  fun f(): C => C\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun z(x: D): O => x";

  TEST_ERRORS_1(src, "function body isn't the result type");
}


TEST_F(BadPonyTest, IntersectionWithOtherMemberProvidingMethodCompiles)
{
  // A's ref and W's val don't agree, so the aggregate check uses A alone,
  // which lacks f. W provides f, so the per-member rule still runs.
  const char* src =
    "interface I\n"
    "  fun f(): None\n"
    "trait val V\n"
    "  fun f(): None\n"
    "type W is V val\n"
    "trait A\n"
    "  fun g(): None\n"
    "class Foo[T: I #read]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo[(A & W)]";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, IntersectionWithTypeParameterProvidingMethodCompiles)
{
  // As IntersectionWithOtherMemberProvidingMethodCompiles, with a type
  // parameter in place of the alias.
  const char* src =
    "interface I\n"
    "  fun f(): None\n"
    "trait val V\n"
    "  fun f(): None\n"
    "trait A\n"
    "  fun g(): None\n"
    "class Foo[T: I #read]\n"
    "class D[X: V val]\n"
    "  fun z(): Foo[(A & X)] => Foo[(A & X)]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, IntersectionWithArrowsInUnionMeetsConstraint)
{
  // Under a constraint check, the aggregate check can't look through the
  // arrows in the union, so it leaves the per-member rule to decide.
  const char* src =
    "interface box I\n"
    "  fun f(): None\n"
    "class A\n"
    "  fun f(): None => None\n"
    "class A2\n"
    "  fun f(): None => None\n"
    "trait box B\n"
    "  fun g(): None\n"
    "class Foo[T: I #read]\n"
    "class D[X: Any box, Y: A box, Z: A2 box]\n"
    "  fun h(): Foo[(B & (X->Y | X->Z))] => Foo[(B & (X->Y | X->Z))]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, IntersectionWithAliasOfArrowUnionMeetsConstraint)
{
  // Under a constraint check, the aggregate check can't look through the
  // arrow in U's body, so it leaves the per-member rule to decide.
  const char* src =
    "interface box I\n"
    "  fun f(): None\n"
    "class A\n"
    "  fun f(): None => None\n"
    "trait box B\n"
    "  fun g(): None\n"
    "type U[X: Any box, Y: A box] is (X->Y | A box)\n"
    "class D[X: Any box, Y: A box]\n"
    "  fun m[T: I box]() => None\n"
    "  fun h() => m[(B & U[X, Y])]()\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, IntersectionRotatingThroughFourOrdersCompiles)
{
  // The function body's type is ephemeral, so the rotation can't close on
  // the first check. It closes on a later one.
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
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun x(ab: (A[P1, P2, P3, P4] & B)):\n"
    "    I[P1, P2, P3, P4] => ab";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, SubtypeErrorReportsEveryMissingMethod)
{
  const char* src =
    "interface I\n"
    "  fun f(): None\n"
    "  fun g(): None\n"
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun x(c: C): I => c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));

  ASSERT_TRUE(error_frame_has(&opt, "it has no method 'f'"));
  ASSERT_TRUE(error_frame_has(&opt, "it has no method 'g'"));
}


TEST_F(BadPonyTest, SubtypeErrorThroughAliasReportsEveryMissingMethod)
{
  // The check against the alias comes first, so the comparison of C's
  // methods with I's is the first one, though it isn't the first check.
  const char* src =
    "interface I\n"
    "  fun f(): None\n"
    "  fun g(): None\n"
    "type AI is (I | I)\n"
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun x(c: C): AI => c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));

  ASSERT_TRUE(error_frame_has(&opt, "it has no method 'f'"));
  ASSERT_TRUE(error_frame_has(&opt, "it has no method 'g'"));
}


TEST_F(BadPonyTest, FailingIntersectionChainReportsInBoundedTime)
{
  // As SubTypeTest.IsSubTypeIntersectFailingChainEndsInBoundedTime, through
  // a compile, so the check also runs with errors reported.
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
  src +=
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun x(st: (S0 & T0)): J0 => st";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
}


TEST_F(BadPonyTest, SubtypeErrorReportsNestedReasonForEachMethod)
{
  // Both of C's methods need D <: J, which fails because E lacks k. The
  // second method's check fails the same way, and the error reports why for
  // each method.
  const char* src =
    "interface K\n"
    "  fun k(): None\n"
    "interface J\n"
    "  fun j(): K\n"
    "class E\n"
    "class D\n"
    "  fun j(): E => E\n"
    "interface I\n"
    "  fun a(): J\n"
    "  fun b(): J\n"
    "class C\n"
    "  fun a(): D => D\n"
    "  fun b(): D => D\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun x(c: C): I => c";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));

  size_t count = 0;

  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
  {
    for(errormsg_t* ef = e->frame; ef != NULL; ef = ef->frame)
    {
      if(strstr(ef->msg, "it has no method 'k'") != NULL)
        count++;
    }
  }

  ASSERT_EQ(2u, count);
}


// A type of `depth` levels, each a class of its own applied to a union of
// `width` primitives and the next level, with None at the bottom.
static std::string nested_union_src(int depth, int width)
{
  std::string src;

  for(int j = 0; j < width; j++)
    src += "primitive P" + std::to_string(j) + "\n";

  for(int k = 0; k < depth; k++)
  {
    src += "class B" + std::to_string(k) + "[A]\n"
      "  new create() => None\n";
  }

  std::string type = "None";

  for(int k = 0; k < depth; k++)
  {
    std::string members;

    for(int j = 0; j < width; j++)
      members += "P" + std::to_string(j) + " | ";

    std::string name = "B" + std::to_string(k);
    type = name + "[(" + members + type + ")]";
  }

  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: " + type + " = " + type + "\n"
    "    a";

  return src;
}


TEST_F(BadPonyTest, NestedUnionsOfDifferentClassesCompileInBoundedTime)
{
  // The type checks are what this tests, so the compile stops after them.
  std::string src = nested_union_src(24, 3);

  DO(test_compile(src.c_str(), "expr"));
}


TEST_F(BadPonyTest, TupleIntersectionWithCompatibleTypesIsValid)
{
  // A tuple has no capability of its own, so it is compatible with a type
  // that isn't a tuple when each element is: here Any box, a type parameter
  // whose every capability is compatible with val, an arrow, a nested tuple,
  // and a tuple behind an alias.
  const char* src =
    "type Pair is (USize, USize)\n"
    "class C[T: Any #share]\n"
    "  fun f(x: ((USize, USize) & T)) => None\n"
    "  fun box g(x: ((USize, USize) & this->Any box)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (USize, USize) = (1, 2)\n"
    "    let a: ((USize, USize) & Any box) = t\n"
    "    let n: (USize, (String val, USize)) = (1, (\"s\", 2))\n"
    "    let b: ((USize, (String val, USize)) & Any val) = n\n"
    "    let c: (Pair & Any val) = t";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, TupleIntersectionWithIncompatibleElementIsInvalid)
{
  // String ref isn't compatible with val.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (String ref, USize) = (String, 1)\n"
    "    let x: ((String ref, USize) & Any val) = t";

  TEST_ERRORS_1(src, "Invalid type for field of assignment");
}


TEST_F(BadPonyTest, TupleIntersectionWithStructIsInvalid)
{
  const char* src =
    "struct S\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (U8, U8) = (1, 2)\n"
    "    let x: ((U8, U8) & S val) = t";

  TEST_ERRORS_1(src,
    "S val is a struct, so it can't be a member of an intersection type");
}


TEST_F(BadPonyTest, TupleIntersectionWithTraitIsNotSupertypeOfTuple)
{
  // The intersection is a valid type, but no tuple provides the trait.
  const char* src =
    "trait T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (USize, USize) = (1, 2)\n"
    "    let x: ((USize, USize) & T val) = t";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}


TEST_F(BadPonyTest, TupleIntersectionWithIncompatibleArrowIsInvalid)
{
  // T can be ref, and ref->Any val is val, but String ref isn't compatible
  // with val.
  const char* src =
    "class C[T: Any #read]\n"
    "  fun f(x: ((USize, String ref) & T->Any val)) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}


TEST_F(BadPonyTest, TupleIntersectionWithIncompatibleTypeParameterIsInvalid)
{
  // T can be val, and String ref isn't compatible with val.
  const char* src =
    "class C[T: Any #share]\n"
    "  fun f(x: ((String ref, USize) & T)) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}
