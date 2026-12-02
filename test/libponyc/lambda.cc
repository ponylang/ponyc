#include <gtest/gtest.h>
#include "util.h"


// Parsing tests regarding expressions

#define TEST_COMPILE(src) DO(test_compile(src, "expr"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }


class LambdaTest : public PassTest
{};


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

  TEST_ERRORS_1(src, "declaration of '_x' appears after use");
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
