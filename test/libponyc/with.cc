#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_VERIFY_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

class WithTest : public PassTest
{};

TEST_F(WithTest, NoEarlyReturnFromWith)
{
  // From issue #4464
  const char* src =
    "class Disposable\n"
    "  new create() => None\n"
    "  fun ref set_exit(x: U32) => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with d = Disposable do\n"
    "      d.set_exit(10)\n"
    "      return\n"
    "    end";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsNestedWithBlocksAtMethodEnd)
{
  // The inner with block ends the outer one, and the outer one ends the
  // method, so the return exits nothing early.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = D do\n"
    "      with b = D do\n"
    "        return\n"
    "      end\n"
    "    end";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsWithBlockAtFunctionEnd)
{
  // The sugar pass appends a None to the body of a function that returns
  // None. The with block still ends the function.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    with d = D do\n"
    "      return\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsNestedWithBlocksAtFunctionEnd)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    with a = D do\n"
    "      with b = D do\n"
    "        return\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src,
    "use return only to exit early from a with block, not at the end");
}

TEST_F(WithTest, ReturnEndsWithBlockInsideConditional)
{
  // From issue #7338. The with block is not at the end of the method, so the
  // return exits the method early.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool): U8 =>\n"
    "    if cond then\n"
    "      with d = D do\n"
    "        return 1\n"
    "      end\n"
    "    end\n"
    "    2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, ReturnEndsWithBlockInsideConditionalAtMethodEnd)
{
  // As for a return that ends an if branch, the if is not walked through.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    if cond then\n"
    "      with d = D do\n"
    "        return\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, ReturnEndsNestedWithBlocksInsideConditional)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool): Bool =>\n"
    "    if cond then\n"
    "      with a = D do\n"
    "        with b = D do\n"
    "          return true\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    false\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, ReturnEndsWithBlockInsideLoop)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool): Bool =>\n"
    "    while cond do\n"
    "      with d = D do\n"
    "        return true\n"
    "      end\n"
    "    end\n"
    "    false\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, CodeAfterWithBlockThatReturnsIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with d = D do\n"
    "      return\n"
    "    end\n"
    "    let x = \"foo\"";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockWhoseBranchesAllJumpAwayIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    with d = D do\n"
    "      if cond then return else return end\n"
    "    end\n"
    "    let x = \"foo\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, NoneWrittenAfterWithBlockThatReturnsIsUnreachable)
{
  // The function doesn't return None, so the sugar pass appends nothing and
  // the None is code that the user wrote.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(): (Bool | None) =>\n"
    "    with d = D do\n"
    "      return true\n"
    "    end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, NoneWrittenAfterWithBlockInsideConditionalIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    if cond then\n"
    "      with d = D do\n"
    "        return\n"
    "      end\n"
    "      None\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterInnerWithBlockThatReturnsIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    with a = D do\n"
    "      with b = D do\n"
    "        return\n"
    "      end\n"
    "      let x = \"foo\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockThatErrorsIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f() ? =>\n"
    "    with d = D do\n"
    "      error\n"
    "    end\n"
    "    let x = \"foo\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try P.f()? end";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockThatBreaksIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    while cond do\n"
    "      with d = D do\n"
    "        break\n"
    "      end\n"
    "      let x = \"foo\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, CodeAfterWithBlockThatContinuesIsUnreachable)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    while cond do\n"
    "      with d = D do\n"
    "        continue\n"
    "      end\n"
    "      let x = \"foo\"\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_ERRORS_1(src, "unreachable code");
}

TEST_F(WithTest, WithBlockWhoseBranchesAllJumpAwayAtMethodEnd)
{
  // The only thing after the with block is the None that the sugar pass
  // appends, which the user did not write.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun f(cond: Bool) =>\n"
    "    with d = D do\n"
    "      if cond then return else return end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(true)";

  TEST_COMPILE(src);
}

TEST_F(WithTest, DontcareInTupleSecondBindingIsRejected)
{
  // Regression: build_with_dispose must recurse through every tuple element.
  // A prior bug returned after the first element, so `_` in a later position
  // was not diagnosed.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with (a, _) = (D.create(), D.create()) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, BothDontcareInTupleIsRejected)
{
  // Error accumulation: both `_` bindings should be reported, not just the
  // first one.
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with (_, _) = (D.create(), D.create()) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "_ isn't allowed for a variable in a with block",
    "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, TwoElementTupleWithCompiles)
{
  // Happy path: both bindings get dispose calls. The tuple loop must process
  // every element (regression for early-return bug).
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with (a, b) = (D.create(), D.create()) do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(WithTest, MultipleDontcareBindingsAreAllRejected)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with _ = D, _ = D do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_2(src,
    "_ isn't allowed for a variable in a with block",
    "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, AnnotatedDontcareBindingIsRejected)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with \\a\\ _ = D do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, AnnotatedValidThenDontcareBindingIsRejected)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with \\a\\ a = D, _ = D do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, AnnotatedDontcareThenValidBindingIsRejected)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with \\a\\ _ = D, a = D do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "_ isn't allowed for a variable in a with block");
}

TEST_F(WithTest, MultiBindingAnnotationAttachesToDisposingBlock)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with \\a\\ a = D, b = D do\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "scope"));

  ast_t* main_type = lookup_type("Main");
  ast_t* create_fn = lookup_in(main_type, "create");
  ast_t* replace = ast_child(ast_childidx(create_fn, 7));

  ASSERT_EQ(TK_SEQ, ast_id(replace));
  ASSERT_FALSE(ast_has_annotation(replace, "a", opt.strtab));
  ASSERT_EQ(TK_ASSIGN, ast_id(ast_childidx(replace, 0)));
  ASSERT_FALSE(ast_has_annotation(ast_childidx(replace, 0), "a", opt.strtab));
  ASSERT_EQ(TK_ASSIGN, ast_id(ast_childidx(replace, 1)));
  ASSERT_FALSE(ast_has_annotation(ast_childidx(replace, 1), "a", opt.strtab));
  ASSERT_EQ(TK_DISPOSING_BLOCK, ast_id(ast_childidx(replace, 2)));
  ASSERT_TRUE(ast_has_annotation(ast_childidx(replace, 2), "a", opt.strtab));
}

TEST_F(WithTest, InitialiserConsumeReachesLaterInitialiser)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun take(s: String iso): D => D\n"
    "  fun peek(s: String tag): D => D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: String iso = recover String end\n"
    "    with a = P.take(consume x), b = P.peek(x) do\n"
    "      None\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(WithTest, InitialiserReadBeforeLaterInitialiserConsumeCompiles)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun take(s: String iso): D => D\n"
    "  fun peek(s: String tag): D => D\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: String iso = recover String end\n"
    "    with a = P.peek(x), b = P.take(consume x) do\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(WithTest, InitialiserDefinitionReachesLaterInitialiser)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U8\n"
    "    with a = (s = 1; D), b = (let t: U8 = s; D) do\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(WithTest, LaterInitialiserDefinitionDoesNotReachEarlierInitialiser)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U8\n"
    "    with a = (let t: U8 = s; D), b = (s = 1; D) do\n"
    "      None\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(WithTest, InitialiserConsumeBeforeLaterInitialiserErrorReachesElse)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun take(s: String iso): D => D\n"
    "  fun peek(s: String tag) => None\n"
    "  fun fail(): D ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: String iso = recover String end\n"
    "    try\n"
    "      with a = P.take(consume x), b = P.fail()? do\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      P.peek(x)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(WithTest, InitialiserErrorBeforeLaterInitialiserConsumeLeavesElseDefined)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "primitive P\n"
    "  fun take(s: String iso): D => D\n"
    "  fun peek(s: String tag) => None\n"
    "  fun fail(): D ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: String iso = recover String end\n"
    "    try\n"
    "      with a = P.fail()?, b = P.take(consume x) do\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      P.peek(x)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(WithTest, DuplicateWithBindingReportsSecondAtFirst)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = D, a = D do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't reuse name 'a'");

  errormsg_t* first = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, first);
  ASSERT_NE(nullptr, first->frame);
  ASSERT_EQ(6u, first->line);
  ASSERT_EQ(17u, first->pos);
  ASSERT_EQ(6u, first->frame->line);
  ASSERT_EQ(10u, first->frame->pos);
}

TEST_F(WithTest, EndedLocalInTwoInitialisersPointsToSecond)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = (let x: U8 = 1; D), b = (let x: U8 = 2; D) do\n"
    "      x\n"
    "    end";

  TEST_ERRORS_1(src, "can't find declaration of 'x'");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_NE(nullptr, e->frame);
  ASSERT_EQ(6u, e->frame->line);
  ASSERT_GT(e->frame->pos, 30u);
}

TEST_F(WithTest, CrossInitialiserEndedLocalPointsBackward)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = (let x: U8 = 1; D), b = (let y: U8 = x; D) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't find declaration of 'x'");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_NE(nullptr, e->frame);
  ASSERT_EQ(6u, e->frame->line);
  ASSERT_LT(e->frame->pos, 25u);
}

TEST_F(WithTest, CrossInitialiserEndedLocalDoesNotPointForward)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = (let y: U8 = x; D), b = (let x: U8 = 1; D) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't find declaration of 'x'");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_EQ(nullptr, e->frame);
}

TEST_F(WithTest, EarlierWithBindingNotInScopeInLaterInitialiser)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    with a = D, b = (a; D) do\n"
    "      None\n"
    "    end";

  TEST_ERRORS_1(src, "can't find declaration of 'a'");

  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE(nullptr, e);
  ASSERT_EQ(nullptr, e->frame);
}

TEST_F(WithTest, InitialiserThatCanBeIsoOrTrnRejected)
{
  const char* decls =
    "class R\n"
    "  new ref create() => None\n"
    "  new iso make_iso() => None\n"
    "  new trn make_trn() => None\n"
    "  fun tag dispose() => None\n"
    "class Q\n"
    "  new ref create() => None\n"
    "  fun tag dispose() => None\n"
    "class _Iter\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): None => None\n"
    "type Alias is R iso\n"
    "class C[A: R #any, S: R #send]\n"
    "  let a: A\n"
    "  let i: R iso = R.make_iso()\n"
    "  new create(a': A) => a = consume a'\n"
    "  fun f(p: A, s: S, x: R iso, y: Alias, r: R ref, q: Q ref, v: R val, "
    "u: (R iso | None), u_tup: ((R iso, R ref) | None), cond: Bool) =>\n"
    "    ";

  for(const char* block : {
    "with z = R.make_iso() do None end",
    "with z = R.make_trn() do None end",
    "with z = x do None end",
    "with z = consume x do None end",
    "with z = y do None end",
    "with z = p do None end",
    "with z = consume s do None end",
    "with z = a do None end",
    "with z = i do None end",
    "with z = u do None end",
    "with (z, w) = (r, consume x) do z.dispose(); w.dispose() end",
    "with (z, w) = (x, r) do z.dispose(); w.dispose() end",
    "with z = (x, r) do None end",
    "with (z, (w, d)) = (r, (r, x)) do {() => w.dispose()}() end",
    "with (z, (w, d)) = (r, (x, r)) do None end",
    "with ((z, w), d) = ((if cond then (x, r) else (r, r) end), r) "
      "do None end",
    "with (z, w) = (if cond then (x, r) else (r, r) end) do None end",
    "with (z, w) = (if cond then (r, r) else (x, r) end) do None end",
    "with (z, w) = (ifdef debug then (x, r) else (r, r) end) do None end",
    "with (z, w) = (ifdef debug then (r, r) else (x, r) end) do None end",
    "with (z, w) = (ifdef debug then (r, r) elseif linux then (x, r) "
      "else (r, r) end) do None end",
    "with (z, w) = (try (x, r) else (r, r) end) do None end",
    "with (z, w) = (try if cond then error end; (r, r) else (x, r) end) "
      "do None end",
    "with (z, w) = (try u_tup as (R iso, R ref) else (r, r) end) do None end",
    "with (z, w) = (match cond | true => (x, r) else (r, r) end) do None end",
    "with (z, w) = (match cond | true => (r, r) else (x, r) end) do None end",
    "with (z, w) = recover (R, v) end do None end",
    "with (z, w) = recover (v, x) end do None end",
    "with (z, w) = (with d = r do (R.make_iso(), r) end) do None end",
    "with (z, w) = (try (R.make_iso(), r) then None end) do None end",
    "with (z, w) = (try if cond then error end; (q, r) "
      "else (R.make_iso(), r) then None end) do None end",
    "with (z, w) = (while cond do (R.make_iso(), r) else (q, r) end) "
      "do None end",
    "with (z, w) = (repeat (R.make_iso(), r) until true end) do None end",
    "with (z, w) = (while cond do try if cond then break (R.make_iso(), r) "
      "end; (q, r) then None end else (q, r) end) do None end",
    "with (z, w) = (while cond do with d = r do break (R.make_iso(), r) end "
      "else (q, r) end) do None end",
    "with (z, w) = (while cond do (r, r) else (x, r) end) do None end",
    "with (z, w) = (while cond do break (x, r) else (r, r) end) do None end",
    "with (z, w) = (while if cond then break (x, r) else true end do (r, r) "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "break (if cond then break (x, r) end; (r, r)) "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "try (r, r) then if cond then break (x, r) end end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "try if cond then break (x, r) else error end else (r, r) end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "try if cond then error end; (r, r) else break (x, r) end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "(while true do (r, r) else break (x, r) end) "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "(repeat if cond then break end; (r, r) until true "
      "else break (x, r) end) "
      "else (r, r) end) do None end",
    "with (z, w) = (repeat break (x, r) until true end) do None end",
    "with (z, w) = (repeat (r, r) until if cond then break (x, r) else true "
      "end end) do None end",
    "with (z, w) = (repeat if cond then break end; (r, r) until true "
      "else (x, r) end) do None end",
    "with (z, w) = (for _ in _Iter do (r, r) else (x, r) end) do None end",
    "with (z, w) = (for _ in _Iter do break (x, r) else (r, r) end) "
      "do None end",
    "with (z, w) = (for _ in _Iter do (R.make_iso(), r) else (q, r) end) "
      "do None end",
    "with (z, w) = (iftype A <: R #send then (p, r) else (r, r) end) "
      "do None end",
    "with (z, w) = (iftype A <: R #share then (r, r) else (x, r) end) "
      "do None end",
    "with z = r, w = x do w.dispose() end",
    "iftype A <: R #send then with z = p do None end end"})
  {
    SCOPED_TRACE(block);
    TearDown();
    SetUp();

    std::string src = std::string(decls) + block;
    const char* errs[] = {"the initialiser of a with block can't be iso or trn",
      NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
  }
}

TEST_F(WithTest, InitialiserThatCantBeIsoOrTrnAllowed)
{
  const char* decls =
    "class R\n"
    "  new ref create() => None\n"
    "  new iso make_iso() => None\n"
    "  fun tag dispose() => None\n"
    "class Q\n"
    "  fun tag dispose() => None\n"
    "class _Iter\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): None => None\n"
    "class C[A: R #any, S: R #read, I: R iso]\n"
    "  let a: A\n"
    "  embed r': R = R\n"
    "  new create(a': A) => a = consume a'\n"
    "  fun make_iso_pair(): (R iso^, R ref) => (R.make_iso(), R)\n"
    "  fun f(p: A!, s: S, x: R iso, t: R tag, r: R ref, v: R val, i: I, "
    "n: A, u_iso_tup: ((R iso, R ref) | None), cond: Bool) =>\n"
    "    ";

  for(const char* block : {
    "with z = R do None end",
    "with z = r do None end",
    "with z = r' do None end",
    "with z = t do None end",
    "with z = p do None end",
    "with z = s do None end",
    "with z = consume ref x do None end",
    "with z = (let q = x; q) do None end",
    "with z = (if cond then R.make_iso() else r end) do None end",
    "with z = (if cond then r else R.make_iso() end) do None end",
    "with z = (ifdef debug then R.make_iso() else r end) do None end",
    "with z = (if cond then x else t end) do None end",
    "with z = (match cond | true => R.make_iso() else r end) do None end",
    "with z = (match cond | true => r else R.make_iso() end) do None end",
    "with z = (iftype A <: R #share then R.make_iso() else r end) do None end",
    "with z = (iftype A <: R #share then r else R.make_iso() end) do None end",
    "with z = (try if cond then error end; R.make_iso() else r end) "
      "do None end",
    "with z = (try if cond then error end; r else R.make_iso() end) "
      "do None end",
    "with z = (while cond do break R.make_iso() else r end) do None end",
    "with z = (while cond do break r else R.make_iso() end) do None end",
    "with z = (repeat if cond then break R.make_iso() else break end "
      "until true else r end) do None end",
    "with z = (repeat if cond then break end; r until true "
      "else R.make_iso() end) do None end",
    "with (z, w) = ((let q = x; q), r) do None end",
    "with (z, w) = (r, t) do None end",
    "with (z, w) = (if cond then make_iso_pair() else (r, r) end) do None end",
    "with (z, w) = ((if cond then R.make_iso() else r end), r) do None end",
    "with (z, w) = (try u_iso_tup as (R iso, R ref) else (t, r) end) "
      "do None end",
    "with (z, w) = recover tag (x, v) end do None end",
    "with (z, w) = recover (x, v) end do None end",
    "with (z, w) = recover let t': R trn = recover trn R end; (t', v) end "
      "do None end",
    "with (z, w) = (with d = r do (x, r) end) do None end",
    "with (z, w) = (with d = r do (r, x) end) do None end",
    "with (z, w) = (try (x, r) then None end) do None end",
    "with (z, w) = (try (r, x) then None end) do None end",
    "with (z, w) = (try if cond then error end; (r, r) else (x, r) "
      "then None end) do None end",
    "with (z, w) = (try if cond then error end; (r, r) else (r, x) "
      "then None end) do None end",
    "with (z, w) = (while cond do (x, r) else (r, r) end) do None end",
    "with (z, w) = (while cond do (r, x) else (r, r) end) do None end",
    "with (z, w) = (repeat (x, r) until true end) do None end",
    "with (z, w) = (repeat (r, x) until true end) do None end",
    "with (z, w) = (for _ in _Iter do (x, r) else (r, r) end) do None end",
    "with (z, w) = (for _ in _Iter do (r, x) else (r, r) end) do None end",
    "with (z, w) = (for _ in _Iter do with d = r do break (x, r) end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do try if cond then break (x, r) end; (r, r) "
      "then None end else (r, r) end) do None end",
    "with (z, w) = (while cond do try if cond then break (r, x) end; (r, r) "
      "then None end else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "try if cond then break (x, r) else error end else (r, r) then None end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "try if cond then error end; (r, r) else break (x, r) then None end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do with d = r do break (x, r) end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do with d = r do break (r, x) end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do with d = r do "
      "try if cond then break (x, r) else error end else (r, r) end end "
      "else (r, r) end) do None end",
    "with (z, w) = (while try if cond then break (x, r) end; true "
      "then None end do (r, r) else (r, r) end) do None end",
    "with (z, w) = (repeat (r, r) until try if cond then break (x, r) end; "
      "true then None end end) do None end",
    "with (z, w) = (repeat with d = r do break (x, r) end until true end) "
      "do None end",
    "with (z, w) = (while cond do "
      "try break (if cond then break (x, r) end; (r, r)) then None end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "break (if cond then with d = r do break (x, r) end end; (r, r)) "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "with d = r do (while true do (r, r) else break (x, r) end) end "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do "
      "try (repeat if cond then break end; (r, r) until true "
      "else break (x, r) end) then None end "
      "else (r, r) end) do None end",
    "with (z, w) = (while false do (while true do break (x, r) end); (r, r) "
      "else (r, r) end) do None end",
    "with (z, w) = (while cond do (repeat break (x, r) until true end); "
      "(r, r) else (r, r) end) do None end",
    "with (z, w) = (repeat break (r, r) until if true then break (x, r) "
      "else true end end) do None end",
    "with z = if true then r else t end do None end",
    "let b: this->A! = a; with z = b do None end",
    "iftype A <: R #share then with z = n do None end end",
    // No type is both, so nothing runs this.
    "iftype I <: Q iso then with z = i do None end end",
    "with (z, w) = (iftype I <: Q iso then (i, r) else (r, r) end) "
      "do None end"})
  {
    SCOPED_TRACE(block);
    TearDown();
    SetUp();

    std::string src = std::string(decls) + block;
    DO(test_compile(src.c_str(), "expr"));
  }
}

TEST_F(WithTest, FailedInitialiserIsTheOnlyError)
{
  // The names that it doesn't give a type to aren't errors where they're used.
  const char* src =
    "class R\n"
    "  new ref create() => None\n"
    "  fun tag dispose() => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    with (a, b) = (R, R.g()) do a.dispose(); b.dispose() end";

  const char* errs[] = {"couldn't find 'g' in 'R'", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(WithTest, FailedDestructuringIsTheOnlyError)
{
  // Inferring the type of `a` fails, so `b` doesn't get one either.
  const char* src =
    "class R\n"
    "  new ref create() => None\n"
    "  fun tag dispose() => None\n"
    "class C\n"
    "  fun f() =>\n"
    "    (let a, let b) = R\n"
    "    a.dispose()\n"
    "    b.dispose()";

  const char* errs[] = {"could not infer type of local", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(WithTest, ErrorInABindingIsReportedOnce)
{
  // The binding is copied, because the disposals need it too.
  const char* cases[][2] = {
    {"with x = D, x = D do None end", "can't reuse name 'x'"},
    {"with (a, b) = d do None end", "could not infer type of local"},
    {"with (a, b) = (d, d, d) do None end",
      "right side must be a subtype of left side"}
  };

  for(auto& c : cases)
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(c[0]);
    std::string src = std::string(
      "class val D\n"
      "  new val create() => None\n"
      "  fun dispose() => None\n"
      "primitive P\n"
      "  fun f(d: D) =>\n"
      "    ") + c[0];
    TEST_ERRORS_1(src.c_str(), c[1]);
  }
}
