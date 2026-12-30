#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"
#include <type/viewpoint.h>

#define TEST_COMPILE(src) DO(test_compile(src, "verify"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "verify", errs)); }

// In the type of a literal, `this` is the literal. A `this` that comes from the
// method around it, in a constraint or in a type that the compiler puts into
// the literal, is that method's receiver, and the two can have different
// capabilities.

class EnclosingThisTest : public PassTest
{
protected:
  void restart()
  {
    TearDown();
    SetUp();
  }

  std::string first_error_text()
  {
    std::string text;

    for(errormsg_t* f = errors_get_first(opt.check.errors); f != NULL;
      f = f->frame)
      text += std::string(f->msg) + "\n";

    return text;
  }

  // Every error is `msg`.
  void compile_errors(const char* src, const char* msg)
  {
    DO(test_error(src, "verify"));
    DO(check_every_error(msg));
  }

  // A type that hands out a String val where the caller of `f` can see a
  // String ref, if the two receivers are confused.
  std::string with_constraint(const char* entity, const char* result,
    const char* body)
  {
    return std::string(
      "interface I[R]\n"
      "  fun box get(): R\n") +
      entity + " P\n"
      "  fun box f[X: I[this->String ref] #read](x: X): " + result + " =>\n"
      "    " + body + "\n";
  }
};

TEST_F(EnclosingThisTest, ConstraintDoesntUseTheLiteralsReceiver)
{
  // Each literal is a ref, so with its own `this`, the result would be a
  // String ref.
  for(const char* body : {
    "let g = x~get(); g()",
    "let g = {()(x): this->String ref => x.get()}; g()",
    "let g = object ref fun box m(): this->String ref => x.get() end; g.m()"})
  {
    for(const char* entity : {"class", "primitive", "trait"})
    {
      restart();
      std::string src = with_constraint(entity, "String ref", body);
      SCOPED_TRACE(src);
      DO(compile_errors(src.c_str(), "function body isn't the result type"));
    }
  }
}

TEST_F(EnclosingThisTest, ErrorNamesTheOuterThis)
{
  std::string src = with_constraint("class", "String ref",
    "let g = {()(x): this->String ref => x.get()}; String");
  const char* errs[] = {"function body isn't the result type", NULL};
  DO(test_expected_errors(src.c_str(), "verify", errs));

  bool own = false;
  bool outer = false;

  for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
    f = f->frame)
  {
    if(strstr(f->msg, "function return type: this->String ref") != NULL)
      own = true;

    if(strstr(f->msg, "function body type: outer this->String ref") != NULL)
      outer = true;
  }

  EXPECT_TRUE(own);
  EXPECT_TRUE(outer);
}

TEST_F(EnclosingThisTest, ConstraintKeepsTheEnclosingReceiver)
{
  for(const char* body : {
    "let g = x~get(); g()",
    "let g = {()(x) => x.get()}; g(); x.get()",
    "let g = object fun m() => x.get() end; g.m(); x.get()",
    // Nested, unused, and in a lambda type.
    "let g = {()(x) => let h = {()(x) => x.get()}; h()}; g(); x.get()",
    "let g = {() => None}; g(); x.get()",
    "let g = object fun m(y: {(X)} val) => None end; g.m({(z: X) => None}); "
      "x.get()",
    "let g = object tag be m(y: {(X)} val) => None end; "
      "g.m({(z: X) => None}); x.get()"})
  {
    for(const char* entity : {"class", "primitive", "actor"})
    {
      restart();
      std::string src = with_constraint(entity, "this->String ref", body);
      SCOPED_TRACE(src);
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(EnclosingThisTest, NarrowedArgumentFitsTheLiteralsTypeParameter)
{
  // `X` in the literal is the type parameter, so `x` fits it.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class P\n"
    "  fun box f[X: Any #read](x: X) =>\n"
    "    iftype X <: I[this->String ref] then\n"
    "      let g = object ref fun box m(z: X) => None end\n"
    "      g.m(x)\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, NarrowingOfAReceiverKeepsTheEnclosingReceiver)
{
  // Outside the iftype, the receiver in the partial application is what the
  // iftype checks for.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class P\n"
    "  fun box f[X: Any #read](x: X) =>\n"
    "    iftype X <: I[this->String ref] #read then\n"
    "      let g = x~get()\n"
    "      let s: this->String ref = g()\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, GuardKeepsTheEnclosingReceiver)
{
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class P[X: Any #read]\n"
    "  fun box f(x: X): String ref => String\n"
    "  fun box f(x: X): String ref iftype X <: I[this->String ref] =>\n"
    "    let g = x~get()\n"
    "    g()";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(EnclosingThisTest, NestedLiteralInAPrimitive)
{
  // The parameter that stands for `this` goes to the inner literal with its
  // range and with its name in messages.
  const char* valid =
    "primitive P\n"
    "  fun box f(): {(this->String iso): {(): (Any tag, Any tag)}} =>\n"
    "    {(x) => {()(x): (Any tag, Any tag) => (x, x)}}";

  TEST_COMPILE(valid);

  restart();
  std::string src = with_constraint("primitive", "String ref",
    "let g = {()(x): String ref => {()(x): String ref => x.get()}()}; g()");
  TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  EXPECT_NE(first_error_text().find("outer this->String ref"),
    std::string::npos);
}

TEST_F(EnclosingThisTest, PartialApplicationTypes)
{
  // A parameter, a type argument, a bound argument and the receiver each have
  // m's `this`.
  const char* src =
    "class T\n"
    "  fun box t[Z](a: Z, b: Z): Z => a\n"
    "class C\n"
    "  let t: T = T\n"
    "  let s: String ref = String\n"
    "  fun box own(a: this->String ref, b: this->String ref):\n"
    "    this->String ref => a\n"
    "  fun box m(): this->String ref =>\n"
    "    let f = t~t[this->String ref](where a = s)\n"
    "    let g = this~own(s)\n"
    "    f(s)\n"
    "    g(s)";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, PartialApplicationDefaultArgument)
{
  // The default argument stays in the lambda, and its type has a `this`.
  for(const char* deflt : {
    "Holder[this->String ref]",
    "Holder[this->String ref].size()",
    "object fun m(z: this->String ref) => None end"})
  {
    restart();
    std::string src = std::string(
      "class Holder[A]\n"
      "  fun box size(): USize => 1\n"
      "class C\n"
      "  fun box m(b: Bool, a: Any tag = ") + deflt + "): USize => 1\n"
      "  fun box h(): USize => (this~m())(true)\n"
      "actor Main\n"
      "  new create(env: Env) => C.h()";
    SCOPED_TRACE(src);
    DO(test_compile(src.c_str(), "ir"));
  }
}

TEST_F(EnclosingThisTest, CapturedValuesKeepTheEnclosingReceiver)
{
  // `arr` and `g` have m's `this` in a type argument. Another type argument
  // isn't equivalent.
  for(const char* body : {
    "{()(arr): USize => arr.size()}()",
    "{()(a = arr): USize => a.size()}()",
    "object fun size(): USize => arr.size() end.size()",
    "(arr~size())()",
    "{()(g): String box => g()}(); 1",
    "object fun value(): String box => g() end.value(); 1",
    "(g~apply())(); 1",
    "{()(h = {()(g): String box => g()}): String box => h()}(); 1",
    "object tag be b() => arr.size() end; 1"})
  {
    bool actor = std::string(body).find("be b()") != std::string::npos;

    for(const char* entity : {"class", "primitive", "trait"})
    {
      restart();
      std::string src = std::string(
        "interface box I[R]\n"
        "  fun box get(): R\n"
        "class Holder[A]\n"
        "  fun box size(): USize => 1\n") +
        entity + " P\n"
        "  fun box m[X: I[this->String ref] #read](x: X,\n"
        "    arr: Holder[this->String ref] ref): USize =>\n"
        "    let g = x~get()\n"
        "    " + body;
      SCOPED_TRACE(src);

      if(actor)
      {
        // A behaviour's actor can't take a ref.
        TEST_ERRORS_1(src.c_str(),
          "this parameter must be sendable (iso, val or tag)");
      } else {
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(EnclosingThisTest, CapturedValueIsReadThroughTheLiteralToo)
{
  // In the literal's box method, the captured String ref is at most a box, so
  // the outer `this` alone doesn't decide.
  const char* src =
    "class C\n"
    "  let s: String ref = String\n"
    "  fun box m() =>\n"
    "    {box()(x = s): String ref => x}";

  TEST_ERRORS_1(src, "function body isn't the result type");
}

TEST_F(EnclosingThisTest, LiteralIsntAnInterfaceWithItsOwnThis)
{
  // In Own, `this` is the literal. In the value that the literal returns, it's
  // f's receiver. One can be ref and the other val.
  const char* own = "interface Own\n  fun box apply(): this->String ref\n";

  for(const char* entity : {"class", "primitive"})
  {
    restart();
    std::string src = own + with_constraint(entity, "None",
      "let g: Own box = x~get(); None");
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");

    // A lambda gets Own's result type, and its `this` is the lambda's.
    restart();
    src = own + with_constraint(entity, "None",
      "let g: Own box = {()(x) => x.get()}; None");
    SCOPED_TRACE(src);
    TEST_ERRORS_1(src.c_str(), "function body isn't the result type");
  }
}

TEST_F(EnclosingThisTest, OwnThisInAnIftypeOfTheLiteral)
{
  // This `this` is the literal's, a val. If it were f's, y.get() could be a
  // String ref.
  const char* rejected =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class C\n"
    "  fun box f[X: Any val](x: X, cb: {(this->String ref)} val) =>\n"
    "    let o = object val\n"
    "      fun box m(y: X) =>\n"
    "        iftype X <: I[this->String ref] val then cb(y.get()) end\n"
    "    end\n"
    "    o.m(x)";

  TEST_ERRORS_1(rejected, "argument not assignable to parameter");

  restart();
  const char* guard =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class C\n"
    "  fun box f(cb: {(this->String ref)} val) =>\n"
    "    object val\n"
    "      fun box m[X: Any val](y: X) => None\n"
    "      fun box m[X: Any val](y: X)\n"
    "        iftype X <: I[this->String ref] val => cb(y.get())\n"
    "    end";

  TEST_ERRORS_1(guard, "argument not assignable to parameter");

  // A box method and a constructor around the literal.
  for(const char* around : {"fun box f() =>", "new create() =>"})
  {
    restart();
    std::string src = std::string(
      "interface I[R]\n"
      "  fun box get(): R\n"
      "class C\n"
      "  ") + around + "\n"
      "    let o = object ref\n"
      "      fun box m[X: Any #read](y: X): (this->String box | None) =>\n"
      "        iftype X <: I[this->String box] then y.get() else None end\n"
      "    end";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(EnclosingThisTest, FieldsKeepTheEnclosingReceiver)
{
  // By name, as a value, and without a capture list.
  for(const char* lambda : {
    "{ref()(cb, _f) => cb(_f)}",
    "{ref()(cb, x = _f) => cb(x)}",
    "{ref() => cb(_f)}",
    "object ref fun ref apply() => cb(_f) end"})
  {
    restart();
    std::string src = std::string(
      "class Foo\n"
      "class C\n"
      "  let _f: Foo = Foo\n"
      "  fun box f(cb: {(this->Foo)} val) =>\n"
      "    let h = ") + lambda + "\n"
      "    h()";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(EnclosingThisTest, ImplicitCaptureIsTheOnlyUseOfTheEnclosingReceiver)
{
  // The type parameter is made after the literal's captures are known.
  const char* src =
    "class Holder[A]\n"
    "  fun box size(): USize => 1\n"
    "class C\n"
    "  fun box m(arr: Holder[this->String ref] ref): USize =>\n"
    "    {(): USize => arr.size()}()\n"
    "    object fun size(): USize => arr.size() end.size()";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, ActorLiteralConsumesAValue)
{
  const char* src =
    "class A\n"
    "class Holder[X]\n"
    "class C\n"
    "  fun box f(w: Holder[this->A ref] iso) =>\n"
    "    let act = object tag\n"
    "      let q: Any tag = consume w\n"
    "      let r: Holder[A tag] tag = Holder[A tag]\n"
    "      be go() => None\n"
    "    end";

  TEST_COMPILE(src);
  ASSERT_TRUE(type_contains_any_this(type_of("act")));
}

TEST_F(EnclosingThisTest, PartialApplicationOfAMethodWithAThisConstraint)
{
  // The constraint has the receiver's capability, so a box apply can't call f.
  const char* src =
    "interface I[R]\n"
    "  fun box get(): R\n"
    "class C\n"
    "  fun box f[X: I[this->String box] #read](x: X): String box => x.get()\n"
    "  fun box h[X: I[this->String box] #read](x: X) =>\n"
    "    let k = this~f[X]()\n"
    "    k(x)\n"
    "    let l = this~f[X](x)\n"
    "    l()";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, PartialApplicationReturnsTheReceiversView)
{
  // For each `this` of f, apply returns what the array gives there. A box apply
  // couldn't return that.
  std::string start =
    "class S\n"
    "class C\n"
    "  let xs: Array[S] = [S]\n"
    "  fun box f() =>\n";
  std::string right = start +
    "    let g: {ref(USize): this->S ref ?} ref = xs~apply(); None";
  TEST_COMPILE(right.c_str());

  restart();
  std::string wrong = start +
    "    let g: {(USize): S box ?} = xs~apply(); None";
  TEST_ERRORS_1(wrong.c_str(), "right side must be a subtype of left side");

  // Through a box, it's an S box.
  restart();
  std::string through_box = start +
    "    let ys: Array[S] box = xs\n"
    "    let g: {(USize): S box ?} = ys~apply(); None";
  TEST_COMPILE(through_box.c_str());
}

TEST_F(EnclosingThisTest, LiteralWithoutFieldsIsNeverRef)
{
  // Such a literal is a primitive, so its own `this` is val or box.
  const char* match_src =
    "class Inner\n"
    "primitive P\n"
    "  fun f(): Any =>\n"
    "    object val\n"
    "      fun apply[T: Inner #send](x: T): Bool =>\n"
    "        match consume x\n"
    "        | let y: this->T^ => true\n"
    "        end\n"
    "    end";

  TEST_COMPILE(match_src);

  restart();
  const char* assign_src =
    "class Inner\n"
    "primitive P\n"
    "  fun f[T: Inner #send](x: T) =>\n"
    "    object\n"
    "      fun box g(z: T) =>\n"
    "        let y: this->T^ = consume z\n"
    "    end";

  TEST_COMPILE(assign_src);
}

TEST_F(EnclosingThisTest, InferredTypesKeepTheEnclosingReceiver)
{
  const char* src =
    "class L[A]\n"
    "  fun box each(f: {(Array[this->A!] box)} box) => None\n"
    "  fun box map[B](f: {(this->A!): B^} box): (B | None) => None\n"
    "class C[A]\n"
    "  let _l: L[A] = L[A]\n"
    "  fun box g() => _l.each({(xs) => None})\n"
    "  fun box h(): (this->A! | None) => _l.map[this->A!]({(a) => a})\n"
    "class D\n"
    "  fun box f() =>\n"
    "    let g: {(this->String ref): this->String ref} = {(x) => x}";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, InferredTypeOfTheInterfacesOwnThisIsTheLambdas)
{
  // The `this` is in the interface's method and not in a type argument.
  const char* src =
    "interface Self\n"
    "  fun box apply(x: this->String ref): this->String ref\n"
    "class C\n"
    "  fun box f(): Self => {(x) => x}\n"
    "  fun ref g(s: String ref): String ref =>\n"
    "    let h: Self ref = {(x) => x}\n"
    "    h(s)";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, InferredIsoIsConsumedUnlessTheReceiverCantBeRef)
{
  // In a class, `this` can be ref and then `x` is an iso. In a primitive, it's
  // val or box, and `x` is a val or a tag.
  const char* method =
    "  fun box f(): {(this->String iso): (Any tag, Any tag)} =>\n"
    "    {(x) => (x, x)}";

  std::string in_primitive = std::string("primitive P\n") + method;
  TEST_COMPILE(in_primitive.c_str());

  restart();
  std::string in_class = std::string("class P\n") + method;
  TEST_ERRORS_1(in_class.c_str(),
    "can't use a consumed local or field in an expression");
}

TEST_F(EnclosingThisTest, WrittenThisInLambdaIsntTheOneInItsType)
{
  // In the type of l, `this` is the K. In the lambda, it's the lambda.
  const char* prefix =
    "class K[A: Any #read]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  fun f(): U8 =>\n";

  std::string src = std::string(prefix) +
    "    let l: {(this->A): U8} = {(x: this->A): U8 => 1}\n"
    "    l(a)\n";
  TEST_ERRORS_1(src.c_str(), "right side must be a subtype of left side");

  TearDown();
  SetUp();
  src = std::string(prefix) +
    "    let l: {(this->A): U8} = {(x) => 1}\n"
    "    l(a)\n";
  TEST_COMPILE(src.c_str());
}

TEST_F(EnclosingThisTest, LambdaTypeInMessageIsTheSourceText)
{
  // The type arguments that stay are for type parameters in the source.
  const char* cases[][2] = {
    {"{(this->S ref)}", "{(this->S ref)} ref^"},
    {"{(this->S ref): this->S ref ?} val",
      "{(this->S ref): this->S ref ?} val^"},
    {"@{(this->S ref)}", "@{(this->S ref)} val"},
    {"{({(this->S ref)}, S)}", "{({(this->S ref)}, S)} ref^"},
    {"{(this->A, A)}", "{(this->A, A)}[A #any] ref^"},
    {"{[B: Array[this->A] ref](B)}",
      "{[B: Array[this->A] ref](B)}[A #any] ref^"},
    {"{(A)}", "{(A)}[A #any] ref^"}
  };

  for(auto& c : cases)
  {
    restart();
    std::string src = std::string(
      "class S\n"
      "class C[A]\n"
      "  fun box f(x: ") + c[0] + ") => None\n"
      "  fun box g() => f(S)\n";
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), "verify"));
    std::string text = first_error_text();
    EXPECT_NE(text.find(std::string("parameter type requires ") + c[1] + "\n"),
      std::string::npos) << text;
    EXPECT_EQ(text.find("$This"), std::string::npos) << text;
    EXPECT_EQ(text.find("String"), std::string::npos) << text;
  }
}

TEST_F(EnclosingThisTest, LiteralInMessageHasNoArgumentForTheEnclosingThis)
{
  for(auto& c : {
    std::pair<const char*, const char*>{"{(b: B) => None}", "{(B)}"},
    {"object fun apply(b: B) => None end", "object literal"}})
  {
    restart();
    std::string src = std::string(
      "class S\n"
      "class C\n"
      "  fun box f[B: Array[this->S] #read](x: B) =>\n"
      "    let l = ") + c.first + "\n"
      "    let y: U8 = l\n";
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), "verify"));
    std::string text = first_error_text();
    EXPECT_NE(text.find(std::string("\n") + c.second + "[B #read] "),
      std::string::npos) << text;
  }
}

TEST_F(EnclosingThisTest, LambdaTypeInMessageHasTheKnownReceiver)
{
  // Outside of the method, the receiver is known, or it's a type parameter.
  const char* cases[][2] = {
    {"fun f(c: C ref) => c.f(S)", "{(ref->S, {(ref->S)})} ref^"},
    {"fun f(c: C val) => c.f(S)", "{(val->S, {(val->S)})} ref^"},
    {"fun f[X: C #read](c: X) => c.f(S)",
      "{(X #read->S, {(X #read->S)})} ref^"},
  };

  for(auto& c : cases)
  {
    restart();
    std::string src = std::string(
      "class S\n"
      "class C\n"
      "  fun box f(x: {(this->S, {(this->S)})}) => None\n"
      "primitive P\n"
      "  ") + c[0] + "\n";
    SCOPED_TRACE(src);
    DO(test_error(src.c_str(), "verify"));
    std::string text = first_error_text();
    EXPECT_NE(text.find(std::string("parameter type requires ") + c[1] + "\n"),
      std::string::npos) << text;
  }
}

TEST_F(EnclosingThisTest, TypesThatDifferInTheReceiverHaveDifferentText)
{
  const char* src =
    "class S\n"
    "class C\n"
    "  fun box get(): Array[{(this->S)} val] => Array[{(this->S)} val]\n"
    "primitive P\n"
    "  fun pair[A](a: Array[A], b: Array[A]) => None\n"
    "  fun f(a: C ref, b: C val) => pair(a.get(), b.get())\n";

  DO(test_error(src, "verify"));
  std::string text = first_error_text();
  EXPECT_NE(text.find("{(ref->S)} val"), std::string::npos) << text;
  EXPECT_NE(text.find("{(val->S)} val"), std::string::npos) << text;
}

TEST_F(EnclosingThisTest, CapturedLambdaTypeHasDifferentTextThanOwnOne)
{
  // `this` in the type of `own` is the lambda, and in the type of `cb` it's the
  // method's receiver.
  const char* src =
    "class S\n"
    "class C\n"
    "  fun box f(cb: {(this->S)} val) =>\n"
    "    let g = {()(cb) => let own: {(this->S)} val = cb }\n";

  DO(test_error(src, "verify"));
  std::string text = first_error_text();
  EXPECT_NE(text.find("{(outer this->S)} val is not a subtype of "
    "{(this->S)} val^"), std::string::npos) << text;
}

TEST_F(EnclosingThisTest, InvariantThisViewpointSimplifies)
{
  const char* src =
    "type MyVal is String val\n"
    "interface I1\n"
    "interface I2\n"
    "interface GenI[A]\n"
    "interface val WrapI[A] is I1\n"
    "type WrapIsectR[A] is (WrapI[A] val & I1 val)\n"
    "class Node[A]\n"
    "type Rec[A] is (A | Node[Rec[A]] val)\n"
    "class Boxed\n"
    "  var f: String ref = String\n"
    "class PairBox[X]\n"
    "  var p: X\n"
    "  new create(p': X) => p = consume p'\n"
    "class C[R: Any #read]\n"
    "  let tup: (String val, U8) = (\"a\", 1)\n"
    "  let uni: (String val | String tag) = \"b\"\n"
    "  let field_r: R\n"
    "  new create(r': R) => field_r = r'\n"
    "  fun box f[\n"
    "    V: Any val,\n"
    "    U: V,\n"
    "    G: Any tag,\n"
    "    S: Any #share,\n"
    "    B: Boxed val,\n"
    "    TA: MyVal,\n"
    "    TU: (String val | U8),\n"
    "    TI: (I1 val & I2 val),\n"
    "    TG: GenI[V] val,\n"
    "    R2: Any #read,\n"
    "    PR: PairBox[(this->String ref, Rec[R])] iso](\n"
    "    p_val: this->String val,\n"
    "    p_tag: this->String tag,\n"
    "    p_iso_alias: this->String iso!,\n"
    "    p_tp_val: this->V,\n"
    "    p_tp_chain: this->U,\n"
    "    p_tp_tag: this->G,\n"
    "    p_tp_share: this->S,\n"
    "    p_alias_con: this->TA,\n"
    "    p_union_con: this->TU,\n"
    "    p_isect_con: this->TI,\n"
    "    p_gen_con: this->TG,\n"
    "    p_val_nested: val->this->String ref,\n"
    "    p_b_nested: B->this->String ref,\n"
    "    p_nom_tp: val->this->Node[TU] ref,\n"
    "    p_this_val_tp: this->val->R,\n"
    "    p_val_this_tp: val->this->R,\n"
    "    p_val_box_this_tp: val->box->this->R,\n"
    "    p_this_this: this->this->String ref,\n"
    "    p_outer_r: this->R,\n"
    "    p_isect_r: (WrapI[this->R] val & I1 val),\n"
    "    p_alias_isect_r: WrapIsectR[this->R],\n"
    "    p_box_r: PairBox[this->R] iso,\n"
    "    make_p: {(): PairBox[(this->String ref, this->String ref)] iso^}\n"
    "      val,\n"
    "    make_mod_ctx: {(): PairBox[(this->String ref, String ref)] iso^}\n"
    "      val,\n"
    "    make_ctx_a: {(): PairBox[(R2, this->R)] iso^} val,\n"
    "    make_rec: {(): PR^} val)\n"
    "  =>\n"
    "    let field_tup = tup\n"
    "    let field_uni = uni\n"
    "    let eph_tup = (make_p()).p._1\n"
    "    let mod_ctx = (make_mod_ctx()).p._1\n"
    "    let ctx_a_val = (make_ctx_a()).p._1\n"
    "    let rec_ctx = (make_rec()).p._1\n"
    "    let rec_alias = rec_ctx\n"
    "    let local_r: this->R = p_outer_r\n"
    "    iftype R <: Any val then\n"
    "      let narrowed_val = field_r\n"
    "      let written_narrowed: this->R = field_r\n"
    "      let narrowed_param = p_outer_r\n"
    "      let narrowed_local = local_r\n"
    "      let narrowed_isect = p_isect_r\n"
    "      let narrowed_alias_isect = p_alias_isect_r\n"
    "      let narrowed_ctx = ctx_a_val\n"
    "      let cap_iftype = {()(p_outer_r) => p_outer_r} val\n"
    "      let cap_val_iftype = {()(x = p_outer_r) => x} val\n"
    "      let actor_iftype = object\n"
    "        let b: PairBox[R] iso = consume p_box_r\n"
    "        be ping() => None\n"
    "      end\n"
    "      None\n"
    "    end\n"
    "  fun box step2[B: Boxed #read, A: Any #any](\n"
    "    s2_in: B->this->String ref,\n"
    "    s2_a: val->this->A)\n"
    "  =>\n"
    "    iftype B <: Boxed val then\n"
    "      let s2_single: B->this->String ref = s2_in\n"
    "      None\n"
    "    end\n"
    "    iftype A <: Any #read then\n"
    "      let s2_nested: val->this->A = s2_a\n"
    "      None\n"
    "    end\n";

  TEST_COMPILE(src);

  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("p_val")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("p_val")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("p_tag")));
  ASSERT_EQ(TK_TAG, type_cap(type_of("p_tag")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("p_iso_alias")));
  ASSERT_EQ(TK_TAG, type_cap(type_of("p_iso_alias")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_tp_val")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_tp_chain")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_tp_tag")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_tp_share")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_alias_con")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_union_con")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_isect_con")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("p_gen_con")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("p_val_nested")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("p_val_nested")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("p_b_nested")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("p_b_nested")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("p_nom_tp")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("p_nom_tp")));

  ast_t* t_this_val_tp = type_of("p_this_val_tp");
  ASSERT_EQ(TK_ARROW, ast_id(t_this_val_tp));
  ASSERT_EQ(TK_VAL, ast_id(ast_child(t_this_val_tp)));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(t_this_val_tp, 1)));

  ast_t* t_val_this_tp = type_of("p_val_this_tp");
  ASSERT_EQ(TK_ARROW, ast_id(t_val_this_tp));
  ASSERT_EQ(TK_VAL, ast_id(ast_child(t_val_this_tp)));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(t_val_this_tp, 1)));

  ast_t* t_val_box_this_tp = type_of("p_val_box_this_tp");
  ASSERT_EQ(TK_ARROW, ast_id(t_val_box_this_tp));
  ASSERT_EQ(TK_VAL, ast_id(ast_child(t_val_box_this_tp)));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(t_val_box_this_tp, 1)));

  ast_t* t_this_this = type_of("p_this_this");
  ASSERT_EQ(TK_ARROW, ast_id(t_this_this));
  ASSERT_EQ(TK_THISTYPE, ast_id(ast_child(t_this_this)));
  ASSERT_EQ(TK_NOMINAL, ast_id(ast_childidx(t_this_this, 1)));

  ASSERT_EQ(TK_TUPLETYPE, ast_id(type_of("field_tup")));
  ASSERT_FALSE(type_contains_thistype(type_of("field_tup")));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(type_of("field_uni")));
  ASSERT_FALSE(type_contains_thistype(type_of("field_uni")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("eph_tup")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("eph_tup")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("mod_ctx")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("mod_ctx")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("rec_alias")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("narrowed_val")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("written_narrowed")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("narrowed_param")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("narrowed_local")));
  ASSERT_FALSE(type_contains_thistype(type_of("narrowed_isect")));
  ASSERT_FALSE(type_contains_thistype(type_of("narrowed_alias_isect")));
  ASSERT_FALSE(type_contains_thistype(type_of("narrowed_ctx")));
  ASSERT_FALSE(type_contains_thistype(type_of("cap_iftype")));
  ASSERT_FALSE(type_contains_thistype(type_of("cap_val_iftype")));
  ASSERT_FALSE(type_contains_thistype(type_of("actor_iftype")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("s2_in")));
  ASSERT_TRUE(type_contains_thistype(type_of("s2_a")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("s2_single")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("s2_single")));

  ast_t* t_s2_nested = type_of("s2_nested");
  ASSERT_EQ(TK_ARROW, ast_id(t_s2_nested));
  ASSERT_EQ(TK_VAL, ast_id(ast_child(t_s2_nested)));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(t_s2_nested, 1)));
}

TEST_F(EnclosingThisTest, NonInvariantThisViewpointStaysArrow)
{
  const char* src =
    "class PairBox[X]\n"
    "  var p: X\n"
    "  new create(p': X) => p = consume p'\n"
    "class Wrap[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "class C\n"
    "  fun box f[\n"
    "    R: Any #read,\n"
    "    S: Any #send*,\n"
    "    U: PairBox[(R, R)] iso,\n"
    "    R2: Any #any,\n"
    "    UT: PairBox[(R, R2)] trn](\n"
    "    p_ref: this->String ref,\n"
    "    p_read: this->R,\n"
    "    p_val_iso: val->this->String iso,\n"
    "    p_box_ref: box->this->String ref,\n"
    "    p_this_box: this->box->String ref,\n"
    "    p_this_box_tp: this->box->R,\n"
    "    p_send_star: this->S!,\n"
    "    p_trn_alias: this->String trn!,\n"
    "    p_val_iso_eph: val->this->String iso^,\n"
    "    make_u: {(): U^} val,\n"
    "    make_ut: {(): UT^} val,\n"
    "    make_ctx_only: {(): PairBox[(String ref, this->String ref)] iso^}\n"
    "      val)\n"
    "  =>\n"
    "    let ctx_inner = (make_u()).p._1\n"
    "    let ctx_only = (make_ctx_only()).p._1\n"
    "    let o_ctx = {()(f = (make_ut()).p._1) =>\n"
    "      let ctx_outer = f\n"
    "      None\n"
    "    }\n"
    "    None\n"
    "  fun box ret_iso_eph(): this->String iso^ ? => error\n";

  TEST_COMPILE(src);

  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_ref")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_read")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_val_iso")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_box_ref")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_this_box")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_this_box_tp")));
  ASSERT_TRUE(type_contains_thistype(type_of("p_this_box_tp")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_send_star")));
  ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(lookup_member("C", "ret_iso_eph"),
    4)));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_trn_alias")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_val_iso_eph")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("ctx_inner")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("ctx_only")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("ctx_outer")));
  ASSERT_TRUE(type_contains_thistype(type_of("ctx_outer")));
}

TEST_F(EnclosingThisTest, DistinctEnclosingAndOwnThisDoNotCollapse)
{
  // Inner object's `this->` and enclosing method's `this->` are independent
  // receivers, so `this->(outer_this->S ref)` must not collapse.
  const char* src =
    "class S\n"
    "class C\n"
    "  var s: S ref = S\n"
    "  fun box make(): Any box =>\n"
    "    let outer_s = s\n"
    "    object\n"
    "      fun box bad(): this->S ref => outer_s\n"
    "    end\n";

  DO(compile_errors(src, "function body isn't the result type"));

  // Own and enclosing `this->` in `this->(outer_this->S ref)` must not
  // collapse via idempotence.
  restart();
  const char* smi_nested_src =
    "class S\n"
    "interface Both[A]\n"
    "  fun box apply(x: A): this->A\n"
    "class C\n"
    "  fun box make(): Both[this->S ref] box =>\n"
    "    {(x) => x}\n";

  DO(compile_errors(smi_nested_src, "function body isn't the result type"));

  // Inside a primitive fun box, enclosing `this` is {val, box} while the
  // interface's own `this` is {ref, val, box}.
  restart();
  const char* prim_two_pol_src =
    "class Cell\n"
    "class S\n"
    "interface Both[A]\n"
    "  fun box apply(x: A): this->A\n"
    "primitive P\n"
    "  fun box make() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad: Both[this->S ref] box = {(x)(c) => x}\n";

  DO(compile_errors(prim_two_pol_src, "function body isn't the result type"));

  // Joining candidate interfaces must keep enclosing and own `this->`
  // distinct.
  restart();
  const char* join_distinct_src =
    "class S\n"
    "interface I1[A]\n"
    "  fun box apply(x: A): A\n"
    "interface I2[A]\n"
    "  fun box apply(x: A): this->S ref\n"
    "class C\n"
    "  fun box make(): (I1[this->S ref] box | I2[this->S ref] box) =>\n"
    "    {(x) => x}\n";

  DO(compile_errors(join_distinct_src,
    "a lambda parameter must specify a type or be inferable from context"));

  // Structural interface comparison must also keep own and enclosing `this`
  // distinct (not collapse both to the same capability).
  restart();
  const char* join_struct_src =
    "class S\n"
    "interface PairI[A, B]\n"
    "  fun box a(): A\n"
    "  fun box b(): B\n"
    "interface I1[A]\n"
    "  fun box apply(x: PairI[this->S ref, A] box): A\n"
    "interface I2[A]\n"
    "  fun box apply(x: PairI[A, this->S ref] box): A\n"
    "class C\n"
    "  fun box make(): (I1[this->S ref] box | I2[this->S ref] box) =>\n"
    "    {(x) => x.b()}\n";

  DO(compile_errors(join_struct_src,
    "a lambda parameter must specify a type or be inferable from context"));
}

TEST_F(EnclosingThisTest, UnsatisfiableIftypeStep1SimplifiesStep2DoesNot)
{
  const char* src =
    "class val C1\n"
    "class val C2\n"
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "class PairBox[X]\n"
    "  var p: X\n"
    "  new create(p': X) => p = consume p'\n"
    "class C[R: Any #read, X: String val]\n"
    "  let field_r: R\n"
    "  new create(r': R) => field_r = r'\n"
    "  fun box f[\n"
    "    S: Any #share,\n"
    "    U: (String val & U8),\n"
    "    B: Boxed[U8] #read,\n"
    "    A: Any #any,\n"
    "    P: PairBox[(this->String ref, this->R)] iso,\n"
    "    RL: PairBox[(this->String ref, this->String ref)] #read,\n"
    "    PR: Boxed[A] iso](\n"
    "    s: S,\n"
    "    u_this: this->U,\n"
    "    u_val: val->this->U,\n"
    "    u_left: U->this->String ref,\n"
    "    u_box_nom: val->this->Boxed[U] ref,\n"
    "    b_in: B->this->String ref,\n"
    "    a_in: val->this->A,\n"
    "    make_p: {(): P^} val,\n"
    "    make_rl: {(): RL^} val,\n"
    "    make_pr: {(): PR^} val)\n"
    "  =>\n"
    "    iftype R <: String val then\n"
    "      iftype R <: U8 then\n"
    "        let d_val: this->String val = \"a\"\n"
    "        let d_iso_alias: this->String iso! = \"b\"\n"
    "        let d_val_nested: val->this->String ref = \"c\"\n"
    "        let d_share: this->S = s\n"
    "        let vacuous = field_r\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    iftype R <: X then\n"
    "      iftype X <: U8 then\n"
    "        let co_vacuous = field_r\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    iftype R <: C1 ref then\n"
    "      iftype R <: C2 ref then\n"
    "        let ctx_vacuous = (make_p()).p._1\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    iftype B <: Boxed[U8] val then\n"
    "      iftype B <: U8 then\n"
    "        let s2_single_unsat: B->this->String ref = b_in\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    iftype A <: Any #read then\n"
    "      iftype A <: C1 val then\n"
    "        iftype A <: C2 val then\n"
    "          let s2_nested_unsat: val->this->A = a_in\n"
    "          None\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    iftype RL <: PairBox[(this->String ref, this->String ref)] iso then\n"
    "      iftype RL <: U8 then\n"
    "        let left_ctx_vacuous = (make_rl()).p._1\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "    iftype A <: String val then\n"
    "      iftype A <: U8 then\n"
    "        let pr_field = (make_pr()).f\n"
    "        let right_ctx_vacuous: this->PR^->A = pr_field\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "  fun box sat_guarded_sig[A: Any #read, B: Any #read](\n"
    "    sg_param: this->B): this->B => sg_param\n"
    "  fun box sat_guarded_sig[A: Any #read, B: Any #read](\n"
    "    sg_param: this->B): this->B\n"
    "    iftype A <: B and B <: String val => sg_param\n"
    "  fun box sat_or_sig[B: Any #read](\n"
    "    so_param: this->B): this->B => so_param\n"
    "  fun box sat_or_sig[B: Any #read](\n"
    "    so_param: this->B): this->B\n"
    "    iftype B <: (C1 val & C2 val) or B <: String val => so_param\n"
    "  fun box unsat_or_sig[B: Any #read](\n"
    "    uo_param: this->B): this->B => uo_param\n"
    "  fun box unsat_or_sig[B: Any #read](\n"
    "    uo_param: this->B): this->B\n"
    "    iftype B <: (C1 val & C2 val) or B <: (U8 & String val) => uo_param\n"
    "  fun box guarded_sig[A: Any #read, B: Any #read](\n"
    "    g_param: this->B): this->B => g_param\n"
    "  fun box guarded_sig[A: Any #read, B: Any #read](\n"
    "    g_param: this->B): this->B\n"
    "    iftype A <: B and B <: String val and A <: C1 val and A <: C2 val\n"
    "  =>\n"
    "    g_param\n"
    "primitive PrimUnsat\n"
    "  fun box g[T: Boxed[this->String ref] trn](make: {(): T^} val) =>\n"
    "    iftype T <: Boxed[this->String ref] iso then\n"
    "      let prim_step1 = (make()).f\n"
    "      None\n"
    "    end\n"
    "trait GuardTrait[B: Any #read]\n"
    "  fun box inh_sat(p: this->B): this->B => p\n"
    "  fun box inh_sat(p: this->B): this->B\n"
    "    iftype B <: String val => p\n"
    "  fun box inh_sat_box(): (Boxed[this->B] val | None) => None\n"
    "  fun box inh_sat_box(): (Boxed[this->B] val | None)\n"
    "    iftype B <: String val => None\n"
    "  fun box inh_unsat_box[Z: Boxed[B] #read]():\n"
    "    (Boxed[this->B] val | None) => None\n"
    "  fun box inh_unsat_box[Z: Boxed[B] #read]():\n"
    "    (Boxed[this->B] val | None)\n"
    "    iftype B <: String val and Z <: Boxed[U8] val => None\n"
    "class GuardChild[B: Any #read] is GuardTrait[B]\n"
    "interface val Grow1[A]\n"
    "  fun f(): Grow1[Array[A]]\n"
    "interface val Grow2[A]\n"
    "  fun f(): Grow2[Array[A]]\n"
    "class IndetGuard\n"
    "  fun box indet_iftype[B: Boxed[Grow1[U8]] #read](r: this->B) =>\n"
    "    iftype B <: Boxed[Grow2[U8]] val then\n"
    "      let indet_stay = r\n"
    "      None\n"
    "    end\n"
    "  fun box or_indet_sat[B: Boxed[Grow1[U8]] #read](\n"
    "    p: this->B): this->B => p\n"
    "  fun box or_indet_sat[B: Boxed[Grow1[U8]] #read](p: this->B): this->B\n"
    "    iftype B <: Boxed[Grow2[U8]] val or B <: Any val => p\n"
    "  fun box or_indet_unsat[B: Boxed[Grow1[U8]] #read](\n"
    "    p: this->B): this->B => p\n"
    "  fun box or_indet_unsat[B: Boxed[Grow1[U8]] #read](p: this->B): this->B\n"
    "    iftype B <: Boxed[Grow2[U8]] val or B <: U8 => p\n"
    "class GuardedOther[Y: Any #read, Z: Boxed[Y] #read]\n"
    "  fun box bar(y: this->Y): this->Y => y\n"
    "  fun box bar(y: this->Y): this->Y\n"
    "    iftype Y <: String val and Z <: Boxed[U8] val => y\n"
    "  fun box bar_box(): (Boxed[this->Y] val | None) => None\n"
    "  fun box bar_box(): (Boxed[this->Y] val | None)\n"
    "    iftype Y <: String val and Z <: Boxed[U8] val => None\n"
    "  fun box bar_box_sat(): (Boxed[this->Y] val | None) => None\n"
    "  fun box bar_box_sat(): (Boxed[this->Y] val | None)\n"
    "    iftype Y <: String val => None\n"
    "interface HasBarBox[Y: Any #read]\n"
    "  fun box bar_box(): (Boxed[this->Y] val | None)\n"
    "class CrossCaller\n"
    "  fun box sub_other[Y: Any #read, Z: Boxed[Y] #read](\n"
    "    g: GuardedOther[Y, Z] box): HasBarBox[Y] box => g\n"
    "class SelfGuard[A: Any #read, B: Any #read]\n"
    "  fun box self_g(x: A) => None\n"
    "  fun box self_g(x: A) iftype A <: Boxed[this->A] val => None\n"
    "  fun box self_g_and(x: A) => None\n"
    "  fun box self_g_and(x: A)\n"
    "    iftype A <: Boxed[this->A] val and B <: String val => None\n"
    "type ApplyLeftU[L: #any*, R] is L->R\n"
    "primitive PrimCompUnsat\n"
    "  fun box f[T: Boxed[U8] #read]() =>\n"
    "    iftype T <: Boxed[U8] trn then\n"
    "      iftype T <: U8 then\n"
    "        let cl_unsat:\n"
    "          (ApplyLeftU[T^->this->Boxed[U8] ref, String ref] | None) = None\n"
    "        None\n"
    "      end\n"
    "    end\n"
    "class Step2AndCompound\n"
    "  fun box s2_pos[B: Boxed[U8] #read, A: Any #read](\n"
    "    b_in: B->A, a_in: this->A)\n"
    "  =>\n"
    "    iftype B <: Boxed[U8] val then\n"
    "      let s2_id: this->B->A = b_in\n"
    "      None\n"
    "    end\n"
    "  fun box compound_left[T: Boxed[U8] trn](\n"
    "    cl_ok: ApplyLeftU[T^->this->Boxed[U8] ref, String box],\n"
    "    make_stay:\n"
    "      {(): ApplyLeftU[T^->this->Boxed[U8] ref, String ref]} val)\n"
    "  =>\n"
    "    let cl_ok_read = cl_ok\n"
    "    let cl_stay_read = make_stay()\n";

  TEST_COMPILE(src);

  ASSERT_EQ(TK_ARROW, ast_id(type_of("u_this")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("u_val")));
  ASSERT_TRUE(type_contains_thistype(type_of("u_val")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("u_left")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("u_box_nom")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("d_val")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("d_iso_alias")));
  ASSERT_EQ(TK_TAG, type_cap(type_of("d_iso_alias")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("d_val_nested")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("d_val_nested")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("d_share")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("vacuous")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("co_vacuous")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("ctx_vacuous")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("s2_single_unsat")));
  ASSERT_TRUE(type_contains_thistype(type_of("s2_nested_unsat")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("left_ctx_vacuous")));
  ASSERT_TRUE(type_contains_thistype(type_of("right_ctx_vacuous")));
  ast_t* sg_m = ast_childidx(lookup_member("C", "sat_guarded_sig"), 1);
  ast_t* so_m = ast_childidx(lookup_member("C", "sat_or_sig"), 1);
  ast_t* uo_m = ast_childidx(lookup_member("C", "unsat_or_sig"), 1);
  ast_t* g_m = ast_childidx(lookup_member("C", "guarded_sig"), 1);
  ASSERT_EQ(TK_TYPEPARAMREF,
    ast_id(ast_type(ast_child(ast_childidx(sg_m, 3)))));
  ASSERT_EQ(TK_TYPEPARAMREF,
    ast_id(ast_type(ast_child(ast_childidx(so_m, 3)))));
  ASSERT_EQ(TK_ARROW, ast_id(ast_type(ast_child(ast_childidx(uo_m, 3)))));
  ASSERT_EQ(TK_ARROW, ast_id(ast_type(ast_child(ast_childidx(g_m, 3)))));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("prim_step1")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("prim_step1")));
  ast_t* is_grp = lookup_member("GuardChild", "inh_sat");
  ASSERT_EQ(TK_METHODGROUP, ast_id(is_grp));
  ast_t* is_base = ast_childidx(is_grp, 0);
  ast_t* is_m = ast_childidx(is_grp, 1);
  ASSERT_EQ(TK_ARROW,
    ast_id(ast_childidx(ast_child(ast_childidx(is_base, 3)), 1)));
  ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(is_base, 4)));
  ASSERT_EQ(TK_TYPEPARAMREF,
    ast_id(ast_childidx(ast_child(ast_childidx(is_m, 3)), 1)));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(is_m, 4)));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("indet_stay")));
  ast_t* ois_m = ast_childidx(lookup_member("IndetGuard", "or_indet_sat"), 1);
  ast_t* oiu_m = ast_childidx(lookup_member("IndetGuard", "or_indet_unsat"), 1);
  ASSERT_EQ(TK_TYPEPARAMREF,
    ast_id(ast_type(ast_child(ast_childidx(ois_m, 3)))));
  ASSERT_EQ(TK_ARROW, ast_id(ast_type(ast_child(ast_childidx(oiu_m, 3)))));
  ast_t* go_m = ast_childidx(lookup_member("GuardedOther", "bar"), 1);
  ASSERT_EQ(TK_ARROW, ast_id(ast_type(ast_child(ast_childidx(go_m, 3)))));
  ast_t* gob_m = ast_childidx(lookup_member("GuardedOther", "bar_box"), 1);
  ASSERT_TRUE(type_contains_thistype(ast_childidx(gob_m, 4)));
  ast_t* gobs_m = ast_childidx(
    lookup_member("GuardedOther", "bar_box_sat"), 1);
  ASSERT_FALSE(type_contains_thistype(ast_childidx(gobs_m, 4)));
  ast_t* isb_m = ast_childidx(lookup_member("GuardChild", "inh_sat_box"), 1);
  ASSERT_FALSE(type_contains_thistype(ast_childidx(isb_m, 4)));
  ast_t* iub_m = ast_childidx(
    lookup_member("GuardChild", "inh_unsat_box"), 1);
  ASSERT_TRUE(type_contains_thistype(ast_childidx(iub_m, 4)));
  ast_t* self_m = ast_childidx(lookup_member("SelfGuard", "self_g"), 1);
  ASSERT_TRUE(type_contains_thistype(ast_childidx(ast_childidx(self_m, 5), 1)));
  ast_t* self_a = ast_childidx(lookup_member("SelfGuard", "self_g_and"), 1);
  ASSERT_TRUE(type_contains_thistype(ast_childidx(self_a, 5)));
  ASSERT_TRUE(type_contains_thistype(type_of("cl_unsat")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("s2_id")));
  ASSERT_FALSE(type_contains_thistype(type_of("s2_id")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("cl_ok_read")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("cl_ok_read")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("cl_stay_read")));
}

TEST_F(EnclosingThisTest, SingleMethodInterfaceThisSimplifiesAndKeepsOwnRange)
{
  const char* ok_src =
    "class Boxed\n"
    "interface Mix[A]\n"
    "  fun box apply(x: this->A): this->A\n"
    "interface Parent\n"
    "  fun box apply[B: (String val | U8)](x: this->B): this->B\n"
    "interface Child is Parent\n"
    "interface val GetCon[A]\n"
    "  fun box get(): A\n"
    "trait DefParent\n"
    "  fun box def_arg[B: (String val | U8), D = this->B](x: D): D => x\n"
    "  fun box def_con[B: (String val | U8), C: GetCon[this->B] val](\n"
    "    x: C): C => x\n"
    "class DefChild is DefParent\n"
    "interface SplitRange[T: Boxed trn, A]\n"
    "  fun box apply(): T^->A\n"
    "interface val IdFn[A]\n"
    "  fun box apply(x: A): A\n"
    "class NarrowSmi[R: Any #read]\n"
    "  fun box take_fn(f: IdFn[this->R] val) => None\n"
    "  fun box make(x: IdFn[this->R] val) =>\n"
    "    var m: IdFn[this->R] val = x\n"
    "    iftype R <: String val then\n"
    "      m = {tag(a) => a} val\n"
    "      None\n"
    "    end\n"
    "  fun box make_guarded() => None\n"
    "  fun box make_guarded() iftype R <: String val =>\n"
    "    take_fn({tag(a) => a} val)\n"
    "  fun box mk_smi(): (Mix[R] val | None) =>\n"
    "    iftype R <: Any val then\n"
    "      {tag(x) => x} val\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun box mk_smi_unsat(): (Mix[R] val | None) =>\n"
    "    iftype R <: String val then\n"
    "      iftype R <: U8 then\n"
    "        {tag(x) => x} val\n"
    "      else\n"
    "        None\n"
    "      end\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "  fun box mk_id(): ({(this->R): this->R} val | None) =>\n"
    "    iftype R <: Any val then\n"
    "      {(x) => x} val\n"
    "    else\n"
    "      None\n"
    "    end\n"
    "primitive P\n"
    "  fun share[T: Any #share]() =>\n"
    "    let f_t: Mix[T] val = {tag(x) => x} val\n"
    "    let f_val: Mix[String val] val = {tag(x) => x} val\n"
    "    let f_iso_alias: Mix[String iso!] val = {tag(x) => x} val\n"
    "    let f_parent: Parent val = {tag[B: (String val | U8)](x) => x} val\n"
    "    let f_child: Child val = {tag[B: (String val | U8)](x) => x} val\n"
    "  fun box prim_enclosing_simplifies[T: Boxed trn]() =>\n"
    "    let ok_split: SplitRange[T, this->String ref] val =\n"
    "      {tag() => \"ok\"} val\n"
    "  fun box prim_plain_a[T: Boxed trn]():\n"
    "    IdFn[T^->this->String ref] val\n"
    "  =>\n"
    "    {(x) => x} val\n";

  TEST_COMPILE(ok_src);

  ast_t* def_m = lookup_member("DefChild", "def_arg");
  ast_t* def_tp_d = ast_childidx(ast_childidx(def_m, 2), 1);
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(def_tp_d, 2)));
  ast_t* con_m = lookup_member("DefChild", "def_con");
  ast_t* con_tp_c = ast_childidx(ast_childidx(con_m, 2), 1);
  ASSERT_FALSE(type_contains_thistype(ast_childidx(con_tp_c, 1)));
  ast_t* prim_plain_body = ast_child(
    ast_childidx(lookup_member("P", "prim_plain_a"), 7));
  ASSERT_FALSE(type_contains_thistype(ast_type(prim_plain_body)));
  ast_t* make_body = ast_childidx(lookup_member("NarrowSmi", "make"), 7);
  ast_t* iftype_set = ast_childidx(make_body, 1);
  ast_t* iftype_node = ast_child(iftype_set);
  ast_t* assign_node = ast_child(ast_childidx(iftype_node, 2));
  ASSERT_FALSE(type_contains_thistype(ast_type(ast_childidx(assign_node, 1))));
  ast_t* mg = ast_childidx(lookup_member("NarrowSmi", "make_guarded"), 1);
  ast_t* mg_call = ast_child(ast_childidx(mg, 7));
  ast_t* mg_arg = ast_child(ast_childidx(mg_call, 1));
  ASSERT_FALSE(type_contains_thistype(ast_type(mg_arg)));
  ast_t* mk_smi_if = ast_child(
    ast_child(ast_childidx(lookup_member("NarrowSmi", "mk_smi"), 7)));
  ast_t* mk_smi_lam = ast_child(ast_childidx(mk_smi_if, 2));
  ASSERT_FALSE(type_contains_thistype(ast_type(mk_smi_lam)));
  ast_t* mk_smi_def = (ast_t*)ast_data(ast_type(mk_smi_lam));
  ast_t* mk_smi_apply = lookup_member(
    ast_name(ast_child(mk_smi_def)), "apply");
  ASSERT_EQ(TK_TYPEPARAMREF,
    ast_id(ast_type(ast_child(ast_childidx(mk_smi_apply, 3)))));
  ast_t* mk_unsat_if1 = ast_child(
    ast_child(ast_childidx(lookup_member("NarrowSmi", "mk_smi_unsat"), 7)));
  ast_t* mk_unsat_if2 = ast_child(ast_child(ast_childidx(mk_unsat_if1, 2)));
  ast_t* mk_unsat_lam = ast_child(ast_childidx(mk_unsat_if2, 2));
  ast_t* mk_unsat_def = (ast_t*)ast_data(ast_type(mk_unsat_lam));
  ast_t* mk_unsat_apply = lookup_member(
    ast_name(ast_child(mk_unsat_def)), "apply");
  ASSERT_EQ(TK_ARROW,
    ast_id(ast_type(ast_child(ast_childidx(mk_unsat_apply, 3)))));
  ast_t* mk_id_if = ast_child(
    ast_child(ast_childidx(lookup_member("NarrowSmi", "mk_id"), 7)));
  ast_t* mk_id_lam = ast_child(ast_childidx(mk_id_if, 2));
  ASSERT_FALSE(type_contains_thistype(ast_type(mk_id_lam)));

  restart();
  const char* prim_smi_src =
    "class Cell\n"
    "class Boxed\n"
    "interface PrimMix[U: Boxed trn]\n"
    "  fun box apply(): U^->this->String ref ?\n"
    "primitive P\n"
    "  fun box make[U: Boxed trn]() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad: PrimMix[U] box = {()(c) => \"val\"}\n";

  DO(compile_errors(prim_smi_src, "function body isn't the result type"));

  // Multi-candidate single-method interface inference with method-level type
  // parameters reifies each candidate's own `this->` over `{ref, val, box}`.
  restart();
  const char* prim_multi_smi_src =
    "class Cell\n"
    "class Boxed\n"
    "interface I1\n"
    "  fun box apply[U: Boxed trn](): U^->this->String ref ?\n"
    "interface I2\n"
    "  fun box apply[V: Boxed trn](): V^->this->String ref ?\n"
    "primitive P\n"
    "  fun box make() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad: (I1 box | I2 box) = {[W: Boxed trn]()(c) => \"val\"}\n";

  DO(compile_errors(prim_multi_smi_src, "function body isn't the result type"));

  restart();
  const char* prim_join_smi_src =
    "class Cell\n"
    "class Boxed\n"
    "interface I1[U: Boxed trn]\n"
    "  fun box apply(x: U^->this->String ref): U^->this->String ref\n"
    "interface I2[U: Boxed trn]\n"
    "  fun box apply(x: String val): String val\n"
    "primitive P\n"
    "  fun box make[U: Boxed trn]() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad: (I1[U] box | I2[U] box) = {(x)(c) => x}\n";

  DO(compile_errors(prim_join_smi_src,
    "a lambda parameter must specify a type or be inferable from context"));

  // When instantiating Both[this->String ref], the type argument carries the
  // enclosing `this->` while `apply` declares its own `this->`; the two stay
  // distinct.
  restart();
  const char* both_src =
    "interface Both[A]\n"
    "  fun box apply(x: A): this->String ref\n"
    "class C\n"
    "  fun box make(): Both[this->String ref] box =>\n"
    "    {(x) => x}\n";

  DO(compile_errors(both_src, "function body isn't the result type"));
}

TEST_F(EnclosingThisTest,
  PrimitiveBodySimplifiesOverValBoxSignatureKeepsFullRange)
{
  const char* src =
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "interface val GetI[A]\n"
    "  fun box get(): A\n"
    "interface val GetIStar[A: #any*]\n"
    "  fun box get(): A\n"
    "class val Wrap[A: Any #share]\n"
    "  let _v: A\n"
    "  new val create(v: A) => _v = v\n"
    "  fun box get(): A => _v\n"
    "class val Holder[A: #any*]\n"
    "  new val create() => None\n"
    "class val Two[A, B]\n"
    "  new val create() => None\n"
    "type IdAlias[A] is A\n"
    "type WrapIsect[A: #any*] is (GetIStar[A] val & Any val)\n"
    "type RecAlias[A] is (Holder[RecAlias[A]] val | A)\n"
    "type RecS is (None | Holder[box->RecS] val)\n"
    "type LamCon[A] is {[Y: (GetI[A] val & Any val)](A): Y}\n"
    "type ApplyLeft[L, R] is L->R\n"
    "interface val MakeOpt[U: Boxed[String ref] trn, A]\n"
    "  fun box apply(): (Holder[U^->A] val | None)\n"
    "trait HasSig\n"
    "  fun box sig[T: Boxed[this->String ref] trn]():\n"
    "    T^->this->String ref ?\n"
    "primitive Prim is HasSig\n"
    "  fun box sig[T: Boxed[this->String ref] trn]():\n"
    "    T^->this->String ref ?\n"
    "  =>\n"
    "    error\n"
    "  fun box struct_sub[T: Boxed[this->String ref] trn](\n"
    "    x: Wrap[T^->this->String ref] val): GetI[T^->this->String ref] val\n"
    "  =>\n"
    "    x\n"
    "  fun box opt_smi[T: Boxed[String ref] trn]() =>\n"
    "    let ok_opt: MakeOpt[T, this->String ref] = {() => None}\n"
    "  fun box guard_full[T: Boxed[this->String ref] trn, G: Any #read]() =>\n"
    "    None\n"
    "  fun box guard_full[T: Boxed[this->String ref] trn, G: Any #read]()\n"
    "    iftype G <: GetI[T^->this->String ref] val => None\n"
    "  fun box rec_typearg(x: Holder[this->RecS] val) =>\n"
    "    let rec_ta_read = x\n"
    "  fun box body_val[T: Boxed[this->String ref] trn, IG: Any #read](\n"
    "    make: {(): T^} val,\n"
    "    p_sig: T^->this->String ref,\n"
    "    p_tup: (T^->this->String ref, U8),\n"
    "    p_uni: (T^->this->String ref | None),\n"
    "    p_two: Two[T^->this->String ref, T^->this->String ref] val,\n"
    "    p_arr_wrap: this->Holder[T^->this->String ref] ref,\n"
    "    p_alias: IdAlias[T^->this->String ref],\n"
    "    p_alias_isect: WrapIsect[T^->this->String ref],\n"
    "    p_rec_alias: RecAlias[T^->this->String ref],\n"
    "    p_lam_con: LamCon[T^->this->String ref],\n"
    "    p_box_nested: box->T^->this->String ref,\n"
    "    p_left_nested: ApplyLeft[T^->this->Boxed[String ref] ref,\n"
    "      String ref],\n"
    "    p_isect: (GetIStar[T^->this->String ref] val & Any val),\n"
    "    def_p: String val = (let d: T^->this->String ref = \"d\"; d)):\n"
    "    String val\n"
    "  =>\n"
    "    let prim_val = (make()).f\n"
    "    let body_written: T^->this->String ref = \"w\"\n"
    "    let param_read = p_sig\n"
    "    let tup_read = p_tup\n"
    "    let uni_read = p_uni\n"
    "    let two_read = p_two\n"
    "    let arr_wrap_read = p_arr_wrap\n"
    "    let alias_read = p_alias\n"
    "    let alias_isect_read = p_alias_isect\n"
    "    let rec_alias_read = p_rec_alias\n"
    "    let lam_con_read = p_lam_con\n"
    "    let box_nested_read = p_box_nested\n"
    "    let left_nested_read = p_left_nested\n"
    "    let isect_read = p_isect\n"
    "    let cap_fn = {()(p_sig) => p_sig} val\n"
    "    let lam_cap = {()(x = (let c: T^->this->String ref = \"c\"; c)) =>\n"
    "      x} val\n"
    "    let obj_init = object\n"
    "      let fld: String val = (let o: T^->this->String ref = \"o\"; o)\n"
    "    end\n"
    "    let actor_cap = object\n"
    "      let f: String val = consume p_sig\n"
    "      be ping() => None\n"
    "    end\n"
    "    iftype IG <: (GetI[T^->this->String ref] val & Any val) then\n"
    "      let iftype_rhs_ok: U8 = 1\n"
    "      None\n"
    "    end\n"
    "    prim_val\n"
    "  fun box body_cons[T: Boxed[this->String ref] trn](\n"
    "    p_cons: Boxed[T^->this->String ref] iso)\n"
    "  =>\n"
    "    iftype T <: Boxed[this->String ref] trn then\n"
    "      let actor_cons = object\n"
    "        let b: Boxed[String val] iso = consume p_cons\n"
    "        be ping() => None\n"
    "      end\n"
    "      None\n"
    "    end\n"
    "  fun box body_tp[A: String #read, T: Boxed[this->A] trn](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    let prim_tp = (make()).f\n"
    "class Cls\n"
    "  fun box body_cls[T: Boxed[this->String ref] trn](\n"
    "    make: {(): T^} val)\n"
    "  =>\n"
    "    let cls_arrow = (make()).f\n";

  TEST_COMPILE(src);

  ast_t* prim_sig = lookup_member("Prim", "sig");
  ASSERT_EQ(TK_ARROW, ast_id(ast_childidx(prim_sig, 4)));
  ast_t* opt_smi_assign = ast_child(
    ast_childidx(lookup_member("Prim", "opt_smi"), 7));
  ASSERT_FALSE(type_contains_thistype(
    ast_type(ast_childidx(opt_smi_assign, 1))));
  ast_t* gf_m = ast_childidx(lookup_member("Prim", "guard_full"), 1);
  ASSERT_TRUE(type_contains_thistype(
    ast_childidx(ast_childidx(gf_m, 5), 1)));
  ast_t* rec_ta_arg = ast_child(ast_childidx(type_of("rec_ta_read"), 2));
  ASSERT_EQ(TK_ARROW, ast_id(rec_ta_arg));
  ast_t* bv_body = ast_childidx(lookup_member("Prim", "body_val"), 7);
  ast_t* bv_iftype = NULL;
  for(ast_t* st = ast_child(bv_body); st != NULL; st = ast_sibling(st))
  {
    if(ast_id(st) == TK_IFTYPE_SET)
    {
      bv_iftype = ast_child(st);
      break;
    }
  }
  ASSERT_NE(bv_iftype, nullptr);
  ASSERT_FALSE(type_contains_thistype(ast_childidx(bv_iftype, 1)));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("p_sig")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("prim_val")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("prim_val")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("body_written")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("body_written")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("d")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("d")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("c")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("c")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("o")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("o")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("param_read")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("param_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("tup_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("uni_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("two_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("alias_read")));
  ASSERT_TRUE(type_contains_thistype(type_of("alias_isect_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("rec_alias_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("lam_con_read")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("box_nested_read")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("box_nested_read")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("left_nested_read")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("left_nested_read")));
  ASSERT_FALSE(type_contains_thistype(
    ast_childidx(ast_childidx(type_of("arr_wrap_read"), 1), 2)));
  ASSERT_TRUE(type_contains_thistype(type_of("isect_read")));
  ASSERT_FALSE(type_contains_thistype(type_of("cap_fn")));
  ASSERT_FALSE(type_contains_thistype(type_of("actor_cap")));
  ASSERT_FALSE(type_contains_thistype(type_of("actor_cons")));
  ASSERT_EQ(TK_ARROW, ast_id(type_of("cls_arrow")));

  ast_t* prim_tp = type_of("prim_tp");
  ASSERT_EQ(TK_ARROW, ast_id(prim_tp));
  ASSERT_FALSE(type_contains_thistype(prim_tp));
  ast_t* prim_tp_rhs = ast_childidx(prim_tp, 1);
  ASSERT_EQ(TK_ARROW, ast_id(prim_tp_rhs));
  ASSERT_EQ(TK_VAL, ast_id(ast_child(prim_tp_rhs)));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(ast_childidx(prim_tp_rhs, 1)));

  // Nested capturing lambda explicit return type stays at {ref, val, box}.
  restart();
  const char* lam_ret_src =
    "class Cell\n"
    "class Boxed\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad = {()(c): T^->this->String ref => \"val\"}\n";

  DO(compile_errors(lam_ret_src, "function body isn't the result type"));

  // Nested object literal method signature stays at {ref, val, box}.
  restart();
  const char* obj_meth_src =
    "class Cell\n"
    "class Boxed\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let bad = object\n"
    "      let c: Cell ref = Cell\n"
    "      fun box g(): T^->this->String ref => \"val\"\n"
    "    end\n";

  DO(compile_errors(obj_meth_src, "function body isn't the result type"));

  // Nested object literal method body stays at {ref, val, box}.
  restart();
  const char* obj_body_src =
    "class Cell\n"
    "class Boxed\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let bad = object\n"
    "      let c: Cell ref = Cell\n"
    "      fun box g(): String val =>\n"
    "        let x: T^->this->String ref = \"val\"\n"
    "        x\n"
    "    end\n";

  DO(compile_errors(obj_body_src,
    "Invalid type for field of assignment: T trn ^->this->String ref"));

  // Nested capturing lambda body stays at {ref, val, box}.
  restart();
  const char* lam_body_src =
    "class Cell\n"
    "class Boxed\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad = {()(c): String val =>\n"
    "      let x: T^->this->String ref = \"val\"\n"
    "      x\n"
    "    }\n";

  DO(compile_errors(lam_body_src,
    "Invalid type for field of assignment: T trn ^->this->String ref"));

  // Value-type intersections keep {ref, val, box} even inside a primitive fun
  // box body.
  restart();
  const char* direct_isect_src =
    "class Boxed\n"
    "interface val NeedNoRef[X: (String val | String box)]\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let x: ((NeedNoRef[T^->this->String ref] val & Any val) | None) =\n"
    "      None\n";

  const char* isect_ref_err =
    "NeedNoRef[T trn ^->this->String ref] val can't be in an intersection type:"
    " its type argument is outside its constraint if this is a ref";
  DO(compile_errors(direct_isect_src, isect_ref_err));

  restart();
  const char* alias_isect_src =
    "class Boxed\n"
    "interface val NeedNoRef[X: (String val | String box)]\n"
    "type WrapIsect[X: (String val | String box)] is\n"
    "  (NeedNoRef[X] val & Any val)\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let x: (WrapIsect[T^->this->String ref] | None) = None\n";

  DO(compile_errors(alias_isect_src, isect_ref_err));

  restart();
  const char* alias_arg_isect_src =
    "class Boxed\n"
    "interface val NeedNoRef[X: (String val | String box)]\n"
    "type Id[Y] is Y\n"
    "type WrapIsect[X: (String val | String box)] is\n"
    "  Id[(NeedNoRef[X] val & Any val)]\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let x: (WrapIsect[T^->this->String ref] | None) = None\n";

  DO(compile_errors(alias_arg_isect_src, isect_ref_err));

  restart();
  const char* lam_alias_isect_src =
    "class Boxed\n"
    "interface val NeedNoRef[X: (String val | String box)]\n"
    "type LamIsect[X: (String val | String box)] is\n"
    "  {(): (NeedNoRef[X] val & Any val)}\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn]() =>\n"
    "    let x: (LamIsect[T^->this->String ref] | None) = None\n";

  DO(compile_errors(lam_alias_isect_src, isect_ref_err));

  restart();
  const char* reify_isect_src =
    "class Boxed\n"
    "interface val GetIStar[A: #any*]\n"
    "  fun box get(): A\n"
    "type WrapIsect[X: #any*] is (GetIStar[X] val & Any val)\n"
    "type LamIsect[X: #any*] is {(): (GetIStar[X] val & Any val)}\n"
    "class MakeIsect[T: Boxed trn, A: String #read]\n"
    "  fun box get_direct(): ((GetIStar[T^->A] val & Any val) | None) => None\n"
    "  fun box get_alias(): (WrapIsect[T^->A] | None) => None\n"
    "  fun box get_lam(): (LamIsect[T^->A] | None) => None\n"
    "  fun box check_con[X: (GetIStar[T^->A] val & Any val)](x: X) => None\n"
    "  fun box check_union_con[X: ((GetIStar[T^->A] val & Any val) | None)](\n"
    "    x: X) => None\n"
    "  fun box check_guard_con[IG: Any #read](x: IG): (String val | U8) => 0\n"
    "  fun box check_guard_con[IG: Any #read](x: IG): String val\n"
    "    iftype IG <: (GetIStar[T^->A] val & Any val) => \"ok\"\n"
    "  fun box check_nested_guard[IG: Any #read](x: IG): (String val | U8) =>\n"
    "    0\n"
    "  fun box check_nested_guard[IG: Any #read](x: IG): String val\n"
    "    iftype IG <: (GetIStar[(GetIStar[T^->A] val & Any val)] val &\n"
    "      Any val) => \"ok\"\n"
    "class val StrGet\n"
    "  fun box get(): String val => \"s\"\n"
    "class val NestedGet\n"
    "  fun box get(): (GetIStar[String val] val & Any val) => StrGet\n"
    "primitive Prim\n"
    "  fun box f[T: Boxed trn](m: MakeIsect[T, this->String ref] val) =>\n"
    "    let r_direct = m.get_direct()\n"
    "    let r_alias = m.get_alias()\n"
    "    let r_lam = m.get_lam()\n"
    "    m.check_con[StrGet val](StrGet)\n"
    "    m.check_union_con[StrGet val](StrGet)\n"
    "    let g_res: String val = m.check_guard_con[StrGet val](StrGet)\n"
    "    let ng_res = m.check_nested_guard[NestedGet val](NestedGet)\n";

  TEST_COMPILE(reify_isect_src);
  ASSERT_TRUE(type_contains_thistype(type_of("r_direct")));
  ASSERT_TRUE(type_contains_thistype(type_of("r_alias")));
  ASSERT_TRUE(type_contains_thistype(type_of("r_lam")));
  ASSERT_EQ(TK_UNIONTYPE, ast_id(type_of("ng_res")));

  // A fold keeps the results for an alias inside and outside an intersection
  // apart.
  restart();
  const char* fold_alias_isect_cache_src =
    "trait T1\n"
    "trait T2\n"
    "type UnionOf[X] is (T1 val | X)\n"
    "primitive Prim\n"
    "  fun box bad() =>\n"
    "    let x: ((UnionOf[this->T1 ref],\n"
    "      (UnionOf[this->T1 ref] & T2 box)) | None) = None\n";

  DO(compile_errors(fold_alias_isect_cache_src,
    "(T1 val | this->T1 ref) is a union type, so it can't be a member of an"
    " intersection type: only traits and interfaces can"));

  // Type parameter whose constraint carries a restricted `this->` must still
  // be rejected in a primitive value-type intersection when it fails at ref.
  restart();
  const char* tp_con_isect_src =
    "class Boxed\n"
    "interface val TakeVal\n"
    "  fun take(x: String val)\n"
    "interface val NeedTakeVal[X: TakeVal]\n"
    "interface val TakeT[X: #any*]\n"
    "  fun take(x: X)\n"
    "primitive Prim\n"
    "  fun box bad[T: Boxed trn, A: TakeT[T^->this->String ref] val](\n"
    "    x: ((NeedTakeVal[A] val & Any val) | None)) => None\n";

  DO(compile_errors(tp_con_isect_src,
    "NeedTakeVal[A val] val can't be in an intersection type: its type argument"
    " is outside its constraint if this is a ref"));

  restart();
  const char* dist_isect_src =
    "class Boxed\n"
    "trait I1\n"
    "trait I2\n"
    "primitive Prim\n"
    "  fun box bad[T: Boxed trn]() =>\n"
    "    let x: (T^->(this->I1 ref & I2 val) | None) = None\n";

  DO(compile_errors(dist_isect_src,
    "T trn ^->this->I1 ref and I2 val can't be members of the same intersection"
    " type: every member must have the same capability and ephemerality"));

  restart();
  const char* cap_isect_src =
    "class Boxed\n"
    "trait I1\n"
    "trait I2\n"
    "primitive Prim\n"
    "  fun box bad[T: Boxed trn]() =>\n"
    "    let x: ((T^->this->I1 ref & I2 val) | None) = None\n";

  DO(compile_errors(cap_isect_src,
    "T trn ^->this->I1 ref and I2 val can't be members of the same intersection"
    " type: every member must have the same capability and ephemerality"));

  restart();
  const char* cap_this_isect_src =
    "trait I1\n"
    "trait I2\n"
    "primitive Prim\n"
    "  fun box bad() =>\n"
    "    let x: ((this->I1 ref & this->I2 box) | None) = None\n";

  DO(compile_errors(cap_this_isect_src,
    "this->I1 ref and this->I2 box can't be members of the same intersection"
    " type: every member must have the same capability and ephemerality"));

  restart();
  const char* lam_reify_isect_src =
    "class Cell\n"
    "interface val NeedNoRef[X: (String val | String box)]\n"
    "interface box RetIsect[A: (String val | String box)]\n"
    "  fun box apply(): ((NeedNoRef[A] val & Any val) | None)\n"
    "primitive Prim\n"
    "  fun box f() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let bad: RetIsect[this->String ref] box = {()(c) => None}\n";

  DO(compile_errors(lam_reify_isect_src,
    "NeedNoRef[outer this->String ref] val can't be in an intersection type:"
    " its type argument is outside its constraint if this is a ref"));

  restart();
  const char* union_fold_isect_src =
    "class Boxed\n"
    "interface val InvI[A: #any*]\n"
    "  fun box id(x: A): A\n"
    "primitive Prim\n"
    "  fun box bad[T: Boxed trn]() =>\n"
    "    let x: (((InvI[T^->this->String ref] val |\n"
    "      InvI[String val] val) & Any val) | None) = None\n";

  DO(compile_errors(union_fold_isect_src,
    "(InvI[T trn ^->this->String ref] val | InvI[String val] val) is a union"
    " type, so it can't be a member of an intersection type: only traits and"
    " interfaces can"));

  restart();
  const char* alias_union_fold_isect_src =
    "class Boxed\n"
    "interface val InvI[A: #any*]\n"
    "  fun box id(x: A): A\n"
    "type WrapInvIsect[X: #any*] is (X & Any val)\n"
    "primitive Prim\n"
    "  fun box bad[T: Boxed trn]() =>\n"
    "    let x: (WrapInvIsect[(InvI[T^->this->String ref] val |\n"
    "      InvI[String val] val)] | None) = None\n";

  DO(compile_errors(alias_union_fold_isect_src,
    "(InvI[T trn ^->this->String ref] val | InvI[String val] val) is a union"
    " type, so it can't be a member of an intersection type: only traits and"
    " interfaces can"));

  restart();
  const char* phantom_lam_isect_src =
    "class Cell\n"
    "interface val GetI[A]\n"
    "  fun box get(): A\n"
    "interface val NeedNoRef[X: (String val | String box)]\n"
    "type Phantom[Y] is Any val\n"
    "type Lam[X: (String val | String box)] is\n"
    "  {(): ((GetI[Phantom[NeedNoRef[X] val]] val & Any val) | None)}\n"
    "interface box RetLam[A: (String val | String box)]\n"
    "  fun box apply(): (Lam[A] | None)\n"
    "primitive Prim\n"
    "  fun box bad() =>\n"
    "    let c: Cell ref = Cell\n"
    "    let l: RetLam[this->String ref] box = {()(c) => None}\n";

  DO(compile_errors(phantom_lam_isect_src,
    "NeedNoRef[outer this->String ref] val can't be in an intersection type:"
    " its type argument is outside its constraint if this is a ref"));

  restart();
  const char* rec_arrow_isect_src =
    "class Boxed\n"
    "trait I1[A]\n"
    "trait I2\n"
    "trait I3\n"
    "type RecI1 is (I1[RecI1] ref | I3 ref)\n"
    "primitive Prim\n"
    "  fun box bad[T: Boxed trn]() =>\n"
    "    let x: (((T^->this->RecI1) & I2 val) | None) = None\n";

  DO(compile_errors(rec_arrow_isect_src,
    "(T trn ^->this->I1[RecI1] ref | T trn ^->this->I3 ref) is a union type,"
    " so it can't be a member of an intersection type: only traits and"
    " interfaces can"));
}

TEST_F(EnclosingThisTest, PropagatedEnclosingThisSimplifies)
{
  const char* src =
    "class Boxed[X]\n"
    "  var f: X\n"
    "  new create(f': X) => f = consume f'\n"
    "class Cell\n"
    "class C\n"
    "  fun box outer_fn[R: Any #read](\n"
    "    b: Boxed[this->String ref] val,\n"
    "    r: this->R): {(): String val} box\n"
    "  =>\n"
    "    let share_lam = {ref()(r) =>\n"
    "      iftype R <: Any #share then\n"
    "        let s_read = r\n"
    "        None\n"
    "      end\n"
    "    }\n"
    "    {()(b, r): String val =>\n"
    "      let b_f = b.f\n"
    "      iftype R <: Any val then\n"
    "        let r_in_lam = r\n"
    "        None\n"
    "      end\n"
    "      let inner = {()(b_f): String val => b_f} val\n"
    "      inner()\n"
    "    }\n"
    "  fun box field_cap_iftype[R: Any #read](\n"
    "    bf: Boxed[this->R] val): {(): None} box\n"
    "  =>\n"
    "    {()(bf) =>\n"
    "      iftype R <: Any val then\n"
    "        let inner_f = {()(bf) => bf} val\n"
    "        None\n"
    "      end\n"
    "    }\n"
    "primitive Prim\n"
    "  fun box outer_fn[T: Boxed[this->String ref] trn](\n"
    "    make: {(): T^} val,\n"
    "    p_sig: T^->this->String ref): {(): String val} val\n"
    "  =>\n"
    "    let c: Cell ref = Cell\n"
    "    let cls_lam = {()(c, p_sig): String val =>\n"
    "      let prim_cap = {()(p_sig): String val => p_sig} val\n"
    "      prim_cap()\n"
    "    }\n"
    "    {()(make): String val =>\n"
    "      let prim_f = (make()).f\n"
    "      prim_f\n"
    "    } val\n";

  TEST_COMPILE(src);

  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("b_f")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("b_f")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("s_read")));
  ASSERT_EQ(TK_TYPEPARAMREF, ast_id(type_of("r_in_lam")));
  ASSERT_FALSE(type_contains_any_this(type_of("inner")));
  ASSERT_FALSE(type_contains_any_this(type_of("inner_f")));
  ASSERT_FALSE(type_contains_any_this(type_of("prim_cap")));
  ASSERT_EQ(TK_NOMINAL, ast_id(type_of("prim_f")));
  ASSERT_EQ(TK_VAL, type_cap(type_of("prim_f")));
}

TEST_F(EnclosingThisTest, DeferredOriginErrorsReportedWhenArrowSimplifies)
{
  const char* nom_src =
    "class Box[A: String val]\n"
    "type View[L, R] is L->R\n"
    "class C\n"
    "  fun box f(x: View[Box[U8] val, this->String ref]) => None\n";

  DO(compile_errors(nom_src, "type argument is outside its constraint"));

  restart();
  const char* uni_src =
    "class Box[A: String val]\n"
    "type View[L, R] is L->R\n"
    "class C\n"
    "  fun box f(x: View[(Box[U8] val | Box[U8] val), this->String ref]) =>\n"
    "    None\n";

  DO(compile_errors(uni_src, "type argument is outside its constraint"));

  restart();
  const char* arrow_src =
    "class Box[A: String val]\n"
    "type Inner[L] is L->String val\n"
    "type View[L, R] is L->R\n"
    "class C\n"
    "  fun box f(x: View[Inner[Box[U8] val], this->String ref]) => None\n";

  DO(compile_errors(arrow_src, "type argument is outside its constraint"));

  restart();
  const char* adapted_src =
    "class Box[A: String val]\n"
    "type Inner[L] is L->String ref\n"
    "class C\n"
    "  fun box f(x: this->Inner[Box[U8] val]) => None\n";

  DO(compile_errors(adapted_src, "type argument is outside its constraint"));

  restart();
  const char* kept_src =
    "class Box[A: String val]\n"
    "type View[L, R] is L->R\n"
    "class C\n"
    "  fun box f(x: View[Box[U8] box, this->String ref]) => None\n";

  DO(compile_errors(kept_src, "type argument is outside its constraint"));
  ASSERT_EQ(1u, errors_get_count(opt.check.errors));

  restart();
  const char* raw_arrow_src =
    "class Box[A: String val]\n"
    "type View[L, R] is L->R\n"
    "class C\n"
    "  fun box f(x: View[this->Box[U8] ref, String val]) => None\n";

  DO(compile_errors(raw_arrow_src, "type argument is outside its constraint"));

  restart();
  const char* alias_inst_src =
    "class Box[T: U8 val]\n"
    "type B[X] is Box[X] val\n"
    "type View[L, R] is L->R\n"
    "class Holder\n"
    "  fun box bad(): View[this->B[String val], B[U8 val]] =>\n"
    "    Box[U8 val]\n";

  DO(compile_errors(alias_inst_src, "type argument is outside its constraint"));
}

TEST_F(EnclosingThisTest, EnclosingThisFlagDoesNotLeakIntoEnclosingMethod)
{
  const char* src =
    "class Box[X]\n"
    "  var v: X\n"
    "  new create(v': X) => v = consume v'\n"
    "class C\n"
    "  var s: String ref = String\n"
    "  fun box take_val(b: Box[this->String ref] val) => None\n"
    "  fun box f[T: Any #read](\n"
    "    x: T,\n"
    "    fallback: Box[this->String ref] box,\n"
    "    b_iso: Box[this->String ref] iso)\n"
    "  =>\n"
    "    let leaving: Box[this->String ref] box =\n"
    "      iftype T <: Box[this->String ref] box then\n"
    "        x\n"
    "      else\n"
    "        fallback\n"
    "      end\n"
    "    let sibling_cap = {()(a = s, _: this->String ref = a) => a} box\n"
    "    let partial_app = this~take_val(consume val b_iso)\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(EnclosingThisTest, TransparentAliasDiscardingThisDoesNotAddThisParam)
{
  const char* src =
    "type AlwaysVal[X] is String val\n"
    "type WrapAlways[X] is AlwaysVal[X]\n"
    "type First[A: Any #any*, B] is A\n"
    "type ConstVal[X] is val->X\n"
    "type ForceVal[X] is X val\n"
    "type ArrowLeft[X: String #read] is X->String val\n"
    "type ArrowLeftRef[X: String #read] is X->String ref\n"
    "type Id[X: Any #any*] is X\n"
    "type RecWrap[X] is (None | X | Array[RecWrap[X]])\n"
    "type Dag0[X] is (X, X)\n"
    "type Dag1[X] is (Dag0[X], Dag0[X])\n"
    "type Dag2[X] is (Dag1[X], Dag1[X])\n"
    "type Dag3[X] is (Dag2[X], Dag2[X])\n"
    "type Dag4[X] is (Dag3[X], Dag3[X])\n"
    "type Dag5[X] is (Dag4[X], Dag4[X])\n"
    "type Dag6[X] is (Dag5[X], Dag5[X])\n"
    "type Dag7[X] is (Dag6[X], Dag6[X])\n"
    "type Dag8[X] is (Dag7[X], Dag7[X])\n"
    "type Dag9[X] is (Dag8[X], Dag8[X])\n"
    "type Dag10[X] is (Dag9[X], Dag9[X])\n"
    "type Dag11[X] is (Dag10[X], Dag10[X])\n"
    "type Dag12[X] is (Dag11[X], Dag11[X])\n"
    "type Dag13[X] is (Dag12[X], Dag12[X])\n"
    "type Dag14[X] is (Dag13[X], Dag13[X])\n"
    "type Dag15[X] is (Dag14[X], Dag14[X])\n"
    "type Dag16[X] is (Dag15[X], Dag15[X])\n"
    "type Dag17[X] is (Dag16[X], Dag16[X])\n"
    "type Dag18[X] is (Dag17[X], Dag17[X])\n"
    "type Dag19[X] is (Dag18[X], Dag18[X])\n"
    "type Dag20[X] is (Dag19[X], Dag19[X])\n"
    "interface Iface[T]\n"
    "  fun val apply(): T\n"
    "interface OwnTrn[T: String trn]\n"
    "  fun box apply(x: Id[T^->this->String ref]!)\n"
    "interface OwnAndOuter[T: String trn, U]\n"
    "  fun box apply(x: First[Id[T^->this->String ref]!, U])\n"
    "class FieldHolder[T]\n"
    "  let _f: T\n"
    "  new create(f': T) => _f = consume f'\n"
    "  fun box check_field() =>\n"
    "    iftype T <: Array[AlwaysVal[this->String ref]] val then\n"
    "      let f_cap_field = {() => _f} val\n"
    "      None\n"
    "    end\n"
    "primitive OwnPrim\n"
    "  fun box check_own() =>\n"
    "    let f_own: OwnTrn[String trn] ref = {box(x_own) => None} ref\n"
    "    let f_own_outer: OwnAndOuter[String trn, this->String iso] ref =\n"
    "      {box(x_own_outer) => None} ref\n"
    "    None\n"
    "class C\n"
    "  fun box check_all(\n"
    "    v: AlwaysVal[this->String ref],\n"
    "    id_ref: Id[this->String ref])\n"
    "  =>\n"
    "    let f_ret: {(): AlwaysVal[this->String ref]} val = {() => \"ok\"}\n"
    "    let f_param: {(AlwaysVal[this->String ref]): None} val =\n"
    "      {(x) => None}\n"
    "    let f_wrap: {(): WrapAlways[this->String ref]} val = {() => \"ok\"}\n"
    "    let f_first: {(): First[String val, this->String ref]} val =\n"
    "      {() => \"ok\"}\n"
    "    let f_const: {(): ConstVal[this->String ref]} val = {() => \"ok\"}\n"
    "    let f_force: {(): ForceVal[this->String ref]} val = {() => \"ok\"}\n"
    "    let f_capmod: {(): Id[this->String ref] val} val = {() => \"ok\"}\n"
    "    let f_ephmod: {(): Id[this->String iso]!} val = {() => \"ok\"}\n"
    "    let f_alhs: {(): ArrowLeft[this->String ref]} val = {() => \"ok\"}\n"
    "    let f_arr: {(): Array[AlwaysVal[this->String ref]]} val =\n"
    "      {() => Array[String val]}\n"
    "    let f_rec: {(): RecWrap[AlwaysVal[this->String ref]]} val =\n"
    "      {() => None}\n"
    "    let f_arrow: {(): this->AlwaysVal[this->String ref]} val =\n"
    "      {() => \"ok\"}\n"
    "    let f_iface: Iface[AlwaysVal[this->String ref]] val =\n"
    "      {val() => \"ok\"}\n"
    "    let f_cap_imp = {() => v} val\n"
    "    let f_cap_exp = {()(v) => v} val\n"
    "    let f_cap_rec = recover val {() => id_ref} val end\n"
    "    let f_need_inf: {(): Id[this->String ref] ?} val = {()? => error}\n"
    "    let f_rollback: {(): ArrowLeftRef[this->String ref] ?} val =\n"
    "      {()? => error}\n"
    "    let f_dag: {(): Dag20[this->String ref] ?} val =\n"
    "      {()? => error}\n"
    "    let f_dag_eph: {(): Dag20[this->String ref]! ?} val =\n"
    "      {()? => error}\n"
    "    None\n";

  TEST_COMPILE(src);

  auto lambda_rhs_type = [&](const char* entity, const char* method,
    const char* var_name) -> ast_t* {
    ast_t* body = ast_childidx(lookup_member(entity, method), 7);
    for(ast_t* st = ast_child(body); st != NULL; st = ast_sibling(st))
    {
      if(ast_id(st) == TK_ASSIGN)
      {
        ast_t* lhs = ast_child(st);
        if((ast_id(lhs) == TK_LET) &&
          (strcmp(ast_name(ast_child(lhs)), var_name) == 0))
          return ast_type(ast_sibling(lhs));
      }
    }
    return NULL;
  };

  const char* no_this_vars[] = {
    "f_ret", "f_param", "f_wrap", "f_first", "f_const", "f_force",
    "f_capmod", "f_alhs", "f_arr", "f_rec", "f_arrow",
    "f_iface", "f_cap_imp", "f_cap_exp", "f_cap_rec"
  };

  for(const char* name : no_this_vars)
  {
    ast_t* t = lambda_rhs_type("C", "check_all", name);
    ASSERT_NE((void*)NULL, t) << name;
    ASSERT_FALSE(type_contains_any_this(t)) << name;
  }

  ASSERT_FALSE(type_contains_any_this(type_of("f_cap_field")));
  ASSERT_TRUE(type_contains_any_this(type_of("x_own")));
  ASSERT_TRUE(type_contains_any_this(type_of("x_own_outer")));
  ast_t* f_own_outer_rhs = lambda_rhs_type("OwnPrim", "check_own",
    "f_own_outer");
  ASSERT_NE((void*)NULL, f_own_outer_rhs);
  ASSERT_FALSE(type_contains_any_this(f_own_outer_rhs));

  const char* keeps_this_vars[] = {
    "f_ephmod", "f_need_inf", "f_rollback", "f_dag", "f_dag_eph"
  };

  for(const char* name : keeps_this_vars)
  {
    ast_t* t = lambda_rhs_type("C", "check_all", name);
    ASSERT_NE((void*)NULL, t) << name;
    ASSERT_TRUE(type_contains_any_this(t)) << name;
  }
}

TEST_F(EnclosingThisTest, PrimitiveFunBoxIsectAliasKeepsRefThisRange)
{
  const char* src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type RecIsect[X] is (None | (X & I2 box) | Array[RecIsect[X]])\n"
    "primitive Prim\n"
    "  fun box f() =>\n"
    "    let g: {(): RecIsect[this->I1 ref]} val = {() => None}\n"
    "    None\n";

  const char* errs[] = {
    "this->I1 ref and I2 box can't be members of the same intersection type: "
    "every member must have the same capability and ephemerality",
    "outer this->I1 ref and I2 box can't be members of the same intersection "
    "type: every member must have the same capability and ephemerality",
    NULL
  };
  DO(test_expected_errors(src, "verify", errs));

  restart();
  const char* cap_isect_src =
    "interface I1\n"
    "  fun i1()\n"
    "interface I2\n"
    "  fun i2()\n"
    "type Id[X: Any #any*] is X\n"
    "type WrapIsect[X: Any #any*] is (X & I2 val)\n"
    "primitive Prim\n"
    "  fun box f[T: String trn](\n"
    "    a: (Id[T^->this->I1 ref]! & I2 val),\n"
    "    b: WrapIsect[Id[T^->this->I1 ref]!])\n"
    "  =>\n"
    "    let la = {() => a} box\n"
    "    let lb = {() => b} box\n"
    "    None\n";

  const char* cap_errs[] = {
    "(T trn ^->this->I1 ref)! and I2 val can't be members of the same "
    "intersection type: every member must have the same capability and "
    "ephemerality",
    "(T trn ^->this->I1 ref)! and I2 val can't be members of the same "
    "intersection type: every member must have the same capability and "
    "ephemerality",
    "((T trn ^->outer this->I1 ref)!)! and I2 val can't be members of the same "
    "intersection type: every member must have the same capability and "
    "ephemerality",
    "((T trn ^->outer this->I1 ref)!)! and I2 val can't be members of the same "
    "intersection type: every member must have the same capability and "
    "ephemerality",
    NULL
  };
  DO(test_expected_errors(cap_isect_src, "verify", cap_errs));
}
