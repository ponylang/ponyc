#include <gtest/gtest.h>
#include "consumed_field_errors.h"
#include "util.h"

#include <type/cap.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <tuple>
#include <vector>


// Parsing tests regarding expressions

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


class LambdaTest : public PassTest
{
protected:
  // Compiles src to pass, checks that the errors are errs, and checks the line
  // and position of the first error.
  void test_errors_at(const char* src, const char* pass, const char** errs,
    size_t line, size_t pos)
  {
    DO(test_expected_errors(src, pass, errs));

    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    EXPECT_EQ(line, e->line);
    EXPECT_EQ(pos, e->pos);
  }

  // The first node with this id in `ast`, or NULL.
  static ast_t* find_node(ast_t* ast, token_id id)
  {
    if(ast_id(ast) == id)
      return ast;

    for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    {
      ast_t* found = find_node(c, id);

      if(found != NULL)
        return found;
    }

    return NULL;
  }

  // As above, compiling src to expr.
  void test_errors_at(const char* src, const char** errs, size_t line,
    size_t pos)
  {
    DO(test_errors_at(src, "expr", errs, line, pos));
  }

  // Checks the first Info line after the first error: that its text contains
  // info, and that its line and position match. When info is NULL, checks
  // that the first error has no Info line.
  void test_first_info_at(const char* info, size_t line, size_t pos)
  {
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);

    if(info == NULL)
    {
      EXPECT_EQ((void*)NULL, e->frame);
      return;
    }

    ASSERT_NE((void*)NULL, e->frame);
    EXPECT_NE((void*)NULL, strstr(e->frame->msg, info));
    EXPECT_EQ(line, e->frame->line);
    EXPECT_EQ(pos, e->frame->pos);
  }
};


// Lambda tests

TEST_F(LambdaTest, Lambda)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {() => None}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCap)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {iso() => None}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureVariable)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x = \"hi\"\n"
    "    {()(x): String => x}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureExpression)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let y = \"hi\"\n"
    "    {()(x = y): String => x}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureExpressionAndType)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let y = \"hi\"\n"
    "    {()(x: String = y): String => x}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureTypeWithoutExpressionFail)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x = \"hi\"\n"
    "    {()(x: String): String => x}";

  TEST_ERRORS_1(src, "value missing for lambda expression capture");
}


TEST_F(LambdaTest, LambdaCaptureFree)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x = \"hi\"\n"
    "    {(): String => x}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureRefInIso)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x: String ref = String\n"
    "    {(): String ref => x} iso";

  TEST_ERRORS_1(src, "this parameter must be sendable");
}


TEST_F(LambdaTest, LambdaCaptureRefInVal)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x: String ref = String\n"
    "    {(): String ref => x} val";

  TEST_ERRORS_1(src, "this parameter must be sendable");
}


TEST_F(LambdaTest, LambdaCaptureDontcareVariable)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {()(_) => None}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureDontcareExpression)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {()(_ = Foo) => None}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureDontcareExpressionAndType)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {()(_: Foo = Foo) => None}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureDontcareFree)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    {() => _ = None}";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, ObjectCaptureFree)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x = \"hi\"\n"
    "    object\n"
    "      fun apply(): String => x\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, ObjectCaptureRefInActor)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    let x: String ref = String\n"
    "    object\n"
    "      be apply() => x\n"
    "    end";

  TEST_ERRORS_1(src, "this parameter must be sendable");
}

TEST_F(LambdaTest, ObjectSyntaxErrorInMethod)
{
  const char* src =
    "class Foo\n"
    "  fun f() =>\n"
    "    object\n"
    "      fun wrong_syntax() =>\n"
    "        1 + 2 * 4\n"
    "    end";

  TEST_ERRORS_1(src, "Operator precedence is not supported. Parentheses required.");
}


TEST_F(LambdaTest, InferFromArgType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "primitive Test\n"
    "  fun test(fn: Fn) => None\n"
    "  fun apply() =>\n"
    "    test({iso(x: X, y: Y): Z => Z } iso)\n"
    "    test({iso(x: X, y: Y): Z => Z })\n"
    "    test({(x: X, y: Y): Z => Z })\n"
    "    test({(x: X, y: Y) => Z })\n"
    "    test({(x: X, y) => Z })\n"
    "    test({(x, y) => Z })\n"
    "    test({(_, _) => Z })";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromNamedArgType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "primitive Test\n"
    "  fun test(fn: Fn) => None\n"
    "  fun apply() =>\n"
    "    test(where fn = {iso(x: X, y: Y): Z => Z } iso)\n"
    "    test(where fn = {iso(x: X, y: Y): Z => Z })\n"
    "    test(where fn = {(x: X, y: Y): Z => Z })\n"
    "    test(where fn = {(x: X, y: Y) => Z })\n"
    "    test(where fn = {(x: X, y) => Z })\n"
    "    test(where fn = {(x, y) => Z })\n"
    "    test(where fn = {(_, _) => Z })";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromParamType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply(\n"
    "    f1: Fn = {iso(x: X, y: Y): Z => Z } iso,\n"
    "    f2: Fn = {iso(x: X, y: Y): Z => Z },\n"
    "    f3: Fn = {(x: X, y: Y): Z => Z },\n"
    "    f4: Fn = {(x: X, y: Y) => Z },\n"
    "    f5: Fn = {(x: X, y) => Z },\n"
    "    f6: Fn = {(x, y) => Z },\n"
    "    f7: Fn = {(_, _) => Z })\n"
    "  => None\n";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromAssignType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply() =>\n"
    "    let f1: Fn = {iso(x: X, y: Y): Z => Z } iso\n"
    "    let f2: Fn = {iso(x: X, y: Y): Z => Z }\n"
    "    let f3: Fn = {(x: X, y: Y): Z => Z }\n"
    "    let f4: Fn = {(x: X, y: Y) => Z }\n"
    "    let f5: Fn = {(x: X, y) => Z }\n"
    "    let f6: Fn = {(x, y) => Z }\n"
    "    let f7: Fn = {(_, _) => Z }";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferCapabilityFromViewpointAdaptedType)
{
  // Without a written capability, a lambda gets the most general one that fits
  // the expected type. Each value captures something, because a lambda without a
  // capture is a primitive. `method` is what `f` is declared with.
  struct
  {
    const char* entity;
    const char* method;
    const char* type;
    token_id cap;
  } const cases[] = {
    {"class", "fun ref", "val->({(U8): U8} ref)", TK_VAL},
    {"class", "fun ref", "val->({(U8): U8} iso)", TK_VAL},
    {"class", "fun ref", "val->({(U8): U8} tag)", TK_TAG},
    {"class", "fun ref", "box->({(U8): U8} ref)", TK_BOX},
    {"class", "fun ref", "box->({(U8): U8} val)", TK_VAL},
    {"class", "fun ref", "ref->({(U8): U8} trn)", TK_TRN},
    {"class", "fun ref", "ref->({(U8): U8} ref)", TK_REF},
    {"class", "fun ref", "val->box->({(U8): U8} ref)", TK_VAL},
    {"class", "fun ref", "val->Fn", TK_VAL},
    {"class", "fun ref", "ViewedFn", TK_VAL},
    {"class", "fun ref", "val->({(U8): U8} ref | None)", TK_VAL},
    {"class", "fun ref", "val->({(U8): U8} ref | {(U8, U8): U8} ref)", TK_VAL},
    {"class", "fun box", "this->({(U8): U8} iso)", TK_ISO},
    {"class", "fun box", "this->({(U8): U8} ref)", TK_TRN},
    {"class", "fun box", "this->Fn", TK_TRN},
    {"class", "fun box", "this->({(U8): U8} ref | None)", TK_TRN},
    {"class", "fun box", "(this->Fn | None)", TK_TRN},
    {"class", "fun box", "(this->Fn | {(U8, U8): U8} box)", TK_TRN},
    {"class[A: Con #read]", "fun box", "A->Fn", TK_TRN},
    {"class[A: Con #read]", "fun box", "A->({(U8): U8} box)", TK_VAL},
    {"class", "fun box", "this->({(U8): U8} box)", TK_VAL},
    {"class", "fun box", "this->({(U8): U8} val)", TK_VAL},
    {"class", "fun box", "this->({(U8): U8} tag)", TK_TAG},
    {"primitive", "fun box", "this->({(U8): U8} ref)", TK_TRN},
    // No type argument fits A, so the viewpoint gives no capability, and the
    // lambda gets its default.
    {"class[A: (C ref & Other ref)]", "fun box", "A->({(U8): U8} box)",
      TK_REF},
    {"primitive", "fun box", "this->({(U8): U8} box)", TK_VAL},
    {"primitive", "fun box", "this->({(U8): U8} val)", TK_VAL},
    {"primitive", "fun box", "this->({(U8): U8} tag)", TK_TAG}};

  for(auto& c : cases)
  {
    std::string entity = c.entity;
    size_t bracket = std::min(entity.find('['), entity.size());

    for(const char* value : {"{(x)(y = U8(1)) => x + y}", "c~id()"})
    {
      std::string src = std::string(
        "class C\n"
        "  fun tag id(x: U8): U8 => x\n"
        "class Other\n"
        "type Fn is {(U8): U8} ref\n"
        "type ViewedFn is val->Fn\n") +
        entity.substr(0, bracket) + " Test" + entity.substr(bracket) + "\n"
        "  " + c.method + " f(c: C tag) =>\n"
        "    let l: " + c.type + " = " + value + "\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      ast_t* assign = find_node(module, TK_ASSIGN);
      ASSERT_NE(nullptr, assign);
      ast_t* type = ast_type(ast_childidx(assign, 1));
      ASSERT_NE(nullptr, type);
      ASSERT_EQ(TK_NOMINAL, ast_id(type));
      EXPECT_STREQ(token_id_desc(c.cap), token_id_desc(type_cap(type)));
    }
  }
}


// `this->Fn` gives the capability trn, and Fn gives ref. So the lambda gets
// nothing from them, unless it has one that only one of them takes, or that
// both take. A partial application gets its default, which is ref here.
TEST_F(LambdaTest, InferFromTypesThatGiveDifferentCapabilities)
{
  for(const char* type : {"(this->Fn | Fn)", "(Fn | this->Fn)", "(A->Fn | Fn)"})
  {
    static const struct { const char* value; const char* error; } cases[] =
    {
      {"{(x)(y = U8(1)) => x + y}",
        "a lambda parameter must specify a type or be inferable from context"},
      {"{(x)(y = U8(1)) => x + y} ref", NULL},
      {"{(x)(y = U8(1)) => x + y} trn", NULL},
      {"c~id()", NULL}
    };

    for(const auto& c : cases)
    {
      std::string src =
        "class C\n"
        "  fun tag id(x: U8): U8 => x\n"
        "type Fn is {(U8): U8} ref\n"
        "class T[A: Con #read]\n"
        "  fun f(c: C tag) =>\n"
        "    let l: " + std::string(type) + " = " + c.value + "\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }
}


TEST_F(LambdaTest, WrittenCapabilityStaysWithViewpointAdaptedType)
{
  // A lambda with a written capability only gets its types from the context.
  for(const char* cap : {"trn", "val"})
  {
    for(const char* origin : {"this", "A"})
    {
      std::string src = std::string("class T[A: Con #read]\n  fun f(): ") +
        origin + "->({(U8): U8} box | {(U8, U8): U8} box) =>\n"
        "    {(x) => x} " + cap + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(LambdaTest, WrittenCapabilityFiltersUnionWithViewpoint)
{
  // Union inference compares a lambda's effective capability against each
  // candidate's viewpoint-adapted capability. Capture-free box and tag
  // lambdas become primitives with val capability.
  static const struct
  {
    const char* a;
    const char* b;
    const char* lambda;
  } cases[] =
  {
    // ref does not fit this->ref in fun box (which requires trn).
    {"this->{(U8): U8} ref", "{(U16): U16} ref",
      "{(x) => let z: U16 = x; z} ref"},
    // Non-this viewpoint origin (val->ref is val, which ref does not fit).
    {"val->{(U8): U8} ref", "{(U16): U16} ref",
      "{(x) => let z: U16 = x; z} ref"},
    // Capture-free box and tag lambdas become val, fitting this->box.
    {"this->{(U8): U8} box", "{(U16): U16} ref",
      "{(x) => let z: U8 = x; z} box"},
    {"this->{(U8): U8} box", "{(U16): U16} ref",
      "{(x) => let z: U8 = x; z} tag"},
    // Dontcare capture creates no field, so the lambda still becomes val.
    {"this->{(U8): U8} box", "{(U16): U16} ref",
      "{(x)(_ = y) => let z: U8 = x; z} box"},
    // Shadowing local does not capture outer y, so it still becomes val.
    {"this->{(U8): U8} box", "{(U16): U16} ref",
      "{(x) => let y: U8 = x; y} box"},
    // Build-flag name in ifdef does not capture outer debug.
    {"this->{(U8): U8} box", "{(U16): U16} ref",
      "{(x) => ifdef debug then None end; let z: U8 = x; z} box"},
    // Explicit non-dontcare capture keeps box/tag, dropping this->box.
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x)(y) => let z: U16 = x; y} box"},
    {"this->{(U8): U8} box", "{(U16): U16} tag",
      "{(x)(y) => let z: U16 = x; y} tag"},
    // Implicit free-variable capture keeps box, dropping this->box.
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x) => let z: U16 = x; y} box"},
    // Nested lambda implicit and explicit captures force outer capture of y.
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x) => {() => y}; let z: U16 = x; z} box"},
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x) => {()(y) => None}; let z: U16 = x; z} box"},
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x) => {()(a = y) => None}; let z: U16 = x; z} box"},
    // Nested object literal capturing y in field init or method body.
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x) => object let a: U16 = y end; let z: U16 = x; z} box"},
    {"this->{(U8): U8} box", "{(U16): U16} box",
      "{(x) => object fun m() => y end; let z: U16 = x; z} box"},
    // Capture-free box lambda becomes val and matches a plain val candidate.
    {"{(U8): U8} val", "{(U16): U16} ref",
      "{(x) => let z: U8 = x; z} box"}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src =
        "class C\n"
        "  fun box f() =>\n"
        "    let y: U16 = 1\n"
        "    let debug: U16 = 1\n"
        "    let l: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") = " + c.lambda + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }

  // trn fits both this->ref and ref in fun box, and capture-free box/tag
  // lambdas become val so they fit both box and val; all stay ambiguous.
  static const struct
  {
    const char* a;
    const char* b;
    const char* lambda;
  } ambiguous[] =
  {
    {"this->{(U8): U8} ref", "{(U16): U16} ref", "{(x) => x} trn"},
    {"{(U8): U8} box", "{(U16): U16} val", "{(x) => x} box"},
    {"{(U8): U8} box", "{(U16): U16} val", "{(x) => x} tag"}
  };

  for(const auto& c : ambiguous)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src =
        "class C\n"
        "  fun box f() =>\n"
        "    let l: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") = " + c.lambda + "\n";
      const char* errs[] = {
        "a lambda parameter must specify a type or be inferable from context",
        NULL
      };
      const char* frame0[] = {
        "this lambda interface is inferred, but it's not the only one",
        "this lambda interface is inferred, but it's not the only one",
        NULL
      };
      const char** frames[] = {frame0, NULL};
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
    }
  }
}


TEST_F(LambdaTest, InferFromLambdaCaptureType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply() =>\n"
    "    {()(fn: Fn = {iso(x: X, y: Y): Z => Z } iso) => None }\n"
    "    {()(fn: Fn = {iso(x: X, y: Y): Z => Z }) => None }\n"
    "    {()(fn: Fn = {(x: X, y: Y): Z => Z }) => None }\n"
    "    {()(fn: Fn = {(x: X, y: Y) => Z }) => None }\n"
    "    {()(fn: Fn = {(x: X, y) => Z }) => None }\n"
    "    {()(fn: Fn = {(x, y) => Z }) => None }\n"
    "    {()(fn: Fn = {(_, _) => Z }) => None }";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromReturnType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun f1(): Fn => {iso(x: X, y: Y): Z => Z } iso\n"
    "  fun f2(): Fn => {iso(x: X, y: Y): Z => Z }\n"
    "  fun f3(): Fn => {(x: X, y: Y): Z => Z }\n"
    "  fun f4(): Fn => {(x: X, y: Y) => Z }\n"
    "  fun f5(): Fn => {(x: X, y) => Z }\n"
    "  fun f6(): Fn => {(x, y) => Z }\n"
    "  fun f7(): Fn => {(_, _) => Z }";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromEarlyReturnType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply(u: U8): Fn =>\n"
    "    if u == 1 then return {iso(x: X, y: Y): Z => Z } iso end\n"
    "    if u == 2 then return {iso(x: X, y: Y): Z => Z } end\n"
    "    if u == 3 then return {(x: X, y: Y): Z => Z } end\n"
    "    if u == 4 then return {(x: X, y: Y) => Z } end\n"
    "    if u == 5 then return {(x: X, y) => Z } end\n"
    "    if u == 6 then return {(x, y) => Z } end\n"
    "    {(_, _) => Z }";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromCallToCallableObject)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply(callable: {(Fn)}) =>\n"
    "    callable({iso(x: X, y: Y): Z => Z } iso)\n"
    "    callable({iso(x: X, y: Y): Z => Z })\n"
    "    callable({(x: X, y: Y): Z => Z })\n"
    "    callable({(x: X, y: Y) => Z })\n"
    "    callable({(x: X, y) => Z })\n"
    "    callable({(x, y) => Z })\n"
    "    callable({(_, _) => Z })";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromArrayElementType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply(): Array[Fn] =>\n"
    "    [as Fn:\n"
    "      {iso(x: X, y: Y): Z => Z } iso\n"
    "      {iso(x: X, y: Y): Z => Z }\n"
    "      {(x: X, y: Y): Z => Z }\n"
    "      {(x: X, y: Y) => Z }\n"
    "      {(x: X, y) => Z }\n"
    "      {(x, y) => Z }\n"
    "      {(_, _) => Z }\n"
    "    ]";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromInferredArrayElementType)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply(): Array[Fn] =>\n"
    "    [\n"
    "      {iso(x: X, y: Y): Z => Z } iso\n"
    "      {iso(x: X, y: Y): Z => Z }\n"
    "      {(x: X, y: Y): Z => Z }\n"
    "      {(x: X, y: Y) => Z }\n"
    "      {(x: X, y) => Z }\n"
    "      {(x, y) => Z }\n"
    "      {(_, _) => Z }\n"
    "    ]";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferThroughDeeplyNestedExpressions)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test[A: Any val]\n"
    "  fun apply(): Fn =>\n"
    "    if true then\n"
    "      ifdef linux then\n"
    "        {(_, _) => Z }\n"
    "      elseif osx then\n"
    "        {(_, _) => Z }\n"
    "      else\n"
    "        iftype A <: X then\n"
    "          {(_, _) => Z }\n"
    "        elseif A <: Y then\n"
    "          {(_, _) => Z }\n"
    "        elseif A <: Z then\n"
    "          {(_, _) => Z }\n"
    "        else\n"
    "          {(_, _) => Z }\n"
    "        end\n"
    "      end\n"
    "    else\n"
    "      while false do\n"
    "        if false then break {(_, _) => Z } end\n"
    "        match true\n"
    "        | true => {(_, _) => Z }\n"
    "        | false =>\n"
    "          repeat\n"
    "            if false then break end\n"
    "            if false then break {(_, _) => Z } end\n"
    "            {(_, _) => Z }\n"
    "          until true else {(_, _) => Z } end\n"
    "        end\n"
    "      else\n"
    "        try error else {(_, _) => Z } end\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferThroughComplexTypes)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is {iso(X, Y): Z} iso\n"

    "class Test\n"
    "  fun apply() =>\n"
    "    let f1: (Fn, U8) = ({(_, _) => Z }, 0)\n"
    "    let f2: (X | (Fn, U8)) = ({(_, _) => Z }, 0)\n"
    "    let f3: this->(Fn, U8) = ({(_, _) => Z }, 0)";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferThroughComplexTypesWithTypeArgs)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"
    "type Fn is FnGeneric[X, Y, Z]\n"
    "interface iso FnGeneric[A, B, C]\n"
    "  fun iso apply(a: A, b: B): C\n"

    "class Test\n"
    "  fun apply() =>\n"
    "    let f1: (Fn, U8) = ({(_, _) => Z }, 0)\n"
    "    let f2: (X | (Fn, U8)) = ({(_, _) => Z }, 0)\n"
    "    let f3: this->(Fn, U8) = ({(_, _) => Z }, 0)";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromUnambiguousLambdaChoices)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"

    "class Test\n"
    "  fun apply() =>\n"
    "    let f1: ({iso(X): Z} iso | {iso(X, Y): Z} iso) = {(_, _) => Z }\n"
    "    let f2: ({iso(X): Z} iso | {iso(X, Y): Z} iso) = {(_) => Z }\n"
    "    let f3: ({(X, Y): Z} ref | {(X, Y): Z} val) = {(_, _) => Z } ref\n"
    "    let f4: ({box(X): Z} ref | {ref(X): Z} ref) = {ref(_) => Z } ref";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, InferFromUnionOfGenericLambdaInterfaces)
{
  // The compiler makes a method for each generic interface. The first three
  // functions each rule one out: by the number of parameters, the receiver
  // capability and the object capability. In `combined`, the lambda writes
  // every type that differs between the two, so they become one, and the lambda
  // gets its capability from that. In `both`, their capabilities differ, so
  // both remain.
  const char* src =
    "interface val One[A]\n"
    "  fun apply(a: A): None\n"
    "interface val Two[A]\n"
    "  fun apply(a: A, b: A): None\n"
    "interface ref RefFun[A]\n"
    "  fun ref apply(a: A): None\n"
    "interface iso Iso[A]\n"
    "  fun apply(a: A): None\n"
    "class C\n"
    "  fun count() =>\n"
    "    let f: (One[U8] | Two[U8]) = {(a) => None}\n"
    "  fun receiver() =>\n"
    "    let f: (One[U8] | RefFun[U8]) = {ref(a) => None}\n"
    "  fun object_cap() =>\n"
    "    let f: (One[U8] | Iso[U8]) = {(a) => None} val\n"
    "  fun both() =>\n"
    "    let f: (One[U8] | RefFun[U8]) = {(a: U8): None => None}\n"
    "  fun combined(k: U8) =>\n"
    "    let f: (One[U8] | One[U16]) = {(a: (U8 | U16)): None => k; None}\n";

  TEST_COMPILE(src);
}


// A partial lambda can only be a type with a partial method.
TEST_F(LambdaTest, InferForPartialLambdaFromPartialLambdaType)
{
  static const struct { const char* a; const char* b; const char* lambda; }
    cases[] =
  {
    {"{(U16): U16} val", "{(U8): U8 ?} val", "{(x) ? => x + U8(1)}"},
    {"{(U16): U16} val", "{(U8) ?} val", "{(x) ? => let y: U8 = x; error}"},
    // Only the type that isn't partial has two parameters.
    {"{(U16, U8): U16} val", "{(U8): U8 ?} val",
      "{(x, y: U8 = 1) ? => x + y}"},
    // The lambda gets its capability from the type.
    {"{(U16): U16} ref", "{(U8): U8 ?} val", "P~partial(1)"}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src = "primitive P\n"
        "  fun partial(a: U8, b: U8): U8 ? => error\n"
        "  fun f() =>\n"
        "    let l: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") = " + c.lambda + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }

  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({(U16): U16} val | {(U8): U8 ?} val) = {(x) => U8(1)}\n",
    "a lambda parameter must specify a type or be inferable from context");

  TearDown();
  SetUp();

  // No type is partial, so the error names the ones that there are.
  const char* errs[] =
    {"a lambda parameter must specify a type or be inferable from context",
      NULL};
  const char* frame[] = {
    "the lambda can't be this type, because its method isn't partial",
    "the lambda can't be this type, because its method isn't partial",
    NULL
  };
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({(U16): U16} val | {(U8): U8} val) = {(x) ? => error}\n",
    "expr", errs, frames));
}


// A type that the lambda can't be, by the name of its method, by a capability,
// by a written parameter type, or by the number of type parameters, doesn't
// count, also if it's the only one with as many parameters as the lambda.
TEST_F(LambdaTest, InferFromUnionWithATypeThatTheLambdaCantBe)
{
  static const struct { const char* a; const char* b; const char* lambda; }
    cases[] =
  {
    {"Foo", "{(U8): U8} val", "{(x) => x + U8(1)}"},
    {"Foo", "{(U8): U8} val", "{foo(x) => let y: U16 = x; y}"},
    {"{(U16, U8): U16} iso", "{(U8): U8} val",
      "{(x, y: U8 = 1) => x + y} val"},
    {"{box(U16, U8): U16} ref", "{ref(U8): U8} ref",
      "{ref(x, y: U8 = 1) => x + y}"},
    {"{[X: Any val](U16, U8): U16} val", "{(U8): U8} val",
      "{(x, y: U8 = 1) => x + y}"},
    {"{(U16): U16} val", "{(U8, U8): U8} val", "{(x: U8, y: U8 = 1) => x + y}"}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src = "interface val Foo\n"
        "  fun foo(x: U16): U16\n"
        "primitive P\n"
        "  fun f() =>\n"
        "    let l: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") = " + c.lambda + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }

  // The one that is partial has another name, so the lambda can't be either.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({foo(U8): U8 ?} val | {(U8): U8} val) = {(x) ? => error}\n",
    "a lambda parameter must specify a type or be inferable from context");
}


// When a lambda or partial application with trailing default parameters matches
// candidates with different parameter counts, exact parameter count does not
// break ties between them.
TEST_F(LambdaTest, InferFromUnionDoesNotPreferExactParamCount)
{
  // Both candidates match and agree on omitted types.
  for(int order = 0; order < 2; order++)
  {
    std::string a = "{(U8): U8} val";
    std::string b = "{(U8, U8): U8} val";
    std::string src = "primitive P\n"
      "  fun f() =>\n"
      "    let l: (" + (order ? b : a) + " | " + (order ? a : b) + ") =\n"
      "      {(x, y: U8 = 1) => x + y}\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }

  // Omitted parameter type disagrees across arities.
  for(int order = 0; order < 2; order++)
  {
    std::string a = "{(U16): U16} val";
    std::string b = "{(U8, U8): U8} val";
    std::string src = "primitive P\n"
      "  fun f() =>\n"
      "    let l: (" + (order ? b : a) + " | " + (order ? a : b) + ") =\n"
      "      {(x, y: U8 = 1) => x + y}\n";
    const char* errs[] = {
      "a lambda parameter must specify a type or be inferable from context",
      NULL
    };
    const char* frame0[] = {
      "this lambda interface is inferred, but it's not the only one",
      "this lambda interface is inferred, but it's not the only one",
      NULL
    };
    const char** frames[] = {frame0, NULL};
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }

  // Omitted return type disagrees across arities; defaults to None and fails.
  for(int order = 0; order < 2; order++)
  {
    std::string a = "{(U8): U16} val";
    std::string b = "{(U8, U8): U8} val";
    std::string src = "primitive P\n"
      "  fun f() =>\n"
      "    let l: (" + (order ? b : a) + " | " + (order ? a : b) + ") =\n"
      "      {(x: U8, y: U8 = 1) => x + y}\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  }

  // Capturing partial application with a trailing callee default: compiles when
  // object capabilities match across arities, and fails subtyping otherwise.
  for(int order = 0; order < 2; order++)
  {
    std::string a = "{(U8): U8} val";
    std::string b_ok = "{(U8, U8): U8} val";
    std::string b_bad = "{(U8, U8): U8} iso";
    std::string prelude =
      "class val C\n"
      "  let _n: U8 = 1\n"
      "  fun f(x: U8, y: U8 = 1): U8 => x + y + _n\n"
      "primitive P\n"
      "  fun g(c: C) =>\n"
      "    let l: (";
    {
      std::string ok_src = prelude + (order ? b_ok : a) + " | " +
        (order ? a : b_ok) + ") = c~f()\n";
      SCOPED_TRACE(ok_src);
      TearDown();
      SetUp();
      DO(test_compile(ok_src.c_str(), "expr"));
    }
    {
      std::string bad_src = prelude + (order ? b_bad : a) + " | " +
        (order ? a : b_bad) + ") = c~f()\n";
      SCOPED_TRACE(bad_src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(bad_src.c_str(),
        "right side must be a subtype of left side");
    }
  }
}


// The lambda can get types from both interfaces only if their type parameters
// admit the same types, and code can construct the same ones.
TEST_F(LambdaTest, InferFromUnionOfInterfacesWithGenericMethods)
{
  static const struct { const char* a; const char* b; const char* lambda;
    bool ok; } cases[] =
  {
    {"[X: Make val]", "[X: Make val]", "[Z: Make val]", true},
    {"[X: (U8 | U16)]", "[X: (U16 | U8)]", "[Z: (U8 | U16)]", true},
    {"[X: Has[X] val]", "[X: Has[X] val]", "[Z: Has[Z] val]", true},
    {"[X]", "[X]", "[Z]", true},
    {"[X: Any val, Y: X]", "[X: Any val, Y: X]", "[Z: Any val, V: Z]", true},
    {"[X: U8]", "[X: U16]", "[Z: U8]", false},
    {"[X: Make val]", "[X: Any val]", "[Z: Any val]", false},
    {"[X: (U8 | U8)]", "[X]", "[Z: (U8 | U8)]", false},
    {"[X: Any val, Y: X]", "[X: Any val, Y: Any val]",
      "[Z: Any val, V: Any val]", false},
    // Code can only construct the X of one of them.
    {"[X: Make val]", "[X: (Make val | Make val)]", "[Z: Make val]", false}
  };

  for(const auto& c : cases)
  {
    for(const char* type : {"(A | B)", "(B | A)", "(A | B | A2)",
      "(A2 | B | A)"})
    {
      // The results keep each interface from being a subtype of the other one.
      std::string src =
        "interface val Make\n"
        "  new val create()\n"
        "interface Has[T]\n"
        "  fun has(t: T): Bool\n"
        "interface val A\n"
        "  fun apply" + std::string(c.a) + "(x: X, y: U8): (U8 | U16)\n"
        "interface val A2\n"
        "  fun apply" + c.a + "(x: X, y: U8): (U8 | U64)\n"
        "interface val B\n"
        "  fun apply" + c.b + "(x: X, y: U8): (U8 | U32)\n"
        "primitive P\n"
        "  fun f() =>\n"
        "    let l: " + type + " = {" + c.lambda + "(x, y): U8 => y}\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.ok)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERRORS_1(src.c_str(),
          "a lambda parameter must specify a type or be inferable from "
          "context");
      }
    }
  }

  // The lambda leaves out only the result type.
  for(const char* type : {"(A | B)", "(B | A)"})
  {
    std::string src =
      "interface val A\n"
      "  fun apply[X: U8](x: X, y: (U8 | U16)): U8\n"
      "interface val B\n"
      "  fun apply[X: Any val](x: X, y: (U8 | U32)): U8\n"
      "primitive P\n"
      "  fun f() =>\n"
      "    let l: " + std::string(type) +
      " = {[Z: Any val](x: Z, y: (U8 | U16 | U32)) => U8(1)}\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");
  }

  TearDown();
  SetUp();

  // The lambda leaves out only its capability, which is that of both.
  TEST_COMPILE(
    "interface val A\n"
    "  fun apply[X: U8](x: X): (U8 | U16)\n"
    "interface val B\n"
    "  fun apply[X: Any val](x: X): (U8 | U32)\n"
    "primitive P\n"
    "  fun f(k: U8) =>\n"
    "    let l: (A | B) = {[Z: Any val](x: Z): U8 => k}\n");
}


// In the iftype, A is F64, so S[A] is more specific than S[F64]. A union can't
// have two structs, but the lambda can take the more specific one.
TEST_F(LambdaTest, InferTheMoreSpecificTypeInAnIftype)
{
  for(const char* type : {"{(S[A]): U8} val | {(S[F64]): U8} val",
    "{(S[F64]): U8} val | {(S[A]): U8} val"})
  {
    std::string src =
      "struct S[X: Any val]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    iftype A <: F64 then\n"
      "      let l: (" + std::string(type) + ") = {(x) => 1}\n"
      "      let a: (Array[S[A]] | Array[S[F64]]) = []\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// In the iftype, T[A, A] is more specific than the other two structs, and those
// can't be compared. So the methods of X and Y can only be joined after one of
// them is joined with that of Z.
TEST_F(LambdaTest, InferFromTypesThatOnlyAThirdOneJoins)
{
  std::vector<std::string> types = {"{(T[A, F64], T[A, A]): U8} val",
    "{(T[F64, A], T[A, F64]): U8} val", "{(T[A, A], T[F64, A]): U8} val"};
  std::vector<std::string> elements = {"Array[(T[A, F64], T[A, A])]",
    "Array[(T[F64, A], T[A, F64])]", "Array[(T[A, A], T[F64, A])]"};
  std::vector<size_t> order = {0, 1, 2};

  do
  {
    std::string src =
      "struct T[X: Any val, Y: Any val]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    iftype A <: F64 then\n"
      "      let l: (" + types[order[0]] + " | " + types[order[1]] + " | " +
      types[order[2]] + ") = {(x, y) => 1}\n"
      "      let a: (" + elements[order[0]] + " | " + elements[order[1]] +
      " | " + elements[order[2]] + ") = []\n"
      "    end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  } while(std::next_permutation(order.begin(), order.end()));
}


// An element of a tuple can have a type from each tuple in the union that has
// as many elements as the tuple expression. The other elements don't rule a
// tuple out, and the order of the tuples doesn't matter.
TEST_F(LambdaTest, InferInATupleFromUnionOfTuples)
{
  const char* no_type =
    "a lambda parameter must specify a type or be inferable from context";

  static const struct { const char* a; const char* b; const char* value;
    const char* error; } cases[] =
  {
    // Different tuples that give the same type.
    {"(U8, {(U8): U8} val)", "(U16, {(U8): U8} val)", "(n, {(x) => x + n})",
      NULL},
    // The lambda can only have the type in one of them.
    {"(U8, {(U8): U8} val)", "(U8, {(U8, U8): U8} val)",
      "(n, {(x, y) => x + y})", NULL},
    {"(U8, {(U8): U8} val)", "(U8, {(U16): U8 ?} val)",
      "(n, {(x) ? => let y: U16 = x; error})", NULL},
    {"(U8, U16)", "(U8, {(U8): U8} val)", "(n, {(x) => x + n})", NULL},
    {"(U8, {(U8): U8} val)", "(U8, {(U16): U8} val, U8)", "(n, {(x) => x + n})",
      NULL},
    // The other tuple has no lambda type.
    {"(U8, {(U8): U8} val)", "(None, Any val)", "(n, {(x) => x + n})", NULL},
    {"((U8, {(U8): U8} val), U8)", "((None, Any val), U8)",
      "((n, {(x) => x + n}), n)", NULL},
    {"((U8, {(U8): U8} val), U8)", "((U8, Any val), None)",
      "((n, {(x) => x + n}), n)", NULL},
    // The result type in the other tuple is a supertype.
    {"(U8, {(U8): U8} val)", "(None, {(U8): (U8 | None)} val)",
      "(n, {(x): U8 => x + n})", NULL},
    // The result type is that of the lambda type, and not one that fits Any.
    {"(U8, {(U8): U8} val)", "(None, Any val)", "(None, {(x: U8) => None})",
      "function body isn't the result type"},
    {"(U8, {(U8): U8} val)", "(None, Any val)",
      "(None, {(x: U8): None => None})", NULL},
    // The result types differ, or the capabilities.
    {"(U8, {(U8): U8} val)", "(None, {(U8): U16} val)", "(n, {(x: U8) => x})",
      "right side must be a subtype of left side"},
    {"(U8, {(U8): U8} val)", "(None, {(U8): U16} val)",
      "(n, {(x: U8): U8 => x + n})", NULL},
    {"(U8, {(U8): U8} val)", "(None, {(U8): U8} ref)",
      "(n, {(x) => x + n} val)", NULL},
    // Equivalent types, beside structs that can't be joined.
    {"(S[W], {(W): U8} val)", "(S[H], {(H): U8} val)",
      "(S[W], {(x) => x.area(1, 2)})", NULL},
    {"(S[W], {(W): U8} val)", "(S[H], {(H): U8} val)",
      "(S[W], {(x) => x.area(where w = 1, h = 2)})", "can't pass 'w' by name"},
    // The parameter could have either type.
    {"(U8, {(U8): U8} val)", "(U8, {(U16): U8} val)", "(n, {(x) => n})",
      no_type},
    {"(U8, {(U8): U8} val)", "(None, {(U16): U8} val)", "(n, {(x) => n})",
      no_type},
    {"(U8, {(U8): U8} val)", "(None, {(U16): U8} val)", "(n, {(x: U8) => x})",
      NULL},
    // The parameter with a lambda type doesn't rule out a type, but `x` does.
    {"(U8, {({(U8)} val, U8): U8} val)", "(None, {({(U8)} val, U16): U16} val)",
      "(n, {(f: {(U8)} val, x: U8) => x})", NULL},
    // The parameter takes more than the argument.
    {"(U8, {(U8): U8} val)", "(None, {(None): U16} val)",
      "(n, {(x: (U8 | U16)) => n})", NULL},
    // The parameter of a bare lambda has to have the type of the argument.
    {"(U8, @{(U8): U16})", "(U8, @{((U8 | U16)): U8})",
      "(n, @{(x: (U8 | U16)) => U8(1)})", NULL},
    {"(U8, @{(U8): U8})", "(U8, @{((U8 | U16)): U16})",
      "(n, @{(x: U8) => U8(1)})", NULL},
    {"(U8, @{(P box): U8})", "(U8, @{((P val | P box)): U16})",
      "(n, @{(x: P box) => U8(1)})", NULL},
    {"(U8, @{(P box): U16})", "(U8, @{((P val | P box)): U8})",
      "(n, @{(x: (P val | P box)) => U8(1)})", NULL},
    // Two types that fit each other aren't one type in a bare lambda.
    {"(U8, @{(P box): U8})", "(None, @{((P val | P box)): U8})",
      "(n, @{(x) => U8(1)})", no_type},
    {"(U8, @{(P box): U8})", "(U8, @{((P val | P box)): U16})",
      "(n, @{(x): U8 => U8(1)})", no_type},
    {"(U8, @{(P box): U8})", "(None, @{((P box | P box)): U8})",
      "(n, @{(x) => U8(1)})", no_type},
    {"(U8, @{(W): U8})", "(None, @{(H): U8})", "(n, @{(x) => U8(1)})",
      no_type},
    {"(U8, @{(W): U8})", "(None, @{(W): U8})", "(n, @{(x) => U8(1)})", NULL},
    {"(U8, {(P box): U8} val)", "(None, {((P val | P box)): U8} val)",
      "(n, {(x) => n})", NULL},
    // A type counts for a parameter without a name too.
    {"(U8, {(U8): U8} val)", "(None, {(U16): U8} val)",
      "(n, {(_: U8): U8 => n})", NULL},
    // Only one type takes the written parameter, and it gives the result type.
    {"(U8, {(U8): U8} val)", "(None, {(U16): U16} val)",
      "(n, {(x: U8) => x})", NULL},
    {"(U8, {(W, U8): U8} val)", "(None, {(U8, U8): U16} val)",
      "(n, {(w: H, x) => x + n})", NULL},
    // The lambda is in an inner tuple.
    {"((U8, {(U8): U8} val), U8)", "((None, {(U16): U8} val), U8)",
      "((n, {(x) => n}), n)", no_type},
    {"((U8, {(U8): U8} val), U8)", "((None, {(U8): U8} val), None)",
      "((n, {(x) => x + n}), n)", NULL},
    // A partial application gets its capability from the type.
    {"(U8, {(U8): U8} val)", "(None, {(U8): U8} val)", "(n, P~add(n))", NULL},
    // The types of its parameters don't rule out a type.
    {"(U8, {(U8): U8} ref)", "(None, {(U16): U8} val)", "(n, P~add(n))", NULL},
    {"(U8, {(U8): U8} val)", "(None, {(U16): U8} ref)", "(n, P~add(n))",
      "right side must be a subtype of left side"}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string first = order ? c.b : c.a;
      std::string second = order ? c.a : c.b;

      for(const char* alias : {"", "type T is "})
      {
        std::string type = "(" + first + " | " + second + ")";
        std::string src =
          "interface val W\n"
          "  fun area(w: U8, h: U8): U8\n"
          "interface val H\n"
          "  fun area(h: U8, w: U8): U8\n"
          "struct S[X: Any val]\n"
          "  new create() => None\n" +
          ((*alias != '\0') ? (alias + type + "\n") : std::string()) +
          "primitive P\n"
          "  fun add(a: U8, b: U8): U8 => a\n"
          "  fun f(n: U8) =>\n"
          "    let t: " + ((*alias != '\0') ? "T" : type) + " = " + c.value +
          "\n";
        SCOPED_TRACE(src);
        TearDown();
        SetUp();

        if(c.error == NULL)
        {
          DO(test_compile(src.c_str(), "expr"));
        } else {
          TEST_ERRORS_1(src.c_str(), c.error);
        }
      }
    }
  }
}


// As InferInATupleFromUnionOfTuples, for an array literal.
TEST_F(LambdaTest, InferArrayInATupleFromUnionOfTuples)
{
  static const struct { const char* a; const char* b; const char* value;
    const char* error; } cases[] =
  {
    {"(U8, Array[U8])", "(None, Array[U8])", "(n, [])", NULL},
    {"(U8, Array[U8])", "(U8, U8)", "(n, [])", NULL},
    {"(U8, Array[U8])", "(U8, Array[U16])", "(n, [n])", NULL},
    {"(U8, Array[U8])", "(None, Array[U16])", "(n, [])",
      "an empty array literal must specify the element type or it must be "
      "inferable from context"},
    {"(U8, Array[U8])", "(None, Array[U16])", "(n, [as U8:])", NULL},
    {"(U8, Array[U8] val)", "(None, Any val)", "(n, [n])", NULL},
    // Any takes the array without a recover, but it isn't an array type.
    {"(U8, Array[U8] val)", "(None, Any ref)", "(n, [n])", NULL},
    {"(U8, Array[U8] val)", "(None, Any)", "(n, [as U8: n])", NULL},
    // This array type also takes the array without a recover.
    {"(U8, Array[U8] val)", "(None, Reader[U8])", "(n, [n])",
      "right side must be a subtype of left side"},
    // The element type is that of the array type.
    {"(None, Any ref)", "(U8, Array[U16] ref)", "(None, [n])",
      "array element not a subtype of specified array type"},
    {"(None, Any ref)", "(U8, Array[U16] ref)", "(None, [as U8: n])", NULL},
    // The array can't be the array type, so the recover is for Any.
    {"(None, Any val)", "(U8, Array[U16] val)", "(None, [as U8: n])", NULL},
    // None of the types is an array type.
    {"(U8, Any val)", "(None, Bool)", "(n, [as U8: n])", NULL},
    // The element type comes from an iterator type.
    {"(U8, Iterator[U8])", "(None, Iterator[U8] ref)", "(n, [].values())",
      NULL},
    {"(U8, Iterator[U8])", "(U8, Bool)", "(n, [].values())", NULL},
    {"(U8, Array[U8] val)", "(None, Array[U8] ref)", "(n, [as U8: n])",
      "right side must be a subtype of left side"},
    {"(U8, Array[U8] val)", "(None, Array[U8] ref)",
      "(n, recover val [as U8: n] end)", NULL},
    // The array type is looked up from the interface.
    {"(U8, Reader[U8] val)", "(None, Reader[U16] val)", "(n, [n])", NULL},
    {"(U8, Reader[U8] val)", "(None, Reader[U8] val)", "(n, [n])", NULL}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src =
        "interface Reader[A]\n"
        "  fun apply(i: USize): this->A ?\n"
        "primitive P\n"
        "  fun f(n: U8) =>\n"
        "    let t: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") = " + c.value + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }

  // Without a union, and through an alias.
  for(const char* type : {"(U8, Reader[U8] val)", "T"})
  {
    std::string src =
      "interface Reader[A]\n"
      "  fun apply(i: USize): this->A ?\n"
      "type T is (U8, Reader[U8] val)\n"
      "primitive P\n"
      "  fun f(n: U8) =>\n"
      "    let t: " + std::string(type) + " = (n, [n])\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}


// A lambda has one of the types whose arguments its written parameters take.
TEST_F(LambdaTest, WrittenParameterTypeChoosesTheLambdaType)
{
  static const struct { const char* a; const char* b; const char* lambda;
    bool in_iftype; const char* error; } cases[] =
  {
    {"{(U8): U8} val", "{(U16): U16} val", "{(x: U8) => x}", false, NULL},
    {"{(U8): U8} val", "{(U16, U8): U16} val", "{(x: U8, y: U8 = 1) => x}",
      false, NULL},
    // The argument is consumed, so an iso one fits a val parameter.
    {"{(K iso): U8} val", "{(U16): U16} val", "{(x: K val) => U8(1)}", false,
      NULL},
    // A written type with a lambda type in it chooses too.
    {"{({(U8)} val): U8} val", "{({(U16)} val): U16} val",
      "{(f: {(U8)} val) => U8(1)}", false, NULL},
    {"{({(U8): U8} val, U8, U8): U8} val", "{({(U16): U16} val, U16): U16} val",
      "{(f: {(U8): U8} val, y, z: U8 = 1) => y + z}", false, NULL},
    {"{(Array[{(U8)} val] val, U8): U8} val",
      "{(Array[{(U16)} val] val, U16): U16} val",
      "{(f: Array[{(U8)} val] val, y) => y}", false, NULL},
    // Both take the written type, so nothing chooses the type of `y`.
    {"{({(U8)} val, U8): U8} val", "{({(U8)} val, U16): U16} val",
      "{(f: {(U8)} val, y) => y}", false, "a lambda parameter must specify"},
    // The lambda has a type parameter.
    {"{[X: Any val](U8, U8, U8): U8} val", "{[X: Any val](U16, U16): U16} val",
      "{[Y: Any val](x: U8, y, z: U8 = 1) => x + y + z}", false, NULL},
    // The written type names it. It's at the same place as X.
    {"{[X: Any val](Array[X] val, U8): U8} val",
      "{[X: Any val](X, U16): U16} val",
      "{[Y: Any val](x: Array[Y] val, y) => y}", false, NULL},
    {"{[X: Any val](X, U8): U8} val", "{[X: Any val](U8, U16): U16} val",
      "{[Y: Any val](x: Y, y) => y}", false, NULL},
    {"{[W: Any val, X: Any val](X, U8): U8} val",
      "{[W: Any val, X: Any val](W, U16): U16} val",
      "{[X: Any val, W: Any val](x: W, y) => y}", false, NULL},
    {"{[X: Any val](X, U8): U8} val", "{[X: Any val](X, U16): U16} val",
      "{[Y: Any val](x: Y, y) => y}", false, "a lambda parameter must specify"},
    {"{[X: Any #any](X!, U8): U8} val", "{[X: Any #any](U8, U16): U16} val",
      "{[Y: Any #any](x: Y!, y) => y}", false, NULL},
    // C[X] isn't a valid type for the second one.
    {"{[X: R](C[X], U8): U8} val",
      "{[X: Any val](X, U16): U16} val",
      "{[Y: R](x: C[Y], y) => y}", false, NULL},
    {"{[X: Any val]({(U8)} val, U8): U8} val",
      "{[X: Any val]({(U16)} val, U16): U16} val",
      "{[Y: Any val](x: {(U8)} val, y) => y}", false, NULL},
    // Neither has two type parameters.
    {"{[X: Any val](X, U8): U8} val", "{[X: Any val](U8, U16): U16} val",
      "{[Y: Any val, Z: Any val](x: Z, y) => y}", false,
      "a lambda parameter must specify"},
    // The written type has a lambda type that names the lambda's type parameter.
    {"{[X: Any val]({(X)} val, U8): U8} val",
      "{[X: Any val]({(U8)} val, U16): U16} val",
      "{[Y: Any val](x: {(Y)} val, y) => y}", false, NULL},
    {"{[X: Any val]({(): X} val, U8): U8} val",
      "{[X: Any val]({(): U8} val, U16): U16} val",
      "{[Y: Any val](x: {(): Y} val, y) => y}", false, NULL},
    {"{[X: Any val](Array[{(X)} val] val, U8): U8} val",
      "{[X: Any val](Array[{(U8)} val] val, U16): U16} val",
      "{[Y: Any val](x: Array[{(Y)} val] val, y) => y}", false, NULL},
    {"{[X: Any val]({({(X)} val)} val, U8): U8} val",
      "{[X: Any val]({({(U8)} val)} val, U16): U16} val",
      "{[Y: Any val](x: {({(Y)} val)} val, y) => y}", false, NULL},
    {"{[X: Any val](@{(X)}, U8): U8} val",
      "{[X: Any val](@{(U8)}, U16): U16} val",
      "{[Y: Any val](x: @{(Y)}, y) => y}", false, NULL},
    {"{[X: Any val]({[Q: Any val](Q, X)} val, U8): U8} val",
      "{[X: Any val]({[Q: Any val](Q, U8)} val, U16): U16} val",
      "{[Y: Any val](x: {[Z: Any val](Z, Y)} val, y) => y}", false, NULL},
    // The lambda type also names a type parameter of the method.
    {"{[X: Any val]({(X): A} val, U8): U8} val",
      "{[X: Any val]({(A): X} val, U16): U16} val",
      "{[Y: Any val](x: {(Y): A} val, y) => y}", false, NULL},
    // The lambda type names one of two type parameters, or one whose constraint
    // names the other.
    {"{[X: Any val, W: Any val]({(X): W} val, U8): U8} val",
      "{[X: Any val, W: Any val]({(W): X} val, U16): U16} val",
      "{[Y: Any val, Z: Any val](x: {(Y): Z} val, y) => y}", false, NULL},
    {"{[X: Any val, W: Array[X] val]({(W)} val, U8): U8} val",
      "{[X: Any val, W: Array[X] val]({(X)} val, U16): U16} val",
      "{[Y: Any val, Z: Array[Y] val](x: {(Z)} val, y) => y}", false, NULL},
    // The type parameter has no constraint, or one with a lambda type.
    {"{[X]({(X)} val, U8): U8} val", "{[X]({(U8)} val, U16): U16} val",
      "{[Y](x: {(Y)} val, y) => y}", false, NULL},
    {"{[X: {(X)} val]({(X)} val, U8): U8} val",
      "{[X: {(X)} val]({(U8)} val, U16): U16} val",
      "{[Y: {(Y)} val](x: {(Y)} val, y) => y}", false, NULL},
    // The lambda doesn't take every type argument of the first one.
    {"{[X: Any val]({(X)} val, U8): U8} val",
      "{[X: U16]({(X)} val, U16): U16} val",
      "{[Y: U16](x: {(Y)} val, y) => y}", false, NULL},
    // Neither type takes the written type.
    {"{[X: Any val]({(U8)} val, U8): U8} val",
      "{[X: Any val]({(U16)} val, U16): U16} val",
      "{[Y: Any val](x: {(Y)} val, y) => y}", false,
      "a lambda parameter must specify"},
    // Both take the written type, so nothing chooses the type of `y`.
    {"{[X: Any val]({(X)} val, U8): U8} val",
      "{[X: Any val]({(X)} val, U16): U16} val",
      "{[Y: Any val](x: {(Y)} val, y) => y}", false,
      "a lambda parameter must specify"},
    // The iftype narrows A, and both branches name it.
    {"{(A): U8} val", "{(U16): U16} val", "{(x: A) => U8(1)}", true, NULL},
    // The lambda gets the types it leaves out from the type it has, and not
    // from Any.
    {"(Any val | {(U8): U8} box)", "{(U16): U16} box", "{(x: U8) => None} val",
      false, "function body isn't the result type"},
    {"(Any val | {(U8): U8} box)", "{(U16): U16} box",
      "{(x: U8): None => None} val", false, NULL},
    {"(Any val | {[X: Any val]({(X)} val): U8} box)",
      "{[X: Any val]({(U8)} val): U16} box",
      "{[Y: Any val](x: {(Y)} val) => None} val", false,
      "function body isn't the result type"},
    // The viewpoint makes the lambda's method a box one, and that fits a ref
    // one.
    {"{ref[X: Any val]({(X)} val): U8} val",
      "{[X: Any val]({(U8)} val): U8} val",
      "{[Y: Any val](x: {(Y)} val): U8 => let a: (this->K ref | None) = None; "
      "1}", false, NULL}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string value = c.lambda;

      if(c.in_iftype)
        value = "iftype A <: U8 then " + value + " else " + value + " end";

      std::string src =
        "class K\n"
        "trait val R\n"
        "class val C[T: R]\n"
        "primitive P\n"
        "  fun f[A: Any val]() =>\n"
        "    let l: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") =\n"
        "      " + value + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.error == NULL)
      {
        DO(test_compile(src.c_str(), "expr"));
      } else {
        TEST_ERRORS_1(src.c_str(), c.error);
      }
    }
  }

  // The lambda type names type parameters of the class, the method and the
  // lambda.
  TearDown();
  SetUp();
  DO(test_compile(
    "class C[A: Any val]\n"
    "  fun f[B: Any val]() =>\n"
    "    let l: ({[X: Any val]({(X, B): A} val, U8): U8} val |\n"
    "      {[X: Any val]({(B, X): A} val, U16): U16} val) =\n"
    "      {[Y: Any val](x: {(Y, B): A} val, y) => y}\n",
    "expr"));

  // The constraint of the lambda's type parameter has a viewpoint of `this`.
  TearDown();
  SetUp();
  DO(test_compile(
    "class C\n"
    "class Array2[A]\n"
    "interface val I1\n"
    "  fun box apply[X: Array2[this->C ref] box](f: {(X)} val, y: U8): U8\n"
    "interface val I2\n"
    "  fun box apply[X: Array2[this->C ref] box](f: {(U8)} val, y: U16): U16\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: (I1 | I2) =\n"
    "      {[Y: Array2[this->C ref] box](x: {(Y)} val, y) => y}\n",
    "expr"));

  // Outside the guard, C[A] isn't valid. The type of `x` is then not valid for
  // either interface, and the type of `w` chooses.
  TearDown();
  SetUp();
  DO(test_compile(
    "trait val R\n"
    "class val C[T: R]\n"
    "interface val I1[B: R]\n"
    "  fun apply[X: C[B]](f: {(X)} val, w: U8, y: U8): U8\n"
    "interface val I2[B: R]\n"
    "  fun apply[X: C[B]](f: {(X)} val, w: U16, y: U16): U16\n"
    "primitive P\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: R =>\n"
    "    let l: (I1[A] | I2[A]) = {[Y: C[A]](x: {(Y)} val, w: U8, y) => y}\n",
    "expr"));

  // There is no method around a field initialiser.
  TearDown();
  SetUp();
  DO(test_compile(
    "class C[A: Any val]\n"
    "  let l: ({[X: Any val]({(X): A} val, U8): U8} val |\n"
    "    {[X: Any val]({(A): X} val, U16): U16} val) =\n"
    "    {[Y: Any val](x: {(Y): A} val, y) => y}\n",
    "expr"));

  // The error in a written type is reported once.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({(U8, U8): U8} val | {(U16, U8): U8} val) =\n"
    "      {(x: Nope, y) => y}\n",
    "can't find definition of 'Nope'");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({(U8, U8): U8} val | {(U16, U8): U8} val) =\n"
    "      {(x: {(Nope)} val, y) => y}\n",
    "can't find definition of 'Nope'");
}


TEST_F(LambdaTest, WrittenTypeOfUnusedParameterIsKept)
{
  static const struct { const char* type; const char* lambda;
    const char* error; } cases[] =
  {
    // The type of `l` has fewer parameters than the lambda.
    {"{(U8): U8} val", "{(x, _: U8 = 1) => x}", NULL},
    {"{(U8): U8} val", "{(x, _: U8 = 1, _: U16 = 2) => x}", NULL},
    {"{(U8): U8} val", "{(x, _: U8) => x}", "a lambda parameter must specify"},
    {"{(U8): U8} val", "{(x, _ = 1) => x}", "a lambda parameter must specify"},

    // A written type isn't replaced.
    {"{(U8): U8} val", "{(_: (U8 | None)): U8 => 1}", NULL},
    {"{(U8): U8} val", "{(_: String): U8 => 1}",
      "right side must be a subtype of left side"},
    {"@{(U8): U8}", "@{(_: U16): U8 => 1}",
      "right side must be a subtype of left side"},

    // None of these types gives the lambda anything.
    {"Any val", "{(_: U16): U8 => 1}", NULL},
    {"({(U8): U8} val | Any val)", "{(_: U16): U8 => 1}", NULL},
    {"Pointer[None]", "@{(_: U16): U8 => 1}",
      "right side must be a subtype of left side"},

    // The lambda can be both types.
    {"({(U16): U16} val | {(U8, U8): U8} val)", "{(x, _: U8 = 1) => x}",
      "a lambda parameter must specify"},
    {"({(U16): U16} val | {(U8, U8): U8} val)", "{(x: U16, _: U8 = 1) => x}",
      NULL}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "primitive P\n"
      "  fun f() =>\n"
      "    let l: " + std::string(c.type) + " = " + c.lambda + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      TEST_ERRORS_1(src.c_str(), c.error);
    }
  }
}


// A lambda gets the capability for a viewpoint-adapted type from the tuple with
// that type. A type in another tuple that fits more capabilities doesn't change
// it.
TEST_F(LambdaTest, InferViewedCapabilityInATupleFromUnionOfTuples)
{
  for(const char* other : {"Any val", "Any tag", "Bool"})
  {
    for(int order = 0; order < 2; order++)
    {
      std::string first = "(U8, this->({(U8): U8} ref))";
      std::string second = "(None, " + std::string(other) + ")";
      std::string src =
        "class C\n"
        "  fun f(n: U8) =>\n"
        "    let t: (" + (order ? second : first) + " | " +
        (order ? first : second) + ") =\n"
        "      (n, {(x) => x + n})\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }
}


TEST_F(LambdaTest, BareBranchesInATupleFromUnionOfTuples)
{
  // A B box and a BX fit each other, but they aren't statically equivalent. So
  // the branches don't combine, and no type fits both.
  for(const char* type : {
    "((U8, @{(B box): U8}) | (None, @{(U8): U8}))",
    "((None, @{(U8): U8}) | (U8, @{(B box): U8}))",
    "((U8, @{(B box): U8}) | (None, @{(BX): U8}))",
    "((None, @{(BX): U8}) | (U8, @{(B box): U8}))",
    "((U8, @{(B box): U8}) | (None, Pointer[None]))",
    "((None, Pointer[None]) | (U8, @{(B box): U8}))"})
  {
    std::string src =
      "trait val A\n"
      "trait val B is A\n"
      "type BX is (B val | B box)\n"
      "primitive P\n"
      "  fun f(c: Bool, n: U8) =>\n"
      "    let t: " + std::string(type) + " =\n"
      "      (n, if c then @{(x: B box): U8 => 0} else\n"
      "        @{(x: BX): U8 => 0} end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "the branches of this expression have different bare lambda types");
  }

  // All of the branches fit one of the types. The then branch only does where T
  // is a U32. That needs a declared type for the iftype itself.
  for(const char* type : {
    "((U8, @{(T): U32}) | (None, @{(Bool): U32}))",
    "((None, @{(Bool): U32}) | (U8, @{(T): U32}))",
    // Both types fit, and they are equivalent.
    "((U8, @{(T): U32}) | (None, @{((T | T)): U32}))",
    "((None, @{((T | T)): U32}) | (U8, @{(T): U32}))",
    // Only the bare lambda type fits.
    "((U8, @{(T): U32}) | (None, Pointer[None]))",
    "((None, Pointer[None]) | (U8, @{(T): U32}))"})
  {
    std::string src =
      "primitive P\n"
      "  fun f[T: Any val](n: U8) =>\n"
      "    let l: @{(T): U32} =\n"
      "      iftype T <: U32 then @{(x: U32): U32 => x} else\n"
      "        @{(x: T): U32 => 7} end\n"
      "    let t: " + std::string(type) + " = (n, l)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));

    src =
      "primitive P\n"
      "  fun f[T: Any val](n: U8) =>\n"
      "    let t: " + std::string(type) + " =\n"
      "      (n, iftype T <: U32 then @{(x: U32): U32 => x} else\n"
      "        @{(x: T): U32 => 7} end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "the branches of this expression have different bare lambda types");
  }
}


// A W and an H are equivalent, so the branches have one signature. The expected
// type decides how it's written, if it has exactly one with that signature.
TEST_F(LambdaTest, BareBranchesTakeTheEquivalentExpectedType)
{
  static const struct { const char* code; const char* type; } cases[] =
  {
    {"let l: @{(H): U8} = $", "@{(H): U8} val"},
    {"let l: @{(W): U8} = $", "@{(W): U8} val"},
    {"let l = $", "@{(W val): U8 val} val"},
    {"let l: L = $", "L"},
    {"let t: ((U8, @{(H): U8}) | (None, @{(U8): U8})) = (n, $)",
      "@{(H): U8} val"},
    {"let t: ((None, @{(U8): U8}) | (U8, @{(H): U8})) = (n, $)",
      "@{(H): U8} val"},
    {"let t: ((U8, @{(H): U8}) | (None, Any val)) = (n, $)", "@{(H): U8} val"},
    // Two that are the same type count as one.
    {"let t: ((U8, @{(H): U8}) | (None, @{((H | H)): U8})) = (n, $)",
      "@{(H): U8} val"},
    // There are two, or none.
    {"let t: ((U8, @{(H): U8}) | (None, @{(X): U8})) = (n, $)",
      "@{(W val): U8 val} val"},
    {"let t: ((None, @{(X): U8}) | (U8, @{(H): U8})) = (n, $)",
      "@{(W val): U8 val} val"},
    {"take($)", "@{(W val): U8 val} val"}
  };

  for(const auto& c : cases)
  {
    std::string code = c.code;
    code.replace(code.find('$'), 1,
      "if c then @{(x: W): U8 => 1} else @{(x: H): U8 => 2} end");
    std::string src =
      "interface val W\n"
      "  fun a(w: U8)\n"
      "interface val H\n"
      "  fun a(h: U8)\n"
      "interface val X\n"
      "  fun a(x: U8)\n"
      "type L is @{(H): U8}\n"
      "primitive P\n"
      "  fun take(l: @{(H): U8}) => None\n"
      "  fun f(c: Bool, n: U8) =>\n"
      "    " + code + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
    ast_t* control = find_node(module, TK_IF);
    ASSERT_NE((void*)NULL, control);
    EXPECT_STREQ(c.type, ast_print_type(ast_type(control), opt.strtab));
  }

  // Only the results are written differently.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface val W\n"
    "  fun a(w: U8)\n"
    "interface val H\n"
    "  fun a(h: U8)\n"
    "primitive P\n"
    "  fun f(c: Bool, w: W, h: H) =>\n"
    "    let l: @{(W): H} =\n"
    "      if c then @{(x: W): W => x} else @{(x: W): H => x} end");
  ast_t* control = find_node(module, TK_IF);
  ASSERT_NE((void*)NULL, control);
  EXPECT_STREQ("@{(W): H} val",
    ast_print_type(ast_type(control), opt.strtab));

  // In the then branch, a T is a U32, also in the type of l.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface val W\n"
    "  fun a(w: U8)\n"
    "interface val H\n"
    "  fun a(h: U8)\n"
    "primitive P\n"
    "  fun f[T: Any val](c: Bool) =>\n"
    "    let l: @{(T, H): U8} =\n"
    "      iftype T <: U32 then\n"
    "        if c then @{(x: U32, y: W): U8 => 1}\n"
    "        else @{(x: U32, y: H): U8 => 2} end\n"
    "      else @{(x: T, y: H): U8 => 2} end");
  control = find_node(module, TK_IF);
  ASSERT_NE((void*)NULL, control);
  EXPECT_NE((void*)NULL, strstr(
    ast_print_type(ast_type(control), opt.strtab), "@{(T, H): U8}"));
}


// The branches are different bare lambdas that fit none of the types.
TEST_F(LambdaTest, BareBranchesThatFitNoneOfTheTypesInTheTuples)
{
  for(const char* type : {"((U8, @{(U8): U8}) | (None, @{(U16): U8}))",
    "((None, @{(U16): U8}) | (U8, @{(U8): U8}))"})
  {
    std::string src =
      "primitive P\n"
      "  fun f(c: Bool, n: U8) =>\n"
      "    let t: " + std::string(type) + " =\n"
      "      (n, if c then @{(x: U32): U8 => 0} else\n"
      "        @{(x: Bool): U8 => 0} end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "the branches of this expression have different bare lambda types");
    DO(check_frame_contains(0, "don't all fit the same type"));
  }
}


// A viewpoint on a tuple is one on each of its elements, so the lambda gets its
// types from the second element.
TEST_F(LambdaTest, InferFromViewpointOfATuple)
{
  TEST_COMPILE(
    "type T is (U8, {(U8): U8} ref)\n"
    "type R is (None | (U8, {(U8): U8} ref, Array[R]))\n"

    "class K\n"
    "  fun f(n: U8) =>\n"
    "    let a: val->T = (n, {(x) => x})\n"
    "    let b: this->T = (n, {(x) => x})\n"
    "    let c: val->R = (n, {(x) => x}, recover Array[R] end)");
}


// The tuples have the same type for the element, so it's the only type that the
// value can go to.
TEST_F(LambdaTest, BareBranchesThatDontFitTheOneTypeInTheTuples)
{
  struct { const char* type; const char* expected; } cases[] = {
    {"((U8, @{(U8): U8}) | (None, @{(U8): U8}))",
      "don't all fit @{(U8): U8} val, the type that"},
    {"((U8, @{(U8): U8}) | (None, F))",
      "don't all fit @{(U8): U8} val, the type that"},
    {"((U8, (U8 | None)) | (None, (None | U8)))",
      "don't all fit (U8 val | None val), the type that"},
    // The types are the same only without the C val, which is redundant.
    {"((U8, (C val | C box)) | (None, C box))",
      "don't all fit C box, the type that"},
    {"((U8, C box) | (None, (C val | C box)))",
      "don't all fit C box, the type that"}};

  for(const auto& c : cases)
  {
    std::string src =
      "class C\n"
      "type F is @{(U8): U8}\n"
      "primitive P\n"
      "  fun f(c: Bool, n: U8) =>\n"
      "    let t: " + std::string(c.type) + " =\n"
      "      (n, if c then @{(x: U32): U8 => 0} else\n"
      "        @{(x: Bool): U8 => 0} end)\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "the branches of this expression have different bare lambda types");
    DO(check_frame_contains(0, c.expected));
  }
}


// A tuple that is a subtype of another one doesn't count. An alias keeps both,
// because it can also be a constraint.
TEST_F(LambdaTest, InferInATupleFromAnAliasWithARedundantTuple)
{
  for(const char* fun : {
    "  fun f(n: U8): T => (n, {(x) => x + n})\n",
    "  fun g(t: T) => None\n"
    "  fun f(n: U8) => g((n, {(x) => x + n}))\n",
    "  fun f(n: U8) => [as T: (n, {(x) => x + n})]\n",
    "  fun f(n: U8) =>\n"
    "    let t: T = (n, {(x) => x + n})\n"})
  {
    for(const char* type : {
      "((U8, {(U8): U8} val) | (U8, {(U8): U8} box))",
      "((U8, {(U8): U8} box) | (U8, {(U8): U8} val))"})
    {
      std::string src = "type T is " + std::string(type) +
        "\nprimitive P\n" + fun;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));
    }
  }
}


// These lambdas can't be any of the lambda types, only an Any. So they get
// nothing from the lambda types, and each parameter needs a written type.
TEST_F(LambdaTest, InferNothingForLambdaThatCantBeAnyOfTheLambdaTypes)
{
  static const struct { const char* type; const char* lambda; const char* typed;
    } cases[] =
  {
    {"(Any val | {(U16): U16} box | {(U8, U8): U8 ?} box)",
      "{(x) ? => error} val", "{(x: U8) ? => error} val"},
    {"(Any val | {(U8): U8} box | {(U8, U8): U8} box)",
      "{foo(x) => x} val", "{foo(x: U8): U8 => x} val"},
    {"({(U8, U8): U8} val | Any val)", "{(x) => x}", "{(x: U8): U8 => x}"},
    {"({(U8, U8): U8} ref | Any val)", "{(x) => x}", "{(x: U8): U8 => x}"},
    {"({(U8): U8} val | Any val)", "{(x) ? => error}",
      "{(x: U8): U8 ? => error}"},
    {"({[A: Any val](U8): U8} val | Any val)", "{(x) => x}",
      "{(x: U8): U8 => x}"},
    {"({ref(U8): U8} val | Any val)", "{val(x) => x}", "{val(x: U8): U8 => x}"},
    {"(HasBare val | Any val)", "{(x) => x}", "{(x: U8): U8 => x}"},
    {"(HasNew val | Any val)", "{(x) => x}", "{(x: U8): U8 => x}"}
  };

  for(const auto& c : cases)
  {
    std::string start = "interface HasBare\n"
      "  fun @apply(x: U8): U8\n"
      "interface HasNew\n"
      "  new val apply(x: U8)\n"
      "primitive P\n"
      "  fun f() =>\n"
      "    let l: " + std::string(c.type) + " = ";
    std::string omitted = start + c.lambda;
    SCOPED_TRACE(omitted);
    TearDown();
    SetUp();
    TEST_ERRORS_1(omitted.c_str(),
      "a lambda parameter must specify a type or be inferable from context");

    TearDown();
    SetUp();
    std::string typed = start + c.typed;
    TEST_COMPILE(typed.c_str());
  }
}


// The lambda gets nothing from a type that it can't be, also if that's the only
// callable type. `a` and `b` are in the expected type in both orders.
TEST_F(LambdaTest, InferOnlyFromTypesThatTheLambdaCanBe)
{
  static const struct { const char* a; const char* b; const char* value; }
    cases[] =
  {
    // The result type and the capability don't come from the first type.
    {"{(U8): U8} box", "Any val", "{(x: U16) => None}"},
    {"{(U8): U8} ref", "Any val", "{(x: U8): U8 ? => error}"},
    {"{(U8, U8): U8} ref", "Any val", "{(x: U8): U8 => x}"},
    {"{foo(U8): U8} ref", "Any val", "{(x: U8): U8 => x}"},
    {"{(U8): U8} ref", "Any val", "{[A: Any val](x: U8): U8 => x}"},
    {"HasNew ref", "Any val", "{(x: U8): U8 => x}"},
    // A bare method and a constructor don't count, and a behaviour does.
    {"HasBare ref", "{(U8): U8} val", "{(x) => x}"},
    {"HasNew ref", "{(U8): U8} val", "{(x) => x}"},
    {"HasBe tag", "Any val", "{(x) => None}"},
    // A capability that the lambda has after the recover.
    {"{ref(U8): U8} iso", "{ref(U16): U16} iso",
      "recover {ref(x: U8)(n = U8(1)) => n = x} ref end"},
    {"{(U8): U8} val", "{(U8): U16} ref",
      "recover val {(x)(n = U8(1)) => n} ref end"},
    {"{(U8): U8} val", "{(U16): U8} iso",
      "if c then recover val {(x)(n = U8(1)) => n} ref end else error end"},
    // The type argument for the candidate's type parameter can't exist.
    {"{[A: (U8 & String val)](A, U8): U8} val",
      "{[A: Any val](A, U16): U16} val", "{[A: Any val](a: Any val, b) => b}"},
    // A type parameter with a capability set gives no capability.
    {"X", "Any val", "{(x) => x}"}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string src = "interface HasBare\n"
        "  fun @apply(x: U8): U8\n"
        "interface HasNew\n"
        "  new val apply(x: U8)\n"
        "interface HasBe\n"
        "  be apply(x: U8)\n"
        "interface F\n"
        "  fun apply(x: U8): U8\n"
        "primitive P\n"
        "  fun f[X: F #read](c: Bool) ? =>\n"
        "    let l: (" + std::string(order ? c.b : c.a) + " | " +
        (order ? c.a : c.b) + ") = " + c.value + "\n"
        "    error\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }
}


// The expected type can be that of an argument, a result or a default argument.
// It can have a type parameter in it, and then its constraint counts. A partial
// application gets its capability in the same way.
TEST_F(LambdaTest, InferFromOneTypeThatTheLambdaCanBe)
{
  TEST_COMPILE(
    "interface F\n"
    "  fun apply(x: U8): U8\n"
    "interface B\n"
    "  be apply(x: U8)\n"
    "class C\n"
    "  fun tag id(x: U8): U8 => x\n"
    "  fun tag two(x: U8, y: U8 = 1): U8 => x\n"
    "primitive P\n"
    "  fun take(l: ({(U8): U8} val | Any val)) => None\n"
    "  fun gen[A](v: A, l: ({(A): A} val | None)) => None\n"
    "  fun deflt(l: ({(U8): U8} val | None) = {(x) => x}) => None\n"
    "  fun res(): ({(U8): U8} val | None) => {(x) => x}\n"
    "  fun f[X: F val, Y: F ref](c: C tag) =>\n"
    "    take({(x) => x})\n"
    "    gen[U8](1, {(x) => x})\n"
    "    let a: (X | Any val) = {(x) => x} val\n"
    "    let b: (Y | Any ref) = {(x) => x}\n"
    "    let d: (B tag | Any val) = {(x) => None}\n"
    "    let e: ({(U8): U8} ref | Any ref) = c~id()\n"
    "    let g: ({(U8): U8} val | Any val) = c~id()\n"
    "    let h: ({(U8): U8} val | Any val) = c~two()\n"
    "    let i: ({(U8, U8): U8} val | Any ref) = c~id()");
}


// In a tuple, a bare lambda gets its types only from bare lambda types, and
// another lambda only from the others.
TEST_F(LambdaTest, InferInATupleFromTypesOfTheSameKind)
{
  TEST_COMPILE(
    "primitive P\n"
    "  fun f(n: U8) =>\n"
    "    let a: ((U8, @{(U8): U8}) | (None, {(U16): U16} val)) =\n"
    "      (None, {(x) => x})\n"
    "    let b: ((U8, @{(U8): U8}) | (None, {(U16): U16} val)) =\n"
    "      (n, @{(x) => x})");
}


// The capability of a lambda changes in each `recover` that its value goes
// through, and where ponyc recovers the lambda automatically. Each of these
// lambdas gets the type of `x` from the expected type.
TEST_F(LambdaTest, InferForARecoveredLambda)
{
  static const struct { const char* type; const char* value; } cases[] =
  {
    {"{(U8): U8} iso", "{(x)(n = U8(1)) => x + n} ref"},
    {"{(U8): U8} trn", "{(x)(n = U8(1)) => x + n} ref"},
    {"{(U8): U8} val", "{(x)(n = U8(1)) => x + n} ref"},
    {"{(U8): U8} val", "{(x)(n = U8(1)) => x + n} box"},
    {"{(U8): U8} iso", "{(x)(n = U8(1)) => x + n} trn"},
    {"({(U8): U8} val | None)", "recover val\n"
      "      if c then {(x)(n = U8(1)) => x + n} ref else None end\n"
      "    end"},
    {"({(U8): U8} val | None)",
      "recover val try {(x)(n = U8(1)) => x + n} ref else None end end"},
    {"({(U8): U8} val | None)", "while c do\n"
      "      break recover val {(x)(n = U8(1)) => x + n} ref end\n"
      "    else None end"},
    {"(U8, {(U8): U8} val)",
      "recover val (U8(1), {(x)(n = U8(1)) => x + n} ref) end"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "primitive P\n"
      "  fun f(c: Bool) =>\n"
      "    let l: " + std::string(c.type) + " = " + c.value + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  // The argument of g isn't the value of the recover.
  TearDown();
  SetUp();
  TEST_COMPILE(
    "primitive P\n"
    "  fun g(l: {(U8): U8} ref): None => None\n"
    "  fun f() =>\n"
    "    recover val g({(x)(n = U8(1)) => x + n} ref) end");
}


// A type parameter gives what its constraint allows, with the capability that's
// written on it. A capability set gives no capability.
TEST_F(LambdaTest, InferFromATypeParameterWithACapability)
{
  static const char* const no_type =
    "a lambda parameter must specify a type or be inferable from context";

  static const struct { const char* type; const char* value;
    const char* error; } cases[] =
  {
    {"(X ref | Any ref)", "{(x) => x}", NULL},
    {"(X ref | {(U8): U8} ref)", "{(x) => x}", NULL},
    {"(X val | Y val | Any val)", "{(x) => x}", NULL},
    {"(X val | Any val)", "{(x)(n = U8(1)) => x + n}", NULL},
    {"(R tag | Any val)", "{(x) => x} val", NULL},
    {"(this->(X ref) | Any trn)", "{(x)(n = U8(1)) => x + n}", NULL},
    {"(X val | Any ref)", "{(x)(n = U8(1)) => x + n} ref", no_type},
    {"(X | Any val)", "{(x) => x} val", NULL},
    {"(X | X | Any val)", "{(x) => x}", NULL},
    {"(X | Z | Any val)", "{(x) => x}", no_type},
    {"(FOrG | Any val)", "{(x) => x}", no_type}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "interface F\n"
      "  fun apply(x: U8): U8\n"
      "interface G\n"
      "  fun apply(x: U8): U8\n"
      "class C\n"
      "  fun f[X: F #read, Y: G #read, Z: F #read, R: F ref,\n"
      "    FOrG: (F #read | G #read)]() =>\n"
      "    let l: " + std::string(c.type) + " = " + c.value + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.error == NULL)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(), c.error);
    }
  }

  TearDown();
  SetUp();
  TEST_COMPILE(
    "interface F\n"
    "  fun apply(x: U8): U8\n"
    "primitive P\n"
    "  fun f[X: F #read]() =>\n"
    "    iftype X <: F val then\n"
    "      let l: (X | Any val) = {(x) => x}\n"
    "    end\n"
    "    iftype X <: F ref then\n"
    "      let l: (X | Any ref) = {(x) => x}\n"
    "    end");

  // In the iftype, X is an F val, and the lambda can't be that.
  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "interface F\n"
    "  fun apply(x: U8): U8\n"
    "primitive P\n"
    "  fun f[X: F #read]() =>\n"
    "    iftype X <: F val then\n"
    "      let l: (X | Any ref) = {(x)(n = U8(1)) => x + n} ref\n"
    "    end", no_type);
}


// `this` can be a ref, and a val doesn't fit that.
TEST_F(LambdaTest, WrittenCapabilityHasToFitAViewpointForRef)
{
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: this->({(U8): U8} ref) = {(x) => x} val",
    "a lambda parameter must specify a type or be inferable from context");
}


// The lambda gets its receiver capability from the expected type. The `this->`
// is that of the lambda or the object in it, so it doesn't make the outer
// lambda's method a box one.
TEST_F(LambdaTest, InferReceiverCapability)
{
  for(const char* body : {"n = x",
    "let g = {(s: this->String ref): this->String ref => s}; n = x",
    "let o = object fun m(s: this->String ref): this->String ref => s end; "
      "n = x"})
  {
    std::string src =
      "primitive P\n"
      "  fun f() =>\n"
      "    let l: {ref(U8): U8} ref = {(x)(n = U8(1)) => " + std::string(body) +
      "}\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// In the iftype, W can have several capabilities, but it's still one type. So
// the lambda gets its types from it, and its default capability.
TEST_F(LambdaTest, InferFromATypeParameterInAnIftypeThatModifiesIt)
{
  static const struct { const char* condition; const char* type;
    const char* value; } cases[] =
  {
    {"W^ <: F iso^", "(W | Any ref)", "{(x: U8): U8 => s.bb(x)}"},
    {"W^ <: F trn^", "(W | Any ref)", "{(x: U8): U8 => s.bb(x)}"},
    {"W^ <: F iso^", "(W | Any ref)", "{(x) => s.bb(x)}"},
    {"W^ <: F iso^", "(W | Any ref)", "{(x) => s.bb(x)} ref"},
    {"W^ <: F iso^", "(box->W | Any ref)", "{(x) => s.bb(x)}"},
    {"W^ <: F iso^", "(W | Any ref)", "m~bb()"},
    {"W! <: F box", "(W | Any val)", "{(x) => x}"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "interface F\n"
      "  fun apply(x: U8): U8\n"
      "class M\n"
      "  fun bb(x: U8): U8 => x\n"
      "class C\n"
      "  fun f[W: F #any](s: M ref, m: M ref) =>\n"
      "    iftype " + std::string(c.condition) + " then\n"
      "      let l: " + c.type + " = " + c.value + "\n"
      "    end\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


// The type arguments of an interface decide which of its methods counts, and
// what its type parameters are.
TEST_F(LambdaTest, InferFromAnInterfaceWithTypeArguments)
{
  TEST_COMPILE(
    "interface I[A]\n"
    "  fun apply(x: A): (A | None)\n"
    "  fun apply(x: A): A iftype A <: U8\n"
    "class val K\n"
    "trait val R\n"
    "class val C[T: R]\n"
    "type V[T: K val] is T->String ref\n"
    "interface Q[B: K val]\n"
    "  fun apply[A: B](k: V[A], n: U8): U8\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let a: (I[U8] val | None) = {(x) => x + 1}\n"
    "    let b: (I[U16] val | None) = {(x) => None}\n"
    "    let c: (Q[K val] val | Any val) = {[A: K val](k: V[A], n): U8 => n}\n"
    // C[X] isn't valid for an X that is an Any val.
    "    let d: ({[X: Any val](U8): U8} ref | Any val) =\n"
    "      {[Y: R](x: C[Y]): U8 => 1}");
}


// ponyc can't tell whether the type parameters of the two methods take the same
// types, or what a viewpoint allows. A capability that can't be recovered
// doesn't depend on that.
TEST_F(LambdaTest, InferFromTypesThatCantBeCompared)
{
  const char* header =
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({[Z: Grow1[U8]](U8): U8} val |\n"
    "      {[Z: Grow2[U8]](U8): U8} val | Any val) =\n";

  std::string omitted = std::string(header) +
    "      {[Y: Any val](x: U8) => None}";
  TEST_ERRORS_1(omitted.c_str(),
    "can't determine the types that this lambda gets from its context");
  DO(check_frame_contains(0,
    "write the types of the lambda's parameters, its result type"));

  TearDown();
  SetUp();
  std::string written = std::string(header) +
    "      {[Y: Any val](x: U8): None => None}";
  TEST_COMPILE(written.c_str());
}


// Nothing runs the branch, because no type argument is a String and a U8.
// There, each check of A holds, and that doesn't make a lambda type fit.
TEST_F(LambdaTest, InferInABranchThatNothingTakes)
{
  TEST_COMPILE(
    "primitive P\n"
    "  fun f[A: String val]() =>\n"
    "    iftype A <: U8 then\n"
    "      let l: ({(A, U8): U8} val | {(U16, U16): U16} val) =\n"
    "        {(a: U16, b) => b}\n"
    "    end");
}


// No type argument fits the type parameters here. So each check of them holds,
// and that isn't a reason for the lambda to have the function type, or for two
// function types to be the same.
TEST_F(LambdaTest, InferNothingFromTypeParametersThatNothingFits)
{
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f[A: String val]() =>\n"
    "    iftype A <: U8 then\n"
    "      let l: {(A): U8} val = {(a: Any val) => 1}\n"
    "    end",
    "Cannot infer type of unused literal");
  DO(check_frame_contains(0, "no type argument meets the constraints"));

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "primitive P\n"
    "  fun f() =>\n"
    "    let l: ({[A: (String val & U8)](A, U8): U8} val |\n"
    "      {[A: (String val & U16)](A, U8): U8} val) =\n"
    "      {[A: (String val & U8)](a: A, b) => b}",
    "a lambda parameter must specify a type or be inferable from context");
}


// The note says why the lambda can't be the function type. It's there for the
// errors that the lambda has without the types from it, too.
TEST_F(LambdaTest, NoteForATypeThatTheLambdaCantBe)
{
  static const char* const no_type =
    "a lambda parameter must specify a type or be inferable from context";

  static const struct { const char* type; const char* value;
    const char* error; const char* reason; } cases[] =
  {
    {"{foo(U8): U8} val", "{(x) => x}", no_type, "has another name"},
    {"{[A: Any val](U8): U8} val", "{(x) => x}", no_type,
      "has a different number of type parameters"},
    {"{(U8, U8): U8} val", "{(x) => x}", no_type,
      "has a different number of parameters"},
    {"{(U8): U8} val", "{(x) ? => error}", no_type, "isn't partial"},
    {"{ref(U8): U8} val", "{val(x) => x}", no_type,
      "has another receiver capability"},
    {"{(U8): U8} val", "{(x)(n = U8(1)) => x} tag", no_type,
      "the lambda's capability doesn't fit"},
    // recover can't make the box a ref.
    {"{(U8): U8} ref", "recover ref {(x)(n = U8(1)) => x} box end", no_type,
      "the lambda's capability doesn't fit"},
    {"{(U8): U8} val", "{(x: U16) => 1}",
      "Cannot infer type of unused literal", "takes other parameter types"},
    {"{[A: Any val](A, U8): U8} val", "{[A: Any val](x: Need[A], y) => y}",
      no_type, "isn't valid with the constraints"}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class Need[A: U8]\n"
      "primitive P\n"
      "  fun f() =>\n"
      "    let l: " + std::string(c.type) + " = " + c.value + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);
    DO(check_frame_contains(0, c.reason));
  }
}


// A lambda in an iftype can use its condition. The lambda's class can't, so a
// type that needs the condition to be valid is an error there.
TEST_F(LambdaTest, WrittenParameterTypeInAnIftype)
{
  TEST_COMPILE(
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: U8 then\n"
    "      let x: ({(U8): U8} val | {(String): U16} val) = {(a: A) => 1}\n"
    "    end");

  TearDown();
  SetUp();
  TEST_ERRORS_1(
    "trait val T\n"
    "class val C[A: T]\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: T then\n"
    "      let x: ({(C[A]): U8} val | {(U8): U16} val) = {(a: C[A]) => 1}\n"
    "    end",
    "type argument is outside its constraint");
}


// ponyc can't tell whether a Grow1[U8] is a Grow2[U8]. That only matters if the
// lambda would get something else without the first type.
TEST_F(LambdaTest, InferFromATypeThatTheLambdaMaybeCanBe)
{
  static const char* const own = "{(Grow1[U8]): U8} val";
  static const struct { const char* a; const char* b; const char* value;
    bool decided; }
    cases[] =
  {
    {own, "{(U8): U16} val", "{(a: Grow2[U8]) => 1}", false},
    {own, "Any val", "{(a: Grow2[U8]) => 1}", false},
    {own, "{(Grow2[U8]): U8} val", "{(a: Grow2[U8]) => 1}", true},
    {own, "{(Grow1[U8]): U16} val", "{(a: Grow2[U8]) => 1}", false},
    {own, "Any val", "{(a: Grow2[U8]): U8 => 1}", true},
    {own, "Any val", "{box(a: Grow2[U8]): U8 => 1} val", true},
    // The capability and the receiver would be different.
    {"{(Grow1[U8]): U8} ref", "Any val", "{(a: Grow2[U8]): U8 => 1}", false},
    {"{ref(Grow1[U8]): U8} val", "Any val", "{(a: Grow2[U8]): U8 => 1}",
      false}
  };

  for(const auto& c : cases)
  {
    for(int order = 0; order < 2; order++)
    {
      std::string a = c.a;
      std::string src = "interface val Grow1[A]\n"
        "  fun f(): Grow1[Array[A]]\n"
        "interface val Grow2[A]\n"
        "  fun f(): Grow2[Array[A]]\n"
        "primitive P\n"
        "  fun f() =>\n"
        "    let l: (" + (order ? c.b : a) + " | " + (order ? a : c.b) +
        ") = " + c.value + "\n";

      SCOPED_TRACE(src);
      TearDown();
      SetUp();

      if(c.decided)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "can't determine the types that this lambda gets from its context");
      }
    }
  }
}


TEST_F(LambdaTest, CantInferFromGenericLambdaInterfacesThatBothFit)
{
  const char* src =
    "interface val One[A]\n"
    "  fun apply(a: A): None\n"
    "class C\n"
    "  fun both() =>\n"
    "    let f: (One[U8] | One[U16]) = {(a) => None}\n";

  const char* errs[] =
    {"a lambda parameter must specify a type or be inferable from context",
      NULL};
  const char* frame[] = {
    "this lambda interface is inferred, but it's not the only one",
    "this lambda interface is inferred, but it's not the only one",
    NULL
  };
  const char** frames[] = {frame, NULL};
  DO(test_expected_error_frames(src, "expr", errs, frames));
}


// The lambda gets its missing types from a method with type parameters. Those
// types use the lambda's own type parameters.
TEST_F(LambdaTest, InferFromGenericMethod)
{
  static const char* const lambdas[][2] =
  {
    // A parameter, the result, or both.
    {"{[Z: Any val](Z): Z} val", "{[Z: Any val](z) => z}"},
    {"{[Z: Any val](Z): Z} val", "{[Z: Any val](z): Z => z}"},
    {"{[Z: Any val](Z): Z} val", "{[Z: Any val](z: Z) => z}"},
    // With another name, and in another order.
    {"{[Z: Any val](Z): Z} val", "{[Y: Any val](y) => y}"},
    {"{[Z: Any val, Y: Any val](Z, Y): Y} val",
      "{[Y: Any val, Z: Any val](a, b) => b}"},
    // Inside other types.
    {"{[Z: Any val](Array[Z] val, Z): (Z | None)} val",
      "{[Y: Any val](a, y) => y}"},
    // With the type parameter of the class.
    {"{[Z: A](Z): (Z | A)} val", "{[Z: A](z) => z}"},
    {"{[Z: A](Z): A} val", "{[Z: A](z) => z}"},
    // The lambda's constraint allows more. Its type parameter has the
    // capability of its own constraint.
    {"{[Z: Any val](Z): Z} val", "{[Z: Any #read](z) => z}"},
    // Aliased and ephemeral.
    {"{[Z: Any #any](Z): Z^} val", "{[Y: Any #any](y) => consume y}"},
    {"{[Z: Any #any](Z!): Z!} val", "{[Y: Any #any](y) => y}"},
    // Only the member with as many type parameters counts.
    {"({[Z: Any val](Z): Z} val | {(U8): U8} val)", "{(n) => n + 1}"},
    {"({[Z: Any val](Z): Z} val | {(U8): U8} val)", "{[Z: Any val](z) => z}"},
    // The capability comes from the member that counts too.
    {"({(U8): U8} val | {[Z: Any val](Z): Z} ref)", "{(n) => n + 1}"},
    // Two members with as many type parameters, and the same types where the
    // lambda leaves them out.
    {"({[Z: Any val](Array[Z] val, U8): None} val | "
      "{[Y: Any val](Array[Y] val, U16): None} val)",
      "{[X: Any val](a, n: U8) => None}"},
    // The results differ, so the lambda doesn't get its result type from them.
    {"({[Z: Any val](Z): (Array[Z] val | None)} val | "
      "{[Y: Any val](Y): (Array[U8] val | None)} val)",
      "{[X: Any val](x: X) => None}"},
    {"({[Z: Any val, Y: Any val](Z, Y): (Z | None)} val | "
      "{[Z: Any val, Y: Any val](Z, Y): (Y | None)} val)",
      "{[Z: Any val, Y: Any val](z: Z, y: Y) => None}"}
  };

  for(const auto& l : lambdas)
  {
    std::string src = std::string("class K[A: Any val]\n"
      "  fun f(): ") + l[0] + " =>\n"
      "    " + l[1] + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

// The lambda's type parameter can't have the name of the class's. It's the same
// error if the types are written in the lambda.
TEST_F(LambdaTest, InferFromGenericMethodWithNameOfEnclosingTypeParam)
{
  const char* src =
    "class K[Z: Any val]\n"
    "  fun f(): {[Y: Any val](Y, Z): Z} val =>\n"
    "    {[Z: Any val](y, z) => z}\n";

  TEST_ERRORS_1(src, "can't reuse name 'Z'");
}

TEST_F(LambdaTest, CantInferFromMethodWithOtherNumberOfTypeParams)
{
  static const char* const other_count = "the lambda can't be this type, "
    "because its method has a different number of type parameters";

  struct
  {
    const char* type;
    const char* lambda;
    const char* frames[3];
  } static const lambdas[] =
  {
    {"{[Z: Any val](Z): Z} val", "{(z) => z}", {other_count, NULL}},
    {"{[Z: Any val](Z): Z} val", "{[Y: Any val, Z: Any val](z) => z}",
      {other_count, NULL}},
    // If `z` got the method's type parameter as its type, this would compile,
    // because the lambda would be an Any val.
    {"({[Z: Any val](Z): Z} ref | Any val)", "{(z) => z} val",
      {other_count, NULL}},
    // Inside another type, and for a parameter without a name.
    {"({[Z: Any val](Array[Z] val): None} ref | Any val)", "{(z) => None} val",
      {other_count, NULL}},
    {"({[Z: Any val](Z): None} ref | Any val)", "{(_) => None} val",
      {other_count, NULL}},
    {"{[Z: Any val](U8): U8} val", "{(n: U8, m): U8 => n}",
      {other_count, NULL}},
    {"({[Z: Any val](Z, U8): U8} iso | Any val)",
      "{ref(z: U8, n)(m = U8(0)) => m = n}", {other_count, NULL}},
    // No member has as many type parameters as the lambda.
    {"({[Z: Any val](Z): Z} val | {[Z: Any val](Array[Z] val): Z} val)",
      "{(z) => z}", {other_count, other_count, NULL}}
  };

  for(const auto& l : lambdas)
  {
    std::string src = std::string("primitive P\n"
      "  fun f(): ") + l.type + " =>\n"
      "    " + l.lambda + "\n";

    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    const char* errs[] = {
      "a lambda parameter must specify a type or be inferable from context",
      NULL};
    const char** frames[] = {const_cast<const char**>(l.frames), NULL};
    DO(test_expected_error_frames(src.c_str(), "expr", errs, frames));
  }
}

// A concrete capability on a type parameter (`box->T[Z] box` == `Z box`) can
// now be inferred onto the lambda's type parameter, while a multi-step `#any*`
// alias (`box->T[Z]!` unfolding to `Z!!`) still cannot be expressed as a single
// written name.
TEST_F(LambdaTest, CantInferTypeWithCapabilityChangesFromGenericMethod)
{
  const char* ok_src =
    "type T[Y: Any #any] is Y\n"
    "primitive P\n"
    "  fun f(): {[Z: Any #any](box->T[Z] box): None} val =>\n"
    "    {[Z: Any #any](a) => None}\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "type T[Y: Any #any*] is Y!\n"
    "primitive P\n"
    "  fun f(): {[Z: Any #any*](box->T[Z]!): None} val =>\n"
    "    {[Z: Any #any*](a) => None}\n";

  TearDown();
  SetUp();
  TEST_ERRORS_1(bad_src,
    "a lambda parameter must specify a type or be inferable from context");
}

// The type parameters have the same name, but the lambda's allows more types.
TEST_F(LambdaTest, GenericLambdaDoesntGetConstraintFromMethod)
{
  const char* src =
    "interface val S\n"
    "  fun s(): U8\n"
    "primitive P\n"
    "  fun f(): {[Z: S](Z): U8} val =>\n"
    "    {[Z: Any val](z) => z.s()}\n";

  TEST_ERRORS_1(src, "couldn't find 's' in 'Any'");
}

// The type argument of I has the name of the type parameter of its method, so
// the compiler renames the one of the method.
TEST_F(LambdaTest, InferFromGenericMethodWithRenamedTypeParam)
{
  const char* src =
    "interface val I[X: Any val]\n"
    "  fun apply[A: Any val](a: A, x: X): (A | X) =>\n"
    "    let f: I[A] = {[Z: Any val](z, y): (Z | A) => z}\n"
    "    a\n";

  TEST_COMPILE(src);
}

// The two methods have different types for a parameter that the lambda leaves
// out, although the type parameters are the same.
TEST_F(LambdaTest, CantInferFromGenericMethodsWithDifferentTypes)
{
  static const char* const types[] =
  {
    "({[Z: Any val](Array[Z] val): None} val | "
      "{[Z: Any val](Array[U8] val): None} val)",
    "({[Z: Any val, Y: Any val](Z): None} val | "
      "{[Z: Any val, Y: Any val](Y): None} val)"
  };

  for(size_t i = 0; i < 2; i++)
  {
    std::string src = std::string("primitive P\n"
      "  fun f(): ") + types[i] + " =>\n"
      "    " + (i == 0 ? "{[Z: Any val](z) => None}\n" :
      "{[Z: Any val, Y: Any val](z) => None}\n");

    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "a lambda parameter must specify a type or be inferable from context");
  }
}


TEST_F(LambdaTest, CantInferFromAmbiguousLambdaChoices)
{
  const char* src =
    "primitive X\n"
    "primitive Y\n"
    "primitive Z\n"

    "class Test\n"
    "  fun apply() =>\n"
    "    let f1: ({iso(Y, X): Z} iso | {iso(X, Y): Z} iso) = {(_, _) => Z }";

  TEST_ERRORS_1(src,
    "a lambda parameter must specify a type or be inferable from context");
}


TEST_F(LambdaTest, WrittenCapabilityChoosesTheLambdaTypes)
{
  // A lambda is a new object, so an iso or a trn can be each capability that
  // an iso^ or a trn^ can be.
  static const struct
  {
    const char* written;
    const char* fits[7];
    const char* others[6];
  } caps[] =
  {
    {"iso", {"iso", "trn", "ref", "val", "box", "tag", NULL}, {NULL}},
    {"trn", {"trn", "ref", "val", "box", "tag", NULL}, {"iso", NULL}},
    {"ref", {"ref", "box", "tag", NULL}, {"iso", "trn", "val", NULL}},
    {"val", {"val", "box", "tag", NULL}, {"iso", "trn", "ref", NULL}},
    {"box", {"box", "tag", NULL}, {"iso", "trn", "ref", "val", NULL}}
  };

  const char* error =
    "a lambda parameter must specify a type or be inferable from context";

  for(const auto& c : caps)
  {
    // Capture a val variable so box keeps box capability instead of becoming
    // an anonymous primitive (val).
    auto program = [&](const std::string& a, const std::string& b)
    {
      return "primitive P\n"
        "  fun f() =>\n"
        "    let n: U8 = 1\n"
        "    let l: ({(U8): U8} " + a + " | " + b + ") = {(x)(n) => x} " +
        c.written + "\n";
    };

    for(const char* const* fits = c.fits; *fits != NULL; fits++)
    {
      std::string cap = *fits;

      // The lambda has too few parameters for the second type.
      std::string src = program(cap, "{(U8, U8): U8} " + cap);
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "expr"));

      // The lambda can be either type.
      src = program(cap, "{(U16): U16} " + std::string(c.written));
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), error);

      // The lambda can't be the second type.
      for(const char* const* other = c.others; *other != NULL; other++)
      {
        src = program(cap, "{(U16): U16} " + std::string(*other));
        SCOPED_TRACE(src);
        TearDown();
        SetUp();
        DO(test_compile(src.c_str(), "expr"));
      }
    }
  }
}


TEST_F(LambdaTest, PrintedTypeHasTheMethodNameUnlessItIsApply)
{
  // Assigns `lambda` to a variable of type `type`, which it doesn't fit. The
  // error prints both types.
  struct
  {
    const char* lambda;
    const char* type;
    const char* printed;
  } cases[] = {
    {"@{foo(x: U32): U32 => x}", "@{bar(U32): U32}",
      "@{foo(U32): U32} val is not a subtype of @{bar(U32): U32} val"},
    {"{foo(x: U32): U32 => x}", "{bar(U32): U32}",
      "{foo(U32): U32} val is not a subtype of {bar(U32): U32} ref"},
    {"{foo(x: U32): U32 => x}", "{ref bar(U32): U32}",
      "{foo(U32): U32} val is not a subtype of {ref bar(U32): U32} ref"},
    {"{foo() => None}", "{bar()?}",
      "{foo()} val is not a subtype of {bar() ?} ref"},
    {"@{(x: U32): U32 => x}", "@{bar(U32): U32}",
      "@{(U32): U32} val is not a subtype of @{bar(U32): U32} val"},
    {"@{apply(x: U32): U32 => x}", "@{apply(U64): U32}",
      "@{(U32): U32} val is not a subtype of @{(U64): U32} val"},
    {"{(x: U32): U32 => x}", "{ref(U64): U32}",
      "{(U32): U32} val is not a subtype of {ref(U64): U32} ref"}
  };

  for(auto& test : cases)
  {
    std::string src = std::string(
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let f = ") + test.lambda + "\n"
      "    let g: " + test.type + " = f\n";
    SCOPED_TRACE(src);

    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");

    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((errormsg_t*)NULL, e);
    bool found = false;
    std::string notes;

    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
    {
      notes += std::string(f->msg) + "\n";
      found = found || (strstr(f->msg, test.printed) != NULL);
    }

    EXPECT_TRUE(found) << notes;

    // Reset the compiler state between cases.
    TearDown();
    SetUp();
  }
}


TEST_F(LambdaTest, InferWithTypeParamRefInLambdaTypeSignature)
{
  const char* src =
    "primitive Test[A: Any #share]\n"
    "  fun pass(a: A): None => None\n"
    "  fun apply(): {(A): None} =>\n"
    "    let that = this\n"
    "    {(a) => that.pass(a) }";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, LambdaCaptureUndefinedFieldExplicit)
{
  const char* src =
    "class Foo\n"
    "  let _x: USize\n"
    "  let _f: {(): USize}\n"
    "  new create() =>\n"
    "    _f = {()(_x) => _x }\n"
    "    _x = 42";

  const char* errs[] = {
    "can't capture field \"_x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 14));
}


TEST_F(LambdaTest, LambdaCaptureUndefinedFieldImplicit)
{
  const char* src =
    "class Foo\n"
    "  let _x: USize\n"
    "  let _f: {(): USize}\n"
    "  new create() =>\n"
    "    _f = {() => _x }\n"
    "    _x = 42";

  const char* errs[] = {
    "can't capture field \"_x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 17));
}


TEST_F(LambdaTest, LambdaCaptureUndefinedFieldImplicitNested)
{
  const char* src =
    "class Foo\n"
    "  let _x: USize\n"
    "  let _f: {(): USize}\n"
    "  new create() =>\n"
    "    _f = {() => digestof _x }\n"
    "    _x = 42";

  const char* errs[] = {
    "can't capture field \"_x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 26));
}


TEST_F(LambdaTest, LambdaCaptureDefinedFieldOk)
{
  const char* src =
    "class Foo\n"
    "  let _x: USize\n"
    "  let _f: {(): USize}\n"
    "  new create() =>\n"
    "    _x = 42\n"
    "    _f = {() => _x }";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TraitDefaultBodyWithExplicitLambdaCaptureParam)
{
  // From issue #5833 — explicit capture
  const char* src =
    "trait Concrete is Abstract1\n"
      "fun hello(x: U32): U32 =>\n"
        "let f = {()(x): U32 => x }\n"
        "f()\n"

    "trait Abstract1\n"
      "fun hello(x: U32): U32\n"

    "actor Main is Concrete\n"
      "new create(env: Env) =>\n"
        "hello(42)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, TraitDefaultBodyWithImplicitLambdaCaptureParam)
{
  // From issue #5833 — implicit capture
  const char* src =
    "trait Concrete is Abstract1\n"
      "fun hello(x: U32): U32 =>\n"
        "let f = {(): U32 => x }\n"
        "f()\n"

    "trait Abstract1\n"
      "fun hello(x: U32): U32\n"

    "actor Main is Concrete\n"
      "new create(env: Env) =>\n"
        "hello(42)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureFieldInBoxMethod)
{
  // From issue #1441 — explicit field capture in a box method should
  // viewpoint-adapt the field type through `this`.
  const char* src =
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  let _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun box _test(): {(): USize} =>\n"
    "    {()(_data): USize => _data.val_method()}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureFieldVarInBoxMethod)
{
  // From issue #1441 — var field capture in a box method.
  const char* src =
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  var _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun box _test(): {(): USize} =>\n"
    "    {()(_data): USize => _data.val_method()}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureFieldInRefMethod)
{
  // Field capture in a ref method should still work (ref->ref = ref).
  const char* src =
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  let _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun ref _test(): {(): USize} =>\n"
    "    {()(_data): USize => _data.val_method()}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureFieldEmbedInBoxMethod)
{
  // Embed field capture in a box method.
  const char* src =
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  embed _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun box _test(): {(): USize} =>\n"
    "    {()(_data): USize => _data.val_method()}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureFieldInValMethod)
{
  // Field capture in a val method: val->ref = val.
  const char* src =
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  let _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun val _test(): {(): USize} =>\n"
    "    {()(_data): USize => _data.val_method()}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectImplicitCaptureFieldInBoxMethod)
{
  // From issue #1441 — implicit field capture via object literal
  // in a box method should viewpoint-adapt through `this`.
  const char* src =
    "interface Sizable\n"
    "  fun size_of(): USize\n"
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  let _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun box _test(): Sizable =>\n"
    "    object is Sizable\n"
    "      fun size_of(): USize => _data.val_method()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectImplicitCaptureFieldVarInBoxMethod)
{
  // Implicit var field capture via object literal in a box method.
  const char* src =
    "interface Sizable\n"
    "  fun size_of(): USize\n"
    "class Bar\n"
    "  fun val_method(): USize => 0\n"
    "class Foo\n"
    "  var _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun box _test(): Sizable =>\n"
    "    object is Sizable\n"
    "      fun size_of(): USize => _data.val_method()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureFieldInBoxMethodRejectsRefCall)
{
  // A field captured through box this should be box-typed, so calling
  // a ref method on it must fail.
  const char* src =
    "class Bar\n"
    "  fun ref mut_method(): USize => 0\n"
    "class Foo\n"
    "  let _data: Bar\n"
    "  new create() => _data = Bar\n"
    "  fun box _test(): {(): USize} =>\n"
    "    {()(_data): USize => _data.mut_method()}";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(LambdaTest, LambdaBareCaptureFieldInTagMethod)
{
  // From issue #5947 — bare field capture in a tag method must report
  // the enclosing type, not the lambda's own receiver.
  const char* src =
    "class Foo\n"
    "  let _data: String ref\n"
    "  new create() => _data = String\n"
    "  fun tag _test() =>\n"
    "    {()(_data) => None }";

  TEST_ERRORS_1(src, "can't read a field through Foo tag");
}

TEST_F(LambdaTest, LambdaBareCaptureFieldVarInTagMethod)
{
  // From issue #5947 — var field capture in a tag method.
  const char* src =
    "class Foo\n"
    "  var _data: String ref\n"
    "  new create() => _data = String\n"
    "  fun tag _test() =>\n"
    "    {()(_data) => None }";

  TEST_ERRORS_1(src, "can't read a field through Foo tag");
}

TEST_F(LambdaTest, ObjectImplicitCaptureFieldInTagMethod)
{
  // From issue #5947 — implicit field capture via object literal
  // in a tag method must report the enclosing type.
  const char* src =
    "interface Runnable\n"
    "  fun apply(): None\n"
    "class Foo\n"
    "  let _data: String ref\n"
    "  new create() => _data = String\n"
    "  fun tag _test(): Runnable =>\n"
    "    object is Runnable\n"
    "      fun apply() => let x = _data\n"
    "    end";

  TEST_ERRORS_1(src, "can't read a field through Foo tag");
}

TEST_F(LambdaTest, PartialConstructorPackageAliasIR)
{
  const char* other =
    "class Ng\n"
    "  let _x: U8\n"
    "  new create(x: U8) => _x = x\n"
    "  fun get(): U8 => _x\n"

    "type NgA is Ng\n"

    "primitive P\n"
    "  new create() => None\n"

    "class Foo[A: Any val]\n"
    "  let _a: A\n"
    "  new make(a: A) => _a = a\n"
    "  fun get(): A => _a\n"

    "type GenA[B: Any val] is Foo[B]";

  const char* pkg =
    "use l = \"other\"\n"

    "trait Maker\n"
    "  fun make_ng(): U8 =>\n"
    "    let f = l.Ng~create(1)\n"
    "    f().get()";

  const char* src =
    "use l = \"other\"\n"
    "use p = \"pkg\"\n"

    "actor Main is p.Maker\n"
    "  new create(env: Env) =>\n"
    "    let f1 = l.Ng~create(1)\n"
    "    let f2 = l.Ng~create()\n"
    "    let f3 = l.P~create()\n"
    "    let f4 = l.Foo[U8]~make(1)\n"
    "    let f5 = l.Foo~make(U8(1))\n"
    "    let f6 = l.NgA~create(1)\n"
    "    let f7 = l.GenA[U8]~make(1)\n"
    "    f1().get()\n"
    "    f2(U8(2)).get()\n"
    "    f3()\n"
    "    f4().get()\n"
    "    f5().get()\n"
    "    f6().get()\n"
    "    f7().get()\n"
    "    make_ng()";

  add_module("other", other);
  add_module("pkg", pkg);
  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, PartialConstructorPackageAliasTypeParamNameCollision)
{
  const char* pkg =
    "primitive Ng\n"
    "  new create() => None";

  const char* src =
    "use l = \"pkg\"\n"

    "class Holder[Ng: Any val]\n"
    "  fun make_ctor(): {(): l.Ng} val =>\n"
    "    l.Ng~create()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Holder[U8].make_ctor()\n"
    "    let b = Holder[String].make_ctor()\n"
    "    a()\n"
    "    b()";

  add_module("pkg", pkg);
  DO(test_compile(src, "verify"));

  ast_t* anon = NULL;
  for(ast_t* file = ast_child(module); (file != NULL) && (anon == NULL);
    file = ast_sibling(file))
  {
    for(ast_t* entity = ast_child(file); entity != NULL;
      entity = ast_sibling(entity))
    {
      if(((ast_id(entity) == TK_CLASS) || (ast_id(entity) == TK_PRIMITIVE)) &&
        (ast_name(ast_child(entity))[0] == '$'))
      {
        anon = entity;
        break;
      }
    }
  }
  ASSERT_NE((void*)NULL, anon);
  ASSERT_ID(TK_NONE, ast_childidx(anon, 1));
}

TEST_F(LambdaTest, LambdaDuplicateLetReportsSingleError)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f(): U8 =>\n"
    "    let l = {(): U8 => let a = U8(1); let a = U8(2); a }\n"
    "    l()\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, BareLambdaDuplicateLetReportsSingleError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = @{(): U8 => let a = U8(1); let a = U8(2); a }\n"
    "    None";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, ObjectLiteralDuplicateLetReportsSingleError)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f(): U8 =>\n"
    "    let o = object\n"
    "      fun g(): U8 => let a = U8(1); let a = U8(2); a\n"
    "    end\n"
    "    o.g()\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, LambdaInvalidIftypeSubjectReportsSingleError)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f(): U8 =>\n"
    "    let l = {(): U8 =>\n"
    "      iftype U8 <: U8 then U8(1) else U8(2) end\n"
    "    }\n"
    "    l()\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()";

  TEST_ERRORS_1(src,
    "the subtype in an iftype condition must be a type parameter or a tuple of "
    "type parameters");
}

TEST_F(LambdaTest, ObjectLiteralInvalidIftypeSubjectReportsSingleError)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f(): U8 =>\n"
    "    let o = object\n"
    "      fun g(): U8 =>\n"
    "        iftype U8 <: U8 then U8(1) else U8(2) end\n"
    "    end\n"
    "    o.g()\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()";

  TEST_ERRORS_1(src,
    "the subtype in an iftype condition must be a type parameter or a tuple of "
    "type parameters");
}

TEST_F(LambdaTest, TraitDefaultLambdaDuplicateLetReportsSingleError)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8 =>\n"
    "    let l = {(): U8 => let a = U8(1); let a = U8(2); a }\n"
    "    l()\n"
    "class C is T\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => C.f()";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, ObjectLiteralTwoMethodsScopeErrorsReportedOnceEach)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun a() => let x = U8(1); let x = U8(2)\n"
    "      fun b() => let y = U8(1); let y = U8(2)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_2(src, "can't reuse name 'x'", "can't reuse name 'y'");
}

TEST_F(LambdaTest, LambdaUndefinedCaptureReportsSingleError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = {() => z }\n"
    "    None";

  TEST_ERRORS_1(src, "cannot capture \"z\", variable not defined");
}

TEST_F(LambdaTest, ObjectLiteralUndefinedCaptureReportsSingleError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun g() => z\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "cannot capture \"z\", variable not defined");
}

TEST_F(LambdaTest, ObjectLiteralMixedValidAndUndefinedCaptureReportsSingleError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ok = U8(1)\n"
    "    let o = object\n"
    "      fun g() =>\n"
    "        let k = ok\n"
    "        let bad = z\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "cannot capture \"z\", variable not defined");
}

TEST_F(LambdaTest, DefaultArgLambdaDuplicateLetReportsSingleError)
{
  const char* src =
    "class C\n"
    "  fun m(x: U8 = ({(): U8 => let a = U8(1); let a = U8(2); a })()) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.m()";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, ObjectLiteralFieldInitAndMethodScopeErrorReportsSingleError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let n: U8 = U8(7)\n"
    "      fun g(): U8 => let a = n; let a = U8(2); a\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, ValidLambdaAndObjectLiteralWithImplicitCaptureCompile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let base = U8(1)\n"
    "    let l = {(): U8 => let a = base; a }\n"
    "    let o = object\n"
    "      let n: U8 = U8(2)\n"
    "      fun g(): U8 => let a = base; n\n"
    "    end\n"
    "    l()\n"
    "    o.g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaImplicitSelfCaptureUntypedLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = {() => x }\n"
    "    None";

  TEST_ERRORS_1(src, "cannot infer type of x");
}

TEST_F(LambdaTest, ObjectLiteralImplicitSelfCaptureUntypedLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = object\n"
    "      fun f() => x\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "cannot infer type of x");
}

// The capture reads x where it is written, before the let gives x a value.
TEST_F(LambdaTest, LambdaExplicitSelfCaptureUntypedLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = {()(x) => x }\n"
    "    None";

  TEST_ERRORS_1(src, "cannot infer type of x");
}

TEST_F(LambdaTest, ObjectLiteralTwoUndefinedCapturesReportedOnceEach)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun a() => z1\n"
    "      fun b() => z2\n"
    "    end\n"
    "    None";

  TEST_ERRORS_2(src,
    "cannot capture \"z1\", variable not defined",
    "cannot capture \"z2\", variable not defined");
}

TEST_F(LambdaTest, ActorObjectLiteralDuplicateLetReportsSingleError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      be b() => let a = U8(1); let a = U8(2)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't reuse name 'a'");
}

TEST_F(LambdaTest, LambdaImplicitCaptureSelfParamInDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: U8 = ({() => a })()) => None";

  TEST_ERRORS_1(src, "can't reference a parameter in a default argument");
}

TEST_F(LambdaTest, LambdaExplicitCaptureSelfParamInDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: U8 = ({()(a) => a })()) => None";

  TEST_ERRORS_1(src, "can't reference a parameter in a default argument");
}

TEST_F(LambdaTest, ObjectLiteralImplicitCaptureSelfParamInDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: U8 = (object fun apply(): U8 => a end)()) => None";

  TEST_ERRORS_1(src, "can't reference a parameter in a default argument");
}

TEST_F(LambdaTest, LambdaImplicitCaptureLaterParamInDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: U8 = ({() => b })(), b: U8 = 1) => None";

  TEST_ERRORS_1(src, "can't reference a parameter in a default argument");
}

TEST_F(LambdaTest, LambdaImplicitCaptureFieldInForwardClassDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f()\n"
    "class C\n"
    "  let _x: U8 = 1\n"
    "  fun f(a: U8 = ({() => _x })()) => None";

  TEST_ERRORS_1(src, "can't reference 'this' in a default argument");
}

TEST_F(LambdaTest, LambdaExplicitCaptureFieldInForwardClassDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f()\n"
    "class C\n"
    "  let _x: U8 = 1\n"
    "  fun f(a: U8 = ({()(_x) => _x })()) => None";

  TEST_ERRORS_1(src, "can't reference 'this' in a default argument");
}

TEST_F(LambdaTest, ObjectLiteralImplicitCaptureFieldInForwardClassDefaultArg)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f()\n"
    "class C\n"
    "  let _x: U8 = 1\n"
    "  fun f(a: U8 = (object fun apply(): U8 => _x end)()) => None";

  TEST_ERRORS_1(src, "can't reference 'this' in a default argument");
}

TEST_F(LambdaTest, LambdaImplicitCaptureFieldInBareMethod)
{
  const char* src =
    "class C\n"
    "  let _x: U8 = 1\n"
    "  fun @bare() =>\n"
    "    let l = {() => _x }";

  TEST_ERRORS_1(src, "can't reference 'this' in a bare method");
}

TEST_F(LambdaTest, LambdaExplicitCaptureFieldInBareMethod)
{
  const char* src =
    "class C\n"
    "  let _x: U8 = 1\n"
    "  fun @bare() =>\n"
    "    let l = {()(_x) => _x }";

  TEST_ERRORS_1(src, "can't reference 'this' in a bare method");
}

TEST_F(LambdaTest, ObjectLiteralImplicitCaptureFieldInBareMethod)
{
  const char* src =
    "class C\n"
    "  let _x: U8 = 1\n"
    "  fun @bare() =>\n"
    "    let o = object fun apply(): U8 => _x end";

  TEST_ERRORS_1(src, "can't reference 'this' in a bare method");
}

TEST_F(LambdaTest, LambdaCaptureLaterNonCapturableMethodReportsCannotCapture)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    let l = {()(m) => None }\n"
    "  fun m() => None";

  TEST_ERRORS_1(src,
    "cannot capture \"m\", can only capture fields, parameters and "
    "local variables");
}

TEST_F(LambdaTest, ObjectLiteralInFieldInitCapturingLaterFieldRejected)
{
  const char* src =
    "class C\n"
    "  let _o: Any = object fun apply(): U8 => _x end\n"
    "  let _x: U8 = 1";

  const char* errs[] = {"declaration of '_x' appears after use", NULL};
  DO(test_errors_at(src, errs, 2, 43));
}

TEST_F(LambdaTest, LambdaCaptureLocalInsideDefaultArgCompiles)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: U8 = (let x: U8 = 1; ({(): U8 => x })())) => None";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, NestedLambdaCaptureOwnParamInsideDefaultArgCompiles)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun f(a: U8 = ({(p: U8): U8 => ({(): U8 => p })() })(1)) => None";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureParamAndLocalInBareMethodCompiles)
{
  const char* src =
    "class C\n"
    "  fun @bare(p: U8): U8 =>\n"
    "    let x: U8 = 1\n"
    "    let l = {(): U8 => p + x }\n"
    "    l()";

  TEST_COMPILE(src);
}

// Whether an object literal's field initialisers and captures, and a lambda's
// captures, compile depends on each variable's status where the literal or
// lambda is written. Each suite runs every form in every context. Every form
// must give the result that the context lists, which is the result of the
// Plain form.

static const char* status_header =
  "class C\n"
  "  new create() => None\n"
  "  fun size(): USize => 0\n"
  "\n"
  "primitive P\n";

static std::string replace_form(std::string text, const std::string& form)
{
  size_t at = text.find('H');
  text.replace(at, 1, form);
  return text;
}

struct ConsumeContext
{
  const char* name;
  // "let", "var" or "param": how x is declared.
  const char* decl;
  // The body after the declaration of x; H is replaced by the form.
  const char* body;
  // err1 is NULL when the program compiles. err2 is NULL unless there is a
  // second error.
  const char* err1;
  const char* err2;
  size_t line;
  size_t pos;
};

struct StatusForm
{
  const char* name;
  const char* text;
  // The column of the first x when the form starts at column 5, or 0 when the
  // context gives the position.
  size_t pos;
};

static const char* consumed_msg =
  "can't use a consumed local or field in an expression";
static const char* undefined_msg =
  "can't use an undefined variable in an expression";
static const char* loop_msg = "identifier 'x' is consumed when the loop exits";

static const ConsumeContext consume_contexts[] =
{
  {"UseAfter", "let", "H\n    x", consumed_msg, NULL, 9, 5},
  {"Param", "param", "H\n    x", consumed_msg, NULL, 8, 5},
  {"If", "let", "if c then\n      H\n    end\n    x", consumed_msg, NULL,
    11, 5},
  {"Match", "var", "match c\n    | true => H\n    end\n    x", consumed_msg,
    NULL, 11, 5},
  {"Recover", "let", "let o = recover H; None end\n    x", consumed_msg, NULL,
    9, 5},
  {"TryElse", "let", "try\n      H\n      error\n    else\n      x\n    end",
    consumed_msg, NULL, 12, 7},
  {"While", "let", "while c do\n      H\n    end", loop_msg, NULL, 8, 5},
  {"Repeat", "let", "repeat\n      H\n    until c end", loop_msg, NULL, 8, 5},
  {"TryThen", "let", "try\n      H\n    then\n      x\n    end", consumed_msg,
    NULL, 11, 7},
  {"RepeatUntil", "let", "repeat\n      H\n    until (x; c) end",
    loop_msg, consumed_msg, 8, 5},
  {"SecondConsume", "let", "H\n    let z: C iso = consume x", consumed_msg,
    NULL, 9, 28},
  {"ThenElse", "let",
    "if c then\n      H\n    else\n      let z: C iso = consume x\n    end",
    NULL, NULL, 0, 0},
  {"Reassign", "var",
    "H\n    x = recover C end\n    let z: C iso = consume x", NULL, NULL, 0,
    0},
  {"WhileReassign", "var",
    "while c do\n      H\n      x = recover C end\n    end", NULL, NULL, 0,
    0},
};

static const StatusForm consume_forms[] =
{
  {"Plain", "let y: C iso = consume x", 0},
  {"Let", "object let y: C iso = consume x end", 0},
  {"Var", "object var y: C iso = consume x end", 0},
  {"Nested",
    "object let o: Any ref = object let y: C iso = consume x end end", 0},
  {"LambdaInInit", "object let f: {(): None} ref = "
    "{()(y: C iso = consume x) => None} ref end", 0},
  {"LambdaValue", "{()(y: C iso = consume x) => None} ref", 0},
  {"LiteralInLambdaValue",
    "{()(o: Any ref = object let y: C iso = consume x end) => None} ref", 0},
  {"LetWithLocal", "object let y: C iso = (let k9: U8 = 0; consume x) end", 0},
  {"LambdaValueWithLocal",
    "{()(y: C iso = (let k9: U8 = 0; consume x)) => None} ref", 0},
  // An actor literal's field initialiser runs in the new actor, but its
  // consume of x runs where the literal is written.
  {"ActorLet", "object let y: C iso = consume x be go() => None end", 0},
  {"ActorVar", "object var y: C iso = consume x be go() => None end", 0},
  {"ActorLambdaValueInInit", "object let f: {(): None} val = "
    "{()(y: C val = consume x) => None} be go() => None end", 0},
  {"ActorLetWithLocal",
    "object let y: C iso = (let k9: U8 = 0; consume x) be go() => None end",
    0},
  {"ActorInInit", "object let o: Any tag = "
    "object let y: C iso = consume x be go() => None end end", 0},
  {"ActorInLambdaValue", "{()(o: Any tag = "
    "object let y: C iso = consume x be go() => None end) => None} ref", 0},
  {"LiteralVarInActorInit", "object let o: Any ref = "
    "object var y: C iso = consume x end be go() => None end", 0},
  {"LiteralInActorInit", "object let o: Any ref = "
    "object let y: C iso = consume x end be go() => None end", 0},
  {"ActorInActorInit", "object let o: Any tag = "
    "object let y: C iso = consume x be go() => None end be go() => None end",
    0},
  {"LambdaInLiteralInActorInit", "object let o: Any ref = "
    "object let f: {(): None} val = {()(y: C val = consume x) => None} end "
    "be go() => None end", 0},
};

class ObjectLiteralConsumeTest : public LambdaTest,
  public testing::WithParamInterface<
    std::tuple<ConsumeContext, StatusForm>>
{};

TEST_P(ObjectLiteralConsumeTest, MatchesPlainCode)
{
  const ConsumeContext& ctx = std::get<0>(GetParam());
  const StatusForm& form = std::get<1>(GetParam());

  std::string src = status_header;

  if(strcmp(ctx.decl, "param") == 0)
  {
    src += "  fun apply(c: Bool, x: C iso) =>\n";
  } else {
    src += "  fun apply(c: Bool) =>\n";
    src += std::string("    ") + ctx.decl + " x: C iso = recover C end\n";
  }

  src += "    " + replace_form(ctx.body, form.text);

  if(ctx.err1 == NULL)
  {
    DO(test_compile(src.c_str(), "verify"));
    return;
  }

  const char* errs[] = {ctx.err1, ctx.err2, NULL};
  DO(test_errors_at(src.c_str(), "verify", errs, ctx.line, ctx.pos));
}

INSTANTIATE_TEST_SUITE_P(Status, ObjectLiteralConsumeTest,
  testing::Combine(testing::ValuesIn(consume_contexts),
    testing::ValuesIn(consume_forms)),
  [](const testing::TestParamInfo<ObjectLiteralConsumeTest::ParamType>& info)
  {
    return std::string(std::get<0>(info.param).name) +
      std::get<1>(info.param).name;
  });

struct ReadContext
{
  const char* name;
  // The method body; H is replaced by the form.
  const char* body;
  // NULL when the program compiles.
  const char* err;
  size_t line;
  // Columns of indent before H beyond the four of the method body.
  size_t indent;
};

static const ReadContext read_contexts[] =
{
  {"Undefined", "var x: C ref\n    H\n    x = C", undefined_msg, 8, 0},
  {"PartlyDefined", "var x: C ref\n    if c then x = C end\n    H\n    x = C",
    undefined_msg, 9, 0},
  {"Consumed", "var x: C ref = C\n    consume x\n    H\n    x = C",
    consumed_msg, 9, 0},
  {"ConsumedInBranch", "var x: C ref = C\n"
    "    if c then let z: C ref = consume x end\n    H\n    x = C",
    consumed_msg, 9, 0},
  {"WhileUndefined",
    "var x: C ref\n    while c do\n      H\n      x = C\n    end\n    x = C",
    undefined_msg, 9, 2},
  {"ConsumedLater", "var x: C ref = C\n    H\n    let z: C ref = consume x",
    NULL, 0, 0},
};

static const StatusForm read_forms[] =
{
  {"Plain", "let n: USize = x.size()", 20},
  {"Init", "object let n: USize = x.size() end", 27},
  {"Method", "object fun n(): USize => x.size() end", 30},
  {"LambdaNoValue", "{()(x): USize => x.size()}", 9},
  {"LambdaNoValueUnused", "{()(x): None => None}", 9},
  {"LambdaValue", "{()(y: C ref = x): USize => y.size()}", 20},
  {"LambdaImplicit", "{(): USize => x.size()}", 19},
  {"NestedMethod",
    "object let o: Any ref = object fun n(): USize => x.size() end end", 54},
  {"InitLambdaImplicit",
    "object let f: {(): USize} ref = {(): USize => x.size()} ref end", 51},
  {"InitLambdaNoValue",
    "object let f: {(): USize} ref = {()(x): USize => x.size()} ref end", 41},
  {"LambdaValueLambdaNoValue",
    "{()(g: {(): USize} ref = {()(x): USize => x.size()} ref): None => None}",
    34},
  {"InitWithLocal", "object let n: USize = (let k9: U8 = 0; x.size()) end", 44},
  {"LambdaValueWithLocal",
    "{()(y: C ref = (let k9: U8 = 0; x)): USize => y.size()}", 37},
};

class ObjectLiteralReadTest : public LambdaTest,
  public testing::WithParamInterface<std::tuple<ReadContext, StatusForm>>
{};

TEST_P(ObjectLiteralReadTest, MatchesPlainCode)
{
  const ReadContext& ctx = std::get<0>(GetParam());
  const StatusForm& form = std::get<1>(GetParam());

  std::string src = status_header;
  src += "  fun apply(c: Bool) =>\n";
  src += "    " + replace_form(ctx.body, form.text);

  if(ctx.err == NULL)
  {
    TEST_COMPILE(src.c_str());
    return;
  }

  const char* errs[] = {ctx.err, NULL};
  DO(test_errors_at(src.c_str(), "verify", errs, ctx.line,
    form.pos + ctx.indent));
}

INSTANTIATE_TEST_SUITE_P(Status, ObjectLiteralReadTest,
  testing::Combine(testing::ValuesIn(read_contexts),
    testing::ValuesIn(read_forms)),
  [](const testing::TestParamInfo<ObjectLiteralReadTest::ParamType>& info)
  {
    return std::string(std::get<0>(info.param).name) +
      std::get<1>(info.param).name;
  });

TEST_F(LambdaTest, ObjectLiteralConsumeInInitThenUse)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "actor Sink\n"
    "  be sink(s: C iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun keep(x: C iso): C iso^ =>\n"
    "    object let y: None = Sink.sink(consume x) end\n"
    "    x";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 11, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitReadsUnsetField)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _s: C\n"
    "  let _o: Any\n"
    "  new create() =>\n"
    "    _o = object let n: USize = _s.size() end\n"
    "    _s = C";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 32));
}

TEST_F(LambdaTest, ObjectLiteralInitReadsUnsetFieldThroughThis)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _s: C\n"
    "  let _o: Any\n"
    "  new create() =>\n"
    "    _o = object let n: USize = this._s.size() end\n"
    "    _s = C";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 36));
}

TEST_F(LambdaTest, ObjectLiteralMethodCapturesUnsetField)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _s: C\n"
    "  let _t: C\n"
    "  new create() =>\n"
    "    _t = C\n"
    "    let o = object fun n(): USize => _s.size() xor _t.size() end\n"
    "    _s = C";

  const char* errs[] = {
    "can't capture field \"_s\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 38));
}

TEST_F(LambdaTest, ObjectLiteralCapturesFieldsAfterSet)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _s: C\n"
    "  new create() =>\n"
    "    _s = C\n"
    "    let o = object\n"
    "      let n: USize = _s.size()\n"
    "      fun m(): USize => _s.size()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitThisRefBeforeFieldsSet)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _a: U8\n"
    "  let _o: Any\n"
    "  new create() =>\n"
    "    _o = object let d: D ref = this end\n"
    "    _a = 1";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 9, 32));
}

TEST_F(LambdaTest, ObjectLiteralInitThisAllowed)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _a: U8\n"
    "  let _o: Any\n"
    "  new create() =>\n"
    "    _o = object let d: D tag = this end\n"
    "    _a = 1\n"
    "    let p = object let d: D ref = this end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitConsumeThenMethodCapture)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref = C\n"
    "    let o = object\n"
    "      let y: C ref = consume x\n"
    "      fun n(): USize => x.size()\n"
    "    end\n"
    "    x = C";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 25));
}

TEST_F(LambdaTest, ObjectLiteralInitConsumeThenLaterInitRead)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref = C\n"
    "    let o = object\n"
    "      let y: C ref = consume x\n"
    "      let n: USize = x.size()\n"
    "    end\n"
    "    x = C";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 22));
}

TEST_F(LambdaTest, ObjectLiteralInitReadThenLaterInitConsume)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: C iso = recover C end\n"
    "    let o = object\n"
    "      let n: USize = x.size()\n"
    "      let y: C iso = consume x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralReportsOnlyConsumedCapture)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: C val = recover C end\n"
    "    let w: C val = recover C end\n"
    "    let z: C val = consume x\n"
    "    let o = object fun n(): USize => x.size() xor w.size() xor "
    "x.size() end\n"
    "    let q: C val = consume w";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 38));
}

TEST_F(LambdaTest, ObjectLiteralConsumeAndCaptureInSameExpression)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref = C\n"
    "    (consume x, object fun n(): USize => x.size() end)\n"
    "    x = C";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 42));
}

TEST_F(LambdaTest, ObjectLiteralCaptureInThenConsumeInElse)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(c: Bool) =>\n"
    "    let x: C ref = C\n"
    "    if c then\n"
    "      let o = object fun n(): USize => x.size() end\n"
    "    else\n"
    "      let z: C ref = consume x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInTraitDefaultInitConsumeThenUse)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "trait T\n"
    "  fun f(x: C iso): USize =>\n"
    "    object let y: C iso = consume x end\n"
    "    x.size()\n"
    "\n"
    "class D is T";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 5));
}

TEST_F(LambdaTest, ObjectLiteralInTraitDefaultCaptureThenConsume)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "trait T\n"
    "  fun f(x: C iso): C iso^ =>\n"
    "    let o = object fun n(): Bool => x is x end\n"
    "    consume x\n"
    "\n"
    "class D is T";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaImplicitCaptureInLiteralInitUndefined)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref\n"
    "    let o = object let f: {(): USize} ref = {(): USize => x.size() "
    "} ref end\n"
    "    x = C";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 59));
}

TEST_F(LambdaTest, LambdaNoValueCaptureInLiteralInitThenConsume)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: C ref = C\n"
    "    let o = object let f: {(): None} ref = {()(x): None => None} ref end\n"
    "    let z: C ref = consume x";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitDefinesOuterVar)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): C iso^ =>\n"
    "    var x: C iso\n"
    "    let o = object let n: USize = (x = recover C end; 0) end\n"
    "    consume x";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalNotVisibleAfterLiteral)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object let a: U8 = (let t: U8 = 1; t) end\n"
    "    t";

  const char* errs[] = {
    "can't find declaration of 't'",
    NULL};
  DO(test_errors_at(src, errs, 8, 5));
}

TEST_F(LambdaTest, ObjectLiteralTwoInitsDeclareSameName)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: U8 = 1; t)\n"
    "      let b: U8 = (let t: U8 = 2; t)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralsInSameMethodDeclareSameName)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object let a: U8 = (let t: U8 = 1; t) end\n"
    "    let p = object let a: U8 = (let t: U8 = 2; t) end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralInitClosuresCaptureInitLocals)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let f: {(): U8} val = (let t: U8 = 1; {(): U8 => t } val)\n"
    "      let g: {(): U8} val = (let u: U8 = 2; {()(u): U8 => u } val)\n"
    "      let h: Any val = (let v: U8 = 3; object val fun m(): U8 => v end)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralInitMatchCaptureGeneric)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive _N\n"
    "class W[A: C #any]\n"
    "  let _it: Any\n"
    "  new create(value: (A | None)) =>\n"
    "    _it =\n"
    "      object\n"
    "        var _v: (A | _N) =\n"
    "          match \\exhaustive\\ consume value\n"
    "          | let a: A => consume a\n"
    "          | None => _N\n"
    "          end\n"
    "        fun ref get(): (A | _N) => _v = _N\n"
    "      end\n"
    "\n"
    "primitive P\n"
    "  fun apply() => W[C](None)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralMethodCantCaptureInitLocal)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: U8 = 1; t)\n"
    "      fun n(): U8 => t\n"
    "    end";

  const char* errs[] = {
    "cannot capture \"t\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 9, 22));
}

TEST_F(LambdaTest, ObjectLiteralCaptureInLoopConsumedWithoutReassign)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(c: Bool) =>\n"
    "    var x: C iso = recover C end\n"
    "    while c do\n"
    "      let o = object fun n(): Bool => x is x end\n"
    "      let z: C iso = consume x\n"
    "    end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitConsumeThenBreak)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "actor Sink\n"
    "  be sink(s: C iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso): C iso^ =>\n"
    "    while true do\n"
    "      object let a: None = if c then Sink.sink(consume x); break "
    "else None end end\n"
    "    end\n"
    "    consume x";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 60));
}

TEST_F(LambdaTest, ObjectLiteralInitConsumeThenReturn)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "actor Sink\n"
    "  be sink(s: C iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun f(c: Bool, x: C iso): C iso^ =>\n"
    "    object let a: None = if c then Sink.sink(consume x); return "
    "recover C end else None end end\n"
    "    consume x";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInClassFieldInitCapturesUnsetField)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "class D\n"
    "  let _c: C\n"
    "  let _o: Any tag = object tag fun f(): C tag => _c end\n"
    "  new create() =>\n"
    "    _c = C";

  const char* errs[] = {
    "can't capture field \"_c\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 6, 50));
}

TEST_F(LambdaTest, ObjectLiteralCapturesParamConsumedLater)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "actor Sink\n"
    "  be sink(s: C iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun f(x: C iso) =>\n"
    "    let o = object tag fun g(): None => x end\n"
    "    Sink.sink(consume x)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralCapturesLocalBeingDeclared)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let t: U8 = (let o = object fun f(): U8 => t end; 1)";

  const char* errs[] = {
    "can't use 't' inside its own initialiser",
    NULL};
  DO(test_errors_at(src, "verify", errs, 7, 48));
}

TEST_F(LambdaTest, LambdaCapturesLocalBeingDeclared)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let t: U8 = (let o = {(): U8 => t}; 1)";

  const char* errs[] = {
    "can't use 't' inside its own initialiser",
    NULL};
  DO(test_errors_at(src, "verify", errs, 7, 37));
}

TEST_F(LambdaTest, LambdaInTraitDefaultCaptureThenConsume)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "trait T\n"
    "  fun apply() =>\n"
    "    var x: C ref = C\n"
    "    let f = {(): USize => x.size()}\n"
    "    let z: C ref = consume x\n"
    "class D is T";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaInTraitDefaultConsumeThenCapture)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "trait T\n"
    "  fun apply() =>\n"
    "    var x: C ref = C\n"
    "    let z: C ref = consume x\n"
    "    let f = {(): USize => x.size()}\n"
    "    x = C\n"
    "class D is T";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 27));
}

TEST_F(LambdaTest, ObjectLiteralsKeepTheirOwnStatuses)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(c: Bool) =>\n"
    "    var x: C ref = C\n"
    "    let a = object fun n(): USize => x.size() end\n"
    "    let z: C ref = consume x\n"
    "    let b = object fun n(): USize => x.size() end\n"
    "    x = C";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 38));
}

TEST_F(LambdaTest, ObjectLiteralLaterInitCantConsumeInitLocal)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: C iso = recover C end; 0)\n"
    "      let b: C iso = consume t\n"
    "      fun n(): USize => t.size()\n"
    "    end";

  const char* errs[] = {
    "can't find declaration of 't'",
    "consume must take 'this', a local, or a parameter",
    NULL};
  DO(test_errors_at(src, errs, 9, 30));
}

TEST_F(LambdaTest, LambdaCaptureValueInLiteralInitLocalNotVisibleAfter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object\n"
    "      let a: {(): U8} val = {()(y: U8 = (let q: U8 = 1; q)): U8 => y}\n"
    "    end\n"
    "    q";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 6, 5));
}

TEST_F(LambdaTest, LiteralInitInLambdaCaptureValueLocalNotVisibleAfter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l =\n"
    "      {()(y: Any val = object val let a: U8 = (let q: U8 = 1; q) "
    "end): U8 => 0}\n"
    "    q";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 5, 5));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalNotVisibleAfter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(y: U8 = (let q: U8 = 1; q)): U8 => y}\n"
    "    q";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 4, 5));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalClashesWithLaterNoValueCapture)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(y: U8 = (let q: U8 = 1; q), q): U8 => q}\n"
    "    l()";

  const char* errs[] = {
    "can't reuse name 'q'",
    NULL};
  DO(test_errors_at(src, errs, 3, 26));
}

TEST_F(LambdaTest, LambdaLaterCaptureCantConsumeCaptureValueLocal)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let l = {()(y: U8 = (let q: C iso = recover C end; 0), z: C iso "
    "= consume q)\n"
    "      : USize => q.size()}";

  const char* errs[] = {
    "can't find declaration of 'q'",
    "consume must take 'this', a local, or a parameter",
    NULL};
  DO(test_errors_at(src, errs, 7, 79));
}

TEST_F(LambdaTest, PartialApplicationArgLiteralInitLocalNotVisibleAfter)
{
  const char* src =
    "primitive C\n"
    "  fun f(a: Any val, b: U8): U8 => b\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let g = C~f(object val let a: U8 = (let q: U8 = 1; q) end)\n"
    "    q";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 7, 5));
}

TEST_F(LambdaTest, PartialApplicationArgDeclaresLocal)
{
  const char* src =
    "primitive C\n"
    "  fun f(a: U8, b: U8): U8 => b\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let g = C~f((let q: U8 = 1; q))\n"
    "    g(0)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationReceiverDeclaresLocal)
{
  const char* src =
    "primitive C\n"
    "  fun f(a: U8, b: U8): U8 => b\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let g = (let r: C = C; r)~f(1)\n"
    "    g(0)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, RecoveredArrayLiteralHoldsDeclaringObjectLiteral)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): Array[Any val] iso^ =>\n"
    "    let a: Array[Any val] iso = [object val let f: U8 = (let z: U8 "
    "= 1; z) end]\n"
    "    consume a";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, RecoveredArrayElementDeclaresLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): Array[U8] iso^ =>\n"
    "    let a: Array[U8] iso = [(let z: U8 = 1; z)]\n"
    "    consume a";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, GenericMethodReceiverLiteralInitLocalNotVisibleAfter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let r = (object\n"
    "      let f: U8 = (let z: U8 = 7; z)\n"
    "      fun m[A: Any val](a: A): U8 => f\n"
    "    end).m(U8(2))\n"
    "    z";

  const char* errs[] = {
    "can't find declaration of 'z'",
    NULL};
  DO(test_errors_at(src, errs, 7, 5));
}

TEST_F(LambdaTest, DefaultTypeArgReceiverLiteralInitLocalNotVisibleAfter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let r = (object\n"
    "      let f: U8 = (let z: U8 = 7; z)\n"
    "      fun m[A: Any val = U8](): U8 => f\n"
    "    end).m()\n"
    "    z";

  const char* errs[] = {
    "can't find declaration of 'z'",
    NULL};
  DO(test_errors_at(src, errs, 7, 5));
}

TEST_F(LambdaTest, GenericMethodReceiverDeclaresLocal)
{
  const char* src =
    "primitive Q\n"
    "  fun m[A: Any val](a: A): U8 => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let r = (let z: Q = Q; z).m(U8(2))\n"
    "    r";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, BarePartialReceiverLiteralInitLocalNotVisibleAfter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let g = (object let f: U8 = (let z: U8 = 1; z) end; @{(): U8 => "
    "5})~apply()\n"
    "    z";

  const char* errs[] = {
    "can't find declaration of 'z'",
    NULL};
  DO(test_errors_at(src, errs, 4, 5));
}

TEST_F(LambdaTest, BarePartialApplicationReceiverDeclaresLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let g = (let z: U8 = 1; @{(): U8 => 5})~apply()\n"
    "    g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureShadowReassignDoesNotDefineOuter)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    var x: U8\n"
    "    let f = {()(x, y: U8 = (x = 42; 0)): U8 => x}\n"
    "    x";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 4, 17));
}

TEST_F(LambdaTest, LambdaNoValueCaptureCheckedBeforeLaterCaptureDefinesThisField)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create() =>\n"
    "    let f = {()(x, y: U8 = (this.x = 42; 0)): U8 => x}\n"
    "    x";

  const char* errs[] = {
    "can't capture field \"x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 4, 17));
}

TEST_F(LambdaTest, LambdaNoValueCaptureBeforeCaptureValueThatConsumes)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: C ref = C\n"
    "    let f = {()(x, y: C ref = consume x) => None}";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_errors_at(src, errs, 7, 31));
}

TEST_F(LambdaTest, LambdaCaptureValueBeforeLaterCaptureThatConsumesOuter)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: C ref = C\n"
    "    let f = {()(a: C ref = x, y: C ref = consume x) => None}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralConsumesFieldInItsOwnAssignment)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "class D\n"
    "  var _f: C iso = recover C end\n"
    "\n"
    "  fun ref n(): C iso^ =>\n"
    "    _f = (object let y: C iso = consume _f end; recover C end)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 8, 5, "'_f' is consumed here", 8, 33));
}

TEST_F(LambdaTest, LambdaNoValueCaptureOfConsumedParam)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(x: C iso) =>\n"
    "    let z: C iso = consume x\n"
    "    let f = {()(x) => None}";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 7, 17));
}

TEST_F(LambdaTest, LambdaNoValueCaptureOfConsumedLet)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: C iso = recover C end\n"
    "    let z: C iso = consume x\n"
    "    let f = {()(x) => None}";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 17));
}

TEST_F(LambdaTest, LambdaNoValueCaptureOfConsumedMatchCapture)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: (C iso | None)) =>\n"
    "    match consume a\n"
    "    | let x: C iso =>\n"
    "      let z: C iso = consume x\n"
    "      let f = {()(x) => None}\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 19));
}

TEST_F(LambdaTest, LambdaValueCaptureNamedLikeUnsetField)
{
  const char* src =
    "class D\n"
    "  let _x: U8\n"
    "  let _f: {(): U8} val\n"
    "\n"
    "  new create() =>\n"
    "    _f = {()(_x = U8(1)): U8 => _x} val\n"
    "    _x = 2";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, DeclaredLocalsReachCodeGeneration)
{
  // The program declares or assigns locals in code that the compiler moves or
  // gives its own scope: an object literal's field initialiser, a lambda's
  // capture value, a literal nested in a lambda body or a literal method, a
  // partial application, a generic call, or a recovered array. Then it
  // reuses the name of a local that ended with its sub-expression, or uses an
  // outer local that the sub-expression assigned.
  const char* src =
    "primitive C\n"
    "  fun f(a: U8, b: U8): U8 => b\n"
    "  fun g[A: Any val](a: A): U8 => 0\n"
    "  fun dg[A: Any val = U8](): U8 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = {()(y: U8 = (let q: U8 = 1; q), y2: U8 = (let q: U8 = 2; q))\n"
    "      : U8 => y + y2}\n"
    "    let p = C~f((let r: U8 = 2; r))\n"
    "    let r: U8 = 9\n"
    "    let c = (let s: C = C; s).g(U8(3))\n"
    "    let s: U8 = 9\n"
    "    let arr: Array[U8] iso = [(let z: U8 = 1; z)]\n"
    "    let o = object\n"
    "      let m: U8 = (let t1: U8 = 1; t1)\n"
    "      let n: U8 = (let t1: U8 = 2; t1)\n"
    "    end\n"
    "    let x: U8 = 4\n"
    "    let k = {()(a: U8 = x, w: U8 = consume x) => None}\n"
    "    let y3: U8 = 4\n"
    "    let k3 = {()(y3, w: U8 = (y3 = 5; y3)) => None}\n"
    "    let pr = (let u: C = C; u)~f(1)\n"
    "    let u: U8 = 9\n"
    "    let bp = (let v: U8 = 1; @{(): U8 => 5})~apply()\n"
    "    let v: U8 = 9\n"
    "    let dt = (let i: C = C; i).dg()\n"
    "    let i: U8 = 9\n"
    "    let gp = (let k2: C = C; k2)~g[U8](U8(4))\n"
    "    let k2: U8 = 9\n"
    "    var ov: U8\n"
    "    let o2 = object let a: U8 = (ov = 5; 0) end\n"
    "    let ovv = ov\n"
    "    let pn = C~f(where b = (let nq: U8 = 1; nq))\n"
    "    let nq: U8 = 9\n"
    "    let o4 = object let a4: U8 = (let r4: U8 = 1; r4) end\n"
    "    let r4: U8 = 2\n"
    "    let l5 = {()(a5: U8 = (let r5: U8 = 1; r5)): U8 => a5}\n"
    "    let r5: U8 = 2\n"
    "    let o6 = object\n"
    "      let a6: U8 = (let q6: U8 = 1; let f6 = {(): U8 => q6}; f6())\n"
    "    end\n"
    "    let l7 = {(): U8 =>\n"
    "      let inner = object let f: U8 = (let q7: U8 = 1; q7) end\n"
    "      inner.f }\n"
    "    let o8 = object\n"
    "      fun m(): U8 =>\n"
    "        let inner = object let f: U8 = (let q8: U8 = 1; q8) end\n"
    "        inner.f\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInClassFieldInitReadsUnsetField)
{
  const char* src =
    "class D\n"
    "  let _o: Any = object let n: U8 = _c end\n"
    "  let _c: U8\n"
    "\n"
    "  new create() =>\n"
    "    _c = 1";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 2, 36));
}

TEST_F(LambdaTest, ObjectLiteralInClassFieldInitThisRefBeforeFieldsSet)
{
  const char* src =
    "class D\n"
    "  let _o: Any = object let d: D ref = this end\n"
    "  let _c: U8\n"
    "\n"
    "  new create() =>\n"
    "    _c = 1";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 2, 39));
}

TEST_F(LambdaTest, LambdaInClassFieldInitCapturesFieldDeclaredAfter)
{
  const char* src =
    "class D\n"
    "  let _f: {(): U8} val = {()(_x): U8 => _x} val\n"
    "  let _x: U8 = 1";

  const char* errs[] = {
    "declaration of '_x' appears after use",
    NULL};
  DO(test_errors_at(src, errs, 2, 30));
}

TEST_F(LambdaTest, ObjectLiteralFieldConsumeDoesNotFlagItsMethods)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "\n"
    "primitive Sink\n"
    "  fun sink(s: B ref) => None\n"
    "\n"
    "primitive E\n"
    "  fun f(b: Bool): U8 ? => if b then error end; 3\n"
    "\n"
    "class C\n"
    "  var _s: B ref = B\n"
    "\n"
    "  fun ref g() =>\n"
    "    _s = (object\n"
    "      let a: None = Sink.sink(consume _s)\n"
    "      fun h(): U8 =>\n"
    "        var z: U8 = 0\n"
    "        try z = E.f(false)? end\n"
    "        z\n"
    "    end; B)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaFieldConsumeDoesNotFlagItsBody)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "\n"
    "primitive Sink\n"
    "  fun sink(s: B ref) => None\n"
    "\n"
    "primitive E\n"
    "  fun f(b: Bool): U8 ? => if b then error end; 3\n"
    "\n"
    "class C\n"
    "  var _s: B ref = B\n"
    "\n"
    "  fun ref g() =>\n"
    "    _s = ({()(a: None = Sink.sink(consume _s)): U8 =>\n"
    "      var z: U8 = 0\n"
    "      try z = E.f(false)? end\n"
    "      z\n"
    "    }; B)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitWithErrorKeepsItsAssignments)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref\n"
    "    var u: C ref\n"
    "    object let y: None = (x = C; u.f(); None) end\n"
    "    x.f()";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 34));
}

TEST_F(LambdaTest, ObjectLiteralInArgumentRunsBeforeReceiver)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun ref touch() => None\n"
    "\n"
    "actor Sink\n"
    "  be sink(c: C iso) => None\n"
    "\n"
    "class R\n"
    "  fun f(n: None) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(x: C iso) =>\n"
    "    (x.touch(); R).f(object let n: None = Sink.sink(consume x) end; None)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 13, 6));
}

TEST_F(LambdaTest, LambdaBodyCantUseCaptureValueLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(y: U8 = (let q: U8 = 1; q)): U8 => q}\n"
    "    l()";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 3, 52));
}

TEST_F(LambdaTest, ObjectLiteralMethodUsesFieldItsInitAssigns)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _s: C\n"
    "  let _o: Any\n"
    "\n"
    "  new create() =>\n"
    "    _o = object\n"
    "      let n: USize = (_s = C; 0)\n"
    "      fun m(): USize => _s.size()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitConsumesFieldTheAssignmentReassigns)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "class D\n"
    "  var b: C iso = recover C end\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: D ref) =>\n"
    "    a.b = (object let t: C iso = consume a.b end; recover C end)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInLambdaBodyConsumeThenUse)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {(x: C iso): C iso^ =>\n"
    "      object let y: C iso = consume x end\n"
    "      x\n"
    "    }";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 7));
}

TEST_F(LambdaTest, ObjectLiteralInLiteralMethodConsumeThenUse)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      fun f(x: C iso): C iso^ =>\n"
    "        object let y: C iso = consume x end\n"
    "        x\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 9));
}

TEST_F(LambdaTest, ObjectLiteralInLambdaBodyConsumesInBothBranches)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {(c: Bool, x: C iso) =>\n"
    "      if c then\n"
    "        object let y: C iso = consume x end\n"
    "      else\n"
    "        let z: C iso = consume x\n"
    "      end\n"
    "    }";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInDefaultArgConsumeThenUse)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: USize = (let x: C iso = C; "
    "object let y: C iso = consume x end; x; 0)) =>\n"
    "    None";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 80));
}

TEST_F(LambdaTest, ObjectLiteralInitAssignsFieldUsedAfterLiteral)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "class D\n"
    "  let _s: C\n"
    "  let _o: Any\n"
    "\n"
    "  new create() =>\n"
    "    _o = object let n: USize = (_s = C; 0) end\n"
    "    _s.size()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitExhaustiveMatchSetsField)
{
  const char* src =
    "class C\n"
    "  let _f: U8\n"
    "\n"
    "  new create(y: (U8 | None)) =>\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        (match y | let z: U8 => _f = z; z | None => _f = 0; 0 end)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// When an assignment consumes a field and reassigns it, a partial call is
// still allowed in the behaviours and field initialisers of an actor literal
// written in that assignment: they run in the new actor.
TEST_F(LambdaTest, ObjectLiteralFieldConsumeDoesNotFlagItsBehaviours)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "\n"
    "primitive Sink\n"
    "  fun sink(s: B ref) => None\n"
    "\n"
    "primitive E\n"
    "  fun f(b: Bool): U8 ? => if b then error end; 3\n"
    "\n"
    "class C\n"
    "  var _s: B ref = B\n"
    "\n"
    "  fun ref g() =>\n"
    "    _s = (Sink.sink(consume _s); object\n"
    "      be h() =>\n"
    "        var z: U8 = 0\n"
    "        try z = E.f(false)? end\n"
    "    end; B)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralFieldConsumeDoesNotFlagActorFieldInits)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "\n"
    "primitive Sink\n"
    "  fun sink(s: B ref) => None\n"
    "\n"
    "primitive E\n"
    "  fun f(b: Bool): U8 ? => if b then error end; 3\n"
    "\n"
    "class C\n"
    "  var _s: B ref = B\n"
    "\n"
    "  fun ref g() =>\n"
    "    _s = (Sink.sink(consume _s); object\n"
    "      let a: U8 = (var z: U8 = 0; try z = E.f(false)? end; z)\n"
    "      be h() => None\n"
    "    end; B)";

  DO(test_compile(src, "verify"));
}

// An actor literal's field initialiser runs in the actor's constructors, so
// an outer variable it names is captured with a sendable type.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureRefField)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "\n"
    "class C\n"
    "  var _s: B ref = B\n"
    "\n"
    "  fun ref g() =>\n"
    "    _s = (object\n"
    "      let a: B ref = _s\n"
    "      be h() => None\n"
    "    end; B)";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ArgumentCantCaptureLocalOfReceiverLiteralInit)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    (object\n"
    "      let a: U8 = (let q: U8 = 1; q)\n"
    "      fun run(g: {(): U8} ref): U8 => g()\n"
    "    end).run({(): U8 => q} ref)";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 6, 25));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalNameReusableInLaterBranch)
{
  const char* src =
    "primitive P\n"
    "  fun apply(c: Bool): U8 =>\n"
    "    let o = object let a: U8 = (let q: U8 = 1; q) end\n"
    "    if c then let q: U8 = 2 end\n"
    "    q";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 5, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalNamedLikeMethod)
{
  const char* src =
    "class C\n"
    "  fun size(): U8 => 1\n"
    "\n"
    "  fun f(): U8 =>\n"
    "    let o = object let a: U8 = (let size: U8 = 40; size) end\n"
    "    0";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralChecksEveryInitAfterAFailure)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref\n"
    "    var y: C ref\n"
    "    object\n"
    "      let a: USize = x.size()\n"
    "      let b: USize = y.size()\n"
    "    end\n"
    "    x = C\n"
    "    y = C";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 22));
}

TEST_F(LambdaTest, ObjectLiteralInLambdaBodyInitDeclaresLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {(): U8 =>\n"
    "      let inner = object let f: U8 = (let q: U8 = 1; q) end\n"
    "      inner.f }\n"
    "    l()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralInLiteralMethodInitMatchCapture)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object\n"
    "      fun m(y: (U8 | None)): U8 =>\n"
    "        let inner =\n"
    "          object let f: U8 = match y | let z: U8 => z else 0 end end\n"
    "        inner.f\n"
    "    end\n"
    "    o.m(U8(3))";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralInLiteralMethodInitDeclaresLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object\n"
    "      fun m(): U8 =>\n"
    "        let inner = object\n"
    "          let f: U8 = (let q: U8 = 1; q)\n"
    "          fun g(): U8 => f\n"
    "        end\n"
    "        inner.g()\n"
    "    end\n"
    "    o.m()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, NoValueCaptureCantNameReceiverLiteralInitLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    (object\n"
    "      let a: U8 = (let q: U8 = 1; q)\n"
    "      fun run(g: {(): U8} ref): U8 => g()\n"
    "    end).run({()(q): U8 => q} ref)";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 6, 18));
}

TEST_F(LambdaTest, AssignmentRightSideCantCaptureLeftSideLiteralInitLocal)
{
  const char* src =
    "interface Getter\n"
    "  fun apply(): U8\n"
    "\n"
    "class Box\n"
    "  var g: (Getter ref | None) = None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    (object\n"
    "      let a: U8 = (let q: U8 = 1; q)\n"
    "      let b: Box = Box\n"
    "      fun ref get(): Box => b\n"
    "    end).get().g = object fun apply(): U8 => q end";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 13, 46));
}

TEST_F(LambdaTest, ObjectLiteralInitIftypeInTraitDefaultMethod)
{
  const char* src =
    "trait T\n"
    "  fun f[A: Any val](a: A): U8 =>\n"
    "    object val\n"
    "      let s: U8 = iftype A <: U8 then a else 0 end\n"
    "      fun get(): U8 => s\n"
    "    end.get()\n"
    "\n"
    "class C is T";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralScopesEveryInitAfterAFailure)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let q: U8 = 1; let q: U8 = 2; q)\n"
    "      let b: U8 = (let r: U8 = 1; let r: U8 = 2; r)\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'q'",
    "can't reuse name 'r'",
    NULL};
  DO(test_errors_at(src, errs, 4, 39));
}

TEST_F(LambdaTest, ObjectLiteralMethodUsesFieldBeforeConsumeThis)
{
  const char* src =
    "class C\n"
    "  var _s: D ref = D\n"
    "  fun ref f(): (USize, C ref) =>\n"
    "    let o = object fun g(): USize => _s.size() end\n"
    "    let t = consume this\n"
    "    (o.g(), t)\n"
    "\n"
    "class D\n"
    "  new create() => None\n"
    "  fun size(): USize => 0";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaUsesFieldBeforeConsumeThis)
{
  const char* src =
    "class C\n"
    "  var _s: D ref = D\n"
    "  fun ref f(): (USize, C ref) =>\n"
    "    let o = {(): USize => _s.size()}\n"
    "    let t = consume this\n"
    "    (o(), t)\n"
    "\n"
    "class D\n"
    "  new create() => None\n"
    "  fun size(): USize => 0";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralMethodUsesFieldAfterConsumeThis)
{
  const char* src =
    "class C\n"
    "  var _s: D ref = D\n"
    "  fun ref f(): (USize, C ref) =>\n"
    "    let t = consume this\n"
    "    let o = object fun g(): USize => _s.size() end\n"
    "    (o.g(), t)\n"
    "\n"
    "class D\n"
    "  new create() => None\n"
    "  fun size(): USize => 0";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 38));
}

TEST_F(LambdaTest, ObjectLiteralLaterInitCantReadInitLocal)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: U8 = 1; t)\n"
    "      let b: U8 = t\n"
    "    end";

  const char* errs[] = {
    "can't find declaration of 't'",
    NULL};
  DO(test_errors_at(src, errs, 9, 19));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalNameReusableLaterInSameBlock)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object let a: U8 = (let t: U8 = 1; t) end\n"
    "    let t: U8 = 2\n"
    "    o.a + t";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureValueLocalNameReusableLater)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(a: U8 = (let q: U8 = 1; q)): U8 => a}\n"
    "    let q: U8 = 2\n"
    "    l() + q";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaLaterCaptureValueCantReadCaptureValueLocal)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(a: U8 = (let q: U8 = 1; q), b: U8 = q): U8 => a + b}\n"
    "    l()";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 7, 53));
}

TEST_F(LambdaTest, ObjectLiteralInitRecoveredArrayLocalNotVisibleAfter)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): USize =>\n"
    "    let o = object\n"
    "      let a: Array[C] iso = [(let q: C ref = C; q)]\n"
    "    end\n"
    "    q.size()";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 10, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitAsLocalNotVisibleAfter)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): USize ? =>\n"
    "    let o = object\n"
    "      let a: C ref = (let q: Any ref = C; q) as C ref\n"
    "    end\n"
    "    q.size()";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 10, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitWithLocalExhaustiveMatchSetsField)
{
  const char* src =
    "class C\n"
    "  let _f: U8\n"
    "\n"
    "  new create(y: (U8 | None)) =>\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        (let k: U8 = 1\n"
    "        match y | let z: U8 => _f = z; z | None => _f = k; k end)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ExhaustiveMatchSetsFieldInPlainBlock)
{
  const char* src =
    "class C\n"
    "  let _f: U8\n"
    "\n"
    "  new create(y: (U8 | None)) =>\n"
    "    let a: U8 =\n"
    "      (let k: U8 = 1\n"
    "      match y | let z: U8 => _f = z; z | None => _f = k; k end)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureValueWithLocalExhaustiveMatchSetsField)
{
  const char* src =
    "class C\n"
    "  let _f: U8\n"
    "\n"
    "  new create(y: (U8 | None)) =>\n"
    "    let l = {()(a: U8 =\n"
    "      (let k: U8 = 1\n"
    "      match y | let z: U8 => _f = z; z | None => _f = k; k end)) => None}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaTwoCaptureValuesConsumeSameLocal)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(x: C iso) =>\n"
    "    let l = {()(a: C iso = (let k: U8 = 0; consume x),\n"
    "      b: C iso = consume x) => None}";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 26));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalNamedLikeMethod)
{
  const char* src =
    "class D\n"
    "  fun size(): U8 => 1\n"
    "\n"
    "  fun f(): U8 =>\n"
    "    let l = {()(a: U8 = (let size: U8 = 40; size)): U8 => a}\n"
    "    l()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureValueDefinesOuterVar)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    var ov: U8\n"
    "    let l = {()(a: U8 = (let k: U8 = 0; ov = 5; k)): U8 => a}\n"
    "    ov";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, DontCareCaptureValueLocalNotVisibleAfter)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(_: U8 = (let z: U8 = 7; z)) => None}\n"
    "    z";

  const char* errs[] = {
    "can't find declaration of 'z'",
    NULL};
  DO(test_errors_at(src, errs, 8, 5));
}

TEST_F(LambdaTest, UntypedDontCareCaptureValueLocalNotVisibleAfter)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(_ = (let z: U8 = 7; z)) => None}\n"
    "    z";

  const char* errs[] = {
    "can't find declaration of 'z'",
    NULL};
  DO(test_errors_at(src, errs, 8, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitWithLocalDefinesOuterVar)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(): C iso^ =>\n"
    "    var x: C iso\n"
    "    let o = object\n"
    "      let n: USize = (let k: USize = 0; x = recover C end; k)\n"
    "    end\n"
    "    consume x";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitWithLocalConsumesOuter)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(x: C iso): USize =>\n"
    "    let o = object let a: C iso = (let k: U8 = 0; consume x) end\n"
    "    x.size()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 8, 5));
}

TEST_F(LambdaTest, ObjectLiteralInitPartlySetsFieldSetLater)
{
  const char* src =
    "class C\n"
    "  var _f: U8\n"
    "\n"
    "  new create(n: U8, c: Bool) =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: U8 = n; if c then _f = 1 end; t)\n"
    "    end\n"
    "    _f = 2";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaCaptureValuePartlySetsFieldSetLater)
{
  const char* src =
    "class C\n"
    "  var _f: U8\n"
    "\n"
    "  new create(n: U8) =>\n"
    "    let l =\n"
    "      {()(a: U8 =\n"
    "        (let t: U8 = n; match t | 0 => _f = 1 end; t)): U8 => a}\n"
    "    _f = 2";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitTrySetsFieldSetLater)
{
  const char* src =
    "actor A\n"
    "  var _f: U8\n"
    "\n"
    "  new create(n: U8, c: Bool) =>\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        (let t: U8 = n; try if c then error end; _f = 1 end; t)\n"
    "    end\n"
    "    _f = 2";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitWithLocalAndErrorKeepsItsAssignments)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref\n"
    "    var u: C ref\n"
    "    object\n"
    "      let y: None = (let k: U8 = 0; x = C; u.f(); None)\n"
    "    end\n"
    "    x.f()";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 10, 44));
}

TEST_F(LambdaTest, LambdaCaptureValueWithLocalAndErrorKeepsItsAssignments)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "  fun f() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: C ref\n"
    "    var u: C ref\n"
    "    {()(y: None = (let k: U8 = 0; x = C; u.f(); None)) => None}\n"
    "    x.f()";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 42));
}

TEST_F(LambdaTest, LambdaCaptureValueIftype)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](): U8 =>\n"
    "    let l = {()(c: U8 = iftype A <: U8 then 1 else 2 end): U8 => c}\n"
    "    l()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8]() + P.f[None]()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureValueIftypeInLiteralMethod)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](): U8 =>\n"
    "    let o = object\n"
    "      fun g(): U8 =>\n"
    "        let l = {()(c: U8 = iftype A <: U8 then 1 else 2 end): U8 => c}\n"
    "        l()\n"
    "    end\n"
    "    o.g()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U8]() + P.f[None]()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralFieldConsumeDoesNotFlagItsConstructors)
{
  const char* src =
    "class B\n"
    "  new create() => None\n"
    "\n"
    "primitive Sink\n"
    "  fun sink(s: B ref) => None\n"
    "\n"
    "primitive E\n"
    "  fun f(b: Bool): U8 ? => if b then error end; 3\n"
    "\n"
    "class C\n"
    "  var _s: B ref = B\n"
    "  new create() => None\n"
    "  fun ref g() =>\n"
    "    _s = (Sink.sink(consume _s); object\n"
    "      new other() =>\n"
    "        var z: U8 = 0\n"
    "        try z = E.f(false)? end\n"
    "    end; B)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, NestedObjectLiteralInitExhaustiveMatchSetsField)
{
  const char* src =
    "class C\n"
    "  let _f: U8\n"
    "\n"
    "  new create(y: (U8 | None)) =>\n"
    "    let o = object\n"
    "      let i: Any ref = (let j: U8 = 2; object\n"
    "        let a: U8 =\n"
    "          (let k: U8 = j\n"
    "          match y | let z: U8 => _f = z; z | None => _f = k; k end)\n"
    "      end)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralInitConsumeBeforeLaterInitErrorPoint)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun ref push() => None\n"
    "\n"
    "primitive Keep\n"
    "  fun apply(c: C iso) => None\n"
    "\n"
    "primitive Fail\n"
    "  fun apply(): U8 ? => error\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var s: C iso = recover C end\n"
    "    try\n"
    "      let o = object\n"
    "        let a: Bool = (Keep(consume s); true)\n"
    "        let b: U8 = Fail()?\n"
    "      end\n"
    "    else\n"
    "      s.push()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 20, 7));
}

TEST_F(LambdaTest, LambdaCaptureValueConsumeBeforeLaterErrorPoint)
{
  const char* src =
    "class C\n"
    "  new iso create() => None\n"
    "  fun ref push() => None\n"
    "\n"
    "primitive Keep\n"
    "  fun apply(c: C iso) => None\n"
    "\n"
    "primitive Fail\n"
    "  fun apply(): U8 ? => error\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var s: C iso = recover C end\n"
    "    try\n"
    "      let l =\n"
    "        {()(a: Bool = (Keep(consume s); true), b: U8 = Fail()?)\n"
    "          : U8 => b}\n"
    "    else\n"
    "      s.push()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 19, 7));
}

TEST_F(LambdaTest, LaterCaptureValuePointsAtCaptureValueLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(a: U8 = (let q: U8 = 1; q), b: U8 = q): U8 => a + b}\n"
    "    l()";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 3, 53));
  DO(test_first_info_at(
    "'q' is declared here, and it is visible only in this capture value",
    3, 26));
}

TEST_F(LambdaTest, LaterInitPointsAtInitLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: U8 = 1; t)\n"
    "      let b: U8 = t\n"
    "    end";

  const char* errs[] = {
    "can't find declaration of 't'",
    NULL};
  DO(test_errors_at(src, errs, 5, 19));
  DO(test_first_info_at(
    "'t' is declared here, and it is visible only in this field initialiser",
    4, 20));
}

TEST_F(LambdaTest, UseAfterLambdaPointsAtCaptureValueLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(a: U8 = (let q: U8 = 1; q)): U8 => a}\n"
    "    q";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_errors_at(src, errs, 4, 5));
  DO(test_first_info_at(
    "'q' is declared here, and it is visible only in this capture value",
    3, 26));
}

TEST_F(LambdaTest, UndeclaredNameHasNoFieldInitInfo)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(a: U8 = (let q: U8 = 1; q)): U8 => a}\n"
    "    zz";

  const char* errs[] = {
    "can't find declaration of 'zz'",
    NULL};
  DO(test_errors_at(src, errs, 4, 5));
  DO(test_first_info_at(NULL, 0, 0));
}

TEST_F(LambdaTest, LambdaBodyUsePointsAtCaptureValueLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(a: U8 = (let q: U8 = 1; q)): U8 => q}\n"
    "    l()";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 3, 52));
  DO(test_first_info_at(
    "'q' is declared here, and it is visible only in this capture value",
    3, 26));
}

TEST_F(LambdaTest, ObjectLiteralMethodUsePointsAtInitLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object\n"
    "      let a: U8 = (let t: U8 = 1; t)\n"
    "      fun f(): U8 => t\n"
    "    end\n"
    "    o.f()";

  const char* errs[] = {
    "cannot capture \"t\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 5, 22));
  DO(test_first_info_at(
    "'t' is declared here, and it is visible only in this field initialiser",
    4, 20));
}

TEST_F(LambdaTest, LaterLambdaBodyPointsAtEarlierInitLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let o = object let a: U8 = (let t: U8 = 1; t) end\n"
    "    let l = {(): U8 => t}\n"
    "    l()";

  const char* errs[] = {
    "cannot capture \"t\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 4, 24));
  DO(test_first_info_at(
    "'t' is declared here, and it is visible only in this field initialiser",
    3, 33));
}

TEST_F(LambdaTest, NoValueCapturePointsAtCaptureValueLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l1 = {()(a: U8 = (let q: U8 = 1; q)) => None}\n"
    "    let l2 = {()(q): U8 => q}\n"
    "    l2()";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 4, 18));
  DO(test_first_info_at(
    "'q' is declared here, and it is visible only in this capture value",
    3, 27));
}

TEST_F(LambdaTest, UseAfterHidingBranchHasNoFieldInitInfo)
{
  const char* src =
    "primitive P\n"
    "  fun apply(c: Bool): U8 =>\n"
    "    if c then\n"
    "      let o = object let a: U8 = (let t: U8 = 1; t) end\n"
    "    end\n"
    "    t";

  const char* errs[] = {
    "can't find declaration of 't'",
    NULL};
  DO(test_errors_at(src, errs, 6, 5));
  DO(test_first_info_at(NULL, 0, 0));
}

TEST_F(LambdaTest, LambdaBodyUsePointsAtLiteralInitLocalInSameBody)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {(): U8 =>\n"
    "      (object let a: U8 = (let t: U8 = 1; t) end; t)}\n"
    "    l()";

  const char* errs[] = {
    "cannot capture \"t\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 4, 51));
  DO(test_first_info_at(
    "'t' is declared here, and it is visible only in this field initialiser",
    4, 28));
}

TEST_F(LambdaTest, NoValueFieldCaptureBeforeCaptureValueConsumesThis)
{
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun iso f(): U8 =>\n"
    "    let l = {ref()(x, a: C iso = consume this): U8 => x + a.x}\n"
    "    l()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, NoValueFieldCaptureAfterCaptureValueConsumesThis)
{
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun ref f(): U8 =>\n"
    "    let l = {()(a: C ref = consume this, x): U8 => x + a.x}\n"
    "    l()";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 4, 42));
}

TEST_F(LambdaTest, BodyFieldUseAfterCaptureValueConsumesThis)
{
  // The body runs after every capture value, so `this` is consumed there.
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun ref f(): U8 =>\n"
    "    let l = {()(a: C ref = consume this): U8 => x + a.x}\n"
    "    l()";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 4, 49));
}

TEST_F(LambdaTest, NoValueFieldCaptureAfterScopedCaptureValueConsumesThis)
{
  // A capture value that declares a local has its own scope; its consume of
  // this still comes before the capture of x.
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun ref f(): U8 =>\n"
    "    let l = {()(a: C ref = (let t = consume this; consume t), x): U8 =>\n"
    "      x + a.x}\n"
    "    l()";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 4, 63));
}

TEST_F(LambdaTest, NoValueFieldCaptureBeforeScopedCaptureValueConsumesThis)
{
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun iso f(): U8 =>\n"
    "    let l = {ref()(x, a: C iso = (let t = consume this; consume t)): U8 =>\n"
    "      x + a.x}\n"
    "    l()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, NoValueFieldCaptureBeforeLaterConsumeThis)
{
  // The capture reads the field where the lambda is written, before the
  // method consumes `this`.
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun iso f(): (U8, C iso^) =>\n"
    "    let l = {()(x): U8 => x}\n"
    "    let t = consume this\n"
    "    (l(), consume t)";

  DO(test_compile(src, "verify"));
}

// A capture value with no capture type gets its type from the value alone, as
// a local does: a literal that has no type of its own is an error, and an
// array literal with an element type compiles.

TEST_F(LambdaTest, CaptureNumberLiteralWithoutTypeIsAnError)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    {()(d = 1) => d}";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(LambdaTest, CaptureDontCareNumberLiteralWithoutTypeIsAnError)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    {()(_ = 1) => None}";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(LambdaTest, CaptureArrayLiteralOfNumberLiteralsWithoutTypeIsAnError)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    {()(d = [1; 2]) => None}";

  TEST_ERRORS_1(src, "could not infer literal type, no valid types found");
}

TEST_F(LambdaTest, CaptureArrayLiteralWithElementTypeWithoutType)
{
  const char* src =
    "class C\n"
    "  fun f(): Array[U8] box =>\n"
    "    let g = {()(d = [as U8: 1; 2]): Array[U8] box => d}\n"
    "    g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureDontCareArrayLiteralWithElementTypeWithoutType)
{
  const char* src =
    "class C\n"
    "  fun f() =>\n"
    "    {()(_ = [as U8: 1; 2]) => None}";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, InferFromBreakInNestedLoopCondition)
{
  // A break in a loop's condition gives its value to that loop.
  const char* src =
    "class C\n"
    "  fun f(b: Bool): {(U8): U8} val =>\n"
    "    while true do\n"
    "      let g: {(U8): U8} val =\n"
    "        while (if b then break {(x) => x} end; true) do\n"
    "          {(x) => x}\n"
    "        else\n"
    "          {(x) => x}\n"
    "        end\n"
    "      return g\n"
    "    end\n"
    "    {(x) => x}";

  TEST_COMPILE(src);
}

// ponylang/ponyc#7126: in a box method, a capture's value can have a type
// that depends on `this`. In the lambda, the field's type still depends on the
// enclosing method's receiver.
static const char* const capture_this_prefix =
  "class Foo\n"
  "  fun ref m() => None\n"
  "class C\n"
  "  let _f: Foo = Foo\n"
  "  fun g(): U32 => 1\n";

TEST_F(LambdaTest, CaptureFieldValueInBoxMethod)
{
  std::string src = std::string(capture_this_prefix) +
    "  fun box a(): {(): U32} => {()(x = _f): U32 => 1}\n"
    "  fun box b(): {(): U32} => {()(x = this): U32 => x.g()}\n"
    "  fun box c(): {(): U32} => {()(x = (this, U32(1))): U32 => x._2}\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, PartialApplicationOfThisInBoxMethod)
{
  std::string src = std::string(capture_this_prefix) +
    "  fun box a(): {(): U32} box => this~g()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, CaptureFieldValueInBoxMethodIsNotRef)
{
  std::string src = std::string(capture_this_prefix) +
    "  fun box a(): {ref()} => {ref()(x = _f) => x.m()}\n";

  TEST_ERRORS_1(src.c_str(), "receiver type is not a subtype of target type");
}

TEST_F(LambdaTest, CaptureByNameOfAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X!) => {()(x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, TypedCaptureOfAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X!) => {()(y: X! = x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, InferredCaptureOfAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X!) => {()(y = x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureByNameAliasesTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) => {()(x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaBodyUsesAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X: Any #any](x: X!) => {() => let y: Any tag = x}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralMethodUsesAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X!): X! =>\n"
    "    let a = object fun ref g(): X! => x end\n"
    "    a.g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ActorObjectLiteralBehaviourUsesAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X: Any #send](x: X!) =>\n"
    "    object be g() => let y: Any tag = x end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X: Any #send](x: X!) =>\n"
    "    object\n"
    "      let y: X! = consume x\n"
    "      be g() => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureOfAliasedTypeParamInUnion)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: (X! | None)) => {()(x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureOfAliasedTypeParamInTuple)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: (X!, U8)) => {()(x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureOfAliasedTypeParamInTypeArgument)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: Array[X!] box): Array[X!] box =>\n"
    "    {()(x): Array[X!] box => x}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationBoundArgumentOfAliasedTypeParam)
{
  const char* src =
    "class C\n"
    "  fun id[X](x: X!): X! => x\n"
    "\n"
    "primitive P\n"
    "  fun f[X](c: C, x: X!): X! => (c~id[X](x))()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationReceiverWithAliasedTypeParam)
{
  const char* src =
    "class C[X]\n"
    "  fun id(x: X!): X! => x\n"
    "\n"
    "primitive P\n"
    "  fun f[X](c: C[X!] ref, x: X!): X! => (c~id())(x)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest,
  PartialApplicationBoundArgumentInIftypeWithAliasedTypeArgument)
{
  const char* src =
    "class C\n"
    "  fun g[X](x: Array[X!] ref) => None\n"
    "\n"
    "primitive P\n"
    "  fun f[X: Any #any](c: C, x: Array[X!] ref) =>\n"
    "    iftype X <: Any #send then (c~g[X](x))() end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureOfAliasedTypeParamIsNotUnaliased)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X!) =>\n"
    "    {ref ()(x): X => x}()";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, TypedCaptureCantUnaliasTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X!) => {()(y: X = x) => None}()";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 2, 33));
}

TEST_F(LambdaTest, CaptureByNameOfTypeParamIsAliased)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) =>\n"
    "    {ref ()(x): X => x}()";

  const char* errs[] = {
    "function body isn't the result type",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, CaptureWithEphemeralTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) =>\n"
    "    {()(y: X^ = consume x) => None}()";

  const char* errs[] = {
    "Invalid type for field of assignment: X #any ^",
    NULL};
  DO(test_errors_at(src, errs, 3, 17));
}

TEST_F(LambdaTest, DontCareCaptureWithEphemeralTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) =>\n"
    "    {()(_: X^ = consume x) => None}()";

  const char* errs[] = {
    "Invalid type for field of assignment: X #any ^",
    NULL};
  DO(test_errors_at(src, errs, 3, 17));
}

TEST_F(LambdaTest, CaptureWithEphemeralTypeParamInUnion)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) =>\n"
    "    {()(y: (X^ | None) = consume x) => None}()";

  const char* errs[] = {
    "Invalid type for field of assignment: (X #any ^ | None val)",
    NULL};
  DO(test_errors_at(src, errs, 3, 26));
}

TEST_F(LambdaTest, CaptureByNameOfEphemeralTypeParamInTypeArgument)
{
  const char* src =
    "class G[X: #any*]\n"
    "primitive P\n"
    "  fun f[X](x: G[X^] ref) => {()(x) => None}()";

  TEST_COMPILE(src);
}

// The initialiser consumes `x`, so the actor has it in a parameter. If that
// parameter had an ephemeral type, reading `x` would give an unaliased `X`, and
// `s` would get the same iso twice.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantUseEphemeralAliasParameterTwice)
{
  const char* src =
    "type Eph[X] is X^\n"
    "\n"
    "actor Sink[A: Any #send]\n"
    "  be take(a: A) => None\n"
    "\n"
    "primitive P\n"
    "  fun f[X: Any #send](x: Eph[X], s: Sink[X]): Any tag =>\n"
    "    object\n"
    "      let a: None = s.take(x)\n"
    "      let b: None = s.take(consume x)\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "argument not assignable to parameter",
    NULL};
  DO(test_errors_at(src, errs, 9, 28));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantUseEphemeralParameterTwice)
{
  const char* src =
    "actor Sink[A: Any #send]\n"
    "  be take(a: A) => None\n"
    "\n"
    "primitive P\n"
    "  fun f[X: Any #send](x: X^, s: Sink[X]): Any tag =>\n"
    "    object\n"
    "      let a: None = s.take(x)\n"
    "      let b: None = s.take(consume x)\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "argument not assignable to parameter",
    NULL};
  DO(test_errors_at(src, errs, 7, 28));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantUseEphemeralParameterInUnionTwice)
{
  const char* src =
    "actor Sink[A: Any #send]\n"
    "  be take(a: A) => None\n"
    "\n"
    "primitive P\n"
    "  fun f[X: Any #send](x: (X^ | None), s: Sink[(X | None)]): Any tag =>\n"
    "    object\n"
    "      let a: None = s.take(x)\n"
    "      let b: None = s.take(consume x)\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "argument not assignable to parameter",
    NULL};
  DO(test_errors_at(src, errs, 7, 28));
}

TEST_F(LambdaTest, CaptureWithEphemeralViewpoint)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) =>\n"
    "    {()(y: iso->X^ = consume x) => None}()";

  const char* errs[] = {
    "Invalid type for field of assignment: iso->X #any ^",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, CaptureWithStrippedRefViewpointOfEphemeral)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: X) =>\n"
    "    {()(y: ref->X^ = consume x) => None}()";

  const char* errs[] = {
    "Invalid type for field of assignment: X #any ^",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, CaptureByNameOfViewpointOfAliasedTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: val->X!, y: box->X!, z: ref->X!) =>\n"
    "    {()(x, y, z) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureWithEphemeralTypeParamThatCantBeUnique)
{
  const char* src =
    "primitive P\n"
    "  fun f[X: Any #share](x: X) =>\n"
    "    {()(y: X^ = consume x) => None}()\n"
    "\n"
    "  fun g[X: Any #read](x: X) =>\n"
    "    {()(y: X^ = consume x) => None}()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesEphemeralParameter)
{
  const char* src =
    "actor Sink[A: Any #send]\n"
    "  be take(a: A) => None\n"
    "\n"
    "primitive P\n"
    "  fun f[X: Any #send](x: X^, s: Sink[X]): Any tag =>\n"
    "    object\n"
    "      let a: None = s.take(consume x)\n"
    "      be go() => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, CaptureWithEphemeralIsoTypeParam)
{
  const char* src =
    "primitive P\n"
    "  fun f[X: Any iso](x: X) =>\n"
    "    {()(y: X^ = consume x) => None}()";

  const char* errs[] = {
    "can't consume to this capability",
    NULL};
  DO(test_errors_at(src, errs, 3, 17));
}

TEST_F(LambdaTest, TypedCaptureOfAliasOfConsumedTypeParamIsAliased)
{
  const char* src =
    "class K\n"
    "  var n: U64 = 0\n"
    "  fun ref inc() => n = n + 1\n"
    "\n"
    "primitive P\n"
    "  fun f[X: K iso](x: X) =>\n"
    "    {ref ()(y: X! = consume x) => y.inc()}()";

  const char* errs[] = {
    "receiver type is not a subtype of target type",
    NULL};
  DO(test_errors_at(src, errs, 7, 40));
}

TEST_F(LambdaTest, ViewpointAliasGivesInheritedMethodNames)
{
  // In each literal, foo is the method that it gets from T, and not the local.
  for(const char* provides : {
    "Box",
    "Outer",
    "Of[T]",
    "(U & Box)"})
  {
    SCOPED_TRACE(provides);
    std::string src = std::string(
      "trait T\n"
      "  fun foo(): U8 => 1\n"
      "trait U\n"
      "type Box is box->T\n"
      "type Outer is val->Box\n"
      "type Of[A: Any #any] is box->A\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let foo: U8 = 2\n"
      "    let o = object is ") + provides + "\n"
      "      fun bar(): U8 => foo()\n"
      "    end";

    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, TypedCaptureCantAliasTypeArgument)
{
  const char* src =
    "primitive P\n"
    "  fun f[X](x: Array[X] ref) =>\n"
    "    {()(y: Array[X!] ref = x) => None}()";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 3, 28));
}

// ponylang/ponyc#7124: a type the compiler copies into a lambda it builds
// isn't source, so the syntax pass doesn't check it again.
TEST_F(LambdaTest, CaptureOfNarrowedCapSetTypeParamInIftype)
{
  const char* src =
    "class A\n"
    "  fun get(): U64 => 0\n"
    "primitive P\n"
    "  fun f[T: A #share](x: T): U64 =>\n"
    "    iftype T <: A val then\n"
    "      let k = {()(x): U64 => x.get()}\n"
    "      k()\n"
    "    else\n"
    "      0\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationWithAliasCapParam)
{
  const char* src =
    "type Id[X] is X\n"
    "class A\n"
    "class C\n"
    "  fun g(x: Id[A] val) => None\n"
    "  fun r(): Id[A] val => A\n"
    "  fun ref h() =>\n"
    "    let p = this~g()\n"
    "    p(A)\n"
    "    let q = this~r()\n"
    "    q()\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, WrittenCapSetInCaptureTypeRejected)
{
  const char* src =
    "class A\n"
    "primitive P\n"
    "  fun f(x: A val) =>\n"
    "    let k = {()(y: A #share = x): U64 => 0}\n";

  TEST_ERRORS_1(src,
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard");

  errormsg_t* errormsg = errors_get_first(opt.check.errors);
  ASSERT_EQ(4u, errormsg->line);
  ASSERT_EQ(22u, errormsg->pos);
}

TEST_F(LambdaTest, CaptureOfNarrowedCapSetTypeParamFieldInIftype)
{
  const char* src =
    "class A\n"
    "  fun get(): U64 => 0\n"
    "class C[T: A #share]\n"
    "  let t: T\n"
    "  new create(t': T) => t = t'\n"
    "  fun f(): U64 =>\n"
    "    iftype T <: A val then\n"
    "      let k = {()(t): U64 => t.get()}\n"
    "      k()\n"
    "    else\n"
    "      0\n"
    "    end\n";

  DO(test_compile(src, "verify"));
}

// ponylang/ponyc#7160: a box apply method reads the stored receiver through
// the lambda's own capability. When an unbound parameter or the result wouldn't
// fit then, the apply method is ref.
static const char* const papp_this_prefix =
  "class A\n"
  "class C\n"
  "  let _a: A = A\n"
  "  fun box g(x: this->A box) => None\n"
  "  fun box r(): this->A => _a\n";

TEST_F(LambdaTest, PartialApplicationOfThisViewParam)
{
  std::string src = std::string(papp_this_prefix) +
    "  fun ref h(a: A box) =>\n"
    "    let p = this~g()\n"
    "    p(a)\n"
    "    let q = this~r()\n"
    "    let z: A box = q()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, PartialApplicationOfThisViewOnBoxReceiver)
{
  std::string src = std::string(papp_this_prefix) +
    "primitive P\n"
    "  fun h(c: C box, a: A box) =>\n"
    "    let p = c~g()\n"
    "    p(a)\n";

  TEST_COMPILE(src.c_str());
}

// A viewpoint of `this` over a val type doesn't change with the receiver, so
// the apply method stays box.
TEST_F(LambdaTest, PartialApplicationOfThisViewOfValTypeIsBox)
{
  const char* src =
    "primitive P\n"
    "  fun h() =>\n"
    "    let arr: Array[String] ref = Array[String]\n"
    "    let f: {(USize): String ?} box = arr~apply()\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationOfThisViewOnValReceiverIsBox)
{
  // A val receiver looks the same through any capability, so the apply
  // method stays box.
  std::string src = std::string(papp_this_prefix) +
    "primitive P\n"
    "  fun h(c: C val) =>\n"
    "    let p: {(A val)} box = c~g()\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, PartialApplicationOfThisViewOnOtherReceivers)
{
  std::string src = std::string(papp_this_prefix) +
    "class D\n"
    "  fun box g(x: this->A box) => None\n"
    "  fun box k[X: Any val](x: this->A box, y: X) => None\n"
    "primitive P\n"
    "  fun t[T: C ref](c: T, a: A box) =>\n"
    "    let p = c~g()\n"
    "    p(a)\n"
    "  fun u(c: (C ref | D ref), a: A box) =>\n"
    "    let p = c~g()\n"
    "    p(a)\n"
    "  fun m(d: D ref, a: A box) =>\n"
    "    let p = d~k[U8]()\n"
    "    p(a, 1)\n";

  TEST_COMPILE(src.c_str());
}

// The bound argument's viewpoint varies with the receiver's, so a box apply
// method can pass it.
TEST_F(LambdaTest, PartialApplicationBoundThisViewArgumentIsBox)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box m(x: this->V ref) => None\n"
    "primitive P\n"
    "  fun f(c: C ref, v: V ref) =>\n"
    "    let a: {box ()} ref = c~m(v)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationBoundThisViewArgumentsAreBox)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box two(x: this->V ref, y: V box) => None\n"
    "  fun box part(x: (this->V ref | None)) => None\n"
    "  fun box pair(x: (this->V ref, U8)) => None\n"
    "  fun box g[X: Any ref](x: this->X) => None\n"
    "primitive P\n"
    "  fun f(c: C ref, v: V ref, u: (V ref | None), p: (V ref, U8)) =>\n"
    "    let a1: {box ()} ref = c~two(v, v)\n"
    "    let a2: {box ()} ref = c~two(where y = v, x = v)\n"
    "    let a3: {box (V box)} ref = c~two(v)\n"
    "    let a4: {box ()} ref = c~part(u)\n"
    "    let a5: {box ()} ref = c~pair(p)\n"
    "    let a6: {box ()} ref = c~g[V](v)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationBoundThisViewArgumentOnOtherReceivers)
{
  const char* src =
    "class V\n"
    "trait T\n"
    "  new tag create()\n"
    "  fun box m(x: this->V ref)\n"
    "trait U\n"
    "  fun box m(x: this->V ref)\n"
    "primitive P\n"
    "  fun f[X: T ref, Y: T #read](\n"
    "    a: T ref, b: (T ref | U ref), c: (T ref & U ref), x: X, y: Y,\n"
    "    d: T trn, v: V ref, w: Y->V ref) =>\n"
    "    let a1: {box ()} ref = a~m(v)\n"
    "    let a2: {box ()} ref = b~m(v)\n"
    "    let a3: {box ()} ref = c~m(v)\n"
    "    let a4: {box ()} ref = x~m(v)\n"
    "    let a5: {box ()} ref = y~m(w)\n"
    "    let a6: {box ()} ref = (consume d)~m(v)";

  TEST_COMPILE(src);
}

// The apply method's result type is fixed before its capability, and a box
// apply method can't give a V ref.
TEST_F(LambdaTest, PartialApplicationThisViewResultIsRef)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  let v: V = V\n"
    "  fun box r(): this->V ref => v\n"
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    let a: {box (): V box} ref = c~r()";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 7, 32));
}

TEST_F(LambdaTest, PartialApplicationUnboundThisViewParamIsRef)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box m(x: this->V ref) => None\n"
    "primitive P\n"
    "  fun f(c: C ref) =>\n"
    "    let a: {box (V ref)} ref = c~m()";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 6, 30));
}

TEST_F(LambdaTest, PartialApplicationBoundRefArgumentIsRef)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box q(x: V ref) => None\n"
    "primitive P\n"
    "  fun f(c: C ref, v: V ref) =>\n"
    "    let a: {box ()} ref = c~q(v)";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 6, 25));
}

// In `f`, the field `c` is a `this->C ref`. That `this` is the receiver of `f`,
// not the lambda.
TEST_F(LambdaTest, PartialApplicationInBoxMethodWithThisViews)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  let v: V = V\n"
    "  fun box r(): this->V ref => v\n"
    "  fun box m(x: this->V ref): this->V ref => x\n"
    "class E\n"
    "  let c: C = C\n"
    "  let v: V = V\n"
    "  fun box f() =>\n"
    "    (c~r())()\n"
    "    (c~m(v))()\n"
    "    (c~m())(v)\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationInIftypeOfAliasedTypeParam)
{
  const char* src =
    "class C\n"
    "  fun bang[X](x: X!): X! => x\n"
    "  fun part[X](x: (X! | None)) => None\n"
    "  fun arr[X](x: Array[X!] box) => None\n"
    "primitive P\n"
    "  fun f[X](c: C, x: X!, y: Array[X!] box) =>\n"
    "    iftype X <: Any #share then (c~bang[X](x))() end\n"
    "    iftype X <: Any iso then (c~bang[X](x))() end\n"
    "    iftype X <: Any val then (c~bang[X](x))() end\n"
    "    iftype X <: Any #read then (c~bang[X](x))() end\n"
    "    iftype X <: Any #share then (c~part[X](x))() end\n"
    "    iftype X <: Any iso then (c~part[X](x))() end\n"
    "    iftype X <: Any val then (c~part[X](x))() end\n"
    "    iftype X <: Any #read then (c~part[X](x))() end\n"
    "    iftype X <: Any #share then (c~arr[X](y))() end\n"
    "    iftype X <: Any iso then (c~arr[X](y))() end\n"
    "    iftype X <: Any val then (c~arr[X](y))() end\n"
    "    iftype X <: Any #read then (c~arr[X](y))() end";

  TEST_COMPILE(src);
}

// The lambda is outside the iftype, where it reads the X that it holds as an
// X!.
TEST_F(LambdaTest, PartialApplicationInIftypeOfTypeParamRejected)
{
  const char* src =
    "class C\n"
    "  fun g[X](x: X) => None\n"
    "primitive P\n"
    "  fun f[X](c: C, x: X) =>\n"
    "    iftype X <: Any #share then (c~g[X](consume x))() end";

  const char* errs[] = {
    "argument not assignable to parameter",
    NULL};
  DO(test_errors_at(src, errs, 5, 41));
}

TEST_F(LambdaTest, PartialApplicationInIftypeKeepsBoundArgumentType)
{
  const char* src =
    "primitive H\n"
    "  fun n[X](x: (X | None)) => None\n"
    "  fun u[X](x: (X | U8), y: (X | None)) => None\n"
    "primitive P\n"
    "  fun f[X, Y]() =>\n"
    "    iftype X <: String val then\n"
    "      (H~n[X](None))()\n"
    "      (H~u[X](1, None))()\n"
    "      (H~u[X](where y = None, x = 1))()\n"
    "      iftype Y <: Any val then (H~n[(X | Y)](None))() end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationInIftypeOfConstructorOnValue)
{
  const char* src =
    "interface Maker\n"
    "  new ref make()\n"
    "class C\n"
    "  new ref make() => None\n"
    "primitive P\n"
    "  fun f[X: Maker ref](x: X) =>\n"
    "    iftype X <: C ref then\n"
    "      let a: {(): C ref^} ref = x~make()\n"
    "      let b: {(): X^} ref = X~make()\n"
    "    end";

  TEST_COMPILE(src);
}

// No type can have both methods.
TEST_F(LambdaTest, PartialApplicationInIftypeOfMethodGenericOutside)
{
  const char* src =
    "interface I\n"
    "  fun box m(x: U8): U8\n"
    "interface J\n"
    "  fun box m[N: Any val](x: N): N\n"
    "primitive P\n"
    "  fun f[X: I ref](x: X) =>\n"
    "    iftype X <: J ref then (x~m(1))() end";

  const char* errs[] = {"don't have the same number of type parameters", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, PartialApplicationBoundThisViewArgumentInIftypeIsBox)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box m[X](x: (this->V ref | X!)) => None\n"
    "primitive P\n"
    "  fun f[X](c: C ref, v: V ref) =>\n"
    "    iftype X <: Any #share then\n"
    "      let a: {box ()} ref = c~m[X](v)\n"
    "    end";

  TEST_COMPILE(src);
}

// A field of type (V ref | W ref) wouldn't fit the parameter in a box apply.
TEST_F(LambdaTest, PartialApplicationBoundTupleKeepsElementForBox)
{
  const char* src =
    "class V\n"
    "class W\n"
    "class C\n"
    "  fun box m(x: (((this->V ref | W ref), U8) | None)) => None\n"
    "primitive P\n"
    "  fun f(c: C ref, v: V ref) =>\n"
    "    let a: {box ()} ref = c~m((v, 1))";

  TEST_COMPILE(src);
}

// A box apply calls the box method of U, and a ref one calls the method of T.
TEST_F(LambdaTest, PartialApplicationOfIntersectionMemberByReceiver)
{
  const char* src =
    "class V\n"
    "trait T\n"
    "  fun ref m(x: V box): V box\n"
    "trait U\n"
    "  fun box m(x: V box): V box\n"
    "primitive P\n"
    "  fun f(c: (T ref & U ref), v: V box) =>\n"
    "    let a: {box (): V box} ref = c~m(v)";

  TEST_COMPILE(src);
}

// A None in a tuple fits (X | None) outside the iftype. In `g`, a field of type
// (X | None) wouldn't, since a read of it gives an X!.
TEST_F(LambdaTest, PartialApplicationInIftypeOfBoundTuple)
{
  const char* src =
    "primitive H\n"
    "  fun n[X](x: (((X | None), U8) | None), y: U8) => None\n"
    "  fun u[X](x: (((X | U8), U8) | None)) => None\n"
    "  fun a[X](x: ((X, U8) | None)) => None\n"
    "primitive P\n"
    "  fun f[X: Any val]() =>\n"
    "    iftype X <: String then\n"
    "      (H~n[X]((None, 1), 2))()\n"
    "      (H~n[X](where y = 2, x = (None, 1)))()\n"
    "      (H~u[X]((U8(1), 1)))()\n"
    "      (H~a[X]((\"a\", 1)))()\n"
    "    end\n"
    "  fun g[X]() =>\n"
    "    iftype X <: String val then\n"
    "      (H~n[X]((None, 1), 2))()\n"
    "      (H~u[X]((U8(1), 1)))()\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationInIftypeWithMoreTypeParamsOutside)
{
  const char* src =
    "interface I\n"
    "  fun box w[X: Any val](x: X, y: (U8 | None) = None)\n"
    "interface J\n"
    "  fun box w[X: Any val, Y: Any val = U8](x: X, y: (Y | None) = None)\n"
    "primitive P\n"
    "  fun f[X: I ref](c: X) =>\n"
    "    iftype X <: J ref then\n"
    "      let a: {box ((U8 | None))} ref = c~w[U8](1)\n"
    "    end";

  const char* errs[] = {"don't have the same number of type parameters", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The ref method is total, so apply is too, and a box apply can't call the
// partial box method.
TEST_F(LambdaTest, PartialApplicationOfTotalAndPartialIntersectionMembers)
{
  const char* src =
    "class V\n"
    "trait T\n"
    "  fun ref m(x: V box): None\n"
    "trait U\n"
    "  fun box m(x: V box): None ?\n"
    "primitive P\n"
    "  fun f[X: (T ref & U ref)](c: (T ref & U ref), x: X, v: V box) =>\n"
    "    (c~m(v))()\n"
    "    (c~m())(v)\n"
    "    (x~m(v))()\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

// Outside the iftype, x is a J ref, as it is in the lambda that captures it. If
// its constraint is an I, it's an I too, and the m of an I isn't partial.
TEST_F(LambdaTest, PartialApplicationInIftypeIsPartialAsOutside)
{
  const char* src =
    "interface I\n"
    "  fun box m(x: U8): U8\n"
    "interface J\n"
    "  fun box m(x: U8): U8 ?\n"
    "primitive P\n"
    "  fun f[X: Any ref](x: X) ? =>\n"
    "    iftype X <: J ref then\n"
    "      (x~m(1))()?\n"
    "      ({()(x)? => x.m(1)?})()?\n"
    "    end\n"
    "  fun g[X: I ref](x: X) =>\n"
    "    iftype X <: J ref then\n"
    "      (x~m(1))()\n"
    "      ({()(x) => x.m(1)})()\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

// Outside the iftype, `m` takes a U8, and a None isn't one. The method that
// runs evaluates its own default argument, so the default doesn't have to fit
// the lambda's parameter.
TEST_F(LambdaTest, PartialApplicationInIftypePassesOnDefaultThatDoesNotFit)
{
  const char* src =
    "interface I\n"
    "  fun box m(b: (U8 | None) = None): U8\n"
    "interface J\n"
    "  fun box m(a: U8): U8\n"
    "primitive P\n"
    "  fun f[X: I ref](x: X): U8 =>\n"
    "    iftype X <: J ref then (x~m())(1) else 0 end\n"
    "  fun omits[X: I ref](x: X): U8 =>\n"
    "    iftype X <: J ref then (x~m())() else 0 end\n"
    "  fun other[X: J ref](x: X): U8 =>\n"
    "    iftype X <: I ref then (x~m())() else 0 end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationWithDefaultForTypeWithoutValues)
{
  // The method can't have the parameter, and the lambda's body consumes it. The
  // default argument adds no other error.
  const char* src =
    "class Good\n"
    "primitive D\n"
    "  fun m[X: Any #any*](x: (X | None) = None) => None\n"
    "primitive P\n"
    "  fun f() => let g = D~m[Good iso^]()";

  TEST_ERRORS_2(src,
    "invalid parameter type for a parameter with a default argument",
    "can't consume to this capability");
}

TEST_F(LambdaTest, PartialApplicationInIftypeKeepsDefault)
{
  const char* src =
    "interface I\n"
    "  fun box m(x: U8, y: U8 = 7): U8\n"
    "interface J\n"
    "  fun box m(x: U8, y: U8): U8\n"
    "primitive P\n"
    "  fun f[X: I ref](x: X): U8 =>\n"
    "    iftype X <: J ref then (x~m(1))() else 0 end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationWithThisViewTypeArgument)
{
  const char* src =
    "class V\n"
    "class C\n"
    "  fun box m[X](x: X!) => None\n"
    "primitive H\n"
    "  fun n[X](x: X!) => None\n"
    "class E\n"
    "  let c: C = C\n"
    "  let v: V = V\n"
    "  fun box f() =>\n"
    "    (c~m[this->V](v))()\n"
    "    (H~n[this->V](v))()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationInIftypeWithOtherParamCountOutside)
{
  const char* src =
    "interface I\n"
    "  fun box m(x: U8, y: U8): U8\n"
    "interface J\n"
    "  fun box m(x: U8): U8\n"
    "primitive P\n"
    "  fun f[X: I ref](x: X) =>\n"
    "    iftype X <: J ref then (x~m(1))() end";

  // Outside the iftype, x is an I and a J, so it also has the m of a J.
  DO(test_compile(src, "expr"));
}

// The constraint says nothing about m, so only the m of a J is there outside.
TEST_F(LambdaTest, PartialApplicationInIftypeWithTooManyArgumentsOutside)
{
  const char* src =
    "interface J\n"
    "  fun box m(x: U8): U8\n"
    "primitive P\n"
    "  fun f[X: Any ref](x: X) =>\n"
    "    iftype X <: J ref then (x~m(1, 2))() end";

  TEST_ERRORS_1(src, "too many arguments");
}

// A D[X] isn't valid outside the iftype, so the lambda stores the
// argument as the type of the parameter.
TEST_F(LambdaTest, PartialApplicationInIftypeOfArgumentWithoutOutsideType)
{
  const char* src =
    "interface val B\n"
    "  fun b()\n"
    "class val D[X: B val]\n"
    "  fun m() => None\n"
    "primitive H\n"
    "  fun n[X](x: (X | Any tag)) => None\n"
    "  fun k(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f[X: Any val]() =>\n"
    "    iftype X <: B val then (H~n[X](D[X]))() end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationInIftypeOfUnnameableArgumentRejected)
{
  const char* src =
    "interface val B\n"
    "  fun b()\n"
    "class val D[X: B val]\n"
    "  fun m() => None\n"
    "primitive H\n"
    "  fun k(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f[X: Any val]() =>\n"
    "    iftype X <: B val then (H~k(D[X]))() end";

  TEST_ERRORS_1(src, "this value can't be captured");
}

TEST_F(LambdaTest, PartialApplicationInIftypeOfUnnameableReceiverRejected)
{
  const char* src =
    "interface val B\n"
    "  fun b()\n"
    "class val D[X: B val]\n"
    "  fun m() => None\n"
    "primitive H\n"
    "  fun k(x: Any tag) => None\n"
    "primitive P\n"
    "  fun f[X: Any val]() =>\n"
    "    iftype X <: B val then (D[X]~m())() end";

  TEST_ERRORS_1(src, "this value can't be captured");
}

// Outside the iftype, `m` is the method of J. The lambda omits its last
// argument.
TEST_F(LambdaTest, PartialApplicationInIftypeWithDefaultParamOutside)
{
  const char* src =
    "interface I\n"
    "  fun box m(x: U8): U8\n"
    "interface J\n"
    "  fun box m(x: U8, y: U8 = 2): U8\n"
    "primitive P\n"
    "  fun f[X: I ref](x: X) =>\n"
    "    iftype X <: J ref then\n"
    "      let a: {box (): U8} ref = x~m(1)\n"
    "    end";

  TEST_COMPILE(src);
}

// The lambda calls the constructor of C, which has no `?`.
TEST_F(LambdaTest, PartialApplicationInIftypeOfConstructorPartialInConstraint)
{
  const char* src =
    "interface Maker\n"
    "  new ref make() ?\n"
    "class C\n"
    "  new ref make() => None\n"
    "primitive P\n"
    "  fun f[X: Maker ref](x: X) =>\n"
    "    iftype X <: C ref then\n"
    "      (x~make())()\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

// Only x needs a written type, and it is evaluated last.
TEST_F(LambdaTest, PartialApplicationInIftypeOfReorderedArguments)
{
  const char* src =
    "interface val B\n"
    "  fun b()\n"
    "class val D[X: B val]\n"
    "  new val create() => None\n"
    "primitive H\n"
    "  fun n[X](x: (X | Any tag), y: (X | None)) => None\n"
    "primitive P\n"
    "  fun f[X: Any val]() =>\n"
    "    iftype X <: B val then (H~n[X](where y = None, x = D[X]))() end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PartialApplicationInIftypeOfUnnameableTypeRejected)
{
  const char* src =
    "interface val B\n"
    "  fun b()\n"
    "class val D[X: B val]\n"
    "  new val create() => None\n"
    "primitive H\n"
    "  fun n[X](x: (X | Any tag), y: (X | None)) => None\n"
    "primitive P\n"
    "  fun f[X: Any val]() =>\n"
    "    iftype X <: B val then (D[X]~create())() end";

  TEST_ERRORS_2(src, "type argument is outside its constraint",
    "type argument is outside its constraint");
}

// The lambda holds x as a Y.
TEST_F(LambdaTest, PartialApplicationInIftypeOfConstructorOnTypeParamValue)
{
  const char* src =
    "interface Maker\n"
    "  new ref make()\n"
    "primitive P\n"
    "  fun f[X: Maker ref, Y: Maker ref](x: X) =>\n"
    "    iftype X <: Y then\n"
    "      let a: {(): Y^} ref = x~make()\n"
    "      let b: {(): X^} ref = X~make()\n"
    "    end";

  TEST_COMPILE(src);
}

// The box method's constraint needs a concrete type argument, and Make isn't
// concrete. Only the ref method can take it.
TEST_F(LambdaTest, PartialApplicationIsRefWhenBoxMethodCannotTakeTypeArgument)
{
  const char* src =
    "interface val Make\n"
    "  new val create()\n"
    "interface NeedsMade\n"
    "  fun box f[A: Make val](): U8\n"
    "  fun box one()\n"
    "interface TakesAny\n"
    "  fun ref f[A: Any val](): (U8 | None)\n"
    "  fun box two()\n"
    "primitive P\n"
    "  fun f(x: (NeedsMade & TakesAny)) =>\n"
    "    let g: {ref (): (U8 | None)} ref = x~f[Make val]()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureByNameOfThisAliasInBoxMethod)
{
  // The lambda's field holds me as a C box.
  const char* src =
    "class C\n"
    "  fun g(): U8 => 7\n"
    "  fun f(): U8 =>\n"
    "    let me = this\n"
    "    let h = {()(me): U8 => me.g()}\n"
    "    h()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralCaptureOfThisAliasInBoxMethod)
{
  const char* src =
    "class C\n"
    "  fun g(): U8 => 7\n"
    "  fun f(): U8 =>\n"
    "    let me = this\n"
    "    let o = object\n"
    "      fun apply(): U8 => me.g()\n"
    "    end\n"
    "    o()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaCaptureByNameOfThisAliasInBoxMethodCantCallRef)
{
  // The captured alias is a C box, so even a ref lambda can't call a ref
  // method on it.
  const char* src =
    "class C\n"
    "  var x: U8 = 0\n"
    "  fun ref bump() => x = x + 1\n"
    "  fun f() =>\n"
    "    let me = this\n"
    "    let h = {ref ()(me) => me.bump()}\n"
    "    h()";

  TEST_ERRORS_1(src, "receiver type is not a subtype of target type");
}

TEST_F(LambdaTest, LambdaCaptureByNameOfFieldReadInBoxMethod)
{
  // x has a's type viewed through this; the lambda's field holds it as an
  // A box.
  const char* src =
    "class A\n"
    "  fun g(): U8 => 7\n"
    "class C\n"
    "  let a: A ref = A\n"
    "  fun f(): U8 =>\n"
    "    let x = a\n"
    "    let h = {()(x): U8 => x.g()}\n"
    "    h()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralCantMutateThisAliasFromBoxMethod)
{
  const char* src =
    "class C\n"
    "  var x: U8 = 0\n"
    "  fun f() =>\n"
    "    let me = this\n"
    "    let o = object\n"
    "      fun ref apply() => me.x = 1\n"
    "    end\n"
    "    o()";

  TEST_ERRORS_1(src, "left side is immutable");
}

TEST_F(LambdaTest, InferParamFromChainedTypeParamConstraint)
{
  // X's constraint is Y, whose constraint gives the parameter's type. The
  // lambda is then typed, and only the assignment to X fails: a type parameter
  // has no lower bound. Without the inference, the error would be that the
  // lambda parameter needs a type.
  const char* src =
    "class C[X: Y, Y: {(U8): U8} val]\n"
    "  fun f() =>\n"
    "    let l: X = {(x) => x}";

  TEST_ERRORS_1(src, "right side must be a subtype of left side");
}

static const char* recover_capture_hdr =
  "class C\n"
  "  var v: U8 = 1\n"
  "  fun tag id(): U8 => 1\n"
  "  fun box g(): U8 => v\n"
  "  fun ref bump() => v = v + 1\n";

TEST_F(LambdaTest, LambdaCaptureByNameOfNonSendableInRecover)
{
  // x is outside the recover and not sendable, so it is captured as a tag.
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): {(): U8} val =>\n"
    "    let x: C ref = C\n"
    "    recover val {()(x): U8 => x.id()} val end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, LambdaImplicitCaptureOfNonSendableInRecover)
{
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): {(): U8} val =>\n"
    "    let x: C ref = C\n"
    "    recover val {(): U8 => x.id()} val end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, ObjectLiteralCaptureOfNonSendableInRecover)
{
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): Any val =>\n"
    "    let x: C ref = C\n"
    "    recover val\n"
    "      object\n"
    "        fun id(): U8 => x.id()\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, LambdaCaptureByNameOfNonSendableParamInRecover)
{
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(x: C ref): {(): U8} val =>\n"
    "    recover val {()(x): U8 => x.id()} val end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, LambdaCaptureOfNonSendableInRecoverIsTag)
{
  // The captured x is a tag, so the lambda can't even call a box method on
  // it.
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): {(): U8} val =>\n"
    "    let x: C ref = C\n"
    "    recover val {()(x): U8 => x.g()} val end";

  TEST_ERRORS_1(src.c_str(), "receiver type is not a subtype of target type");
}

TEST_F(LambdaTest, LambdaCaptureOfSendableInRecoverKeepsCapability)
{
  // A val is sendable, so the capture keeps it as a val and can read it.
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): {(): U8} val =>\n"
    "    let x: C val = recover val C end\n"
    "    recover val {()(x): U8 => x.g()} val end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, LambdaCaptureOfLocalDefinedInSameRecover)
{
  // y is defined inside the recover, so the capture keeps it as a ref.
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): C iso^ =>\n"
    "    recover iso\n"
    "      let y: C ref = C\n"
    "      let h = {ref ()(y) => y.bump()}\n"
    "      h()\n"
    "      y\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, LambdaCaptureFromOuterRecoverInNestedRecoverIsTag)
{
  // y is defined in the outer recover and captured in the inner one.
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): C iso^ =>\n"
    "    recover iso\n"
    "      let y: C ref = C\n"
    "      let h = recover val {()(y): U8 => y.g()} val end\n"
    "      y\n"
    "    end";

  TEST_ERRORS_1(src.c_str(), "receiver type is not a subtype of target type");
}

TEST_F(LambdaTest, LambdaCaptureOfMatchCaptureInRecover)
{
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(a: (C ref | None)): ({(): U8} val | None) =>\n"
    "    match a\n"
    "    | let y: C ref =>\n"
    "      recover val {()(y): U8 => y.id()} val end\n"
    "    end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, LambdaImplicitCaptureOfNonSendableVarInRecover)
{
  std::string src = std::string(recover_capture_hdr) +
    "primitive P\n"
    "  fun f(): {(): U8} val =>\n"
    "    var x: C ref = C\n"
    "    recover val {(): U8 => x.id()} val end";

  TEST_COMPILE(src.c_str());
}

TEST_F(LambdaTest, ObjectLiteralInitReadsEarlierField)
{
  const char* src =
    "class Box\n"
    "  let v: U8\n"
    "  new create(v': U8) => v = v'\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let _a: U8 = 10\n"
    "      var b: U8 = _a + 5\n"
    "      let _c: Box = Box(b)\n"
    "      let d: U8 = _c.v + b\n"
    "      fun get(): U8 => _a + b + _c.v + d\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureReadsEarlierCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let base: U8 = 10\n"
    "    let f = {()(base, _x: U8 = base + 1, y = _x + 2, _z = y + 3): U8 =>\n"
    "      base + _x + y + _z\n"
    "    }\n"
    "    f()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitMutatesEarlierVarField)
{
  const char* src =
    "class Cell\n"
    "  var v: U8\n"
    "  new create(v': U8) => v = v'\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var a: U8 = 1\n"
    "      let b: U8 = (a = 2; a)\n"
    "      var c: Cell iso = recover Cell(3) end\n"
    "      let d: Cell iso = (c = recover Cell(4) end)\n"
    "      var e: Cell iso = recover Cell(5) end\n"
    "      let f: U8 = (e = consume e; 6)\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitCannotReassignEarlierLetField)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = 1\n"
    "      let b: U8 = (a = 2; a)\n"
    "    end";

  const char* errs[] = {
    "can't assign to let field 'a' more than once",
    "left side must be something that can be assigned to",
    NULL};
  DO(test_errors_at(src, errs, 5, 20));
  DO(test_first_info_at("'a' may already be assigned here", 4, 11));
}

TEST_F(LambdaTest, ObjectLiteralInitCannotConsumeEarlierLetField)
{
  const char* src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: Cell iso = recover Cell end\n"
    "      let b: Cell iso = consume a\n"
    "    end";

  const char* errs[] = {
    "can't consume a let or embed field",
    NULL};
  DO(test_errors_at(src, errs, 8, 25));
}

TEST_F(LambdaTest, ObjectLiteralInitCannotConsumeEarlierVarWithoutReassign)
{
  const char* src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      var a: Cell iso = recover Cell end\n"
    "      let b: Cell iso = consume a\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_errors_at(src, errs, 8, 25));
}

TEST_F(LambdaTest, ObjectLiteralInitSelfAndForwardRefFallThroughToOuter)
{
  const char* src =
    "class OuterA\n"
    "  fun box val_a(): U8 => 10\n"
    "class OuterB\n"
    "  fun box val_b(): U8 => 20\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: OuterA val = OuterA\n"
    "    let b: OuterB val = OuterB\n"
    "    let o = object\n"
    "      let a: U8 = a.val_a() + b.val_b()\n"
    "      let b: U8 = a + 1\n"
    "      fun get(): U8 => a + b\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureSelfAndForwardRefFallThroughToOuter)
{
  const char* src =
    "class OuterA\n"
    "  fun box val_a(): U8 => 10\n"
    "class OuterC\n"
    "  fun box val_c(): U8 => 20\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: OuterA val = OuterA\n"
    "    let c: OuterC val = OuterC\n"
    "    let f = {()(a: U8 = a.val_a(), b: U8 = c.val_c(), c: U8 = b + a): U8 =>\n"
    "      a + b + c\n"
    "    }\n"
    "    f()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitNestedLambdaAndObjectCaptureEarlierField)
{
  const char* src =
    "interface HasGet\n"
    "  fun get(): U8\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let a: U8 = 7\n"
    "      let f: {(): U8} val = {(): U8 => a} val\n"
    "      let g: {(): U8} val = {()(a): U8 => a} val\n"
    "      let inner: HasGet = object is HasGet\n"
    "        let x: U8 = a\n"
    "        fun get(): U8 => x\n"
    "      end\n"
    "      fun get(): U8 => f() + g() + inner.get()\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureNestedBareCaptureOfEarlierCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(a = U8(2), g = {()(a): U8 => a}): U8 => g()}\n"
    "    f()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaDontCareCaptureEvaluatedInOrderAndPrimitive)
{
  const char* src =
    "class Mutable\n"
    "  var v: U8 = 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: Mutable ref = Mutable\n"
    "    let p: {(): U8} val = {()(_ = (r.v = 2; r)): U8 => 3}\n"
    "    let q = {()(a: U8 = 4, _ = (a = 5; a), b: U8 = a): U8 => b}\n"
    "    p() + q()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaDontCareTypedCaptureRejectsMismatch)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(_: U8 = \"bad\") => None}";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_errors_at(src, errs, 3, 25));
}

TEST_F(LambdaTest, ObjectLiteralMethodNestedLambdaChainedCaptures)
{
  const char* src =
    "class Mutable\n"
    "  var v: U8 = 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: Mutable ref = Mutable\n"
    "    let o = object val\n"
    "      fun m(): U8 =>\n"
    "        let f = {()(a = U8(1), b = a + 1): U8 => b}\n"
    "        f()\n"
    "    end\n"
    "    o.m() + a.v";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralWithFieldsAutoRecovers)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o: Any iso = object\n"
    "      let a: U8 = 1\n"
    "      let b: U8 = a + 1\n"
    "    end\n"
    "    take(object\n"
    "      let a: U8 = 1\n"
    "      let b: U8 = a + 1\n"
    "    end)\n"
    "  fun take(x: Any iso) => None";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalShadowsEnclosingScope)
{
  const char* src =
    "class C\n"
    "  let outer_field: U8 = 1\n"
    "  fun outer_method(): U8 => 2\n"
    "\n"
    "  fun f(p: U8): U8 =>\n"
    "    let local_var: U8 = 3\n"
    "    let o = object\n"
    "      let a: U8 = (let local_var: U8 = 10; local_var)\n"
    "      let b: U8 = (let lOcal_var: U8 = 11; lOcal_var)\n"
    "      let c: U8 = (let p: U8 = 12; p)\n"
    "      let d: U8 = (let outer_field: U8 = 13; outer_field)\n"
    "      let e: U8 = (let outer_method: U8 = 14; outer_method)\n"
    "      let g: U8 = (let oUter_field: U8 = 15; oUter_field)\n"
    "      fun get(): U8 => a + b + c + d + e + g\n"
    "    end\n"
    "    o.get() + local_var + p + outer_field + outer_method()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => C.f(4)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalShadowsEnclosingScope)
{
  const char* src =
    "class C\n"
    "  let cf: U8 = 1\n"
    "  fun cm(): U8 => 2\n"
    "\n"
    "  fun f(p: U8): U8 =>\n"
    "    let lv: U8 = 3\n"
    "    let l = {()(\n"
    "      a: U8 = (let lv: U8 = 10; lv),\n"
    "      b: U8 = (let lV: U8 = 11; lV),\n"
    "      c: U8 = (let p: U8 = 12; p),\n"
    "      d: U8 = (let cf: U8 = 13; cf),\n"
    "      e: U8 = (let cm: U8 = 14; cm)): U8 => a + b + c + d + e}\n"
    "    l() + lv + p + cf + cm()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => C.f(4)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, NestedObjectLiteralFieldMatchesOuterFieldInitLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        let f: U8 = 10\n"
    "        let inner = object\n"
    "          let f: U8 = 20\n"
    "          let g: U8 = f\n"
    "          fun get(): U8 => g\n"
    "        end\n"
    "        inner.get() + f)\n"
    "      fun get(): U8 => a\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitDuplicateLocalStillRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let qa: U8 = 1; let qA: U8 = 2; qa + qA)\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'qA'",
    NULL};
  DO(test_errors_at(src, errs, 4, 40));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalClashesWithOwnAndLaterField)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let aa: U8 = (let aA: U8 = 1; aA)\n"
    "      let bb: U8 = (let cc: U8 = 2; cc)\n"
    "      let cc: U8 = (let aa: U8 = 3; aa)\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'aA'",
    "can't reuse name 'cc'",
    "can't reuse name 'aa'",
    NULL};
  DO(test_errors_at(src, errs, 4, 21));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalClashesWithImplicitCapture)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let cap: U8 = 1\n"
    "    let o = object\n"
    "      let a: U8 = (let cAp: U8 = 2; cAp)\n"
    "      fun get(): U8 => cap\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'cAp'",
    NULL};
  DO(test_errors_at(src, errs, 5, 20));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalClashesWithImplicitCapture)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let cap: U8 = 1\n"
    "    let f = {()(a: U8 = (let cap: U8 = 2; cap)): U8 => cap}";

  const char* errs[] = {
    "can't reuse name 'cap'",
    NULL};
  DO(test_errors_at(src, errs, 4, 26));
}

TEST_F(LambdaTest, LambdaDontCareCaptureValueLocalClashesWithMember)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(_ = (let aPply: U8 = 1; aPply)) => None}";

  const char* errs[] = {
    "can't reuse name 'aPply'",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalClashesWithDeclaredMethodAndCreate)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let b: U8 = (let foo: U8 = 2; foo)\n"
    "      let c: U8 = (let cReate: U8 = 3; cReate)\n"
    "      fun foo(): U8 => 4\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'foo'",
    "can't reuse name 'cReate'",
    NULL};
  DO(test_errors_at(src, errs, 4, 20));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalClashesWithInheritedMethod)
{
  const char* src =
    "trait T\n"
    "  fun inherited(): U8 => 1\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object is T\n"
    "      let a: U8 = (let iNherited: U8 = 1; iNherited)\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'iNherited'",
    NULL};
  DO(test_errors_at(src, errs, 7, 20));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalClashesWithCustomName)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {run()(a: U8 = (let rUn: U8 = 1; rUn)) => None}";

  const char* errs[] = {
    "can't reuse name 'rUn'",
    NULL};
  DO(test_errors_at(src, errs, 3, 29));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalClashesWithPrimitiveEq)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let g = {()(_ = (let eq: U8 = 1; eq)) => None}";

  const char* errs[] = {
    "can't reuse name 'eq'",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, LambdaCaptureValueLocalClashesWithPrimitiveNe)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let h = {()(_ = (let nE: U8 = 1; nE)) => None}";

  const char* errs[] = {
    "can't reuse name 'nE'",
    NULL};
  DO(test_errors_at(src, errs, 3, 22));
}

TEST_F(LambdaTest, ObjectLiteralInitLocalClashesWithFileUseAlias)
{
  const char* src =
    "use mypkg = \"builtin\"\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (let mYpkg: U8 = 1; mYpkg)\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'mYpkg'",
    NULL};
  DO(test_errors_at(src, errs, 6, 24));
}

TEST_F(LambdaTest, ObjectLiteralInitReadsOuterNameMatchingOwnMethod)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let foo: U8 = 42\n"
    "    let o = object\n"
    "      let a: U8 = foo\n"
    "      fun foo(): U8 => a\n"
    "    end\n"
    "    o.foo()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, PartialApplicationDoesNotShadowCallerArgsWithParamNames)
{
  const char* src =
    "class C\n"
    "  fun f(x: U8, y: String, z: U8): U8 => x + z\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C val = C\n"
    "    let x: String = \"hello\"\n"
    "    let p1 = c~f(1, x, (let xX: U8 = 2; xX))\n"
    "    var s: String iso = recover String end\n"
    "    let p2 = c~f(1, consume val s, 3)\n"
    "    let p3 = c~f(1, {(): String => x}(), 4)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, DefaultArgWithFieldBearingObjectLiteralInSameNameCaller)
{
  const char* src =
    "actor Main\n"
    "  fun make(o: Any = object\n"
    "    let x: U8 = 1\n"
    "    let y: U8 = x\n"
    "  end): Any => o\n"
    "\n"
    "  new create(env: Env) =>\n"
    "    let x: String = \"outer\"\n"
    "    let r = make()\n"
    "    let s = x";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, IsoDoubleAliasOuterAssignWithEarlierVarRejected)
{
  const char* src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: Any = None\n"
    "    x = object\n"
    "      var x: Cell iso = recover Cell end\n"
    "      let y: Cell iso = consume x\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_errors_at(src, errs, 9, 25));
}

TEST_F(LambdaTest, IsoDoubleAliasThisDotWithEarlierVarRejected)
{
  const char* src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "class C\n"
    "  var a: Cell iso = recover Cell end\n"
    "\n"
    "  fun ref bad1() =>\n"
    "    this.a = (object\n"
    "      var a: Cell iso = recover Cell end\n"
    "      let y: Cell iso = consume a\n"
    "    end; recover Cell end)\n"
    "\n"
    "  fun ref bad2() =>\n"
    "    let o = object\n"
    "      var a: Cell iso = recover Cell end\n"
    "      let y: Cell iso = (a = consume this.a; recover Cell end)\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_errors_at(src, errs, 10, 25));
}

TEST_F(LambdaTest, MultiDotFieldConsumeReassignInObjectLiteralInit)
{
  const char* src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "class Box\n"
    "  var inner: Cell iso = recover Cell end\n"
    "\n"
    "actor Main\n"
    "  var b: Box = Box\n"
    "\n"
    "  new create(env: Env) =>\n"
    "    let b2 = Box\n"
    "    b2.inner = (object let y: Cell iso = consume b2.inner end; recover Cell end)\n"
    "    this.b.inner = (object let y: Cell iso = consume this.b.inner end; recover Cell end)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, TryElseOuterConsumeInObjectLiteralInitRejected)
{
  const char* src =
    "class Cell\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var s: Cell iso = recover Cell end\n"
    "    try\n"
    "      let o = object let a: Cell iso = consume s end\n"
    "      error\n"
    "    else\n"
    "      s.size()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 11, 7));
}

TEST_F(LambdaTest, TryElseErrorInObjectLiteralInitAfterOuterConsumeRejected)
{
  const char* src =
    "class Cell\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    var s: Cell iso = recover Cell end\n"
    "    try\n"
    "      let t = consume s\n"
    "      let o = object let a: U8 = (if cond then error end; 0) end\n"
    "    else\n"
    "      s.size()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 11, 7));
}

TEST_F(LambdaTest, TryElseOuterConsumeThenShadowingReassignBeforeErrorRejected)
{
  const char* src =
    "class Cell\n"
    "  fun size(): USize => 0\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    var s: Cell iso = recover Cell end\n"
    "    try\n"
    "      let t = consume s\n"
    "      let o = object\n"
    "        let a: U8 = (\n"
    "          var s: Cell iso = recover Cell end\n"
    "          s = consume s\n"
    "          if cond then error end\n"
    "          0)\n"
    "      end\n"
    "    else\n"
    "      s.size()\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 17, 7));
}

TEST_F(LambdaTest, TryElseShadowingLocalConsumeLeavesOuterUsableInElse)
{
  const char* src =
    "class Cell\n"
    "  fun size(): USize => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(cond: Bool): USize =>\n"
    "    var s: Cell iso = recover Cell end\n"
    "    try\n"
    "      let o = object\n"
    "        let a: U8 = (\n"
    "          var s: Cell iso = recover Cell end\n"
    "          let t = consume s\n"
    "          if cond then error end\n"
    "          0)\n"
    "      end\n"
    "      0\n"
    "    else\n"
    "      s.size()\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, IncompleteThisBlockedWhenShadowedByInitLocal)
{
  const char* src =
    "class C\n"
    "  let secret: U8\n"
    "\n"
    "  new create() =>\n"
    "    let o1 = object\n"
    "      let a: U8 = (let secret: U8 = 1; this.crash(); secret)\n"
    "    end\n"
    "    secret = 3\n"
    "\n"
    "  fun crash(): U8 => secret";

  const char* errs[] = {
    "receiver type is not a subtype of target type",
    NULL};
  DO(test_errors_at(src, errs, 6, 50));
}

TEST_F(LambdaTest, IncompleteThisBlockedWhenShadowedByEarlierField)
{
  const char* src =
    "class C\n"
    "  let secret: U8\n"
    "\n"
    "  new create() =>\n"
    "    let o2 = object\n"
    "      let secret: U8 = 2\n"
    "      let b: U8 = (this.crash(); secret)\n"
    "    end\n"
    "    secret = 3\n"
    "\n"
    "  fun crash(): U8 => secret";

  const char* errs[] = {
    "receiver type is not a subtype of target type",
    NULL};
  DO(test_errors_at(src, errs, 7, 30));
}

TEST_F(LambdaTest, IncompleteThisReturnBlockedWhenShadowedInLiteralInit)
{
  const char* src =
    "class C\n"
    "  let secret: U8\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let secret: U8 = 1\n"
    "      let a: U8 = (if cond then return end; secret)\n"
    "    end\n"
    "    secret = 2";

  const char* errs[] = {
    "all fields must be defined before constructor returns",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, BreakBeforeThisFieldAssignInLiteralInitRejected)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    while cond do\n"
    "      let o = object\n"
    "        let f: U8 = 1\n"
    "        let a: U8 = (if cond then break None end; f)\n"
    "      end\n"
    "      this.f = 2\n"
    "    else\n"
    "      this.f = 3\n"
    "    end\n"
    "    let x = this.f";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 14, 17));
}

TEST_F(LambdaTest, BreakInWhileCondBeforeThisFieldAssignInLiteralInitRejected)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    while\n"
    "      let o = object\n"
    "        let f: U8 = 1\n"
    "        let a: U8 = (if cond then break None end; f)\n"
    "      end\n"
    "      this.f = 2\n"
    "      cond\n"
    "    do\n"
    "      None\n"
    "    else\n"
    "      this.f = 3\n"
    "    end\n"
    "    let x = this.f";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 17, 17));
}

TEST_F(LambdaTest, WhileInFieldInitBreakAndElseThisFieldDefined)
{
  const char* ok_src =
    "class C\n"
    "  var f: U8\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let a: U8 = (\n"
    "        while cond do\n"
    "          this.f = 2\n"
    "          break None\n"
    "        else\n"
    "          this.f = 3\n"
    "        end\n"
    "        f)\n"
    "    end\n"
    "    let x = this.f";

  DO(test_compile(ok_src, "verify"));
}

TEST_F(LambdaTest, WhileInFieldInitBreakBeforeThisFieldAssignRejected)
{
  const char* bad_src =
    "class C\n"
    "  var f: U8\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let a: U8 = (\n"
    "        while cond do\n"
    "          if cond then break None end\n"
    "          this.f = 2\n"
    "        else\n"
    "          this.f = 3\n"
    "        end\n"
    "        f)\n"
    "    end\n"
    "    let x = this.f";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(bad_src, "verify", errs, 16, 17));
}

TEST_F(LambdaTest, SingleBranchIfThisFieldAssignInLiteralInitRejected)
{
  const char* src =
    "class C\n"
    "  let f: String\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let a: U8 = (if cond then this.f = \"ok\" end; f)\n"
    "    end";

  const char* errs[] = {
    "field left undefined in constructor",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, BothBranchIfAndExhaustiveMatchThisFieldAssignInLiteralInit)
{
  const char* src =
    "interface HasGet\n"
    "  fun get(): String\n"
    "\n"
    "class C\n"
    "  let f: String\n"
    "  let g: String\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    var y: U8\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let g: U8 = 2\n"
    "      let a: U8 = (\n"
    "        if cond then this.f = \"a\"; y = 1 else this.f = \"b\"; y = 2 end\n"
    "        match cond\n"
    "        | true => this.g = \"c\"\n"
    "        | false => this.g = \"d\"\n"
    "        end\n"
    "        f + g)\n"
    "      let inner: HasGet = object is HasGet\n"
    "        let s: String = this.f\n"
    "        fun get(): String => s\n"
    "      end\n"
    "    end\n"
    "    let o2 = object\n"
    "      let a: U8 = (let f: U8 = 1; f)\n"
    "      let fn: {(): String} val = {(): String => f} val\n"
    "    end\n"
    "    let z = y\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => C(true)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, WhileBreakWithShadowingLocalInLiteralInit)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: U8 = 10\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        var i: U8 = 0\n"
    "        while true do\n"
    "          i = i + 1\n"
    "          break\n"
    "        end\n"
    "        i)\n"
    "      fun get(): U8 => a\n"
    "    end\n"
    "    o.get() + i";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitBoxedIsectAndIftypeChainedCapture)
{
  const char* src =
    "type BoxedIsect is (HasMul & Any val)\n"
    "\n"
    "interface val Empty\n"
    "\n"
    "interface val HasMul\n"
    "  fun mul(a: U8): U8\n"
    "\n"
    "trait T1\n"
    "  fun a(): U8 => 1\n"
    "\n"
    "trait T2\n"
    "  fun b(): U8 => 2\n"
    "\n"
    "class Both is (T1 & T2)\n"
    "\n"
    "class Wrapper[A: Any val]\n"
    "  let _v: A\n"
    "  new create(v: A) => _v = v\n"
    "\n"
    "  fun run_u8(): U8 =>\n"
    "    iftype A <: U8 val then\n"
    "      let f = {()(_v, doubled: U8 = _v + _v): U8 => doubled}\n"
    "      f()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "  fun run_tuple(): A iftype A <: Empty =>\n"
    "    let f = {()(_v, copy: A = _v): A => copy}\n"
    "    f()\n"
    "\n"
    "  fun run_tuple(): A =>\n"
    "    _v\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let both: (T1 & T2) = Both\n"
    "    let o = object\n"
    "      let a: (HasMul & Any val) = U8(7)\n"
    "      let b: BoxedIsect = U8(11)\n"
    "      let c: (T1 & T2) = both\n"
    "      let sum: U8 = a.mul(1) + b.mul(1) + c.a() + c.b()\n"
    "      fun get(): U8 => sum\n"
    "    end\n"
    "    o.get() + Wrapper[U8](3).run_u8() + Wrapper[(U8, U8)]((4, 5)).run_u8()\n"
    "    (let x, let y) = Wrapper[(U8, U8)]((4, 5)).run_tuple()\n"
    "    x + y";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralInitLongThisFieldName)
{
  const char* src =
    "class C\n"
    "  let field_with_twenty_seven_ch: U8\n"
    "\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let field_with_twenty_seven_ch: U8 = 1\n"
    "      let a: U8 = (\n"
    "        this.field_with_twenty_seven_ch = 2\n"
    "        field_with_twenty_seven_ch)\n"
    "    end\n"
    "    let x = this.field_with_twenty_seven_ch";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, MultiDotConsumeOuterLocalNotClearedByInnerFieldInitLocal)
{
  const char* src =
    "class Holder\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: Holder ref) =>\n"
    "    let prev: String iso =\n"
    "      (a.f =\n"
    "        (Sink.take(consume a.f)\n"
    "         object\n"
    "           let b: U8 = (\n"
    "             let a: Holder ref = Holder\n"
    "             a.f = (Sink.take(consume a.f); recover String end)\n"
    "             0)\n"
    "         end\n"
    "         recover String end))\n"
    "    None";

  const char* errs[] = {
    CANT_CALL("create", "a.f"),
    CANT_USE_SAME_NAME("a.f"),
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 34, INFO_USES_FIELD("f"), 2, 3));
  DO(check_nth_info(0, 1, "'a.f' is consumed here", 11, 20));
  DO(check_error_info(1, 15, 40, "'a.f' is consumed here", 11, 20));
  DO(check_error_info(2, 10, 9, "'a.f' is consumed here", 11, 20));
}

TEST_F(LambdaTest, MultiDotConsumeOuterLocalNotClearedByNestedIfFieldInitLocal)
{
  const char* if_src =
    "class Holder\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: Holder ref, cond: Bool) =>\n"
    "    let prev: String iso =\n"
    "      (a.f =\n"
    "        (Sink.take(consume a.f)\n"
    "         object\n"
    "           let b: U8 = (\n"
    "             if cond then\n"
    "               let a: Holder ref = Holder\n"
    "               a.f = (Sink.take(consume a.f); recover String end)\n"
    "             end\n"
    "             0)\n"
    "         end\n"
    "         recover String end))\n"
    "    None";

  const char* errs[] = {
    CANT_CALL("create", "a.f"),
    CANT_USE_SAME_NAME("a.f"),
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(if_src, "verify", errs));
  DO(check_error_info(0, 15, 36, INFO_USES_FIELD("f"), 2, 3));
  DO(check_nth_info(0, 1, "'a.f' is consumed here", 11, 20));
  DO(check_error_info(1, 16, 42, "'a.f' is consumed here", 11, 20));
  DO(check_error_info(2, 10, 9, "'a.f' is consumed here", 11, 20));
}

TEST_F(LambdaTest, MultiDotConsumeOuterLocalNotClearedByEarlierLiteralField)
{
  const char* src =
    "class Holder\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: Holder ref) =>\n"
    "    let prev: String iso =\n"
    "      (a.f =\n"
    "        (Sink.take(consume a.f)\n"
    "         object\n"
    "           let a: Holder ref = Holder\n"
    "           let b: U8 = (\n"
    "             a.f = (Sink.take(consume a.f); recover String end)\n"
    "             0)\n"
    "         end\n"
    "         recover String end))\n"
    "    None";

  const char* errs[] = {
    CANT_CALL("create", "a.f"),
    CANT_USE_SAME_NAME("a.f"),
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 13, 32, INFO_USES_FIELD("f"), 2, 3));
  DO(check_nth_info(0, 1, "'a.f' is consumed here", 11, 20));
  DO(check_error_info(1, 15, 40, "'a.f' is consumed here", 11, 20));
  DO(check_error_info(2, 10, 9, "'a.f' is consumed here", 11, 20));
}

TEST_F(LambdaTest, MultiDotInnerLocalReadWhileOuterConsumedAllowed)
{
  const char* src =
    "class Box\n"
    "  fun box get(): U8 => 1\n"
    "\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "\n"
    "class Other\n"
    "  var f: U8 = 7\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(a: Holder ref): U8 =>\n"
    "    var n: U8 = 0\n"
    "    a.f =\n"
    "      (Sink.take(consume a.f)\n"
    "       let o = object\n"
    "         let b: U8 = (\n"
    "           let a: Other ref = Other\n"
    "           a.f)\n"
    "         fun get(): U8 => b\n"
    "       end\n"
    "       n = o.get()\n"
    "       recover Box end)\n"
    "    n";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, MultiDotConsumeThisShadowedByFieldMismatchRejected)
{
  const char* src1 =
    "class Holder\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "class C\n"
    "  let a: Holder ref = Holder\n"
    "  fun ref run() =>\n"
    "    let o = object\n"
    "      let a: Holder ref = Holder\n"
    "      let b: U8 = (\n"
    "        a.f = (Sink.take(consume this.a.f); recover String end)\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_expected_errors(src1, "refer", errs));
}

TEST_F(LambdaTest, MultiDotConsumeFieldShadowingThisMismatchRejected)
{
  const char* src2 =
    "class Holder\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "class C\n"
    "  let a: Holder ref = Holder\n"
    "  fun ref run() =>\n"
    "    let o = object\n"
    "      let a: Holder ref = Holder\n"
    "      let b: U8 = (\n"
    "        this.a.f = (Sink.take(consume a.f); recover String end)\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_expected_errors(src2, "refer", errs));
}

TEST_F(LambdaTest, ObjectLiteralInitLetDeclCannotPairConsumeThisField)
{
  const char* src =
    "class C\n"
    "  var a: String iso = recover String end\n"
    "  fun ref run() =>\n"
    "    let o = object\n"
    "      let b: U8 = (let a: String iso = consume this.a; 0)\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_expected_errors(src, "refer", errs));
}

TEST_F(LambdaTest, ObjectLiteralInitNestedLambdaBareAndImplicitCaptureEarlierRefField)
{
  const char* src =
    "class Cell\n"
    "  var v: U8 = 42\n"
    "\n"
    "class Host\n"
    "  fun box from_box(): U8 =>\n"
    "    let o = object\n"
    "      let c: Cell ref = Cell\n"
    "      let fn: {ref(): U8} = {ref()(c): U8 => c.v = 1; c.v}\n"
    "      let imp: {ref(): U8} = {ref(): U8 => c.v = 2; c.v}\n"
    "      fun ref get(): U8 => fn() + imp()\n"
    "    end\n"
    "    o.get()\n"
    "\n"
    "  fun tag from_tag(): U8 =>\n"
    "    let o = object\n"
    "      let c: Cell ref = Cell\n"
    "      let fn: {ref(): U8} = {ref()(c): U8 => c.v = 3; c.v}\n"
    "      let imp: {ref(): U8} = {ref(): U8 => c.v = 4; c.v}\n"
    "      fun ref get(): U8 => fn() + imp()\n"
    "    end\n"
    "    o.get()\n"
    "\n"
    "  fun box from_default(x: U8 = (\n"
    "    let o = object\n"
    "      let c: Cell ref = Cell\n"
    "      let fn: {ref(): U8} = {ref()(c): U8 => c.v = 5; c.v}\n"
    "      let imp: {ref(): U8} = {ref(): U8 => c.v = 6; c.v}\n"
    "      fun ref get(): U8 => fn() + imp()\n"
    "    end\n"
    "    o.get())): U8 => x\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Host\n"
    "    h.from_box() + h.from_tag() + h.from_default()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, EnclosingFieldCaptureBeforeConsumeInSameExprAllowed)
{
  const char* ok_src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "class C\n"
    "  var f: String iso = recover String end\n"
    "  fun ref run(cond: Bool): String tag =>\n"
    "    var out: String tag = \"\"\n"
    "    f = if cond then\n"
    "      let o = object\n"
    "        let x: U8 = 1\n"
    "        fun get(): String tag => f\n"
    "      end\n"
    "      let fn: {(): String tag} = {()(f): String tag => f}\n"
    "      out = o.get()\n"
    "      out = fn()\n"
    "      Sink.take(consume f)\n"
    "      recover String end\n"
    "    else\n"
    "      recover String end\n"
    "    end\n"
    "    out";

  DO(test_compile(ok_src, "verify"));
}

TEST_F(LambdaTest, EnclosingFieldCaptureInEarlierInitBeforeLaterInitConsume)
{
  const char* ok_src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "class C\n"
    "  var f: String iso = recover String end\n"
    "  fun ref run(cond: Bool): U8 =>\n"
    "    let outer = object\n"
    "      let u: U8 = (\n"
    "        this.f = if cond then\n"
    "          object\n"
    "            let x: U8 = 1\n"
    "            fun get(): String tag => f\n"
    "          end\n"
    "          {()(f, w: U8 = (Sink.take(consume this.f); 0))\n"
    "            : String tag => f}\n"
    "          recover String end\n"
    "        else\n"
    "          recover String end\n"
    "        end\n"
    "        0)\n"
    "      fun get(): U8 => u\n"
    "    end\n"
    "    outer.get()";

  DO(test_compile(ok_src, "verify"));
}

TEST_F(LambdaTest, EnclosingFieldCaptureAfterConsumeInSameExprRejected)
{
  const char* bad_src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "\n"
    "class C\n"
    "  var f: String iso = recover String end\n"
    "  fun ref run() =>\n"
    "    f = (\n"
    "      Sink.take(consume f)\n"
    "      let o = object\n"
    "        let x: U8 = 1\n"
    "        fun get(): String tag => f\n"
    "      end\n"
    "      recover String end)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(bad_src, "verify", errs));
  DO(check_error_info(0, 11, 34, "'f' is consumed here", 8, 17));
}

TEST_F(LambdaTest, NestedObjectLiteralIfSingleBranchThisFieldAssignRejected)
{
  const char* src =
    "class C\n"
    "  let f: String\n"
    "\n"
    "  new create(cond: Bool) =>\n"
    "    let outer = object\n"
    "      let f: U8 = 1\n"
    "      let inner: Any = object\n"
    "        let f: U8 = 2\n"
    "        let a: U8 = (if cond then this.f = \"ok\" end; f)\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "field left undefined in constructor",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, LambdaCaptureCallsMethodWithShadowingDefaultArg)
{
  const char* src =
    "primitive Helper\n"
    "  fun f(x: U8 = (let apply: U8 = 1; apply)): U8 => x\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {()(a: U8 = Helper.f()): U8 => a}\n"
    "    fn()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, DuplicateObjectLiteralFieldNameRejected)
{
  const char* obj_dup =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let foo: U8 = 1\n"
    "      let foo: U8 = 2\n"
    "    end";
  TEST_ERRORS_1(obj_dup, "can't reuse name 'foo'");
}

TEST_F(LambdaTest, CaseCollidingObjectLiteralFieldNameRejected)
{
  const char* obj_case =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let foo: U8 = 1\n"
    "      let fOo: U8 = 2\n"
    "    end";
  TEST_ERRORS_1(obj_case, "can't reuse name 'fOo'");
}

TEST_F(LambdaTest, DuplicateLambdaCaptureNameRejected)
{
  const char* lam_dup =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(foo: U8 = 1, foo: U8 = 2): U8 => foo}";
  TEST_ERRORS_1(lam_dup, "can't reuse name 'foo'");
}

TEST_F(LambdaTest, DuplicateLambdaBareCaptureNameRejected)
{
  const char* lam_bare_dup =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(x: U8 = 1, x): U8 => x}";
  TEST_ERRORS_1(lam_bare_dup, "can't reuse name 'x'");
}

TEST_F(LambdaTest, ObjectLiteralDontcareFieldRejected)
{
  const char* obj_dontcare =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      var _: U8 = 1\n"
    "    end";
  TEST_ERRORS_1(obj_dontcare, "field name cannot be \"_\"");
}

TEST_F(LambdaTest, UndefinedThisFieldReadWhenShadowedRejected)
{
  const char* undef_src =
    "class C\n"
    "  let f: U8\n"
    "\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let a: U8 = this.f\n"
    "    end\n"
    "    f = 2";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(undef_src, "verify", errs));
}

TEST_F(LambdaTest, TryElseIgnoresErrorInUnevaluatedLiteralAndLambda)
{
  const char* try_ok =
    "class Box\n"
    "  fun iso use_self(cond: Bool): Box iso^ =>\n"
    "    try\n"
    "      let o = object\n"
    "        fun iso boom() => consume this\n"
    "      end\n"
    "      let fn = {iso() => consume this}\n"
    "      if cond then error end\n"
    "      consume this\n"
    "    else\n"
    "      consume this\n"
    "    end\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool): String iso^ =>\n"
    "    let x: String iso = recover String end\n"
    "    try\n"
    "      if cond then error end\n"
    "      let t = consume x\n"
    "      let o = object fun boom()? => error end\n"
    "      let fn = {()? => error}\n"
    "      consume t\n"
    "    else\n"
    "      consume x\n"
    "    end";

  DO(test_compile(try_ok, "verify"));
}

TEST_F(LambdaTest, NestedLiteralConsumeOuterLiteralVarFieldAllowed)
{
  const char* ok_src =
    "class Box\n"
    "  fun tag get(): U8 => 1\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: Box iso) => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let outer = object\n"
    "      var x: Box iso = recover Box end\n"
    "      let inner: Any = object\n"
    "        let y: U8 = (\n"
    "          x = (Sink.take(consume x); recover Box end)\n"
    "          1)\n"
    "      end\n"
    "      fun get(): U8 => x.get()\n"
    "    end\n"
    "    outer.get()";

  DO(test_compile(ok_src, "ir"));
}

TEST_F(LambdaTest, NestedLiteralConsumeOuterLiteralVarFieldWithoutReassignRejected)
{
  const char* bad_src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let outer = object\n"
    "      var x: String iso = recover String end\n"
    "      let inner: Any = object\n"
    "        let y: String iso = consume x\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_expected_errors(bad_src, "refer", errs));
}

TEST_F(LambdaTest, TryElseInsideFieldInitWithConsumeThisFieldBeforeError)
{
  const char* src =
    "class Box\n"
    "  fun box get(): U8 => 1\n"
    "\n"
    "primitive Sink\n"
    "  fun take(s: Box iso) => None\n"
    "\n"
    "class C\n"
    "  var x: Box iso = recover Box end\n"
    "\n"
    "  fun ref run(cond: Bool) =>\n"
    "    let o = object\n"
    "      let x: U8 = 1\n"
    "      let a: U8 = (\n"
    "        this.x =\n"
    "          try\n"
    "            Sink.take(consume this.x)\n"
    "            if cond then error end\n"
    "            recover Box end\n"
    "          else\n"
    "            this.x.get()\n"
    "            recover Box end\n"
    "          end\n"
    "        0)\n"
    "    end";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 20, 17, "'x' is consumed here", 16, 23));
}

TEST_F(LambdaTest, FieldInitNestedBlocksAndNestedLiteralReuseAllowed)
{
  const char* nested_ok =
    "interface HasVal2\n"
    "  fun val2(): U8\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: U8 = 1\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        let r1: U8 = if true then let k: U8 = 2; k else 0 end\n"
    "        let r2: U8 = match U8(3) | let m: U8 => m end\n"
    "        let r3: U8 = try if false then error end; let t: U8 = 4; t else 0 end\n"
    "        r1 + r2 + r3)\n"
    "      let inner: HasVal2 = object is HasVal2\n"
    "        let b: U8 = (let a: U8 = 5; let get: U8 = 6; a + get)\n"
    "        fun val2(): U8 => b\n"
    "      end\n"
    "      fun get(): U8 => a + inner.val2()\n"
    "    end\n"
    "    o.get() + k";

  DO(test_compile(nested_ok, "ir"));
}

TEST_F(LambdaTest, FieldInitDuplicateLocalAcrossNestedIfRejected)
{
  const char* dup_if =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        let q: U8 = 1\n"
    "        if true then let q: U8 = 2; q else 0 end)\n"
    "    end";
  TEST_ERRORS_1(dup_if, "can't reuse name 'q'");
}

TEST_F(LambdaTest, FieldInitMatchCaptureClashingWithMemberRejected)
{
  const char* match_clash =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      let a: U8 = (match U8(1) | let foo: U8 => foo else 0 end)\n"
    "      fun foo(): U8 => a\n"
    "    end";
  TEST_ERRORS_1(match_clash, "can't reuse name 'foo'");
}

TEST_F(LambdaTest, GenericMethodDefaultArgWithShadowingObjectLiteral)
{
  const char* src =
    "class Gen[A: Any val]\n"
    "  fun box run(v: A, extra: U8 = (\n"
    "    let x: U8 = 10\n"
    "    let o = object\n"
    "      let x: U8 = x + 5\n"
    "      let y: U8 = x + 1\n"
    "      fun get(): U8 => y\n"
    "    end\n"
    "    o.get() + x)): U8 => extra\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = 99\n"
    "    Gen[U8].run(1) + x";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, CaseDifferingShadowReadOuterVarInObjectLiteralField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let foo: U8 = 1\n"
    "    let o = object\n"
    "      let fOo: U8 = 2\n"
    "      let bar: U8 = foo\n"
    "      fun get(): U8 => fOo + bar\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, CaseDifferingShadowReadOuterVarInFieldInitLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let foo: U8 = 1\n"
    "    let o = object\n"
    "      let a: U8 = (let fOo: U8 = 2; foo + fOo)\n"
    "      fun get(): U8 => a\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, CaseDifferingShadowReadOuterVarInLambdaCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let foo: U8 = 1\n"
    "    let f = {()(fOo: U8 = 2, bar: U8 = foo): U8 => fOo + bar}\n"
    "    f()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, CaseDifferingShadowConsumeOuterIsoPropagatesRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let foo: Box iso = recover Box end\n"
    "    let o = object\n"
    "      let a: U8 = (let fOo: U8 = 1; Sink.take(consume foo); fOo)\n"
    "    end\n"
    "    let b: Box tag = foo";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, CaseDifferingShadowDefinesOuterVar)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    var foo: U8\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        let fOo: U8 = 1\n"
    "        foo = 2\n"
    "        fOo)\n"
    "    end\n"
    "    foo";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, CaseDifferingShadowBreakSnapshotPreservesUndefinedOuterRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply(cond: Bool): U8 =>\n"
    "    var foo: U8\n"
    "    let o = object\n"
    "      let b: U8 = (\n"
    "        var fOo: U8 = 3\n"
    "        while cond do\n"
    "          fOo = 4\n"
    "          if cond then break None end\n"
    "          foo = 5\n"
    "        else\n"
    "          foo = 6\n"
    "        end\n"
    "        fOo)\n"
    "    end\n"
    "    foo";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, CaseDifferingShadowBreakSnapshotPreservesConsumedOuterRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    var foo: Box iso = recover Box end\n"
    "    let o = object\n"
    "      let b: U8 = (\n"
    "        var fOo: U8 = 3\n"
    "        Sink.take(consume foo)\n"
    "        while cond do\n"
    "          fOo = 4\n"
    "          if cond then break None end\n"
    "          foo = recover Box end\n"
    "        else\n"
    "          foo = recover Box end\n"
    "        end\n"
    "        fOo)\n"
    "    end\n"
    "    let r: Box tag = foo";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, CaseCollidingThisFieldNameRejected)
{
  const char* src =
    "class C\n"
    "  let x: U8 = 1\n"
    "  fun run() =>\n"
    "    let o = object\n"
    "      let tHis: U8 = 1\n"
    "      let b: U8 = this.x\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't use the name 'tHis', which differs from 'this' only by case");
}

TEST_F(LambdaTest, CaseCollidingThisLambdaCaptureRejected)
{
  const char* this_src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(tHis: U8 = 1) => None}";

  TEST_ERRORS_1(this_src,
    "can't use the name 'tHis', which differs from 'this' only by case");
}

TEST_F(LambdaTest, CaseCollidingCreateLocalInLambdaCaptureRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(a: U8 = (let cReate: U8 = 1; cReate)) => None}";

  TEST_ERRORS_1(src, "can't reuse name 'cReate'");
}

TEST_F(LambdaTest, GenericAndPartialAppDefaultArgsWithLocalsCodegen)
{
  const char* src =
    "primitive Helper\n"
    "  fun qual[A](x: U8 = (var n: U8 = 1; n = n + 2; n)): U8 => x\n"
    "  fun def_tp[A = U8](x: U8 = (let n: U8 = 4; n)): U8 => x\n"
    "  fun inf[A](a: A, x: U8 = (let n: U8 = 5; n)): U8 => x\n"
    "\n"
    "class Host\n"
    "  fun bar(a: U8, b: U8 = (var k: U8 = 6; k = k + 1; k)): U8 => a + b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U8 = 99\n"
    "    let k: U8 = 88\n"
    "    let p = Host~bar(2)\n"
    "    Helper.qual[U8]() + Helper.def_tp() + Helper.inf(U8(1)) + p() + n + k";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, VerifyConsumeEnclosingFieldReferencedInLiteralInitRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "class C\n"
    "  var _f: Box iso = recover Box end\n"
    "  fun box read_f(): Box tag => _f\n"
    "  fun ref run() =>\n"
    "    _f = (\n"
    "      object\n"
    "        let a: U8 = (Sink.take(consume _f); 0)\n"
    "        let b: Box tag = read_f()\n"
    "      end\n"
    "      recover Box end)";

  const char* errs[] = {
    CANT_CALL("read_f", "_f"),
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 12, 26, INFO_USES_FIELD("_f"), 7, 32));
  DO(check_nth_info(0, 1, "'_f' is consumed here", 11, 32));
}

TEST_F(LambdaTest, VerifyConsumeEnclosingFieldReferencedInLambdaCaptureRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "class C\n"
    "  var _f: Box iso = recover Box end\n"
    "  fun box read_f(): Box tag => _f\n"
    "  fun ref run() =>\n"
    "    _f = (\n"
    "      {()(a: U8 = (Sink.take(consume _f); 0), b: Box tag = read_f()) => None}\n"
    "      recover Box end)";

  const char* errs[] = {
    CANT_CALL("read_f", "_f"),
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 10, 60, INFO_USES_FIELD("_f"), 7, 32));
  DO(check_nth_info(0, 1, "'_f' is consumed here", 10, 30));
}

TEST_F(LambdaTest, EarlierObjectFieldConsumedInTryBeforeErrorRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      var a: Box iso = recover Box end\n"
    "      let b: U8 =\n"
    "        try\n"
    "          a = (Sink.take(consume a); if cond then error end; recover Box end)\n"
    "          1\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "    end";

  const char* errs[] = {
    "this error leaves the assignment to 'a' while 'a' is consumed",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 11, 51, "the assignment to 'a' is here", 11, 13));
  DO(check_error_info(1, 8, 7, "'a' is consumed here", 11, 26));
  DO(check_info_at("'a' is consumed here", 11, 26));
}

TEST_F(LambdaTest, EarlierLambdaCaptureConsumedInTryBeforeErrorRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let fn = {()(a: Box iso = recover Box end, b: U8 =\n"
    "      try\n"
    "        a = (Sink.take(consume a); if cond then error end; recover Box end)\n"
    "        1\n"
    "      else\n"
    "        0\n"
    "      end) => None}";

  const char* errs[] = {
    "this error leaves the assignment to 'a' while 'a' is consumed",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 9, 49, "the assignment to 'a' is here", 9, 11));
  DO(check_error_info(1, 7, 18, "'a' is consumed here", 9, 24));
  DO(check_info_at("'a' is consumed here", 9, 24));
}

TEST_F(LambdaTest, EarlierFieldConsumeReassignBeforeErrorInTryAllowed)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      var a: Box iso = recover Box end\n"
    "      let b: U8 =\n"
    "        try\n"
    "          if cond then\n"
    "            a = (Sink.take(consume a); recover Box end)\n"
    "            error\n"
    "          end\n"
    "          1\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, EarlierVarFieldAndCaptureReconstructedViaCreate)
{
  const char* pkg =
    "class Box\n"
    "  new iso create() => None";

  const char* src =
    "use pkg = \"pkg\"\n"
    "type BoxAlias1 is pkg.Box\n"
    "type BoxAlias2 is BoxAlias1\n"
    "\n"
    "class LocalBox\n"
    "  new iso create() => None\n"
    "type LocalAlias1 is LocalBox\n"
    "type LocalAlias2 is LocalAlias1\n"
    "\n"
    "primitive Sink\n"
    "  fun take_pkg(b: pkg.Box iso) => None\n"
    "  fun take_local(b: LocalBox iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      var a: LocalBox iso = LocalBox\n"
    "      var a1: LocalAlias1 iso = LocalBox\n"
    "      var a2: LocalAlias2 iso = LocalBox\n"
    "      var p1: pkg.Box iso = pkg.Box\n"
    "      var p2: BoxAlias2 iso = pkg.Box\n"
    "      let b: U8 = (\n"
    "        a = (Sink.take_local(consume a); a.create())\n"
    "        a1 = (Sink.take_local(consume a1); a1.create())\n"
    "        a2 = (Sink.take_local(consume a2); a2.create())\n"
    "        p1 = (Sink.take_pkg(consume p1); p1.create())\n"
    "        p2 = (Sink.take_pkg(consume p2); p2.create())\n"
    "        1)\n"
    "    end\n"
    "    let fn = {()(a: LocalAlias2 iso = LocalBox,\n"
    "      b: U8 = (a = (Sink.take_local(consume a); a.create()); 1)) => None}";

  add_module("pkg", pkg);
  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, EarlierVarFieldReconstructedViaCreateThroughViewpointAlias)
{
  // ViewAlias's body is a viewpoint, kept until the alias unfolds. The
  // constructor call still names LocalBox.
  const char* src =
    "class LocalBox\n"
    "  new iso create() => None\n"
    "type ViewAlias is ref->LocalBox\n"
    "\n"
    "primitive Sink\n"
    "  fun take_local(b: LocalBox iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      var a: ViewAlias iso = LocalBox\n"
    "      let b: U8 = (\n"
    "        a = (Sink.take_local(consume a); a.create())\n"
    "        1)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, EarlierVarFieldConsumedNonConstructorCallRejected)
{
  const char* src =
    "class Box\n"
    "  new iso create() => None\n"
    "  fun box make(): Box iso^ => Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      var a: Box iso = Box\n"
    "      let b: U8 = (a = (Sink.take(consume a); a.make()); 1)\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 11, 47, "'a' is consumed here", 11, 35));
}

TEST_F(LambdaTest, EarlierVarFieldConsumeReassignWithPartialCallOutsideTryRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "  fun fail(): Box iso^ ? => error\n"
    "\n"
    "primitive P\n"
    "  fun apply()? =>\n"
    "    let o = object\n"
    "      var a: Box iso = recover Box end\n"
    "      let b: U8 = (a = (Sink.take(consume a); Sink.fail()?); 1)\n"
    "    end";

  const char* errs[] = {
    "this error leaves the assignment to 'a' while 'a' is consumed",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ScopedMultiDotConsumeLoopExitStripsPrefixRejected)
{
  const char* src =
    "class Box\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let a: Holder ref = Holder\n"
    "      let b: U8 = (\n"
    "        a.f = (\n"
    "          while cond do\n"
    "            Sink.take(consume a.f)\n"
    "          end\n"
    "          recover Box end)\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    "identifier 'a.f' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 13, 11, "'a.f' is consumed here", 14, 23));
}

TEST_F(LambdaTest, ScopedMultiDotLoopLocalAndNestedLiteralConsumeAllowed)
{
  const char* src =
    "class Box\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let outer_a: Holder ref = Holder\n"
    "      let b: U8 = (\n"
    "        while cond do\n"
    "          let a: Holder ref = Holder\n"
    "          a.f = (Sink.take(consume a.f); recover Box end)\n"
    "          if cond then break end\n"
    "        end\n"
    "        outer_a.f = (\n"
    "          object\n"
    "            let c: U8 = (Sink.take(consume outer_a.f); 0)\n"
    "          end\n"
    "          recover Box end)\n"
    "        0)\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ScopedMultiDotLoopLocalConsumeBreakRejected)
{
  // `a` holds a fresh object, but the compiler doesn't track what a local
  // aliases, so it rejects a field path through any local.
  const char* src =
    "class Box\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let b: U8 = (\n"
    "        while cond do\n"
    "          let a: Holder ref = Holder\n"
    "          a.f = (Sink.take(consume a.f)\n"
    "            if cond then break end\n"
    "            recover Box end)\n"
    "        end\n"
    "        0)\n"
    "    end";

  const char* errs[] =
    {"identifier 'a.f' is consumed when the loop exits", NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 14, 26, "'a.f' is consumed here", 13, 28));
}

TEST_F(LambdaTest, ScopedMultiDotLoopLocalConsumedInThenClauseBeforeBreak)
{
  const char* src =
    "class Box\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let b: U8 = (\n"
    "        while cond do\n"
    "          let a: Holder ref = Holder\n"
    "          try\n"
    "            if cond then break end\n"
    "          then\n"
    "            try\n"
    "              a.f = (Sink.take(consume a.f)\n"
    "                if cond then error end\n"
    "                recover Box end)\n"
    "            end\n"
    "          end\n"
    "        end\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    "this error leaves the assignment to 'a.f' while 'a.f' is consumed",
    "identifier 'a.f' is consumed when the loop exits",
    "identifier 'a.f' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 18, 30, "the assignment to 'a.f' is here", 17, 19));
  DO(check_error_info(1, 14, 26, "'a.f' is consumed here", 17, 32));
  DO(check_error_info(2, 11, 9, "'a.f' is consumed here", 17, 32));
  DO(check_info_at("'a.f' is consumed here", 17, 32));
}

TEST_F(LambdaTest, ScopedMultiDotOuterConsumeBreakInShadowingInitRejected)
{
  const char* src =
    "class Box\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let a: Holder ref = Holder\n"
    "      let b: U8 = (\n"
    "        a.f = (\n"
    "          while cond do\n"
    "            Sink.take(consume a.f)\n"
    "            let inner = object\n"
    "              let c: U8 = (let a: U8 = 1\n"
    "                if cond then break None end; 1)\n"
    "            end\n"
    "            a.f = recover Box end\n"
    "          end\n"
    "          recover Box end)\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    "identifier 'a.f' is consumed when the loop exits",
    CANT_ASSIGN("a.f"),
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 17, 30, "'a.f' is consumed here", 14, 23));
  DO(check_error_info(1, 19, 14, "'a.f' is consumed here", 14, 23));
}

TEST_F(LambdaTest, ScopedMultiDotBreakSnapshotKeepsConsumedStatusRejected)
{
  const char* src =
    "class Box\n"
    "  fun box ok(): U8 => 1\n"
    "class Holder\n"
    "  var f: Box iso = recover Box end\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let a: Holder ref = Holder\n"
    "      let b: U8 = (\n"
    "        a.f = (\n"
    "          Sink.take(consume a.f)\n"
    "          while cond do\n"
    "            if cond then break None end\n"
    "            a.f = recover Box end\n"
    "          else\n"
    "            a.f = recover Box end\n"
    "          end\n"
    "          a.f.ok()\n"
    "          recover Box end)\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    CANT_ASSIGN("a.f"),
    CANT_ASSIGN("a.f"),
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 17, 14, "'a.f' is consumed here", 14, 21));
  DO(check_error_info(1, 19, 14, "'a.f' is consumed here", 14, 21));
  DO(check_error_info(2, 21, 12, "'a.f' is consumed here", 14, 21));
}

TEST_F(LambdaTest, WhileCondValuelessBreakShadowedThisFieldElseStatus)
{
  const char* src =
    "class C\n"
    "  var x: U8\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let x: U8 = 1\n"
    "      let a: U8 =\n"
    "        while (if cond then break end; this.x = 2; false) do\n"
    "          0\n"
    "        else\n"
    "          this.x\n"
    "        end\n"
    "    end\n"
    "    x = 3";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TryElseInsideFieldInitWithSameExprReassignThisFieldAllowed)
{
  const char* src =
    "class Box\n"
    "  fun box get(): U8 => 1\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "class C\n"
    "  var x: Box iso = recover Box end\n"
    "  fun ref run(cond: Bool): U8 =>\n"
    "    let o = object\n"
    "      let x: U8 = 1\n"
    "      let a: U8 =\n"
    "        try\n"
    "          this.x = (Sink.take(consume this.x); recover Box end)\n"
    "          if cond then error end\n"
    "          0\n"
    "        else\n"
    "          this.x.get()\n"
    "        end\n"
    "      fun get(): U8 => a\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LoopExitConsumeThisFieldInFieldInitStripsThisPrefix)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "class C\n"
    "  var x: Box iso = recover Box end\n"
    "  fun ref run(cond: Bool) =>\n"
    "    let o = object\n"
    "      let x: U8 = 1\n"
    "      let a: U8 = (\n"
    "        this.x = (\n"
    "          while cond do\n"
    "            Sink.take(consume this.x)\n"
    "          end\n"
    "          recover Box end)\n"
    "        0)\n"
    "    end";

  const char* errs[] = {
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 12, 11, "'x' is consumed here", 13, 23));
}

TEST_F(LambdaTest, InheritedTraitDefaultArgWithLocalCodegen)
{
  const char* src =
    "trait T[A: Any val]\n"
    "  fun box f(x: U8 = (let y: U8 = 7; y)): U8 => x\n"
    "\n"
    "class C is T[U8]\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: U8 = 99\n"
    "    C.f() + y";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, IftypeIsectConstraintAndAliasIntersectionCodegen)
{
  const char* src =
    "type BoxedIsect is (HasMul & Any val)\n"
    "type PairAlias is (U8, U8)\n"
    "\n"
    "interface val Empty\n"
    "\n"
    "interface val HasMul\n"
    "  fun mul(a: U8): U8\n"
    "\n"
    "trait val T1\n"
    "  fun a(): U8 => 1\n"
    "\n"
    "trait val T2\n"
    "  fun b(): U8 => 2\n"
    "\n"
    "class val Both is (T1 & T2)\n"
    "\n"
    "class Wrapper[A: Any val]\n"
    "  let _v: A\n"
    "  let _i: (Empty & Any val)\n"
    "  new create(v: A) => _v = v; _i = v\n"
    "\n"
    "  fun run_both(): U8 =>\n"
    "    iftype A <: (T1 & T2) then\n"
    "      let f = {()(_v, _i, s: U8 = _v.a() + _v.b()): U8 => s}\n"
    "      f()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "  fun run_pair(fail: Bool = false): A iftype A <: Empty ? =>\n"
    "    if fail then error end\n"
    "    let o = object\n"
    "      let pr: A = _v\n"
    "      fun get(): A => pr\n"
    "    end\n"
    "    o.get()\n"
    "\n"
    "  fun run_pair(fail: Bool = false): A ? =>\n"
    "    error\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let p: (BoxedIsect & Empty) = U8(3)\n"
    "      let q: U8 = p.mul(1)\n"
    "      fun get(): U8 => q\n"
    "    end\n"
    "    try\n"
    "      let pt: (U8, U8) = Wrapper[PairAlias]((U8(4), U8(5))).run_pair()?\n"
    "      o.get() + Wrapper[Both](Both).run_both() +\n"
    "        Wrapper[PairAlias]((U8(4), U8(5))).run_both() + pt._1 + pt._2\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, StatefulLiteralAllowsEqAndNeLocalsAndMultipleDontcareCaptures)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var v: U8 = 1\n"
    "      let a: U8 = (let eq: U8 = 1; let ne: U8 = 2; eq + ne + v)\n"
    "      fun get(): U8 => a\n"
    "    end\n"
    "    let r = object ref\n"
    "      fun get(): U8 => (let eq: U8 = 1; let ne: U8 = 2; eq + ne)\n"
    "    end\n"
    "    let f_ref = {()(_ = (let eq: U8 = 1; let ne: U8 = 2; eq + ne)): U8 => 3} ref\n"
    "    let f = {()(_ = U8(1), _ = U8(2)): U8 => 3}\n"
    "    o.get() + r.get() + f_ref() + f()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, AbstractTupleAndTupleIntersectionElementCodegen)
{
  const char* src =
    "interface val Empty\n"
    "\n"
    "class Wrapper[A: Any val]\n"
    "  let _u: A\n"
    "  new create(u: A) => _u = u\n"
    "\n"
    "  fun run(fail: Bool = false): A iftype A <: Empty ? =>\n"
    "    if fail then error end\n"
    "    let o = object\n"
    "      let x: A = _u\n"
    "      fun get(): A => x\n"
    "    end\n"
    "    o.get()\n"
    "\n"
    "  fun run(fail: Bool = false): A ? =>\n"
    "    error\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try\n"
    "      let b1: (U8, Any val) =\n"
    "        Wrapper[(U8, Any val)]((U8(1), U8(2))).run()?\n"
    "      let b2: (U8, U8) =\n"
    "        Wrapper[(U8, U8)]((U8(3), U8(4))).run()?\n"
    "      let b3: (U8 | U16, U8 | U16) =\n"
    "        Wrapper[((U8, U8) | (U16, U16))]((U8(5), U8(6))).run()?\n"
    "      let c: (U8, (Any val & Empty)) = (U8(7), U8(8))\n"
    "      let b4: (U8, Any val) = c\n"
    "      b1._1 + b2._1 + b2._2 + b4._1\n"
    "      b3._1\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, StrippedTraitMethodWithMixedCaseLocalAndOverload)
{
  const char* src =
    "trait T\n"
    "  fun f(): U8 =>\n"
    "    let fooBar: U8 = 1\n"
    "    fooBar\n"
    "  fun g[A: Any val](x: A): U8 =>\n"
    "    let mixCase: U8 = 2\n"
    "    mixCase\n"
    "\n"
    "class C[A: Any val] is T\n"
    "  fun f(): U8 =>\n"
    "    let fOobar: U8 = 3\n"
    "    fOobar\n"
    "  fun mIxed(x: A): U8 iftype A <: U8 => x\n"
    "  fun mIxed(x: A): U8 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C[U8].f() + C[U8].g[U8](U8(1)) + C[U8].mIxed(U8(4))";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, TryElseWithNocaseEntryConsumedRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let foo: Box iso = recover Box end\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try\n"
    "          Sink.take(consume foo)\n"
    "          if cond then error end\n"
    "          1\n"
    "        else\n"
    "          let fOo: U8 = 2\n"
    "          let r: Box tag = foo\n"
    "          fOo\n"
    "        end\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, SymtabInheritBranchWithNocaseEntryUndefinedRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply(cond: Bool): U8 =>\n"
    "    var foo: U8\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        if cond then\n"
    "          foo = 1\n"
    "          1\n"
    "        else\n"
    "          let fOo: U8 = 2\n"
    "          fOo\n"
    "        end\n"
    "    end\n"
    "    foo";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TryMergePathsWithNocaseEntryUndefinedRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply(cond: Bool): U8 =>\n"
    "    var foo: U8\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try\n"
    "          if cond then error end\n"
    "          foo = 1\n"
    "          1\n"
    "        else\n"
    "          let fOo: U8 = 2\n"
    "          fOo\n"
    "        end\n"
    "    end\n"
    "    foo";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TryElseAfterShadowedOuterConsumeInFieldInitRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let x: Box iso = recover Box end\n"
    "    try\n"
    "      Sink.take(consume x)\n"
    "      let o = object\n"
    "        let x: U8 = 2\n"
    "        let g: U8 = if cond then error else x end\n"
    "      end\n"
    "    else\n"
    "      let r: Box tag = x\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ConstructorReturnInFieldInitWithShadowingFieldRejected)
{
  // A return as the whole value is rejected at expr.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create() =>\n"
    "    try\n"
    "      let o = object\n"
    "        let f: U8 = 1\n"
    "        let g: U8 = (return)\n"
    "      end\n"
    "    then\n"
    "      let k: U8 = 0\n"
    "    end\n"
    "    this.f = 2";

  const char* errs[] = {
    "the right side of an assignment can't be an expression that jumps away "
    "with no value",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest,
  ConstructorConditionalReturnInFieldInitWithShadowingFieldRejected)
{
  // The literal's own field f doesn't define the constructor's field f.
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      let o = object\n"
    "        let f: U8 = 1\n"
    "        let g: U8 = (if c then return end; 1)\n"
    "      end\n"
    "    then\n"
    "      let k: U8 = 0\n"
    "    end\n"
    "    this.f = 2";

  const char* errs[] = {
    "all fields must be defined before constructor returns",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ConstructorReturnInFieldInitWithShadowingFieldDefinedAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      let o = object\n"
    "        let f: U8 = 1\n"
    "        let g: U8 = (this.f = 2; if c then return end; 1)\n"
    "      end\n"
    "    then\n"
    "      let k: U8 = 0\n"
    "    end\n"
    "    this.f = 3";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ConstructorReturnInFieldInitDefinedInOuterThenAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(c: Bool) =>\n"
    "    try\n"
    "      let o = object\n"
    "        let f: U8 = 1\n"
    "        let g: U8 = (if c then return end; 1)\n"
    "      end\n"
    "    then\n"
    "      f = 2\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TryThenInFieldInitConsumingFieldInitLocalInLoopRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        let b: Box iso = recover Box end\n"
    "        while cond do\n"
    "          try\n"
    "            break\n"
    "          then\n"
    "            Sink.take(consume b)\n"
    "          end\n"
    "        end\n"
    "        U8(1))\n"
    "    end";

  const char* errs[] = {
    "identifier 'b' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TryThenInFieldInitConsumingLoopLocalAllowed)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let o = object\n"
    "      let a: U8 = (\n"
    "        while cond do\n"
    "          let b: Box iso = recover Box end\n"
    "          try\n"
    "            break\n"
    "          then\n"
    "            Sink.take(consume b)\n"
    "          end\n"
    "        end\n"
    "        U8(1))\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TryThenInFieldInitDefinesShadowedThisFieldAllowed)
{
  const char* src =
    "class C\n"
    "  let f: U8\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let g: U8 =\n"
    "        try\n"
    "          if cond then error end\n"
    "          1\n"
    "        else\n"
    "          2\n"
    "        then\n"
    "          this.f = 3\n"
    "        end\n"
    "    end\n"
    "    let r: U8 = this.f";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TryElseShadowingOuterIsoConsumeRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: Box iso = recover Box end\n"
    "    let o = object\n"
    "      let f: U32 =\n"
    "        try\n"
    "          Sink.take(consume x)\n"
    "          error\n"
    "        else\n"
    "          let x: U32 = 1\n"
    "          x\n"
    "        end\n"
    "    end\n"
    "    let r: Box tag = x";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TryThenShadowingOuterIsoConsumeRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    var x: Box iso = recover Box end\n"
    "    let o = object\n"
    "      let f: U32 =\n"
    "        try\n"
    "          Sink.take(consume x)\n"
    "          if cond then error end\n"
    "          1\n"
    "        else\n"
    "          2\n"
    "        then\n"
    "          let x: U32 = 3\n"
    "          x\n"
    "        end\n"
    "    end\n"
    "    let r: Box tag = x";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TryElseShadowingOuterErrorPropagatesConsumeRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: Box iso = recover Box end\n"
    "    try\n"
    "      let o = object\n"
    "        let f: U32 =\n"
    "          try\n"
    "            Sink.take(consume x)\n"
    "            error\n"
    "          else\n"
    "            let x: U32 = 1\n"
    "            if true then error end\n"
    "            x\n"
    "          end\n"
    "      end\n"
    "    else\n"
    "      let r: Box tag = x\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, WhileCondBreakElseShadowingOuterUndefinedRejected)
{
  const char* src =
    "primitive P\n"
    "  fun apply(b: Bool): U32 =>\n"
    "    var x: U32\n"
    "    let o = object\n"
    "      let f: U32 = (\n"
    "        while (if b then break end; x = 1; false) do\n"
    "          None\n"
    "        else\n"
    "          let x: U32 = 2\n"
    "          None\n"
    "        end\n"
    "        0)\n"
    "    end\n"
    "    x";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, RepeatElseShadowingOuterUninitVarRejected)
{
  const char* src =
    "class A\n"
    "  var v: U32 = 42\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let x: U32 = 1\n"
    "    let o = object\n"
    "      let f: U32 =\n"
    "        repeat\n"
    "          if cond then break end\n"
    "          U32(1)\n"
    "        until\n"
    "          true\n"
    "        else\n"
    "          var x: A iso\n"
    "          let crash: U32 = x.v\n"
    "          0\n"
    "        end\n"
    "    end";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, RepeatUntilShadowingOuterUninitVarRejected)
{
  const char* src =
    "class A\n"
    "  var v: U32 = 42\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    var x: U32\n"
    "    let o = object\n"
    "      let f: U32 =\n"
    "        repeat\n"
    "          x = 1\n"
    "          0\n"
    "        until\n"
    "          var x: A iso\n"
    "          let crash: U32 = x.v\n"
    "          true\n"
    "        end\n"
    "    end";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, RepeatUntilAndElseShadowingOuterLetAllowed)
{
  const char* src =
    "primitive P\n"
    "  fun apply(cond: Bool): U32 =>\n"
    "    var x: U32 = 1\n"
    "    let o = object\n"
    "      let f: U32 =\n"
    "        repeat\n"
    "          x = 2\n"
    "          if cond then break end\n"
    "          0\n"
    "        until\n"
    "          let x: U32 = 3\n"
    "          x == 3\n"
    "        else\n"
    "          let x: U32 = 4\n"
    "          x\n"
    "        end\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, RepeatElseWithNocaseEntryConsumedRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool) =>\n"
    "    let foo: Box iso = recover Box end\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        repeat\n"
    "          if cond then continue end\n"
    "          1\n"
    "        until\n"
    "          true\n"
    "        else\n"
    "          let fOo: U8 = 2\n"
    "          Sink.take(consume foo)\n"
    "          fOo\n"
    "        end\n"
    "    end\n"
    "    let r: Box tag = foo";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, WithDisposingBlockShadowingOuterVarPreservesConsumeRejected)
{
  const char* src =
    "class Box\n"
    "primitive Sink\n"
    "  fun take(b: Box iso) => None\n"
    "class Res\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let x: Box iso = recover Box end\n"
    "    let r: U32 = 1\n"
    "    let o = object\n"
    "      let f: U32 =\n"
    "        with r = Res do\n"
    "          Sink.take(consume x)\n"
    "          0\n"
    "        end\n"
    "    end\n"
    "    let bad: Box tag = x";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, IftypeExplicitTypedLambdaCaptureReassignU64Codegen)
{
  const char* src =
    "interface val HasU64\n"
    "  fun val u64(): U64\n"
    "\n"
    "class Test[A: Any val]\n"
    "  fun val foo(x: A, y: A): U64 =>\n"
    "    iftype A <: HasU64 then\n"
    "      let f = {()(c: HasU64 = x, d: U32 = (c = y; 0)): U64 =>\n"
    "        c.u64()\n"
    "      }\n"
    "      f()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Test[U64].foo(42, 99)\n"
    "    Test[None].foo(None, None)";

  DO(test_compile(src, "ir"));
}

// A capture written as an `A` is a machine word when A is a number.
TEST_F(LambdaTest, IftypeTypeParameterLambdaCaptureReassignU64Codegen)
{
  const char* src =
    "interface val HasU64\n"
    "  fun val u64(): U64\n"
    "\n"
    "class Test[A: Any val]\n"
    "  fun val foo(x: A, y: A): U64 =>\n"
    "    iftype A <: HasU64 then\n"
    "      let f = {()(c: A = x, d: U32 = (c = y; 0)): A => c}\n"
    "      let r: A = f()\n"
    "      r.u64()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Test[U64].foo(42, 99)\n"
    "    Test[None].foo(None, None)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, IftypeDontcareCaptureAllowed)
{
  const char* src =
    "interface val HasN\n"
    "  fun val n(): U32\n"
    "\n"
    "class val Boxed[T: HasN]\n"
    "  let v: T\n"
    "  new val create(v': T) => v = v'\n"
    "\n"
    "class val Item is HasN\n"
    "  fun val n(): U32 => 7\n"
    "\n"
    "class Test[A: Any val]\n"
    "  fun val foo(x: A): U32 =>\n"
    "    iftype A <: HasN then\n"
    "      let f1 = {()(_: Boxed[A] = Boxed[A](x)): U32 => 2}\n"
    "      let f2 = {()(_ = Boxed[A](x)): U32 => 3}\n"
    "      f1()\n"
    "      f2()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Test[Item].foo(Item)\n"
    "    Test[U32].foo(1)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, IftypeUnwritableExplicitCaptureRejected)
{
  const char* src =
    "class Inc[X: (U8 | None)]\n"
    "  new create() => None\n"
    "\n"
    "class Test[B: Any val]\n"
    "  fun apply() =>\n"
    "    iftype B <: U8 then\n"
    "      let f = {()(x = recover val Array[Inc[B]] end, y = x) => y}\n"
    "      f()\n"
    "    end";

  const char* errs[] = {
    "this value can't be captured",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, IftypeChainedObjectLiteralFieldsCodegen)
{
  const char* src =
    "class Wrapper[A: Any val]\n"
    "  let _v: A\n"
    "  new create(v: A) => _v = v\n"
    "\n"
    "  fun run(): U8 =>\n"
    "    iftype A <: U8 val then\n"
    "      let o = object\n"
    "        let x: A = _v\n"
    "        let y: U8 = x + x\n"
    "        fun get(): U8 => y\n"
    "      end\n"
    "      o.get()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Wrapper[U8](3).run() + Wrapper[Bool](true).run()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, NestedLambdaAndInnerFieldInitStopBoundariesAllowed)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let member: U8 = 1\n"
    "      let a: U8 = (\n"
    "        let outer_local: U8 = 2\n"
    "        let lam = {()(v: U8 = (let member: U8 = 3; let outer_local: U8 = 4; member + outer_local)): U8 => v}\n"
    "        let inner = object\n"
    "          let x: U8 = (let outer_local: U8 = 5; outer_local)\n"
    "          fun get(): U8 => x\n"
    "        end\n"
    "        outer_local + lam() + inner.get())\n"
    "      fun get(): U8 => member + a\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, AddressOfEarlierObjectVarFieldRejected)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[U8])\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var a: U8 = 1\n"
    "      let b: None = @take_ptr(addressof a)\n"
    "    end";

  const char* errs[] = {
    "can't take the address of a field in an object literal initialiser or"
    " lambda capture",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, AddressOfEarlierLambdaCaptureRejected)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[U8])\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(a: U8 = 1, b: None = @take_ptr(addressof a)) => None}";

  const char* errs[] = {
    "can't take the address of a field in an object literal initialiser or"
    " lambda capture",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, AddressOfEarlierObjectLetFieldReportsLetFieldError)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[U8])\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let a: U8 = 1\n"
    "      let b: None = @take_ptr(addressof a)\n"
    "    end";

  const char* errs[] = {
    "can't take the address of a let field",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, AddressOfOuterVarInLambdaCaptureAllowed)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[U8])\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: U8 = 1\n"
    "    let f = {()(b: None = @take_ptr(addressof x)) => None}";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, TryThenWithNocaseEntryPromotesDefinedAcrossBranches)
{
  const char* src =
    "primitive P\n"
    "  fun apply(cond: Bool): U8 =>\n"
    "    var foo: U8\n"
    "    let o = object\n"
    "      let a: U8 =\n"
    "        try\n"
    "          if cond then error end\n"
    "          foo = 1\n"
    "          1\n"
    "        else\n"
    "          foo = 2\n"
    "          2\n"
    "        then\n"
    "          let fOo: U8 = 3\n"
    "          fOo\n"
    "        end\n"
    "    end\n"
    "    foo";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, NestedObjectLiteralFieldInitDefinesEnclosingThisFieldAcrossBranches)
{
  const char* src =
    "class C\n"
    "  let x: U8\n"
    "  new create(cond: Bool) =>\n"
    "    let outer = object\n"
    "      let x: U8 = 1\n"
    "      let a: U8 =\n"
    "        if cond then\n"
    "          let inner = object\n"
    "            let x: U8 = 2\n"
    "            let b: U8 = (this.x = 10; x)\n"
    "          end\n"
    "          1\n"
    "        else\n"
    "          this.x = 20\n"
    "          2\n"
    "        end\n"
    "    end\n"
    "    x";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, EarlierLiteralFieldInRecoverSendableAllowed)
{
  const char* ok_src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let a: U8 = 10\n"
    "      let b: U8 = recover val a + 1 end\n"
    "      fun get(): U8 => b\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(ok_src, "ir"));
}

TEST_F(LambdaTest, EarlierLiteralFieldInRecoverNonSendableRejected)
{
  const char* bad_src =
    "class Cell\n"
    "  var v: U8 = 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let c: Cell ref = Cell\n"
    "      let b: U8 = recover val c.v = 2; 0 end\n"
    "    end";

  const char* errs[] = {
    "can't access non-sendable field of non-sendable object inside of a recover"
    " expression",
    "left side must be something that can be assigned to",
    NULL};
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(LambdaTest, MultiAliasedPackageImportCaseClashReportsMatchingAlias)
{
  const char* pkg = "primitive Helper\n";
  const char* src =
    "use a = \"pkg\"\n"
    "use fOo = \"pkg\"\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let x: U8 = (let foo: U8 = 1; foo)\n"
    "    end";

  add_module("pkg", pkg);
  TEST_ERRORS_1(src, "can't reuse name 'foo'");
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, err);
  ASSERT_NE((void*)NULL, err->frame);
  ASSERT_NE((void*)NULL, strstr(err->frame->msg, "previous use of 'fOo'"));
}

TEST_F(LambdaTest, TupleLhsConsumeEarlierObjectVarFieldAfterTargetRejected)
{
  const char* src =
    "class Box\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "actor Sink\n"
    "  be take(b: Box iso) => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let sink = Sink\n"
    "    let bx = Box\n"
    "    let o = object\n"
    "      var a: Box iso = recover Box end\n"
    "      let b: U8 = (\n"
    "        (a, (sink.take(consume a); bx).f) =\n"
    "          (recover Box end, recover String end)\n"
    "        0)\n"
    "      fun get(): Box tag => a\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_expected_errors(src, "refer", errs));
}

TEST_F(LambdaTest, TupleLhsConsumeEarlierObjectVarFieldBeforeTargetRejected)
{
  const char* src =
    "class Box\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "actor Sink\n"
    "  be take(b: Box iso) => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let sink = Sink\n"
    "    let bx = Box\n"
    "    let o = object\n"
    "      var a: Box iso = recover Box end\n"
    "      let b: U8 = (\n"
    "        ((sink.take(consume a); bx).f, a) =\n"
    "          (recover String end, recover Box end)\n"
    "        0)\n"
    "      fun get(): Box tag => a\n"
    "    end";

  const char* errs[] = {
    "Cannot consume a field on the left-hand side of an assignment.",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, TupleLhsConsumeEarlierLambdaCaptureAfterTargetRejected)
{
  const char* src =
    "class Box\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "actor Sink\n"
    "  be take(b: Box iso) => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let sink = Sink\n"
    "    let bx = Box\n"
    "    let fn = {()(a: Box iso = recover Box end,\n"
    "      b: U8 = ((a, (sink.take(consume a); bx).f) =\n"
    "        (recover Box end, recover String end); 0)): Box tag => a}";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same"
    " expression",
    NULL};
  DO(test_expected_errors(src, "refer", errs));
}

TEST_F(LambdaTest, TupleLhsConsumeEarlierLambdaCaptureBeforeTargetRejected)
{
  const char* src =
    "class Box\n"
    "  var f: String iso = recover String end\n"
    "\n"
    "actor Sink\n"
    "  be take(b: Box iso) => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let sink = Sink\n"
    "    let bx = Box\n"
    "    let fn = {()(a: Box iso = recover Box end,\n"
    "      b: U8 = (((sink.take(consume a); bx).f, a) =\n"
    "        (recover String end, recover Box end); 0)): Box tag => a}";

  const char* errs[] = {
    "Cannot consume a field on the left-hand side of an assignment.",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ObjectLiteralOnTupleLhsWithConsumedThisFieldAllowed)
{
  const char* src =
    "class Box\n"
    "  var g: U8 = 0\n"
    "\n"
    "class Host\n"
    "  var f: String iso = recover String end\n"
    "  fun ref run() =>\n"
    "    let bx = Box\n"
    "    (this.f, (object\n"
    "        var a: Box iso = recover Box end\n"
    "        fun get(): Box tag => a\n"
    "      end; bx).g) = (consume this.f, 1)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedLambdaShadowsUninitializedEnclosingFieldAllowed)
{
  const char* src =
    "class Outer\n"
    "  var a: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      let g = {()(a: U8 = 1, b: U8 = a): U8 => b}\n"
    "      g()\n"
    "    }\n"
    "    a = f()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => Outer";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaBodyNestedObjectShadowsUninitializedEnclosingFieldAllowed)
{
  const char* src =
    "class Outer\n"
    "  var a: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      let o = object\n"
    "        let a: U8 = 1\n"
    "        let b: U8 = a\n"
    "        fun get(): U8 => b\n"
    "      end\n"
    "      o.get()\n"
    "    }\n"
    "    a = f()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => Outer";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, TryBodyConsumeReassignOuterLocalInsideObjectInitBeforeErrorAllowed)
{
  const char* src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "  fun fail() ? => error\n"
    "\n"
    "primitive P\n"
    "  fun apply(x': String iso): String iso^ =>\n"
    "    var x: String iso = consume x'\n"
    "    try\n"
    "      x = object\n"
    "        let a: None = Sink.take(consume x)\n"
    "        fun make(): String iso^ => recover String end\n"
    "      end.make()\n"
    "      Sink.fail()?\n"
    "      let y: String iso = consume x\n"
    "      consume y\n"
    "    else\n"
    "      consume x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TryBodyConsumeReassignThisFieldInsideObjectInitBeforeErrorAllowed)
{
  const char* src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "  fun fail() ? => error\n"
    "\n"
    "class C\n"
    "  var f: String iso = recover String end\n"
    "  fun ref run(): String tag =>\n"
    "    try\n"
    "      this.f = object\n"
    "        let a: None = Sink.take(consume this.f)\n"
    "        fun make(): String iso^ => recover String end\n"
    "      end.make()\n"
    "      Sink.fail()?\n"
    "      this.f = (Sink.take(consume this.f); recover String end)\n"
    "      this.f\n"
    "    else\n"
    "      this.f\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TryBodyObjectLiteralEarlierInitReassignsOuterBeforeLaterInitErrorAllowed)
{
  const char* src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "  fun fail(): U8 ? => error\n"
    "\n"
    "primitive P\n"
    "  fun apply(x': String iso): String iso^ =>\n"
    "    var x: String iso = consume x'\n"
    "    try\n"
    "      let o = object\n"
    "        let a: U8 = (x = (Sink.take(consume x); recover String end); 1)\n"
    "        let b: U8 = Sink.fail()?\n"
    "      end\n"
    "      consume x\n"
    "    else\n"
    "      consume x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, TryBodyTupleReassignOuterLocalInsideObjectInitBeforeErrorAllowed)
{
  const char* src =
    "primitive Sink\n"
    "  fun take(s: String iso) => None\n"
    "  fun fail() ? => error\n"
    "\n"
    "primitive P\n"
    "  fun apply(x': String iso): String iso^ =>\n"
    "    var x: String iso = consume x'\n"
    "    var n: U8 = 0\n"
    "    try\n"
    "      (n, x) = (1, object\n"
    "        let a: None = Sink.take(consume x)\n"
    "        fun make(): String iso^ => recover String end\n"
    "      end.make())\n"
    "      Sink.fail()?\n"
    "      consume x\n"
    "    else\n"
    "      consume x\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, SingleBranchIfMultiDotConsumeReassignEarlierLiteralFieldAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U8 = 1\n"
    "\n"
    "class Inner\n"
    "  var f: Cell iso = recover Cell end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(c: Cell iso) => None\n"
    "\n"
    "primitive P\n"
    "  fun apply(cond: Bool): (U8, U8) =>\n"
    "    let o = object\n"
    "      let inner: Inner ref = Inner\n"
    "      let a: U8 =\n"
    "        if cond then\n"
    "          inner.f = (Sink.take(consume inner.f); recover Cell end)\n"
    "          1\n"
    "        else\n"
    "          2\n"
    "        end\n"
    "      let b: U8 = inner.f.v\n"
    "      fun get(): (U8, U8) => (a, b)\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, SingleBranchIfMultiDotConsumeReassignEnclosingThisFieldInInitAllowed)
{
  const char* src =
    "class Cell\n"
    "  var v: U8 = 1\n"
    "\n"
    "class Inner\n"
    "  var f: Cell iso = recover Cell end\n"
    "\n"
    "primitive Sink\n"
    "  fun take(c: Cell iso) => None\n"
    "\n"
    "class Outer\n"
    "  let inner: Inner ref = Inner\n"
    "  fun ref run(cond: Bool): (U8, U8) =>\n"
    "    let o = object\n"
    "      let inner: U8 = 1\n"
    "      let a: U8 =\n"
    "        if cond then\n"
    "          this.inner.f = (Sink.take(consume this.inner.f); recover Cell end)\n"
    "          inner\n"
    "        else\n"
    "          2\n"
    "        end\n"
    "      let b: U8 = this.inner.f.v\n"
    "      fun get(): (U8, U8) => (a, b)\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, RepeatUntilBreakInFieldInitMayContinueLeavesThisFieldUndefined)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let a: U8 =\n"
    "        repeat\n"
    "          if cond then continue end\n"
    "          this.f = 1\n"
    "          0\n"
    "        until\n"
    "          if cond then break 0 end\n"
    "          true\n"
    "        else\n"
    "          1\n"
    "        end\n"
    "    end\n"
    "    let x = this.f";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, RepeatUntilValuelessBreakInFieldInitReachesElseWithThisFieldUndefined)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(cond: Bool) =>\n"
    "    let o = object\n"
    "      let f: U8 = 1\n"
    "      let a: U8 =\n"
    "        repeat\n"
    "          if cond then continue end\n"
    "          this.f = 1\n"
    "          0\n"
    "        until\n"
    "          if cond then break end\n"
    "          true\n"
    "        else\n"
    "          this.f\n"
    "        end\n"
    "    end\n"
    "    this.f = 2";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, RepeatBodyConditionalBreakInsideFieldInitTracked)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create(cond: Bool) =>\n"
    "    repeat\n"
    "      let o = object\n"
    "        let x: U8 = if cond then break else 1 end\n"
    "      end\n"
    "      f = 1\n"
    "    until true end\n"
    "    let y = f";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, InnerLambdaInFieldInitReadsShadowedEarlierFieldWhileEnclosingUndefinedAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let f: U8 = 5\n"
    "      let fn: {(): U8} = {(): U8 => f}\n"
    "      fun get(): U8 => fn()\n"
    "    end\n"
    "    f = o.get()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => C";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, InnerLambdaInFieldInitUnshadowedUninitializedEnclosingFieldRejected)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let fn: {(): U8} = {(): U8 => f}\n"
    "      fun get(): U8 => fn()\n"
    "    end\n"
    "    f = o.get()";

  const char* errs[] = {
    "can't capture field \"f\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 37));
}

TEST_F(LambdaTest, InnerLambdaInFieldInitReadsEnclosingFieldDefinedByEarlierInitAllowed)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let a: U8 = (this.f = 7; 1)\n"
    "      let fn: {(): U8} = {(): U8 => f}\n"
    "      let cap: {(): U8} = {()(f): U8 => f}\n"
    "      fun get(): (U8, U8) => (fn(), cap())\n"
    "    end\n"
    "    o.get()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => C";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, InnerLambdaNoValueCaptureInFieldInitUndefinedEnclosingFieldRejected)
{
  const char* src =
    "class C\n"
    "  var f: U8\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      let cap: {(): U8} = {()(f): U8 => f}\n"
    "      fun get(): U8 => cap()\n"
    "    end\n"
    "    f = o.get()";

  const char* errs[] = {
    "can't capture field \"f\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 31));
}

TEST_F(LambdaTest, EarlierEmbedFieldReassignRejected)
{
  const char* reassign_src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      embed a: Cell = Cell\n"
    "      let b: U8 = (a = Cell; 1)\n"
    "    end";

  const char* reassign_errs[] = {
    "can't assign to embed field 'a' more than once",
    "left side must be something that can be assigned to",
    NULL};
  DO(test_expected_errors(reassign_src, "refer", reassign_errs));
}

TEST_F(LambdaTest, EarlierEmbedFieldConsumeRejected)
{
  const char* consume_src =
    "class Cell\n"
    "  new create() => None\n"
    "\n"
    "primitive P\n"
    "  fun apply() =>\n"
    "    let o = object\n"
    "      embed a: Cell = Cell\n"
    "      let b: Cell = consume a\n"
    "    end";

  const char* consume_errs[] = {
    "can't consume a let or embed field",
    NULL};
  DO(test_expected_errors(consume_src, "refer", consume_errs));
}

TEST_F(LambdaTest, ActorObjectLiteralBehaviourShadowingRejected)
{
  const char* bad_src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let x: U8 = (let ping: U8 = 1; ping)\n"
    "      be ping() => None\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'ping'",
    NULL};
  DO(test_expected_errors(bad_src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralChainedFieldsAllowed)
{
  const char* ok_src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let x: U8 = 10\n"
    "      let y: U8 = x\n"
    "      be ping() => let s: (U8, U8) = (x, y)\n"
    "    end\n"
    "    a.ping()";

  DO(test_compile(ok_src, "ir"));
}

// An actor literal's field initialisers run in the actor's constructors, so
// a partial initialiser makes create partial, as in a named actor.
TEST_F(LambdaTest, ActorObjectLiteralPartialFieldInitRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f(xs: Array[U64] val) =>\n"
    "    try\n"
    "      let a = object\n"
    "        let x: U64 = xs(5)?\n"
    "        be show() => None\n"
    "      end\n"
    "      a.show()\n"
    "    end";

  const char* errs[] = {
    "try expression never results in an error",
    "an actor constructor must handle any potential error",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralRefAndEmbedFieldsAllowed)
{
  const char* src =
    "class Cell\n"
    "  var n: U64\n"
    "  new create(n': U64) => n = n'\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 5\n"
    "    let a = object\n"
    "      let r: Cell ref = Cell(n)\n"
    "      embed c: Cell = Cell(n)\n"
    "      be show() => r.n = c.n + 1\n"
    "    end\n"
    "    a.show()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureRefLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r: String ref = String\n"
    "    let a = object\n"
    "      let n: USize = r.size()\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The literal captures the variables its field initialisers name where the
// literal is written, so their statuses are checked there.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureConsumedLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U64 = 1\n"
    "    let t = consume s\n"
    "    let a = object\n"
    "      let n: U64 = s\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCapturesLocalConsumedLater)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U64 = 1\n"
    "    let a = object\n"
    "      let n: U64 = s\n"
    "      be show() => None\n"
    "    end\n"
    "    let t = consume s";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureUnsetLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U64\n"
    "    let a = object\n"
    "      let n: U64 = s\n"
    "      be show() => None\n"
    "    end\n"
    "    s = 1";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// Only the earlier fields are visible in a field initialiser, so a name of
// the current or a later field refers to an outer variable, which the literal
// captures.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCapturesNameOfLaterField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: U64 = 10\n"
    "    let a = object\n"
    "      let env: Env = env\n"
    "      let j: U64 = k + 1\n"
    "      let f: {(): U64} val = {()(k): U64 => k}\n"
    "      let k: U64 = j\n"
    "      be show() => let e: Env = env; let x: U64 = (j + f()) + k\n"
    "    end\n"
    "    a.show()";

  DO(test_compile(src, "ir"));
}

// An actor literal's field initialisers are text of its class, which is
// defined outside the iftype. There x is a U8, the type it has when it leaves
// the branch.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitUsesTheConditionType)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | Bool)](x: A) =>\n"
    "    iftype A <: U8 then\n"
    "      let a = object\n"
    "        let z: U8 = (let t: U8 = x; t)\n"
    "        be show() => None\n"
    "      end\n"
    "      a.show()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// An actor literal's field initialisers run in the actor, which is defined
// outside the iftype. There x is a U8, the type it has when it leaves the
// branch, and the field is an A.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitIsOutsideIftype)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | Bool)](x: A) =>\n"
    "    iftype A <: U8 then\n"
    "      let a = object\n"
    "        let z: A = x\n"
    "        be show() => None\n"
    "      end\n"
    "      a.show()\n"
    "    end";

  const char* errs[] = {"right side must be a subtype of left side", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureUnsetField)
{
  const char* src =
    "actor Main\n"
    "  let _k: U64\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let n: U64 = _k\n"
    "      be show() => None\n"
    "    end\n"
    "    _k = 1";

  const char* errs[] = {
    "can't capture field \"_k\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 20));
}

// A field initialiser runs in the actor's constructor, so a jump in it can't
// leave a loop around the literal.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantBreakOutOfLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while true do\n"
    "      let a = object\n"
    "        let x: U64 = if true then break else 1 end\n"
    "        be show() => None\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "must be in a loop",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A constructor written in the literal runs the field initialisers too, and
// there the literal's captures have no value.
TEST_F(LambdaTest, ActorObjectLiteralDeclaredConstructorRunsFieldInits)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: U64 = 3\n"
    "    let a = object\n"
    "      let n: U64 = k\n"
    "      new make() => None\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// A field initialiser of a literal written in another literal's method is
// text of the outer literal's class, so an `A` in it is the type parameter
// without the condition.
TEST_F(LambdaTest, NestedObjectLiteralFieldInitUsesTheTypeParameter)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: (U8 | Bool)](x: A) =>\n"
    "    iftype A <: U8 then\n"
    "      let a = object\n"
    "        let y: A = x\n"
    "        fun g(): A =>\n"
    "          let inner = object\n"
    "            let z: A = (let t: A = y; t)\n"
    "            fun get(): A => z\n"
    "          end\n"
    "          inner.get()\n"
    "      end\n"
    "      a.g()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// The capture of an outer variable under another name is checked against the
// variable's status where the literal is written.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureUnsetLocalOfSameName)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U64\n"
    "    let a = object\n"
    "      let s: U64 = s\n"
    "      be show() => None\n"
    "    end\n"
    "    s = 1";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantCaptureConsumedLocalOfSameName)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U64 = 1\n"
    "    let t = consume s\n"
    "    let a = object\n"
    "      let s: U64 = s\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCapturesLocalOfSameNameConsumedLater)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: U64 = 1\n"
    "    let a = object\n"
    "      let s: U64 = s\n"
    "      be show() => None\n"
    "    end\n"
    "    let t = consume s";

  DO(test_compile(src, "verify"));
}

// A consume of an outer variable in a field initialiser runs where the literal
// is written, and the value is a parameter of the actor's create.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso = consume b\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeAppliesAfterLiteral)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso = consume b\n"
    "      be go() => None\n"
    "    end\n"
    "    b.size()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// `b` is the current or a later field in both initialisers, so `b` in them
// is the outer variable.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitReadsOuterLocalBeforeConsumingIt)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 = b.size()\n"
    "      let b: Buf val = consume val b\n"
    "      be go() => let m: U64 = n + b.size()\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterLocalInBranch)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso =\n"
    "        if true then consume b else recover Buf end end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// The consume runs where the literal is written, whichever branch runs in
// the actor.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeInBranchConsumesAtLiteral)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso =\n"
    "        if true then consume b else recover Buf end end\n"
    "      be go() => None\n"
    "    end\n"
    "    b.size()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantConsumeOuterLocalInLoop)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (var i: U64 = 0\n"
    "        while i < 2 do let t = consume b; i = i + 1 end; i)\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "identifier 'b' is consumed when the loop exits",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantUseOuterLocalAfterConsumingIt)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso = consume b\n"
    "      let n: U64 = b.size()\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralMethodCantUseOuterLocalAFieldInitConsumes)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso = consume b\n"
    "      be go() => b.size()\n"
    "    end";

  const char* errs[] = {
    "cannot capture \"b\", a field initialiser of this object literal "
      "consumes it",
    NULL};
  DO(test_errors_at(src, errs, 10, 18));
  DO(test_first_info_at("a field initialiser consumes it here", 9, 33));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantConsumeRefOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf ref = Buf\n"
    "    let a = object\n"
    "      let _b: Buf ref = consume b\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  // The error is at the variable in the consume.
  DO(test_errors_at(src, errs, 9, 33));
}

// A consume of a field of the enclosing object follows the rule for any
// consume of a field: the enclosing assignment reassigns the field.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesReassignedEnclosingField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class C\n"
    "  var _s: Buf iso = recover Buf end\n"
    "\n"
    "  fun ref g() =>\n"
    "    _s = (object\n"
    "      let s: Buf iso = consume _s\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeEnclosingFieldWithoutReassign)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class C\n"
    "  var _s: Buf iso = recover Buf end\n"
    "\n"
    "  fun ref g() =>\n"
    "    let a = object\n"
    "      let s: Buf iso = consume _s\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeOfItsOwnLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (let b: Buf iso = recover Buf end; let t = consume b; t.size())\n"
    "      be go() => None\n"
    "    end\n"
    "    b.size()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantConsumeEarlierField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      var x: Buf iso = recover Buf end\n"
    "      let y: Buf iso = consume x\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralDeclaredConstructorHasNoConsumingCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso = consume b\n"
    "      new make() => None\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't find declaration of 'b'",
    "consume must take 'this', a local, or a parameter",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitLambdaCaptureValueConsumesOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let f: {(): U64} val =\n"
    "        {()(c: Buf val = consume b): U64 => c.size()}\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterLocalInTry)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    try\n"
    "      let a = object\n"
    "        let _b: Buf iso = consume b\n"
    "        be go() => None\n"
    "      end\n"
    "      error\n"
    "    then\n"
    "      None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralConsumeInThenClauseAppliesAfterTry)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    try\n"
    "      None\n"
    "    then\n"
    "      let a = object\n"
    "        let _b: Buf iso = consume b\n"
    "        be go() => None\n"
    "      end\n"
    "    end\n"
    "    b.size()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// One outer variable has one consuming capture, however many consumes of it
// the initialisers have.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterLocalInBothBranches)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let _b: Buf iso = if true then consume b else consume b end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitsCantConsumeOuterLocalTwice)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let x: Buf iso = consume b\n"
    "      let y: Buf iso = consume b\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// A consumed trn goes to the new actor as a val, as it can to a named
// actor's constructor.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesTrnOuterLocalAsVal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf trn = recover Buf end\n"
    "    let c: Buf trn = recover Buf end\n"
    "    let d: (Buf trn, Buf iso) = (recover Buf end, recover Buf end)\n"
    "    let a = object\n"
    "      let x: Buf val = consume b\n"
    "      let y: Buf val = consume val c\n"
    "      let z: (Buf val, Buf iso) = consume d\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesUnionWithTrn)
{
  // The parameter that has the consumed value gets a val for each trn. If
  // another member is that val already, one of them stays.
  const char* const cases[][2] =
  {
    {"C val", "Holds[C val]"},
    {"C tag", "Holds[(C val | C tag)]"}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "class Holds[A]\n"
      "  new create(x: A) => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun f(x: (C trn | ") + c[0] + ")) =>\n"
      "    object\n"
      "      let y: None = Holds(consume x)\n"
      "      be go() => None\n"
      "    end";
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "right side must be a subtype of left side", c[1]));
  }
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantKeepConsumedTrnAsTrn)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf trn = recover Buf end\n"
    "    let a = object\n"
    "      let x: Buf trn = consume b\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesParameter)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive P\n"
    "  fun f(b: Buf iso) =>\n"
    "    let a = object\n"
    "      var _b: Buf iso = consume b\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesValueOfTypeParameterType)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Any #send](x: A) =>\n"
    "    let a = object\n"
    "      let y: A = consume x\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesInIftype)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive P\n"
    "  fun f[A: (Buf iso | U8)](x: A) =>\n"
    "    iftype A <: Buf iso then\n"
    "      let a = object\n"
    "        let y: Buf iso = consume x\n"
    "        be go() => None\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesInTraitDefaultMethod)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "trait T\n"
    "  fun f(b: Buf iso) =>\n"
    "    let a = object\n"
    "      let _b: Buf iso = consume b\n"
    "      be go() => None\n"
    "    end\n"
    "\n"
    "class K is T";

  DO(test_compile(src, "verify"));
}

// `b` in the second capture value is the lambda's first capture, so the
// outer `b` isn't consumed: the use after the literal gets no error.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfLambdaCaptureIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let f: {(): None} iso =\n"
    "        {()(b: Buf iso = recover Buf end,\n"
    "          c: Buf iso = consume b) => None} iso\n"
    "      be go() => None\n"
    "    end\n"
    "    b.size()";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A local that an initialiser declares in another scope doesn't stop a consume
// of the outer variable of that name from being a consuming capture.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBesideBranchLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (if true then let b: U64 = 1; b else 0 end) + (consume b).size()\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBeforeBranchLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (consume b).size() + (if true then let b: U64 = 1; b else 0 end)\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBesideCaseLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64 | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (match x | let b: U64 => b else 0 end) + (consume b).size()\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBesideForLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (for b in [as U64: 1].values() do b else 0 end) +\n"
    "          (consume b).size()\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBesideWithLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "class D\n"
    "  new create() => None\n"
    "  fun n(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (with b = D do b.n() end) + (consume b).size()\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBesideNestedCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 = ({()(b: U8 = 0) => None}; (consume b).size())\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesOuterInEarlierCaptureValue)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let f: {(): None} val =\n"
    "        {()(u: U64 = (consume b).size(), b: U8 = 0) => None} val\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterInCaptureOwnValue)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let f: {(): U64} val =\n"
    "        {()(b: Buf val = consume b): U64 => b.size()}\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterBesideNoValueCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf val = recover val Buf end\n"
    "    let a = object\n"
    "      let n: U64 = ({()(b): U64 => b.size()}(); (consume b).size())\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesOuterInSharedCaseBody)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf val = recover val Buf end\n"
    "    let x: (U64 | Buf val | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | let b: Buf val | let k: U64 => (consume b).size()\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesOuterAfterIfConditionLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (if let b: U64 = 1; b > 0 then 1 else 0 end) +\n"
    "          (consume b).size()\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesOuterBesideWhileBodyLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        while false do let b: U64 = 1; b else (consume b).size() end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesOuterInCaseBesideLaterCaseBodyLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64 | U8 | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | let k: U64 => (consume b).size()\n"
    "        | let j: U8 => let b: U64 = 1; b\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesOuterInGuardBesideLaterCaseCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64 | U8 | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | let k: U64 if (consume b).size() > 0\n"
    "        | let b: U8 => 1\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// A consume of an earlier capture of an enclosing lambda is a consuming capture
// too, beside a nested lambda's capture of that name.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesEarlierCaptureBesideNestedCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(t: Buf iso = recover Buf end,\n"
    "      a: None = (t = (object\n"
    "        let x: Buf iso = ({()(t: U8 = 0) => None}; consume t)\n"
    "        be go() => None\n"
    "      end; recover Buf end); None)) => None}\n"
    "    fn()";

  DO(test_compile(src, "verify"));
}

// A consume in the scope of a local of the same name consumes that local, not
// the outer variable. The code after the literal consumes the outer `b`, so the
// program compiles only if the literal doesn't consume it.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfTuplePatternLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64, Buf val) = (1, recover val Buf end)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | (let k: U64, let b: Buf val) => (consume b).size()\n"
    "        end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfParenPatternLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (Buf val | None) = recover val Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | (let b: Buf val) => (consume b).size()\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfForTupleLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        for (k, b) in [as (U64, U64): (1, 2)].values() do\n"
    "          consume b\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfWithTupleLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        with (k, b) = (Buf, Buf) do (consume b).size() end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

static std::string actor_literal_with_field_init(const std::string& init)
{
  return
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64 | U8 | U32 | Buf val | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: Any tag = " + init + "\n"
    "      fun tag many(b': Buf iso): Array[U64] => [1]\n"
    "      fun tag kept(b': Buf iso): Buf ref => consume b'\n"
    "      fun tag seen(b': Any tag): None => None\n"
    "      fun tag two(x': U64, y: U64): U64 => x'\n"
    "      be go() => None\n"
    "    end\n";
}

// The field initialiser declares a `b` too, but it isn't visible where the
// outer one is consumed. So the literal takes the outer variable, and the
// method can't use it afterward.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeBesideALocalOfThatName)
{
  const char* inits[] = {
    "for b in many(consume b).values() do None end",
    "for b in [as U64: 1].values() do None else many(consume b) end",
    "for (k, b) in [as (U64, U64): (1, 2)].values() do None else\n"
    "          many(consume b) end",
    "for (k, b) in ([as U64: 1].values(), many(consume b).values()) do\n"
    "          None end",
    "for k in many(consume b).values() do let b: U64 = k; b end",
    "for k in [as U64: 1].values() do let b: U64 = k; b else\n"
    "          many(consume b) end",
    "with b = kept(consume b) do None end",
    "with b = Buf, k = kept(consume b) do None end",
    "with (k, b) = (Buf, kept(consume b)) do None end",
    "with k = kept(consume b) do let b: U64 = 1; b end",
    "with k = (let b: U64 = 1; Buf) do seen(consume b) end",
    "for k in [as U64: (let b: U64 = 1; b)].values() do None else\n"
    "          seen(consume b) end",
    "two((let b: U64 = 1; b), kept(consume b).size())",
    "match (let b: U64 = 1; b) | 1 => kept(consume b).size() end",
    "({()(k = (let b: U64 = 1; b)) => None}; kept(consume b))",
    "object\n"
    "          let k: None =\n"
    "            (for b in many(consume b).values() do None end; None)\n"
    "          fun tag many(b': Buf iso): Array[U64] => [1]\n"
    "          be go() => None end"
  };

  for(const char* init : inits)
  {
    const std::string forms[] = {init, std::string("(") + init + "; None)"};

    for(const std::string& form : forms)
    {
      std::string src = actor_literal_with_field_init(form);
      std::string after = src + "    b.size()";
      SCOPED_TRACE(form);
      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
      const char* errs[] =
        {"can't use a consumed local or field in an expression", NULL};
      DO(test_expected_errors(after.c_str(), "verify", errs));
    }
  }
}

// The body of a `match` case is copied into each case before it that has none.
// In a copy whose case doesn't declare `b`, the name is the outer variable. A
// local of the shared body isn't visible in the other cases or the `else`.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeBesideASharedCaseBody)
{
  const char* captured[] = {
    "| let k: U64 | let b: Buf val => seen(consume b)",
    "| let k: U64 | let b: Buf val | let j: U8 => seen(consume b)",
    "| let b: Buf val | let k: U64 | let b: Buf val => seen(consume b)",
    "| let k: U64 | let j: U8 if (let b: U64 = 1; b) == 1 =>\n"
    "        seen(consume b)",
    "| let k: U64 | let j: U8 if let b: U64 = 1; b == 1 => seen(consume b)",
    "| let k: U64 | let j: U8 => let b: U64 = 1; b\n"
    "      | let z: U32 => seen(consume b)",
    "| let z: U32 => seen(consume b)\n"
    "      | let k: U64 | let j: U8 => let b: U64 = 1; b",
    "| let k: U64 | let j: U8 => let b: U64 = 1; b else seen(consume b)",
    "| let k: U64 | let b: Buf val =>\n"
    "        object let c: Any tag = consume b\n"
    "        be go() => None end",
    "| let k: U64 | let b: Buf val => {()(c = consume b) => None}"
  };

  for(const char* cases : captured)
  {
    std::string src =
      actor_literal_with_field_init(std::string("match x ") + cases + " end");
    std::string after = src + "    b.size()";
    SCOPED_TRACE(cases);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
    const char* errs[] =
      {"can't use a consumed local or field in an expression", NULL};
    DO(test_expected_errors(after.c_str(), "verify", errs));
  }
}

// If every case that shares the body declares `b`, the literal doesn't capture
// the outer variable, and it isn't consumed.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesTheLocalOfASharedCase)
{
  const char* inits[] = {
    "match x | let b: U64 | let b: Buf val => consume b end",
    "match x | let b: U64 | let b: U8 | let b: Buf val => consume b end",
    "match x | let k: U64 if let b: U64 = 1; b == 1\n"
    "        | let j: U8 if let b: U64 = 1; b == 1 => consume b end",
    "match x | let k: U64 | let j: U8 => let b: U64 = 1; consume b end"
  };

  for(const char* init : inits)
  {
    std::string src = actor_literal_with_field_init(init) + "    b.size()";
    SCOPED_TRACE(init);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "verify"));
  }
}

// Each case declares `b` twice. If each of them were looked up in all earlier
// cases, and those again in the ones before, this would never end.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitWithManySharedCases)
{
  std::string cases = "match x | let k: U64";

  for(int i = 0; i < 40; i++)
    cases += " | (let b: U64, let b: U64)";

  std::string src =
    actor_literal_with_field_init(cases + " => seen(consume b) end");
  DO(test_error(src.c_str(), "expr"));
}

// An outer variable that needs another name in a nested lambda or method would
// get it in every copy of a shared case body. So the case that declares `b`
// would use the outer variable.
TEST_F(LambdaTest, NestedLiteralInAnActorLiteralWithASharedCaseBody)
{
  const char* some_declare_b[] = {
    "| let k: U64 | let b: Buf val => b",
    "| let b: Buf val | let k: U64 => b",
    "| let k: U64 | let b: Buf val | let j: U8 => b",
    "| let k: U64 | (let b: Buf val) => b",
    "| let b: Buf val | let k: U64 | let j: U8 => b"
  };

  // The outer `b` needs another name because an initialiser consumes it, or
  // because a field is called `b` too.
  const char* not_defined = "cannot capture \"b\", variable not defined";
  const char* fields[][2] = {
    {"let c: Any ref = {(): Any val => $M}\n"
    "      let d: Any val = consume b", not_defined},
    {"let c: Any ref = object\n"
    "        fun f(): Any val => $M\n"
    "      end\n"
    "      let d: Any val = consume b", not_defined},
    {"let c: Any ref = {(): Any ref => object let z: Any val = $M end}\n"
    "      let d: Any val = consume b", "can't find declaration of 'b'"},
    {"let c: Any ref = {(): Any ref => {()(z = $M): Any val => z}}\n"
    "      let d: Any val = consume b", not_defined},
    {"let b: Any ref = {(): Any val => $M}", "can't reuse name 'b'"},
    {"let a: Any ref = {(): Any val => $M}\n"
    "      let b: U64 = 1", "declaration of 'b' appears after use"}
  };

  for(const auto& field : fields)
  {
    for(const char* cases : some_declare_b)
    {
      std::string members = field[0];
      members.replace(members.find("$M"), 2,
        std::string("(match x ") + cases + " else None end)");
      std::string src =
        "class val Buf\n"
        "  new val create() => None\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let b: Buf val = Buf\n"
        "    let x: (U64 | U8 | Buf val | None) = U64(1)\n"
        "    object\n"
        "      " + members + "\n"
        "      be go() => None\n"
        "    end\n";
      SCOPED_TRACE(members);
      TearDown();
      SetUp();
      const char* errs[] = {field[1], NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

// Only a parameter of the literal can replace the field `h.b`. The case that
// declares `h` would consume the field of the outer `h`.
TEST_F(LambdaTest, NestedLiteralConsumesAFieldInASharedCaseBody)
{
  const char* src =
    "class val Buf\n"
    "  new val create() => None\n"
    "\n"
    "class Hold\n"
    "  var b: Buf val = Buf\n"
    "  new iso create() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Hold ref = Hold\n"
    "    let x: (Hold val | U64) = U64(1)\n"
    "    h.b = (object\n"
    "      let n: Any tag = object\n"
    "        let m: Any tag = match x\n"
    "          | let h: Hold val | let k: U64 => consume h.b end\n"
    "        be f() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end; Buf)";

  DO(test_error(src, "verify"));
}

// The inner lambda captures the outer `y`, so it can't declare one of its own,
// although that one isn't visible where the outer one is used.
TEST_F(LambdaTest, NestedLambdaDeclaresALocalWithTheNameOfACapture)
{
  const char* bodies[] = {
    "for y in y.values() do None end",
    "for y in [as U64: 1].values() do None else y.values() end",
    "for (y, k) in (y.values(), y.values()) do None end",
    "with y = P.made(y) do None end",
    "with y = D, k = P.made(y) do None end",
    "P.two((let y: U64 = 1; y), y)",
    "match (let y: U64 = 1; y) | 1 => y.values() end",
    "Up(0) = (let y: U64 = 1; y); y.values()",
    "Up(0) = let y: U64 = 1; y.values()",
    "match D | let k: Any tag | let y: D => y end",
    "match D | let y: D | let k: Any tag => y end"
  };

  const char* literals[] = {
    "    let l = {() => let m = {() => $B; None }; None }",
    "    let l: (this->{(U8): U8} box | {(U16): U16} box) =\n"
    "      {(x) => $B; let z: U16 = x; z } box"
  };

  for(const char* body : bodies)
  {
    for(const char* literal : literals)
    {
      std::string text = literal;
      text.replace(text.find("$B"), 2, body);
      std::string src =
        "class D\n"
        "  new create() => None\n"
        "  fun dispose() => None\n"
        "\n"
        "primitive Up\n"
        "  fun update(i: U64, value: U64) => None\n"
        "\n"
        "primitive P\n"
        "  fun made(a: Array[U64] val): D => D\n"
        "  fun two(x: U64, a: Array[U64] val) => None\n"
        "\n"
        "class C\n"
        "  fun box f() =>\n"
        "    let y: Array[U64] val = recover val [1; 2] end\n" + text + "\n";
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "can't reuse name 'y'");
    }
  }
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfWhileConditionLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        while let b: Buf = Buf; false do 1\n"
    "        else (consume b).size() end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeOfGuardLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64 | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | let k: U64 if let b: Buf iso = recover Buf end; true =>\n"
    "          (consume b).size()\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfIfConditionLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        if let b: Buf iso = recover Buf end; false then 0\n"
    "        else (consume b).size() end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfCaptureValueLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let f: {(): U64} val =\n"
    "        {()(u: U64 = (let b: Buf = Buf; (consume b).size())): U64 => u}\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  DO(test_compile(src, "verify"));
}

// The body of a case is copied into each earlier case that has no body, so a
// local of a shared body is in scope in those cases too. The guard's consume
// is of the copied local, which is declared after it, so the compiler rejects
// the program instead of consuming the outer `b`.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfSharedCaseBodyLocalIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let x: (U64 | U8 | None) = U64(1)\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        match x\n"
    "        | let k: U64 if (consume b).size() > 0\n"
    "        | let j: U8 => let b: Buf iso = recover Buf end; 1\n"
    "        else 0 end\n"
    "      be go() => None\n"
    "    end\n"
    "    let after: Buf iso = consume b";

  const char* errs[] = {
    "declaration of 'b' appears after use",
    "consume must take 'this', a local, or a parameter",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A read of an outer variable makes it a field of the literal, which a local
// of that name collides with.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantReadOuterBesideBranchLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "  fun dispose() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf val = recover val Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (if true then let b: U64 = 1; b else 0 end) + b.size()\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'b'",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A consume of a field path from an outer variable is a consuming capture
// too. The variable itself isn't captured, so it can be a ref.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesFieldOfOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.b = (object\n"
    "      let t: Buf iso = consume h.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesFieldOfOuterBesideBranchLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.b = (object\n"
    "      let n: U64 =\n"
    "        (if true then let h: U64 = 1; h else 0 end) +\n"
    "          (consume h.b).size()\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeOuterFieldPathWithoutReassign)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    let a = object\n"
    "      let t: Buf iso = consume h.b\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// An earlier explicit capture of a lambda is an outer variable of an actor
// literal in a later capture value.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesFieldOfEarlierLambdaCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(h: Holder ref = Holder,\n"
    "      a: None = (h.b = (object\n"
    "        let t: Buf iso = consume h.b\n"
    "        be go() => None\n"
    "      end; recover Buf end); None)) => None}\n"
    "    fn()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesEarlierLambdaCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(b: Buf iso = recover Buf end,\n"
    "      a: None = (b = (object\n"
    "        let t: Buf iso = consume b\n"
    "        be go() => None\n"
    "      end; recover Buf end); None)) => None}\n"
    "    fn()";

  DO(test_compile(src, "verify"));
}

// `s` in the value of `a` names the capture `s`, which has no value, not the
// outer local `s`, so the literal consumes the capture.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesEarlierNoValueCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var s: String val = \"x\"\n"
    "    let fn = {ref ()(s,\n"
    "      a: None = (s = (object\n"
    "        var x: String val = consume s\n"
    "        be ping() => None\n"
    "      end; \"y\"); None)) => None}\n"
    "    fn()";

  DO(test_compile(src, "verify"));
}

// `t` in the inner lambda's capture value is that lambda's own capture, so
// the actor literal doesn't consume the outer lambda's `t`, and `b` can read
// it.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumeOfInnerCaptureShadowingEarlierCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive Sink\n"
    "  fun apply(x: Buf iso) => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(t: Buf iso = recover Buf end,\n"
    "      a: None = (object\n"
    "        let f: {(): None} val =\n"
    "          {()(t: Buf iso = recover Buf end,\n"
    "            u: None = (t = (Sink(consume t); recover Buf end); None))\n"
    "            => None} val\n"
    "        be ping() => None\n"
    "      end; None),\n"
    "      b: U64 = t.size()) => None}\n"
    "    fn()";

  DO(test_compile(src, "verify"));
}

// An actor literal in a lambda's capture value that is itself in another
// lambda's capture value consumes the outer lambda's earlier capture.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitInNestedLambdaConsumesEarlierLambdaCapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(b: Buf iso = recover Buf end,\n"
    "      g: {ref (): None} ref = {ref ()(a: None = (b = (object\n"
    "          let t: Buf iso = consume b\n"
    "          be go() => None\n"
    "        end; recover Buf end); None)) => None} ref) => None}\n"
    "    fn()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantUseEarlierCaptureItConsumes)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(b: Buf iso = recover Buf end,\n"
    "      a: None = (b = (object\n"
    "        let t: Buf iso = consume b\n"
    "        be go() => None\n"
    "      end; b.size(); recover Buf end); None)) => None}\n"
    "    fn()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 11, 12, "'b' is consumed here", 9, 26));
}

TEST_F(LambdaTest,
  ActorObjectLiteralMethodCantUseEarlierCaptureAFieldInitConsumes)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(b: Buf iso = recover Buf end,\n"
    "      a: None = (b = (object\n"
    "        let t: Buf iso = consume b\n"
    "        be go() => b.size()\n"
    "      end; recover Buf end); None)) => None}\n"
    "    fn()";

  const char* errs[] = {
    "cannot capture \"b\", a field initialiser of this object literal "
      "consumes it",
    NULL};
  DO(test_errors_at(src, errs, 10, 20));
  DO(test_first_info_at("a field initialiser consumes it here", 9, 34));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantConsumeEarlierCaptureTwice)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(b: Buf iso = recover Buf end,\n"
    "      a: None = (b = (object\n"
    "        let t: Buf iso = consume b\n"
    "        let u: Buf iso = consume b\n"
    "        be go() => None\n"
    "      end; recover Buf end); None)) => None}\n"
    "    fn()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeEarlierCaptureAroundPartialCall)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive P\n"
    "  fun f()? => error\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(b: Buf iso = recover Buf end,\n"
    "      a: None = (try\n"
    "        b = (object\n"
    "          let t: Buf iso = consume b\n"
    "          be go() => None\n"
    "        end; P.f()?; recover Buf end)\n"
    "      end; None)) => None}\n"
    "    fn()";

  const char* errs[] = {
    "this error leaves the assignment to 'b' while 'b' is consumed",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 15, 19, "the assignment to 'b' is here", 12, 11));
  DO(check_error_info(1, 10, 22, "'b' is consumed here", 13, 28));
  DO(check_info_at("'b' is consumed here", 13, 28));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeEarlierCapturePathWithoutReassign)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fn = {ref ()(h: Holder ref = Holder,\n"
    "      a: None = (object\n"
    "        let t: Buf iso = consume h.b\n"
    "        be go() => None\n"
    "      end; None)) => None}\n"
    "    fn()";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantUseConsumedFieldPathTwice)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.b = (object\n"
    "      let t: Buf iso = consume h.b\n"
    "      let u: Buf iso = consume h.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// A non-actor literal in an actor literal's field initialiser runs its own
// initialisers in the actor.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitHoldsNonActorLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let inner: Any val = object val\n"
    "        let v: U64 = 3\n"
    "        fun get(): U64 => v\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralCantReturn)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U64 =>\n"
    "    let a = object\n"
    "      let inner: Any val = object val\n"
    "        let y: U64 = if c then return 1 else 2 end\n"
    "      end\n"
    "      be go() => None\n"
    "    end\n"
    "    0";

  const char* errs[] = {
    "return must occur in a method body",
    NULL};
  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralCantReturnWithoutValue)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let a = object\n"
    "      let inner: Any val = object val\n"
    "        let y: U64 = if c then return else 2 end\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "return must occur in a method body",
    NULL};
  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralMethodCanReturn)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let a = object\n"
    "      let inner: Any val = object val\n"
    "        fun get(c: Bool): U64 => if c then return 1 end; 2\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// In a lambda written before the enclosing field `ping` is set, a call to
// `ping` in an actor literal's field initialiser is the literal's behaviour.
TEST_F(LambdaTest, ActorObjectLiteralInLambdaFieldInitCallsItsOwnBehaviour)
{
  const char* src =
    "actor Main\n"
    "  let ping: U64\n"
    "\n"
    "  new create(env: Env) =>\n"
    "    let f = {() =>\n"
    "      let a = object\n"
    "        let y: None = ping()\n"
    "        be ping() => None\n"
    "      end\n"
    "    }\n"
    "    ping = 1";

  DO(test_compile(src, "verify"));
}

// An earlier field of an actor literal is a field of the new actor, so an
// initialiser can pass its address to an FFI call.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitTakesAddressOfEarlierField)
{
  const char* src =
    "use @take[None](p: Pointer[U8] tag)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      var v: U8 = 1\n"
    "      let n: None = @take(addressof v)\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// A lambda's capture value runs where the lambda is written, which is in the
// actor's constructor.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitLambdaCaptureValueCantReturn)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U64 =>\n"
    "    let a = object\n"
    "      let g: {(): U64} val =\n"
    "        {()(k: U64 = if c then return 1 else 2 end): U64 => k}\n"
    "      be go() => None\n"
    "    end\n"
    "    0";

  const char* errs[] = {
    "return must occur in a method body",
    NULL};
  DO(test_expected_errors(src, "syntax", errs));
}

// A nested literal's field initialiser runs in the actor's create, so the actor
// captures the outer variable that it reads.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralReadsOuterLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let a = object\n"
    "      let o: Any val = object val\n"
    "        let y: U64 = n\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralMethodNestedLiteralFieldInitReadsOuterLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let a = object\n"
    "      fun get(): Any ref =>\n"
    "        object\n"
    "          let y: U64 = n\n"
    "        end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// A bare eq in a nested literal's field initialiser names an outer variable, as
// one written directly in the method does. It isn't the eq that a literal
// without fields gets.
TEST_F(LambdaTest, ObjectLiteralMethodNestedLiteralFieldInitCallsOuterEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let eq = {(x: Any tag): U8 => 7}\n"
    "    let a = object\n"
    "      fun direct(): U8 => eq(this)\n"
    "    end\n"
    "    let b = object\n"
    "      fun nested(): Any ref =>\n"
    "        object\n"
    "          let y: U8 = eq(this)\n"
    "        end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralConsumesOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any val = object val\n"
    "        let y: Buf val = consume x\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralReadsThenConsumesOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let n: U64 = x.size()\n"
    "        let y: Buf iso = consume x\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitActorsNestedTwiceConsumeOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        let p: Any tag = object\n"
    "          let y: Buf iso = consume x\n"
    "          be go() => None\n"
    "        end\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeOuterLocalANestedLiteralConsumes)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let y: Buf iso = consume x\n"
    "      end\n"
    "      let z: Buf iso = consume x\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 12, 32));
}

// The nested literal's `h` is its own field, so its `h.b` isn't the field that
// the first initialiser consumes.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralConsumesFieldOfItsOwnRoot)
{
  const char* src =
    "class Buf\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.b = (object\n"
    "      let x: Buf iso = consume h.b\n"
    "      let o: Any ref = object\n"
    "        let h: Holder = Holder\n"
    "        let n: U64 = (h.b = Same(consume h.b); 1)\n"
    "      end\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

// A name can be an earlier field of any of the literals around it, not only the
// innermost one.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralCantConsumeOuterLiteralsField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let x: Buf iso = recover Buf end\n"
    "      let o: Any ref = object\n"
    "        let y: Buf iso = consume x\n"
    "      end\n"
    "      be go() => None\n"
    "    end\n"
    "    x.size()";

  const char* errs[] = {
    "can't consume a let or embed field",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralCantConsumeMiddleLiteralsField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let x: Buf iso = recover Buf end\n"
    "        let p: Any ref = object\n"
    "          let y: Buf iso = consume x\n"
    "        end\n"
    "      end\n"
    "      be go() => None\n"
    "    end\n"
    "    x.size()";

  const char* errs[] = {
    "can't consume a let or embed field",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralConsumesOuterInitsLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref =\n"
    "        (let x: Buf iso = recover Buf end\n"
    "        object let y: Buf iso = consume x end)\n"
    "      be go() => None\n"
    "    end\n"
    "    x.size()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedActorEmbedsConsumedOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Cell\n"
    "  let _b: Buf iso\n"
    "  new create(b: Buf iso) => _b = consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        embed c: Cell = Cell(consume x)\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitsConsumeOuterRootAndNestedLiteralItsField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let n: U64 = (h.b = Same(consume h.b); 1)\n"
    "      end\n"
    "      let y: Holder iso = consume h\n"
    "      be go() => None\n"
    "    end\n"
    "    let i: Holder iso = recover Holder end\n"
    "    let b = object\n"
    "      let n: U64 = (i.b = Same(consume i.b); 1)\n"
    "      let o: Any ref = object\n"
    "        let y: Holder iso = consume i\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedLiteralFieldInitReadsOuterLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let f = {(): Any ref => object let y: U64 = n end}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralMethodCantUseOuterLocalANestedLiteralConsumes)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object let y: Buf iso = consume x end\n"
    "      be go() => x.size()\n"
    "    end";

  const char* errs[] = {
    "cannot capture \"x\", a field initialiser of this object literal "
      "consumes it",
    NULL};
  DO(test_errors_at(src, errs, 10, 18));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralCantReadRefOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf ref = Buf\n"
    "    let a = object\n"
    "      let o: Any ref = object let y: Buf = x end\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  DO(test_errors_at(src, "verify", errs, 9, 44));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesFieldOfTupleElement)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: (Holder, U8) = (Holder, 1)\n"
    "    t._1.b = Same(recover Buf end)\n"
    "    t._1.b = (object\n"
    "      let y: Buf iso = consume t._1.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)\n"
    "    t._1.b = (object\n"
    "      let o: Any ref = object let y: Buf iso = consume t._1.b end\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

// The flag has the name of an outer variable that the literal can't capture.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedActorIfdefFlagIsNotAVariable)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let debug: Buf ref = Buf\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        let y: U64 = ifdef debug or linux then 1 else 2 end\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedActorReadsLocalsInIfdefBranches)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let m: U64 = 4\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        let y: U64 = ifdef debug then n else m end\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  LiteralBodiesReadLocalsInIfdefBranches)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let m: U64 = 4\n"
    "    let a = object fun f(): U64 => ifdef debug then n else m end end\n"
    "    let b = {(): U64 => ifdef debug then n else m end}";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ObjectLiteralMethodNestedLiteralFieldInitCallsOwnEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      fun nested(): Any ref => object let y: Bool = eq(this) end\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// The first use of `n` in the text is in `k`, between the two overloads of `f`.
TEST_F(LambdaTest, ObjectLiteralCaptureInMethodBetweenOverloads)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let a = object\n"
    "      fun f[B: Any val](x: B): U64 => 1\n"
    "      fun k(): Any val => {()(n): U64 => n} val\n"
    "      fun f[B: Any val](x: B): U64 iftype B <: U64 => n\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// The first use of `n` in the text is in the guard, before the body that both
// cases share.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCaptureInGuardOfSharedCaseBody)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let a = object\n"
    "      let y: U64 =\n"
    "        match U64(5)\n"
    "        | 1\n"
    "        | 5 if {()(n): Bool => n > 2}() => n\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralUndefinedName)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let y: U64 = q\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't find declaration of 'q'",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralConsumesFieldOfOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Holder\n"
    "    h.b = (object\n"
    "      let o: Any ref = object\n"
    "        let y: Buf iso = consume h.b\n"
    "      end\n"
    "      be go() => None\n"
    "    end; recover Buf end)\n"
    "    h.b = (object\n"
    "      let o: Any tag = object\n"
    "        let y: Buf iso = consume h.b\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

// The `x` that the nested literal consumes is its own earlier field, so the
// outer `x` stays usable after the literal.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralCantConsumeItsEarlierField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let x: Buf iso = recover Buf end\n"
    "        let y: Buf iso = consume x\n"
    "      end\n"
    "      be go() => None\n"
    "    end\n"
    "    x.size()";

  const char* errs[] = {
    "can't consume a let or embed field",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// Each `x` consumed is a local of the nested initialiser, so the outer `x`
// stays usable after the literal.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralConsumesItsOwnLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let y: Buf iso = (let x: Buf iso = recover Buf end; consume x)\n"
    "      end\n"
    "      let p: Any tag = object\n"
    "        let y: Buf iso = (let x: Buf iso = recover Buf end; consume x)\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end\n"
    "    x.size()";

  DO(test_compile(src, "verify"));
}

// A nested actor literal's methods, declared or inherited, are visible in its
// field initialisers. The outer variables can't be captured: they are ref.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedActorMethodIsNotAnOuterVariable)
{
  const char* src =
    "trait T\n"
    "  fun tag m(): U64 => 3\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m: String ref = String\n"
    "    let n: String ref = String\n"
    "    let a = object\n"
    "      let o: Any tag = object is T\n"
    "        let y: U64 = m()\n"
    "        let z: U64 = n()\n"
    "        fun tag n(): U64 => 4\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// A nested literal that isn't an actor has its field initialisers outside its
// class, so its method `x` doesn't hide the outer variable.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitNestedLiteralMethodIsNotVisible)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        let y: Buf iso = consume x\n"
    "        fun x(): U64 => 4\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// A nested literal's methods run later, so a consume in one isn't a consuming
// capture.
TEST_F(LambdaTest, ActorObjectLiteralNestedLiteralMethodCantConsumeOuterLocal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any ref = object\n"
    "        fun ref y() => let z: Buf iso = consume x\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
    "expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

// The actor has all of `h`, so `h.b` is a field of its own parameter. The
// assignment inside the initialiser gives that field a new value.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesFieldThenItsOuterRoot)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    let a = object\n"
    "      let y: Holder iso =\n"
    "        (h.b = Same(consume h.b); consume h)\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitsConsumeOuterRootAfterItsField)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    let a = object\n"
    "      let n: U64 = (h.b = Same(consume h.b); 1)\n"
    "      let y: Holder iso = consume h\n"
    "      be go() => None\n"
    "    end\n"
    "    h.b.size()";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 19, 5));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitsCantConsumeFieldAfterItsOuterRoot)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    let a = object\n"
    "      let y: Holder iso = consume h\n"
    "      let n: U64 = (h.b = Same(consume h.b); 1)\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 16, 40));
  DO(test_first_info_at("'h' is consumed here", 15, 27));
}

// `consume h.b` takes a field of the actor's parameter, so the assignment
// around the literal doesn't give that field a new value.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeFieldOfCaptureWithoutReassign)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    h.b = (object\n"
    "      let x: Buf iso = consume h.b\n"
    "      let y: Holder iso = consume h\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedActorConsumesFieldThenItsOuterRoot)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Holder\n"
    "  var b: Buf iso = recover Buf end\n"
    "\n"
    "primitive Same\n"
    "  fun apply(b: Buf iso): Buf iso^ => consume b\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder iso = recover Holder end\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        let y: Holder iso = (h.b = Same(consume h.b); consume h)\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// The first use of `n` is in the initialiser, although a method uses it too.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedLiteralReadsLocalAMethodUses)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        let y: U64 = n\n"
    "        be go() => None\n"
    "      end\n"
    "      let p: Any val = {()(n): U64 => n}\n"
    "      be go() => foo(n)\n"
    "      fun foo(x: U64) => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitNestedActorCantConsumeOuterLocalTwice)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let o: Any tag = object\n"
    "        let y: Buf iso = consume x\n"
    "        let z: Buf iso = consume x\n"
    "        be go() => None\n"
    "      end\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_errors_at(src, "verify", errs, 11, 34));
  DO(test_first_info_at("'x' is consumed here", 10, 26));
}

// A consumed field has the capability that its origin gives it, as in the
// argument to a named actor's constructor.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesFieldThroughIsoOrTrnOrigin)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Keys\n"
    "  var r: Buf ref = Buf\n"
    "  var t: Buf trn = recover Buf end\n"
    "  var b: Buf box = Buf\n"
    "\n"
    "primitive New\n"
    "  fun apply(a: Any tag): Buf iso^ => recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: Keys iso = recover Keys end\n"
    "    i.r = New(object\n"
    "      let x: Buf tag = consume i.r\n"
    "      be go() => None\n"
    "    end)\n"
    "    i.t = New(object\n"
    "      let x: Buf val = consume i.t\n"
    "      be go() => None\n"
    "    end)\n"
    "    let t: Keys trn = recover Keys end\n"
    "    t.t = New(object\n"
    "      let x: Buf val = consume t.t\n"
    "      be go() => None\n"
    "    end)";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeRefFieldThroughTrnOrigin)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Keys\n"
    "  var r: Buf ref = Buf\n"
    "  var t: Buf trn = recover Buf end\n"
    "  var b: Buf box = Buf\n"
    "\n"
    "primitive New\n"
    "  fun apply(a: Any tag): Buf iso^ => recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: Keys trn = recover Keys end\n"
    "    k.r = New(object\n"
    "      let x: Buf tag = consume k.r\n"
    "      be go() => None\n"
    "    end)";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantConsumeBoxFieldThroughRefOrigin)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Keys\n"
    "  var r: Buf ref = Buf\n"
    "  var t: Buf trn = recover Buf end\n"
    "  var b: Buf box = Buf\n"
    "\n"
    "primitive New\n"
    "  fun apply(a: Any tag): Buf iso^ => recover Buf end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: Keys ref = recover Keys end\n"
    "    k.b = New(object\n"
    "      let x: Buf tag = consume k.b\n"
    "      be go() => None\n"
    "    end)";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitLambdaCapturesOuterLocal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U64 = 3\n"
    "    let a = object\n"
    "      let f: {(): U64} val = {(): U64 => n}\n"
    "      be go() => None\n"
    "    end";

  TEST_COMPILE(src);
}

// A capture is an alias, and an alias of an iso can't be read.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitCantReadIsoOuterLocalWithoutConsume)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 = b.size()\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "receiver type is not a subtype of target type",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// The code of a literal is only for the builds that the ifdef around the
// literal is for.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitFFICallUsesEnclosingIfdef)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef linux then\n"
    "      let a = object\n"
    "        let p: I32 = @f()\n"
    "        be go() => None\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralMethodFFICallUsesEnclosingIfdef)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef linux then\n"
    "      let a = object\n"
    "        be go() => @f()\n"
    "      end\n"
    "      let o = object\n"
    "        fun go(x: I32 = @f()): I32 => x\n"
    "      end\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaFFICallUsesEnclosingIfdefElse)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef not linux then None\n"
    "    else\n"
    "      let a = {(): I32 => @f()}\n"
    "      let b = @{(): I32 => @f()}\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, NestedLambdaFFICallUsesEnclosingIfdef)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef linux then\n"
    "      let a = {(): I32 =>\n"
    "        let b = {(): I32 => ifdef debug then @f() else @f() end}\n"
    "        b()\n"
    "      }\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, IfdefInLambdaCanRepeatEnclosingIfdef)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef linux then\n"
    "      let a = {(): I32 => ifdef linux then @f() else 0 end}\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, IfdefInLambdaCanContradictEnclosingIfdef)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "use @g[I32]() if windows\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef linux then\n"
    "      let a = {(): I32 =>\n"
    "        ifdef windows then\n"
    "          let b = {(): I32 => @g()}\n"
    "          b()\n"
    "        elseif osx then\n"
    "          0\n"
    "        else\n"
    "          @f()\n"
    "        end\n"
    "      }\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaFFICallNotDeclaredForEnclosingIfdef)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef windows then\n"
    "      let a = {(): I32 => @f()}\n"
    "    end\n";

  const char* errs[] = {
    "No FFI declaration found for '@f' in config: windows",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, LambdaInEachIfdefBranchUsesItsOwnDeclaration)
{
  const char* src =
    "use @f[I32]() if linux\n"
    "use @f[I32](x: I32) if not linux\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ifdef linux then\n"
    "      let a = {(): I32 => @f()}\n"
    "    else\n"
    "      let a = {(): I32 => @f(1)}\n"
    "    end\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesInferredAndUnionTrnAsVal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b = recover trn Buf end\n"
    "    let u: (Buf trn | None) = recover trn Buf end\n"
    "    let a = object\n"
    "      let v: Buf val = consume b\n"
    "      let w: (Buf val | None) = consume u\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitConsumesTrnOfTypeParameterTypeAsVal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Buf trn](x: A) =>\n"
    "    let a = object\n"
    "      let v: Buf val = consume x\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesTrnBehindTypeAliasAsVal)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "type MaybeBuf is (Buf trn | None)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: MaybeBuf = recover trn Buf end\n"
    "    let a = object\n"
    "      let x: (Buf val | None) = consume b\n"
    "      be go() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// Only a trn itself becomes a val. An alias of a trn doesn't.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantConsumeAliasOfTrn)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf trn = recover Buf end\n"
    "    let y = b\n"
    "    let a = object\n"
    "      let v: Buf val = consume y\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "this parameter must be sendable (iso, val or tag)",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumedTrnTypeArgumentStaysTrn)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class G[A]\n"
    "  new create() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let xs: G[Buf trn] iso = recover G[Buf trn] end\n"
    "    let a = object\n"
    "      let v: G[Buf val] iso = consume xs\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "right side must be a subtype of left side",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A path can be longer, can start at a field of the enclosing object, and can
// have a capability. A trn field goes over as a val.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumesDeeperFieldPaths)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Inner\n"
    "  var b: Buf iso = recover Buf end\n"
    "  var t: Buf trn = recover Buf end\n"
    "\n"
    "class Outer\n"
    "  var i: Inner = Inner\n"
    "\n"
    "class C\n"
    "  var _h: Inner = Inner\n"
    "\n"
    "  fun ref g() =>\n"
    "    let o = Outer\n"
    "    o.i.b = (object\n"
    "      let t: Buf iso = consume o.i.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)\n"
    "    _h.b = (object\n"
    "      let t: Buf val = consume val _h.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)\n"
    "    _h.t = (object\n"
    "      let t: Buf val = consume _h.t\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

// `this` in a field initialiser is the new actor, so this path isn't from an
// outer variable.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantConsumeItsOwnFieldThroughThis)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      var x: Buf iso = recover Buf end\n"
    "      let y: Buf iso = consume this.x\n"
    "      be go() => None\n"
    "    end";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// `h` in the first initialiser is its own local. `h.b` in the second is the
// outer variable's field.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumedPathAndLocalOfSameRoot)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Inner\n"
    "  var b: Buf iso = recover Buf end\n"
    "  var t: Buf trn = recover Buf end\n"
    "\n"
    "class Outer\n"
    "  var i: Inner = Inner\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Inner\n"
    "    h.b = (object\n"
    "      let n: U64 = (let h: Buf iso = recover Buf end; h.size())\n"
    "      let t: Buf iso = consume h.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  DO(test_compile(src, "verify"));
}

// A method that the literal inherits is visible in a field initialiser, so
// `x` here isn't the outer variable.
TEST_F(LambdaTest,
  ActorObjectLiteralFieldInitInheritedMethodIsNotAnOuterVariable)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Inner\n"
    "  var b: Buf iso = recover Buf end\n"
    "  var t: Buf trn = recover Buf end\n"
    "\n"
    "class Outer\n"
    "  var i: Inner = Inner\n"
    "\n"
    "trait tag T\n"
    "  fun tag x(): U64 => 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x = Inner\n"
    "    x.b = (object is T\n"
    "      let t: Buf iso = consume x.b\n"
    "      be go() => None\n"
    "    end; recover Buf end)";

  const char* errs[] = {
    "consuming a field is only allowed if it is reassigned in the same "
      "expression",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralsCantConsumeTheSameFieldPath)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "class Inner\n"
    "  var b: Buf iso = recover Buf end\n"
    "  var t: Buf trn = recover Buf end\n"
    "\n"
    "class Outer\n"
    "  var i: Inner = Inner\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h = Inner\n"
    "    h.b = (\n"
    "      object\n"
    "        let t: Buf iso = consume h.b\n"
    "        be go() => None\n"
    "      end\n"
    "      object\n"
    "        let u: Buf iso = consume h.b\n"
    "        be go() => None\n"
    "      end\n"
    "      recover Buf end)";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
  DO(check_error_info(0, 21, 35, "'h.b' is consumed here", 17, 26));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCapturePartlyDefinedLocal)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    var s: U64\n"
    "    if c then s = 1 end\n"
    "    let a = object\n"
    "      let n: U64 = s\n"
    "      be go() => None\n"
    "    end\n"
    "    s = 2";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureLocalConsumedInBranch)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    var s: U64 = 1\n"
    "    if c then let z: U64 = consume s end\n"
    "    let a = object\n"
    "      let n: U64 = s\n"
    "      be go() => None\n"
    "    end\n"
    "    s = 2";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCaptureLocalUndefinedInLoop)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    var s: U64\n"
    "    while c do\n"
    "      let a = object\n"
    "        let n: U64 = s\n"
    "        be go() => None\n"
    "      end\n"
    "      s = 1\n"
    "    end\n"
    "    s = 2";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitConsumeOfItsOwnVarIsNotACapture)
{
  const char* src =
    "class Buf\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Buf iso = recover Buf end\n"
    "    let a = object\n"
    "      let n: U64 =\n"
    "        (var b: Buf iso = recover Buf end; let t = consume b; t.size())\n"
    "      be go() => None\n"
    "    end\n"
    "    b.size()";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantCallEnclosingMethod)
{
  const char* src =
    "class C\n"
    "  fun helper(): U64 => 1\n"
    "\n"
    "  fun f() =>\n"
    "    let a = object\n"
    "      let n: U64 = helper()\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "cannot capture \"helper\", can only capture fields, parameters and "
      "local variables",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A method of the literal is visible in a field initialiser, wherever it is
// written, and an outer variable of the same name isn't captured.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCallsMethodsOfTheLiteral)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ping: U64 = 1\n"
    "    let a = object\n"
    "      let x: U64 = helper()\n"
    "      let y: None = ping()\n"
    "      fun tag helper(): U64 => 7\n"
    "      be ping() => None\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantContinueLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while true do\n"
    "      let a = object\n"
    "        let x: U64 = if true then continue else 1 end\n"
    "        be show() => None\n"
    "      end\n"
    "    end";

  const char* errs[] = {
    "must be in a loop",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

// A field initialiser isn't in a method body, as in a named actor.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantReturn)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool): U64 =>\n"
    "    let a = object\n"
    "      let x: U64 = if c then return 1 else 2 end\n"
    "      be show() => None\n"
    "    end\n"
    "    0";

  const char* errs[] = {
    "return must occur in a method body",
    NULL};
  DO(test_expected_errors(src, "syntax", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitCantReturnWithoutValue)
{
  const char* src =
    "primitive P\n"
    "  fun f(c: Bool) =>\n"
    "    let a = object\n"
    "      let x: U64 = if c then return else 2 end\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "return must occur in a method body",
    NULL};
  DO(test_expected_errors(src, "syntax", errs));
}

// A return in a lambda or a method written in the initialiser is in a method
// body.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitLambdaCanReturn)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let a = object\n"
    "      let g: {(Bool): U64} val =\n"
    "        {(c: Bool): U64 => if c then return 1 end; 2}\n"
    "      be show() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ActorObjectLiteralDeclaredConstructorAssignsLetFieldTwice)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let n: I32 = 0\n"
    "      new make() => n = 1\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "can't assign to let field 'n' more than once",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(LambdaTest, ActorObjectLiteralDeclaredConstructorSetsFieldFromInit)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let n: I32 = 7\n"
    "      new make() => None\n"
    "      be show() => let m: I32 = n\n"
    "    end\n"
    "    a.make().show()";

  DO(test_compile(src, "ir"));
}

// A type parameter that only a field initialiser's expression uses is a type
// parameter of the actor.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitUsesMethodTypeParameter)
{
  const char* src =
    "class G[A]\n"
    "  new create() => None\n"
    "  fun size(): U64 => 0\n"
    "\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    let a = object\n"
    "      let n: U64 = G[A].size()\n"
    "      be show() => None\n"
    "    end";

  DO(test_compile(src, "verify"));
}

// A bare eq in a lambda in a field initialiser that names an outer variable
// calls that, not the lambda's own eq.
TEST_F(LambdaTest, ActorObjectLiteralFieldInitLambdaCallsOuterEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let eq = {(x: Any tag): U8 => 7}\n"
    "    let a = object\n"
    "      let p: {(): U8} val = {(): U8 => eq(this)}\n"
    "      be show() => None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ActorObjectLiteralFieldInitLocalCantShareFieldName)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      let x: U64 = (let y: U64 = 1; y)\n"
    "      let y: U64 = 2\n"
    "      be show() => None\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'y'",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, StatelessIsoAndTrnLambdasAllowEqAndNeLocals)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f_iso = {()(_: U8 = (let eq: U8 = 1; let ne: U8 = 2; ne))\n"
    "      : U8 => 3} iso\n"
    "    let f_trn = {()(_: U8 = (let eq: U8 = 1; let ne: U8 = 2; ne))\n"
    "      : U8 => 4} trn\n"
    "    f_iso()\n"
    "    f_trn()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ThisDotEarlierLiteralFieldRejected)
{
  const char* src =
    "class C\n"
    "  let outer_field: U8 = 1\n"
    "  fun run() =>\n"
    "    let o = object\n"
    "      let lit_field: U8 = 2\n"
    "      let b: U8 = this.lit_field\n"
    "    end";

  const char* errs[] = {
    "can't find declaration of 'lit_field'",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, CopiedDefaultArgWithMixedCaseLocalRemapsNocaseDef)
{
  const char* src =
    "primitive Target\n"
    "  fun box f(a: U8, b: U8 = (let nAm: U8 = 1; nAm)): (U8, U8) => (a, b)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let nam: U8 = 10\n"
    "    let p = Target~f(3)\n"
    "    p()\n"
    "    nam";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest,
  LambdaBodyNestedObjectMethodCapturesUnsetFieldFromTwoLevelsOutRejected)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): Any =>\n"
    "      object\n"
    "        fun get(): U8 => x\n"
    "      end\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {
    "can't capture field \"x\" before it's initialized", NULL};
  DO(test_errors_at(src, "verify", errs, 6, 26));
}

TEST_F(LambdaTest, LambdaBodyNestedObjectMethodShadowsUninitializedFieldAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      let o = object\n"
    "        fun x(): U8 => 42\n"
    "        fun y(): U8 => x()\n"
    "      end\n"
    "      o.y()\n"
    "    }\n"
    "    x = f()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => Foo";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaBodyLetShadowsUninitializedFieldAllowed)
{
  // From issue #7034.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 => let x: U8 = 1; x}\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyVarShadowsUninitializedFieldAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 => var x: U8 = 1; x = 2; x}\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyMatchCaptureShadowsUninitializedFieldAllowed)
{
  // From issue #7034.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(y: U8): U8 => match y | let x: U8 => x end}\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyTupleLocalsShadowUninitializedFieldAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 => (let x: U8, var y: U8) = (1, 2); x}\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyForNameShadowsUninitializedFieldAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(xs: Array[U8] box): U8 =>\n"
    "      for x in xs.values() do return x end\n"
    "      0\n"
    "    }\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyWithNameShadowsUninitializedFieldAllowed)
{
  const char* src =
    "class D\n"
    "  new create() => None\n"
    "  fun dispose() => None\n"
    "  fun ok(): Bool => true\n"
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): Bool => with x = D do x.ok() end}\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedObjectFieldInitLocalShadowsUninitializedFieldAllowed)
{
  // From issue #7397.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      let o = object\n"
    "        let y: U8 = (let x: U8 = 1; x)\n"
    "      end\n"
    "      o.y\n"
    "    }\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedObjectMethodLocalShadowsUninitializedFieldAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      object\n"
    "        fun get(): U8 => let x: U8 = 1; x\n"
    "      end.get()\n"
    "    }\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyFieldReadBeforeLocalOfSameNameRejected)
{
  // The local is in scope in all of the body, so the first x is a use of the
  // local before its declaration, not of the field.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 => let y: U8 = x; let x: U8 = 1; y}\n"
    "    x = 1";

  const char* errs[] = {"declaration of 'x' appears after use", NULL};
  DO(test_errors_at(src, "verify", errs, 4, 36));
}

TEST_F(LambdaTest, LambdaBodyFieldReadAfterLocalScopeEndsRejected)
{
  // The local's scope ends with the if branch, so the last x is the field. The
  // lambda captures the field x, so the lambda has a field x, and the local
  // can't reuse that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    let f = {(): U8 => if c then let x: U8 = 1; x else 0 end; x}\n"
    "    x = 1";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 4, 38));
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureAfterLocalScopeEndsRejected)
{
  // The nested lambda captures the field: the local's scope ended with the if
  // branch. So the outer lambda captures the field x too. The outer lambda has
  // a field x, and the local can't reuse that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    let f = {(): None =>\n"
    "      if c then let x: U8 = 1; x end\n"
    "      let g = {()(x): None => None}\n"
    "      None\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 5, 21));
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureAfterLocalInEarlierCaptureValueRejected)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): None =>\n"
    "      let g = {()(a: U8 = (let x: U8 = 1; 2),\n"
    "        b: {(): None} = {()(x): None => None}): None => None}\n"
    "      None\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {
    "can't capture field \"x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 6, 29));
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureOfDefinedFieldAfterLocalAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    x = 1\n"
    "    let f = {(): None =>\n"
    "      let g = {()(a: U8 = (let x: U8 = 1; 2),\n"
    "        b: {(): None} = {()(x): None => None}): None => None}\n"
    "      None\n"
    "    }";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyForIteratorReadsFieldNamedLikeForNameRejected)
{
  // The iterator expression is outside the scope of the for name. The lambda
  // captures the field x, so the lambda has a field x, and the for name can't
  // reuse that name.
  const char* src =
    "class Foo\n"
    "  let x: Array[U8]\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      for x in x.values() do return x end\n"
    "      0\n"
    "    }\n"
    "    x = Array[U8]";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 5, 11));
}

TEST_F(LambdaTest, LambdaBodyNestedObjectMethodReadsFieldNamedLikeFieldInitLocalRejected)
{
  // The local belongs to the field initialiser, so get does not use it. The
  // lambda captures the field, so a local in the lambda can't have that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      object\n"
    "        let y: U8 = (let x: U8 = 1; x)\n"
    "        fun get(): U8 => x\n"
    "      end.get()\n"
    "    }\n"
    "    x = 1";

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(LambdaTest, LambdaBodyFieldReadAfterMatchCaptureScopeEndsRejected)
{
  // The match capture's scope ends with its case, so the last x is the field.
  // The lambda captures the field x, so the lambda has a field x, and the match
  // capture can't reuse that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(y: (U8 | None)) =>\n"
    "    let f = {(): U8 =>\n"
    "      match y | let x: U8 => x end\n"
    "      x\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 5, 21));
}

TEST_F(LambdaTest, LambdaBodyFieldReadInForElseNamedLikeForNameRejected)
{
  // The else clause is outside the scope of the for name. The lambda captures
  // the field x, so the lambda has a field x, and the for name can't reuse that
  // name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(a: Array[U8]) =>\n"
    "    let f = {(): U8 => for x in a.values() do x else x end}\n"
    "    x = 1";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 4, 28));
}

TEST_F(LambdaTest, LambdaBodyWithInitialiserReadsFieldNamedLikeWithNameRejected)
{
  // The initialiser is outside the scope of the with name. The lambda captures
  // the field x, so the lambda has a field x, and the with name can't reuse
  // that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 => with x = x do 1 end}\n"
    "    x = 1";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 4, 29));
}

TEST_F(LambdaTest, LambdaBodyFieldAssignedAfterLocalScopeEndsRejected)
{
  // The local's scope ends with the if branch, so the assignment is to the
  // field. The lambda captures the field x, so the lambda has a field x, and
  // the local can't reuse that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    let f = {(): None =>\n"
    "      if c then let x: U8 = 1; x end\n"
    "      x = 5\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {"can't reuse name 'x'", NULL};
  DO(test_errors_at(src, "verify", errs, 5, 21));
}

TEST_F(LambdaTest, LambdaBodyNestedLambdaBodyReadAfterLocalScopeEndsRejected)
{
  // The outer lambda captures the field, so its own local can't have that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    let f = {(): U8 =>\n"
    "      if c then let x: U8 = 1; x end\n"
    "      let g = {(): U8 => x}\n"
    "      g()\n"
    "    }\n"
    "    x = 1";

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(LambdaTest, LambdaBodyNestedObjectMethodReadAfterLocalScopeEndsRejected)
{
  // The outer lambda captures the field, so its own local can't have that name.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create(c: Bool) =>\n"
    "    let f = {(): U8 =>\n"
    "      if c then let x: U8 = 1; x end\n"
    "      object fun get(): U8 => x end.get()\n"
    "    }\n"
    "    x = 1";

  TEST_ERRORS_1(src, "can't reuse name 'x'");
}

TEST_F(LambdaTest, LambdaBodyNestedObjectLaterFieldInitReadsFieldNamedLikeLocalRejected)
{
  // The local belongs to the initialiser of y, so the initialiser of z does not
  // use it.
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      object\n"
    "        let y: U8 = (let x: U8 = 1; x)\n"
    "        let z: U8 = x\n"
    "        fun get(): U8 => z\n"
    "      end.get()\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {
    "can't capture field \"x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 7, 21));
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureOfOwnLocalAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      let x: U8 = 3\n"
    "      let g = {()(x): U8 => x}\n"
    "      g()\n"
    "    }\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureOfOwnParamAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(x: U8): U8 =>\n"
    "      let g = {()(x): U8 => x}\n"
    "      g()\n"
    "    }\n"
    "    x = 1";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, ObjectLiteralMethodNestedCaptureOfUnsetFieldRejected)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let o = object\n"
    "      fun f() => let g = {()(x): None => None}\n"
    "    end\n"
    "    x = 1";

  const char* errs[] = {
    "can't capture field \"x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 30));
}

TEST_F(LambdaTest, ObjectLiteralMethodNestedCaptureOfSetFieldAllowed)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    x = 1\n"
    "    let o = object\n"
    "      fun f() => let g = {()(x): None => None}\n"
    "    end";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureOfConsumedLocalRejected)
{
  // s is consumed where the lambda is written. The later assignment does not
  // make the capture valid.
  const char* src =
    "class C\n"
    "class Foo\n"
    "  new create() =>\n"
    "    var s: C val = C\n"
    "    let t = consume s\n"
    "    let f = {(): None =>\n"
    "      let g = {()(s): None => None}\n"
    "      None\n"
    "    }\n"
    "    s = C";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(LambdaTest, ObjectLiteralMethodNestedCaptureOfConsumedLocalRejected)
{
  const char* src =
    "class C\n"
    "class Foo\n"
    "  new create() =>\n"
    "    var s: C val = C\n"
    "    let t = consume s\n"
    "    let o = object\n"
    "      fun f() => let g = {()(s): None => None}\n"
    "    end\n"
    "    s = C";

  TEST_VERIFY_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(LambdaTest, LambdaBodyNestedCaptureOfLocalConsumedLaterAllowed)
{
  const char* src =
    "class C\n"
    "class Foo\n"
    "  new create() =>\n"
    "    var s: C val = C\n"
    "    let f = {(): None =>\n"
    "      let g = {()(s): None => None}\n"
    "      None\n"
    "    }\n"
    "    let t = consume s";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, LambdaBodyNestedLambdaBareCaptureUninitializedFieldRejected)
{
  const char* src =
    "class Foo\n"
    "  let x: U8\n"
    "  new create() =>\n"
    "    let f = {(): U8 =>\n"
    "      let g = {()(x): U8 => x}\n"
    "      g()\n"
    "    }\n"
    "    x = 1";

  const char* errs[] = {
    "can't capture field \"x\" before it's initialized",
    NULL};
  DO(test_errors_at(src, "verify", errs, 5, 19));
}

TEST_F(LambdaTest, LambdaCaptureErrorLeavingEarlierCaptureConsumedDoesNotCrash)
{
  const char* src =
    "primitive P\n"
    "  fun apply() =>\n"
    "    let f = {()(a: String iso = recover String end,\n"
    "      b: String iso = (a = consume a)) => None}";

  const char* errs[] = {
    "can't use a consumed local or field in an expression",
    NULL};
  DO(test_expected_errors(src, "verify", errs));
  DO(check_error_info(0, 4, 24, "'a' is consumed here", 4, 28));
}

TEST_F(LambdaTest, NestedLambdaBareCaptureReferencedByLaterCaptureCompiles)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = 42\n"
    "    let outer = {(): {(): U8} =>\n"
    "      {()(x, y: U8 = x): U8 => y}\n"
    "    }\n"
    "    let inner = outer()\n"
    "    inner()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, TupleBoxedAsIntersectionInEitherOrder)
{
  const char* src =
    "interface val Empty\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: (Any val & Empty) = (U8(1), U8(2))\n"
    "    let b: (Empty & Any val) = (U8(3), U8(4))\n"
    "    let x: Any val = a\n"
    "    let y: Any val = b\n"
    "    (x, y)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, AddressOfEarlierObjectEmbedFieldInDefaultArgReportsEmbedError)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[Cell])\n"
    "\n"
    "class Cell\n"
    "  var v: U8 = 1\n"
    "\n"
    "primitive P\n"
    "  fun f(o: Any = object\n"
    "    embed a: Cell = Cell\n"
    "    let b: None = @take_ptr(addressof a)\n"
    "  end) => None";

  const char* errs[] = {
    "can't take the address of an embed field",
    NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, RecursiveLambdaOwnMethodNameShadowsUninitializedFieldAllowed)
{
  const char* src =
    "class Outer\n"
    "  var apply: U8\n"
    "  var go: U8\n"
    "  new create(flag: Bool) =>\n"
    "    let f = {(): U8 => if flag then apply() else 1 end}\n"
    "    let g = {go(): U8 => if flag then go() else 2 end}\n"
    "    let h = {()(flag): U8 =>\n"
    "      let inner = {go(): U8 => if flag then go() else 3 end}\n"
    "      inner.go()\n"
    "    }\n"
    "    apply = f()\n"
    "    go = g.go()\n"
    "    h()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => Outer(false)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralRecoverReadsSendableEarlierField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let a: U8 = 1\n"
    "      var b: U8 = 2\n"
    "      let c: U8 = recover val a + b end\n"
    "      fun get(): U8 => c\n"
    "    end\n"
    "    o.get()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ObjectLiteralRecoverRejectsNonSendableEarlierFieldAsTag)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let s: String ref = String\n"
    "      let b: String tag = recover val s end\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

TEST_F(LambdaTest, ObjectLiteralRecoverRejectsNonSendableEarlierFieldSubfield)
{
  const char* src =
    "class Holder\n"
    "  let count: U8 = 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let h: Holder ref = Holder\n"
    "      let b: U8 = recover val h.count end\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

TEST_F(LambdaTest, ObjectLiteralRecoverRejectsAssignToSendableEarlierVarField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var a: U8 = 1\n"
    "      let b: U8 = recover val a = 2 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(LambdaTest, ObjectLiteralRecoverRejectsTupleAssignToEarlierVarField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      var a: U8 = 1\n"
    "      let b: U8 = recover val (a, _) = (2, 3); 0 end\n"
    "    end";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(LambdaTest, ObjectLiteralInsideOuterRecoverCanReadNonSendableEarlierField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = recover val\n"
    "      object\n"
    "        let s: String ref = String\n"
    "        let b: String ref = s\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureRecoverReadsSendableEarlierCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(a: U8 = 1, b: U8 = recover val a end): U8 => b}\n"
    "    f()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, LambdaCaptureRecoverRejectsNonSendableEarlierCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(s: String ref = String, b: String tag = recover val s end) => b}";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

TEST_F(LambdaTest, LambdaCaptureRecoverRejectsAssignToSendableEarlierCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {()(a: U8 = 1, b: U8 = recover val a = 2 end) => b}";

  TEST_ERRORS_2(src,
    "can't assign to field of non-sendable object inside of a recover "
    "expression",
    "left side must be something that can be assigned to");
}

TEST_F(LambdaTest, ObjectLiteralRecoverRejectsNestedValLambdaCapturingNonSendableEarlierField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let s: String ref = String\n"
    "      let f: {(): String tag} val = recover val {()(s): String tag => s} val end\n"
    "    end";

  TEST_ERRORS_1(src, "this parameter must be sendable (iso, val or tag)");
}

TEST_F(LambdaTest, ObjectLiteralRecoverRejectsNestedRefLambdaCapturingNonSendableEarlierField)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let s: String ref = String\n"
    "      let x: U8 = recover val let f = {ref ()(s): String tag => s}; 0 end\n"
    "    end";

  TEST_ERRORS_1(src,
    "can't access non-sendable field of non-sendable object inside of a "
    "recover expression");
}

TEST_F(LambdaTest, PrimitiveObjectLiteralEqAndNe)
{
  const char* caps[] = {"", "tag ", "box ", "val "};

  for(const char* cap : caps)
  {
    std::string src =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let p = object " + std::string(cap) + "fun f(): U8 => 1 end\n"
      "    let a: Bool = p == p\n"
      "    let b: Bool = p != p\n"
      "    let c: Bool = p.eq(p)\n"
      "    let d: Bool = p.ne(p)";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, PrimitiveLambdaEqAndNe)
{
  const char* caps[] = {"", " tag", " box", " val"};

  for(const char* cap : caps)
  {
    std::string src =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let f = {() => None}" + std::string(cap) + "\n"
      "    let a: Bool = f == f\n"
      "    let b: Bool = f != f";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, PrimitiveObjectLiteralBareEqAndNe)
{
  const char* caps[] = {"", "tag ", "box ", "val "};

  for(const char* cap : caps)
  {
    std::string src =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let p = object " + std::string(cap) + "\n"
      "      fun f(): Bool => eq(this) and not ne(this)\n"
      "    end\n"
      "    p.f()";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, PrimitiveObjectLiteralBareEqWithDeclaredNe)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object val\n"
    "      fun f(): Bool => eq(this)\n"
    "      fun ne(that: box->Any): Bool => true\n"
    "    end\n"
    "    p.f()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralBareEqSkipsOuterMethod)
{
  const char* outers[] = {
    "primitive Outer\n",
    "class Outer\n"
    "  fun eq(that: Outer box): Bool => false\n"
  };

  for(const char* outer : outers)
  {
    std::string src = std::string(outer) +
      "  fun make(): Bool =>\n"
      "    let p = object val\n"
      "      fun f(): Bool => eq(this)\n"
      "    end\n"
      "    p.f()";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, PrimitiveLambdaBareEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = {(): Bool => eq(this)}\n"
    "    l()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInPrimitiveLiteralBareEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object val\n"
    "      fun g(): Bool =>\n"
    "        let i = object val\n"
    "          fun f(): Bool => eq(this)\n"
    "        end\n"
    "        i.f() and eq(this)\n"
    "    end\n"
    "    o.g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralWithCaptureBareEqIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let e: U64 = 3\n"
    "    let o = object val\n"
    "      fun f(): U64 => e\n"
    "      fun g(): Bool => eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_1(src, "cannot capture \"eq\", variable not defined");
}

TEST_F(LambdaTest, ObjectLiteralBareEqNextToUndefinedNameReportsBoth)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = 1\n"
    "    let o = object val\n"
    "      fun f(): Bool => eq(this) and (x == 1) and nope\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_2(src,
    "cannot capture \"nope\", variable not defined",
    "cannot capture \"eq\", variable not defined");
}

TEST_F(LambdaTest, RefObjectLiteralBareEqIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object ref\n"
    "      fun f(): Bool => eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_1(src, "cannot capture \"eq\", variable not defined");
}

TEST_F(LambdaTest, ActorObjectLiteralBareEqIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      be b() => None\n"
    "      fun tag f(): Bool => eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_1(src, "cannot capture \"eq\", variable not defined");
}

TEST_F(LambdaTest, ObjectLiteralWithFieldInPrimitiveLiteralBareEqIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object val\n"
    "      fun g(): Bool =>\n"
    "        let i = object\n"
    "          let x: U8 = 1\n"
    "          fun f(): Bool => eq(this)\n"
    "        end\n"
    "        i.f()\n"
    "    end\n"
    "    o.g()";

  TEST_ERRORS_1(src,
    "cannot capture \"eq\", can only capture fields, parameters and "
    "local variables");
}

TEST_F(LambdaTest, LambdaExplicitEqCaptureInPrimitiveLiteralIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object val\n"
    "      fun g(): Bool =>\n"
    "        let l = {()(eq): Bool => true}\n"
    "        l()\n"
    "    end\n"
    "    o.g()";

  TEST_ERRORS_1(src, "cannot capture \"eq\", variable not defined");
}

TEST_F(LambdaTest, PrimitiveObjectLiteralBareEqClashesWithUseAlias)
{
  add_module("lib", "primitive P");

  const char* src =
    "use eq = \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object val\n"
    "      fun f(): Bool => eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_1(src, "can't reuse name 'eq'");
}

TEST_F(LambdaTest, PrimitiveObjectLiteralBareEqInDefaultArgument)
{
  const char* src =
    "class C\n"
    "  fun f(eq: U8, b: Bool =\n"
    "    (object val fun g(): Bool => eq(this) end).g()): Bool => b";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralCapturingNeBareEqIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ne: U8 = 1\n"
    "    let o = object val\n"
    "      fun f(): Bool => (ne == 1) and eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_1(src, "cannot capture \"eq\", variable not defined");
}

TEST_F(LambdaTest, CapturingObjectLiteralBareEqNamingOuterMethodIsRejected)
{
  const char* src =
    "primitive Outer\n"
    "  fun make(x: U8): Bool =>\n"
    "    let p = object val\n"
    "      fun f(): Bool => eq(this) and (x == 1)\n"
    "    end\n"
    "    p.f()";

  TEST_ERRORS_1(src,
    "cannot capture \"eq\", can only capture fields, parameters and "
    "local variables");
}

TEST_F(LambdaTest, ObjectLiteralBareEqErrorsReportedOnce)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: U8 = 1\n"
    "    let o = object val\n"
    "      fun f(): Bool => eq(this) and ne(this) and (x == 1)\n"
    "    end\n"
    "    let eq = {(a: Any box): Bool => false} val\n"
    "    o.f()";

  TEST_ERRORS_2(src,
    "declaration of 'eq' appears after use",
    "cannot capture \"ne\", variable not defined");
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInPrimitiveLiteralCallsOuterEq)
{
  // The outer variable is two literals away. Both literals capture it, so
  // neither of them is a primitive with an eq of its own.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let eq = {(a: Any box): U8 => 7} val\n"
    "    let o = object val\n"
    "      fun g(): U8 =>\n"
    "        (object val fun f(): U8 => eq(this) end).f()\n"
    "    end\n"
    "    o.g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInClassLiteralCallsOuterEq)
{
  // As above, for an enclosing literal that doesn't synthesize eq.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let eq = {(a: Any box): U8 => 7} val\n"
    "    let o = object ref\n"
    "      fun g(): U8 =>\n"
    "        (object val fun f(): U8 => eq(this) end).f()\n"
    "    end\n"
    "    o.g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInCapturingLambdaCallsOuterEq)
{
  // As above, for an enclosing lambda that captures.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let eq = {(a: Any box): U8 => 7} val\n"
    "    let x: U8 = 1\n"
    "    let l = {(): U8 =>\n"
    "      x + (object val fun f(): U8 => eq(this) end).f()}\n"
    "    l()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInClassLiteralBareEq)
{
  const char* enclosing[] = {
    "    let o = object ref\n"
    "      fun g(): Bool =>\n"
    "        (object val fun f(): Bool => eq(this) end).f()\n"
    "    end\n",
    "    let x: U8 = 1\n"
    "    let l = {(): Bool =>\n"
    "      (x == 1) and (object val fun f(): Bool => eq(this) end).f()}\n"
  };

  for(const char* e : enclosing)
  {
    std::string src =
      "actor Main\n"
      "  new create(env: Env) =>\n" + std::string(e) +
      "    None";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, ObjectLiteralInClassLiteralCallsOuterNe)
{
  // As above, for ne.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ne = {(a: Any box): U8 => 7} val\n"
    "    let o = object ref\n"
    "      fun g(): U8 =>\n"
    "        (object val fun f(): U8 => ne(this) end).f()\n"
    "    end\n"
    "    o.g()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInNonCapturingCodeSkipsOuterEq)
{
  // A default argument, a bare method, a constructor and a bare lambda don't
  // capture, so the outer variable is out of reach and the inner literal
  // calls its own eq.
  const char* inner = "(object val fun f(): Bool => eq(this) end).f()";
  std::string enclosing[] = {
    "    let o = object ref\n"
    "      fun g(b: Bool = " + std::string(inner) + "): Bool => b\n"
    "    end\n",
    "    let o = object val\n"
    "      fun @g(): Bool => " + std::string(inner) + "\n"
    "    end\n",
    "    let o = object ref\n"
    "      var x: Bool = false\n"
    "      new make() => x = " + std::string(inner) + "\n"
    "    end\n",
    "    let l = @{(): Bool => " + std::string(inner) + "}\n"
  };

  for(const std::string& e : enclosing)
  {
    std::string src =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let eq = {(a: Any box): Bool => false} val\n" + e +
      "    None";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, RefObjectLiteralBareEqCallsInheritedEq)
{
  const char* src =
    "trait E\n"
    "  fun eq(that: Any box): Bool => false\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object ref is E\n"
    "      fun f(): Bool => eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralBareEqCallsInheritedEq)
{
  const char* src =
    "trait E\n"
    "  fun eq(that: Any box): Bool => false\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object val is E\n"
    "      fun f(): Bool => eq(this)\n"
    "    end\n"
    "    o.f()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralBareCallToInheritedMethod)
{
  const char* provides[] = {"T", "T2", "I", "TA", "TA2", "(T & U)", "TU",
    "TAnd[U]", "Id[T]", "Id2[T]", "TD"};

  for(const char* p : provides)
  {
    std::string src =
      "trait T\n"
      "  fun t_method(): U64 => 7\n"
      "trait T2 is T\n"
      "interface I\n"
      "  fun t_method(): U64 => 7\n"
      "trait U\n"
      "type TA is T\n"
      "type TA2 is TA\n"
      "type TU is (T & U)\n"
      "type TAnd[A] is (T & A)\n"
      "type Id[X] is X\n"
      "type Id2[X] is Id[X]\n"
      "type TD[A = T] is A\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object is " + std::string(p) + "\n"
      "      fun f(): U64 => t_method()\n"
      "    end\n"
      "    o.f()";

    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, ObjectLiteralBareCallToMethodInheritedFromOtherPackage)
{
  add_module("lib",
    "trait T\n"
    "  fun t_method(): U64 => 7");

  const char* src =
    "use l = \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object is l.T\n"
    "      fun f(): U64 => t_method()\n"
    "    end\n"
    "    o.f()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralProvidingUnknownPackageReportsCapture)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object is nope.T\n"
    "      fun f(): U64 => t_method()\n"
    "    end\n"
    "    o.f()";

  TEST_ERRORS_1(src, "cannot capture \"t_method\", variable not defined");
}

TEST_F(LambdaTest, CaptureOfUncalledMethodIsOneError)
{
  // A capture without a type gets the type of its value. That must not be the
  // function type of the method.
  for(const char* value : {"size", "this.size", "(size)", "(size, U8(1))",
    "act", "generic[U8]", "generic", "P.get", "Main.create", "a.get"})
  {
    SCOPED_TRACE(value);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun get(): U8 => 0\n"
      "interface Get\n"
      "  fun get(): U8\n"
      "interface Put\n"
      "  fun put()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun size(): USize => 0\n"
      "  fun generic[A](): USize => 0\n"
      "  be act() => None\n"
      "  fun f(a: (Get & Put)) =>\n"
      "    let g = {()(c = ") + value + ") => None}\n";

    const char* errs[] =
      {"can't reference a method without calling it", NULL};
    DO(test_expected_errors(src.c_str(), "ir", errs));
  }
}

TEST_F(LambdaTest, UncalledMethodAsInitialiserIsOneError)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = size\n"
    "    let g: USize = size\n"
    "    let h = (size, U8(1))\n"
    "  fun size(): USize => 0\n";

  const char* uncalled = "can't reference a method without calling it";
  const char* errs[] = {uncalled, uncalled, uncalled, NULL};
  DO(test_expected_errors(src, "ir", errs));
}

TEST_F(LambdaTest, AssignmentToLocalWithFailedInitialiserIsNoError)
{
  const char* values_and_errors[][2] = {
    {"this.size", "can't reference a method without calling it"},
    {"env.nope()", "couldn't find 'nope' in 'Env'"}};

  for(auto& c : values_and_errors)
  {
    SCOPED_TRACE(c[0]);
    TearDown();
    SetUp();

    std::string src = std::string("actor Main\n"
      "  new create(env: Env) =>\n"
      "    var q = ") + c[0] + "\n"
      "    q = U8(1)\n"
      "    q = 2\n"
      "  fun size(): USize => 0\n";

    TEST_ERRORS_1(src.c_str(), c[1]);
  }
}

TEST_F(LambdaTest, ObjectLiteralInheritedMethodBlocksCapture)
{
  const char* src =
    "trait T\n"
    "  fun t_method(): U64 => 7\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t_method: U64 = 3\n"
    "    let o = object is T\n"
    "      fun f(): U64 => t_method()\n"
    "    end\n"
    "    o.f()";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralInLambdaInheritedMethodIsNotUnsetField)
{
  const char* src =
    "trait T\n"
    "  fun t_method(): U64 => 7\n"
    "class C\n"
    "  let t_method: U64\n"
    "  let g: {(): U64} val\n"
    "  new create() =>\n"
    "    g = {(): U64 =>\n"
    "      (object is T fun get(): U64 => t_method() end).get()}\n"
    "    t_method = 3";

  DO(test_compile(src, "verify"));
}

TEST_F(LambdaTest, PrimitiveObjectLiteralWithTypeParamEqAndNe)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(a: A): Bool =>\n"
    "    let p = object fun g(x: A): A => x end\n"
    "    (p == p) and not (p != p)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralConstructorReturnsVal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object\n"
    "      new make() => None\n"
    "      fun val gv(): U8 => 1\n"
    "    end\n"
    "    p.make().gv()\n"
    "    let v: Any val = p.make()\n"
    "    let a: Bool = p.make() == p.make()\n"
    "    let b: Bool = p == p.make()\n"
    "    let c: Bool = p.make() == p";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralConstructorResultRejectsRefMethod)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object\n"
    "      new make() => None\n"
    "      fun ref gr(): U8 => 1\n"
    "    end\n"
    "    p.make().gr()";

  const char* errs[] = {"receiver type is not a subtype of target type", NULL};
  DO(test_errors_at(src, errs, 7, 16));
  DO(test_first_info_at("receiver type: object literal val^", 7, 11));
}

// A constructor written in an object literal that is a class keeps a class's
// defaults, whatever capability the literal has.
TEST_F(LambdaTest, ClassObjectLiteralConstructorReturnsRef)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = object\n"
    "      var x: U8 = 0\n"
    "      new make() => x = 1\n"
    "      fun ref g(): U8 => x = x + 1\n"
    "    end\n"
    "    c.make().g()\n"
    "    let v = object val\n"
    "      var x: U8 = 0\n"
    "      new make() => x = 1\n"
    "    end\n"
    "    let r: Any ref = v.make()";

  TEST_COMPILE(src);
}

// A written constructor of an iso literal is a ref constructor, so it can
// take a parameter that isn't sendable.
TEST_F(LambdaTest, IsoClassObjectLiteralConstructorTakesNonSendableParam)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let sr: String ref = String\n"
    "    let i = object iso\n"
    "      var x: U8 = 0\n"
    "      new make(s: String ref) => x = 1\n"
    "    end\n"
    "    i.make(sr)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ActorObjectLiteralConstructorReturnsTag)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      var n: U64 = 0\n"
    "      new make() => n = 0\n"
    "      be b() => n = n + 1\n"
    "      fun ref bump(): U64 => n = n + 1\n"
    "    end\n"
    "    let r = a.make()\n"
    "    r.b()\n"
    "    r.bump()";

  const char* errs[] = {"receiver type is not a subtype of target type", NULL};
  DO(test_errors_at(src, errs, 11, 11));
  DO(test_first_info_at("receiver type: object literal tag", 11, 5));
}

// Each constructor in a group takes the literal's defaults, as a constructor
// on its own does.
TEST_F(LambdaTest, ActorObjectLiteralGroupedConstructorReturnsTag)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      new make[A: Any val]() => None\n"
    "      new make[A: Any val]() iftype A <: U8 => None\n"
    "      be b() => None\n"
    "      fun ref bump(): U64 => 1\n"
    "    end\n"
    "    let r = a.make[U8]()\n"
    "    r.b()\n"
    "    r.bump()\n"
    "    let s = a.make[U16]()\n"
    "    s.b()\n"
    "    s.bump()";

  const char* errs[] = {"receiver type is not a subtype of target type",
    "receiver type is not a subtype of target type", NULL};
  DO(test_expected_errors(src, "expr", errs));
}

TEST_F(LambdaTest, PrimitiveObjectLiteralGroupedConstructorReturnsVal)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object\n"
    "      new make[A: Any val]() => None\n"
    "      new make[A: Any val]() iftype A <: U8 => None\n"
    "    end\n"
    "    let u: Any val = p.make[U8]()\n"
    "    let v: Any val = p.make[U16]()";

  TEST_COMPILE(src);
}

// An object literal has a generated create, so it can't declare one, with or
// without a guard.
TEST_F(LambdaTest, ObjectLiteralCreateRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun get(): U32 => 7\n"
    "      new create() => None\n"
    "    end";

  const char* errs[] = {"can't reuse name 'create'", NULL};
  DO(test_errors_at(src, errs, 5, 7));
}

TEST_F(LambdaTest, ObjectLiteralCreateFunctionRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun get(): U32 => 7\n"
    "      fun create(): U32 => 1\n"
    "    end";

  const char* errs[] = {"can't reuse name 'create'", NULL};
  DO(test_errors_at(src, errs, 5, 7));
}

TEST_F(LambdaTest, ObjectLiteralGuardedCreateRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](): U32 =>\n"
    "    let o = object\n"
    "      fun get(): U32 => 7\n"
    "      new create() iftype A <: U8 => None\n"
    "    end\n"
    "    o.get()";

  const char* errs[] = {"can't reuse name 'create'", NULL};
  DO(test_errors_at(src, errs, 5, 7));
}

// With a capture, the generated create has a parameter and sets a field.
TEST_F(LambdaTest, ObjectLiteralGuardedCreateWithCaptureRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A: Any val](n: U32): U32 =>\n"
    "    let o = object\n"
    "      fun get(): U32 => n\n"
    "      new create() iftype A <: U8 => None\n"
    "    end\n"
    "    o.get()";

  const char* errs[] = {"can't reuse name 'create'", NULL};
  DO(test_errors_at(src, errs, 5, 7));
}

// The method group's name is the literal's own name for its other methods, as
// a method's name is.
TEST_F(LambdaTest, ObjectLiteralMethodGroupNameClashesWithParameter)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      fun g[A: Any val](): U8 => 0\n"
    "      fun g[A: Any val](): U8 iftype A <: U8 => 2\n"
    "      fun h(g: U8): U8 => g\n"
    "    end";

  const char* errs[] = {"can't reuse name 'g'", NULL};
  DO(test_errors_at(src, errs, 6, 13));
}

TEST_F(LambdaTest, ActorObjectLiteralConstructorResultHidesFields)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object\n"
    "      var n: U64 = 0\n"
    "      new make() => n = 0\n"
    "      be b() => n = n + 1\n"
    "    end\n"
    "    let x: U64 = a.make().n";

  TEST_ERRORS_1(src, "can't read a field through object literal tag");
}

// As with a named actor, the constructor doesn't match an interface's ref
// constructor.
TEST_F(LambdaTest, ActorObjectLiteralConstructorIsNotARefConstructor)
{
  const char* src =
    "interface I\n"
    "  new make()\n"
    "  be b()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object is I\n"
    "      new make() => None\n"
    "      be b() => None\n"
    "    end";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_errors_at(src, errs, 6, 13));
  DO(test_first_info_at("tag constructor is not a subtype of ref constructor",
    7, 7));
}

TEST_F(LambdaTest, PrimitiveObjectLiteralConstructorWithTypeParam)
{
  const char* src =
    "class C[A: Any val]\n"
    "  fun f(): Bool =>\n"
    "    let p = object\n"
    "      new make() => None\n"
    "      fun g(x: A): A => x\n"
    "    end\n"
    "    p.make() == p\n"
    "  fun h(x: A) =>\n"
    "    let a = object\n"
    "      new make() => None\n"
    "      be b(y: A) => None\n"
    "    end\n"
    "    a.make().b(x)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralAsMatchPattern)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object fun f(): U8 => 1 end\n"
    "    let f = {() => None}\n"
    "    let x: Any val = f\n"
    "    let r: U8 = match x | p => 1 | f => 3 else 2 end";

  TEST_COMPILE(src);
}

// As with a named primitive, the operand has to be a val.
TEST_F(LambdaTest, PrimitiveObjectLiteralAsMatchPatternRejectsRefOperand)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object fun f(): U8 => 1 end\n"
    "    let x: Any ref = C\n"
    "    match x | p => None end";

  TEST_ERRORS_1(src,
    "this capture violates capabilities, because the match would need to "
    "differentiate by capability at runtime instead of matching on type "
    "alone");
}

TEST_F(LambdaTest, ObjectLiteralConstructorMatchesInterfaceConstructor)
{
  const char* src =
    "interface IA\n"
    "  new tag make()\n"
    "  be b()\n"
    "interface IP\n"
    "  new val make()\n"
    "  fun f(): U8\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = object is IA\n"
    "      new make() => None\n"
    "      be b() => None\n"
    "    end\n"
    "    let p = object is IP\n"
    "      new make() => None\n"
    "      fun f(): U8 => 1\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, PrimitiveObjectLiteralConstructorIsNotARefConstructor)
{
  const char* src =
    "interface I\n"
    "  new make()\n"
    "  fun f(): U8\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p = object is I\n"
    "      new make() => None\n"
    "      fun f(): U8 => 1\n"
    "    end";

  const char* errs[] = {"type does not implement its provides list", NULL};
  DO(test_errors_at(src, errs, 6, 13));
  DO(test_first_info_at("val constructor is not a subtype of ref constructor",
    7, 7));
}

TEST_F(LambdaTest, PrimitiveObjectLiteralInTraitMethodEqAndNe)
{
  const char* src =
    "trait T\n"
    "  fun f(): Bool =>\n"
    "    let p = object fun g(): U8 => 1 end\n"
    "    (p == p) and not (p != p)\n"
    "class C is T";

  TEST_COMPILE(src);
}

// A bare lambda, a partial application and __loc are not primitives a user
// wrote, so they get no eq and ne.
TEST_F(LambdaTest, BareLambdaHasNoEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = @{() => None}\n"
    "    f == f";

  TEST_ERRORS_1(src, "couldn't find 'eq' in anonymous type");
}

TEST_F(LambdaTest, LambdaInBareLambdaKeepsEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = @{(): Bool => let g = {() => None}; g == g}";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, BareLambdaLocalStillClashesWithApply)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = @{(): U8 => let apply: U8 = 1; apply}";

  TEST_ERRORS_1(src, "can't reuse name 'apply'");
}

TEST_F(LambdaTest, PartialApplicationOfBareMethodHasNoEq)
{
  const char* src =
    "class C\n"
    "  fun @bm(eq: U8): U8 => eq\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    let f = c~bm()\n"
    "    f != f";

  TEST_ERRORS_1(src, "couldn't find 'ne' in anonymous type");
}

TEST_F(LambdaTest, CaptureFreePartialApplicationHasNoEq)
{
  const char* src =
    "class C\n"
    "  new create(x: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = C~create()\n"
    "    f == f";

  TEST_ERRORS_1(src, "couldn't find 'eq' in anonymous type");
}

TEST_F(LambdaTest, LocationHasNoEq)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    __loc == __loc";

  TEST_ERRORS_1(src, "couldn't find 'eq' in anonymous type");
}

// A value pattern needs eq.
TEST_F(LambdaTest, LocationAsMatchPatternIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Any val = None\n"
    "    match x | __loc => None end";

  TEST_ERRORS_2(src, "couldn't find 'eq' in anonymous type",
    "this pattern element doesn't support structural equality");
}

TEST_F(LambdaTest, LocationAsMatchPatternIsRejectedBesideEqAlias)
{
  const char* src =
    "use eq = \"builtin\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Any val = None\n"
    "    match x | __loc => None end";

  TEST_ERRORS_2(src, "couldn't find 'eq' in anonymous type",
    "this pattern element doesn't support structural equality");
}

TEST_F(LambdaTest, LocationInTupleMatchPatternIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (Any val, U8) = (None, 1)\n"
    "    match x | (__loc, let y: U8) => None end";

  TEST_ERRORS_2(src, "couldn't find 'eq' in anonymous type",
    "this pattern element doesn't support structural equality");
}

TEST_F(LambdaTest, CaptureFreePartialApplicationAsMatchPatternIsRejected)
{
  const char* src =
    "class C\n"
    "  new create(x: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Any val = None\n"
    "    let g = C~create()\n"
    "    match x | g => None end";

  TEST_ERRORS_2(src, "couldn't find 'eq' in anonymous type",
    "this pattern element doesn't support structural equality");
}

// The bare type is rejected before the pattern needs an eq.
TEST_F(LambdaTest, BareLambdaAsMatchPatternIsRejected)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Any val = None\n"
    "    let f = @{() => None}\n"
    "    match x | f => None end";

  TEST_ERRORS_1(src, "a match pattern cannot have a bare type");
}

TEST_F(LambdaTest, PrimitiveWithEqConstructorAsMatchPatternIsRejected)
{
  const char* src =
    "primitive P\n"
    "  new eq() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Any val = None\n"
    "    match x | P.eq() => None end";

  TEST_ERRORS_1(src, "eq is not a function on this pattern element");
}

TEST_F(LambdaTest, NeParamsDontClashWithCompilerMadePrimitives)
{
  const char* src =
    "class C\n"
    "  new create(ne: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = C~create()\n"
    "    let g = @{(ne: U32): U32 => ne}";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, EqAndNeNamesDontClashWithCompilerMadePrimitives)
{
  const char* src =
    "use ne = \"builtin\"\n"
    "class C\n"
    "  new create(eq: U8) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = C~create()\n"
    "    let l = __loc\n"
    "    let g = @{(eq: U32): U32 => eq}";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, AliasesDontClashWithNamesTheCompilerMade)
{
  // A trait, because a type with a `create` can't be in a file that has an
  // alias with that name.
  for(const char* alias : {"create", "cREATE", "file", "line", "pos",
    "type_name", "method_name", "mETHOD_NAME"})
  {
    for(const char* expr : {"__loc", "f()", "@{(x: U8): U8 => x}",
      "@{(): U8 => 0}"})
    {
      TearDown();
      SetUp();
      add_source_loc_to_builtin();
      std::string src = std::string("use ") + alias + " = \"builtin\"\n"
        "trait T\n"
        "  fun f(loc: SourceLoc = __loc) => None\n"
        "  fun g() => " + expr + "\n";
      SCOPED_TRACE(src);
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(LambdaTest, BareLambdaCanUseTheNameCreate)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = @{(create: U32): U32 => create}\n"
    "    let g = @{(): U32 => let create: U32 = 1; create}\n"
    "    let h = @{create(x: U32): U32 => x}\n"
    "    f(1)\n"
    "    g()\n"
    "    h.create(2)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, NamesInABareLambdaStillClashWithAliases)
{
  // A lambda with no method name of its own has a method called `apply`.
  std::pair<const char*, const char*> cases[] = {
    {"first", "@{(first: U8): U8 => first}"},
    {"first", "@{(): U8 => let first: U8 = 1; first}"},
    {"first", "@{first(): U8 => 1}"},
    {"apply", "@{(): U8 => 1}"}};

  for(auto& c : cases)
  {
    TearDown();
    SetUp();
    std::string src = std::string("use ") + c.first + " = \"builtin\"\n"
      "trait T\n"
      "  fun g() => " + c.second + "\n";
    std::string error = std::string("can't reuse name '") + c.first + "'";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), error.c_str());
  }
}

TEST_F(LambdaTest, CompilerMadeTypesDontMeetAConstraintWithCreate)
{
  // A bare lambda can't be a type argument at all.
  for(const char* expr : {"__loc", "C~make()"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "interface val Makeable\n"
      "  new val create()\n"
      "class C\n"
      "  new make(x: U8) => None\n"
      "primitive P\n"
      "  fun f[A: Makeable val](a: A) => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(recover val ") + expr + " end)";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "type argument is outside its constraint");
  }
}

TEST_F(LambdaTest, CompilerMadeTypesHaveNoCreate)
{
  for(const char* expr : {"__loc", "@{() => None}", "C~make()", "C~make(1)",
    "C.make(1)~get()", "C.make(1)~bare()"})
  {
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "  new make(x: U8) => None\n"
      "  fun get() => None\n"
      "  fun @bare() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let f = ") + expr + "\n"
      "    f.create()";
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "couldn't find 'create' in anonymous type");
  }
}

TEST_F(LambdaTest, TupleInLambdaTypeInsideConstraintCompiles)
{
  const char* src =
    "type Pair is (U8, U8)\n"
    "class C1[A: {((U8, U8))} val]\n"
    "  fun apply(f: A) => f((1, 2))\n"
    "class C2[A: {(): (U8, U8)} val]\n"
    "  fun apply(f: A): (U8, U8) => f()\n"
    "class C3[A: @{((U8, U8))}]\n"
    "class C4[A: @{(): (U8, U8)}]\n"
    "class C5[A: {[B = (U8, U8)](B)} val]\n"
    "class C6[A: {(@{((U8, U8))})} val]\n"
    "  fun apply(f: A, g: @{((U8, U8))}) => f(g)\n"
    "class C7[A: ({((U8, U8))} val | None)]\n"
    "class C8[A: {({((U8, U8))} val)} val]\n"
    "class C9[A: {(Pair)} val]\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C1[{((U8, U8))} val]({(p: (U8, U8)) => None})\n"
    "    C2[{(): (U8, U8)} val]({(): (U8, U8) => (1, 2)})\n"
    "    let c5 = C5[{[B = (U8, U8)](B)} val]\n"
    "    C6[{(@{((U8, U8))})} val](\n"
    "      {(g: @{((U8, U8))}) => None},\n"
    "      @{(p: (U8, U8)) => None})\n"
    "    let c7 = C7[None]\n"
    "    let c8 = C8[{({((U8, U8))} val)} val]\n"
    "    let c9 = C9[{(Pair)} val]";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ViewpointInLambdaTypeInsideConstraintAndIftypeCompiles)
{
  const char* src =
    "class C\n"
    "  fun box f_param[A: {(this->String ref)} val](\n"
    "    fn: A, s: this->String ref)\n"
    "  =>\n"
    "    fn(s)\n"
    "  fun box f_ret[A: {(): this->String ref} val](fn: A):\n"
    "    this->String ref\n"
    "  =>\n"
    "    fn()\n"
    "  fun box f_bare_param[A: @{(this->String ref)}]() => None\n"
    "  fun box f_bare_ret[A: @{(): this->String ref}]() => None\n"
    "  fun box g_bare[A]() =>\n"
    "    iftype A <: @{(this->String ref)} then None end\n"
    "  fun box g_bare_ret[A]() =>\n"
    "    iftype A <: @{(): this->String ref} then None end\n"
    "  fun box g_reg[A]() =>\n"
    "    iftype A <: {(this->String ref)} val then None end\n"
    "  fun box g_reg_ret[A]() =>\n"
    "    iftype A <: {(): this->String ref} val then None end\n"
    "  fun box h_tp[T: Con #read, A: {(T->String ref)} val]() => None\n"
    "  fun box h_tp_ret[T: Con #read, A: {(): T->String ref} val]() => None\n"
    "  fun box h_tp_def[\n"
    "    T: Con #read, A: {[B: Any #read = T->String ref](B)} val]()\n"
    "  =>\n"
    "    None\n"
    "  fun box h_tp_iftype[T: Con #read, A]() =>\n"
    "    iftype A <: @{(T->String ref)} then None end\n"
    "  fun box h_tp_iftype_def[T: Con #read, A]() =>\n"
    "    iftype A <: {[B: Any #read = T->String ref](B)} val then None end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    c.f_param[{(String ref)} val]({(s: String ref) => None}, String)\n"
    "    c.f_ret[{(): String ref} val]({(): String ref => String})\n"
    "    c.g_bare[U8]()\n"
    "    c.g_bare_ret[U8]()\n"
    "    c.g_reg[{(String ref)} val]()\n"
    "    c.g_reg_ret[{(): String ref} val]()\n"
    "    let cv: C val = recover val C end\n"
    "    cv.f_param[{(String val)} val](\n"
    "      {(s: String val) => None}, recover val String end)\n"
    "    cv.f_ret[{(): String val} val]({(): String val => \"\"})\n"
    "    cv.g_reg[{(String val)} val]()\n"
    "    cv.g_reg_ret[{(): String val} val]()\n"
    "    c.h_tp[C val, {(String val)} val]()\n"
    "    c.h_tp_ret[C val, {(): String val} val]()\n"
    "    c.h_tp_def[C val, {[B: Any #read = String val](B)} val]()\n"
    "    c.h_tp_iftype[C val, U8]()\n"
    "    c.h_tp_iftype_def[C val, {[B: Any #read = String val](B)} val]()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, OuterAndInnerConstraintCapSetsOnLambdaTypeCompile)
{
  const char* src =
    "class C1[A: {()} #read]\n"
    "class C2[A: {[B: String #read](B)} val]\n"
    "class C3[A: {[B: {()} #read](B)} val]\n"
    "class C4[A: {((U8, U8)): (U8, U8)} #read]\n"
    "class C5[A: {[B = (U8, U8)](B): (U8, U8)} #read]\n"
    "primitive P\n"
    "  fun f1[A]() =>\n"
    "    iftype A <: {()} #read then None end\n"
    "  fun f2[A]() =>\n"
    "    iftype A <: {[B: String #read](B)} val then None end\n"
    "  fun f3[A]() =>\n"
    "    iftype A <: {((U8, U8)): (U8, U8)} #read then None end\n"
    "  fun f4[A]() =>\n"
    "    iftype A <: {[B = (U8, U8)](B): (U8, U8)} #read then None end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c1 = C1[{()} val]\n"
    "    let c2 = C2[{[B: String #read](B)} val]\n"
    "    let c3 = C3[{[B: {()} #read](B)} val]\n"
    "    let c4 = C4[{((U8, U8)): (U8, U8)} box]\n"
    "    let c5 = C5[{[B = (U8, U8)](B): (U8, U8)} ref]\n"
    "    P.f1[{()} box]()\n"
    "    P.f2[{[B: String #read](B)} val]()\n"
    "    P.f3[{((U8, U8)): (U8, U8)} box]()\n"
    "    P.f4[{[B = (U8, U8)](B): (U8, U8)} val]()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, CapSetInLambdaParamInsideConstraintRejected)
{
  const char* src =
    "class C[A: {(String #read)} val]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInLambdaParamInsideIftypeRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: {(String #read)} val then None end";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInLambdaReturnInsideConstraintRejected)
{
  const char* src =
    "class C[A: {(): String #read} val]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInBareLambdaParamInsideConstraintRejected)
{
  const char* src =
    "class C[A: @{(String #read)}]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInBareLambdaParamInsideIftypeRejected)
{
  const char* src =
    "class C[A]\n"
    "  fun f() =>\n"
    "    iftype A <: @{(String #read)} then None end";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInBareLambdaReturnInsideConstraintRejected)
{
  const char* src =
    "class C[A: @{(): String #read}]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInBareLambdaReturnInsideIftypeRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: @{(): String #read} then None end";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetInLambdaDefaultTypeArgInsideConstraintRejected)
{
  const char* src =
    "class C[A: {[B: Any #read = String #read](B)} val]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_EQ(1U, err->line);
  ASSERT_EQ(36U, err->pos);
}

TEST_F(LambdaTest, CapSetInLambdaDefaultTypeArgInsideIftypeRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: {[B: Any #read = String #read](B)} val then None end";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_EQ(3U, err->line);
  ASSERT_EQ(41U, err->pos);
}

TEST_F(LambdaTest, CapSetOnNestedLambdaInParamInsideConstraintRejected)
{
  const char* src =
    "class C[A: {({()} #read)} val]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetOnNestedLambdaInReturnInsideConstraintRejected)
{
  const char* src =
    "class C[A: {(): {()} #read} val]";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, CapSetOnNestedLambdaInReturnInsideIftypeRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: {(): {()} #read} val then None end";

  const char* errs[] = {
    "a capability set can only appear in a type parameter's constraint or "
    "the right side of an iftype condition or guard", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, TupleInLambdaTypeParamConstraintInsideConstraintRejected)
{
  const char* src =
    "class C[A: {[B: (U8, U8)](B)} val]";

  const char* errs[] = {
    "tuple types can't be used as type constraints", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, TupleInLambdaTypeParamConstraintInsideIftypeRejected)
{
  const char* src =
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: {[B: (U8, U8)](B)} val then None end";

  const char* errs[] = {
    "tuple types can't be used as type constraints", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, ArrowInLambdaTypeParamConstraintInsideConstraintRejected)
{
  const char* src =
    "class C\n"
    "  fun box f[A: {[B: this->String ref](B)} val]() => None";

  const char* errs[] = {
    "arrow types can't be used as type constraints", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(2U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, ArrowInLambdaTypeParamConstraintInsideIftypeRejected)
{
  const char* src =
    "class C\n"
    "  fun box f[A]() =>\n"
    "    iftype A <: {[B: this->String ref](B)} val then None end";

  const char* errs[] = {
    "arrow types can't be used as type constraints", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(3U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, ThisViewpointInLambdaConstraintOutsideMethodRejected)
{
  const char* src =
    "class C[A: {(this->String ref)} val]";

  const char* errs[] = {
    "can only use 'this' for a viewpoint in a method", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, ThisViewpointInLambdaConstraintInRefMethodRejected)
{
  const char* src =
    "class C\n"
    "  fun ref f[A: {(this->String ref)} val]() => None";

  const char* errs[] = {
    "can only use 'this' for a viewpoint in a box function", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(2U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, OuterCapSetOnBareLambdaInConstraintHasSingleError)
{
  const char* src =
    "class C[A: @{(U8)} #read]";

  const char* errs[] = {
    "a bare lambda can only have a 'val' capability", NULL};
  DO(test_expected_errors(src, "syntax", errs));
  ASSERT_EQ(1U, errors_get_first(opt.check.errors)->line);
}

TEST_F(LambdaTest, ThisViewpointInLambdaTypeParamDefaultCompiles)
{
  const char* src =
    "interface Boxed[X]\n"
    "  fun box get(): X\n"
    "class ValBox is Boxed[String val]\n"
    "  fun box get(): String val => \"ok\"\n"
    "class RefBox is Boxed[String ref]\n"
    "  fun box get(): String ref => String\n"
    "class C\n"
    "  fun box p_val(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "  fun box p_ref(f: {ref[B: Any #read = this->String ref](): B ?} ref)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "  fun box p_tp_constraint(\n"
    "    f: {[B: Boxed[this->String ref] #read](B)} val,\n"
    "    b: Boxed[this->String ref] box)\n"
    "  =>\n"
    "    f(b)\n"
    "  fun box p_method[M: Any #read](f: {[B = this->M](): B ?} val)\n"
    "    : this->M ?\n"
    "  =>\n"
    "    f()?\n"
    "  fun box p_constraint[F: {[B = this->String ref](): B ?} val](f: F)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "  fun box p_guard[F](f: F): (this->String ref | None) => None\n"
    "  fun box p_guard[F](f: F): (this->String ref | None)\n"
    "    iftype F <: {[B = this->String ref](): B ?} val\n"
    "  =>\n"
    "    try f()? else None end\n"
    "class G[A: Any #read]\n"
    "  fun box p_entity(f: {[B = this->A](): B ?} val): this->A ? =>\n"
    "    f()?\n"
    "class FRef\n"
    "  fun ref apply[B: Any #read = String ref](): B ? => error\n"
    "class FRefVal\n"
    "  fun ref apply[B: Any #read = String val](): B ? => error\n"
    "class FVal\n"
    "  fun box apply[B = String val](): B ? => error\n"
    "class FBox\n"
    "  fun box apply[B = String box](): B ? => error\n"
    "class FRefBox\n"
    "  fun box apply[B = String ref](): B ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cr: C ref = C\n"
    "    let cv: C val = recover val C end\n"
    "    let cb: C box = cr\n"
    "    let fr: FRefBox val = recover val FRefBox end\n"
    "    let fv: FVal val = recover val FVal end\n"
    "    let fb: FBox val = recover val FBox end\n"
    "    let ftcv = object\n"
    "      fun box apply[B: Boxed[String val] #read](b: B) => None\n"
    "    end\n"
    "    let ftcr = object\n"
    "      fun box apply[B: Boxed[String ref] #read](b: B) => None\n"
    "    end\n"
    "    cv.p_tp_constraint(ftcv, ValBox)\n"
    "    cr.p_tp_constraint(ftcr, RefBox)\n"
    "    let g_val: (String val | None) = cv.p_guard[FVal val](fv)\n"
    "    let g_ref: (String ref | None) = cr.p_guard[FRefBox val](fr)\n"
    "    try\n"
    "      let sr: String ref = cr.p_val(fr)?\n"
    "      let sv: String val = cv.p_val(fv)?\n"
    "      let sb: String box = cb.p_val(fb)?\n"
    "      let sr2: String ref = cr.p_ref(FRef)?\n"
    "      let sv2: String val = cv.p_ref(FRefVal)?\n"
    "      let sr3: String ref = cr.p_method[String ref](fr)?\n"
    "      let sv3: String val = cv.p_method[String ref](fv)?\n"
    "      let sr4: String ref = cr.p_constraint[FRefBox val](fr)?\n"
    "      let sv4: String val = cv.p_constraint[FVal val](fv)?\n"
    "      let gr: G[String ref] ref = G[String ref]\n"
    "      let gv: G[String ref] val = recover val G[String ref] end\n"
    "      let sgr: String ref = gr.p_entity(fr)?\n"
    "      let sgv: String val = gv.p_entity(fv)?\n"
    "    end";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ThisViewpointNestedLambdaInTypeParamCompiles)
{
  const char* src =
    "class C\n"
    "  fun box p1(f: {[B: {(): this->String ref} val](B)} val,\n"
    "    g: {(): this->String ref} val)\n"
    "  =>\n"
    "    f(g)\n"
    "  fun box p2(f: {ref[B: {(): this->String ref} val](B)} ref,\n"
    "    g: {(): this->String ref} val)\n"
    "  =>\n"
    "    f(g)\n"
    "  fun box p3(\n"
    "    f: {[B: {(): this->String ref} val](B): this->String ref} val,\n"
    "    g: {(): this->String ref} val): this->String ref\n"
    "  =>\n"
    "    f(g)\n"
    "  fun box p4(\n"
    "    f: {[B = {(): this->String ref} val](B): this->String ref} val,\n"
    "    g: {(): this->String ref} val): this->String ref\n"
    "  =>\n"
    "    f(g)\n"
    "  fun box p5(\n"
    "    f: {[B: {[D = {(): this->String ref} val](D)} val](B)} val,\n"
    "    g: {[D = {(): this->String ref} val](D)} val)\n"
    "  =>\n"
    "    f(g)\n"
    "  fun box p6(\n"
    "    f: {[B: {(@{(): this->String ref})} val](B)} val,\n"
    "    g: {(@{(): this->String ref})} val)\n"
    "  =>\n"
    "    f(g)\n"
    "class G[X: Any #read]\n"
    "  fun box p(\n"
    "    f: {[B: {(): this->X} val](B): this->String ref} val,\n"
    "    g: {(): this->X} val): this->String ref\n"
    "  =>\n"
    "    f(g)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cv: C val = recover val C end\n"
    "    let cr: C ref = C\n"
    "    let f1v = object\n"
    "      fun box apply[B: {(): String val} val](b: B) => None\n"
    "    end\n"
    "    let f1r = object\n"
    "      fun box apply[B: {(): String ref} val](b: B) => None\n"
    "    end\n"
    "    let f2r = object ref\n"
    "      var _x: U8 = 0\n"
    "      fun ref apply[B: {(): String ref} val](b: B) => None\n"
    "    end\n"
    "    let f3v = object\n"
    "      fun box apply[B: {(): String val} val](b: B): String val => b()\n"
    "    end\n"
    "    let f3r = object\n"
    "      fun box apply[B: {(): String ref} val](b: B): String ref => b()\n"
    "    end\n"
    "    let f4v = object\n"
    "      fun box apply[B = {(): String val} val](b: B): String val =>\n"
    "        \"ok\"\n"
    "    end\n"
    "    let f4r = object\n"
    "      fun box apply[B = {(): String ref} val](b: B): String ref =>\n"
    "        String\n"
    "    end\n"
    "    let f5v = object\n"
    "      fun box apply[B: {[D = {(): String val} val](D)} val](b: B) =>\n"
    "        None\n"
    "    end\n"
    "    let f5r = object\n"
    "      fun box apply[B: {[D = {(): String ref} val](D)} val](b: B) =>\n"
    "        None\n"
    "    end\n"
    "    let g5v = object\n"
    "      fun box apply[D = {(): String val} val](d: D) => None\n"
    "    end\n"
    "    let g5r = object\n"
    "      fun box apply[D = {(): String ref} val](d: D) => None\n"
    "    end\n"
    "    let f6v = object\n"
    "      fun box apply[B: {(@{(): String val})} val](b: B) => None\n"
    "    end\n"
    "    let f6r = object\n"
    "      fun box apply[B: {(@{(): String ref})} val](b: B) => None\n"
    "    end\n"
    "    let g6v = {(fn: @{(): String val}) => None}\n"
    "    let g6r = {(fn: @{(): String ref}) => None}\n"
    "    cv.p1(f1v, {(): String val => \"ok\"})\n"
    "    cr.p1(f1r, {(): String ref => String})\n"
    "    cr.p2(f2r, {(): String ref => String})\n"
    "    let sv: String val = cv.p3(f3v, {(): String val => \"ok\"})\n"
    "    let sr: String ref = cr.p3(f3r, {(): String ref => String})\n"
    "    let sv4: String val = cv.p4(f4v, {(): String val => \"ok\"})\n"
    "    let sr4: String ref = cr.p4(f4r, {(): String ref => String})\n"
    "    cv.p5(f5v, g5v)\n"
    "    cr.p5(f5r, g5r)\n"
    "    cv.p6(f6v, g6v)\n"
    "    cr.p6(f6r, g6r)\n"
    "    let gv: G[String ref] val = recover val G[String ref] end\n"
    "    let gr: G[String ref] ref = G[String ref]\n"
    "    let sgv: String val = gv.p(f3v, {(): String val => \"ok\"})\n"
    "    let sgr: String ref = gr.p(f3r, {(): String ref => String})";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ThisViewpointInRetainedConstraintOnLambdaTypeCompiles)
{
  const char* src =
    "interface Boxed[X]\n"
    "  fun box get(): X\n"
    "class ValBox is Boxed[String val]\n"
    "  fun box get(): String val => \"ok\"\n"
    "class RefBox is Boxed[String ref]\n"
    "  fun box get(): String ref => String\n"
    "class RecVal\n"
    "  fun box apply(b: RecVal val): String val => \"ok\"\n"
    "class RecRef\n"
    "  fun box apply(b: RecRef val): String ref => String\n"
    "class FVal\n"
    "  fun box apply[B = String val](): B ? => error\n"
    "class FRefBox\n"
    "  fun box apply[B = String ref](): B ? => error\n"
    "class C\n"
    "  fun box f_rec[B: {(B): this->String ref} val](b: B)\n"
    "    : this->String ref\n"
    "  =>\n"
    "    b(b)\n"
    "  fun box f_enclosing[A: Boxed[this->String ref] #read](\n"
    "    g: {(A): None} val): {(A): None} val\n"
    "  =>\n"
    "    g\n"
    "  fun box f_default[A: {[B = this->String ref](): B ?} val](\n"
    "    a: A, g: {(A): None} val): this->String ref ?\n"
    "  =>\n"
    "    g(a)\n"
    "    a()?\n"
    "  fun box f_forward[\n"
    "    B: {(A): None} val,\n"
    "    A: {(): this->String ref} val](a: A, b: B): this->String ref\n"
    "  =>\n"
    "    b(a)\n"
    "    a()\n"
    "class val CV\n"
    "  fun box f_enclosing[A: Boxed[this->String ref] #read](\n"
    "    a: A, g: {(A): this->String ref} val): this->String ref\n"
    "  =>\n"
    "    g(a)\n"
    "class GRetained[Unused]\n"
    "  fun box f_enclosing[A: Boxed[this->String ref] #read](\n"
    "    a: A, g: {(A): this->String ref} val): this->String ref\n"
    "  =>\n"
    "    g(a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cv: C val = recover val C end\n"
    "    let cr: C ref = C\n"
    "    let rv: RecVal val = recover val RecVal end\n"
    "    let rr: RecRef val = recover val RecRef end\n"
    "    let srv: String val = cv.f_rec[RecVal val](rv)\n"
    "    let srr: String ref = cr.f_rec[RecRef val](rr)\n"
    "    let gv = cv.f_enclosing[ValBox val]({(x: ValBox val) => None})\n"
    "    gv(ValBox)\n"
    "    let gr = cr.f_enclosing[RefBox ref]({(x: RefBox ref) => None})\n"
    "    gr(RefBox)\n"
    "    let fv: FVal val = recover val FVal end\n"
    "    let fr: FRefBox val = recover val FRefBox end\n"
    "    try\n"
    "      let dv: String val = cv.f_default[FVal val](\n"
    "        fv, {(x: FVal val) => None})?\n"
    "      let dr: String ref = cr.f_default[FRefBox val](\n"
    "        fr, {(x: FRefBox val) => None})?\n"
    "    end\n"
    "    let fwv: String val = cv.f_forward[\n"
    "      {(({(): String val} val)): None} val,\n"
    "      {(): String val} val](\n"
    "      {(): String val => \"ok\"},\n"
    "      {(x: {(): String val} val) => None})\n"
    "    let fwr: String ref = cr.f_forward[\n"
    "      {(({(): String ref} val)): None} val,\n"
    "      {(): String ref} val](\n"
    "      {(): String ref => String},\n"
    "      {(x: {(): String ref} val) => None})\n"
    "    let cv2: CV val = CV\n"
    "    let scv: String val = cv2.f_enclosing[ValBox val](\n"
    "      ValBox, {(x: ValBox val): String val => x.get()})\n"
    "    let gr_ent: GRetained[U8] ref = GRetained[U8]\n"
    "    let gv_ent: GRetained[U8] val = recover val GRetained[U8] end\n"
    "    let sgr: String ref = gr_ent.f_enclosing[RefBox ref](\n"
    "      RefBox, {(x: RefBox ref): String ref => x.get()})\n"
    "    let sgv: String val = gv_ent.f_enclosing[ValBox val](\n"
    "      ValBox, {(x: ValBox val): String val => x.get()})";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ThisViewpointInLambdaTypeOnNonRefEntitiesCompiles)
{
  const char* src =
    "trait TBase\n"
    "  fun box m1(f: {(): this->String ref} val): this->String ref => f()\n"
    "  fun box m2(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "class val CV is TBase\n"
    "  new ref make_ref() => None\n"
    "  new val make_val() => None\n"
    "  fun box m1(f: {(): this->String ref} val): this->String ref => f()\n"
    "  fun box m2(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "class box CB\n"
    "  new ref make_ref() => None\n"
    "  new val make_val() => None\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "class iso CI\n"
    "  new ref make_ref() => None\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "class tag CT\n"
    "  new ref make_ref() => None\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "trait val TV\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "interface tag IT\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "class TVImpl is TV\n"
    "primitive P is TBase\n"
    "  fun box m1(f: {(): this->String ref} val): this->String ref => f()\n"
    "  fun box m2(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "struct S\n"
    "  new ref make_ref() => None\n"
    "  new val make_val() => None\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "actor A\n"
    "  fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "    : this->String ref ?\n"
    "  =>\n"
    "    f()?\n"
    "  be go() =>\n"
    "    let f = object\n"
    "      fun box apply[B = String ref](): B ? => error\n"
    "    end\n"
    "    try let s: String ref = m(f)? end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let fv = object\n"
    "      fun box apply[B = String val](): B ? => error\n"
    "    end\n"
    "    let fr = object\n"
    "      fun box apply[B = String ref](): B ? => error\n"
    "    end\n"
    "    let cv_val: CV val = CV.make_val()\n"
    "    let cv_ref: CV ref = CV.make_ref()\n"
    "    let cb_ref: CB ref = CB.make_ref()\n"
    "    let cb_val: CB val = CB.make_val()\n"
    "    let ci_ref: CI ref = CI.make_ref()\n"
    "    let ct_ref: CT ref = CT.make_ref()\n"
    "    let tv_ref: TV ref = TVImpl\n"
    "    let it_ref: IT ref = cb_ref\n"
    "    let s_ref: S ref = S.make_ref()\n"
    "    let s_val: S val = S.make_val()\n"
    "    let s1: String val = cv_val.m1({(): String val => \"ok\"})\n"
    "    let s2: String ref = cv_ref.m1({(): String ref => String})\n"
    "    let s5: String val = P.m1({(): String val => \"ok\"})\n"
    "    try\n"
    "      let s3: String val = cv_val.m2(fv)?\n"
    "      let s4: String ref = cv_ref.m2(fr)?\n"
    "      let s6: String val = P.m2(fv)?\n"
    "      let s7: String ref = cb_ref.m(fr)?\n"
    "      let s8: String val = cb_val.m(fv)?\n"
    "      let s9: String ref = ci_ref.m(fr)?\n"
    "      let s10: String ref = ct_ref.m(fr)?\n"
    "      let s11: String ref = tv_ref.m(fr)?\n"
    "      let s12: String ref = it_ref.m(fr)?\n"
    "      let s13: String ref = s_ref.m(fr)?\n"
    "      let s14: String val = s_val.m(fv)?\n"
    "    end\n"
    "    let a = A\n"
    "    a.go()";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ThisViewpointInLambdaTypeInObjectAndLambdaCompiles)
{
  const char* src =
    "class C[Unused, T: Any #read]\n"
    "  new create() =>\n"
    "    let fv = object\n"
    "      fun box apply[B = String val](): B ? => error\n"
    "    end\n"
    "    let fr = object\n"
    "      fun box apply[B = String ref](): B ? => error\n"
    "    end\n"
    "    let o = object\n"
    "      fun box m1(f: {(): this->String ref} val): this->String ref =>\n"
    "        f()\n"
    "      fun box m2(f: {[B = this->String ref](): B ?} val)\n"
    "        : this->String ref ?\n"
    "      =>\n"
    "        f()?\n"
    "    end\n"
    "    let cap_ref = object ref\n"
    "      var _n: U8 = 0\n"
    "      fun box m(f: {[B = this->String ref](): B ?} val)\n"
    "        : this->String ref ?\n"
    "      =>\n"
    "        f()?\n"
    "    end\n"
    "    let l = {box(f: {[B = this->String ref](): B ?} val)\n"
    "      : this->String ref ? => f()?}\n"
    "    let s1: String val = o.m1({(): String val => \"ok\"})\n"
    "    try\n"
    "      let s2: String val = o.m2(fv)?\n"
    "      let s3: String ref = cap_ref.m(fr)?\n"
    "      let s4: String val = l(fv)?\n"
    "    end\n"
    "  fun box outer[M: Any #read](m: M) =>\n"
    "    let fv = object\n"
    "      fun box apply[B = String val](): B ? => error\n"
    "    end\n"
    "    let o = object\n"
    "      fun box m(f: {[B = this->T](): B ?} val, g: {(M): this->M} val,\n"
    "        x: M): (this->T, this->M) ?\n"
    "      =>\n"
    "        (f()?, g(x))\n"
    "    end\n"
    "    let l = {box(f: {[B = this->T](): B ?} val): this->T ? => f()?}\n"
    "    iftype T <: String ref then\n"
    "      iftype M <: String val then\n"
    "        try\n"
    "          let s1: String val = l(fv)?\n"
    "          (let t1: String val, let m1: String val) =\n"
    "            o.m(fv, {(x: String val): String val => x}, m)?\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C[U8, String ref]\n"
    "    c.outer[String val](\"ok\")";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, EnclosingThisViewpointConstraintInObjectLiteralCompiles)
{
  const char* src =
    "interface Boxed[X]\n"
    "  fun box get(): X\n"
    "interface Take[F]\n"
    "  fun box take(f: F)\n"
    "class ValBox is Boxed[String val]\n"
    "  fun box get(): String val => \"ok\"\n"
    "class RefBox is Boxed[String ref]\n"
    "  fun box get(): String ref => String\n"
    "class C\n"
    "  fun box f[A: Boxed[this->String ref] #read](a: A) =>\n"
    "    let o_tag = object tag\n"
    "      be b(g: {(A): None} val) =>\n"
    "        None\n"
    "    end\n"
    "    o_tag.b({(x: A) => None})\n"
    "    let o_field = object ref is Take[{(A): None} val]\n"
    "      var _f: {(A): None} val = {(x: A) => None}\n"
    "      fun box take(g: {(A): None} val) =>\n"
    "        None\n"
    "    end\n"
    "    o_field.take({(x: A) => None})\n"
    "    let o_box = object ref\n"
    "      var _n: U8 = 0\n"
    "      fun box m(x: A, g: {(A): this->String ref} val)\n"
    "        : this->String ref\n"
    "      =>\n"
    "        g(x)\n"
    "      fun box m_both[B: Boxed[this->String ref] #read](\n"
    "        x: A, y: B, g: {(A, B): this->String ref} val)\n"
    "        : this->String ref\n"
    "      =>\n"
    "        g(x, y)\n"
    "    end\n"
    "    let s: String ref = o_box.m(a, {(x: A): String ref => String})\n"
    "    let sb: String ref = o_box.m_both[RefBox ref](\n"
    "      a, RefBox, {(x: A, y: RefBox ref): String ref => y.get()})\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cv: C val = recover val C end\n"
    "    cv.f[ValBox val](ValBox)";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, IftypeRemapInLambdaTypeParamDefaultCompiles)
{
  const char* src =
    "class C\n"
    "  fun box f[A: Any val](x: A) =>\n"
    "    iftype A <: String val then\n"
    "      let o = object\n"
    "        fun box m(g: {[B = A](): B ?} val): Any val ? =>\n"
    "          g()?\n"
    "      end\n"
    "      let g = object\n"
    "        fun box apply[B = String val](): B ? => error\n"
    "      end\n"
    "      try let v: Any val = o.m(g)? end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f[String val](\"ok\")";

  DO(test_compile(src, "ir"));
}

TEST_F(LambdaTest, ThisViewpointInLambdaTypeParamDefaultRejectsWrongCap)
{
  const char* src =
    "class C\n"
    "  fun box p(f: {ref[B = this->String ref](): B ?} ref): String ref ? =>\n"
    "    f()?\n"
    "class F\n"
    "  fun ref apply[B = String val](): B ? => error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cv: C val = recover val C end\n"
    "    try let s: String ref = cv.p(F)? end";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(LambdaTest, ThisViewpointInLambdaTypeParamConstraintRejectsCallSiteCap)
{
  const char* src =
    "class C\n"
    "  fun box p(f: {[B: {(): this->String ref} val](B)} val) =>\n"
    "    None\n"
    "class FVal\n"
    "  fun box apply[B: {(): String val} val](b: B) =>\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cr: C ref = C\n"
    "    let fv: FVal val = recover val FVal end\n"
    "    cr.p(fv)";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(LambdaTest, ThisViewpointInLambdaTypeParamDefaultInNonBoxRejected)
{
  const char* src =
    "class C\n"
    "  new create(f: {[B = this->String ref](): B} val) => None\n"
    "  fun ref m(f: {[B = this->String ref](): B} val) => None\n"
    "  fun box ok() =>\n"
    "    let o = object\n"
    "      fun ref bad(f: {[B = this->String ref](): B} val) => None\n"
    "    end\n"
    "actor A\n"
    "  be b(f: {[B = this->String ref](): B} val) => None";

  const char* errs[] = {
    "can only use 'this' for a viewpoint in a box function",
    "can only use 'this' for a viewpoint in a box function",
    "can only use 'this' for a viewpoint in a box function",
    "can only use 'this' for a viewpoint in a box function",
    NULL};
  DO(test_expected_errors(src, "syntax", errs));

  errormsg_t* err = errors_get_first(opt.check.errors);
  ASSERT_NE((void*)NULL, err);
  ASSERT_EQ(2U, err->line);
  err = err->next;
  ASSERT_NE((void*)NULL, err);
  ASSERT_EQ(3U, err->line);
  err = err->next;
  ASSERT_NE((void*)NULL, err);
  ASSERT_EQ(6U, err->line);
  err = err->next;
  ASSERT_NE((void*)NULL, err);
  ASSERT_EQ(9U, err->line);
}


// Each parameter type and the text that the error for a wrong argument shows
// for it.
TEST_F(LambdaTest, LambdaTypeInErrorHasItsTypeParameters)
{
  struct { const char* written; const char* shown; } types[] = {
    {"{[X: Any val](X): X} val", "{[X: Any val](X): X} val^"},
    {"{[X](X)} val", "{[X](X)} val^"},
    {"{[X, Y: Any #send = U8](X, Y): X^ ?} val",
      "{[X, Y: Any #send = U8](X, Y): X^ ?} val^"},
    {"{[X: Foo[X] ref](X)} val", "{[X: Foo[X] ref](X)} val^"},
    {"{box foo[X](X)} val", "{box foo[X](X)} val^"},
    {"{foo[X](X)} val", "{foo[X](X)} val^"},
    {"{apply[X](X)} val", "{[X](X)} val^"},
    {"{(U8)} val", "{(U8)} val^"},
    {"{[X: {[Y](Y): Y} val](X, {ref (U8)} iso^, @{(U16): U8}): {box foo() ?}}"
      " val",
      "{[X: {[Y](Y): Y} val](X, {ref(U8)} iso^, @{(U16): U8}): {box foo() ?}}"
      " val^"},
  };

  for(size_t i = 0; i < (sizeof(types) / sizeof(types[0])); i++)
  {
    SCOPED_TRACE(types[i].written);
    TearDown();
    SetUp();

    std::string src = std::string("interface Foo[A]\n"
      "primitive P\n"
      "  fun f(g: ") + types[i].written + ") => None\n"
      "  fun h() => f(None)";
    std::string frame = std::string("parameter type requires ") +
      types[i].shown;
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "argument not assignable to parameter", frame.c_str()));
  }
}


TEST_F(LambdaTest, LambdaTypeInErrorHasAConstraintNamedLikeTheTypeParameter)
{
  add_module("pkg", "interface A");

  const char* src =
    "use p = \"pkg\"\n"
    "primitive P\n"
    "  fun f(g: {[A: p.A ref](A)} val) => None\n"
    "  fun h() => f(None)";

  DO(test_expected_error_with_frame(src, "expr",
    "argument not assignable to parameter",
    "parameter type requires {[A: A ref](A)} val^"));
}


// Each lambda and the text that the error for a wrong argument shows for it.
TEST_F(LambdaTest, LambdaInErrorHasItsTypeParameters)
{
  struct { const char* written; const char* shown; } lambdas[] = {
    {"{[X: Any val](x: X): X => x}", "{[X: Any val](X): X} val"},
    {"{[X](x: X) => None}", "{[X](X)"},
    {"{[X, Y: Any #send = U8](x: X, y: Y) ? => error}",
      "{[X, Y: Any #send = U8](X, Y)"},
    {"{ref foo[X: Any val](x: X): X => x}", "{ref foo[X: Any val](X): X}"},
    {"{(g: {[X: Any val](X): X} val, n: U8): U8 => n}",
      "{({[X: Any val](X): X} val, U8): U8} val"},
    {"{(n: U8): U8 => n}", "{(U8): U8} val"},
    {"@{(n: U8): U8 => n}", "@{(U8): U8} val"},
  };

  for(size_t i = 0; i < (sizeof(lambdas) / sizeof(lambdas[0])); i++)
  {
    SCOPED_TRACE(lambdas[i].written);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun f(g: U8) => None\n"
      "  fun h() => f(") + lambdas[i].written + ")";
    std::string frame = std::string("argument type is ") + lambdas[i].shown;
    DO(test_expected_error_with_frame(src.c_str(), "expr",
      "argument not assignable to parameter", frame.c_str()));
  }
}


TEST_F(LambdaTest, InferFromEquivalentInterfaces)
{
  // P1 and P2 differ in the names of their parameters. The parameters of R1, R2
  // and R3, the results of S1 and S2, the bare parameters of B1 and B2, and the
  // struct parameters of T1 and T2 differ in the same way. The results of N1
  // and N2 are R1 and R2. V, X and M have different object capabilities, and W1
  // and W2 have different receiver capabilities. The results of G1 and G2, and
  // the parameters of H1 and H2, aren't subtypes of each other.
  const char* prelude =
    "interface val P1\n  fun apply(a: U8, b: U8): U8\n"
    "interface val P2\n  fun apply(b: U8, a: U8): U8\n"
    "interface val R1\n  fun apply(x: P1): U8\n"
    "interface val R2\n  fun apply(x: P2): U8\n"
    "interface val R3\n  fun apply(x: (P1 | P2)): U8\n"
    "interface val S1\n  fun apply(p: (P1 & P2)): P1\n"
    "interface val S2\n  fun apply(p: (P1 & P2)): P2\n"
    "interface val B1\n  fun apply(x: @{(P1): U8}): U8\n"
    "interface val B2\n  fun apply(x: @{(P2): U8}): U8\n"
    "struct S[A: Any val]\n  let v: U8 = 0\n"
    "interface val T1\n  fun apply(x: S[P1]): U8\n"
    "interface val T2\n  fun apply(x: S[P2]): U8\n"
    "interface val N1\n  fun apply(): R1\n"
    "interface val N2\n  fun apply(): R2\n"
    "interface val V\n  fun apply(a: U8): U8\n"
    "interface box X\n  fun apply(a: U8): U16\n"
    "interface ref M\n  fun apply(a: U8): U8\n"
    "interface ref W1\n  fun box apply(a: U8): (U8 | None)\n"
    "interface ref W2\n  fun ref apply(a: U8): U8\n"
    "interface val G1\n  fun apply(): (U8 | None)\n"
    "interface val G2\n  fun apply(): (U16 | None)\n"
    "interface val H1\n  fun apply(a: U8): U8\n"
    "interface val H2\n  fun apply(a: U16): U8\n"
    "primitive T\n  fun apply(): ";
  const char* main = "\nactor Main\n  new create(env: Env) => None\n";

  const char* valid[] =
  {
    "(P1 | P2) => {(x, y) => x + y}",
    "(P2 | P1) => {(x, y) => x + y}",
    "(P1 & P2) => {(x, y) => x + y}",
    "(P1 | None | P2) => {(x, y) => x + y}",
    // The names of the expected parameters aren't used for `_`.
    "(P1 | P2) => {(_, b) => b}",
    "(P2 | P1) => {(_, b) => b}",
    "P2 => {(_, b) => b}",
    "P2 => {(_, _) => 1}",
    "(R1 | R2) => {(x) => x(1, 2)}",
    "(R2 | R1) => {(x) => x(1, 2)}",
    "(R1 | R2) => {(_) => 1}",
    "(R1 | R2) => {(_: P1): U8 => 1}",
    "(R2 | R1) => {(_: P1): U8 => 1}",
    "(R1 | R2) => {(x: P1) => x(where a = 1, b = 2)}",
    // Only H1 takes a U8.
    "(H1 | H2) => {(_: U8): U8 => 1}",
    "(H2 | H1) => {(_: U8): U8 => 1}",
    // Both take the written type, and the lambda leaves out no other type.
    "(H1 | H2) => {(_: (U8 | U16)): U8 => 1}",
    "(H2 | H1) => {(_: (U8 | U16)): U8 => 1}",
    "(S1 | S2) => {(p) => p}",
    "(S2 | S1) => {(p) => p}",
    "(S1 | S2) => {(p): P1 => p}",
    "(N1 | N2) => {() => {(x) => x(1, 2)}}",
    "(B1 | B2) => {(x: @{(P1): U8}) => 1}",
    "(T1 | T2) => {(x: S[P1]) => x.v}",
    "(V | X) => {(a): U8 => a} val",
    "(X | V) => {(a): U8 => a} val",
    // The result type isn't inferred, so it's None.
    "(G1 | G2) => {() => None}",
    "(G2 | G1) => {() => None}",
    "ref->(W1 | W2) => {(a: U8): (U8 | None) => None} ref",
    "ref->(W2 | W1) => {(a: U8): (U8 | None) => None} ref"
  };

  for(auto& fun : valid)
  {
    std::string src = std::string(prelude) + fun + main;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }

  const char* no_type =
    "a lambda parameter must specify a type or be inferable from context";
  const char* disagree = "can't pass 'a' by name, the 'apply' methods of ";
  const struct { const char* fun; const char* error; } invalid[] =
  {
    // `x` can be either interface, in every order.
    {"(R1 | R3 | R2) => {(x) => x(where a = 1, b = 2)}", disagree},
    {"(R3 | R2 | R1) => {(x) => x(where a = 1, b = 2)}", disagree},
    {"(R1 | R2) => {(x) => x(where a = 1, b = 2)}", disagree},
    {"(R2 | R1) => {(x) => x(where a = 1, b = 2)}", disagree},
    {"(N1 | N2) => {() => {(x) => x(where a = 1, b = 2)}}", disagree},
    {"(N2 | N1) => {() => {(x) => x(where a = 1, b = 2)}}", disagree},
    // Different structs and bare types can't be combined, and neither can
    // capabilities.
    {"(T1 | T2) => {(x) => x.v}", no_type},
    {"(T2 | T1) => {(x) => x.v}", no_type},
    {"(B1 | B2) => {(x) => 1}", no_type},
    {"(B2 | B1) => {(x) => 1}", no_type},
    {"(V | M) => {(a) => a}", no_type},
    {"(M | V) => {(a) => a}", no_type}
  };

  for(auto& i : invalid)
  {
    std::string src = std::string(prelude) + i.fun + main;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_error(src.c_str(), "expr"));
    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    EXPECT_NE((void*)NULL, strstr(e->msg, i.error)) << e->msg;
  }
}


TEST_F(LambdaTest, UnusedParameterDoesNotHideAnOuterName)
{
  const char* src =
    "interface val P2\n"
    "  fun apply(b: U8, a: U8): U8\n"
    "primitive T\n"
    "  fun apply(): P2 => {(_, x) => b + x}\n"
    "actor Main\n"
    "  new create(env: Env) => None\n";

  TEST_ERRORS_1(src, "cannot capture \"b\", variable not defined");
}

TEST_F(LambdaTest, InferCapabilityFromUnionWithOneObjectCapability)
{
  // Both lambda types are val. A lambda that captures is ref without that.
  const char* src =
    "primitive P\n"
    "  fun each(f: ({(U8)} val | {(U8): U8} val)) => None\n"
    "  fun id(a: U8, b: U8): U8 => a\n"
    "  fun g(k: U8) =>\n"
    "    each({(x: U8): U8 => x + k})\n"
    "    each(P~id(k))\n";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, NoCapabilityFromUnionWithTwoObjectCapabilities)
{
  const char* src =
    "primitive P\n"
    "  fun each(f: ({(U8)} val | {(U8): U8} iso)) => None\n"
    "  fun g(k: U8) =>\n"
    "    each({(x: U8): U8 => x + k})\n";

  TEST_ERRORS_1(src, "argument not assignable to parameter");
}

TEST_F(LambdaTest, ParameterCannotUseTypeExpectedAroundIt)
{
  // The lambda isn't what `x` gets.
  for(const char* value : {
    "match {(y) => y} | let h: {(U8): U8} val => h end",
    "match f | {(y) => y} => f else f end",
    "match U8(1) | {(y) => y}(1) => f else f end",
    "match c | let z: Bool if {(y) => c}(1) => f else f end",
    "try error else f then {(y) => y} end",
    "if {(y) => c}(1) then f else f end",
    "{(y) => f}(1)"})
  {
    SCOPED_TRACE(value);
    TearDown();
    SetUp();

    std::string src = std::string("primitive P\n"
      "  fun g(c: Bool, f: {(U8): U8} val) =>\n"
      "    let x: {(U8): U8} val = ") + value;

    TEST_ERRORS_1(src.c_str(), "a lambda parameter must specify a type or be "
      "inferable from context");
  }
}

TEST_F(LambdaTest, MatchOperandCannotUseTypeOfMatch)
{
  const char* prelude =
    "primitive P\n"
    "  fun g(n: U8, f: {(U8): U8} val) =>\n"
    "    let x: {(U8): U8} val = ";

  std::string result = std::string(prelude) +
    "match {(y: U8) => None} | let h: {(U8)} val => f end";
  TEST_COMPILE(result.c_str());

  TearDown();
  SetUp();
  std::string capability = std::string(prelude) +
    "match {(y: U8): U8 => y + n} | let h: {(U8): U8} val => h end";
  TEST_ERRORS_2(capability.c_str(), "this capture violates capabilities",
    "right side must be a subtype of left side");

  TearDown();
  SetUp();
  std::string written = std::string(prelude) +
    "match {(y: U8): U8 => y + n} val | let h: {(U8): U8} val => h end";
  TEST_COMPILE(written.c_str());
}

TEST_F(LambdaTest, ExpectedTypeReachesTheBodyOfWith)
{
  const char* src =
    "class D\n"
    "  fun ref dispose() => None\n"
    "primitive P\n"
    "  fun arr[A: Any val](x: A, y: Array[A]) => None\n"
    "  fun fn[A: Any val](x: A, y: {(A): A}) => None\n"
    "  fun f(d: D) =>\n"
    "    arr(U8(1), with e = d do [] end)\n"
    "    fn(U8(1), with e = d do {(y) => y} end)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ReturnValueFromLambdaInConstructorOrBehaviour)
{
  const char* const methods[] =
    {"class C\n  new create(k: Bool) =>\n    ",
      "actor C\n  be go(k: Bool) =>\n    "};

  // Each `return` returns from a lambda.
  const char* const valid[] =
    {"{(q: Bool): U8 => if q then return 1 end; 2}",
      "@{(q: Bool): U8 => if q then return 1 end; 2}",
      "{()(p = {(q: Bool): U8 => if q then return 1 end; 2}) => None}",
      "{(q: Bool): U8 =>\n"
      "      let m = {()(p = (if q then return 1 end; U8(2))) => p}\n"
      "      3\n"
      "    }",
      "object fun f(q: Bool): U8 => if q then return 1 end; 2 end"};

  // Each `return` returns from the constructor or the behaviour around it.
  const char* const invalid[] =
    {"{()(p = (if k then return U8(2) end)) => None}",
      "{()(p = {()(r = (if k then return U8(2) end)) => None}) => None}",
      "{() => object be go(q: Bool) => if q then return U8(1) end end}",
      "@{() => object be go(q: Bool) => if q then return U8(1) end end}",
      "object be go(q: Bool) => if q then return U8(1) end end"};

  for(const char* method : methods)
  {
    for(const char* value : valid)
    {
      std::string src = std::string(method) + "let l = " + value;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }

    for(const char* value : invalid)
    {
      std::string src = std::string(method) + "let l = " + value;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(),
        "A return in a constructor or a behaviour can't return a value");
    }
  }
}

TEST_F(LambdaTest, ReturnFromLambdaInFieldInitialiserOrDefaultArgument)
{
  for(const char* src : {
    "class C\n"
    "  let f: {(Bool): U8} = {(q: Bool): U8 => if q then return 1 end; 2}",
    "class C\n"
    "  let f: @{(Bool): U8} = @{(q: Bool): U8 => if q then return 1 end; 2}",
    "primitive P\n"
    "  fun f(g: {(Bool): U8} =\n"
    "    {(q: Bool): U8 => if q then return 1 end; 2}) => None",
    "primitive P\n"
    "  fun f() =>\n"
    "    {(g: {(Bool): U8} =\n"
    "      {(q: Bool): U8 => if q then return 1 end; 2}) => None}"})
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src);
  }
}

TEST_F(LambdaTest, ReturnInDefaultArgumentOfLiteral)
{
  // A default argument isn't part of a method's body, so there is nothing to
  // return from.
  for(const char* value : {
    "{(p: U8 = (if true then return U8(2) end; 3)): U8 => p}",
    "@{(p: U8 = (if true then return U8(2) end; 3)): U8 => p}",
    "{(p: U8 = (if true then return end; 3)) => None}",
    "{() => {(p: U8 = (if true then return end; 3)) => None}}",
    "object fun f(p: U8 = (if true then return U8(2) end; 3)): U8 => p end",
    "object be f(p: U8 = (if true then return U8(2) end; 3)) => None end",
    "object be f(p: U8 = (if true then return end; 3)) => None end"})
  {
    for(const char* method : {"fun f()", "new create()"})
    {
      std::string src = std::string("class C\n  ") + method + " =>\n"
        "    let l = " + value;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_ERRORS_1(src.c_str(), "return must occur in a method body");
    }
  }
}

TEST_F(LambdaTest, LambdaTypesInConstraintOfLiteralMethod)
{
  // The interfaces for the lambda types name each other. The compiler sugars a
  // literal in the expr pass, so they have to catch up on the passes before it.
  const char* constraints[] =
  {
    "A: ({(A): U8} | {(A): U16})",
    "A: ({(A): U16} | {(A): U8})",
    "A: ({(A): U8} & {(U8, A): U16})",
    "A: ({(A, {(A): U8}): U8} | {({(A): U8}): U16})",
    "A: {(B): U8}, B: {(A): U16}",
    "A: ({[Z: ({(Z): A} | {(A): Z})](Z): A} | {(A): U16})",
    "A: ({(this->A): U8} | {(A): this->A})",
    "A: (Array[{(A): U8}] | Array[{(A): U16}])",
    "A: (Array[{(A): X}] | {(A): U16})",
    "A: {(A, {(A): U8}): U8}",
    "A: ({(A): U8} | {(A): U16}) = {(A): U8}",
    "A: {(A): U8} = {({(A): U8}): U8}",
    NULL
  };

  for(size_t i = 0; constraints[i] != NULL; i++)
  {
    std::string t(constraints[i]);
    SCOPED_TRACE(t);

    std::string src =
      "class C[X: Any #any]\n"
      "  let field: Any = object\n"
      "    fun m[" + t + "](a: A) => None\n"
      "  end\n"
      "  fun f(d: Any = {[" + t + "](a: A) => None}) =>\n"
      "    let x = {[" + t + "](a: A) => None}\n"
      "    let y = {() =>\n"
      "      let z = object\n"
      "        fun m[" + t + "](a: A) => None\n"
      "      end\n"
      "      None }\n";

    TEST_COMPILE(src.c_str());
  }
}

TEST_F(LambdaTest, OneInterfaceForEachLambdaTypeInConstraintOfLiteralMethod)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let x = {[A: ({(A): U8} | {(A): U16})](a: A) => None}\n";

  TEST_COMPILE(src);

  size_t count = 0;

  for(ast_t* p = ast_child(ast_child(module)); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_INTERFACE)
      count++;
  }

  ASSERT_EQ((size_t)2, count);
}

TEST_F(LambdaTest, ErrorInLambdaTypeInConstraintOfLiteralMethod)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let x = {[A: ({(A): Missing} | {(A): U16})](a: A) => None}\n";

  TEST_ERRORS_1(src, "can't find definition of 'Missing'");
}

TEST_F(LambdaTest, ViewedAliasInLambdaTypeOfLiteralReportedAtItsUse)
{
  // Flatten replaces the alias reference with its expansion, so it keeps the
  // reference for a check before the expr pass.
  const char* src =
    "class G[X: U8]\n"
    "type L[X: U8] is G[X]\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x = {(a: {(U8): (box->L[String])}) => None}\n";

  TEST_ERRORS_2(src,
    "type argument is outside its constraint",
    "type argument is outside its constraint");
  check_error_at(0, 5, 32);
  check_error_at(1, 2, 19);
}

TEST_F(LambdaTest, ViewedAliasInLambdaTypeOfLiteralReportedBeforeLaterErrors)
{
  const char* src =
    "class NS\n"
    "type Al[T: U8] is (T | None)\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let x =\n"
    "      {[A: ({(box->Al[NS]): U8} | {(A): U8})](a: A) => None}\n"
    "    let z: U8 = \"a\"\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(LambdaTest, ViewedAliasInLambdaTypeOfLiteralReportedOnce)
{
  const char* src =
    "type K[X: U8] is Array[U8]\n"
    "primitive P\n"
    "  fun f() =>\n"
    "    let o = object\n"
    "      let q: ({(U8): (box->K[String])} | None) = None\n"
    "    end\n";

  TEST_ERRORS_1(src, "type argument is outside its constraint");
}

TEST_F(LambdaTest, NestedLiteralDoesntCaptureNamesItDeclares)
{
  // Each `n` means something that the nested literal declares. The outer `n`
  // has no value, so a capture of it would be an error.
  const char* literals[] = {
    "{() => let n: U8 = 1; n}",
    "{() => (let n, let m) = (U8(1), U8(2)); n}",
    "{(n: U8) => n}",
    "{()(n = U8(1)) => n}",
    "{()(n = U8(1), m = n) => m}",
    "{() => for n in I do n end}",
    "{() => with n = D do n.f() end}",
    "{() => match U8(1) | let n: U8 => n end}",
    "{() => if true then let n: U8 = 1; n end}",
    "{() => {() => let n: U8 = 1; n}}",
    "{(n: U8) => {() => n}}",
    "{() => let n: U8 = 1; {() => n}}",
    "{() => ifdef \"n\" then None end}",
    "{n(m: U8): None => n(m)}",
    "@{() => let n: U8 = 1; n}",
    "object let n: U8 = 1 fun f(): U8 => n end",
    "object var n: U8 = 1 fun f(): U8 => n end",
    "object fun f(n: U8): U8 => n end",
    "object be f(n: U8) => n end",
    "object fun f() => let n: U8 = 1; n end",
    "object fun f(): U8 => n() fun n(): U8 => 1 end",
    "object fun f() => n() be n() => None end",
    "object new n() => None fun f(): U8 => 1 end",
    "object embed n: Q = Q be f() => n.f() end",
    "object is N fun f(): U8 => n() end",
    "object is (N & M) fun f(): U8 => {(): U8 => 1}() + n() end",
    "object let g: U8 = (let n: U8 = 1; n) fun f(): U8 => g end"};

  for(const char* literal : literals)
  {
    for(const char* outer : {"{() => %; None}", "object fun g() => %; None end",
      "object be g() => %; None end"})
    {
      std::string code = outer;
      code.replace(code.find('%'), 1, literal);
      SCOPED_TRACE(code);

      std::string src = std::string(
        "primitive I\n"
        "  fun has_next(): Bool => false\n"
        "  fun next(): U8 => 0\n"
        "primitive D\n"
        "  fun f() => None\n"
        "  fun dispose() => None\n"
        "class Q\n"
        "  new create() => None\n"
        "  fun f() => None\n"
        "trait N\n"
        "  fun n(): U8 => 1\n"
        "trait M\n"
        "primitive P\n"
        "  fun f() =>\n"
        "    var n: U8\n"
        "    let l = ") + code + "\n"
        "    n = 1\n"
        "    None\n";

      TearDown();
      SetUp();
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(LambdaTest, NestedLiteralCaptureIsCheckedLikeOneInTheOuterLiteral)
{
  const struct
  {
    const char* code;
    const char* error;
  } cases[] = {
    {"var n: U8; let l = %; n = 1",
      "can't use an undefined variable in an expression"},
    {"let n: B iso = recover B end; let m: B iso = consume n; let l = %",
      "can't use a consumed local or field in an expression"},
    {"let l = %; let n: U8 = 1", "declaration of 'n' appears after use"},
    {"if true then let n: U8 = 1 end; let l = %",
      "cannot capture \"n\", variable not defined"},
    {"let l = %", "cannot capture \"n\", variable not defined"}};

  for(auto& c : cases)
  {
    for(const char* literal : {"{() => {() => n; None}; None}",
      "{() => {() => {() => n; None}; None}; None}",
      "{() => object fun f() => n; None end; None}",
      "object fun apply() => {() => n; None}; None end",
      "object fun apply() => object fun f() => n; None end; None end"})
    {
      std::string code = c.code;
      code.replace(code.find('%'), 1, literal);
      SCOPED_TRACE(code);

      std::string src = std::string(
        "class B\n"
        "primitive P\n"
        "  fun f() =>\n"
        "    ") + code + "\n"
        "    None\n";

      TearDown();
      SetUp();
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "verify", errs));
    }
  }
}

TEST_F(LambdaTest, NestedLiteralCantCaptureThroughCodeThatDoesntCapture)
{
  // The outer `n` is after the literal, so a capture of it would be reported as
  // a use before its declaration.
  const struct
  {
    const char* literal;
    const char* error;
  } cases[] = {
    {"{() => @{() => n; None}; None}", "can't find declaration of 'n'"},
    {"@{() => {() => n; None}; None}",
      "cannot capture \"n\", variable not defined"},
    {"object fun @f() => {() => n; None}; None end",
      "cannot capture \"n\", variable not defined"},
    {"{() => object fun @f() => n; None end; None}",
      "can't find declaration of 'n'"},
    {"{() => object new make() => n; None end; None}",
      "can't find declaration of 'n'"},
    {"{() => {(m: U8 = n) => m}; None}", "can't find declaration of 'n'"}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.literal);
    std::string src = std::string(
      "primitive P\n"
      "  fun f() =>\n"
      "    let l = ") + c.literal + "\n"
      "    let n: U8 = 1\n";

    TearDown();
    SetUp();
    const char* errs[] = {c.error, NULL};
    DO(test_expected_errors(src.c_str(), "verify", errs));
  }
}

TEST_F(LambdaTest, NestedLiteralCantCaptureMethodOfEnclosingClass)
{
  const char* src =
    "primitive P\n"
    "  fun f() =>\n"
    "    let l = {() => {() => g(); None}; None}\n"
    "  fun g() => None\n";

  TEST_ERRORS_1(src,
    "cannot capture \"g\", can only capture fields, parameters and local "
    "variables");
}

TEST_F(LambdaTest, NestedLiteralCallsItsOwnEqBesideAnEqMethodOutside)
{
  // The inner literal gets an eq and a ne of its own. The type around it has
  // methods with these names too, written or not. They aren't variables, so
  // the outer literal, which has a field, has nothing to capture.
  for(const char* type : {"class T\n  fun eq(that: T box): Bool => true\n",
    "primitive T\n"})
  {
    for(const char* literal : {
      "{(): Bool => (x == 1) and object fun g(): Bool => %(this) end.g()}()",
      "{(): Bool => (x == 1) and {(): Bool => %(this)}()}()",
      "{()(x): Bool => {(): Bool => %(this)}()}()",
      "object let y: U64 = x be g() => {(): Bool => %(this)}() end; true",
      "{(): Bool => object let y: U64 = 1 fun g(): Bool => "
        "{(): Bool => %(this)}() end.g()}()"})
    {
      for(const char* name : {"eq", "ne"})
      {
        std::string code = literal;
        code.replace(code.find('%'), 1, name);
        SCOPED_TRACE(type + code);

        std::string src = std::string(type) +
          "  fun f(x: U64): Bool =>\n"
          "    " + code + "\n";

        TearDown();
        SetUp();
        DO(test_compile(src.c_str(), "verify"));
      }
    }
  }
}

TEST_F(LambdaTest, LambdaWithoutResultTypeReturnsNone)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = {(x: U64) => x + 1}\n"
    "    f(2) + 1\n";

  const char* errs[] = {"couldn't find 'add' in 'None'", NULL};
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 4));
}

TEST_F(LambdaTest, UntypedLambdaParameterInTraitUpdateCallRejected)
{
  const char* src =
    "primitive Name\n"
    "  fun apply[X](x: X): String =>\n"
    "    iftype X <: U64 then \"u64\" else \"other\" end\n"
    "trait T\n"
    "  fun update(i: U8, f: {(Any val): String} val): String => f(U64(1))\n"
    "  fun go(): String => this(0) = {(x) => Name(x)}\n"
    "class C is T\n"
    "  fun update(i: U8, f: {(U64): String} val): String => f(1)\n"
    "class D is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go()\n"
    "    D.go()\n";

  const char* errs[] = {
    "a lambda parameter must specify a type or be inferable from context",
    NULL
  };
  DO(test_expected_errors(src, "expr", errs));
  DO(check_error_line(0, 6));
  DO(check_info_count(0, 0));
}

TEST_F(LambdaTest, ArgumentForACapabilitySet)
{
  // The lambda decides the type argument, so nothing gives it a capability. It
  // gets the same one as without an expected type.
  std::string prelude =
    "interface I\n"
    "  fun apply(a: U8): U8\n"
    "class K\n"
    "class C\n"
    "  fun f(a: U8): U8 => a\n"
    "primitive P\n"
    "  fun g[X: ";

  for(const char* set : {"#read", "#share", "#send", "#alias", "#any"})
  {
    for(const char* body : {
      "let r: I val = g({(a: U8): U8 => a})",
      "let r: {(U8): U8} val = g({(a: U8): U8 => a})",
      "g({(a: U8): U8 => a})(1)"})
    {
      std::string src = prelude + "I " + set + "](x: X): X => consume x\n"
        "  fun f() =>\n"
        "    " + body;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }

  // A lambda with a captured value is a ref, and so is a partial application
  // that captures its receiver.
  for(const char* set : {"#read", "#alias", "#any"})
  {
    for(const char* body : {
      "let r: I ref = g({(a: U8)(k): U8 => a})",
      "let r: I ref = g(c~f())"})
    {
      std::string src = prelude + "I " + set + "](x: X): X => consume x\n"
        "  fun f(k: K, c: C) =>\n"
        "    " + body;
      SCOPED_TRACE(src);
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
    }
  }

  const struct
  {
    const char* rest;
    const char* error;
  } errors[] = {
    // A ref can be a tag, and nothing else in #send.
    {"I #send](x: X): X => consume x\n"
      "  fun f(k: K) =>\n"
      "    g({(a: U8)(k): U8 => a})(1)",
      "receiver type is not a subtype of target type"},

    // Here, the type parameter can be any type that fits the constraint.
    {"I #any](x: X) =>\n"
      "    let l: X = {(a: U8): U8 => a}",
      "right side must be a subtype of left side"},
    {"I #any](x: X) =>\n"
      "    let l: this->X = {(a: U8): U8 => a}",
      "right side must be a subtype of left side"}
  };

  for(const auto& e : errors)
  {
    std::string src = prelude + e.rest;
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), e.error);
  }

  // The other type in the union gives the lambda its capability and types.
  for(const char* type : {"(X | I2 ref)", "(I2 ref | X)"})
  {
    std::string src = "interface I2\n"
      "  fun apply(a: U8, b: U8): U8\n" + prelude + "I #any](x: X) =>\n"
      "    let l: " + type + " = {(a, b) => a}";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}


TEST_F(LambdaTest, WrittenThisTypeInBoxLambdaInsideNonBoxContextsCompiles)
{
  // A regular `box` (or unwritten-cap) lambda's own `apply` method is `box`,
  // so written `this->` inside the lambda binds to the lambda's receiver even
  // when the lambda is written in a non-`box` method, constructor, behaviour,
  // or field initialiser.
  const char* src =
    "class S\n"
    "interface H\n"
    "  fun box apply(a: this->S ref): this->S ref\n"
    "class C\n"
    "  let h: H box = {(a: this->S ref): this->S ref => a}\n"
    "  let h_box: H box =\n"
    "    {box(a: this->S ref): this->S ref => a}\n"
    "  new create() =>\n"
    "    let g = {(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "  fun ref f_ref() =>\n"
    "    let g = {(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "  fun val f_val() =>\n"
    "    let g = {box(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "  fun iso f_iso() =>\n"
    "    let g = {(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "  fun trn f_trn() =>\n"
    "    let g = {(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "  fun tag f_tag() =>\n"
    "    let g = {(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "actor A\n"
    "  be run() =>\n"
    "    let g = {(x: this->S ref): this->S ref => x}\n"
    "    g(S)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    c.h(S)\n"
    "    c.h_box(S)\n"
    "    c.f_ref()\n"
    "    A.run()\n";

  DO(test_compile(src, "ir"));
}


TEST_F(LambdaTest, WrittenThisTypeInLambdaNegativeAndInferredControls)
{
  // Written `this->` is rejected in an explicit non-`box` lambda, bare lambda,
  // capture type, and object-literal non-`box` method or field type inside a
  // `box` lambda. A lambda without a written receiver capability is `box` if it
  // names its own `this->`.
  const struct
  {
    const char* name;
    const char* src;
    const char* err;
  } cases[] = {
    {"explicit_ref_lambda_in_box",
      "class C\n"
      "  fun box f() =>\n"
      "    let g = {ref(x: this->String ref): USize => x.size()}\n",
      "can only use 'this' for a viewpoint in a box function"},
    {"explicit_ref_lambda_in_field_init",
      "class C\n"
      "  let h: {ref(String ref): USize} ref =\n"
      "    {ref(a: this->String ref): USize => a.size()}\n",
      "can only use 'this' for a viewpoint in a box function"},
    {"bare_lambda_in_field_init",
      "class C\n"
      "  let h: @{(String box)} = @{(a: this->String ref) => None}\n",
      "can't use 'this' for a viewpoint in a bare lambda"},
    {"capture_type_in_field_init",
      "class C\n"
      "  let h: {()} = {()(x: this->String ref = String) => None}\n",
      "can only use 'this' for a viewpoint in a method"},
    {"capture_type_in_fun_ref",
      "class C\n"
      "  fun ref f() =>\n"
      "    let g = {()(x: this->String ref = String) => None}\n",
      "can only use 'this' for a viewpoint in a box function"},
    {"object_fun_ref_inside_box_lambda",
      "class C\n"
      "  fun ref f() =>\n"
      "    let g = {() =>\n"
      "      object\n"
      "        fun ref m(x: this->String ref) => None\n"
      "      end\n"
      "    }\n",
      "can only use 'this' for a viewpoint in a box function"},
    {"object_field_type_inside_box_lambda",
      "class C\n"
      "  fun ref f() =>\n"
      "    let g = {() =>\n"
      "      object\n"
      "        let x: this->String ref = String\n"
      "      end\n"
      "    }\n",
      "can't use 'this' for a viewpoint in the type of a field"},
    // The lambda names its own `this->`, so its method is a box one and not the
    // ref one of I. The values have to fit that.
    {"own_this_makes_box_param",
      "interface I\n"
      "  fun ref apply(x: String ref): String ref\n"
      "class C\n"
      "  fun ref f() =>\n"
      "    let g: I ref = {(x: this->String ref): String ref => x}\n",
      "function body isn't the result type"},
    {"own_this_makes_box_ret_type",
      "interface I\n"
      "  fun ref apply(x: String ref): String ref\n"
      "class C\n"
      "  fun ref f() =>\n"
      "    let g: I ref = {(x: String ref): this->String ref => x}\n",
      "function body isn't the result type"},
    {"own_this_makes_box_tparam_default",
      "interface I\n"
      "  fun ref apply[A: Any #read = String ref](x: A)\n"
      "class C\n"
      "  fun ref f() =>\n"
      "    let g: I ref = {[A: Any #read = this->String ref](x: A) => None}\n",
      NULL},
    {"own_this_makes_box_nested_capture_value",
      "interface I\n"
      "  fun ref apply(s: String ref)\n"
      "class C\n"
      "  fun ref f() =>\n"
      "    let g: I ref = {(s: String ref) =>\n"
      "      let h = {()(x = (let a: this->String ref = s; a)) => None}\n"
      "      None\n"
      "    }\n",
      "right side must be a subtype of left side"},
    {"own_this_makes_box_object_field_init",
      "interface I\n"
      "  fun ref apply(s: String ref)\n"
      "class C\n"
      "  fun ref f() =>\n"
      "    let g: I ref = {(s: String ref) =>\n"
      "      object\n"
      "        let x: String box = (let a: this->String ref = s; a)\n"
      "      end\n"
      "      None\n"
      "    }\n",
      "right side must be a subtype of left side"},
  };

  for(const auto& tc : cases)
  {
    SCOPED_TRACE(tc.name);
    TearDown();
    SetUp();

    if(tc.err == NULL)
    {
      TEST_COMPILE(tc.src);
    } else {
      TEST_ERRORS_1(tc.src, tc.err);
    }
  }

  // Positive controls: an unwritten-cap lambda inferred as `ref` compiles when
  // inheriting an `AST_FLAG_ENCLOSING_THIS` parameter type from an enclosing
  // `fun box`, or when containing a nested `box` lambda or `object` `fun box`
  // with its own `this->`.
  {
    TearDown();
    SetUp();
    const char* ok_src =
      "interface I\n"
      "  fun ref apply()\n"
      "class C\n"
      "  fun box f() =>\n"
      "    let g: {ref(this->String ref): this->String ref} ref = {(x) => x}\n"
      "  fun ref g_nested() =>\n"
      "    let l: I ref = {() =>\n"
      "      let h = {(x: this->String ref): this->String ref => x}\n"
      "      h(String)\n"
      "      let o = object\n"
      "        fun box m(x: this->String ref): this->String ref => x\n"
      "      end\n"
      "      o.m(String)\n"
      "      None\n"
      "    }\n";

    TEST_COMPILE(ok_src);
  }
}


TEST_F(LambdaTest, PartialApplicationDefaultArgWithThisViewpointCompiles)
{
  // Regression test for ponylang/ponyc#8582: partially applying a method whose
  // default argument is a lambda typed with `this->` compiles.
  const char* src =
    "class S\n"
    "class C\n"
    "  fun m(k: U8,\n"
    "    f: {(this->S ref): this->S ref} box = {(s) => s}): U8\n"
    "  =>\n"
    "    k\n"
    "  fun h(): U8 =>\n"
    "    let g = this~m()\n"
    "    g(1)\n";

  TEST_COMPILE(src);
}


TEST_F(LambdaTest, ThisIsCheckedForRefInLambdaTypesAndSubtype)
{
  const char* src =
    "class val Each[A: (String ref | String val | String box)]\n"
    "trait val EachT[X: (String ref | String val | String box)]\n"
    "interface HasVal[A]\n"
    "  fun get(): A\n"
    "interface TagI\n"
    "  fun tag t()\n"
    "class BoxHolder[A: Any val] is (HasVal[A] & TagI)\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun get(): A => _a\n"
    "  fun tag t() => None\n"
    "primitive P\n"
    "  fun f(x: this->String ref): U64 =>\n"
    "    let g: {(this->String ref): this->String ref} = {(y) => y}\n"
    "    let s: String box = g(x)\n"
    "    let vt: {(Each[this->String ref]): None} = {(y) => None}\n"
    "    vt(Each[this->String ref])\n"
    "    let cap_l = {()(y: None =\n"
    "      (let cf: {(Each[this->String ref]): None} = {(z) => None}\n"
    "        cf(Each[this->String ref]))) => y}\n"
    "    cap_l()\n"
    "    let ok_isect: {((EachT[this->String ref] val & Any val)): None} =\n"
    "      {(y) => None}\n"
    "    let o = object\n"
    "      let r: None =\n"
    "        (let fn: {(Each[this->String ref]): None} = {(y) => None}\n"
    "          fn(Each[this->String ref]))\n"
    "    end\n"
    "    let isect: (HasVal[String val] & TagI) = BoxHolder[String val](\"a\")\n"
    "    let isect_sub: HasVal[this->String box] = isect\n"
    "    isect_sub.get()\n"
    "    1\n"
    "  fun box spec[A](x: A) => None\n"
    "  fun box spec[A](x: A) iftype A <: U32 =>\n"
    "    let mg: {(Each[this->String ref]): None} = {(y) => None}\n"
    "    mg(Each[this->String ref])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(\"s\")\n"
    "    P.spec[U32](1)\n";

  DO(test_compile(src, "ir"));

  const struct
  {
    const char* name;
    const char* src;
    const char* err;
  } bad_cases[] = {
    {"class_return",
      "class C\n"
      "  fun f() =>\n"
      "    let g: {(): this->String ref} = {(): String val => \"hello\"}\n",
      "right side must be a subtype of left side"},
    {"class_param",
      "class C\n"
      "  fun f() =>\n"
      "    let g: {(this->String ref): None} = {(x) => None}\n"
      "    let h: {(String val): None} = g\n",
      "right side must be a subtype of left side"},
    {"class_isect_sub_interface",
      "interface HasVal[A]\n"
      "  fun get(): A\n"
      "interface TagI\n"
      "  fun tag t()\n"
      "class BoxHolder[A: Any val] is (HasVal[A] & TagI)\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun get(): A => _a\n"
      "  fun tag t() => None\n"
      "class C\n"
      "  fun f() =>\n"
      "    let isect: (HasVal[String val] & TagI) =\n"
      "      BoxHolder[String val](\"a\")\n"
      "    let isect_sub: HasVal[this->String ref] = isect\n",
      "right side must be a subtype of left side"},
    {"primitive_sub_interface",
      "interface HasVal[A]\n"
      "  fun get(): A\n"
      "class BoxHolder[A: Any val] is HasVal[A]\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun get(): A => _a\n"
      "primitive P\n"
      "  fun f() =>\n"
      "    let h: HasVal[this->String ref] = BoxHolder[String val](\"a\")\n",
      "right side must be a subtype of left side"},
    {"primitive_return",
      "primitive P\n"
      "  fun f() =>\n"
      "    let g: {(): this->String ref} = {(): String val => \"hello\"}\n",
      "right side must be a subtype of left side"},
    {"primitive_param",
      "primitive P\n"
      "  fun f() =>\n"
      "    let g: {(this->String ref): None} = {(x) => None}\n"
      "    let h: {(String val): None} = g\n",
      "right side must be a subtype of left side"},
    {"trait_inherited_by_primitive",
      "trait T\n"
      "  fun f() =>\n"
      "    let g: {(): this->String ref} = {(): String val => \"hello\"}\n"
      "primitive P is T\n",
      "right side must be a subtype of left side"},
    {"primitive_isect_in_lambda_type",
      "trait val NeedNoRef[X: (String val | String box)]\n"
      "primitive P\n"
      "  fun box f(g: {((NeedNoRef[this->String ref] val & Any val)): None})\n"
      "  =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"primitive_isect_phantom_alias_in_lambda_type",
      "type PhantomNoRef[X: (String val | String box)] is Any val\n"
      "type Outer[A] is (PhantomNoRef[A] & Any val)\n"
      "primitive P\n"
      "  fun box f(g: {(Outer[this->String ref]): None}) =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"primitive_isect_transitive_constraint_in_lambda_type",
      "interface val Put[X]\n"
      "  fun put(x: X)\n"
      "trait val NeedNoRef[Y: Put[String val]]\n"
      "primitive P\n"
      "  fun box f[A: Put[this->String ref]](\n"
      "    g: {((NeedNoRef[A] val & Any val)): None})\n"
      "  =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"primitive_isect_lambda_member_direct",
      "trait val NeedNoRef[X: (String val | String box)]\n"
      "primitive P\n"
      "  fun box f(x: ({(NeedNoRef[this->String ref] val): None} val & Any val))\n"
      "  =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"primitive_isect_lambda_member_via_alias",
      "trait val NeedNoRef[X: (String val | String box)]\n"
      "type Pair[A] is (A & Any val)\n"
      "primitive P\n"
      "  fun box f(x: Pair[{(): NeedNoRef[this->String ref] val} val]) =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"primitive_isect_lambda_method_typeparam",
      "trait val NeedNoRef[X: (String val | String box)]\n"
      "primitive P\n"
      "  fun box f(\n"
      "    x: ({[A: NeedNoRef[this->String ref] val](A): None} val &\n"
      "      Any val))\n"
      "  =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"primitive_isect_lambda_captured_typeparam",
      "trait val NeedNoRef[X: (String val | String box)]\n"
      "primitive P\n"
      "  fun box f[A: NeedNoRef[this->String ref] val](\n"
      "    x: ({(A): None} val & Any val))\n"
      "  =>\n"
      "    None\n",
      "type argument is outside its constraint"},
    {"anon_primitive_coinductive_assumption_isolation",
      "interface Sub[A]\n"
      "  fun box rec(): Sub[this->String ref] ref\n"
      "  fun box take(x: A)\n"
      "interface Super[A]\n"
      "  fun box rec(): Super[this->String ref] ref\n"
      "  fun box take(x: String val)\n"
      "class Impl[A]\n"
      "  fun box rec(): Sub[this->String ref] ref => Impl[this->String ref]\n"
      "  fun box take(x: A) => None\n"
      "primitive P\n"
      "  fun box outer() =>\n"
      "    let f: {(this->String ref): None} = {(a) =>\n"
      "      let s: Sub[this->String ref] box = Impl[this->String ref]\n"
      "      let sup: Super[this->String ref] box = s\n"
      "    }\n",
      "right side must be a subtype of left side"},
    {"primitive_interface_override_uses_ref",
      "interface I\n"
      "  fun f(): this->String ref\n"
      "primitive P\n"
      "  fun f(): String val => \"hello\"\n"
      "primitive Check\n"
      "  fun check() =>\n"
      "    let i: I box = P\n",
      "right side must be a subtype of left side"},
  };

  for(const auto& tc : bad_cases)
  {
    SCOPED_TRACE(tc.name);
    TearDown();
    SetUp();
    TEST_ERRORS_1(tc.src, tc.err);
  }

  // The inner lambda takes the type of `x` from the lambda type, so it has the
  // same error.
  const char* const twice[] =
  {
    "class val ValOrTag[A: (String val | String tag)]\n"
    "primitive P\n"
    "  fun outer() =>\n"
    "    let n: U32 = 0\n"
    "    let l = {()(n) =>\n"
    "      let g: {(ValOrTag[this->String iso]): None} = {(x) => None}\n"
    "    } box\n",

    "class val ValOrTag[A: (String val | String tag)]\n"
    "primitive P\n"
    "  fun outer() =>\n"
    "    object\n"
    "      var x: U32 = 0\n"
    "      fun inner() =>\n"
    "        let g: {(ValOrTag[this->String iso]): None} = {(x) => None}\n"
    "    end\n"
  };

  for(const char* one : twice)
  {
    SCOPED_TRACE(one);
    TearDown();
    SetUp();
    TEST_ERRORS_2(one, "type argument is outside its constraint",
      "type argument is outside its constraint");
  }
}


TEST_F(LambdaTest, ObjectLiteralInheritingBehaviourLiftsToActor)
{
  const char* other =
    "trait CrossPkgBe\n"
    "  be ping() => None\n";

  const char* src =
    "use other = \"other\"\n"
    "trait WithBe\n"
    "  be bar() => None\n"
    "trait SubBe is WithBe\n"
    "trait OtherTrait\n"
    "  fun tag ok(): U32 => 1\n"
    "interface IWithBe\n"
    "  be bar()\n"
    "interface IWithDefaultBe\n"
    "  be bar() => None\n"
    "trait TwoBe\n"
    "  be bar() => None\n"
    "  be baz() => None\n"
    "trait GuardedBe[A: Any val]\n"
    "  be bar() => None\n"
    "  be bar() iftype A <: U8 => None\n"
    "trait GuardedFun[A: Any val]\n"
    "  fun tag bar() => None\n"
    "  fun tag bar() iftype A <: U8 => None\n"
    "type BeAlias is WithBe\n"
    "type IdAlias[X] is X\n"
    "class Holder\n"
    "  var n: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a1: WithBe tag = object is WithBe end\n"
    "    a1.bar()\n"
    "    let a2: WithBe tag = object is WithBe\n"
    "      var x: U32 = 1\n"
    "    end\n"
    "    a2.bar()\n"
    "    let a3: WithBe tag = object tag is WithBe end\n"
    "    a3.bar()\n"
    "    let a4: WithBe tag = object is SubBe end\n"
    "    a4.bar()\n"
    "    let a5: WithBe tag = object is BeAlias end\n"
    "    a5.bar()\n"
    "    let a6: WithBe tag = object is IdAlias[WithBe] end\n"
    "    a6.bar()\n"
    "    let a7: (WithBe tag & OtherTrait tag) =\n"
    "      object is (WithBe & OtherTrait) end\n"
    "    a7.bar()\n"
    "    let a8: other.CrossPkgBe tag = object is other.CrossPkgBe end\n"
    "    a8.ping()\n"
    "    let outer_v: U32 = 42\n"
    "    let iso_h: Holder iso = recover Holder end\n"
    "    let a9: WithBe tag = object is WithBe\n"
    "      let v: U32 = outer_v\n"
    "      let h: Holder iso = consume iso_h\n"
    "      let l: {(): U32} = {(): U32 => if true then return 1 end; 0}\n"
    "      let m: Any = object\n"
    "        fun g(): U32 => if true then return 1 end; 0\n"
    "      end\n"
    "    end\n"
    "    a9.bar()\n"
    "    let a10: IWithDefaultBe tag = object is IWithDefaultBe end\n"
    "    a10.bar()\n"
    "    let a11: TwoBe tag = object is TwoBe\n"
    "      fun tag bar() => None\n"
    "    end\n"
    "    a11.baz()\n"
    "    let p1: WithBe val = object val is WithBe\n"
    "      fun tag bar() => None\n"
    "    end\n"
    "    p1.bar()\n"
    "    let p2: IWithBe val = object val is IWithBe\n"
    "      fun tag bar() => None\n"
    "    end\n"
    "    p2.bar()\n"
    "    let p4: GuardedBe[U16] val = object val is GuardedBe[U16]\n"
    "      fun tag bar() => None\n"
    "    end\n"
    "    p4.bar()\n"
    "    let p5: GuardedBe[U8] val = object val is GuardedBe[U8]\n"
    "      fun tag bar() => None\n"
    "    end\n"
    "    p5.bar()\n"
    "    check_group[U16]()\n"
    "    let f = {(): U32 =>\n"
    "      let o = object\n"
    "        let x: U32 = (if true then return 1 end; 0)\n"
    "      end\n"
    "      0\n"
    "    }\n"
    "    f()\n"
    "    let bare_ret = object\n"
    "      let x: U32 = (if false then return end; 0)\n"
    "    end\n"
    "  fun check_group[B: Any val]() =>\n"
    "    let a_grp: GuardedBe[B] tag = object is GuardedBe[B] end\n"
    "    a_grp.bar()\n"
    "    let p_fun: GuardedFun[B] val = object val is GuardedFun[B] end\n"
    "    p_fun.bar()\n"
    "    let p3: GuardedBe[B] val = object val is GuardedBe[B]\n"
    "      fun tag bar() => None\n"
    "      fun tag bar() iftype B <: U8 => None\n"
    "    end\n"
    "    p3.bar()\n";

  add_module("other", other);
  DO(test_compile(src, "ir"));

  const struct
  {
    const char* name;
    const char* src;
    const char* err;
    const char* err2;
  } bad_cases[] = {
    {"non_tag_cap_on_inherited_be",
      "trait WithBe\n"
      "  be bar() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object ref is WithBe end\n",
      "object literals with behaviours are actors and so must have tag "
      "capability", NULL},
    {"return_in_inherited_be_actor_field_init",
      "trait WithBe\n"
      "  be bar() => None\n"
      "class C\n"
      "  fun f(): U32 =>\n"
      "    let o = object is WithBe\n"
      "      let x: U32 = (return 1)\n"
      "    end\n"
      "    0\n",
      "return must occur in a method body", NULL},
    {"return_in_lambda_capture_in_inherited_be_actor_field_init",
      "trait WithBe\n"
      "  be bar() => None\n"
      "class C\n"
      "  fun f(): U32 =>\n"
      "    let o = object is WithBe\n"
      "      let l: Any = {()(x: U32 = (return 1)) => None}\n"
      "    end\n"
      "    0\n",
      "return must occur in a method body", NULL},
    {"return_in_nested_non_actor_in_inherited_be_actor_field_init",
      "trait WithBe\n"
      "  be bar() => None\n"
      "class C\n"
      "  fun f(): U32 =>\n"
      "    let o = object is WithBe\n"
      "      let inner: Any = object\n"
      "        let x: U32 = (return 1)\n"
      "      end\n"
      "    end\n"
      "    0\n",
      "return must occur in a method body", NULL},
    {"return_value_in_non_actor_field_init_in_ctor",
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object\n"
      "      let x: U32 = (return 1)\n"
      "    end\n",
      "A return in a constructor or a behaviour can't return a value", NULL},
    {"return_value_in_nested_non_actor_field_init_in_be",
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  be go() =>\n"
      "    let o = object\n"
      "      let inner: Any = object\n"
      "        let x: U32 = (return 1)\n"
      "      end\n"
      "    end\n",
      "A return in a constructor or a behaviour can't return a value", NULL},
    {"break_in_inherited_be_actor_field_init",
      "trait WithBe\n"
      "  be bar() => None\n"
      "class C\n"
      "  fun f() =>\n"
      "    while true do\n"
      "      let o = object is WithBe\n"
      "        let x: U32 = (break)\n"
      "      end\n"
      "    end\n",
      "must be in a loop", NULL},
    {"unguarded_fun_tag_only_still_inherits_guarded_be",
      "trait GuardedBe[A: Any val]\n"
      "  be bar() => None\n"
      "  be bar() iftype A <: U8 => None\n"
      "class C[B: Any val]\n"
      "  fun f() =>\n"
      "    let o = object val is GuardedBe[B]\n"
      "      fun tag bar() => None\n"
      "    end\n",
      "cannot add a behaviour (bar) to a primitive", NULL},
    {"partial_override_of_two_behaviours_still_lifts",
      "trait TwoBe\n"
      "  be bar() => None\n"
      "  be baz() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object val is TwoBe\n"
      "      fun tag bar() => None\n"
      "    end\n",
      "object literals with behaviours are actors and so must have tag "
      "capability", NULL},
    {"return_in_nested_actor_in_inherited_be_actor_field_init",
      "trait WithBe\n"
      "  be bar() => None\n"
      "class C\n"
      "  fun f(): U32 =>\n"
      "    let o = object is WithBe\n"
      "      let inner: Any tag = object is WithBe\n"
      "        let x: U32 = (return 1)\n"
      "      end\n"
      "    end\n"
      "    0\n",
      "return must occur in a method body", NULL},
    {"non_sendable_capture_in_inherited_be_actor_field_init",
      "trait WithBe\n"
      "  be bar() => None\n"
      "class Holder\n"
      "  var n: U32 = 0\n"
      "class C\n"
      "  fun f() =>\n"
      "    let h: Holder ref = Holder\n"
      "    let o = object is WithBe\n"
      "      let captured: Holder ref = h\n"
      "    end\n",
      "this parameter must be sendable", NULL},
    {"omitted_cap_fun_does_not_prevent_actor_lifting",
      "trait WithBe\n"
      "  be bar() => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let o = object val is WithBe\n"
      "      fun bar() => None\n"
      "    end\n",
      "object literals with behaviours are actors and so must have tag "
      "capability",
      "type does not implement its provides list"},
  };

  for(const auto& tc : bad_cases)
  {
    SCOPED_TRACE(tc.name);
    TearDown();
    SetUp();
    if(tc.err2 != NULL)
    {
      TEST_ERRORS_2(tc.src, tc.err, tc.err2);
    }
    else
    {
      TEST_ERRORS_1(tc.src, tc.err);
    }
  }
}


// The compiler copies the type that is written for a literal's field or a
// capture. A mistake in that type is reported once.
TEST_F(LambdaTest, ErrorInTypeOfLiteralFieldIsReportedOnce)
{
  static const char* constraint = "type argument is outside its constraint";
  static const struct { const char* method; const char* error; size_t line; }
    cases[] =
  {
    {"  fun f() => object let y: (B[String] | None) = None end\n", constraint,
      4},
    {"  fun f() => object var y: (B[String] | None) = None end\n", constraint,
      4},
    {"  fun f(a: A) => object let y: A iso = a end\n",
      "can't apply capability 'iso' to type parameter 'A'", 4},
    {"  fun f() => {()(y: (B[String] | None) = None): None => None}\n",
      constraint, 4},
    {"  fun f() => {()(_: (B[String] | None) = None): None => None}\n",
      constraint, 4},
    // One literal is in the other.
    {"  fun f() =>\n"
      "    object\n"
      "      let o: Any = object let y: (B[String] | None) = None end\n"
      "    end\n", constraint, 6},
    // The literal is in a default argument.
    {"  fun f(x: Any = object let y: (B[String] | None) = None end) => None\n",
      constraint, 4},
    // The iftype narrows A where the lambda is, and not in the literal's class.
    {"  fun f(x: U8) =>\n"
      "    match x\n"
      "    | 1\n"
      "    | 2 =>\n"
      "      iftype A <: String then\n"
      "        {()(y: (B[A] | None) = None): None => None}\n"
      "      end\n"
      "    end\n", constraint, 9},
    // Something around the literal is copied too.
    {"  let l: Any = object let y: (B[String] | None) = None end\n"
      "  new create() => None\n"
      "  new two() => None\n", constraint, 4},
    {"  fun f(x: U8) =>\n"
      "    match x\n"
      "    | 1\n"
      "    | 2 => object let y: (B[String] | None) = None end\n"
      "    end\n", constraint, 7},
    // These get one copy of the type, or stop at the first error.
    {"  fun f() =>\n"
      "    object\n"
      "      let y: (B[String] | None) = None\n"
      "      be g() => None\n"
      "    end\n", constraint, 6},
    {"  fun f(a: T) => object let y: T val = a end\n",
      "can't apply a capability to a tuple type alias", 4}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "type T is (U8, U8)\n"
      "class B[A: U8]\n"
      "class C[A]\n" + std::string(c.method);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);
    DO(check_error_line(0, c.line));
  }
}


// A mistake in the type of a captured variable is reported at the variable's
// declaration, and once more for the literal.
TEST_F(LambdaTest, ErrorInTypeOfCapturedVariableIsReportedTwice)
{
  const char* src =
    "class B[A: U8]\n"
    "class C\n"
    "  fun f(y: (B[String] | None)) => {(): Any => y}\n";
  const char* error = "type argument is outside its constraint";

  TEST_ERRORS_2(src, error, error);
}


// Each instantiation of the method can have a mistake of its own in the type of
// the literal's field.
TEST_F(LambdaTest, ErrorsOfInstantiationsInTypeOfLiteralFieldAreAllReported)
{
  const char* src =
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "interface val Rise1[A]\n"
    "  fun g(): Rise1[Array[A]]\n"
    "interface val Rise2[A]\n"
    "  fun g(): Rise2[Array[A]]\n"
    "primitive P\n"
    "  fun f[A: Any val, B: Any val]() =>\n"
    "    object\n"
    "      let y: (Array[((A, U8) | (B, U8))] | None) = None\n"
    "      fun h(): U8 => 1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[Grow1[U8], Grow2[U8]]()\n"
    "    P.f[Rise1[U8], Rise2[U8]]()\n";

  const char* error = "can't compile this type: the compiler can't decide";
  const char* errs[] = {error, error, NULL};
  DO(test_expected_errors(src, "reach", errs));
  DO(check_info_at(0, "the type is ((Grow1[U8 val] val, U8 val) | "
    "(Grow2[U8 val] val, U8 val))", 12, 30));
  DO(check_info_at(1, "the type is ((Rise1[U8 val] val, U8 val) | "
    "(Rise2[U8 val] val, U8 val))", 12, 30));
}


// The same mistake at another place is another mistake.
TEST_F(LambdaTest, ErrorsInTypesOfTwoLiteralFieldsAreBothReported)
{
  const char* error = "type argument is outside its constraint";
  static const struct { const char* literal; size_t first; size_t second; }
    cases[] =
  {
    {"object\n"
      "      let y: (B[String] | None) = None\n"
      "      let z: (B[String] | None) = None\n"
      "    end", 6, 5},
    {"{()(\n"
      "      y: (B[String] | None) = None,\n"
      "      z: (B[String] | None) = None): None => None}", 5, 6}
  };

  for(const auto& c : cases)
  {
    std::string src =
      "class B[A: U8]\n"
      "primitive P\n"
      "  fun f() =>\n"
      "    " + std::string(c.literal) + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_2(src.c_str(), error, error);
    DO(check_error_line(0, c.first));
    DO(check_error_line(1, c.second));
  }
}


// A lambda type has no scope of its own. The types in it can use what the
// guard, the iftypes and the other type parameters around it say, like any
// other type.
TEST_F(LambdaTest, LambdaTypeUsesTheScopeAroundIt)
{
  const char* const sources[] =
  {
    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: Foo =>\n"
    "    let l: ({(C[A])} val | None) = None\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: Foo =>\n"
    "    let l: ({[X: C[A]](X)} val | None) = None\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val](l: ({(A)} val | None)) => None\n"
    "  fun f[A: Any val](l: ({(A)} val | None)) iftype A <: Foo =>\n"
    "    let m: ({(C[A])} val | None) = None\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: Foo then\n"
    "      let l: ({(C[A])} val | None) = None\n"
    "    end\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: Foo =>\n"
    "    let l: @{(C[A]): None} = @{(x: C[A]): None => None}\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: Foo =>\n"
    "    let l: ({({(C[A])} val)} val | None) = None\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "trait T1\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: Foo =>\n"
    "    let l: ({(C[A])} val | None) = None\n"
    "class D is T1\n",

    "trait val Foo\n"
    "  fun n(): U8 => 1\n"
    "class val C[T: Foo]\n"
    "  let t: T\n"
    "  new val create(t': T) => t = t'\n"
    "  fun g(): U8 => t.n()\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A): U8 => 0\n"
    "  fun f[A: Any val](a: A): U8 iftype A <: Foo =>\n"
    "    let l: {(C[A]): U8} val = {(c: C[A]): U8 => c.g()}\n"
    "    l(C[A](a))\n",

    "class Box[X]\n"
    "class C[A, B: (Box[A] & Box[String val])]\n"
    "  fun reg(l: ({(A box)} val | None)): None => None\n"
    "  fun bare(f: @{(A box): None}): None => None\n",

    "class Box[X]\n"
    "class C[A, B: (Box[A] & Box[String val])]\n"
    "  fun reg(): ({(): A box} val | None) => None\n",

    "class Box[X]\n"
    "class C[A, B: (Box[A] & Box[String val])]\n"
    "  var l: ({(A box)} val | None) = None\n",

    "class Box[X]\n"
    "class C[A, B: Any #any]\n"
    "  fun f() =>\n"
    "    iftype B <: (Box[A] & Box[String val]) then\n"
    "      let l: ({(A box)} val | None) = None\n"
    "    end\n",

    "class Box[X]\n"
    "class C[A, B: (Box[A] & Box[String val])]\n"
    "  fun f(l: ({[X: A](X box)} val | None)) => None\n",

    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: Any #any then\n"
    "      let l: ({[X: A](X box)} val | None) = None\n"
    "    end\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: U8 val]() =>\n"
    "    iftype A <: String val then\n"
    "      let l: ({(C[A])} val | None) = None\n"
    "    end\n",

    // The iftype's branch never runs, so its types don't matter.
    "class C\n"
    "trait OnlyTag[X: C tag]\n"
    "primitive P\n"
    "  fun f[A: C box]() =>\n"
    "    iftype A! <: C val then\n"
    "      let l: ({(OnlyTag[A])} val | None) = None\n"
    "    end\n"
  };

  for(const char* src : sources)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "verify"));
  }
}


// this->String iso can be an iso, also in a primitive. A lambda type in a guard
// has the same `this` as any other type there.
TEST_F(LambdaTest, LambdaTypeInGuardUsesTheReceiverOfTheMethod)
{
  const char* const types[] =
    {"ValOrTag[this->String iso]", "{(): ValOrTag[this->String iso]}"};

  for(const char* type : types)
  {
    std::string methods = std::string(
      "  fun box f[A](x: A) => None\n"
      "  fun box f[A](x: A) iftype A <: ") + type + " => None\n";
    const char* const def =
      "class val ValOrTag[A: (String val | String tag)]\n";

    for(const char* entity : {"class", "primitive"})
    {
      SCOPED_TRACE(type);
      TearDown();
      SetUp();
      TEST_ERRORS_1((std::string(def) + entity + " P\n" + methods).c_str(),
        "type argument is outside its constraint");
    }
  }
}


// The types in a lambda type are checked wherever the program can write one,
// also if nothing is left of the type after it's simplified.
TEST_F(LambdaTest, LambdaTypeIsCheckedWhereItIsWritten)
{
  const char* const outside = "type argument is outside its constraint";
  const char* const bare = "allows bare types; only 'val' is allowed here";
  const char* const leaves = "valid only where the iftype's condition holds";

  const struct { const char* src; const char* err; } cases[] =
  {
    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "type Id[X] is X\n"
      "primitive P\n"
      "  fun f[A: Any val](x: Id[{(C[A])} val]) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "type Cc[X: Foo] is C[X]\n"
      "primitive P\n"
      "  fun f[A: Any val](x: {(Cc[A])} val) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: AnyV) =>\n"
      "    try x as {(C[A])} val end\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: @{(C[A]): None}) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A, B: {(A box)} val]\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A, B: Any #any = {(A box)} val]\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun g[X: Any #any]() => None\n"
      "  fun f[A]() => g[{(A box)} val]()\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "interface I2[A]\n"
      "  fun f(x: {(A box)} val): None\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A, B: Any #any]() =>\n"
      "    iftype B <: {(A box)} val then None end\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A]\n"
      "  fun f(x: {({(A box)} val)} val) => None\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    object\n"
      "      var l: ({(A box)} val | None) = None\n"
      "    end\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A]\n"
      "  fun f(x: {[X: Box[A box]](X)} val) => None\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A] is Tr[{(A box)} val]\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A]\n"
      "  fun f(x: Box[{(A box)} val]) => None\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "trait T2[A]\n"
      "  fun f(x: {(A box)} val) => None\n"
      "class D is T2[U8]\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun g[X: Any #any]() => None\n"
      "  fun f[A: Any val]() => g[{(C[A])} val]()\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val, B: {(C[A])} val]() => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: ({(C[A])} val | None) = None) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A: Any val]\n"
      "  let x: Array[{(C[A])} val] = Array[{(C[A])} val]\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any #any]() => None\n"
      "  fun f[A: Any val, B: Any #any]() iftype B <: {(C[A])} val => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any #any]() =>\n"
      "    iftype B <: {(C[A])} val then None end\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: {[X: C[A]](X)} val) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: ({(C[A])} val, U8)) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    {() =>\n"
      "      let l: ({(C[A])} val | None) = None\n"
      "    }\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    {(x: {(C[A])} val) => None}\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: Any val) =>\n"
      "    match x | let l: {(C[A])} val => None end\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: {({(C[A])} val)} val) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: {(): {(C[A])} val} val) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    object\n"
      "      var l: ({(C[A])} val | None) = None\n"
      "    end\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A: Any val] is Tr[{(C[A])} val]\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "interface I1\n"
      "  fun f[A: Any val](x: {(C[A])} val): None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "class E[A: Any val, B: Any #any = {(C[A])} val]\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "trait T1[A: Any val]\n"
      "  fun f(x: {(C[A])} val) => None\n"
      "class D is T1[U8]\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "trait T1[A: Any val]\n"
      "  fun f(): ({(C[A])} val | None) => None\n"
      "class D is T1[U8]\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val](x: Box[{(C[A])} val]) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Box[X]\n"
      "trait Tr[X]\n"
      "interface val AnyV\n"
      "primitive P\n"
      "  fun f[A: Any val, Z](x: {(C[A], Z): Z} val) => None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    iftype A <: Foo then None else\n"
      "      let l: ({(C[A])} val | None) = None\n"
      "    end\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f() =>\n"
      "    let l: ({[X: Any val](C[X])} val | None) = None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type Opt[T: Foo] is (T | None)\n"
      "primitive P\n"
      "  fun f[A: Any val](x: ({(box->Opt[A])} val | None)) => None\n",
      outside
    },

    {
      "type First[T, U] is T\n"
      "primitive P\n"
      "  fun f[A: Any val, B](x: box->First[A, {(B box)} val]) => None\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    let x = iftype A <: Foo then\n"
      "      let l: ({(C[A])} val | None) = None\n"
      "      l\n"
      "    else None end\n",
      leaves
    },

    // `Any val` covers the other member of the constraint.
    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    let l: ({[X: (C[A] | Any val)](X)} val | None) = None\n",
      outside
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    object\n"
      "      fun g() =>\n"
      "        let l: ({[X: (C[A] | Any val)](X)} val | None) = None\n"
      "    end\n",
      outside
    },

    {
      "class val Box[X]\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    object\n"
      "      fun g() =>\n"
      "        let l: ({[X: (Box[A box] | Any val)](X)} val | None) = None\n"
      "    end\n",
      bare
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type Al[A: Any val] is {(C[A])} val\n"
      "primitive P\n"
      "  fun f() => None\n",
      outside
    }
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    DO(test_error(c.src, "expr"));
    ASSERT_NE((errormsg_t*)NULL, errors_get_first(opt.check.errors));

    // A literal can take its types from a lambda type, and report the same
    // error again.
    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
      EXPECT_NE((char*)NULL, (char*)strstr(e->msg, c.err)) << e->msg;
  }
}


// Every rule about a type uses what the scope around a lambda type says: those
// for viewpoints, intersection types and parameters, too.
TEST_F(LambdaTest, LambdaTypePartsUseTheScopeAroundThem)
{
  const char* const sources[] =
  {
    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "primitive P\n"
    "  fun f[T: Person #any]() => None\n"
    "  fun f[T: Person #any]() iftype T <: Person #read =>\n"
    "    let l: ({(T->Label)} val | None) = None\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "primitive P\n"
    "  fun f[T: Person #any]() =>\n"
    "    iftype T <: Person #read then\n"
    "      let l: ({(): T->Label} val | None) = None\n"
    "    end\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "type V[A: Person #any] is A->Label\n"
    "primitive P\n"
    "  fun f[T: Person #any]() =>\n"
    "    iftype T <: Person #read then\n"
    "      let l: ({(V[T])} val | None) = None\n"
    "    end\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "class Bx[X]\n"
    "primitive P\n"
    "  fun f[T: Person #any]() =>\n"
    "    iftype T <: Person #read then\n"
    "      let l: ({({(Bx[T->Label])} val)} val | None) = None\n"
    "    end\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "primitive P\n"
    "  fun f[T: Person #any]() =>\n"
    "    iftype T <: Person #read then\n"
    "      let l: ({[X: T](X->Label)} val | None) = None\n"
    "    end\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "type Al[A: Person #any] is {(A->Label)} val\n"
    "primitive P\n"
    "  fun f[T: Person #read](x: Al[T]) => None\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "type Al[A: Person #any] is {[X: A](X->Label)} val\n"
    "primitive P\n"
    "  fun f(x: Al[Person ref]) => None\n",

    "trait Tra\n"
    "trait Trb\n"
    "class Conc is (Tra & Trb)\n"
    "primitive P\n"
    "  fun f[A: Conc #any]() =>\n"
    "    iftype A <: Conc #read then\n"
    "      let l: ({((A->Tra & A->Trb))} val | None) = None\n"
    "    end\n",

    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: Any val then\n"
    "      let l: ({(A^)} val | None) = None\n"
    "    end\n",

    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: Any val then\n"
    "      let l: ({({(A^)} val)} val | None) = None\n"
    "    end\n",

    "primitive P\n"
    "  fun f[A]() =>\n"
    "    iftype A <: Any val then\n"
    "      let l: ({[X: A](X^)} val | None) = None\n"
    "    end\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    iftype A <: Foo then\n"
    "      let l: ({[X: (C[A] | Any val)](X)} val | None) = None\n"
    "    end\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "primitive P\n"
    "  fun f[A: Any val]() => None\n"
    "  fun f[A: Any val]() iftype A <: Foo =>\n"
    "    {() =>\n"
    "      let l: ({(C[A])} val | None) = None\n"
    "    }\n",

    "type First[T, U] is T\n"
    "class val C[T: Any val]\n"
    "class K[A: Any val, B: Any val]\n"
    "  var x: (box->First[A, {(C[B])} val] | None) = None\n",

    "trait val Foo\n"
    "struct S\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    let x = iftype A <: Foo then\n"
    "      let l: ({(A, Array[S])} val | None) = None\n"
    "      l\n"
    "    else None end\n",

    "trait val Foo\n"
    "struct S\n"
    "class val D[X, Y]\n"
    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    let x = iftype A <: Foo then\n"
    "      let l: (D[A, Array[S]] | None) = None\n"
    "      l\n"
    "    else None end\n",

    "type MakeGen[X] is {[A: X](A tag): None}\n",

    "type Al[A] is {(A^)} val\n"
    "primitive P\n"
    "  fun f(x: Al[U8]) => None\n",

    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "class Impl\n"
    "  fun f(): GrowThree[W[U8]] => f()\n"
    "class K\n"
    "type Undecided is (Impl val & GrowTwo[U8] val)\n"
    "type RefOrUndecided is (K ref | Undecided)\n"
    "class Box[X]\n"
    "type F[A: RefOrUndecided] is {(A ref)} val\n",

    "class K\n"
    "type F[A: Any #any] is {[X: (A & K ref)](X)} val\n"
    "primitive P\n"
    "  fun f(x: F[K ref]) => None\n",

    "class K\n"
    "primitive P\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype A <: Any val then\n"
    "      let l: ({[X: (A & K val)](X)} val | None) = None\n"
    "    end\n",

    "trait val Foo\n"
    "class val C[T: Foo]\n"
    "type First[T, U] is T\n"
    "class K[A: Foo]\n"
    "  fun f(l: ({(First[String, C[A]])} val | None)) => None\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "class Bx[X]\n"
    "type D[T: Person #any, F: ({(T->Label)} val | Label)] is Bx[F]\n"
    "class K\n"
    "  fun f(l: D[Person ref, Label]) => None\n",

    "struct S\n"
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    let x = iftype A <: Any val then\n"
    "      let l: ({(A, NullablePointer[S])} val | None) = None\n"
    "      l\n"
    "    else None end\n",

    "struct S\n"
    "primitive P\n"
    "  fun f[A]() =>\n"
    "    let x = iftype A <: Any val then\n"
    "      let l: ({(A, Pointer[S])} val | None) = None\n"
    "      l\n"
    "    else None end\n",

    "trait Tra\n"
    "trait Trb\n"
    "type First[T, U] is T\n"
    "primitive P\n"
    "  fun f[A: Any val, B](x: First[A, {((Tra ref & Trb box), B)} val]) "
      "=> None\n",

    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "class Boxed[X]\n"
    "  let v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun g() =>\n"
    "    let y: ({(this->T)} val | None) = None\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "class Bx[T]\n"
    "type Al[A: Person #any] is Bx[{(A->Label)} val]\n"
    "primitive P\n"
    "  fun f[A: Person #read]() =>\n"
    "    Al[A].create()\n"
    "    None\n",

    "primitive P\n"
    "  fun f[A: Any val]() =>\n"
    "    let o = {()(q: ({(A^)} val | None) = None) => None}\n",

    "primitive P\n"
    "  fun g[X](x: U8) => None\n"
    "  fun f[A: Any val]() =>\n"
    "    let o = P~g[{(A^)} val]()\n"
    "    None\n",

    "class Label\n"
    "class Person\n"
    "  let label: Label = Label\n"
    "type Ph[X] is None\n"
    "type Al[A: Person #any] is Ph[{(A->Label)} val]\n"
    "primitive P\n"
    "  fun f(x: Al[Person ref]) => None\n",

    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "class Boxed[X]\n"
    "  let v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "type Ph[A] is (None | String)\n"
    "class C[T: Boxed[Grow1[U8]] #read]\n"
    "  fun g() =>\n"
    "    iftype T <: Boxed[Grow2[U8]] val then\n"
    "      let y: ({(Ph[this->T])} val | None) = None\n"
    "    end\n",

    "class Bx[X]\n"
    "type Al[A] is {[Z: Any #any]({(Bx[Z]): Bx[U8]} val)} val\n"
    "primitive P\n"
    "  fun f[A](x: Al[A]) => None\n",

    "type F[A: Any #any] is {((A | String iso^))} val\n"
    "primitive P\n"
    "  fun f(x: F[Any tag]) => None\n",

    "type F[A] is {((Array[A] tag | Array[String] iso^))} val\n"
    "primitive P\n"
    "  fun f(x: F[String]) => None\n",

    "type F[A: Any #any] is {((U8, (A | String iso^)))} val\n"
    "primitive P\n"
    "  fun f(x: F[Any tag]) => None\n"
  };

  for(const char* src : sources)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src, "verify"));
  }
}


// Each of those rules is checked where the program writes the lambda type, and
// reports an error once.
TEST_F(LambdaTest, LambdaTypePartsAreCheckedWhereTheTypeIsWritten)
{
  const struct
  {
    const char* src;
    const char* err;
    size_t count;
    size_t line;
    size_t pos;
  } cases[] =
  {
    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "primitive P\n"
      "  fun f[T: Person #any]() =>\n"
      "    let l: ({(T->Label)} val | None) = None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 13
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type V[A: Person #any] is A->Label\n"
      "primitive P\n"
      "  fun f[T: Person #any]() =>\n"
      "    let l: ({(V[T])} val | None) = None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 7, 13
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[X]\n"
      "primitive P\n"
      "  fun f[T: Person #any]() =>\n"
      "    let l: ({({(Bx[T->Label])} val)} val | None) = None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 7, 13
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class K[T: Person #any]\n"
      "  let x: ({(T->Label)} val | None) = None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 5, 11
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "trait Q\n"
      "  fun f[T: Person #any]() =>\n"
      "    let l: ({(T->Label)} val | None) = None\n"
      "class Q1 is Q\n"
      "class Q2 is Q\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 13
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Al[A: Person #any] is {(A->Label)} val\n"
      "primitive P\n"
      "  fun f[T: Person #any](x: Al[T]) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 28
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Al[A: Person #any] is {(A->Label)} val\n"
      "primitive P\n"
      "  fun f[T: Person #any](x: {(Al[T])} val) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 28
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Al[A: Person #any] is {(A->Label)} val\n"
      "class K[T: Person #any]\n"
      "  let x: (Al[T] | None) = None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 11
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Al[A: Person #any] is {(A->Label)}\n"
      "class K[T: Person #any] is Al[T]\n"
      "  fun apply(x: Label tag) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 4, 28
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Al[A: Person #any] is {[X: A](X->Label)} val\n"
      "primitive P\n"
      "  fun f(x: Al[Person tag]) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 12
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Al[A: Person #any] is {[X: Person #any](X->Label, A)} val\n",
      "can be a tag, and nothing can be read through a tag",
      1, 4, 28
    },

    {
      "trait Tra\n"
      "trait Trb\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({((Tra ref & Trb val), A)} val | None) = None\n",
      "can't be members of the same intersection type",
      1, 5, 13
    },

    {
      "class Bx[X]\n"
      "trait Tra\n"
      "trait Trb\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({({(Bx[(Tra ref & Trb val)], A)} val)} val | None) = "
        "None\n",
      "can't be members of the same intersection type",
      1, 6, 13
    },

    {
      "class Bx[X]\n"
      "trait Tra\n"
      "trait Trb\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({[X: (Bx[(Tra ref & Trb val)] box | Any #any)](X, A)} "
        "val | None) = None\n",
      "can't be members of the same intersection type",
      1, 6, 13
    },

    {
      "trait Tra\n"
      "trait Trb\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({[X: ({((Tra ref & Trb val), A)} val | Any val)](X)} "
        "val | None) = None\n",
      "can't be members of the same intersection type",
      1, 5, 13
    },

    {
      "trait Tra\n"
      "trait Trb\n"
      "class K[A]\n"
      "  let x: ({((Tra ref & Trb val), A)} val | None) = None\n",
      "can't be members of the same intersection type",
      1, 4, 11
    },

    {
      "trait Tra\n"
      "trait Trb\n"
      "trait Q\n"
      "  fun f[A]() =>\n"
      "    let l: ({((Tra ref & Trb val), A)} val | None) = None\n"
      "class Q1 is Q\n"
      "class Q2 is Q\n",
      "can't be members of the same intersection type",
      1, 5, 13
    },

    {
      "trait Tra\n"
      "trait Trb\n"
      "type Al[A] is {((Tra ref & Trb val), A)} val\n"
      "primitive P\n"
      "  fun f(x: Al[U8]) => None\n",
      "can't be members of the same intersection type",
      1, 5, 12
    },

    {
      "trait val Foo\n"
      "trait val N[T: Foo, X: (String val | String box)]\n"
      "primitive P\n"
      "  fun box f[A: Any val]() =>\n"
      "    iftype A <: Foo then\n"
      "      let l: ({((N[A, this->String ref] val & Any val)): None} val "
        "| None) = None\n"
      "    end\n",
      "type argument is outside its constraint",
      1, 6, 19
    },

    {
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({(A^)} val | None) = None\n",
      "illegal type for parameter",
      1, 3, 13
    },

    {
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({({(A^)} val)} val | None) = None\n",
      "illegal type for parameter",
      1, 3, 13
    },

    {
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let l: ({[X](X^, A)} val | None) = None\n",
      "illegal type for parameter",
      1, 3, 13
    },

    {
      "type Al[A] is {(A^)} val\n"
      "primitive P\n"
      "  fun f(x: Al[String iso]) => None\n",
      "illegal type for parameter",
      1, 3, 12
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class val E[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val](l: ({(C[A], E[A])} val | None)): None => None\n",
      "type argument is outside its constraint",
      2, 5, 28
    },

    {
      "trait val Foo\n"
      "type First[T, U] is T\n"
      "class val C[T: Foo]\n"
      "class K[A: Any val, B: Any val]\n"
      "  var x: (box->First[A, {(C[B])} val] | None) = None\n",
      "type argument is outside its constraint",
      1, 5, 28
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type First[T, U] is T\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](x: box->First[A, {(C[B])} val]) => "
        "None\n",
      "type argument is outside its constraint",
      1, 5, 53
    },

    {
      "type Al[A: Any val] is {[X](X box, A)} val\n",
      "allows bare types; only 'val' is allowed here",
      1, 1, 24
    },

    {
      "type T[A] is {({[X](X box, A)} val)} val\n",
      "allows bare types; only 'val' is allowed here",
      1, 1, 14
    },

    {
      "type T[A] is {[X](A, {(X box)} val)} val\n"
      "primitive P\n"
      "  fun f(x: (T[U8] | None)) => None\n",
      "allows bare types; only 'val' is allowed here",
      2, 1, 14
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "primitive P\n"
      "  fun f[T: Person #any](): Any tag =>\n"
      "    let x = iftype T <: Person #read then\n"
      "      let l: ({(T->Label)} val | None) = None\n"
      "      l\n"
      "    else None end\n"
      "    x\n",
      "valid only where the iftype's condition holds",
      1, 8, 7
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "primitive P\n"
      "  fun f[T: Person #any](): Any tag =>\n"
      "    let x = iftype T <: Person #read then\n"
      "      let l: ({({(T->Label)} val)} val | None) = None\n"
      "      l\n"
      "    else None end\n"
      "    x\n",
      "valid only where the iftype's condition holds",
      1, 8, 7
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "primitive P\n"
      "  fun f[T: Person #any](): Any tag =>\n"
      "    let x = iftype T <: Person #read then\n"
      "      let l: ({[X: T](X->Label)} val | None) = None\n"
      "      l\n"
      "    else None end\n"
      "    x\n",
      "valid only where the iftype's condition holds",
      1, 8, 7
    },

    {
      "trait Tra\n"
      "trait Trb\n"
      "class Conc is (Tra & Trb)\n"
      "primitive P\n"
      "  fun f[A: Conc #any](): Any tag =>\n"
      "    let x = iftype A <: Conc #read then\n"
      "      let l: ({((A->Tra & A->Trb))} val | None) = None\n"
      "      l\n"
      "    else None end\n"
      "    x\n",
      "valid only where the iftype's condition holds",
      1, 8, 7
    },

    {
      "primitive P\n"
      "  fun f[A](): Any tag =>\n"
      "    let x = iftype A <: Any val then\n"
      "      let l: ({(A^)} val | None) = None\n"
      "      l\n"
      "    else None end\n"
      "    x\n",
      "valid only where the iftype's condition holds",
      1, 5, 7
    },

    {
      "class W[A]\n"
      "interface GrowTwo[A]\n"
      "  fun f(): GrowTwo[W[A]]\n"
      "interface GrowThree[A]\n"
      "  fun f(): GrowThree[W[A]]\n"
      "class Impl\n"
      "  fun f(): GrowThree[W[U8]] => f()\n"
      "class K\n"
      "type Undecided is (Impl val & GrowTwo[U8] val)\n"
      "type RefOrUndecided is (K ref | Undecided)\n"
      "class Box[X]\n"
      "class C[A: RefOrUndecided]\n"
      "  fun f(x: {(A ref)} val) => None\n",
      "can't apply capability 'ref' to type parameter 'A'",
      1, 13, 12
    },

    {
      "class K\n"
      "primitive P\n"
      "  fun f[A: Any #any]() =>\n"
      "    iftype A <: Any val then\n"
      "      let l: ({[X: (A & K ref)](X)} val | None) = None\n"
      "    end\n",
      "type parameter constraint has no valid capability",
      1, 5, 15
    },

    {
      "class K\n"
      "type F[A: Any #any] is {[X: (A & K ref)](X)} val\n"
      "primitive P\n"
      "  fun f(x: F[K val]) => None\n",
      "type parameter constraint has no valid capability",
      1, 4, 12
    },

    {
      "type F[A: Any #any] is (None | {(A^): Array[F[A]]} val)\n"
      "primitive P\n"
      "  fun f(x: F[String iso]) => None\n",
      "illegal type for parameter",
      1, 3, 12
    },

    {
      "interface val Grow1[A]\n"
      "  fun f(): Grow1[Array[A]]\n"
      "interface val Grow2[A]\n"
      "  fun f(): Grow2[Array[A]]\n"
      "class Boxed[X]\n"
      "  let v: X\n"
      "  new create(v': X) => v = consume v'\n"
      "class C[T: Boxed[Grow1[U8]] #read]\n"
      "  fun g() =>\n"
      "    iftype T <: Boxed[Grow2[U8]] val then\n"
      "      let y: ({(this->T)} val | None) = None\n"
      "    end\n",
      "can't determine whether 'this->' can be removed from the type",
      1, 11, 15
    },

    {
      "interface val Grow1[A]\n"
      "  fun f(): Grow1[Array[A]]\n"
      "interface val Grow2[A]\n"
      "  fun f(): Grow2[Array[A]]\n"
      "class Boxed[X]\n"
      "  let v: X\n"
      "  new create(v': X) => v = consume v'\n"
      "class C[T: Boxed[Grow1[U8]] #read]\n"
      "  fun g() =>\n"
      "    iftype T <: Boxed[Grow2[U8]] val then\n"
      "      let y: ({(): this->T} val | None) = None\n"
      "    end\n",
      "can't determine whether 'this->' can be removed from the type",
      1, 11, 15
    },

    {
      "interface val Grow1[A]\n"
      "  fun f(): Grow1[Array[A]]\n"
      "interface val Grow2[A]\n"
      "  fun f(): Grow2[Array[A]]\n"
      "class Boxed[X]\n"
      "  let v: X\n"
      "  new create(v': X) => v = consume v'\n"
      "class C[T: Boxed[Grow1[U8]] #read]\n"
      "  fun g() =>\n"
      "    iftype T <: Boxed[Grow2[U8]] val then\n"
      "      let y: ({({(this->T)} val)} val | None) = None\n"
      "    end\n",
      "can't determine whether 'this->' can be removed from the type",
      1, 11, 15
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type First[T, U] is T\n"
      "class K[A: Any val]\n"
      "  fun f(l: ({(First[String, C[A]])} val | None)) => None\n",
      "type argument is outside its constraint",
      1, 5, 30
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type First[T, U] is T\n"
      "class K[A: Any val]\n"
      "  fun f(l: ({(): First[String, C[A]]} val | None)) => None\n",
      "type argument is outside its constraint",
      1, 5, 33
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type First[T, U] is T\n"
      "class K[A: Any val]\n"
      "  fun f(l: ({(First[A, First[String, C[A]]])} val | None)) => None\n",
      "type argument is outside its constraint",
      1, 5, 39
    },

    {
      "type First[T, U] is T\n"
      "class K[A]\n"
      "  fun f(l: ({(A, First[String, A box])} val | None)) => None\n",
      "allows bare types; only 'val' is allowed here",
      1, 3, 13
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type First[T, U] is T\n"
      "class K[A: Person #any]\n"
      "  fun f(l: ({(A, First[String, {(A->Label)} val])} val | None)) => "
        "None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 13
    },

    {
      "type First[T, U] is T\n"
      "class K[A]\n"
      "  fun f(l: ({(A, First[String, {(A^)} val])} val | None)) => None\n",
      "illegal type for parameter",
      1, 3, 13
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type First[T, U] is T\n"
      "class K[A: Any val]\n"
      "  fun f(l: ({[X: First[Any val, C[A]]](X)} val | None)) => None\n",
      "type argument is outside its constraint",
      1, 5, 34
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "type First[T, U] is T\n"
      "type Al[A: Any val] is {(A, First[String, C[A]])} val\n"
      "class K\n"
      "  fun f(l: Al[U8]) => None\n",
      "type argument is outside its constraint",
      1, 4, 44
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[X]\n"
      "type First[T, U] is T\n"
      "type Al[A: Person #any] is Bx[First[String, {(A->Label)} val]]\n"
      "class K\n"
      "  fun f(l: Al[Person tag]) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 8, 12
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "class Bx[X]\n"
      "type First[T, U] is T\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    let x = iftype A <: Foo then\n"
      "      let l: (Bx[{(First[String, C[A]])} val] | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 9, 7
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type First[T, U] is T\n"
      "type Read[T: Person #any] is {(T->Label)} val\n"
      "class K\n"
      "  fun f(l: (box->First[String, Read[Person tag]] | None)) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 7, 32
    },

    {
      "type First[T, U] is T\n"
      "primitive P\n"
      "  fun f[A: Any val, B](x: box->First[A, {(B^)} val]) => None\n",
      "illegal type for parameter",
      1, 3, 41
    },

    {
      "type First[T, U] is T\n"
      "class K[A: Any val, B]\n"
      "  let x: (box->First[A, {(B^)} val] | None) = None\n",
      "illegal type for parameter",
      1, 3, 25
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[X]\n"
      "type D[T: Person #any, F: ({(T->Label)} val | Label)] is Bx[F]\n"
      "class K\n"
      "  fun f(l: D[Person tag, Label]) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 7, 12
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Read[T: Person #any] is {(T->Label)} val\n"
      "class K\n"
      "  fun f(l: box->Read[Person tag]) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 6, 17
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[T]\n"
      "type Al[A: Person #any] is Bx[{(A->Label)} val]\n"
      "primitive P\n"
      "  fun f[A: Person #any]() =>\n"
      "    Al[A].create()\n"
      "    None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 8, 7
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[T]\n"
      "type Al[A: Person #any, X = {(A->Label)} val] is Bx[X]\n"
      "primitive P\n"
      "  fun f[A: Person #any]() =>\n"
      "    Al[A].create()\n"
      "    None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 8, 7
    },

    {
      "class Bx[T]\n"
      "type Al[X: Any iso] is Bx[{(X^)} val]\n"
      "primitive P\n"
      "  fun f[A: Any iso]() =>\n"
      "    Al[A].create()\n"
      "    None\n",
      "illegal type for parameter",
      1, 5, 7
    },

    {
      "class Bx[T]\n"
      "type Al[A] is Bx[{(A box)} val]\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    Al[A].create()\n"
      "    None\n",
      "allows bare types; only 'val' is allowed here",
      1, 5, 7
    },

    {
      "class Bx[T]\n"
      "type Al[A] is Bx[A box]\n"
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    Al[A].create()\n"
      "    None\n",
      "allows bare types; only 'val' is allowed here",
      1, 5, 7
    },

    {
      "primitive P\n"
      "  fun g[X](x: U8) => None\n"
      "  fun f[A: Any iso]() =>\n"
      "    let o = P~g[{(A^)} val]()\n"
      "    None\n",
      "illegal type for parameter",
      1, 4, 17
    },

    {
      "primitive P\n"
      "  fun f[A: Any iso]() =>\n"
      "    let o = {()(q: ({(A^)} val | None) = None) => None}\n",
      "illegal type for parameter",
      1, 3, 21
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val](a: Any val): Any tag ? =>\n"
      "    let y = iftype A <: Foo then\n"
      "      let l: {(C[A])} val = a as {(C[A])} val\n"
      "      {()(q: {(C[A])} val = l) => None}\n"
      "    else\n"
      "      return None\n"
      "    end\n"
      "    y\n",
      "type argument is outside its constraint",
      1, 7, 17
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive Id\n"
      "  fun two[X: Any val](x: X, y: U8): X => x\n"
      "primitive P\n"
      "  fun f[A: Any val](a: Any val): Any tag ? =>\n"
      "    let y = iftype A <: Foo then\n"
      "      let l: {(C[A])} val = a as {(C[A])} val\n"
      "      Id~two(l)\n"
      "    else\n"
      "      return None\n"
      "    end\n"
      "    y\n",
      "type argument is outside its constraint",
      1, 8, 17
    },

    {
      "trait val Foo\n"
      "class val C[T: Foo]\n"
      "primitive P\n"
      "  fun f[A: Any val](a: Any val) ? =>\n"
      "    iftype A <: Foo then\n"
      "      let l: {(C[A])} val = a as {(C[A])} val\n"
      "      let o = {() => let k: ({(C[A])} val | None) = None }\n"
      "    end\n",
      "type argument is outside its constraint",
      1, 7, 33
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "type Ph[X] is None\n"
      "type Al[A: Person #any] is Ph[{(A->Label)} val]\n"
      "primitive P\n"
      "  fun f[A: Person #any](x: Al[A]) => None\n",
      "can be a tag, and nothing can be read through a tag",
      1, 7, 28
    },

    {
      "type Ph[X] is None\n"
      "type Al[X: Any iso] is Ph[{(X^)} val]\n"
      "primitive P\n"
      "  fun f[A: Any iso](x: Al[A]) => None\n",
      "illegal type for parameter",
      1, 4, 24
    },

    {
      "struct S\n"
      "class Bx[X]\n"
      "type Al[A] is {[Z: Any #any]({(Bx[Z]): Bx[S]} val)} val\n"
      "primitive P\n"
      "  fun f[A](x: Al[A]) => None\n",
      "a struct cannot be used as a type argument",
      1, 3, 43
    },

    {
      "trait Tr\n"
      "type I[A: Any #any] is (A & Tr ref)\n"
      "type F[A: Any #any] is {[X: I[A]](X)} val\n"
      "class Fo is Tr\n"
      "class Q\n"
      "  let f: (F[Fo iso] | None) = None\n",
      "type parameter constraint has no valid capability",
      1, 6, 11
    },

    {
      "type F[A: Any #any] is {((A | String iso^))} val\n"
      "primitive P\n"
      "  fun f(x: F[U8]) => None\n",
      "illegal type for parameter",
      1, 3, 12
    },

    {
      "type F[A: Any #any] is {((U8 | String iso^), A)} val\n",
      "illegal type for parameter",
      1, 1, 24
    },

    {
      "trait Tr\n"
      "type F[A: Any #any] is {[X: (A & Tr ref)](X)} val\n"
      "class Fo is Tr\n"
      "class Q\n"
      "  let f: (F[Fo iso] | None) = None\n",
      "type parameter constraint has no valid capability",
      1, 5, 11
    },

    {
      "type F[A: Any #any] is {((A, String iso^))} val\n",
      "illegal type for parameter",
      1, 1, 24
    },

    {
      "type F[A: Any #any] is {(Array[A] iso^)} val\n",
      "illegal type for parameter",
      1, 1, 24
    },

    {
      "class Person\n"
      "type V[A: Any #any] is Array[A->Person]\n"
      "primitive P\n"
      "  fun f[A: Person #any]() =>\n"
      "    let x = iftype A <: Person #read then\n"
      "      let l: (V[A] | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 7, 7
    },

    {
      "class Person\n"
      "primitive P\n"
      "  fun f[A: Person #any]() =>\n"
      "    let x = iftype A <: Person #read then\n"
      "      let l: (Array[A->Person] | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 6, 7
    },

    {
      "class Person\n"
      "class Bx[A]\n"
      "primitive P\n"
      "  fun f[A: Person #any]() =>\n"
      "    let x = iftype A <: Person #read then\n"
      "      let l: (Bx[Array[A->Person]] | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 7, 7
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[X]\n"
      "type Read[T: Person #any] is {(T->Label)} val\n"
      "primitive P\n"
      "  fun f[T: Person #any]() =>\n"
      "    let x = iftype T <: Person #read then\n"
      "      let l: (Bx[Read[T]] | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 10, 7
    },

    {
      "class Label\n"
      "class Person\n"
      "  let label: Label = Label\n"
      "class Bx[X]\n"
      "type ReadP[T: Person #any] is Bx[T->Label]\n"
      "primitive P\n"
      "  fun f[T: Person #any]() =>\n"
      "    let x = iftype T <: Person #read then\n"
      "      let l: (Bx[ReadP[T]] | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 10, 7
    },

    {
      "trait val Foo\n"
      "type Ph[X: Foo] is U8\n"
      "primitive P\n"
      "  fun f[A: Any val]() =>\n"
      "    let x = iftype A <: Foo then\n"
      "      let l: ({(Ph[A])} val | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 7, 7
    },

    {
      "primitive P\n"
      "  fun f[A]() =>\n"
      "    let x = iftype A <: Any val then\n"
      "      let l: ({(Array[A^])} val | None) = None\n"
      "      l\n"
      "    else None end\n",
      "valid only where the iftype's condition holds",
      1, 5, 7
    }
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.src);
    TearDown();
    SetUp();
    DO(test_error(c.src, "verify"));
    EXPECT_EQ(c.line, errors_get_first(opt.check.errors)->line);
    EXPECT_EQ(c.pos, errors_get_first(opt.check.errors)->pos);

    size_t count = 0;

    for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
      e = e->next)
    {
      EXPECT_NE((char*)NULL, (char*)strstr(e->msg, c.err)) << e->msg;
      count++;
    }

    EXPECT_EQ(c.count, count);
  }
}


// The types in a lambda type don't depend on the viewpoint that it's behind, so
// checking them once for each viewpoint would double the work at each level.
TEST_F(LambdaTest, NestedLambdaTypesBehindViewpoints)
{
  const int depth = 14;
  std::string src = "class Foo[A: Any val]\n  fun f(g: {(A";

  for(int i = 1; i <= depth; i++)
  {
    std::string outer = (i == 1) ? "A" : "X" + std::to_string(i - 1);
    std::string own = "X" + std::to_string(i);
    src += ", box->{[" + own + ": Any val](" + outer + ", " + own;
  }

  for(int i = 0; i < depth; i++)
    src += ")} ref";

  src += ")} val) => None\n";
  DO(test_compile(src.c_str(), "verify"));
}
