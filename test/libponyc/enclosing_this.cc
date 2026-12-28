#include <gtest/gtest.h>
#include <platform.h>

#include <string>

#include "util.h"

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
    "  fun box f(w: Holder[this->A tag] iso) =>\n"
    "    object tag\n"
    "      let q: Any tag = consume w\n"
    "      let r: Holder[A tag] tag = Holder[A tag]\n"
    "      be go() => None\n"
    "    end";

  TEST_COMPILE(src);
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
