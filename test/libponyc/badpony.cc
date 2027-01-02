#include <gtest/gtest.h>
#include <platform.h>

#include <pkg/package.h>

#include <cstring>
#include <string>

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

// The error for a type that can't be a member of an intersection type.
#define ISECT_KIND_ERROR(type, kind) \
  type " is " kind ", so it can't be a member of an intersection type: only " \
  "traits and interfaces can"

// The error for two members of an intersection type that differ in capability
// or ephemerality.
#define ISECT_CAPS_ERROR(first, second) \
  first " and " second " can't be members of the same intersection type: " \
  "every member must have the same capability and ephemerality"


class BadPonyTest : public PassTest
{};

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


// Whether every reported error has a frame containing `text`.
static bool all_errors_have_frame(pass_opt_t* opt, const char* text)
{
  errormsg_t* e = errors_get_first(opt->check.errors);

  if(e == NULL)
    return false;

  for(; e != NULL; e = e->next)
  {
    bool found = false;

    for(errormsg_t* ef = e->frame; ef != NULL; ef = ef->frame)
    {
      if(strstr(ef->msg, text) != NULL)
      {
        found = true;
        break;
      }
    }

    if(!found)
      return false;
  }

  return true;
}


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

  TEST_ERRORS_1(src, "can't reference a method without calling it");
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

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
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
    "    until i >= 2 end";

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
    "cannot infer type of x",
    "cannot infer type of y");
}

TEST_F(BadPonyTest, CallConstructorOnTypeIntersection)
{
  // From issue #1398
  const char* src =
    "interface Foo\n"
    "  new create()\n"
    "interface Bar\n"
    "  new create()\n"

    "type Isect is (Bar & Foo)\n"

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

    "trait Test[A: Con #read]\n"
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
    "use @foo[None](...)\n"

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
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard");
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
    "use @foo[None](...)\n"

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

  TEST_ERRORS_1(src, "argument not assignable to parameter");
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

  TEST_ERRORS_1(src, "can't read from '_'");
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
      "don't agree on which parameter has that name",
      "don't agree on which parameter has that name");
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

// Both branches of the ifdef jump away, so it has no value. The compiler makes
// it an `if` before code generation.
TEST_F(BadPonyTest, BranchOfAnIfThatJumpsAwayFailsInCodegen)
{
  const char* before =
    "actor Main\n"
    "  new create(env: Env) => f()\n"
    "  fun f(): U8 =>\n";
  const char* errs[] = {"compile error: stop", NULL};

  for(const char* body : {
    "    ifdef not \"no_such_flag\" then\n"
      "      compile_error \"stop\"\n"
      "    else\n"
      "      return 1\n"
      "    end",
    "    ifdef \"no_such_flag\" then\n"
      "      return 1\n"
      "    else\n"
      "      compile_error \"stop\"\n"
      "    end"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string(before) + body;
    DO(test_expected_errors(src.c_str(), "ir", errs));
  }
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
    "the right side of an assignment can't be an expression that jumps away "
    "with no value")
}

TEST_F(BadPonyTest, AssignedValueJumpsAway)
{
  struct
  {
    const char* code;
    const char* what;
    size_t column;
  } cases[] =
  {
    {"let x = (return)", "the right side of an assignment", 14},
    {"var x = (return)", "the right side of an assignment", 14},
    {"let x: U8 = (return)", "the right side of an assignment", 18},
    {"let _ = (return)", "the right side of an assignment", 14},
    {"_ = (return)", "the right side of an assignment", 10},
    {"(let x, let y) = (return)", "the right side of an assignment", 23},
    {"(let x: U8, let y) = (return)", "the right side of an assignment", 27},
    {"let x = if true then return else return end",
      "the right side of an assignment", 13},
    {"let x = (let y = (return))", "the right side of an assignment", 23},
    {"while true do let x = (break) end", "the right side of an assignment",
      28},
    {"for a in (return) do None end", "an iterator of a for loop", 14},
    {"for (a, b) in ((return), It) do None end", "an iterator of a for loop",
      20},
    {"for (a, b) in (It, (return)) do None end", "an iterator of a for loop",
      24},
    {"with a = (return) do None end", "the initialiser of a with block", 14},
    {"with a = D, b = (return) do None end", "the initialiser of a with block",
      21},
    {"with (a, b) = (return) do None end", "the initialiser of a with block",
      19},
    {"var x: U8 = 0; x = (return)", "the right side of an assignment", 25}
  };

  for(const auto& c : cases)
  {
    // The error doesn't depend on another one before it.
    for(const char* before : {"", "    let wrong: U8 = None\n"})
    {
      std::string src = std::string("class It\n"
        "  new ref create() => None\n"
        "  fun ref has_next(): Bool => false\n"
        "  fun ref next(): U8 => 0\n"
        "class D\n"
        "  new ref create() => None\n"
        "  fun dispose() => None\n"
        "primitive P\n"
        "  fun f() =>\n") + before + "    " + c.code + "\n";
      std::string error = std::string(c.what) +
        " can't be an expression that jumps away with no value";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(before[0] == '\0')
      {
        TEST_ERRORS_1(src.c_str(), error.c_str());
        DO(check_error_at(0, 10, c.column));
      } else {
        TEST_ERRORS_2(src.c_str(), "right side must be a subtype of left side",
          error.c_str());
        DO(check_error_at(1, 11, c.column));
      }
    }
  }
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
      DO(test_expected_error_frames(src, "expr", errs, frames));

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
  const char* src =
    "class B\n"
    "  var data: U64 = 99\n"

    "class Holder\n"
    "  let b: B iso = B\n"

    "  fun get(): this->B iso =>\n"
    "    match b\n"
    "    | let b': this->B iso => b'\n"
    "    end";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchGenericCaptureWithoutConsume)
{
  // From issue #3596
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

  // T can be `None tag`, so `none` isn't safe either.
  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this capture violates capabilities");
  DO(check_error_line(0, 7));
  DO(check_error_line(1, 8));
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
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
  // change under aliasing. Use a String bound disjoint from U32 (with
  // K: Any #any, instantiating K = Any ref with this = ref makes U32 val
  // violate capabilities against Any ref).
  const char* src =
    "class Container[K: String #any]\n"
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

  TearDown();
  SetUp();

  const char* bad_src =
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

  TEST_ERRORS_1(bad_src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchTupleViewpointIsoCaptureWithoutConsume)
{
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchUnionGenericIsoCaptureWithoutConsume)
{
  // Generic iso capture from a non-ephemeral union is correctly rejected
  // by the capture_soundness_cap check.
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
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
  // The capability of a capture type that is an alias is that of the type it
  // stands for. T and U can be iso, and no operand is ephemeral.
  const char* src =
    "type AnyT[T] is T\n"
    "class C\n"

    "class Holder[T: Any #any]\n"
    "  fun pick(): T ? => error\n"

    "  fun box take() ? =>\n"
    "    match pick()?\n"
    "    | let v: AnyT[this->T] => None\n"
    "    end\n"

    "  fun take_direct() ? =>\n"
    "    match pick()?\n"
    "    | let v: AnyT[T] => None\n"
    "    end\n"

    "  fun take_unconstrained[U]() ? =>\n"
    "    match pick()?\n"
    "    | let v: AnyT[U] => None\n"
    "    end\n"

    "class ConcreteHolder\n"
    "  fun pick(): C iso ? => error\n"

    "  fun take_unconstrained[U]() ? =>\n"
    "    match pick()?\n"
    "    | let v: AnyT[U] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTuplePatternFromAliasedTupleUnsound)
{
  // The operand is an alias that stands for a tuple, so each element of the
  // pattern is checked against an element of that tuple. T and U can be iso,
  // and no element is ephemeral.
  const char* src =
    "type AliasedPair[T] is (T, T)\n"
    "class C\n"

    "class Container[T: Any #any]\n"
    "  fun pick(): AliasedPair[T] ? => error\n"

    "  fun box take() ? =>\n"
    "    match pick()?\n"
    "    | (let a: this->T, let b: this->T) => None\n"
    "    end\n"

    "  fun take_direct() ? =>\n"
    "    match pick()?\n"
    "    | (let a: T, let b: T) => None\n"
    "    end\n"

    "  fun take_unconstrained[U]() ? =>\n"
    "    match pick()?\n"
    "    | (let a: U, let b: U) => None\n"
    "    end\n"

    "class ConcreteContainer\n"
    "  fun pick(): AliasedPair[C iso] ? => error\n"

    "  fun take_unconstrained[U]() ? =>\n"
    "    match pick()?\n"
    "    | (let a: U, let b: U) => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchArrowGenericIsoLeftRefParamCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun dup[B: Con iso, A: Inner ref](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: B->A => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture violates capabilities");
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchArrowUnionWrappedCaptureWithoutConsume)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f1[T: Con #read, A: Inner ref](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (iso->T->A | None) => None\n"
    "    end\n"
    "  fun f2[T: Con #read, A: Inner ref](x: (Inner trn | None)) =>\n"
    "    match x\n"
    "    | let y: (trn->T->A | None) => None\n"
    "    end\n"
    "  fun f3[B: Con iso, A: Inner ref](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_3(src,
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchArrowRightIsolatedCaptureWithoutConsume)
{
  // In f2, `B->A^` is `iso^` for `B = ref` and `A = Inner iso`, so the
  // compiler rejects the pattern.
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f1[B: Con #read, A: Inner iso](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  fun f2[B: Con #read, A: Inner #send](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A^ | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this pattern can never match");
}

TEST_F(BadPonyTest, MatchArrowNonIsolatedCapturesAllowed)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f1[B: Con val, A: Inner iso](x: (Inner val | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  fun f2[B: Con iso, A: Inner val](x: (Inner val | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  fun f3[T: Con #read, A: Inner iso](x: (Inner val | None)) =>\n"
    "    match x\n"
    "    | let y: (val->T->A | None) => None\n"
    "    end\n"
    "  fun f4[B: Con #read, A: Inner ref](x: (B->A | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));

  TearDown();
  SetUp();

  // With B = Con val, B->A is Inner val, which Inner ref cannot match.
  const char* bad_src =
    "class Inner\n"
    "actor Main\n"
    "  fun f4_bad[B: Con #read, A: Inner ref](x: (Inner ref | None)) =>\n"
    "    match x\n"
    "    | let y: (B->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(bad_src, "this capture violates capabilities");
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
    "  fun box f_this[A: Inner trn]() ? =>\n"
    "    match get[A]()?\n"
    "    | let y: this->(iso->A) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this capture violates capabilities");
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
    "  fun box f_iso_this[A: Inner #any]() ? =>\n"
    "    match get_iso[A]()?\n"
    "    | let y: this->(iso->A) => None\n"
    "    end\n"
    "  fun get_trn[A: Inner #any](): trn->A^ ? => error\n"
    "  fun f_trn[A: Inner #any]() ? =>\n"
    "    match get_trn[A]()?\n"
    "    | let y: trn->A => None\n"
    "    end\n"
    "  fun box f_trn_this[A: Inner #any]() ? =>\n"
    "    match get_trn[A]()?\n"
    "    | let y: this->(trn->A) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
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
    "  fun box f_this[A: Inner ref](o: Outer[A] iso) =>\n"
    "    match o.inner\n"
    "    | let y: this->(iso->A) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this capture violates capabilities");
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

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchArrowCaptureThatCanBeUniqueRejected)
{
  const char* src =
    "actor Main\n"
    "  fun f_iso[O: Con iso, A: Any ref](x: (U8 | None)) =>\n"
    "    match x\n"
    "    | let y: (O^->A | None) => None\n"
    "    end\n"
    "  fun f_trn[O: Con trn, A: Any ref](x: (U8 | None)) =>\n"
    "    match x\n"
    "    | let y: (O^->A | None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  // O^->A is an iso^ for some type arguments, and no binding can hold one.
  TEST_ERRORS_2(src, "this pattern can never match",
    "this pattern can never match");
}

TEST_F(BadPonyTest, MatchArrowCaptureOfAnyThatCanBeUniqueRejected)
{
  const char* src =
    "class Inner\n"
    "type View[O: Inner #any, A: Any #any] is O^->A\n"
    "actor Main\n"
    "  fun f[T: Inner #read, A: Any #any](x: (Inner ref | None)) =>\n"
    "    match x\n"
    "    | let y: (View[T->Inner trn, A] | None) => None\n"
    "    end\n"
    "  new create(env: Env) => f[Inner box, Inner val](Inner)";

  TEST_ERRORS_1(src, "this pattern can never match");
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

TEST_F(BadPonyTest, MatchUnionNonEphemeralIsoWithConsumedNonIsolatedRejected)
{
  const char* src =
    "class Inner\n"
    "class Other\n"
    "actor Main\n"
    "  fun f_val[A: Inner ref](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun f_ref[A: Inner ref](x: Inner iso, v: Other ref, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other ref => None\n"
    "    end\n"
    "  fun f_box[A: Inner ref](x: Inner iso, v: Other box, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other box => None\n"
    "    end\n"
    "  fun f_tag[A: Inner ref](x: Inner iso, v: Other tag, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other tag => None\n"
    "    end\n"
    "  fun f_trn[A: Inner ref](x: Inner trn, v: Other val, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: trn->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchUnionNonEphemeralWithEphemeralIsoArmRejected)
{
  const char* src =
    "class Inner\n"
    "class Outer[A: Inner ref]\n"
    "  var inner: A\n"
    "  new create(a: A) => inner = a\n"
    "class Other\n"
    "actor Main\n"
    "  fun from_arrow[A: Inner ref](o: Outer[A] iso, b: Bool) =>\n"
    "    match (if b then o.inner else recover iso Other end end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun from_iso[A: Inner ref](x: Inner iso, b: Bool) =>\n"
    "    match (if b then x else recover iso Other end end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun box from_arrow_this[A: Inner ref](o: Outer[A] iso, b: Bool) =>\n"
    "    match (if b then o.inner else recover iso Other end end)\n"
    "    | let y: this->iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_3(src,
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchSingleConsumedNonIsolatedThisArrowIsoRejected)
{
  const char* src =
    "class Inner\n"
    "class Other\n"
    "class Holder\n"
    "  fun box f_val(v: Inner val) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner iso => None\n"
    "    end\n"
    "  fun box f_ref(v: Inner ref) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner iso => None\n"
    "    end\n"
    "  fun box f_box(v: Inner box) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner iso => None\n"
    "    end\n"
    "  fun box f_tag(v: Inner tag) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner iso => None\n"
    "    end\n"
    "  fun box f_tp[T: (Inner val | Other val)](v: T) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner iso => None\n"
    "    end\n"
    "  fun box f_val_trn(v: Inner val) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner trn => None\n"
    "    end\n"
    "  fun box f_ref_trn(v: Inner ref) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner trn => None\n"
    "    end\n"
    "  fun box f_box_trn(v: Inner box) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner trn => None\n"
    "    end\n"
    "  fun box f_tag_trn(v: Inner tag) =>\n"
    "    match consume v\n"
    "    | let y: this->Inner trn => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  ASSERT_FALSE(error_frame_has(&opt, "consume the match expression"));
}

TEST_F(BadPonyTest, MatchUnionAndNestedTupleNonEphemeralRejected)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Baz\n"
    "class Holder\n"
    "  fun box union_of_tuple(a: Foo iso, b: Bar iso, c: Baz iso, f: Bool) =>\n"
    "    match (if f then (a, consume b) else consume c end)\n"
    "    | let x: this->Any iso => None\n"
    "    end\n"
    "  fun box tuple_of_union(a: Foo iso, b: Bar iso, c: Baz iso, f: Bool) =>\n"
    "    match ((if f then a else consume c end), consume b)\n"
    "    | let x: this->Any iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchIsectMixedEphemeralAndNonEphemeralRejected)
{
  const char* src =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "type IsoI2 is iso->I2 ref\n"
    "type AliasI2Iso is I2 iso\n"
    "type IsectI2 is (I2 iso & I3 tag)\n"
    "class Holder\n"
    "  fun get_iso[T1: I1 #send](): (T1^ & I2 iso) ? => error\n"
    "  fun get_trn[T1: I1 trn](): (T1^ & I2 trn) ? => error\n"
    "  fun get_view[T1: I1 #send](): (T1^ & IsoI2) ? => error\n"
    "  fun get_arrow[T1: I1 #send, B: Con iso, A: I2 ref]()\n"
    "    : (T1^ & B->A) ?\n"
    "  =>\n"
    "    error\n"
    "  fun get_alias[T1: I1 #send](): (T1^ & AliasI2Iso) ? => error\n"
    "  fun get_union[T1: I1 #send](): (T1^ & (I2 iso | I3 val)) ? => error\n"
    "  fun get_isect[T1: I1 #send](): (T1^ & IsectI2) ? => error\n"
    "  fun get_tuple(): (Any iso^ & (I2 iso, I3 iso)) ? => error\n"
    "  fun box bad_iso[T1: I1 #send]() ? =>\n"
    "    match get_iso[T1]()?\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_trn[T1: I1 trn]() ? =>\n"
    "    match get_trn[T1]()?\n"
    "    | let y: this->I2 trn => None\n"
    "    end\n"
    "  fun box bad_view[T1: I1 #send]() ? =>\n"
    "    match get_view[T1]()?\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_arrow[T1: I1 #send, B: Con iso, A: I2 ref]() ? =>\n"
    "    match get_arrow[T1, B, A]()?\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_alias[T1: I1 #send]() ? =>\n"
    "    match get_alias[T1]()?\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_union[T1: I1 #send]() ? =>\n"
    "    match get_union[T1]()?\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_isect[T1: I1 #send]() ? =>\n"
    "    match get_isect[T1]()?\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_tuple() ? =>\n"
    "    match get_tuple()?\n"
    "    | let y: this->Any iso => None\n"
    "    end\n"
    "  fun box bad_trn_cap[T1: I1 trn, U]() ? =>\n"
    "    match get_trn[T1]()?\n"
    "    | let y: U => None\n"
    "    end\n"
    "  fun box bad_tuple_cap[U]() ? =>\n"
    "    match get_tuple()?\n"
    "    | let y: U => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    ISECT_KIND_ERROR("T1 #send ^", "a type parameter"),
    ISECT_KIND_ERROR("T1 trn ^", "a type parameter"),
    ISECT_KIND_ERROR("T1 #send ^", "a type parameter"),
    ISECT_KIND_ERROR("T1 #send ^", "a type parameter"),
    ISECT_KIND_ERROR("T1 #send ^", "a type parameter"),
    ISECT_KIND_ERROR("T1 #send ^", "a type parameter"),
    ISECT_KIND_ERROR("T1 #send ^", "a type parameter"),
    ISECT_KIND_ERROR("(I2 iso, I3 iso)", "a tuple type"),
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));

  // U can be iso. The member that isn't ephemeral fails.
  DO(check_error_line(16, 53));
  DO(check_frame_contains(16, "match type: (T1 trn ^ & I2 trn)"));
  DO(check_frame_contains(16, "matching I2 trn with #any^"));
  DO(check_error_line(17, 57));
  DO(check_frame_contains(17, "match type: (Any iso^ & (I2 iso, I3 iso))"));
  DO(check_frame_contains(17, "matching I2 iso with #any^"));
}

TEST_F(BadPonyTest, MatchIsectNonEphemeralRejected)
{
  const char* src =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "type IsoI2 is iso->I2 ref\n"
    "type AliasI2Iso is I2 iso\n"
    "type IsectI2 is (I2 iso & I3 iso)\n"
    "class Holder\n"
    "  fun box bad_iso(x: (I1 iso & I2 iso)) =>\n"
    "    match x\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_trn(x: (I1 trn & I2 trn)) =>\n"
    "    match x\n"
    "    | let y: this->I2 trn => None\n"
    "    end\n"
    "  fun box bad_view(x: (I1 iso & IsoI2)) =>\n"
    "    match x\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_arrow[B: Con iso](x: (I1 iso & B->I2 ref)) =>\n"
    "    match x\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_alias(x: (I1 iso & AliasI2Iso)) =>\n"
    "    match x\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "  fun box bad_isect(x: (I1 iso & IsectI2)) =>\n"
    "    match x\n"
    "    | let y: this->I2 iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  ASSERT_TRUE(all_errors_have_frame(&opt, "Perhaps you meant to consume"));
}

TEST_F(BadPonyTest, MatchUnionAsymmetricGenericTraitOverlapRejected)
{
  const char* src =
    "trait I1[X]\n"
    "trait I2[Y]\n"
    "trait I12[X, Y] is (I1[X] & I2[Y])\n"
    "class C[X, Y] is (I1[X] & I2[Y])\n"
    "class Wrap[X]\n"
    "class Inner\n"
    "class Other\n"
    "class Holder\n"
    "  fun box trait_vs_class[T: Any #any](\n"
    "    x: I1[T] iso, c: C[U8, U8] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume c end)\n"
    "    | let y: this->C[U8, U8] iso => None\n"
    "    end\n"
    "  fun box this_in_typearg(\n"
    "    x: Wrap[this->Inner ref] iso, v: Wrap[Inner ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner ref] iso => None\n"
    "    end\n"
    "  fun box both_isects[T1: Any #any, T2: Any #any](\n"
    "    x: (I1[T1] iso & I12[T1, U8] iso),\n"
    "    y: (I2[T2] iso & I12[U8, T2] iso),\n"
    "    b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume y end)\n"
    "    | let z: this->(I2[T2] iso & I12[U8, T2] iso) => None\n"
    "    end\n"
    "  fun box arrow_in_union[B: Con iso, A: I1[U8] ref](\n"
    "    x: I1[U8] iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let z: (B->A | Other val) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTypeparamAliasedAndStandaloneNonTrackingRejected)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun steal_iso[T: Inner iso](x: T!) =>\n"
    "    match x\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun steal_trn[T: Inner trn](x: T!) =>\n"
    "    match x\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun bad_aliased_in_union[T](x: T!, y: T, b: Bool) =>\n"
    "    match (if b then x else consume y end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun forge_val[T](x: Inner val) =>\n"
    "    match x\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun forge_ref[T](x: Inner ref) =>\n"
    "    match x\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun forge_box[T](x: Inner box) =>\n"
    "    match x\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun forge_tag[T](x: Inner tag) =>\n"
    "    match x\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun unconsumed_opt[T](x: (T | None)) =>\n"
    "    match x\n"
    "    | let t: T => None\n"
    "    | None => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  // T! and non-ephemeral T are not subcaps of T^ when T can be iso or trn. Both
  // cases of unconsumed_opt fail: the second one because T can be `None tag`.
  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTypeparamAliasedAsCastRejected)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f[T: Inner iso](x: (T! | None)): T^ ? =>\n"
    "    x as T^\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchTypeparamStandaloneAsCastRejected)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun f[T](x: Inner tag): T^ ? =>\n"
    "    x as T^\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchDontcareCaptureWithoutConsumeRejected)
{
  const char* src =
    "class Inner\n"
    "class Other\n"
    "actor Main\n"
    "  fun single[A: Inner ref](x: Inner iso) =>\n"
    "    match x\n"
    "    | let _: iso->A => None\n"
    "    end\n"
    "  fun in_union[A: Inner ref](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then x else v end)\n"
    "    | let _: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchArrowOverUnionAliasSoundness)
{
  const char* bad_src =
    "class Inner\n"
    "class Other\n"
    "type U2[A: Inner ref] is (A | Other val)\n"
    "class Outer[A: Inner ref]\n"
    "  var field: U2[A]\n"
    "  new create(a: U2[A]) => field = a\n"
    "actor Main\n"
    "  fun bad_cap[A: Inner ref](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->U2[A] => None\n"
    "    end\n"
    "  fun bad_op[A: Inner ref](o: Outer[A] iso) =>\n"
    "    match o.field\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun box bad_op_this[A: Inner ref](o: Outer[A] iso) =>\n"
    "    match o.field\n"
    "    | let y: this->iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_3(bad_src,
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities");

  const char* ok_src =
    "class Inner\n"
    "class Other\n"
    "type U2[A: Inner ref] is (A | Other val)\n"
    "class Outer[A: Inner ref]\n"
    "  var field: U2[A]\n"
    "  new create(a: U2[A]) => field = a\n"
    "actor Main\n"
    "  fun ok_cap[A: Inner ref](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let y: iso->U2[A] => None\n"
    "    end\n"
    "  fun ok_op[A: Inner ref](o: Outer[A] iso) =>\n"
    "    match (consume o).field\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));
}

TEST_F(BadPonyTest, MatchUnionValidEphemeralAndDisjointArmsAllowed)
{
  const char* ir_src =
    "class Inner\n"
    "class Other\n"
    "actor Main\n"
    "  fun iso_or_val[A: Inner ref](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun iso_or_val_union_cap[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let y: (iso->A | Other val) => None\n"
    "    end\n"
    "  fun consumed_opt(x: (Inner iso | None)): (Inner iso^ | None) =>\n"
    "    match consume x\n"
    "    | let y: (Inner iso | None) => consume y\n"
    "    end\n"
    "  fun disjoint_iso[A: Inner ref](x: Inner iso, o: Other iso, b: Bool) =>\n"
    "    match (if b then consume x else o end)\n"
    "    | let y: iso->A => None\n"
    "    | let z: Other tag => None\n"
    "    end\n"
    "  new create(env: Env) =>\n"
    "    iso_or_val[Inner ref](recover iso Inner end, Other, true)\n"
    "    iso_or_val_union_cap[Inner ref](recover iso Inner end, Other, true)\n"
    "    consumed_opt(recover iso Inner end)\n"
    "    disjoint_iso[Inner ref](\n"
    "      recover iso Inner end, recover iso Other end, true)";

  DO(test_compile(ir_src, "ir"));

  const char* expr_src =
    "class A\n"
    "class Holder\n"
    "trait I1\n"
    "trait I2\n"
    "type Opt[T] is (T | None)\n"
    "type Rec is (Array[Rec] iso | None)\n"
    "class Box\n"
    "  fun box disjoint_cap(x: A box): (A box | Holder iso) =>\n"
    "    match x\n"
    "    | let y: (A box | Holder iso) => consume y\n"
    "    end\n"
    "  fun box isect_iso(x: (I1 iso & I2 iso)): (this->I1 iso^ | None) =>\n"
    "    match consume x\n"
    "    | let y: this->I1 iso => consume y\n"
    "    end\n"
    "  fun box isect_trn(x: (I1 trn & I2 trn)): (this->I1 trn^ | None) =>\n"
    "    match consume x\n"
    "    | let y: this->I1 trn => consume y\n"
    "    end\n"
    "  fun nested_alias[T: A ref](x: Opt[Opt[A iso]]) =>\n"
    "    match consume x\n"
    "    | let y: iso->T => None\n"
    "    | None => None\n"
    "    end\n"
    "  fun rec_alias(r: Rec): (Array[Rec] iso^ | None) =>\n"
    "    match consume r\n"
    "    | let arr: Array[Rec] iso => consume arr\n"
    "    | None => None\n"
    "    end\n"
    "  fun generic_opt_consumed[T: I1 #any](\n"
    "    x: (T | None)): (T^ | None)\n"
    "  =>\n"
    "    match consume x\n"
    "    | let t: T => consume t\n"
    "    | None => None\n"
    "    end\n"
    "  fun box tuple_of_ephemeral_union(\n"
    "    a: A iso, b: Holder iso, c: A iso, f: Bool)\n"
    "  =>\n"
    "    match ((if f then consume a else consume c end), consume b)\n"
    "    | let x: this->Any iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(expr_src, "expr"));
}

TEST_F(BadPonyTest, MatchCheckCaptureEphemeralTypeAliasUnfolding)
{
  const char* ok_src =
    "class A\n"
    "class Holder\n"
    "type Opt[T: #any*] is (T | None)\n"
    "type OptEph[T] is (T^ | None)\n"
    "type CapOpt is (A box | Holder iso)\n"
    "type AnyT[T] is T\n"
    "actor Main\n"
    "  fun get_nested(): Opt[OptEph[A iso]] ? => error\n"
    "  fun op_alias_arm[T: A ref]() ? =>\n"
    "    match get_nested()?\n"
    "    | let y: iso->T => None\n"
    "    | None => None\n"
    "    end\n"
    "  fun cap_union_alias(x: A box): CapOpt =>\n"
    "    match x\n"
    "    | let y: CapOpt => consume y\n"
    "    end\n"
    "  fun cap_tp_alias[T: A #any](x: (T | None)): (T^ | None) =>\n"
    "    match consume x\n"
    "    | let t: AnyT[T] => consume t\n"
    "    | None => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Inner\n"
    "class Other\n"
    "type OptNonEph[T] is (T | None)\n"
    "type CapBad[A: Inner ref] is (iso->A | Other val)\n"
    "actor Main\n"
    "  fun get_bad(): (OptNonEph[Inner iso] | Other val) ? => error\n"
    "  fun bad_op_alias[A: Inner ref]() ? =>\n"
    "    match get_bad()?\n"
    "    | let y: iso->A => None\n"
    "    | let z: (Other val | None) => None\n"
    "    end\n"
    "  fun bad_cap_alias[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: CapBad[A] => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(bad_src,
    "this capture violates capabilities",
    "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchTypeparamConstraintThisOverlapRejected)
{
  const char* src =
    "class Inner\n"
    "class Wrap[X]\n"
    "class Holder\n"
    "  fun box bad_op[T: Wrap[this->Inner ref] iso](\n"
    "    x: T, v: Wrap[Inner ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner ref] iso => None\n"
    "    end\n"
    "  fun box bad_cap[A: Wrap[this->Inner ref] ref](\n"
    "    x: Wrap[Inner ref] iso, v: Wrap[this->Inner ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    "this capture violates capabilities",
    "this capture violates capabilities");
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e);
  bool consume_frame = false;

  for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, "Perhaps you meant to consume") != NULL)
      consume_frame = true;
  }

  ASSERT_TRUE(consume_frame);
}

TEST_F(BadPonyTest, MatchThisInTypeargDisjointAllowed)
{
  const char* src =
    "class Inner\n"
    "class Wrap[X]\n"
    "class Holder\n"
    "  fun box op_disjoint(\n"
    "    x: Wrap[this->Inner ref] iso, v: Wrap[Inner iso] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner iso] iso => None\n"
    "    end\n"
    "  fun box cap_disjoint(\n"
    "    x: Wrap[Inner iso] iso, v: Wrap[this->Inner ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[this->Inner ref] iso => None\n"
    "    end\n"
    "  fun box tp_constraint_disjoint[T: Wrap[this->Inner ref] iso](\n"
    "    x: T, v: Wrap[Inner iso] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner iso] iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

// A Wrap[Inner iso] can't be an A, whose constraint is Wrap[this->Inner ref]:
// an Inner ref seen through a box receiver's `this` is never an iso. So it
// doesn't matter that the Wrap[Inner iso] isn't ephemeral.
TEST_F(BadPonyTest, MatchThisInTypeargCapConstraintDisjointAllowed)
{
  const char* src =
    "class Inner\n"
    "class Wrap[X]\n"
    "class Holder\n"
    "  fun box cap_tp_constraint_disjoint[A: Wrap[this->Inner ref] ref](\n"
    "    x: Wrap[Inner iso] iso, v: Wrap[this->Inner ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchEphemeralCaptureWithoutConsumeRejected)
{
  const char* ok_src =
    "class Inner\n"
    "class Other\n"
    "actor Main\n"
    "  fun ok_eph_arrow[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let y: iso->A^ => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  // `A^` for an unconstrained `A` is `iso^` for `A = Inner iso`, so the
  // compiler rejects that pattern whether or not the operand is consumed.
  const char* src =
    "class Inner\n"
    "class Other\n"
    "actor Main\n"
    "  fun eph_tp_consumed[A](x: Inner iso) =>\n"
    "    match consume x\n"
    "    | let y: A^ => None\n"
    "    end\n"
    "  fun bad_eph_tp[A](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then x else v end)\n"
    "    | let y: A^ => None\n"
    "    end\n"
    "  fun bad_eph_single[A](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: A^ => None\n"
    "    end\n"
    "  fun bad_eph_arrow[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: iso->A^ => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this pattern can never match",
    "this pattern can never match",
    "this pattern can never match",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTypeparamConsumedNonIsoNominalRejected)
{
  const char* src =
    "class Inner\n"
    "trait I\n"
    "actor Main\n"
    "  fun bad_val[T](v: Inner val) =>\n"
    "    match consume v\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun bad_ref[T](v: Inner ref) =>\n"
    "    match consume v\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun bad_box[T](v: Inner box) =>\n"
    "    match consume v\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun bad_tag[T](v: Inner tag) =>\n"
    "    match consume v\n"
    "    | let y: T => None\n"
    "    end\n"
    "  fun bad_union_iso[T](x: T, y: Inner iso, b: Bool) =>\n"
    "    match (if b then consume x else y end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun bad_union_trn[T](x: T, y: Inner trn, b: Bool) =>\n"
    "    match (if b then consume x else y end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun bad_union_val[T](x: T, v: Inner val, b: Bool) =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun bad_union_ref[T](x: T, v: Inner ref, b: Bool) =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun bad_union_tuple[T](x: T, v: (Inner val, Inner val), b: Bool) =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun bad_union_tp[T, U: Inner val](x: T, u: U, b: Bool) =>\n"
    "    match (if b then consume x else u end)\n"
    "    | let z: T => None\n"
    "    end\n"
    "  fun bad_diff_root[T, U](u: U, b: Bool) =>\n"
    "    match (if b then consume u else None end)\n"
    "    | let t: T => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchConsumedTagTypeparamIsoTrnCaptureRejected)
{
  const char* src =
    "class A\n"
    "class B\n"
    "actor Main\n"
    "  fun consumed_tag[T: Any #any](x: T) =>\n"
    "    let y = consume tag x\n"
    "    match consume y\n"
    "    | let i: A iso => None\n"
    "    | let i: (A iso | B iso) => None\n"
    "    | (let i: A iso, let n: None) => None\n"
    "    | let i: A trn => None\n"
    "    | let i: (A trn | B trn) => None\n"
    "    | (let i: A trn, let n: None) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchEmptyInterfaceValTupleTypeparamCaptureSoundness)
{
  const char* bad_src =
    "interface Empty\n"
    "actor Main\n"
    "  fun first[C](a: Any val) =>\n"
    "    match a\n"
    "    | (let x: C, let y: U32) => None\n"
    "    end\n"
    "  fun second[C](a: Any val) =>\n"
    "    match a\n"
    "    | (let y: U32, let x: C) => None\n"
    "    end\n"
    "  fun nested[C](a: Any val) =>\n"
    "    match a\n"
    "    | ((let x: C, let z: U32), let y: U32) => None\n"
    "    end\n"
    "  fun empty_interface[C](a: Empty val) =>\n"
    "    match a\n"
    "    | (let x: C, let y: U32) => None\n"
    "    end\n"
    "  fun union_operand[C](a: (Any val | None)) =>\n"
    "    match a\n"
    "    | (let x: C, let y: U32) => None\n"
    "    end\n"
    "  fun isect_operand[C](a: (Any val & Empty val)) =>\n"
    "    match a\n"
    "    | (let x: C, let y: U32) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));

  const char* ok_src =
    "actor Main\n"
    "  fun val_constraint[C: Any val](a: Any val) =>\n"
    "    match a\n"
    "    | (let x: C, let y: U32) => None\n"
    "    end\n"
    "  fun share_constraint[C: Any #share](a: Any val) =>\n"
    "    match a\n"
    "    | (let x: C, let y: U32) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));
}

TEST_F(BadPonyTest, MatchTypeparamConsumedAsCastRejected)
{
  const char* src =
    "class Inner\n"
    "actor Main\n"
    "  fun bad_as_cast[T](v: Inner val): T^ ? =>\n"
    "    (consume v) as T^\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture violates capabilities");
}

TEST_F(BadPonyTest, MatchTypeparamUnconsumedNoneWithEphemeralArmAllowed)
{
  const char* src =
    "trait I\n"
    "type EphT[T] is T^\n"
    "actor Main\n"
    "  fun ok_unconsumed_none[T: I #any](\n"
    "    t: T, b: Bool): (T^ | None)\n"
    "  =>\n"
    "    match (if b then consume t else None end)\n"
    "    | let y: T => consume y\n"
    "    | None => None\n"
    "    end\n"
    "  fun get_nested_alias[T: I #any](): (EphT[T] | None) ? => error\n"
    "  fun ok_nested_alias[T: I #any](): (T^ | None) ? =>\n"
    "    match get_nested_alias[T]()?\n"
    "    | let y: T => consume y\n"
    "    | None => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(BadPonyTest, MatchTypeparamFromIsectWithNoneIsOnlyAMemberError)
{
  // The capture is allowed. The only error is for the type parameter, which
  // can't be a member of an intersection.
  const char* src =
    "trait I\n"
    "actor Main\n"
    "  fun get_isect_eph[T: I tag](): ((T^ & I tag) | None) ? => error\n"
    "  fun ok_isect_eph[T: I tag](): (T^ | None) ? =>\n"
    "    match get_isect_eph[T]()?\n"
    "    | let y: T => consume y\n"
    "    | None => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    ISECT_KIND_ERROR("T tag ^", "a type parameter"),
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchUnionOfIsectsCaptureSoundness)
{
  const char* ok_src =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "type InnerIsect is (I1 iso & I3 iso)\n"
    "type U is (InnerIsect | (I2 val & I3 val))\n"
    "class A is (I2 & I3 & I4)\n"
    "class B is (I1 & I3 & I4)\n"
    "class C is I1\n"
    "class Other\n"
    "class Holder\n"
    "  fun ok_val(x: A val) =>\n"
    "    match x\n"
    "    | let y: ((I1 iso & I3 iso) | (I2 val & I3 val)) => None\n"
    "    end\n"
    "  fun ok_consumed_val(x: A val) =>\n"
    "    match consume x\n"
    "    | let y: ((I1 iso & I3 iso) | (I2 val & I3 val)) => None\n"
    "    end\n"
    "  fun ok_consumed_iso(x: B iso) =>\n"
    "    match consume x\n"
    "    | let y: ((I1 iso & I3 iso) | (I2 val & I3 val)) => None\n"
    "    end\n"
    "  fun ok_union_consumed_iso(x: B iso, v: A val, b: Bool) =>\n"
    "    match (if b then consume x else v end)\n"
    "    | let y: ((I1 iso & I3 iso) | (I2 val & I3 val)) => None\n"
    "    end\n"
    "  fun ok_alias_union(x: A val) =>\n"
    "    match x\n"
    "    | let y: U => None\n"
    "    end\n"
    "  fun ok_alias_nested_isect(x: A val) =>\n"
    "    match x\n"
    "    | let y: ((InnerIsect & I4 iso) | (I2 val & I4 val)) => None\n"
    "    end\n"
    "  fun box ok_disjoint_sibling(x: Other iso, c: C iso, b: Bool) =>\n"
    "    match (if b then x else consume c end)\n"
    "    | let y: (this->Any iso & this->I1 iso) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "type InnerIsect is (I1 iso & I3 iso)\n"
    "type U is (InnerIsect | (I2 val & I3 val))\n"
    "class A is (I2 & I3 & I4)\n"
    "class B is (I1 & I3 & I4)\n"
    "actor Main\n"
    "  fun bad_iso(x: B iso) =>\n"
    "    match x\n"
    "    | let y: ((I1 iso & I3 iso) | (I2 val & I3 val)) => None\n"
    "    end\n"
    "  fun bad_union_iso(x: B iso, v: A val, b: Bool) =>\n"
    "    match (if b then x else v end)\n"
    "    | let y: ((I1 iso & I3 iso) | (I2 val & I3 val)) => None\n"
    "    end\n"
    "  fun bad_alias_union(x: B iso) =>\n"
    "    match x\n"
    "    | let y: U => None\n"
    "    end\n"
    "  fun bad_alias_nested_isect(x: B iso) =>\n"
    "    match x\n"
    "    | let y: ((InnerIsect & I4 iso) | (I2 val & I4 val)) => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* unsound_src =
    "trait I1\n"
    "trait I2\n"
    "trait I3\n"
    "trait I4\n"
    "trait I5\n"
    "class A is (I2 & I5)\n"
    "class B is (I1 & I3 & I4)\n"
    "type InnerThis is (I1 iso & I3 iso)\n"
    "type UThis is (InnerThis | (I2 val & I5 val))\n"
    "actor Main\n"
    "  fun get[T: B trn](): iso->T^ ? => error\n"
    "  fun box bad_this_iso[T: B trn]() ? =>\n"
    "    match get[T]()?\n"
    "    | let y: ((this->I1 iso & this->I3 iso) | (I2 val & I5 val)) => None\n"
    "    end\n"
    "  fun box bad_this_union_iso[T: B trn](v: A val, b: Bool) ? =>\n"
    "    match (if b then get[T]()? else v end)\n"
    "    | let y: ((this->I1 iso & this->I3 iso) | (I2 val & I5 val)) => None\n"
    "    end\n"
    "  fun box bad_this_alias_union[T: B trn]() ? =>\n"
    "    match get[T]()?\n"
    "    | let y: this->UThis => None\n"
    "    end\n"
    "  fun box bad_this_alias_nested_isect[T: B trn]() ? =>\n"
    "    match get[T]()?\n"
    "    | let y: ((this->InnerThis & this->I4 iso) | (I2 val & I5 val)) =>\n"
    "      None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* bad_errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", bad_errs));

  TearDown();
  SetUp();

  const char* unsound_errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(unsound_src, "expr", unsound_errs));
}

TEST_F(BadPonyTest, MatchIsectCaptureOfManyAliases)
{
  // The capture is sound with any number of aliases to an intersection: the
  // member of the match type that isn't ephemeral is disjoint from it.
  auto src = [](int aliases)
  {
    std::string capture = "M";

    for(int i = 1; i < aliases; i++)
      capture += " & M";

    return std::string(
      "trait T1\n"
      "trait T2\n"
      "class C is (T1 & T2)\n"
      "class Other\n"
      "type M is (T1 iso & T2 iso)\n"
      "actor Main\n"
      "  fun f(x: Other iso, c: C iso, b: Bool) =>\n"
      "    match (if b then x else consume c end)\n"
      "    | let y: (") + capture + ") => None\n"
      "    end\n"
      "  new create(env: Env) => None";
  };

  DO(test_compile(src(100).c_str(), "ir"));

  TearDown();
  SetUp();
  DO(test_compile(src(300).c_str(), "ir"));
}

TEST_F(BadPonyTest, MatchTupleAndParenthesizedCaptureSoundness)
{
  const char* ok_src =
    "class Inner\n"
    "class Other\n"
    "interface J\n"
    "type Pair[A: Inner ref] is (iso->A, U32)\n"
    "type PairEph is (Inner iso^, U32)\n"
    "class Holder\n"
    "  fun ok_parens[A: Inner ref](x: Inner iso) =>\n"
    "    match consume x\n"
    "    | (let y: iso->A) => None\n"
    "    end\n"
    "  fun ok_tuple_union[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then (consume x, U32(1)) else v end)\n"
    "    | (let y: iso->A, let n: U32) => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun ok_tuple_arity_mismatch[A: Inner ref](\n"
    "    x: Inner iso, y: Inner iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (consume x, U32(1)) else (y, U32(1), true) end)\n"
    "    | (let p: iso->A, let n: U32) => None\n"
    "    end\n"
    "  fun ok_whole_tuple_arity_mismatch[A: Inner ref](\n"
    "    x: Inner iso, y: Inner iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (consume x, U32(1)) else (y, U32(1), true) end)\n"
    "    | let t: Pair[A] => None\n"
    "    end\n"
    "  fun get_pair_eph(): PairEph ? => error\n"
    "  fun ok_alias_tuple[A: Inner ref]() ? =>\n"
    "    match get_pair_eph()?\n"
    "    | (let y: iso->A, let n: U32) => None\n"
    "    end\n"
    "  fun box ok_tuple_any_iso_eph(x: Any iso) =>\n"
    "    match consume x\n"
    "    | (let y: this->Inner iso, let z: Inner tag) => None\n"
    "    end\n"
    "  fun get_isect_ok(): (J iso^ & Any iso^) ? => error\n"
    "  fun box ok_tuple_isect() ? =>\n"
    "    match get_isect_ok()?\n"
    "    | (let y: this->Inner iso, let z: Inner tag) => None\n"
    "    end\n"
    "  fun ok_whole_tuple[A: Inner ref](x: Inner iso) =>\n"
    "    match (consume x, U32(1))\n"
    "    | let t: Pair[A] => None\n"
    "    end\n"
    "  fun ok_whole_tuple_union[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then (consume x, U32(1)) else v end)\n"
    "    | let t: (Pair[A] | Other val) => None\n"
    "    end\n"
    "  fun box ok_isect_tuple_cap(x: Inner iso, y: Inner iso) =>\n"
    "    match (consume x, consume y)\n"
    "    | let t: (this->J iso & this->Any iso) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Inner\n"
    "class Other\n"
    "interface J\n"
    "type Pair[A: Inner ref] is (iso->A, U32)\n"
    "type PairNonEph is (Inner iso, U32)\n"
    "type IsectNonEph is (J iso & Any iso)\n"
    "class Holder\n"
    "  fun bad_parens[A: Inner ref](x: Inner iso, v: Other val, b: Bool) =>\n"
    "    match (if b then x else consume v end)\n"
    "    | (let y: iso->A) => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun bad_parens_dontcare[A: Inner ref](x: Inner iso) =>\n"
    "    match x\n"
    "    | (let _: iso->A) => None\n"
    "    end\n"
    "  fun bad_nested_parens[A: Inner ref](x: Inner iso) =>\n"
    "    match (x, U32(1))\n"
    "    | ((let y: iso->A), let n: U32) => None\n"
    "    end\n"
    "  fun bad_tuple_union[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, b: Bool)\n"
    "  =>\n"
    "    match (if b then (x, U32(1)) else v end)\n"
    "    | (let y: iso->A, let n: U32) => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun bad_alias_tuple[A: Inner ref](x: PairNonEph) =>\n"
    "    match x\n"
    "    | (let y: iso->A, let n: U32) => None\n"
    "    end\n"
    "  fun box bad_tuple_any_iso(x: Any iso) =>\n"
    "    match x\n"
    "    | (let y: this->Inner iso, let z: Inner tag) => None\n"
    "    end\n"
    "  fun box bad_tuple_any_val(x: Any val) =>\n"
    "    match consume x\n"
    "    | (let y: this->Inner iso, let n: U32) => None\n"
    "    end\n"
    "  fun get_isect_bad1(): (J iso & Any iso) ? => error\n"
    "  fun box bad_tuple_isect1() ? =>\n"
    "    match get_isect_bad1()?\n"
    "    | (let y: this->Inner iso, let z: Inner tag) => None\n"
    "    end\n"
    "  fun get_isect_bad2(): (IsectNonEph & J iso) ? => error\n"
    "  fun box bad_tuple_isect2() ? =>\n"
    "    match get_isect_bad2()?\n"
    "    | (let y: this->Inner iso, let z: Inner tag) => None\n"
    "    end\n"
    "  fun bad_whole_alias[A: Inner ref](x: Inner iso) =>\n"
    "    match (x, U32(1))\n"
    "    | let y: Pair[A] => None\n"
    "    end\n"
    "  fun bad_whole_union[A: Inner ref](x: Inner iso) =>\n"
    "    match (x, U32(1))\n"
    "    | let y: ((iso->A, U32) | Other val) => None\n"
    "    end\n"
    "  fun box bad_isect_tuple_cap(x: Inner iso, y: Inner iso) =>\n"
    "    match (x, consume y)\n"
    "    | let t: (this->J iso & this->Any iso) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTupleIsectProjectionSoundness)
{
  // A tuple can be a value of an intersection of interfaces with no methods.
  const char* ok_src =
    "class Inner\n"
    "class Other\n"
    "interface J\n"
    "type IsectEph is (J iso^ & Any iso^)\n"
    "class Holder\n"
    "  fun get_isect(): (J iso^ & Any iso^) ? => error\n"
    "  fun get_nested(): (IsectEph & J iso^) ? => error\n"
    "  fun ok_pattern[A: Inner ref]() ? =>\n"
    "    match get_isect()?\n"
    "    | (let y: iso->A, let _: Inner tag) => None\n"
    "    end\n"
    "  fun ok_second_elem[A: Inner ref]() ? =>\n"
    "    match get_isect()?\n"
    "    | (let _: Inner tag, let y: iso->A) => None\n"
    "    end\n"
    "  fun box ok_whole() ? =>\n"
    "    match get_isect()?\n"
    "    | let t: ((this->Inner iso, Inner tag) | Other val) => None\n"
    "    end\n"
    "  fun ok_nested[A: Inner ref]() ? =>\n"
    "    match get_nested()?\n"
    "    | (let y: iso->A, let _: Inner tag) => None\n"
    "    end\n"
    "  fun box ok_nested_whole() ? =>\n"
    "    match get_nested()?\n"
    "    | let t: ((this->Inner iso, Inner tag) | Other val) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Inner\n"
    "class Other\n"
    "interface J\n"
    "type IsectNonEph is (J iso & Any iso)\n"
    "class Holder\n"
    "  fun get_isect(): (J iso & Any iso) ? => error\n"
    "  fun get_nested(): (IsectNonEph & J iso) ? => error\n"
    "  fun get_arrows[B: Con iso](): (B->J ref & B->Any ref) ? => error\n"
    "  fun box bad_pattern() ? =>\n"
    "    match get_isect()?\n"
    "    | (let y: this->Inner iso, let _: Inner tag) => None\n"
    "    end\n"
    "  fun box bad_whole() ? =>\n"
    "    match get_isect()?\n"
    "    | let t: ((this->Inner iso, Inner tag) | Other tag) => None\n"
    "    end\n"
    "  fun box bad_nested() ? =>\n"
    "    match get_nested()?\n"
    "    | (let y: this->Inner iso, let _: Inner tag) => None\n"
    "    end\n"
    "  fun box bad_arrows[B: Con iso]() ? =>\n"
    "    match get_arrows[B]()?\n"
    "    | (let y: this->Inner iso, let _: Inner tag) => None\n"
    "    end\n"
    "  fun box bad_arrows_whole[B: Con iso]() ? =>\n"
    "    match get_arrows[B]()?\n"
    "    | let t: ((this->Inner iso, Inner tag) | Other tag) => None\n"
    "    end\n"
    "  fun bad_val[V](x: (J val & Any val)) =>\n"
    "    match consume x\n"
    "    | (let y: V, let _: U32) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTupleIsectProjectionWithInvalidMembersAllowed)
{
  // Each intersection has a tuple or a union, which can't be a member, and is
  // still projected onto the elements of the tuple pattern. The only errors are
  // for those members: the captures are sound.
  const char* src =
    "class Inner\n"
    "class Other\n"
    "class Other2\n"
    "type UEph is ((Inner iso^, U32) | Other)\n"
    "class Holder\n"
    "  fun get_whole_ok(): ((Inner iso^, Inner iso) & Any iso^) ? => error\n"
    "  fun box ok_whole_isect() ? =>\n"
    "    match get_whole_ok()?\n"
    "    | let t: ((this->Inner iso, Inner tag) | Other val) => None\n"
    "    end\n"
    "  fun get_whole_second_ok()\n"
    "    : ((U32, Inner iso^) & (U32, Inner iso^)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun box ok_whole_second_elem() ? =>\n"
    "    match get_whole_second_ok()?\n"
    "    | let t: ((U32, this->Inner iso) | Other val) => None\n"
    "    end\n"
    "  fun get_union_non_top()\n"
    "    : (((Inner iso^, U32) | Other iso) & (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun ok_union_non_top[A: Inner ref]() ? =>\n"
    "    match get_union_non_top()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun get_alias_union_ok(): ((UEph | Other2) & (Inner iso^, U32)) ? =>\n"
    "    error\n"
    "  fun ok_alias_union[A: Inner ref]() ? =>\n"
    "    match get_alias_union_ok()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun get_nested_isect_ok()\n"
    "    : ((((Inner iso^, U32) & (Any iso^, U32)) | Other) &\n"
    "      (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun ok_nested_isect[A: Inner ref]() ? =>\n"
    "    match get_nested_isect_ok()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun get_wrong_arity_arm()\n"
    "    : (((Inner iso, U32, Bool) | (Inner iso^, U32)) &\n"
    "      (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun ok_wrong_arity_arm[A: Inner ref]() ? =>\n"
    "    match get_wrong_arity_arm()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun get_arrow_non_top[B: Con #read]()\n"
    "    : (((Inner iso^, U32) | B->Other ref) & (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun ok_arrow_non_top[B: Con #read, A: Inner ref]() ? =>\n"
    "    match get_arrow_non_top[B]()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun ok_opaque_tuple[T, U](x: (T & U)) =>\n"
    "    match consume x\n"
    "    | (let a: Inner tag, let b: U32 tag) => None\n"
    "    end\n"
    "  fun ok_opaque_whole[T, U](x: (T & U)) =>\n"
    "    match consume x\n"
    "    | let t: ((Inner tag, U32 tag) | Other tag) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    ISECT_KIND_ERROR("(Inner iso^, Inner iso)", "a tuple type"),
    ISECT_KIND_ERROR("(U32 val, Inner iso^)", "a tuple type"),
    ISECT_KIND_ERROR("((Inner iso^, U32 val) | Other iso)", "a union type"),
    ISECT_KIND_ERROR("(UEph | Other2 ref)", "a union type"),
    ISECT_KIND_ERROR("(Inner iso^, U32 val)", "a tuple type"),
    ISECT_KIND_ERROR(
      "(((Inner iso^, U32 val) & (Any iso^, U32 val)) | Other ref)",
      "a union type"),
    ISECT_KIND_ERROR("((Inner iso, U32 val, Bool val) | (Inner iso^, U32 val))",
      "a union type"),
    ISECT_KIND_ERROR("((Inner iso^, U32 val) | B #read->Other ref)",
      "a union type"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTupleIsectProjectionWithInvalidMembersRejected)
{
  // Each intersection has a tuple or a union, which can't be a member, and is
  // still projected onto the elements of the tuple pattern. The captures are
  // unsound.
  const char* src =
    "class Inner\n"
    "class Other\n"
    "class Other2\n"
    "type U is ((Inner iso, U32) | Other)\n"
    "class Holder\n"
    "  fun get_whole_bad(): ((Inner iso, Inner iso^) & Any iso^) ? => error\n"
    "  fun box bad_whole_isect() ? =>\n"
    "    match get_whole_bad()?\n"
    "    | let t: ((this->Inner iso, Inner tag) | Other val) => None\n"
    "    end\n"
    "  fun get_alias_union_bad()\n"
    "    : ((U | Other2) & (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun bad_alias_union[A: Inner ref]() ? =>\n"
    "    match get_alias_union_bad()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun get_nested_isect_bad()\n"
    "    : ((((Inner iso, U32) & (Any iso^, U32)) | Other) &\n"
    "      (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun bad_nested_isect_union[A: Inner ref]() ? =>\n"
    "    match get_nested_isect_bad()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun get_tp_isect[T](): ((Inner val, U32) & T^) ? => error\n"
    "  fun bad_tp_isect[T, V]() ? =>\n"
    "    match get_tp_isect[T]()?\n"
    "    | (let y: V, let _: U32) => None\n"
    "    end\n"
    "  fun get_opaque_non_eph[T](): ((Inner iso^, U32) & T) ? => error\n"
    "  fun bad_opaque_non_eph_pat[T, A: Inner ref]() ? =>\n"
    "    match get_opaque_non_eph[T]()?\n"
    "    | ((let y: iso->A), let _: U32) => None\n"
    "    end\n"
    "  fun bad_opaque_non_eph_whole[T, A: Inner ref]() ? =>\n"
    "    match get_opaque_non_eph[T]()?\n"
    "    | let t: ((iso->A, U32) | Other val) => None\n"
    "    end\n"
    "  fun bad_all_opaque[T, W, A: Inner ref](x: (T & W)) =>\n"
    "    match x\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun bad_all_opaque_whole[T, W, A: Inner ref](x: (T & W)) =>\n"
    "    match x\n"
    "    | let t: ((iso->A, U32) | Other val) => None\n"
    "    end\n"
    "  fun bad_all_opaque_nested[T, W, A: Inner ref](x: (T & W)) =>\n"
    "    match x\n"
    "    | ((let y: iso->A, let _: U32), let _: U32) => None\n"
    "    end\n"
    "  fun get_arrow_top[B: Con iso]()\n"
    "    : (((Inner iso^, Inner iso^) | B->Any ref) &\n"
    "      (Inner iso^, Inner iso^)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun bad_arrow_top[B: Con iso, A: Inner ref]() ? =>\n"
    "    match get_arrow_top[B]()?\n"
    "    | (let y: iso->A, let _: Inner tag) => None\n"
    "    end\n"
    "  fun get_direct_arrow[B: Con iso]()\n"
    "    : (B->Any ref & (Inner iso^, Inner iso^)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun bad_direct_arrow[B: Con iso, A: Inner ref]() ? =>\n"
    "    match get_direct_arrow[B]()?\n"
    "    | (let y: iso->A, let _: Inner tag) => None\n"
    "    end\n"
    "  fun get_union_opaque_non_eph[T]()\n"
    "    : (((Inner iso, U32) | T^) & (Inner iso^, U32)) ?\n"
    "  =>\n"
    "    error\n"
    "  fun bad_union_opaque_non_eph[T, A: Inner ref]() ? =>\n"
    "    match get_union_opaque_non_eph[T]()?\n"
    "    | (let y: iso->A, let _: U32) => None\n"
    "    end\n"
    "  fun bad_opaque_eph_tuple[T, W](x: (T & W)) =>\n"
    "    match consume x\n"
    "    | (let a: Inner iso, let b: U32) => None\n"
    "    end\n"
    "  fun bad_opaque_eph_whole[T, W](x: (T & W)) =>\n"
    "    match consume x\n"
    "    | let t: ((Inner iso, U32) | Other val) => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    ISECT_KIND_ERROR("(Inner iso, Inner iso^)", "a tuple type"),
    ISECT_KIND_ERROR("(U | Other2 ref)", "a union type"),
    ISECT_KIND_ERROR("(Inner iso, U32 val)", "a tuple type"),
    ISECT_KIND_ERROR(
      "(((Inner iso, U32 val) & (Any iso^, U32 val)) | Other ref)",
      "a union type"),
    ISECT_KIND_ERROR("(Inner val, U32 val)", "a tuple type"),
    ISECT_KIND_ERROR("(Inner iso^, U32 val)", "a tuple type"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    ISECT_KIND_ERROR("(Inner iso^, Inner iso^)", "a tuple type"),
    ISECT_KIND_ERROR("(Inner iso^, Inner iso^)", "a tuple type"),
    ISECT_KIND_ERROR("((Inner iso, U32 val) | T #any ^)", "a union type"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    ISECT_KIND_ERROR("T #any", "a type parameter"),
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTupleIsectDeepProjectionFailClosedRejected)
{
  // The captures are sound at any depth. The check rejects them when the
  // aliases are nested too deeply to project the intersection onto the
  // elements of a tuple.
  auto src = [](int depth)
  {
    std::string s =
      "class Inner\n"
      "class Other\n"
      "interface J\n"
      "type A0 is Any iso^\n";

    for(int i = 1; i <= depth; i++)
    {
      s += "type A" + std::to_string(i) + " is (A" + std::to_string(i - 1) +
        " & J iso^)\n";
    }

    return s +
      "class Holder\n"
      "  fun get_deep(): (A" + std::to_string(depth) + " & J iso^) ? => error\n"
      "  fun deep_proj[A: Inner ref]() ? =>\n"
      "    match get_deep()?\n"
      "    | (let y: iso->A, let _: Inner tag) => None\n"
      "    end\n"
      "  fun deep_proj_whole[A: Inner ref]() ? =>\n"
      "    match get_deep()?\n"
      "    | let t: ((iso->A, Inner tag) | Other val) => None\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => None";
  };

  DO(test_compile(src(4).c_str(), "ir"));

  // The check of whether the operand and the capture can share a value
  // reaches its depth limit in the chain of aliases, so neither failure is
  // definite.
  TEST_ERRORS_2(src(20).c_str(),
    "this capture may be unsound",
    "this capture may be unsound");
  ASSERT_FALSE(error_frame_has(&opt, "consume the match expression"));
}

TEST_F(BadPonyTest, MatchValuePatternEqEphemeralSoundness)
{
  const char* ok_src =
    "class Inner\n"
    "class Take[A]\n"
    "  fun ref eq(that: A): Bool => true\n"
    "class ReadEq[A]\n"
    "  fun box eq(that: box->A): Bool => true\n"
    "actor Main\n"
    "  fun ok_consumed[A](x: Inner iso, s: Take[A]) =>\n"
    "    match consume x\n"
    "    | s => None\n"
    "    end\n"
    "  fun ok_box_eq[A: Inner iso](x: Inner iso, r: ReadEq[A]) =>\n"
    "    match x\n"
    "    | r => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Inner\n"
    "class Other\n"
    "class Steal[A]\n"
    "  fun ref eq(that: A): Bool => true\n"
    "class ReadEq[A]\n"
    "  fun box eq(that: box->A): Bool => true\n"
    "class StealIso[A: Inner ref]\n"
    "  fun ref eq(that: iso->A): Bool => true\n"
    "actor Main\n"
    "  fun bad_single[A](x: Inner iso, s: Steal[A]) =>\n"
    "    match x\n"
    "    | s => None\n"
    "    end\n"
    "  fun bad_union[A: Inner ref](\n"
    "    x: Inner iso, v: Other val, s: StealIso[A], b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | s => None\n"
    "    | let z: Other val => None\n"
    "    end\n"
    "  fun bad_tuple[A](x: Inner iso, s: Steal[A]) =>\n"
    "    match (x, U32(1))\n"
    "    | (s, let n: U32) => None\n"
    "    end\n"
    "  fun bad_seq[A](x: Inner iso, s: Steal[A]) =>\n"
    "    match x\n"
    "    | (None; s) => None\n"
    "    end\n"
    "  fun bad_val[A](x: Inner val, s: Steal[A]) =>\n"
    "    match x\n"
    "    | s => None\n"
    "    end\n"
    "  fun bad_box_eq[A](x: Inner iso, r: ReadEq[A]) =>\n"
    "    match x\n"
    "    | r => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(BadPonyTest, MatchTupleNonOverlapOrderAndNoSupSoundness)
{
  const char* ok_src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type Pair[A: Foo ref] is (Bool, iso->A)\n"
    "class Holder\n"
    "  fun ok_earlier_disjoint[A: Foo ref](\n"
    "    f1: Foo iso, f2: Foo iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (U32(1), f1) else (true, consume f2) end)\n"
    "    | (let k: Bool, let y: iso->A) => None\n"
    "    end\n"
    "  fun ok_whole_earlier_disjoint[A: Foo ref](\n"
    "    f1: Foo iso, f2: Foo iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (U32(1), f1) else (true, consume f2) end)\n"
    "    | let t: Pair[A] => None\n"
    "    end\n"
    "  fun box ok_nosup_tuple_vs_any(\n"
    "    f: Foo iso, n: NoSup tag, a: Any iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (f, n) else consume a end)\n"
    "    | let y: this->Any iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Foo\n"
    "class \\nosupertype\\ NoSup\n"
    "type Pair[A: Foo ref] is (iso->A, Bool)\n"
    "type NoSupPair[A: Foo ref] is (iso->A, NoSup tag)\n"
    "class Holder\n"
    "  fun bad_later_disjoint[A: Foo ref](\n"
    "    f1: Foo iso, f2: Foo iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (f1, U32(1)) else (consume f2, true) end)\n"
    "    | (let y: iso->A, let k: Bool) => None\n"
    "    end\n"
    "  fun bad_whole_later_disjoint[A: Foo ref](\n"
    "    f1: Foo iso, f2: Foo iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then (f1, U32(1)) else (consume f2, true) end)\n"
    "    | let t: Pair[A] => None\n"
    "    end\n"
    "  fun bad_any_vs_nosup_pat[A: Foo ref](\n"
    "    a: Any iso, f: Foo iso, n: NoSup tag, b: Bool)\n"
    "  =>\n"
    "    match (if b then a else (consume f, n) end)\n"
    "    | (let y: iso->A, let m: NoSup tag) => None\n"
    "    end\n"
    "  fun bad_any_vs_nosup_whole[A: Foo ref](\n"
    "    a: Any iso, f: Foo iso, n: NoSup tag, b: Bool)\n"
    "  =>\n"
    "    match (if b then a else (consume f, n) end)\n"
    "    | let t: NoSupPair[A] => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(BadPonyTest, MatchSentinelPrimitiveAndTrailingViewSoundness)
{
  const char* ok_src =
    "primitive \\nosupertype\\ _Sentinel\n"
    "actor Main\n"
    "  fun ok_sentinel[A: Any #any](x: A, b: Bool): (A^ | _Sentinel) =>\n"
    "    match (if b then consume x else _Sentinel end)\n"
    "    | let y: A => consume y\n"
    "    | _Sentinel => _Sentinel\n"
    "    end\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Box\n"
    "  var n: U32 = 0\n"
    "interface I\n"
    "  fun box evil(x: Box val): Box val\n"
    "primitive MyPrim is I\n"
    "  fun box evil(x: Box val): Box val => x\n"
    "primitive StructuralPrim\n"
    "  fun box m(): U32 => 1\n"
    "primitive CustomEqPrim\n"
    "  fun box eq(x: Box val): Box val => x\n"
    "primitive _Sentinel\n"
    "primitive \\nosupertype\\ _NoSupSentinel\n"
    "type Eph[X] is X^\n"
    "actor Main\n"
    "  fun bad_sentinel[A](x: A, b: Bool): (A^ | _Sentinel) =>\n"
    "    match (if b then consume x else _Sentinel end)\n"
    "    | let y: A => consume y\n"
    "    | _Sentinel => _Sentinel\n"
    "    end\n"
    "  fun bad_nosup_sentinel[A](x: A, b: Bool): (A^ | _NoSupSentinel) =>\n"
    "    match (if b then consume x else _NoSupSentinel end)\n"
    "    | let y: A => consume y\n"
    "    | _NoSupSentinel => _NoSupSentinel\n"
    "    end\n"
    "  fun bad_prim_iface[A](x: A, b: Bool): (A^ | None) =>\n"
    "    match (if b then consume x else MyPrim end)\n"
    "    | let y: A => consume y\n"
    "    end\n"
    "  fun bad_prim_method[A](x: A, b: Bool): (A^ | None) =>\n"
    "    match (if b then consume x else StructuralPrim end)\n"
    "    | let y: A => consume y\n"
    "    end\n"
    "  fun bad_prim_custom_eq[A](x: A, b: Bool): (A^ | None) =>\n"
    "    match (if b then consume x else CustomEqPrim end)\n"
    "    | let y: A => consume y\n"
    "    end\n"
    "  fun bad_none_tag[A](x: A, n: None tag, b: Bool): (A^ | None) =>\n"
    "    match (if b then consume x else n end)\n"
    "    | let y: A => consume y\n"
    "    end\n"
    "  fun bad_trailing_view[T](t: T, b: Bool) =>\n"
    "    match (if b then consume t else None end)\n"
    "    | let y: Eph[iso->T] => None\n"
    "    end\n"
    "  new create(env: Env) => None";

  // A can be the type of the primitive with another capability, such as
  // `_Sentinel ref` for the capture of A or `_Sentinel tag` for the other case.
  // `Eph[iso->T]` is `iso^` for `T = Inner iso`, so the compiler rejects that
  // pattern before it checks the capture.
  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this pattern can never match",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(BadPonyTest, MatchEphemeralTrailingViewCaptureSoundness)
{
  // `Eph[iso->T]` is `iso^` for `T = Holder iso`, so the compiler rejects the
  // pattern whether or not the operand is consumed.
  const char* src =
    "class Holder\n"
    "type Eph[X] is X^\n"
    "class P\n"
    "  fun consumed[T](x: Holder iso) =>\n"
    "    match consume x\n"
    "    | let y: Eph[iso->T] => None\n"
    "    end\n"
    "  fun aliased[T](x: Holder iso) =>\n"
    "    match x\n"
    "    | let y: Eph[iso->T] => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this pattern can never match",
    "this pattern can never match",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(BadPonyTest, MatchDisjointTypeargSoundness)
{
  const char* ok_src =
    "class Inner\n"
    "class Wrap[X: #any*]\n"
    "class Other\n"
    "type Boxed[X: #any*] is Wrap[X]\n"
    "type EphInner is Inner iso^\n"
    "type Eph[X] is X^\n"
    "interface Comparable[A: Comparable[A] #read]\n"
    "  fun cmp(that: A): Bool\n"
    "class Holder\n"
    "  fun box ok_distinct_concrete[B: Con #read](\n"
    "    x: Wrap[B->Inner ref] iso, v: Other iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Other iso => None\n"
    "    end\n"
    "  fun box ok_aliased_iso_distinct(\n"
    "    x: Wrap[Inner iso!] iso, v: Wrap[Inner iso] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner iso] iso => None\n"
    "    end\n"
    "  fun box ok_aliased_trn_distinct(\n"
    "    x: Wrap[Inner trn!] iso, v: Wrap[Inner trn] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner trn] iso => None\n"
    "    end\n"
    "  fun box ok_eph_typearg(\n"
    "    x: Wrap[Inner iso] iso, v: Wrap[Inner iso^] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner iso^] iso => None\n"
    "    end\n"
    "  fun box ok_nested_boxed(\n"
    "    x: Wrap[Boxed[Boxed[Inner iso^]]] iso,\n"
    "    v: Wrap[Boxed[Boxed[Inner iso]]] iso,\n"
    "    b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Boxed[Boxed[Inner iso]]] iso => None\n"
    "    end\n"
    "  fun box ok_alias_eph(\n"
    "    x: Wrap[EphInner] iso, v: Wrap[Inner iso] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner iso] iso => None\n"
    "    end\n"
    "  fun box ok_tuple_eph(\n"
    "    x: Wrap[(Inner iso, U32)] iso, v: Wrap[(Inner iso^, U32)] iso,\n"
    "    b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[(Inner iso^, U32)] iso => None\n"
    "    end\n"
    "  fun box ok_trailing_view_nom(\n"
    "    x: Wrap[Eph[iso->Inner ref]] iso,\n"
    "    v: Wrap[iso->Inner ref] iso,\n"
    "    b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[iso->Inner ref] iso => None\n"
    "    end\n"
    "  fun box ok_fbounded[A: Comparable[A] #read](\n"
    "    x: Wrap[A] iso, v: Wrap[Other] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Other] iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "class Inner\n"
    "class Other\n"
    "class Wrap[X: #any*]\n"
    "class Outer[Y]\n"
    "type Aliased[X: Any #any*] is X!\n"
    "type View[L: Any #any*, R: Any #any] is L->R\n"
    "type Eph[X] is X^\n"
    "type ViewAlias[B: Any #read] is B->Inner ref\n"
    "class Holder\n"
    "  fun box bad_aliased_eph_arg(x: Wrap[Aliased[Inner iso^]] iso) =>\n"
    "    match x\n"
    "    | let y: this->Wrap[Inner iso] iso => None\n"
    "    end\n"
    "  fun box bad_aliased_ref_same(\n"
    "    x: Wrap[Inner ref!] iso, v: Wrap[Inner ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner ref] iso => None\n"
    "    end\n"
    "  fun box bad_view_eph_arg(x: Wrap[View[Inner iso^, Other box]] iso) =>\n"
    "    match x\n"
    "    | let y: this->Wrap[Other val] iso => None\n"
    "    end\n"
    "  fun box bad_tp_eph[T: Inner iso](\n"
    "    x: Wrap[T] iso, v: Wrap[T^] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[T^] iso => None\n"
    "    end\n"
    "  fun box bad_nested_tp_this[T: Wrap[this->Inner ref] ref](\n"
    "    x: Outer[T] iso, v: Outer[Wrap[Inner ref] ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Outer[Wrap[Inner ref] ref] iso => None\n"
    "    end\n"
    "  fun box bad_arrow_typearg[B: Con #read](\n"
    "    x: Wrap[B->Inner ref] iso, v: Wrap[Inner val] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner val] iso => None\n"
    "    end\n"
    "  fun box bad_nested_arrow_typearg[B: Con #read](\n"
    "    x: Outer[Wrap[B->Inner ref]] iso, v: Outer[Wrap[Inner val]] iso,\n"
    "    b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Outer[Wrap[Inner val]] iso => None\n"
    "    end\n"
    "  fun box bad_alias_arrow_typearg[B: Con #read](\n"
    "    x: Wrap[ViewAlias[B]] iso, v: Wrap[Inner val] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Wrap[Inner val] iso => None\n"
    "    end\n"
    "  fun box bad_tp_arrow_constraint[\n"
    "    B: Con #read, T: Wrap[B->Inner ref] ref](\n"
    "    x: Outer[T] iso, v: Outer[Wrap[Inner val] ref] iso, b: Bool)\n"
    "  =>\n"
    "    match (if b then x else consume v end)\n"
    "    | let y: this->Outer[Wrap[Inner val] ref] iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    "this capture violates capabilities",
    NULL
  };
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(BadPonyTest, MatchDisjointIsoArmDoesNotSuggestConsume)
{
  const char* src =
    "class Inner\n"
    "class Other\n"
    "class Holder\n"
    "  fun box bad(v: Inner val, o: Other iso, b: Bool) =>\n"
    "    match (if b then v else o end)\n"
    "    | let y: this->Inner iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "this capture violates capabilities");
  ASSERT_FALSE(error_frame_has(&opt, "consume the match expression"));
  ASSERT_FALSE(error_frame_has(&opt, "Perhaps you meant to consume"));
}

// The error tells you to consume the operand only when that makes the capture
// valid, in whatever order the members of the operand are.
TEST_F(BadPonyTest, MatchCaptureSuggestsConsumeOnlyIfItHelps)
{
  const char* no_consume_helps[] = {
    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner iso | Inner val)) =>\n"
    "    match x\n"
    "    | let y: this->Inner iso => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner val | Inner iso)) =>\n"
    "    match x\n"
    "    | let y: this->Inner iso => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner iso | Inner val)) =>\n"
    "    match consume x\n"
    "    | let y: A => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner val, Inner iso)) =>\n"
    "    match x\n"
    "    | let y: ((this->Inner iso, this->Inner iso) | None) => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: val->A) =>\n"
    "    match (x, U32(1))\n"
    "    | (let y: Inner iso, let z: U32) => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: ((Inner iso, U8) | (Inner val, U8))) =>\n"
    "    match x\n"
    "    | (let y: this->Inner iso, let n: U8) => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: ((Inner val, U8) | (Inner iso, U8))) =>\n"
    "    match x\n"
    "    | (let y: this->Inner iso, let n: U8) => None\n"
    "    end",

    "interface J\n"
    "class Inner\n"
    "class Holder\n"
    "  fun box bad[B: Con #read](x: (B->J ref & B->Any ref)) =>\n"
    "    match consume x\n"
    "    | (let y: this->Inner iso, let z: Inner tag) => None\n"
    "    end",

    // A consume helps `z`, but not `y`.
    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: ((Inner iso | Inner val), Inner iso)) =>\n"
    "    match x\n"
    "    | (let y: A, let z: Inner iso) => None\n"
    "    end",
    NULL
  };

  for(size_t i = 0; no_consume_helps[i] != NULL; i++)
  {
    SCOPED_TRACE(no_consume_helps[i]);
    TEST_ERRORS_1(no_consume_helps[i], "this capture violates capabilities");
    ASSERT_FALSE(error_frame_has(&opt, "consume the match expression"));
    ASSERT_FALSE(error_frame_has(&opt, "Perhaps you meant to consume"));
    TearDown();
    SetUp();
  }

  // The operand is already consumed.
  const char* already_consumed[] = {
    "class Inner\n"
    "class Holder\n"
    "  fun box bad(x: Inner iso!) =>\n"
    "    match consume x\n"
    "    | let y: this->Inner iso => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: Inner iso!) =>\n"
    "    match consume x\n"
    "    | let y: A => None\n"
    "    end",
    NULL
  };

  for(size_t i = 0; already_consumed[i] != NULL; i++)
  {
    SCOPED_TRACE(already_consumed[i]);
    TEST_ERRORS_1(already_consumed[i], "this capture violates capabilities");
    ASSERT_FALSE(error_frame_has(&opt, "Perhaps you meant to consume"));
    TearDown();
    SetUp();
  }

  // Each A is an A!, so the capture takes every value.
  const char* safe[] = {
    "class Inner\n"
    "class Holder\n"
    "  fun box ok[A, B: (A | None)](x: A!) =>\n"
    "    match consume x\n"
    "    | let y: (A! | B) => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box ok[A, B: (A | None)](x: A) =>\n"
    "    match (x, U32(1))\n"
    "    | (let y: (A! | B), let z: U32) => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box ok[A, B: (A | None)](x: A) =>\n"
    "    match x\n"
    "    | let y: (A! | B) => None\n"
    "    end",
    NULL
  };

  for(size_t i = 0; safe[i] != NULL; i++)
  {
    SCOPED_TRACE(safe[i]);
    DO(test_compile(safe[i], "expr"));
    TearDown();
    SetUp();
  }

  const char* consume_helps_cap[] = {
    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: this->Inner iso => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner iso | None)) =>\n"
    "    match x\n"
    "    | let y: this->Inner iso => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner iso, Inner iso)) =>\n"
    "    match x\n"
    "    | let y: ((this->Inner iso, this->Inner iso) | None) => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: Inner iso) =>\n"
    "    match x\n"
    "    | let y: A => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: Inner iso) =>\n"
    "    match (x, U32(1))\n"
    "    | (let y: A, let z: U32) => None\n"
    "    end",

    "class Inner\n"
    "class Other\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner iso | Other iso)) =>\n"
    "    match x\n"
    "    | let y: A => None\n"
    "    end",

    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A](x: (Inner iso, Inner iso)) =>\n"
    "    match x\n"
    "    | let y: ((A, A) | None) => None\n"
    "    end",
    NULL
  };

  for(size_t i = 0; consume_helps_cap[i] != NULL; i++)
  {
    SCOPED_TRACE(consume_helps_cap[i]);
    TEST_ERRORS_1(consume_helps_cap[i], "this capture violates capabilities");
    ASSERT_TRUE(error_frame_has(&opt, "Perhaps you meant to consume"));
    TearDown();
    SetUp();
  }

  const char* consume_helps_unsound[] = {
    "class Inner\n"
    "class Holder\n"
    "  fun box bad[A: Inner #any*, B: (A | None)](x: {(): A}) =>\n"
    "    match x()\n"
    "    | let y: B! => None\n"
    "    end",
    NULL
  };

  for(size_t i = 0; consume_helps_unsound[i] != NULL; i++)
  {
    SCOPED_TRACE(consume_helps_unsound[i]);
    TEST_ERRORS_1(consume_helps_unsound[i], "this capture is unsound");
    ASSERT_TRUE(error_frame_has(&opt, "consume the match expression"));
    TearDown();
    SetUp();
  }
}

TEST_F(BadPonyTest, MatchDontcareValidAndIsectAliasEphemeralSoundness)
{
  const char* ok_src =
    "class Inner\n"
    "trait I1\n"
    "trait I2\n"
    "type I1IsoEph is I1 iso^\n"
    "class Holder\n"
    "  fun ok_dontcare_consumed[A: Inner ref](x: Inner iso) =>\n"
    "    match consume x\n"
    "    | let _: iso->A => None\n"
    "    end\n"
    "  fun ok_dontcare_tag(x: Inner iso) =>\n"
    "    match x\n"
    "    | let _: Inner tag => None\n"
    "    end\n"
    "  fun get_isect(): (I1IsoEph & I2 iso^) ? => error\n"
    "  fun box ok_isect_alias_eph() ? =>\n"
    "    match get_isect()?\n"
    "    | let y: this->I1 iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(ok_src, "expr"));

  const char* bad_src =
    "trait I1\n"
    "trait I2\n"
    "class Holder\n"
    "  fun box bad_consumed_val_isect(x: (I1 val & I2 val)) =>\n"
    "    match consume x\n"
    "    | let y: this->I1 iso => None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(bad_src, "this capture violates capabilities");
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
    "    repeat if true then break end; 1 until true\n"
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

TEST_F(BadPonyTest, RepeatWithWrittenElseNoneRejected)
{
  // The else clause doesn't run when the body ends and the condition is then
  // true.
  const char* src =
    "actor Main\n"
    "  fun f(): U32 =>\n"
    "    repeat U32(1) until true else None end\n"
    "  new create(env: Env) =>\n"
    "    f()";

  TEST_ERRORS_1(src, "unreachable code");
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
  // The divergence guard in guard_stops_pair ends the chain once the types have
  // grown growth_limit times, and bails with a diagnostic.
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

TEST_F(BadPonyTest, RecursiveGenericInterfaceEmitsGuardDiagnostic)
{
  // Companion to RecursiveGenericInterfaceDoesNotHang: when the
  // divergence guard stops a recursion whose types grow, is_part_sub_part
  // must write an ast_error_frame naming the guard, so a user who
  // trips it knows they hit a compiler safeguard rather than a real
  // subtype error. Without this diagnostic breadcrumb, bug reports
  // from guard-tripping stdlib authors would be incomprehensible —
  // they would see only a generic "not a subtype" error with no
  // indication it came from the guard.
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
    << "the error output, but it was not found. is_part_sub_part "
    << "(src/libponyc/type/subtype.c) must call ast_error_frame when "
    << "the guard stops a check, so users know they hit "
    << "the guard rather than a real subtype error.";
}

TEST_F(BadPonyTest, ReasonAtTheEndOfALongChainOfInterfacesIsReported)
{
  // C0 isn't a T0 because the results of f9 don't match.
  std::string src;

  for(int i = 0; i < 10; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    std::string f = "  fun f" + n + "(): ";
    src += "class C" + n + "\n" + f +
      ((i < 9) ? "C" + next + " => C" + next : "U8 => 1") + "\n";
    src += "interface T" + n + "\n" + f +
      ((i < 9) ? "T" + next : "String") + "\n";
  }

  src +=
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T0 = C0\n";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src.c_str(), "ir", errs));
  ASSERT_TRUE(error_frame_has(&opt, "U8 val is not a subtype of String val"));
}

TEST_F(BadPonyTest, RecursiveGenericInterfaceNestedWrappingDoesNotHang)
{
  // Companion regression for ponylang/ponyc#5198. The original issue
  // describes a hang on a recursive generic that drifts by wrapping
  // the interface around itself (I[A] -> I[I[A]]) rather than via
  // tuple typeargs as in #1216. Same divergence shape (drifting
  // same-def chain), same cause, same fix — the divergence guard in
  // guard_stops_pair bounds it.
  //
  // The specific error messages below are incidental — the critical
  // property under test is bounded-time failure with diagnostics.
  // With interface reflexivity, `I[A] ref <: I[A] #any` satisfies `A`'s
  // constraint without hitting the divergence guard, while `this` still fails
  // the return type check.
  const char* src =
    "interface I[A]\n"
    "  fun f(): I[I[A]] => this\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, RecursiveGenericInterfaceNestedWrappingRefDoesNotHang)
{
  // Companion to RecursiveGenericInterfaceNestedWrappingDoesNotHang: wrapping
  // I around itself with A (`I[(I[A], A)]`) on `fun ref` prevents
  // equirecursive collapse and exercises the recursion-divergence guard.
  const char* src =
    "interface I[A]\n"
    "  fun ref f(): I[(I[A], A)] => this\n"

    "actor Main\n"
    "  new create(env: Env) => None\n";

  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src, "ir", errs));
  ASSERT_TRUE(error_frame_has(&opt, "recursion-divergence guard"));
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
  // From issue #2399. X's type argument C is an alias that refers back to X
  // through intersections, and A and B provide X[C].
  const char* src =
    "interface val X[Y: X[Y]]\n"
    "  fun apply(y: X[Y])\n"

    "type C is ((A & X[(A | B)]) | (B & X[(A | B)]))\n"

    "trait val A is X[C]\n"
    "  fun apply(y: X[C]) => None\n"

    "trait val B is X[C]\n"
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
  // repeat, whose else clause runs only with the break that has no value.
  const char* src =
    "actor Main\n"
    "  fun a(): U32 =>\n"
    "    repeat\n"
    "      if true then break end\n"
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
    "    try let x: U8 = repeat U8(1) until error end end";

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

TEST_F(BadPonyTest, LiteralOperatorArgumentReturns)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    1 + (return 1)";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LiteralOperatorArgumentErrors)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 ? =>\n"
    "    1 + (error)";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LiteralOperatorArgumentBranchesAllJumpAway)
{
  const char* src =
    "class C\n"
    "  fun f(c: Bool): U32 =>\n"
    "    1 + (if c then return 1 else return 2 end)";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LiteralMethodCallArgumentJumpsAway)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    1.add(return 1)";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, FloatLiteralOperatorArgumentJumpsAway)
{
  const char* src =
    "class C\n"
    "  fun f(): F32 =>\n"
    "    1.5 + (return 1)";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LiteralOperatorArgumentJumpsAwayInCallArgument)
{
  const char* src =
    "class C\n"
    "  fun g(a: U32): U32 => a\n"
    "  fun f(): U32 =>\n"
    "    g(1 + (return 1))";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LiteralComparisonArgumentJumpsAwayInCondition)
{
  const char* src =
    "class C\n"
    "  fun f(): U32 =>\n"
    "    if 1 < (return 1) then 2 else 3 end";

  TEST_ERRORS_1(src,
    "an argument can't be an expression that jumps away with no value");
}

TEST_F(BadPonyTest, LiteralOperatorArgumentOneBranchJumpsAwayCompiles)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(c: Bool): U32 =>\n"
    "    1 + (if c then return 1 else 2 end)";

  // U32.add is only in the real builtin.
  set_builtin(NULL);
  DO(test_compile(src, "verify"));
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
  // From issue #5407. The body always jumps away without running the else
  // clause. The only error is for the else clause, not for its literal, whose
  // type can't be inferred.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat error until false else 2 end end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(BadPonyTest, ThenClauseEndsInRepeatThatJumpsAway)
{
  // A break without a value goes to the else clause, so the code after the
  // loop can run unless that clause jumps away. Nothing goes to the else clause
  // of the first three: the condition, with any break in it, can't run.
  struct { const char* loop; bool jumps; } cases[] = {
    {"repeat return until c end", true},
    {"repeat return until if c then break else true end end", true},
    {"repeat return until c else return end", true},
    {"repeat if c then break else return end until c end", false},
    {"repeat if c then break else return end until c else return end", true}};

  for(auto& t : cases)
  {
    SCOPED_TRACE(t.loop);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class C\n"
      "  fun f(c: Bool) =>\n"
      "    try None then ") + t.loop + " end\n"
      "    None\n";

    if(t.jumps)
    {
      TEST_ERRORS_1(src.c_str(), "then clause always terminates the function");
    }
    else
    {
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(BadPonyTest, RepeatLoopJumpsAwayViaContinueWithLiteralElse)
{
  // Unlike the `error` in RepeatLoopJumpsAwayWithLiteralElse, a `continue` can
  // run the else clause. The error is for the else clause's bare literal, whose
  // type can't be inferred.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try repeat continue until false else 2 end end";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(BadPonyTest, RepeatLoopBreakValueElseJumpsAway)
{
  // The body and the else clause of this repeat both jump away, but the break
  // with a value gives the loop a value and an exit, so the loop doesn't jump
  // away. The break without a value runs the else clause.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      repeat if true then break end; break U8(3) until false\n"
    "      else error end\n"
    "    end";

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
    "    try\n"
    "      repeat if true then break end; break U8(3) until false\n"
    "      else error end\n"
    "    else U8(0) end\n"

    "  new create(env: Env) =>\n"
    "    a()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, WhileLoopBreakValueElseJumpsAway)
{
  // Same shape as RepeatLoopBreakValueElseJumpsAway but for while.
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
  // As RepeatLoopBreakValueElseJumpsAway, but the break's value is a bare
  // literal. The loop's value isn't used, so the literal's type can't be
  // inferred.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      repeat if true then break end; break 3 until false\n"
    "      else error end\n"
    "    end";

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

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfUnionTypeAlias)
{
  const char* src =
    "class val Foo\n"
    "  fun val get(): I64 => 42\n"

    "class val Bar\n"
    "  fun val get(): I64 => 43\n"

    "type Either is (Foo | Bar)\n"
    "type \\c_api\\ Exported is Either\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "only type aliases for a single concrete type can be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfUnionUnderViewpoint)
{
  const char* src =
    "class val Foo\n"
    "  fun val get(): I64 => 42\n"

    "class val Bar\n"
    "  fun val get(): I64 => 43\n"

    "type \\c_api\\ Either is val->(Foo | Bar)\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "only type aliases for a single concrete type can be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfUnionTypeAliasUnderViewpoint)
{
  const char* src =
    "class val Foo\n"
    "  fun val get(): I64 => 42\n"

    "class val Bar\n"
    "  fun val get(): I64 => 43\n"

    "type Either is (Foo | Bar)\n"
    "type \\c_api\\ Exported is val->Either\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "only type aliases for a single concrete type can be exported");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfNumberUnderViewpoint)
{
  const char* src =
    "type \\c_api\\ Count is val->U8\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "can't be for a number or Bool");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfTraitUnderViewpoint)
{
  const char* src =
    "trait val Foo\n"
    "  fun val get(): I64\n"

    "type \\c_api\\ Exported is val->Foo\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "must refer to a class, primitive, struct, or actor, not a trait");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfTypeUnderTagViewpoint)
{
  const char* src =
    "class val Foo\n"
    "  fun val get(): I64 => 42\n"

    "type \\c_api\\ Exported is tag->Foo\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a tag can't be a viewpoint, because nothing can be read through it");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfTraitTypeAlias)
{
  const char* src =
    "trait val Foo\n"
    "  fun val get(): I64\n"

    "type Middle is Foo\n"
    "type \\c_api\\ Exported is Middle\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "must refer to a class, primitive, struct, or actor, not a trait");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfInterfaceTypeAlias)
{
  const char* src =
    "interface val Foo\n"
    "  fun val get(): I64\n"

    "type Middle is Foo\n"
    "type \\c_api\\ Exported is Middle\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "must refer to a class, primitive, struct, or actor, not an interface");
}

TEST_F(BadPonyTest, ExportAnnotationOnNumberTypeAlias)
{
  const char* src =
    "type \\c_api\\ Exported is F64\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "can't be for a number or Bool");
}

TEST_F(BadPonyTest, ExportAnnotationOnAliasOfBoolTypeAlias)
{
  const char* src =
    "type Middle is Bool\n"
    "type \\c_api\\ Exported is Middle\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "can't be for a number or Bool");
}

TEST_F(BadPonyTest, ExportAnnotationOnlyTupleBehindAlias)
{
  const char* src =
    "type Pair is (U8, U8)\n"

    "primitive \\c_api\\ Exported\n"
    "  fun eq(that: Pair): Bool => true\n"
    "  fun ne(that: Pair): Bool => true\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "exported type 'Exported' has no exportable methods");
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

TEST_F(BadPonyTest, EqOfPatternInMainRuntimeOverrideDefaults)
{
  // A match runs the eq method of a value in a pattern, so what that calls has
  // to be on a primitive.
  const char* bodies[] = {
    "match P | P => None end",
    "match (U8(1), P) | (1, P) => None end",
    "match D | D => None end"};

  for(const char* body : bodies)
  {
    std::string src = std::string(
      "class C\n"
      "  new create() => None\n"
      "  fun eq(that: C box): Bool => true\n"
      "primitive D\n"
      "  fun eq(that: D, b: Bool = C == C): Bool => b\n"
      "primitive P\n"
      "  fun eq(that: P): Bool => C == C\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
      "    ") + body + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {
      "the runtime_override_defaults method of the Main actor can only call "
        "functions on primitives", NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }

  const char* accepted =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    match U8(1)\n"
    "    | 0 => None\n"
    "    | U8(3) => None\n"
    "    end\n";
  TearDown();
  SetUp();
  DO(test_compile(accepted, "verify"));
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

// Each `target` is a field that can't be written in the function. `advice` says
// whether the error suggests a ref function. If it does, the write has to
// compile in one. If it doesn't, the write has to fail in one too.
TEST_F(BadPonyTest, WriteFieldAdviceIsTrue)
{
  struct
  {
    const char* cap;
    const char* target;
    bool advice;
  } cases[] = {
    {"box", "n", true},
    {"val", "n", true},
    {"box", "b_ref.x", true},
    {"val", "b_ref.x", true},
    {"box", "b_embed.x", true},
    {"box", "h_ref.b_ref.x", true},
    {"val", "h_ref.b_ref.x", true},
    {"box", "(this.b_ref).x", true},
    {"box", "a_ref.x", true},
    {"val", "a_ref.x", true},
    {"box", "a_val.x", false},
    {"box", "b_val.x", false},
    {"val", "b_val.x", false},
    {"box", "b_box.x", false},
    {"box", "h_val.b_ref.x", false},
    {"val", "h_val.b_ref.x", false},
    {"box", "h_ref.b_val.x", false},
    // A field can't be written through a type parameter.
    {"box", "item.x", false},
    {"val", "item.x", false}
  };

  for(auto& test : cases)
  {
    std::string prefix =
      "class B\n"
      "  var x: U8 = 0\n"
      "  new create() => None\n"
      "class H\n"
      "  var b_ref: B ref = B\n"
      "  var b_val: B val = recover val B end\n"
      "  new create() => None\n"
      "type ARef is B ref\n"
      "type AVal is B val\n"
      "class T[A: B ref]\n"
      "  var n: U8 = 0\n"
      "  var a_ref: ARef = B\n"
      "  var a_val: AVal = recover val B end\n"
      "  var b_ref: B ref = B\n"
      "  var b_val: B val = recover val B end\n"
      "  var b_box: B box = B\n"
      "  embed b_embed: B = B\n"
      "  var h_ref: H ref = H\n"
      "  var h_val: H val = recover val H end\n"
      "  var item: A\n"
      "  new create(a: A) => item = a\n"
      "  fun ";
    std::string body = std::string(" f() => ") + test.target + " = 1\n";
    SCOPED_TRACE(std::string(test.cap) + body);

    std::string src = prefix + test.cap + body;
    std::string advice = std::string("cannot write to a field in a ") +
      test.cap + " function. If you are trying to change state in a function "
      "use fun ref";
    const char* immutable = "left side is immutable";
    const char* errs[] = {test.advice ? advice.c_str() : immutable, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));

    // Reset the compiler state between programs.
    TearDown();
    SetUp();

    src = prefix + "ref" + body;

    if(test.advice)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* ref_errs[] = {immutable, NULL};
      DO(test_expected_errors(src.c_str(), "expr", ref_errs));
    }

    TearDown();
    SetUp();
  }
}

// A ref function can write to a field of a trn or iso, but not every value.
TEST_F(BadPonyTest, WriteFieldAdviceDependsOnTheValue)
{
  struct
  {
    const char* cap;
    const char* write;
    bool advice;
  } cases[] = {
    {"box", "b_trn.r = r_val", true},
    {"box", "b_trn.t = r_ref", true},
    {"box", "b_trn.r = r_ref", false},
    {"val", "b_iso.v = r_val", true},
    {"val", "b_iso.r = r_ref", false},
    {"box", "b_ref.r = r_ref", true},
    {"box", "g_trn.a = iftype A <: R tag then r_ref else None end", true},
    {"box", "g_trn.a = iftype A <: R ref then r_ref else None end", false},
    {"box", "b_trn.m = iftype A <: U8 then r_ref else r_tag end", false}
  };

  for(auto& test : cases)
  {
    std::string prefix =
      "class R\n"
      "  new create() => None\n"
      "class B\n"
      "  var r: (R ref | R val) = R\n"
      "  var t: R tag = R\n"
      "  var v: R val = recover val R end\n"
      "  var m: (R tag | String ref) = R\n"
      "  new create() => None\n"
      "class G[A: Any #any]\n"
      "  var a: (A | None) = None\n"
      "  new create() => None\n"
      "class T[A: Any #any]\n"
      "  var g_trn: G[A] trn = recover trn G[A] end\n"
      "  var b_ref: B ref = B\n"
      "  var b_trn: B trn = recover trn B end\n"
      "  var b_iso: B iso = recover iso B end\n"
      "  fun ";
    std::string body =
      std::string(" f(r_ref: R ref, r_val: R val, r_tag: R tag) => ") +
      test.write + "\n";
    SCOPED_TRACE(std::string(test.cap) + body);

    std::string src = prefix + test.cap + body;
    std::string error = std::string("cannot write to a field in a ") +
      test.cap + " function";

    if(test.advice)
      error += ". If you are trying to change state in a function use fun ref";

    const char* errs[] = {error.c_str(), NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    EXPECT_STREQ(error.c_str(), errors_get_first(opt.check.errors)->msg);

    // Reset the compiler state between programs.
    TearDown();
    SetUp();

    src = prefix + "ref" + body;

    if(test.advice)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      const char* ref_errs[] =
        {"not safe to write right side to left side", NULL};
      DO(test_expected_errors(src.c_str(), "expr", ref_errs));
    }

    TearDown();
    SetUp();
  }
}

TEST_F(BadPonyTest, WriteFieldInFinalDoesNotSuggestRef)
{
  const char* src =
    "actor A\n"
    "  var n: U8 = 0\n"
    "  fun _final() =>\n"
    "    n = 1";

  TEST_ERRORS_1(src,
    "cannot write to a field in a box function, and a _final method must be "
    "box");
}

TEST_F(BadPonyTest, WriteValFieldInFinalIsNotAboutFinal)
{
  const char* src =
    "class B\n"
    "  var x: U8 = 0\n"
    "  new create() => None\n"
    "actor A\n"
    "  var b: B val = recover val B end\n"
    "  fun _final() =>\n"
    "    b.x = 1";

  TEST_ERRORS_1(src, "left side is immutable");
}

// A tag function can't read most fields, but it gets as far as the write for a
// field with a union type.
TEST_F(BadPonyTest, WriteUnionFieldInTagFunction)
{
  const char* src =
    "class A\n"
    "  var u: (U8 | None) = None\n"
    "  fun tag f() =>\n"
    "    u = None";

  TEST_ERRORS_1(src,
    "cannot write to a field in a tag function. If you are trying to change "
    "state in a function use fun ref");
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

TEST_F(BadPonyTest, ReturnParamOfUnconsumableIntersection)
{
  // From issue #6848. A value of an ephemeral type can't be consumed again.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Other iso^ & M iso^)): M ref => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnParamOfUnconsumableIntersectionFromLambda)
{
  // A variant of issue #6848.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: (Other iso^ & M iso^)): M ref => x}";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnParamOfUnconsumableThreeMemberIntersection)
{
  // A variant of issue #6848.
  const char* src =
    "trait Q\n"
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Q iso^ & M iso^ & Other iso^)): M val => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "illegal type for parameter");
}

TEST_F(BadPonyTest, ReturnParamOfUnconsumableIntersectionAsAnotherType)
{
  // A variant of issue #6848. The unconsumed parameter type isn't a subtype
  // of `Q iso`, so the expr pass reports the mismatch and verify doesn't run.
  const char* src =
    "trait Q\n"
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Other iso^ & M iso^)): Q iso => x\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(BadPonyTest, ExplicitReturnParamOfUnconsumableIntersection)
{
  // A variant of issue #6848.
  const char* src =
    "trait Other\n"
    "trait M\n"

    "primitive P\n"
    "  fun g(x: (Other iso^ & M iso^), y: M ref, b: Bool): M ref =>\n"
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

TEST_F(BadPonyTest, ReturnValuePartWithNarrowedParamThatCantBeConsumed)
{
  // As above, with the parameter in part of the returned value.
  const char* src =
    "primitive P\n"
    "  fun g[A: Any #any](x: A^): (A^, None) =>\n"
    "    iftype A <: Any iso then\n"
    "      return (x, None)\n"
    "    end\n"
    "    (x, None)\n"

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

  TEST_ERRORS_3(src, ISECT_CAPS_ERROR("Other val", "M ref"),
    "returned value isn't the return type", "this pattern can never match");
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

  TEST_ERRORS_1(src, ISECT_CAPS_ERROR("TQ ref", "TM val"));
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

  TEST_ERRORS_2(src, ISECT_CAPS_ERROR("TQ ref", "TM val"),
    "argument not assignable to parameter");
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberTypeArgIsRejected)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "trait TO\n"
    "trait TM\n"
    "class C is (TQ & TO & TM)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Array[(TQ ref & TO ref & TM val)] =\n"
    "      Array[(TQ ref & TO ref & TM val)]\n"
    "    a.push(recover C end)\n";

  TEST_ERRORS_2(src, ISECT_CAPS_ERROR("TQ ref", "TM val"),
    ISECT_CAPS_ERROR("TQ ref", "TM val"));
}

TEST_F(BadPonyTest, IncompatibleThirdIsectMemberLambdaParamIsRejected)
{
  // From issue #6880.
  const char* src =
    "trait TQ\n"
    "trait TO\n"
    "trait TM\n"
    "class C is (TQ & TO & TM)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(a: (TQ ref & TO ref & TM val)) => None}\n"
    "    f(recover C end)\n";

  TEST_ERRORS_1(src, ISECT_CAPS_ERROR("TQ ref", "TM val"));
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

  TEST_ERRORS_2(src, ISECT_CAPS_ERROR("TQ ref", "TM val"),
    "this pattern can never match");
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

  TEST_ERRORS_2(src, ISECT_CAPS_ERROR("TO box", "TQ ref"),
    "this pattern can never match");
}

TEST_F(BadPonyTest, NosupertypeIsectTypeArgPatternRejected)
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

  TEST_ERRORS_1(src, ISECT_KIND_ERROR("N1 ref", "a class"));
}

TEST_F(BadPonyTest, RecursiveAliasInIntersectionPatternRejected)
{
  const char* src =
    "type J is (None | Array[J])\n"
    "interface Empty\n"
    "class Box[T]\n"

    "primitive P\n"
    "  fun apply[X](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(J & Empty)] => None\n"
    "    end\n";

  TEST_ERRORS_1(src,
    ISECT_KIND_ERROR("(None val | Array[J] ref)", "a union type"));
}

TEST_F(BadPonyTest, IsectTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait T2\n"

    "primitive P\n"
    "  fun test[X: Empty #any](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(T1 & T2)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[(T1 & T2)](Box[(T1 & T2)])\n";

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

TEST_F(BadPonyTest, NestedCompoundTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait T2\n"
    "trait T3\n"

    "primitive P\n"
    "  fun test[X: Empty #any](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[((T1 & T2) | (T2 & T3))] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[(T1 & T2)](Box[(T1 & T2)])\n";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, IsectOfArrowsTypeArgPatternCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait T2\n"

    "primitive P\n"
    "  fun test[X: Empty #any](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(this->T1 ref & this->T2 ref)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[(T1 & T2)](Box[(T1 & T2)])\n";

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

TEST_F(BadPonyTest, TypeParamPatternAgainstIsectCanMatch)
{
  const char* src =
    "interface Empty\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait T2\n"

    "primitive P\n"
    "  fun test[X: Empty #any](b: Box[(T1 & T2)]) =>\n"
    "    match b\n"
    "    | let x: Box[X] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[(T1 & T2)](Box[(T1 & T2)])\n";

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

TEST_F(BadPonyTest, IsectWithOneMemberInsideConstraintTypeArgPatternCanMatch)
{
  const char* src =
    "interface HasM\n"
    "  fun m(): U32\n"
    "class Box[T]\n"
    "trait T1\n"
    "trait T2\n"
    "  fun m(): U32\n"

    "primitive P\n"
    "  fun test[X: HasM](b: Box[X]) =>\n"
    "    match b\n"
    "    | let x: Box[(T1 & T2)] => None\n"
    "    end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.test[(T1 & T2)](Box[(T1 & T2)])\n";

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

  TEST_ERRORS_2(src, ISECT_CAPS_ERROR("TQ ref", "TM val"),
    "this pattern can never match");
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
    "    let ab: (HasM & Named) = A\n"
    "    ab.m()\n"
    "\n"
    "interface Named\n"
    "  fun name(): None\n"
    "\n"
    "trait HasM\n"
    "  fun m(x: U8 = \"str\"): None\n"
    "\n"
    "class A is (HasM & Named)\n"
    "  fun m(x: U8 = 0): None => None\n"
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

TEST_F(BadPonyTest, GenericCallOnIntersectionThatNoMemberTakes)
{
  // No member's method can take the type argument.
  const char* src =
    "interface val Make\n"
    "  new val create()\n"

    "class val Made is Make\n"
    "  new val create() => None\n"

    "interface A\n"
    "  fun ref f[T: Make val]()\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun ref f[T: Made]()\n"
    "  fun box two()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: (A & B)) => x.f[Make val]()";

  TEST_ERRORS_2(src,
    "a constructable constraint can only be fulfilled by a concrete type "
    "argument",
    "type argument is outside its constraint");
}

TEST_F(BadPonyTest, GenericCallOnUnionWithDifferentDefaults)
{
  // The second type argument is Made for A's method and Make for C's. One call
  // can't have both.
  const char* src =
    "interface val Make\n"
    "  new val create()\n"

    "class val Made is Make\n"
    "  new val create() => None\n"

    "interface A\n"
    "  fun ref f[T: Any val, U: Make val = Made](): U32\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun box two()\n"

    "interface C[Z: Any val]\n"
    "  fun ref f[T: Any val, U: Z = Z](): (U32 | None)\n"
    "  fun box three()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: ((A & B) | C[Make val])) => x.f[Made]()";

  TEST_ERRORS_1(src,
    "the 'f' methods of ((A ref & B ref) | C[Make val] ref) need different "
    "type arguments: Make val and Made val");
}

TEST_F(BadPonyTest, GenericCallOnIntersectionThatStartsWithBareMethod)
{
  // B's method can take the type argument, but no object can have A's too.
  const char* src =
    "interface val Make\n"
    "  new val create()\n"

    "class val Made is Make\n"
    "  new val create() => None\n"

    "interface A\n"
    "  fun @f[T: Made](x: (U32 | None)): (U32 | None)\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun box f[T: String](x: U32): U32\n"
    "  fun box two()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: (A & B)) => x.f[String](7)";

  TEST_ERRORS_1(src, "can't use 'f' of");
}

TEST_F(BadPonyTest, GenericCallOnIntersectionThatStartsWithOrdinaryMethod)
{
  // B's method could take the type argument, but no object can have A's too.
  const char* src =
    "interface val Make\n"
    "  new val create()\n"

    "class val Made is Make\n"
    "  new val create() => None\n"

    "interface A\n"
    "  fun box f[T: Made](x: (U32 | None)): (U32 | None)\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun @f[T: String](x: U32): U32\n"
    "  fun box two()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: (A & B)) => x.f[String](7)";

  TEST_ERRORS_1(src, "can't use 'f' of");
}

TEST_F(BadPonyTest, CallOnUnionReturnsWhatEachMemberDoes)
{
  // Neither A's method nor B's returns what C's does, so the call returns a
  // union.
  const char* src =
    "interface A\n"
    "  fun ref f(): U32\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun ref f(): (U32 | None)\n"
    "  fun box two()\n"

    "interface C\n"
    "  fun ref f(): String\n"
    "  fun box three()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: ((A & B) | C)): (U32 | String) =>\n"
    "    x.f()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CallOnUnionUsesNoMethodThatReceiverCannotCall)
{
  // The receiver can't call B's method, so the call can't return its result.
  const char* src =
    "interface A\n"
    "  fun box f(): (U32 | None)\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun ref f(): (U32 | String)\n"
    "  fun box two()\n"

    "interface C\n"
    "  fun box f(): String\n"
    "  fun box three()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: ((A box & B box) | C box)): (U32 | None | String) =>\n"
    "    x.f()";

  TEST_COMPILE(src);

  std::string narrow(src);
  narrow.replace(narrow.find("(U32 | None | String)"), 21, "(U32 | String)");
  TearDown();
  SetUp();

  TEST_ERRORS_1(narrow.c_str(), "function body isn't the result type");
}

TEST_F(BadPonyTest, GenericCallOnIntersectionOfOtherPackageUsesNoPrivateMethod)
{
  const char* other =
    "interface val Make\n"
    "  new val create()\n"

    "interface A\n"
    "  fun ref _f[T: Make val](): (U32 | None)\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun ref _f[T: Any val](): U32\n"
    "  fun box two()\n";

  const char* src =
    "use \"other\"\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: (A & B)) => x._f[Make val]()";

  add_module("other", other);
  TEST_ERRORS_1(src, "couldn't find '_f'");
}

TEST_F(BadPonyTest, GenericCallOnIntersectionWithUnionMemberThatNeedsConcrete)
{
  // The object can be an A, and A's method needs a concrete type argument. B's
  // takes the same types and doesn't need a concrete one.
  const char* src =
    "interface val Make\n"
    "  new val create()\n"

    "class val Made is Make\n"
    "  new val create() => None\n"

    "interface A\n"
    "  fun f[T: Make val](): U32\n"
    "  fun one()\n"

    "interface B\n"
    "  fun f[T: (Make val | Made val)](): (U32 | None)\n"
    "  fun two()\n"

    "interface C\n"
    "  fun three()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call[X: ((A val | B val) & C val)](x: X) => x.f[Make val]()";

  TEST_ERRORS_1(src, "a constructable constraint can only be fulfilled by a "
    "concrete type argument");
}

TEST_F(BadPonyTest, CallOnUnionInfersTypeArgsForEachMethod)
{
  // Each method infers U32 from the argument.
  const char* src =
    "interface A\n"
    "  fun ref f[T: Any val](x: (T | None)): (U32 | None)\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun ref f[T: Any val](x: T): U32\n"
    "  fun box two()\n"

    "interface C\n"
    "  fun ref f[T: Any val](x: T): U32\n"
    "  fun box three()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: ((A & B) | C)): (U32 | None) =>\n"
    "    x.f(U32(1))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, CallOnUnionReturnsTheTypesOfAllMembers)
{
  const char* src =
    "interface A\n"
    "  fun ref f(): U32\n"
    "  fun box one()\n"

    "interface B\n"
    "  fun ref f(): String\n"
    "  fun box two()\n"

    "interface C\n"
    "  fun ref f(): (U32 | String)\n"
    "  fun box three()\n"

    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: (A | B | C)): (U32 | String) => x.f()\n"
    "  fun less(x: (A | B | C)): U32 => x.f()";

  TEST_ERRORS_1(src,
    "function body isn't the result type");
}

TEST_F(BadPonyTest, CallOnUnionChecksDefaultArgOfMethodBehindSpecialization)
{
  // The object runs the specialization and its default argument. The call still
  // checks the default argument of the method without a guard. The error in
  // that one is the only error, although A's method can't take the type
  // argument. Main comes first, so that the call checks the default argument
  // before the compiler gets to B.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun call(x: ((A & B[U8]) | C)) => x.f[Make val]()\n"

    "interface val Make\n"
    "  new val create()\n"

    "interface A\n"
    "  fun ref f[T: Make val](x: (U32 | None) = 1): (U32 | None)\n"
    "  fun box one()\n"

    "interface B[X: Any val]\n"
    "  fun ref f[T: Any val](x: U32 = 1): U32 iftype X <: U8\n"
    "  fun ref f[T: Any val](x: U32 = \"\"): (U32 | None)\n"
    "  fun box two()\n"

    "interface C\n"
    "  fun ref f[T: Any val](x: (U32 | None) = 1): U32\n"
    "  fun box three()\n";

  TEST_ERRORS_1(src,
    "default argument is not a subtype of the parameter type");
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
    "use @foo[None](...)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    g()\n"

    "  be f() => None\n"

    "  fun g() =>\n"
    "    @foo(addressof this.f)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfThisViewDoesNotFitFixedReceiver)
{
  const struct
  {
    const char* param;
    const char* seen;
    const char* entity;
  } cases[] =
  {
    {"C box", "C box",
      "class C\n  fun m() => None\n  fun go() => @fix(addressof this.m)\n"},
    {"C box", "C box",
      "actor C\n  fun m() => None\n  fun go() => @fix(addressof this.m)\n"},
    {"C box", "C box",
      "struct C\n  fun m() => None\n  fun go() => @fix(addressof this.m)\n"},
    {"D box", "D box",
      "class C\n  let d: D = D\n  fun go() => @fix(addressof d.m)\n"},
    {"D tag", "D tag",
      "class C\n  let d: D iso = recover iso D end\n"
      "  fun go() => @fix(addressof d.t)\n"},
    {"D box", "D box",
      "class C\n  let d: D = D\n"
      "  fun go() => {()(e: D box = d) => @fix(addressof e.m)}()\n"},
    {"C box", "C box",
      "trait C\n  fun m() => None\nclass K is C\n"
      "  fun go() =>\n    let k: this->C ref = this\n"
      "    @fix(addressof k.m)\n"},
    {"D box", "D box",
      "class C\n  let d: D = D\n"
      "  fun go() =>\n"
      "    object\n      let e: D box = d\n"
      "      fun z() => @fix(addressof e.m)\n    end.z()\n"},
    {"C box, U8", "C box",
      "class C\n  fun m[X: Any val](x: X) => None\n"
      "  fun go() => @fix(addressof this.m[U8])\n"},
    {"A box", "A box",
      "actor A\n  be m() => None\n  fun go() => @fix(addressof this.m)\n"},
    {"P box", "P box",
      "primitive P\n  fun m() => None\n"
      "class C\n  let p: P box = P\n"
      "  fun _final() => @fix(addressof p.m)\n"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string("use @fix[None](f: @{(") + c.param +
      "): None})\n"
      "class D\n  fun m() => None\n  fun tag t() => None\n" + c.entity +
      "actor Main\n  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(src.c_str(), "ir",
      "argument not assignable to parameter",
      (std::string("assign it to a local of type ") + c.seen).c_str()));
  }
}

TEST_F(BadPonyTest, AddressOfThisViewInTheResultToo)
{
  const char* src =
    "use @fix[None](f: @{(C box): D box})\n"
    "class D\n"
    "class C\n"
    "  let d: D = D\n"
    "  fun m(): this->D => d\n"
    "  fun go() => @fix(addressof this.m)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_expected_error_with_frame(src, "ir",
    "argument not assignable to parameter",
    "assign it to a local of type C box"));
}

TEST_F(BadPonyTest, AddressOfThisViewNoteOnALambdaTypeWithThis)
{
  auto program = [](const std::string& body)
  {
    return "use @fix[None](f: @{({box(): C box} box): C box})\n"
      "class C\n"
      "class K\n"
      "  fun go(f: this->{box(): this->C ref} ref) =>\n" + body +
      "actor Main\n"
      "  new create(env: Env) => None";
  };

  DO(test_expected_error_with_frame(
    program("    @fix(addressof f.apply)\n").c_str(), "ir",
    "argument not assignable to parameter",
    "assign it to a local of type {box(): box->C ref} box and take"));

  // The type that the note gives.
  TearDown();
  SetUp();
  TEST_COMPILE(program("    let e: {box(): box->C ref} box = f\n"
    "    @fix(addressof e.apply)\n").c_str());
}

TEST_F(BadPonyTest, AddressOfThisViewNoteOnlyWhenALocalHelps)
{
  const char* cases[] =
  {
    // The parameter types differ too.
    "use @fix[None](f: @{(C box, U64): None})\n"
    "class C\n"
    "  fun m(x: U32) => None\n"
    "  fun go() => @fix(addressof this.m)\n",

    // The pointer fits through a `D val` local, but x can't be assigned to one.
    // The lambda has no fields, so its type is a primitive.
    "use @fix[None](f: @{(D val): None})\n"
    "class D\n"
    "  fun m() => None\n"
    "class C\n"
    "  fun go(): {val (this->D ref)} val =>\n"
    "    {val (x) => @fix(addressof x.m)}\n",

    // `this->` is in a type argument, which can't change.
    "use @fix[None](f: @{(H[C box] ref): None})\n"
    "class C\n"
    "class H[X: C #read]\n"
    "  fun m() => None\n"
    "class K\n"
    "  fun go(h: H[this->C ref] ref) => @fix(addressof h.m)\n",
    "use @fix[None](f: @{(H[C box] box): None})\n"
    "class C\n"
    "class H[X: C #read]\n"
    "  fun m() => None\n"
    "class K\n"
    "  fun go(h: this->H[this->C ref] ref) => @fix(addressof h.m)\n",

    // `this->` is only in the method's type argument, and then so is the
    // parameter's type.
    "use @fix[None](f: @{(H ref, C box): None})\n"
    "class C\n"
    "class H\n"
    "  fun m[X: C #read](x: X) => None\n"
    "class K\n"
    "  fun go(h: H) => @fix(addressof h.m[this->C ref])\n",

    "use @fix[None](f: @{(C box): None})\n"
    "class C\n"
    "class H\n"
    "  fun @m[X: C #read](x: X) => None\n"
    "class K\n"
    "  fun go(h: H) => @fix(addressof h.m[this->C ref])\n",

    // The result of a method, not its address.
    "use @fix[None](p: Pointer[D box])\n"
    "class D\n"
    "class C\n"
    "  fun p(): Pointer[this->D ref] => Pointer[this->D ref]\n"
    "  fun go() => @fix(this.p())\n",

    // The address of a field, not of a method.
    "use @fix[None](p: Pointer[D box])\n"
    "class D\n"
    "class C\n"
    "  var d: D = D\n"
    "  fun go() => @fix(addressof d)\n",

    // In a primitive, `this` is a val, but x can't be assigned to a `C val`.
    "use @fix[None](f: @{(C val): None})\n"
    "class C\n"
    "  fun m() => None\n"
    "primitive P\n"
    "  fun go(x: this->C ref) => @fix(addressof x.m)\n",

    // `this->` is in the method's type argument too.
    "use @fix[None](f: @{(C box, C box): None})\n"
    "class C\n"
    "  fun m[X: C #read](x: X) => None\n"
    "  fun go() => @fix(addressof this.m[this->C ref])\n",
  };

  for(const char* c : cases)
  {
    std::string src = std::string(c) +
      "actor Main\n  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    const char* errs[] = {"argument not assignable to parameter", NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->frame)
      EXPECT_EQ((const char*)NULL, strstr(e->msg, "assign it to a local"));
  }
}

TEST_F(BadPonyTest, AddressOfThisViewFits)
{
  const char* cases[] =
  {
    "class C\n"
    "  let d: D = D\n"
    "  fun m() => None\n"
    "  fun fixed_type() =>\n"
    "    let e: D box = d\n"
    "    @fix(addressof e.m)\n"
    "  fun variadic() => @sink(addressof this.m, addressof d.m)\n"
    "  fun ref ref_method() => @fix_ref(addressof d.m)\n",

    "class H\n"
    "  fun put[X: Any #any*](x: X!) => None\n"
    "  fun @bput[X: Any #any*](x: X!) => None\n"
    "primitive C\n"
    "  fun m() => None\n"
    "  fun param(x: this->D ref) => @sink(addressof x.m)\n"
    "  fun val_param(x: val->D ref) => @fix_val(addressof x.m)\n"
    "  fun type_arg(h: H val) => @sink(addressof h.put[this->D iso^])\n"
    "  fun bare_arg(h: H val) => @sink(addressof h.bput[this->D iso^])\n"
    "  fun self() => @sink(addressof this.m)\n",

    // A bare function's type argument holds the enclosing `this->`.
    "class H\n"
    "  fun @b[X: Any #any](x: X) => None\n"
    "class C\n"
    "  fun go(h: H) => @sink(addressof h.b[this->D ref])\n",
  };

  for(const char* c : cases)
  {
    std::string src = std::string(
      "use @fix[None](f: @{(D box): None})\n"
      "use @fix_ref[None](f: @{(D ref): None})\n"
      "use @fix_val[None](f: @{(D val): None})\n"
      "use @sink[None](...)\n"
      "class D\n"
      "  fun m() => None\n"
      "  fun tag t() => None\n") + c +
      "actor Main\n  new create(env: Env) => None\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(BadPonyTest, AddressOfGenericMethodFitsItsTypeArguments)
{
  const char* src =
    "use @fix[None](f: @{(Box[U8] box, U8, U16): (U8, U16)})\n"
    "use @fix_bare[None](f: @{(U8): U8})\n"
    "class Box[A: Any val]\n"
    "  fun pair[B: Any val](a: A, b: B): (A, B) => (a, b)\n"
    "  fun dflt[B: Any val = U16](a: A, b: B): (A, B) => (a, b)\n"
    "  fun @bare[B: Any val](b: B): B => b\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box[U8] box = Box[U8]\n"
    "    @fix(addressof b.pair[U16])\n"
    "    @fix(addressof b.dflt)\n"
    "    @fix_bare(addressof b.bare[U8])\n"
    "    @fix_bare(addressof Box[U16].bare[U8])";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfSignatureThatNeedsIftypeNarrowing)
{
  // Each `addressof` is where an `iftype` or a guard narrows a type parameter
  // of its type. Some of the types are valid only with the narrowing.
  const char* src =
    "use @sink[None](...)\n"
    "trait val T[X: T[X] val]\n"
    "trait val Foo[Y: Any val]\n"
    "primitive N is (T[N] & Foo[U8])\n"
    "class NeedsFooU8[X: Foo[U8] val]\n"
    "  new create() => None\n"
    "  fun m() => None\n"
    "class val Bare[X: Foo[U8] val]\n"
    "  new val create() => None\n"
    "  fun @m(x: X): X => x\n"
    "class NeedsT[X: T[X] val]\n"
    "  new create() => None\n"
    "  fun m() => None\n"
    "class NeedsFoo[X: Foo[Y] val, Y: Any val]\n"
    "  new create() => None\n"
    "  fun m() => None\n"
    "class Plain[X: Any val]\n"
    "  new create() => None\n"
    "  fun m() => None\n"
    "class FBounded[A: T[A] val]\n"
    "  fun m() => None\n"
    "  fun go() => iftype A <: N then @sink(addressof this.m) end\n"
    "class Guard[A: Any val]\n"
    "  fun go() => None\n"
    "  fun go() iftype A <: Foo[U8] val => @sink(addressof NeedsFooU8[A].m)\n"
    "trait Cell[X: Any #read]\n"
    "class CellOf[X: Any #read] is Cell[X]\n"
    "class NeedsCell[X: Cell[Y] ref, Y: Any #read]\n"
    "  new create() => None\n"
    "  fun m() => None\n"
    "class Holds[X: Any ref]\n"
    "  new create() => None\n"
    "  fun m() => None\n"
    "class ThisInNarrowing[A: Any ref]\n"
    "  fun entity_param() =>\n"
    "    iftype A <: Cell[this->Plain[U8] ref] ref then\n"
    "      let n: NeedsCell[A, this->Plain[U8] ref] =\n"
    "        NeedsCell[A, this->Plain[U8] ref]\n"
    "      @sink(addressof n.m)\n"
    "    end\n"
    "  fun only_in_narrowing() =>\n"
    "    iftype A <: Cell[this->Plain[U8] ref] ref then\n"
    "      @sink(addressof Holds[A].m)\n"
    "    end\n"
    "  fun method_param[B: Any ref]() =>\n"
    "    iftype B <: Cell[this->Plain[U8] ref] ref then\n"
    "      let n: NeedsCell[B, this->Plain[U8] ref] =\n"
    "        NeedsCell[B, this->Plain[U8] ref]\n"
    "      @sink(addressof n.m)\n"
    "    end\n"
    "class BoxView[A: Any val]\n"
    "  let d: Plain[A] = Plain[A]\n"
    "  fun go() => iftype A <: U8 then @sink(addressof d.m) end\n"
    "primitive P\n"
    "  fun one[A: Any val]() =>\n"
    "    iftype A <: Foo[U8] val then @sink(addressof NeedsFooU8[A].m) end\n"
    "  fun bare[A: Any val]() =>\n"
    "    iftype A <: Foo[U8] val then @sink(addressof Bare[A].m) end\n"
    "  fun f_bounded[A: Any val]() =>\n"
    "    iftype A <: T[A] val then @sink(addressof NeedsT[A].m) end\n"
    "  fun other_used[B: Any val, A: Any val]() =>\n"
    "    iftype A <: Foo[B] val then @sink(addressof NeedsFoo[A, B].m) end\n"
    "  fun other_unused[B: Any val, A: Any val]() =>\n"
    "    iftype A <: Foo[B] val then @sink(addressof Plain[A].m) end\n"
    "  fun nested[A: Any val]() =>\n"
    "    iftype A <: Foo[U8] val then\n"
    "      iftype A <: T[A] val then @sink(addressof NeedsT[A].m) end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    FBounded[N].go()\n"
    "    Guard[N].go()\n"
    "    BoxView[U8].go()\n"
    "    ThisInNarrowing[CellOf[Plain[U8] box]].entity_param()\n"
    "    ThisInNarrowing[CellOf[Plain[U8] box]].only_in_narrowing()\n"
    "    ThisInNarrowing[CellOf[Plain[U8] box]]\n"
    "      .method_param[CellOf[Plain[U8] box]]()\n"
    "    P.one[N]()\n"
    "    P.bare[N]()\n"
    "    P.f_bounded[N]()\n"
    "    P.other_used[U8, N]()\n"
    "    P.other_unused[U8, N]()\n"
    "    P.nested[N]()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodReturningThisArrowOnThisInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "  fun box reg() =>\n"
    "    @sink(addressof this.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    c.reg()\n"
    "    cv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodTakingThisArrowOnThisInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun box take(s: this->String ref) => None\n"
    "  fun box reg() =>\n"
    "    @sink(addressof this.take)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    c.reg()\n"
    "    cv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodReturningThisArrowOnFieldInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class D\n"
    "  let i: C = C\n"
    "  fun box reg() =>\n"
    "    @sink(addressof i.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D ref = D\n"
    "    let dv: D val = recover val D end\n"
    "    d.reg()\n"
    "    dv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodTakingThisArrowOnFieldInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun box take(s: this->String ref) => None\n"
    "class D\n"
    "  let i: C = C\n"
    "  fun box reg() =>\n"
    "    @sink(addressof i.take)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let d: D ref = D\n"
    "    let dv: D val = recover val D end\n"
    "    d.reg()\n"
    "    dv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodReturningGenericThisArrowOnThisInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class G[A: Any #read]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun box get(): this->A => a\n"
    "  fun box reg() =>\n"
    "    @sink(addressof this.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[String ref](String).reg()\n"
    "    let gv: G[String val] val = recover val G[String val](\"a\") end\n"
    "    gv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodReturningThisArrowTypeArgInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class Holder[A: Any #read]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun ref get(): A => a\n"
    "class C\n"
    "  fun box reg(r: Holder[this->String ref] ref) =>\n"
    "    @sink(addressof r.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    c.reg(Holder[String ref](String))\n"
    "    cv.reg(Holder[String val](\"a\"))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodReturningThisArrowOnViewedParamInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "  fun box reg(x: this->C ref) =>\n"
    "    @sink(addressof x.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    c.reg(c)\n"
    "    cv.reg(cv)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodTakingGenericThisArrowOnThisInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class G[A: Any #read]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun box take(a': this->A) => None\n"
    "  fun box reg() =>\n"
    "    @sink(addressof this.take)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    G[String ref](String).reg()\n"
    "    let gv: G[String val] val = recover val G[String val](\"a\") end\n"
    "    gv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodTakingThisArrowTypeArgInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class Holder[A: Any #read]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun ref set(a': A) => None\n"
    "class C\n"
    "  fun box reg(r: Holder[this->String ref] ref) =>\n"
    "    @sink(addressof r.set)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    c.reg(Holder[String ref](String))\n"
    "    cv.reg(Holder[String val](\"a\"))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodOnThisArrowConstrainedReceiverInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class Holder[A: Any #read]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun ref get(): A => a\n"
    "class C\n"
    "  fun box reg[B: Holder[this->String ref] ref](r: B) =>\n"
    "    @sink(addressof r.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    c.reg[Holder[String ref] ref](Holder[String ref](String))\n"
    "    cv.reg[Holder[String val] ref](Holder[String val](\"a\"))";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodReturningThisArrowOnUnionFieldInBoxMethod)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class E\n"
    "  let s: String ref = String\n"
    "  fun box get(): this->String ref => s\n"
    "class U\n"
    "  let x: (C | E) = C\n"
    "  fun box reg() =>\n"
    "    @sink(addressof x.get)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: U ref = U\n"
    "    let uv: U val = recover val U end\n"
    "    u.reg()\n"
    "    uv.reg()";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfMethodOnUnionFieldInBoxMethod)
{
  // Each member of the field's type views through `this`.
  const char* src =
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

    "interface I\n"
    "  fun h()\n"

    "interface J\n"
    "  fun j()\n"

    "class X\n"
    "  fun h() => None\n"
    "  fun j() => None\n"

    "actor Main\n"
    "  var x: (I & J) = X\n"

    "  new create(env: Env) =>\n"
    "    g()\n"

    "  fun g() =>\n"
    "    @foo(addressof this.x.h)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfRefMethodThroughValReceiver)
{
  const char* src =
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(addressof fn[U32])\n"

    "  fun fn[A: Any val]() ? => error";

  TEST_ERRORS_1(src, "can't take the address of a partial method");
}

TEST_F(BadPonyTest, AddressOfMethodOnUnionWithAPartialMember)
{
  const char* src =
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
  // Inside the `iftype`, `A` is a `U8`, so the method that runs isn't partial.
  const char* src =
    "use @foo[None](...)\n"

    "class C[A]\n"
    "  fun f() ? => error\n"
    "  fun f() iftype A <: U8 => None\n"
    "  fun h() =>\n"
    "    iftype A <: U8 then @foo(addressof this.f) end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfPartialDefaultWhenMethodTypeArgsSelect)
{
  // The guard holds for the method type argument, so the method that runs isn't
  // partial.
  const char* src =
    "use @foo[None](...)\n"

    "class M\n"
    "  fun m[B: Any val]() ? => error\n"
    "  fun m[B: Any val]() iftype B <: U8 => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: M box = M\n"
    "    @foo(addressof m.m[U8])";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfPartialDefaultOfAnIftypeSpecialization)
{
  // `A` isn't known to be a `U8`, so the address is of the partial default.
  const char* src =
    "use @foo[None](...)\n"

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

  const char* err = "argument not assignable to parameter";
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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @reg[USize](obj: Any tag, ...)\n"

    "class C\n"
    "  var y: U8 = 0\n"
    "  let h: USize\n"
    "  new create() =>\n"
    "    h = @reg(this, addressof this.cb)\n"
    "  fun ref cb() => y = y + 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(BadPonyTest, AddressOfRefMethodWithRefResultThroughIsoReceiver)
{
  const char* src =
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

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
    "use @foo[None](...)\n"

    "class C\n"
    "  fun @cb() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = recover val C end\n"
    "    @foo(addressof c.cb)";

  TEST_COMPILE(src);
}

static const char* addressof_fun_eph_note =
  "calling it requires an ephemeral receiver, and a bare function parameter "
  "can't be ephemeral";

static const char* addressof_param_note =
  "a bare function parameter can't have this type";

static const char* addressof_generic_eph_note =
  "the receiver type, or an element of it, is iso^ or trn^ for some type "
  "arguments or enclosing receiver, and a bare function parameter can't have "
  "such a type";

#define TEST_ADDRESSOF_ERROR_AT_LINE(src, primary, note, expected_line) \
  do { \
    const char* errs[] = {primary, NULL}; \
    const char* frame[] = {note, NULL}; \
    const char** frames[] = {frame, NULL}; \
    DO(test_expected_error_frames(src, "expr", errs, frames)); \
    ASSERT_EQ(expected_line, errors_get_first(opt.check.errors)->line); \
  } while(0)

TEST_F(BadPonyTest, AddressOfFunTrnWithEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun trn take() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @sink(addressof (recover trn C end).take)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun trn' method",
    addressof_fun_eph_note, 6U);
}

TEST_F(BadPonyTest, AddressOfFunIsoWithEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun iso take() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof (consume c).take)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun iso' method",
    addressof_fun_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunIsoWithNonEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun iso take() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof c.take)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun iso' method",
    addressof_fun_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunIsoWithValReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun iso take() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = recover val C end\n"
    "    @sink(addressof c.take)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun iso' method",
    addressof_fun_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunTrnWithNonEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun trn take() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C trn = recover trn C end\n"
    "    @sink(addressof c.take)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun trn' method",
    addressof_fun_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunIsoInsideIftypeEphemeral)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun iso take() => None\n"
    "primitive P\n"
    "  fun g[A: C #any](x: A) =>\n"
    "    iftype A <: C iso^ then\n"
    "      @sink(addressof x.take)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun iso' method",
    addressof_fun_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunTrnOnUnionWithBoxMember)
{
  const char* src =
    "use @sink[None](...)\n"
    "class A\n"
    "  fun trn m() => None\n"
    "class B\n"
    "  fun box m() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (A trn | B box) = recover trn A end\n"
    "    @sink(addressof x.m)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun trn' method",
    addressof_fun_eph_note, 9U);
}

TEST_F(BadPonyTest, AddressOfQualifiedGenericFunIso)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun iso take[T]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof c.take[U8])";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "can't take the address of a 'fun iso' method",
    addressof_fun_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunBoxWithConsumedIsoReceiver)
{
  // A non-ephemeral FFI parameter type doesn't allow an ephemeral receiver.
  const char* src =
    "use @sink[None](cb: @{(C iso): None})\n"
    "class C\n"
    "  fun box read() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof (consume c).read)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C iso^",
    addressof_param_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunRefWithConsumedIsoReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  var y: U8 = 0\n"
    "  fun ref mutate() => y = y + 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof (consume c).mutate)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C iso^",
    addressof_param_note, 8U);
}

TEST_F(BadPonyTest, AddressOfFunRefWithRecoverTrnReceiver)
{
  const char* src =
    "use @register_any[None](...)\n"
    "class C\n"
    "  var s: (String trn | None) = None\n"
    "  fun ref set(s': String trn) => s = consume s'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @register_any(addressof (recover trn C end).set)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C trn^",
    addressof_param_note, 7U);
}

TEST_F(BadPonyTest, AddressOfFunTagWithConsumedIsoReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof (consume c).noop)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C iso^",
    addressof_param_note, 7U);
}

TEST_F(BadPonyTest, AddressOfQualifiedGenericMethodWithConsumedIsoReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop[T]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C iso = recover iso C end\n"
    "    @sink(addressof (consume c).noop[U8])";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C iso^",
    addressof_param_note, 7U);
}

TEST_F(BadPonyTest, AddressOfBehaviourWithConsumedIsoTraitReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "trait T\n"
    "  be go()\n"
    "primitive P\n"
    "  fun f(t: T iso) =>\n"
    "    @sink(addressof (consume t).go)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: T iso^",
    addressof_param_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithConsumedThisReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun box read() => None\n"
    "  fun iso bad() =>\n"
    "    @sink(addressof (consume this).read)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    (recover iso C end).bad()";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C iso^",
    addressof_param_note, 5U);
}

TEST_F(BadPonyTest, AddressOfMethodWithEphemeralFieldReadReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "class Holder\n"
    "  let c: C ref = C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @sink(addressof (recover iso Holder end).c.noop)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof: C iso^",
    addressof_param_note, 8U);
}

TEST_F(BadPonyTest, AddressOfMethodWithEphemeralTypeAliasReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "type EphC is C iso^\n"
    "primitive P\n"
    "  fun make(): EphC => recover iso C end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @sink(addressof P.make().noop)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 9U);
}

TEST_F(BadPonyTest, AddressOfMethodWithEphemeralUnionReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "class D\n"
    "  fun tag noop() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (C iso | D val) = recover iso C end\n"
    "    @sink(addressof (consume x).noop)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 9U);
}

TEST_F(BadPonyTest, AddressOfMethodWithEphemeralIsectReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "trait T1\n"
    "  fun tag m()\n"
    "trait T2\n"
    "  fun tag other()\n"
    "class C is (T1 & T2)\n"
    "  fun tag m() => None\n"
    "  fun tag other() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (T1 iso & T2 iso) = recover iso C end\n"
    "    @sink(addressof (consume x).m)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 12U);
}

TEST_F(BadPonyTest, AddressOfMethodWithIncompatibleIsectReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "trait T1\n"
    "  fun box m() => None\n"
    "trait T2\n"
    "  fun box n() => None\n"
    "class C is (T1 & T2)\n"
    "primitive P\n"
    "  fun make(): (T1 ref & T2 val) => recover C end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @sink(addressof P.make().m)";

  const char* errs[] = {
    ISECT_CAPS_ERROR("T1 ref", "T2 val"),
    "invalid receiver type for addressof:",
    NULL};
  const char* no_frame[] = {NULL};
  const char* frame[] = {addressof_param_note, NULL};
  const char** frames[] = {no_frame, frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
  ASSERT_EQ(11U, errors_get_first(opt.check.errors)->next->line);
}

TEST_F(BadPonyTest, AddressOfMethodWithConsumedIsoTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun box read() => None\n"
    "primitive P\n"
    "  fun g[A: C iso](c: A) =>\n"
    "    @sink(addressof (consume c).read)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithConsumedTrnTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun box read() => None\n"
    "primitive P\n"
    "  fun g[A: C trn](c: A) =>\n"
    "    @sink(addressof (consume c).read)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithConsumedSendTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[A: C #send](x: A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.g[C val](recover val C end)";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithConsumedAnyTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[A: C #any](x: A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithConsumedGenericUnionReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "class D\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[A: C #send](x: (A | D val)) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 8U);
}

TEST_F(BadPonyTest, AddressOfMethodWithRefArrowGenericEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[A: C #send](x: ref->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithIsoArrowGenericEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun take[A: C #send](x: iso->A): iso->A^ => consume x\n"
    "  fun g[A: C #send](x: iso->A) =>\n"
    "    @sink(addressof take[A](consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 7U);
}

TEST_F(BadPonyTest, AddressOfMethodWithTypeParamArrowGenericEphemeralReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[R: Con #read, A: C #send](x: R->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithClassThisArrowGenericEphemeralReceiver)
{
  // In a class's `fun box`, `this` can be `ref`, so `this->A^` can be `iso^`.
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "class G[A: C #send]\n"
    "  fun box f(x: this->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithGenericEphemeralAliasReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "type Eph[X] is X^\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun take[A: C #send](x: A): Eph[A] => consume x\n"
    "  fun g[A: C #send](x: A) =>\n"
    "    @sink(addressof take[A](consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_generic_eph_note, 8U);
}

TEST_F(BadPonyTest, AddressOfMethodWithClassThisArrowConcreteIsoReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "class G\n"
    "  fun box f(x: this->C iso) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithClassThisArrowIsoTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "class G[A: C iso]\n"
    "  fun box f(x: this->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithRefArrowIsoTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[A: C iso](x: ref->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 6U);
}

TEST_F(BadPonyTest, AddressOfMethodWithIsoArrowIsoTypeParamReceiver)
{
  const char* src =
    "use @sink[None](...)\n"
    "class C\n"
    "  fun tag noop() => None\n"
    "primitive P\n"
    "  fun g[A: C iso](x: iso->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ADDRESSOF_ERROR_AT_LINE(src,
    "invalid receiver type for addressof:",
    addressof_param_note, 6U);
}

#undef TEST_ADDRESSOF_ERROR_AT_LINE

TEST_F(BadPonyTest, AddressOfNonEphemeralAndNonUniqueReceiversCompile)
{
  const char* src =
    "use @register[None](cb: @{(C trn, String trn): None})\n"
    "use @sink[None](...)\n"

    "class C\n"
    "  var s: (String trn | None) = None\n"
    "  fun ref set(s': String trn) => s = consume s'\n"
    "  fun tag noop() => None\n"
    "  fun @cb() => None\n"

    "class ClassView[A: C #send]\n"
    "  fun box f(x: this->A) =>\n"
    "    @sink(addressof x.noop)\n"

    "primitive PrimConcreteView\n"
    "  fun box f_iso(x: this->C iso) =>\n"
    "    @sink(addressof x.noop)\n"
    "  fun box f_trn(x: this->C trn) =>\n"
    "    @sink(addressof x.noop)\n"

    "primitive PrimView[A: C #send]\n"
    "  fun box f(x: this->A) =>\n"
    "    @sink(addressof x.noop)\n"

    "primitive PrimIsoView[A: C iso]\n"
    "  fun box f(x: this->A) =>\n"
    "    @sink(addressof x.noop)\n"

    "primitive P\n"
    "  fun send_unconsumed[A: C #send](x: A) => @sink(addressof x.noop)\n"
    "  fun any_unconsumed[A: C #any](x: A) => @sink(addressof x.noop)\n"
    "  fun iso_unconsumed[A: C iso](x: A) => @sink(addressof x.noop)\n"
    "  fun trn_unconsumed[A: C trn](x: A) => @sink(addressof x.noop)\n"
    "  fun val_tp[A: C val](x: A) => @sink(addressof (consume x).noop)\n"
    "  fun read_tp[A: C #read](x: A) => @sink(addressof (consume x).noop)\n"
    "  fun share_tp[A: C #share](x: A) => @sink(addressof (consume x).noop)\n"
    "  fun alias_tp[A: C #alias](x: A) => @sink(addressof (consume x).noop)\n"
    "  fun box_arrow[A: C #send](x: box->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "  fun box_arrow_iso[A: C iso](x: box->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "  fun box_arrow_trn[A: C trn](x: box->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "  fun val_arrow[A: C #send](x: val->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "  fun val_arrow_iso[A: C iso](x: val->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"
    "  fun ref_arrow_read[A: C #read](x: ref->A) =>\n"
    "    @sink(addressof (consume x).noop)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ct: C trn = recover trn C end\n"
    "    @register(addressof ct.set)\n"
    "    let ci: C iso = recover iso C end\n"
    "    @sink(addressof ci.noop)\n"
    "    let cr: C ref = C\n"
    "    @sink(addressof (consume cr).noop)\n"
    "    let cv: C val = recover val C end\n"
    "    @sink(addressof (consume cv).noop)\n"
    "    @sink(addressof (recover iso C end).cb)\n"
    "    ClassView[C iso].f(recover iso C end)\n"
    "    ClassView[C val].f(recover val C end)\n"
    "    PrimConcreteView.f_iso(recover val C end)\n"
    "    PrimConcreteView.f_trn(recover val C end)\n"
    "    PrimView[C iso].f(recover val C end)\n"
    "    PrimView[C val].f(recover val C end)\n"
    "    PrimIsoView[C iso].f(recover val C end)\n"
    "    P.send_unconsumed[C iso](recover iso C end)\n"
    "    P.send_unconsumed[C val](recover val C end)\n"
    "    P.any_unconsumed[C trn](recover trn C end)\n"
    "    P.iso_unconsumed[C iso](recover iso C end)\n"
    "    P.trn_unconsumed[C trn](recover trn C end)\n"
    "    P.val_tp[C val](recover val C end)\n"
    "    P.read_tp[C ref](C)\n"
    "    P.share_tp[C val](recover val C end)\n"
    "    P.alias_tp[C ref](C)\n"
    "    P.box_arrow[C iso](recover val C end)\n"
    "    P.box_arrow[C val](recover val C end)\n"
    "    P.box_arrow_iso[C iso](recover val C end)\n"
    "    P.box_arrow_trn[C trn](recover val C end)\n"
    "    P.val_arrow[C iso](recover val C end)\n"
    "    P.val_arrow[C val](recover val C end)\n"
    "    P.val_arrow_iso[C iso](recover val C end)\n"
    "    P.ref_arrow_read[C ref](C)";

  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, AddressOfIsectWithFunTrnAndFunBoxMemberCompiles)
{
  const char* src =
    "use @sink[None](...)\n"
    "interface I\n"
    "  fun trn m()\n"
    "interface J\n"
    "  fun box m()\n"
    "class C\n"
    "  fun box m() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (I box & J box) = C\n"
    "    @sink(addressof x.m)";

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

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(U8 val, U8 val)", "a tuple type"),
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

  const char* errs[] = {
    ISECT_KIND_ERROR("(U8 val, U8 val)", "a tuple type"),
    ISECT_KIND_ERROR("(U8 val, U8 val)", "a tuple type"),
    "can't destructure an intersection using assignment, use pattern matching "
    "instead",
    "can't destructure an intersection using assignment, use pattern matching "
    "instead",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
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

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(U8 val, U8 val)", "a tuple type"),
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

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(U8 val, U8 val)", "a tuple type"),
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

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(U8 val, U8 val)", "a tuple type"),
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
  // methods, but X->A alone has I's f, so the intersection meets T's
  // constraint.
  const char* src =
    "interface box I\n"
    "  fun f(): None\n"
    "trait A\n"
    "  fun f(): None\n"
    "trait box B\n"
    "  fun g(): None\n"
    "class Foo[T: I #read]\n"
    "class D[X: Con box]\n"
    "  fun h(): Foo[(X->A box & B)] => Foo[(X->A box & B)]\n"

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
  // C is a subtype of O if the constraint (A #read & W) is a subtype of
  // I #read.
  // A's #read and W's val don't agree, so the aggregate check uses A alone,
  // which lacks f. W provides f, so the per-member rule still runs.
  const char* src =
    "interface I\n"
    "  fun f(): None\n"
    "trait val V\n"
    "  fun f(): None\n"
    "type W is V val\n"
    "trait A\n"
    "  fun g(): None\n"
    "interface O\n"
    "  fun m[T: (A #read & W)]()\n"
    "class C\n"
    "  fun m[T: I #read]() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: O = C";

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
    "interface O[X: V val]\n"
    "  fun m[T: (A #read & X)]()\n"
    "class C\n"
    "  fun m[T: I #read]() => None\n"
    "class D[X: V val]\n"
    "  fun z(c: C): O[X] => c\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, IntersectionWithArrowsInUnionIsOnlyAMemberError)
{
  // Under a constraint check, the aggregate check can't look through the
  // arrows in the union, so it leaves the per-member rule to decide. The only
  // errors are for the union, which can't be a member of an intersection.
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
    "class D[X: Con box, Y: A box, Z: A2 box]\n"
    "  fun h(): Foo[(B & (X->Y | X->Z))] => Foo[(B & (X->Y | X->Z))]\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(X box->Y box | X box->Z box)", "a union type"),
    ISECT_KIND_ERROR("(X box->Y box | X box->Z box)", "a union type"));
}


TEST_F(BadPonyTest, IntersectionWithAliasOfArrowMeetsConstraint)
{
  // Under a constraint check, the aggregate check can't look through the
  // arrow in U's body, so it leaves the per-member rule to decide.
  const char* src =
    "interface box I\n"
    "  fun f(): None\n"
    "trait A\n"
    "  fun f(): None\n"
    "trait box B\n"
    "  fun g(): None\n"
    "type U[X: Any box] is X->A box\n"
    "class D[X: Con box]\n"
    "  fun m[T: I box]() => None\n"
    "  fun h() => m[(B & U[X])]()\n"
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


TEST_F(BadPonyTest, TupleIntersectionWithCompatibleTypesIsOnlyAMemberError)
{
  // A tuple can't be a member of an intersection. It has no capability of its
  // own, so it is compatible with a type that isn't a tuple when each element
  // is: here Any box, a type parameter whose every capability is compatible
  // with val, an arrow, a nested tuple, and a tuple behind an alias. The only
  // errors are for the tuples as members.
  const char* src =
    "type Pair is (USize, USize)\n"
    "class C[T: Any #share]\n"
    "  fun f(t: ((USize, USize) & T)) =>\n"
    "    let x: ((USize, USize) & T) = t\n"
    "  fun box g(t: (USize, USize)) =>\n"
    "    let x: ((USize, USize) & this->Any box) = t\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (USize, USize) = (1, 2)\n"
    "    let a: ((USize, USize) & Any box) = t\n"
    "    let n: (USize, (String val, USize)) = (1, (\"s\", 2))\n"
    "    let b: ((USize, (String val, USize)) & Any val) = n\n"
    "    let c: (Pair & Any val) = t";

  const char* errs[] = {
    ISECT_KIND_ERROR("(USize val, USize val)", "a tuple type"),
    ISECT_KIND_ERROR("(USize val, USize val)", "a tuple type"),
    ISECT_KIND_ERROR("(USize val, USize val)", "a tuple type"),
    ISECT_KIND_ERROR("(USize val, USize val)", "a tuple type"),
    ISECT_KIND_ERROR("(USize val, (String val, USize val))", "a tuple type"),
    ISECT_KIND_ERROR("(USize val, USize val)", "a tuple type"),
    NULL
  };
  DO(test_expected_errors(src, "ir", errs));
}


TEST_F(BadPonyTest, TupleIntersectionWithIncompatibleElementIsInvalid)
{
  // String ref isn't compatible with val.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (String ref, USize) = (String, 1)\n"
    "    let x: ((String ref, USize) & Any val) = t";

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(String ref, USize val)", "a tuple type"),
    "Invalid type for field of assignment");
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
  // The tuple can't be a member of the intersection, and no tuple provides
  // the trait.
  const char* src =
    "trait T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (USize, USize) = (1, 2)\n"
    "    let x: ((USize, USize) & T val) = t";

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(USize val, USize val)", "a tuple type"),
    "right side must be a subtype of left side");
}


TEST_F(BadPonyTest, TupleIntersectionWithIncompatibleArrowIsInvalid)
{
  // T can be ref, and ref->Any val is val, but String ref isn't compatible
  // with val.
  const char* src =
    "class C[T: Con #read]\n"
    "  fun f(t: (USize, String ref)) =>\n"
    "    let x: ((USize, String ref) & T->Any val) = t\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(USize val, String ref)", "a tuple type"),
    "Invalid type for field of assignment");
}


TEST_F(BadPonyTest, TupleIntersectionWithIncompatibleTypeParameterIsInvalid)
{
  // T can be val, and String ref isn't compatible with val.
  const char* src =
    "class C[T: Any #share]\n"
    "  fun f(t: (String ref, USize)) =>\n"
    "    let x: ((String ref, USize) & T) = t\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_2(src,
    ISECT_KIND_ERROR("(String ref, USize val)", "a tuple type"),
    "Invalid type for field of assignment");
}


TEST_F(BadPonyTest, AddressOfThisViewNoteDoesNotNamePrivateType)
{
  const char* types[] = {"Pub", "PubItems", "PubAlias"};

  for(const char* type : types)
  {
    std::string src = std::string("use \"lib\"\n"
      "use @fix[None](f: @{(") + type + " box): None})\n"
      "class K\n"
      "  let p: " + type + "\n"
      "  new create(p': " + type + ") => p = p'\n"
      "  fun go() => @fix(addressof p.m)\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(type);
    TearDown();
    SetUp();
    add_module("lib",
      "type Pub is _Priv\n"
      "type PubItems is Items[_Priv]\n"
      "type _Alias is Visible\n"
      "type PubAlias is Items[_Alias]\n"
      "class Visible\n"
      "class _Priv\n"
      "  fun m() => None\n"
      "class Items[X]\n"
      "  fun m() => None\n"
      "primitive Make\n"
      "  fun apply(): Pub => _Priv\n"
      "  fun items(): PubItems => Items[_Priv]\n"
      "  fun alias(): PubAlias => Items[_Alias]\n");

    const char* errs[] = {"argument not assignable to parameter", NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->frame)
      EXPECT_EQ((const char*)NULL, strstr(e->msg, "assign it to a local"));
  }
}


TEST_F(BadPonyTest, AddressOfTypeIsNotCheckedAgain)
{
  // The compiler builds the type of each of these from types that are valid
  // where they are written. Where the built type is, a type parameter can have
  // another capability or constraint, and a type can have a form that a program
  // can't write.
  const char* cases[] =
  {
    // The constraint of B names A, which the iftype narrows.
    "class Cell[X: Con #read]\n"
    "  fun m() => None\n"
    "class G[A: Con #read, B: Cell[A] ref]\n"
    "  fun go(b: B) =>\n"
    "    iftype A <: Any val then @sink(addressof b.m) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[U8, Cell[U8] ref].go(Cell[U8])\n",

    "class C\n"
    "  fun m() => None\n"
    "class G[A: C #read]\n"
    "  fun go[B: A](b: B) =>\n"
    "    iftype A <: C val then @sink(addressof b.m) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[C val].go[C val](recover C end)\n",

    // The iftype changes the capability of a type argument.
    "class val Gen[X: Any #share]\n"
    "  new val create() => None\n"
    "  fun f(x: X): X => x\n"
    "class G[A: Any #share]\n"
    "  let _g: Gen[A] = Gen[A]\n"
    "  fun go(g: Gen[A]) =>\n"
    "    iftype A <: U8 then @sink(addressof g.f, addressof _g.f) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[U8].go(Gen[U8])\n",

    // Gen's constraint names its own type parameter.
    "trait Self[T]\n"
    "class val V is Self[V]\n"
    "  new val create() => None\n"
    "class val Gen[X: Self[X] #share]\n"
    "  new val create() => None\n"
    "  fun f(x: X): X => x\n"
    "class G[A: Self[A] #share]\n"
    "  fun go(g: Gen[A]) => iftype A <: V then @sink(addressof g.f) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[V].go(Gen[V])\n",

    // The alias's constraint needs the narrowing.
    "trait val T\n"
    "trait val Narrow\n"
    "class val C is (T & Narrow)\n"
    "  new val create() => None\n"
    "class val Gen[X: Narrow]\n"
    "  new val create() => None\n"
    "type AliasGen[X: Narrow] is Gen[X]\n"
    "class H\n"
    "  fun m[X](x: X) => None\n"
    "class G[A: T]\n"
    "  fun go(h: H) =>\n"
    "    iftype A <: Narrow then @sink(addressof h.m[AliasGen[A]]) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[C].go(H)\n",

    // A type parameter viewed through a class, inside a type argument and as a
    // whole result.
    "class Items[X]\n"
    "  fun copy(): Items[this->X!]^ => Items[this->X!]\n"
    "class G[A: Con val]\n"
    "  let a: Items[A] box = Items[A]\n"
    "  fun go() => @sink(addressof a.copy)\n"
    "actor Main\n"
    "  new create(env: Env) => G[U8].go()\n",

    "class G[A: Con #read]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = consume a\n"
    "  fun get(): this->A => _a\n"
    "  fun go() =>\n"
    "    let g: G[A] box = this\n"
    "    @sink(addressof g.get)\n"
    "actor Main\n"
    "  new create(env: Env) => G[String val](\"\").go()\n",

    // An alias with a capability, for a tuple.
    "type Id[X] is X\n"
    "class Foo\n"
    "class G[X: Any #any]\n"
    "  new create() => None\n"
    "  fun f(x: Id[X] val) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g: G[(Foo ref, Foo ref)] = G[(Foo ref, Foo ref)]\n"
    "    @sink(addressof g.f)\n",

    // The members of an intersection need the narrowing.
    "trait T1\n"
    "trait T2\n"
    "type Both[X: Con #read] is (X->T1 ref & X->T2 ref)\n"
    "class H\n"
    "  fun m[X: Con #read](x: (X->T1 ref & X->T2 ref)) => None\n"
    "  fun n[X: Con #read](x: Both[X]) => None\n"
    "class G[A: Con #any]\n"
    "  fun go(h: H) =>\n"
    "    iftype A <: Con #read then\n"
    "      @sink(addressof h.m[A], addressof h.n[A])\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => G[String val].go(H)\n",

    // The type argument of the method is ephemeral.
    "class D\n"
    "class H\n"
    "  fun put[X: Any #any*](x: X!) => None\n"
    "  fun go(h: H) =>\n"
    "    @sink(addressof h.put[D iso^], addressof this.put[this->D iso^])\n"
    "actor Main\n"
    "  new create(env: Env) => H.go(H)\n",
  };

  for(const char* c : cases)
  {
    std::string src = std::string("use @sink[None](...)\n") + c;

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(BadPonyTest, AddressOfPublicAliasOfPrivateTypeInsideIftype)
{
  add_module("lib",
    "type Pub[X: Any #share] is _Priv[X]\n"
    "class val _Priv[X: Any #share]\n"
    "  new val create() => None\n"
    "  fun f(x: X): X => x\n"
    "primitive MakePub\n"
    "  fun apply(): Pub[U8] => _Priv[U8]\n");

  const char* src =
    "use \"lib\"\n"
    "use @sink[None](...)\n"
    "class G[A: Any #share]\n"
    "  let _z: Pub[A]\n"
    "  new create(z: Pub[A]) => _z = z\n"
    "  fun go(z: Pub[A]) =>\n"
    "    iftype A <: U8 then @sink(addressof z.f, addressof _z.f) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[U8](MakePub()).go(MakePub())\n";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, AddressOfFixedTypeWithNarrowedTypeArgument)
{
  // The result fits only as A is in the branch.
  const char* src =
    "use @fix[None](f: @{(H box): String val})\n"
    "class H\n"
    "  fun id[X: Any #read](): X => id[X]()\n"
    "class G[A: Any #read]\n"
    "  fun go(h: H box) =>\n"
    "    iftype A <: String val then @fix(addressof h.id[A]) end\n"
    "actor Main\n"
    "  new create(env: Env) => G[String val].go(H)\n";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, AddressOfThisViewIsCheckedForRefInAPrimitive)
{
  // `this->D ref` isn't a D val if `this` is a ref, and `this->D iso` is an iso
  // then.
  const struct
  {
    const char* method;
    const char* err;
  } cases[] = {
    {"  fun go(h: H[this->D ref]) => @fix(addressof h.m)\n",
      "argument not assignable to parameter"},
    {"  fun go(x: this->D iso) => @sink(addressof (consume x).t)\n",
      "invalid receiver type for addressof: this->D iso^"}
  };

  for(auto& c : cases)
  {
    for(const char* entity : {"class", "primitive"})
    {
      std::string src = std::string(
        "use @fix[None](f: @{(H[D val] ref): D val})\n"
        "use @sink[None](...)\n"
        "class D\n"
        "  fun tag t() => None\n"
        "class H[X: Any #read]\n"
        "  let x: X\n"
        "  new create(x': X) => x = x'\n"
        "  fun ref m(): X => x\n") +
        entity + " P\n" + c.method +
        "actor Main\n"
        "  new create(env: Env) => None\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), c.err);
    }
  }
}


TEST_F(BadPonyTest, AddressOfResultKeepsEphemeralTypeParameter)
{
  const char* src =
    "use @fix[None](f: @{(H box): D iso^})\n"
    "class D\n"
    "  new iso create() => None\n"
    "class H\n"
    "  fun make[X: D iso](): X^ => make[X]()\n"
    "class G[A: D iso]\n"
    "  fun go(h: H box) => @fix(addressof h.make[A])\n"
    "actor Main\n"
    "  new create(env: Env) => G[D iso].go(H)\n";

  TEST_COMPILE(src);
}


TEST_F(BadPonyTest, LambdaTypeThatAProgramWritesIsChecked)
{
  // The compiler skips these checks only for the type of an `addressof`.
  const struct
  {
    const char* type;
    const char* error;
  } cases[] =
  {
    {"{(Gen[Other])}", "type argument is outside its constraint"},
    {"@{(Gen[Other])}", "type argument is outside its constraint"},
    {"{(AliasGen[Other])}", "type argument is outside its constraint"},
    {"{(D iso^)}", "illegal type for parameter"},
    {"{(D->A)}",
      "only 'this', refcaps, and type parameters can be viewpoints"},
    {"{((D & T))}", "so it can't be a member of an intersection type"},
    {"{(Id[(D, D)] val)}", "can't apply a capability to a tuple type alias"},
    {"(D->A)", "only 'this', refcaps, and type parameters can be viewpoints"},
  };

  for(const auto& c : cases)
  {
    std::string src = std::string(
      "class D\n"
      "class Other\n"
      "class Gen[X: D]\n"
      "type AliasGen[X: D] is Gen[X]\n"
      "type Id[X] is X\n"
      "trait T\n"
      "class G[A]\n"
      "  fun go(x: ") + c.type + ") => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n";

    SCOPED_TRACE(c.type);
    TearDown();
    SetUp();
    const char* errs[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));
  }
}


TEST_F(BadPonyTest, PrivateTypeThatPublicAliasNamesThroughManyAliases)
{
  // A public alias makes the methods of _P available outside the package, no
  // matter how many private aliases are between them.
  std::string pkg =
    "class _P\n  fun m() => None\n"
    "primitive Make\n  fun apply(): _P => _P\n"
    "type _A0 is _P\n";

  for(int i = 1; i <= 100; i++)
  {
    pkg += "type _A" + std::to_string(i) + " is _A" + std::to_string(i - 1) +
      "\n";
  }

  pkg += "type P is _A100\n";

  const char* src =
    "use \"pkg\"\n"
    "actor Main\n"
    "  new create(env: Env) => Make().m()\n";

  module_add_magic_src("pkg", pkg.c_str(), &opt);
  TEST_COMPILE(src);
}

TEST_F(BadPonyTest, PrivateTypeThatRepeatedPublicAliasesDoNotName)
{
  // Each alias names the one below it twice, so a search that follows every
  // path from the top one takes exponential time.
  std::string pkg =
    "class _P\n  fun m() => None\n"
    "class C\n"
    "primitive Make\n  fun apply(): _P => _P\n"
    "type A0 is C\n";

  for(int i = 1; i <= 40; i++)
  {
    std::string below = "A" + std::to_string(i - 1);
    pkg += "type A" + std::to_string(i) + " is (" + below + ", " + below +
      ")\n";
  }

  const char* src =
    "use \"pkg\"\n"
    "actor Main\n"
    "  new create(env: Env) => Make().m()\n";

  module_add_magic_src("pkg", pkg.c_str(), &opt);
  TEST_ERRORS_1(src, "can't lookup fields or methods on private types from "
    "other modules");
}

TEST_F(BadPonyTest, ErrorInMatchPatternThatEndsWithTrue)
{
  const char* src =
    "class Foo\n"
    "  fun f(b: Bool, x: Foo) =>\n"
    "    match b\n"
    "    | (x.oot(); true) => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "couldn't find 'oot' in 'Foo'");
}

TEST_F(BadPonyTest, ErrorInMatchPatternThatEndsWithNone)
{
  const char* src =
    "class Foo\n"
    "  fun f(b: (Bool | None), x: Foo) =>\n"
    "    match b\n"
    "    | (x.oot(); None) => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "couldn't find 'oot' in 'Foo'");
}

TEST_F(BadPonyTest, ErrorInExhaustiveMatchPatternIsTheOnlyError)
{
  const char* src =
    "class Foo\n"
    "  fun f(b: Bool, x: Foo) =>\n"
    "    match \\exhaustive\\ (b, b)\n"
    "    | ((x.oot(); true), _) => None\n"
    "    end\n";

  TEST_ERRORS_1(src, "couldn't find 'oot' in 'Foo'");
}

TEST_F(BadPonyTest, RuntimeOverrideDefaultsBuiltinCalls)
{
  // Call cycles in builtin number operators / recursive primitives (#6808) and
  // private constructors reached through F64.sqrt() (#6821) must verify.
  const char* src =
    "primitive Countdown\n"
    "  fun apply(n: U32): U32 =>\n"
    "    if n == 0 then 0 else apply(n - 1) end\n"
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun @runtime_override_defaults(rto: RuntimeOptions) =>\n"
    "    rto.ponynoyield = U32(1) == 1\n"
    "    rto.ponymaxthreads = Countdown(U32(3).min(2)) + 1\n"
    "    F64(4).sqrt()\n";

  set_builtin(nullptr);
  DO(test_compile(src, "verify"));
}


TEST_F(BadPonyTest, CrossPackagePrivacyThroughAliasesRejected)
{
  struct Case
  {
    const char* name;
    const char* lib;
    const char* src;
    const char* err;
    size_t err_line;
    const char* source_sub;
  } const cases[] = {
    {"private_type_as_alias_type_argument",
      "interface val HasName\n"
      "  fun name(): String\n"
      "primitive _H\n"
      "  fun name(): String => \"lib._H\"\n"
      "class val Wrapper[B: HasName val]\n"
      "  let _b: B\n"
      "  new val create(b: B) => _b = b\n"
      "  fun get(): B => _b\n"
      "type PubW is Wrapper[_H]\n"
      "primitive MakeW\n"
      "  fun apply(): PubW => Wrapper[_H](_H)\n",
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) => l.MakeW().get().name()\n",
      "can't lookup fields or methods on private types from other modules",
      3, "l.MakeW().get().name()"},
    {"private_type_through_private_alias",
      "primitive _H\n"
      "  fun name(): String => \"lib._H\"\n"
      "type _PrivH is _H\n"
      "primitive MakeH\n"
      "  fun apply(): _PrivH => _H\n",
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) => l.MakeH().name()\n",
      "can't lookup fields or methods on private types from other modules",
      3, "l.MakeH().name()"},
    {"private_type_without_alias",
      "primitive _H\n"
      "  fun name(): String => \"lib._H\"\n"
      "primitive MakeH\n"
      "  fun apply(): _H => _H\n",
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) => l.MakeH().name()\n",
      "can't lookup fields or methods on private types from other modules",
      3, "l.MakeH().name()"},
    {"private_constructor_through_public_alias",
      "primitive _Auth\n"
      "  new _create() => None\n"
      "type Auth is _Auth\n"
      "primitive Lib\n"
      "  fun mint(): Auth => _Auth._create()\n"
      "  fun privileged(a: Auth): String => \"privileged\"\n",
      "use l = \"lib\"\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    l.Lib.privileged(l.Lib.mint())\n"
      "    l.Lib.privileged(l.Auth._create())\n",
      "can't lookup private methods from outside the module",
      5, "l.Auth._create()"}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    add_module("lib", c.lib);
    const char* errs[] = {c.err, NULL};
    DO(test_expected_errors(c.src, "expr", errs));
    DO(check_error_source(0, c.err_line, c.source_sub));
  }
}

TEST_F(BadPonyTest, PrivateMembersThroughPublicAliasRejected)
{
  add_module("lib",
    "class val _K\n"
    "  let n: U8 = 5\n"
    "  let _m: U8 = 6\n"
    "  new val create() => None\n"
    "  fun _secret(): U8 => 9\n"
    "type PubK is _K\n"
    "primitive MakeK\n"
    "  fun apply(): PubK => _K\n");

  const char* src =
    "use l = \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: l.PubK = l.MakeK()\n"
    "    k._secret()\n"
    "    k._m\n";

  const char* errs[] = {
    "can't lookup private methods from outside the module",
    "can't lookup private fields from outside the type",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_source(0, 5, "k._secret()"));
  DO(check_error_source(1, 6, "k._m"));
}

TEST_F(BadPonyTest, StructAsGenericClassTypeArgumentRejected)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "struct S\n"
    "  new create() => None\n"
    "class G[A: Any ref]\n"
    "  new create() => None\n"
    "  fun f(x: A): String =>\n"
    "    match x\n"
    "    | let b: B ref => \"b\"\n"
    "    else \"o\" end\n"
    "actor Main\n"
    "  new create(env: Env) => G[S].f(S)\n";

  const char* errs[] = {"a struct cannot be used as a type argument", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 12));
}

// A `Bool box` field is a `this->Bool box` in a `fun box`. It's still a Bool.
TEST_F(BadPonyTest, BoolFieldAsAConditionInABoxMethod)
{
  const char* const bodies[] =
  {
    "if b then 1 else 2 end",
    "while b do 1 else 2 end",
    "repeat 1 until b end",
    "match U8(1) | 1 if b => 1 else 2 end",
    "if if b then b else true end then 1 else 2 end"
  };

  for(const char* type : {"Bool box", "(Bool | Bool box)", "B"})
  {
    for(const char* body : bodies)
    {
      std::string src = std::string("type B is (Bool | Bool box)\n"
        "class K\n"
        "  let b: ") + type + "\n"
        "  new create(b': " + type + ") => b = b'\n"
        "  fun f(): U8 =>\n"
        "    " + body + "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    K(true).f()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "ir"));
    }
  }

  // Not every value of these is a Bool.
  for(const char* type : {"(Bool box | None)", "(Bool, Bool)", "U8"})
  {
    std::string src = std::string("class K\n"
      "  let b: ") + type + "\n"
      "  new create(b': " + type + ") => b = b'\n"
      "  fun f(): U8 =>\n"
      "    if b then 1 else 2 end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "condition must be a Bool");
  }
}

TEST_F(BadPonyTest, BoolTypeParamAsACondition)
{
  const char* const bodies[] =
  {
    "if b then 1 else 2 end",
    "if (if c then b else true end) then 1 else 2 end",
    "while b do 1 else 2 end",
    "repeat 1 until b end",
    "match U8(1) | 1 if b => 1 else 2 end",
    "match U8(1) | Eq[A](b) => 1 else 2 end"
  };

  const char* const decls =
    "interface val I\n"
    "  fun eq(that: Bool): Bool\n"
    "interface val J\n"
    "class Eq[A: Bool val]\n"
    "  let _r: A\n"
    "  new create(r: A) => _r = r\n"
    "  fun eq(x: U8): A => _r\n";

  // fun g defaults to box, so _b is read through this->.
  struct { const char* constraint; const char* arg; } cases[] =
  {
    {"Bool val", "Bool"},
    {"Bool box", "Bool box"},
    {"(Bool val & I val)", "Bool"},
    {"(I val & Bool val)", "Bool"}
  };

  for(const auto& c : cases)
  {
    for(const char* body : bodies)
    {
      // Eq[A] requires A: Bool val.
      if((strcmp(c.constraint, "Bool box") == 0) &&
        (strstr(body, "Eq[A]") != NULL))
        continue;

      std::string src = std::string(decls) +
        "class K[A: " + c.constraint + "]\n"
        "  let _b: A\n"
        "  new create(b: A) => _b = b\n"
        "  fun f(b: A, c: Bool): U8 =>\n"
        "    " + body + "\n"
        "  fun g(): U8 =>\n"
        "    if _b then 1 else 2 end\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    K[" + c.arg + "](true).f(true, true)\n"
        "    K[" + c.arg + "](true).g()\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "ir"));
    }
  }

  const char* const extra_ok[] =
  {
    "primitive P\n"
    "  fun f[B: Bool val, A: B](x: A): U8 =>\n"
    "    if x then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[Bool, Bool](true)\n",

    "primitive P\n"
    "  fun f[B: Bool val, A: B box](x: A): U8 =>\n"
    "    if x then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[Bool, Bool box](true)\n",

    "interface val I\n"
    "  fun eq(that: Bool): Bool\n"
    "primitive P\n"
    "  fun f[B: Bool val, A: (B & I val)](x: A): U8 =>\n"
    "    if x then 1 else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[Bool, Bool](true)\n",

    "primitive P\n"
    "  fun f[A](x: A): U8 =>\n"
    "    iftype A <: Bool then\n"
    "      if x then 1 else 2 end\n"
    "    else\n"
    "      3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Bool](true)\n"
    "    P.f[U8](1)\n",

    "primitive P\n"
    "  fun f[A: (Bool | U8)](x: A): U8 =>\n"
    "    iftype A <: Bool then\n"
    "      if x then 1 else 2 end\n"
    "    else\n"
    "      3\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Bool](true)\n"
    "    P.f[U8](1)\n"
  };

  for(const char* src : extra_ok)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "ir"));
  }

  const char* const bad[] =
  {
    "primitive P\n"
    "  fun f[A](x: A): U8 => if x then 1 else 2 end\n",

    "primitive P\n"
    "  fun f[A: (Bool | None)](x: A): U8 => if x then 1 else 2 end\n",

    "primitive P\n"
    "  fun f[A: Any](x: A): U8 => if x then 1 else 2 end\n",

    "interface val I\n"
    "interface val J\n"
    "primitive P\n"
    "  fun f[A: (I val & J val)](x: A): U8 => if x then 1 else 2 end\n",

    "primitive P\n"
    "  fun f[A: B, B: A](x: A): U8 => if x then 1 else 2 end\n",

    "primitive P\n"
    "  fun f[A, B](x: A): U8 =>\n"
    "    iftype A <: B then\n"
    "      iftype B <: A then\n"
    "        if x then 1 else 2 end\n"
    "      else 3 end\n"
    "    else 3 end\n",

    "primitive P\n"
    "  fun f[A](x: A): U8 =>\n"
    "    iftype A <: (Bool | U8) then\n"
    "      if x then 1 else 2 end\n"
    "    else\n"
    "      3\n"
    "    end\n"
  };

  for(const char* src : bad)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src, "condition must be a Bool");
  }
}
