#include <gtest/gtest.h>
#include "util.h"

#include <cstring>
#include <string>
#include <tuple>


// Parsing tests regarding expressions

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class LambdaTest : public PassTest
{
protected:
  // Compiles src to expr, checks that the errors are errs, and checks the line
  // and position of the first error.
  void test_errors_at(const char* src, const char** errs, size_t line,
    size_t pos)
  {
    DO(test_expected_errors(src, "expr", errs));

    errormsg_t* e = errors_get_first(opt.check.errors);
    ASSERT_NE((void*)NULL, e);
    EXPECT_EQ(line, e->line);
    EXPECT_EQ(pos, e->pos);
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
    "    {() => _}";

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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}


TEST_F(LambdaTest, LambdaCaptureUndefinedFieldImplicitNested)
{
  const char* src =
    "class Foo\n"
    "  let _x: USize\n"
    "  let _f: {(): USize}\n"
    "  new create() =>\n"
    "    _f = {() => _x + 1 }\n"
    "    _x = 42";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, TraitDefaultBodyWithExplicitLambdaCaptureParam)
{
  // From issue #5833 — explicit capture
  const char* src =
    "trait Concrete\n"
      "fun hello(x: U32): U32 =>\n"
        "let f = {()(x): U32 => x }\n"
        "f()\n"

    "trait Abstract1\n"
      "fun hello(x: U32): U32\n"

    "actor Main is (Abstract1 & Concrete)\n"
      "new create(env: Env) =>\n"
        "hello(42)";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, TraitDefaultBodyWithImplicitLambdaCaptureParam)
{
  // From issue #5833 — implicit capture
  const char* src =
    "trait Concrete\n"
      "fun hello(x: U32): U32 =>\n"
        "let f = {(): U32 => x }\n"
        "f()\n"

    "trait Abstract1\n"
      "fun hello(x: U32): U32\n"

    "actor Main is (Abstract1 & Concrete)\n"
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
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
  {"While", "let", "while c do\n      H\n    end", loop_msg, NULL, 9, 7},
  {"Repeat", "let", "repeat\n      H\n    until c end", loop_msg, NULL, 9, 7},
  {"TryThen", "let", "try\n      H\n    then\n      x\n    end", consumed_msg,
    NULL, 11, 7},
  {"RepeatUntil", "let", "repeat\n      H\n    until (x; c) end",
    consumed_msg, loop_msg, 10, 12},
  {"SecondConsume", "let", "H\n    let z: C iso = consume x", consumed_msg,
    "consume must take 'this', a local, or a parameter", 9, 28},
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
    TEST_COMPILE(src.c_str());
    return;
  }

  const char* errs[] = {ctx.err1, ctx.err2, NULL};
  DO(test_errors_at(src.c_str(), errs, ctx.line, ctx.pos));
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
  DO(test_errors_at(src.c_str(), errs, ctx.line, form.pos + ctx.indent));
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
  DO(test_errors_at(src, errs, 11, 5));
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
  DO(test_errors_at(src, errs, 9, 32));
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
  DO(test_errors_at(src, errs, 9, 36));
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
  DO(test_errors_at(src, errs, 10, 38));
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

  TEST_COMPILE(src);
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
    "argument not assignable to parameter",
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 10, 25));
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
  DO(test_errors_at(src, errs, 10, 22));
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 10, 38));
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
  DO(test_errors_at(src, errs, 8, 42));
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 8, 5));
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 8, 59));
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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
    "class W[A]\n"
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 9, 7));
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
    "identifier 'x' is consumed when the loop exits",
    NULL};
  DO(test_errors_at(src, errs, 10, 60));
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

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, ObjectLiteralInClassFieldInitCapturesUnsetField)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "\n"
    "class D\n"
    "  let _c: C\n"
    "  let _o: Any tag = object tag fun f(): C => _c end\n"
    "  new create() =>\n"
    "    _c = C";

  const char* errs[] = {
    "can't capture field \"_c\" before it's initialized",
    NULL};
  DO(test_errors_at(src, errs, 6, 46));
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

  TEST_COMPILE(src);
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
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, errs, 7, 48));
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
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, errs, 7, 37));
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 9, 27));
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
  DO(test_errors_at(src, errs, 10, 38));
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

TEST_F(LambdaTest, LambdaNoValueCaptureCantNameCaptureValueLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    let l = {()(y: U8 = (let q: U8 = 1; q), q): U8 => q}\n"
    "    l()";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 3, 45));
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
    "    q";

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
    "    r.f(0, 0)";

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

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, RecoveredArrayElementDeclaresLocal)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): Array[U8] iso^ =>\n"
    "    let a: Array[U8] iso = [(let z: U8 = 1; z)]\n"
    "    consume a";

  TEST_COMPILE(src);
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
    "  fun apply(): Q =>\n"
    "    let r = (let z: Q = Q; z).m(U8(2))\n"
    "    z";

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
    "    z";

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, LambdaNoValueCaptureCheckedBeforeLaterCaptureValues)
{
  const char* src =
    "primitive P\n"
    "  fun apply(): U8 =>\n"
    "    var x: U8\n"
    "    let f = {()(x, y: U8 = (x = 42; 0)): U8 => x}\n"
    "    x";

  const char* errs[] = {
    "can't use an undefined variable in an expression",
    NULL};
  DO(test_errors_at(src, errs, 4, 17));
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

  TEST_COMPILE(src);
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
    "the left side is consumed but its value is used",
    NULL};
  DO(test_errors_at(src, errs, 8, 5));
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
  DO(test_errors_at(src, errs, 7, 17));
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
  DO(test_errors_at(src, errs, 8, 17));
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
  DO(test_errors_at(src, errs, 9, 19));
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

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, DeclaredLocalsReachCodeGeneration)
{
  // The program declares or assigns locals in code that the compiler moves or
  // gives its own scope: an object literal's field initialiser, a lambda's
  // capture value, a literal nested in a lambda body or a literal method, a
  // partial application, a generic call, or a recovered array. Then it uses
  // each local or reuses its name.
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
    "    let b = r\n"
    "    let c = (let s: C = C; s).g(U8(3))\n"
    "    let d = s\n"
    "    let arr: Array[U8] iso = [(let z: U8 = 1; z)]\n"
    "    let o = object\n"
    "      let m: U8 = (let t1: U8 = 1; t1)\n"
    "      let n: U8 = (let t1: U8 = 2; t1)\n"
    "    end\n"
    "    let x: U8 = 4\n"
    "    let k = {()(x, w: U8 = consume x) => None}\n"
    "    let pr = (let u: C = C; u)~f(1)\n"
    "    let e = u\n"
    "    let bp = (let v: U8 = 1; @{(): U8 => 5})~apply()\n"
    "    let h = v\n"
    "    let dt = (let i: C = C; i).dg()\n"
    "    let j = i\n"
    "    let gp = (let k2: C = C; k2)~g[U8](U8(4))\n"
    "    let m2 = k2\n"
    "    var ov: U8\n"
    "    let o2 = object let a: U8 = (ov = 5; 0) end\n"
    "    let ovv = ov\n"
    "    let pn = C~f(where b = (let nq: U8 = 1; nq))\n"
    "    let nqq = nq\n"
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
  DO(test_errors_at(src, errs, 2, 36));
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
    "argument not assignable to parameter",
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
  DO(test_errors_at(src, errs, 9, 34));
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
  DO(test_errors_at(src, errs, 13, 6));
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 8, 7));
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
  DO(test_errors_at(src, errs, 9, 9));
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 5, 80));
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

  TEST_COMPILE(src);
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
    "    _s = (object\n"
    "      let a: None = Sink.sink(consume _s)\n"
    "      be h() =>\n"
    "        var z: U8 = 0\n"
    "        try z = E.f(false)? end\n"
    "    end; B)";

  DO(test_compile(src, "verify"));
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
  DO(test_errors_at(src, errs, 10, 22));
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
    "    let q: U8 = 0\n"
    "    let r: U8 = 0\n"
    "    let o = object\n"
    "      let a: U8 = (let q: U8 = 1; q)\n"
    "      let b: U8 = (let r: U8 = 2; r)\n"
    "    end";

  const char* errs[] = {
    "can't reuse name 'q'",
    "can't reuse name 'r'",
    NULL};
  DO(test_errors_at(src, errs, 6, 24));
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 5, 38));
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
    "consume must take 'this', a local, or a parameter",
    NULL};
  DO(test_errors_at(src, errs, 8, 26));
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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
  DO(test_errors_at(src, errs, 8, 5));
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
  DO(test_errors_at(src, errs, 10, 44));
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
  DO(test_errors_at(src, errs, 9, 42));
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
  DO(test_errors_at(src, errs, 20, 7));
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
  DO(test_errors_at(src, errs, 19, 7));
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
    "    let l = {()(a: U8 = (let q: U8 = 1; q), q): U8 => q}\n"
    "    l()";

  const char* errs[] = {
    "cannot capture \"q\", variable not defined",
    NULL};
  DO(test_errors_at(src, errs, 3, 45));
  DO(test_first_info_at(
    "'q' is declared here, and it is visible only in this capture value",
    3, 26));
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

  TEST_COMPILE(src);
}

TEST_F(LambdaTest, NoValueFieldCaptureAfterCaptureValueConsumesThis)
{
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun iso f(): U8 =>\n"
    "    let l = {()(a: C iso = consume this, x): U8 => x + a.x}\n"
    "    l()";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, errs, 4, 42));
}

TEST_F(LambdaTest, BodyFieldUseAfterCaptureValueConsumesThis)
{
  // The body runs after every capture value, so `this` is consumed there.
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun iso f(): U8 =>\n"
    "    let l = {()(a: C iso = consume this): U8 => x + a.x}\n"
    "    l()";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, errs, 4, 49));
}

TEST_F(LambdaTest, NoValueFieldCaptureAfterScopedCaptureValueConsumesThis)
{
  // A capture value that declares a local has its own scope; its consume of
  // this still comes before the capture of x.
  const char* src =
    "class C\n"
    "  var x: U8 = 3\n"
    "  fun iso f(): U8 =>\n"
    "    let l = {()(a: C iso = (let t = consume this; consume t), x): U8 =>\n"
    "      x + a.x}\n"
    "    l()";

  const char* errs[] = {
    "can't use a consumed 'this' in an expression",
    NULL};
  DO(test_errors_at(src, errs, 4, 63));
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

  TEST_COMPILE(src);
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

  TEST_COMPILE(src);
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
// that depends on `this`. In the lambda, the field's type is the value's type
// seen from the enclosing method's receiver.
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

  TEST_ERRORS_1(src, "a capability set can only appear in a type constraint");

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

  TEST_COMPILE(src);
}

// ponylang/ponyc#7160: a box apply method reads the stored receiver through
// the lambda's own capability, so when a viewpoint of `this` in the method's
// types would change that way, the apply method is ref.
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
