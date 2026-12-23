#include <gtest/gtest.h>
#include <string>
#include <platform.h>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "final"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "final", errs)); }


class FinalisersTest : public PassTest
{};


TEST_F(FinalisersTest, FinalCanCreatePrimitive)
{
  const char* src =
    "primitive Prim\n"
    "primitive Foo\n"
    "  fun _final() =>\n"
    "    Prim";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, FinalCannotCreateActor)
{
  const char* src =
    "actor Actor\n"
    "primitive Foo\n"
    "  fun _final() =>\n"
    "    Actor";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCannotCreateActorInBranch)
{
  const char* src =
    "actor Actor\n"
    "primitive Foo\n"
    "  fun _final() =>\n"
    "    if false then None else Actor end";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCannotCreateActorInTryBlock)
{
  const char* src =
    "actor Actor\n"
    "primitive Foo\n"
    "  fun _final() =>\n"
    "    try Actor; error end";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCannotCallBehaviour)
{
  const char* src =
    "actor Actor\n"
    "  be apply() => None\n"
    "actor Foo\n"
    "  let a: Actor = Actor\n"
    "  fun _final() =>\n"
    "    a()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCannotCallBehaviourInBranch)
{
  const char* src =
    "actor Actor\n"
    "  be apply() => None\n"
    "actor Foo\n"
    "  let a: Actor = Actor\n"
    "  fun _final() =>\n"
    "    if true then a() end";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCannotCallBehaviourInTryElseBlock)
{
  const char* src =
    "actor Actor\n"
    "  be apply() => None\n"
    "actor Foo\n"
    "  let a: Actor = Actor\n"
    "  fun _final() =>\n"
    "    try error else a() end";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCannotCallChainedBehaviour)
{
  const char* src =
    "actor Actor\n"
    "  be apply() => None\n"
    "actor Foo\n"
    "  let a: Actor = Actor\n"
    "  fun _final() =>\n"
    "    a.>apply()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCanCallMethodOnGenericClassWithConcreteTypeArgs)
{
  const char* src =
    "trait Gettable\n"
    "  fun get(): U32\n"
    "primitive Prim is Gettable\n"
    "  fun get(): U32 => 0\n"
    "class Generic[A: Gettable val]\n"
    "  let _value: A\n"
    "  new val create(value: A) =>\n"
    "    _value = value\n"
    "  fun get(): U32 =>\n"
    "    _value.get()\n"
    "class Foo\n"
    "  fun _final() =>\n"
    "    Generic[Prim](Prim).get()";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, FinalCannotCallMethodOnGenericClassThatSends)
{
  // The send_msg method sends a message via a behavior call on an actor field.
  // Even though Generic is instantiated with concrete type args (U32),
  // the finaliser pass should still detect the send inside send_msg.
  const char* src =
    "actor Ping\n"
    "  new create() => None\n"
    "  be ping() => None\n"
    "class Holder\n"
    "  let _p: Ping\n"
    "  new create(p: Ping) => _p = p\n"
    "  fun get(): Ping => _p\n"
    "class Generic[A]\n"
    "  let _h: Holder\n"
    "  new create(h: Holder) => _h = h\n"
    "  fun send_msg() =>\n"
    "    _h.get().ping()\n"
    "actor Foo\n"
    "  let _g: Generic[U32]\n"
    "  new create(p: Ping) => _g = Generic[U32](Holder(p))\n"
    "  fun _final() =>\n"
    "    _g.send_msg()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, CannotLookupFinal)
{
  const char* src =
    "class Actor\n"
    "  fun apply() =>\n"
    "    _final()\n"
    "  fun _final() =>\n"
    "    None";

  TEST_ERRORS_1(src, "can't lookup a _final function");
}

TEST_F(FinalisersTest, CannotLookupPrimitiveInit)
{
  const char* src =
    "primitive Prim\n"
    "  fun apply() =>\n"
    "    _init()\n"
    "  fun _init() =>\n"
    "    None";

  TEST_ERRORS_1(src, "can't lookup an _init function on a primitive");
}

// A primitive provides HasInit's _init as its own, so each test that uses
// this source would call P's _init, which only the runtime calls.
static const char* init_trait_src =
  "trait HasInit\n"
  "  fun _init() => None\n"
  "primitive P is HasInit\n"
  "  fun _init() => None\n";

TEST_F(FinalisersTest, CannotLookupInitThroughTrait)
{
  std::string src = std::string(init_trait_src) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: HasInit val = P\n"
    "    h._init()";

  TEST_ERRORS_1(src.c_str(),
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CannotLookupInitThroughTypeParameter)
{
  std::string src = std::string(init_trait_src) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    f[P](P)\n"
    "  fun f[T: HasInit val](t: T) =>\n"
    "    t._init()";

  TEST_ERRORS_1(src.c_str(),
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CannotPartiallyApplyInitThroughTrait)
{
  std::string src = std::string(init_trait_src) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: HasInit val = P\n"
    "    h~_init()";

  TEST_ERRORS_1(src.c_str(),
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CannotLookupInitThroughIntersection)
{
  // An intersection looks up each member without reporting errors, so the
  // error is the generic one.
  std::string src = std::string(init_trait_src) +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: (Any val & HasInit val) = P\n"
    "    h._init()";

  TEST_ERRORS_1(src.c_str(), "couldn't find '_init'");
}

TEST_F(FinalisersTest, CannotLookupValInitThroughTrait)
{
  const char* src =
    "trait HasInit\n"
    "  fun val _init() => None\n"
    "primitive P is HasInit\n"
    "  fun _init() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: HasInit val = P\n"
    "    h._init()";

  TEST_ERRORS_1(src,
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CannotLookupPartialInitThroughTrait)
{
  const char* src =
    "trait HasInit\n"
    "  fun _init() ?\n"
    "primitive P is HasInit\n"
    "  fun _init() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: HasInit val = P\n"
    "    try h._init()? end";

  TEST_ERRORS_1(src,
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CannotLookupInitFromTraitDefault)
{
  // P inherits trigger, which calls P's _init.
  const char* src =
    "trait HasInit\n"
    "  fun _init() => None\n"
    "  fun trigger() => _init()\n"
    "primitive P is HasInit\n"
    "  fun _init() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.trigger()";

  TEST_ERRORS_1(src,
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CanLookupRefInitThroughTrait)
{
  // A primitive is always val, so a ref receiver is never a primitive.
  const char* src =
    "trait T\n"
    "  fun ref _init() => None\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T ref = C\n"
    "    t._init()";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, CannotLookupInitThroughUnion)
{
  const char* src =
    "trait HasInit\n"
    "  fun _init() => None\n"
    "primitive P is HasInit\n"
    "  fun _init() => None\n"
    "class C is HasInit\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: (HasInit val | C val) = P\n"
    "    h._init()";

  TEST_ERRORS_1(src,
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CannotLookupInheritedInitThroughTrait)
{
  // P inherits HasInit's _init, so the runtime calls that body at startup.
  const char* src =
    "trait HasInit\n"
    "  fun _init() => None\n"
    "primitive P is HasInit\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: HasInit val = P\n"
    "    h._init()";

  TEST_ERRORS_1(src,
    "can't lookup an _init function that a primitive can provide");
}

TEST_F(FinalisersTest, CanLookupTraitInitWithTypeParameters)
{
  // No primitive can provide an _init that takes type parameters.
  const char* src =
    "trait T\n"
    "  fun _init[A: Any val]() => None\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = C\n"
    "    t._init[U8]()";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, CanLookupTraitInitThatTakesParameters)
{
  // No primitive can provide an _init that takes a parameter, so this one is
  // an ordinary private method.
  const char* src =
    "trait T\n"
    "  fun _init(x: U8) => None\n"
    "class C is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let t: T = C\n"
    "    t._init(1)";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, FinalCannotCallSpecializationThatSends)
{
  // See ponylang/ponyc#7002. ping[U8] runs the specialization, which sends a message.
  const char* src =
    "actor Sink\n"
    "  be got() => None\n"
    "class C\n"
    "  let _s: Sink = Sink\n"
    "  fun ping[T: Any val]() iftype T <: U8 => _s.got()\n"
    "  fun ping[T: Any val]() => None\n"
    "actor D\n"
    "  let _c: C = C\n"
    "  fun _final() => _c.ping[U8]()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCanCallSpecializationThatDoesNotSend)
{
  // ping[U8] runs the specialization, not the default that sends.
  const char* src =
    "actor Sink\n"
    "  be got() => None\n"
    "class C\n"
    "  let _s: Sink = Sink\n"
    "  fun ping[T: Any val]() iftype T <: U8 => None\n"
    "  fun ping[T: Any val]() => _s.got()\n"
    "actor D\n"
    "  let _c: C = C\n"
    "  fun _final() => _c.ping[U8]()";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, FinalCannotCallUndecidedSpecializationThatSends)
{
  // See ponylang/ponyc#7002. WithFinal[A] can run the specialization, which sends a message.
  const char* src =
    "actor Ping\n"
    "  be ping() => None\n"
    "actor WithFinal[A: Any val]\n"
    "  fun box maybe_send() => None\n"
    "  fun box maybe_send() iftype A <: U8 => Ping.ping()\n"
    "  fun _final() => maybe_send()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

// A default argument that creates an actor. `call` is the body of `_final`.

#define FINAL_DEFAULT_CREATES_ACTOR(call) \
  "actor A\n" \
  "  new create() => None\n" \
  "primitive P\n" \
  "  fun f(a: A = A): U8 => 0\n" \
  "class C\n" \
  "  fun _final() =>\n" \
  call

TEST_F(FinalisersTest, FinalCannotCreateActorInDefaultArgument)
{
  const char* src = FINAL_DEFAULT_CREATES_ACTOR("    P.f()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotCreateActorInDefaultArgumentOfPartialApplication)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/7699
  const char* src = FINAL_DEFAULT_CREATES_ACTOR(
    "    let g = P~f()\n"
    "    g()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotCreateActorInDefaultArgumentOfChainedPartialApplication)
{
  const char* src = FINAL_DEFAULT_CREATES_ACTOR(
    "    let g = P~f()\n"
    "    let h = g~apply()\n"
    "    h()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotCreateActorInPartialApplicationInDefaultArgument)
{
  // `_final` has no partial application. The default of `h` has one, and it
  // leaves out the argument whose default creates an actor.
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(a: A = A): U8 => 0\n"
    "primitive Q\n"
    "  fun h(x: U8 = (P~f())()): U8 => x\n"
    "class C\n"
    "  fun _final() =>\n"
    "    Q.h()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotCreateActorInDefaultArgumentOfPartialApplicationCallerFirst)
{
  // `C` is declared before `P`.
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "class C\n"
    "  fun _final() =>\n"
    "    let g = P~f()\n"
    "    g()\n"
    "primitive P\n"
    "  fun f(a: A = A): U8 => 0";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotCreateActorInDefaultArgumentOfPartialApplicationInTraitMethod)
{
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(a: A = A): U8 => 0\n"
    "trait T\n"
    "  fun tag m(): U8 =>\n"
    "    let g = P~f()\n"
    "    g()\n"
    "class C is T\n"
    "  fun _final() =>\n"
    "    m()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

// A default argument that calls a method that sends a message. `call` is the
// body of `_final`.

#define FINAL_DEFAULT_CALLS_METHOD_THAT_SENDS(call) \
  "actor A\n" \
  "  new create() => None\n" \
  "  be b() => None\n" \
  "primitive Q\n" \
  "  fun m(): U8 => A.b(); 0\n" \
  "primitive P\n" \
  "  fun f(a: U8 = Q.m()): U8 => a\n" \
  "class C\n" \
  "  fun _final() =>\n" \
  call

TEST_F(FinalisersTest, FinalCannotSendMessageInMethodCalledByDefaultArgument)
{
  const char* src = FINAL_DEFAULT_CALLS_METHOD_THAT_SENDS("    P.f()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotSendMessageInMethodCalledByDefaultArgumentOfPartialApplication)
{
  const char* src = FINAL_DEFAULT_CALLS_METHOD_THAT_SENDS(
    "    let g = P~f()\n"
    "    g()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

// Default arguments that neither create an actor nor send a message. `call` is
// the body of `_final`.

#define FINAL_DEFAULT_CALLS_METHOD(call) \
  "primitive Q\n" \
  "  fun m(): U8 => 0\n" \
  "primitive P\n" \
  "  fun f(a: U8 = Q.m(), b: I64 = -1): U8 => a\n" \
  "class C\n" \
  "  fun _final() =>\n" \
  call

TEST_F(FinalisersTest, FinalCanCallMethodInDefaultArgument)
{
  const char* src = FINAL_DEFAULT_CALLS_METHOD("    P.f()");

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, FinalCanCallMethodInDefaultArgumentOfPartialApplication)
{
  const char* src = FINAL_DEFAULT_CALLS_METHOD(
    "    let g = P~f()\n"
    "    g()");

  TEST_COMPILE(src);
}

// A default argument that calls a method on an interface value, so the method
// that runs is not known. `call` is the body of `_final`.

#define FINAL_DEFAULT_CALLS_INTERFACE_METHOD(call) \
  "interface val I\n" \
  "  fun m(): U8\n" \
  "primitive Z\n" \
  "  fun m(): U8 => 0\n" \
  "primitive P\n" \
  "  fun pick(): I => Z\n" \
  "  fun f(a: U8 = P.pick().m()): U8 => a\n" \
  "class C\n" \
  "  fun _final() =>\n" \
  call

TEST_F(FinalisersTest, FinalCannotCallInterfaceMethodInDefaultArgument)
{
  const char* src = FINAL_DEFAULT_CALLS_INTERFACE_METHOD("    P.f()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCannotCallInterfaceMethodInDefaultArgumentOfPartialApplication)
{
  const char* src = FINAL_DEFAULT_CALLS_INTERFACE_METHOD(
    "    let g = P~f()\n"
    "    g()");

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  FinalCanCallPartialApplicationWithArgumentWhoseDefaultCreatesActor)
{
  // The call gives the argument, so the default is not evaluated.
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "primitive P\n"
    "  fun f(a: (A | None) = A): U8 => 0\n"
    "class C\n"
    "  fun _final() =>\n"
    "    let g = P~f()\n"
    "    g(None)";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, InheritedIftypeFalseFinalSpecializationNotRejected)
{
  // See ponylang/ponyc#7836. C3 inherits T3[U16], so `A <: U8` evaluates to
  // false and is dropped before PASS_FINAL; only the safe default remains.
  const char* src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait T3[A: Any val]\n"
    "  fun _final() => None\n"
    "  fun _final() iftype A <: U8 => Sink.ping()\n"

    "class C3 is T3[U16]\n";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest,
  InheritedIftypeTrueFinalSpecializationReplacesSendingDefault)
{
  const char* good_src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait T[A: Any val]\n"
    "  fun _final() => Sink.ping()\n"
    "  fun _final() iftype A <: U8 => None\n"

    "class CGood is T[U8]\n";

  TEST_COMPILE(good_src);

  const char* bad_src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait T[A: Any val]\n"
    "  fun _final() => Sink.ping()\n"
    "  fun _final() iftype A <: U8 => None\n"

    "class CBad is T[U16]\n";

  TEST_ERRORS_1(bad_src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, InheritedIftypeTrueFinalSpecializationThatSendsRejected)
{
  const char* src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait T3[A: Any val]\n"
    "  fun _final() => None\n"
    "  fun _final() iftype A <: U8 => Sink.ping()\n"

    "class C is T3[U8]\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  InheritedIftypeOverriddenDefaultSkipsSendingBodyAndReachableLookup)
{
  // The trailing iftype guard is always true, so the sending default body is
  // unreachable even though the earlier undecided specialization keeps the
  // methodgroup.
  const char* ok_src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait TFinal[A: Any val, B: Any val]\n"
    "  fun _final() => Sink.ping()\n"
    "  fun _final() iftype B <: U16 => None\n"
    "  fun \\noalloc\\ _final() iftype A <: U8 => None\n"

    "class CFinal[B: Any val] is TFinal[U8, B]\n"

    "trait THelper[A: Any val]\n"
    "  fun helper[B: Any val](): (U8 | String) => Sink.ping(); \"s\"\n"
    "  fun helper[B: Any val](): String iftype B <: String => \"s\"\n"
    "  fun helper[B: Any val](): U8 iftype A <: Any val => 1\n"

    "primitive CHelper[X: Any val] is THelper[X]\n"

    "class CCaller[X: Any val, B: Any val]\n"
    "  fun _final() => CHelper[X].helper[B]()\n";

  TEST_COMPILE(ok_src);

  const char* bad_src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait TFinal[A: Any val, B: Any val]\n"
    "  fun _final() => Sink.ping()\n"
    "  fun _final() iftype B <: U16 => None\n"
    "  fun \\noalloc\\ _final() iftype A <: U8 => None\n"

    "class CFinalBad[B: Any val] is TFinal[U16, B]\n";

  TEST_ERRORS_1(bad_src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest,
  InheritedIftypeLiveDefaultCallerRejectedInFinaliser)
{
  const char* bad_caller_src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait THelper[A: Any val]\n"
    "  fun helper[B: Any val](): (U8 | String) => Sink.ping(); \"s\"\n"
    "  fun helper[B: Any val](): String iftype B <: String => \"s\"\n"
    "  fun helper[B: Any val](): U8 iftype A <: U8 => 1\n"

    "primitive CHelper[X: Any val] is THelper[X]\n"

    "class CCallerBad[X: Any val, B: Any val]\n"
    "  fun _final() => CHelper[X].helper[B]()\n";

  TEST_ERRORS_1(bad_caller_src, "_final cannot create actors or send messages");
}

// ponylang/ponyc#7550: a receiver with a trait and a class in its constraint
// runs the class's method, whichever is first.
TEST_F(FinalisersTest, ConstraintWithATraitAndAClass)
{
  for(const char* typeparams : {"A: (Tr val & C val)", "A: (C val & Tr val)",
    "A: Both", "A: (Tr val & Al)", "B: (Tr val & C val), A: B",
    "B: (Tr val & C val), A: (Tr val & B)"})
  {
    for(bool sends : {false, true})
    {
      TearDown();
      SetUp();

      std::string src = std::string(
        "actor Ping\n"
        "  be ping() => None\n"

        "trait Tr\n"
        "  fun m(p: Ping) => ") + (sends ? "None" : "p.ping()") + "\n"

        "class val C is Tr\n"
        "  new val create() => None\n"
        "  fun m(p: Ping) => " + (sends ? "p.ping()" : "None") + "\n"

        "type Al is C\n"
        "type Both is (Tr val & C val)\n"

        "actor Holder[" + typeparams + "]\n"
        "  let _c: A\n"
        "  let _p: Ping\n"
        "  new create(p: Ping, c: A) => _p = p; _c = c\n"
        "  fun _final() => _c.m(_p)\n";

      if(sends)
      {
        TEST_ERRORS_1(src.c_str(),
          "_final cannot create actors or send messages");
      } else {
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(FinalisersTest, SendInRepeatConditionThatNothingRuns)
{
  // S.apply makes an actor, and so does A by itself.
  for(const char* send : {"S()", "A"})
  {
    for(bool live : {false, true})
    {
      TearDown();
      SetUp();
      std::string src =
        "actor A\n"
        "primitive S\n"
        "  fun apply() => A\n"
        "class C\n"
        "  var c: Bool = true\n"
        "  fun _final() =>\n"
        "    repeat\n";
      src += live ? "      if c then continue end\n" : "";
      src += "      break\n    until\n      ";
      src += send;
      src += "\n      true\n    end";
      SCOPED_TRACE(src);

      if(live)
      {
        TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
      } else {
        TEST_COMPILE(src.c_str());
      }
    }
  }
}

TEST_F(FinalisersTest, IftypeOnThisViewpointInDefaultArgThatSendsRejected)
{
  // _final's receiver is box, so the condition holds and the first branch runs.
  // The finaliser check doesn't use the receiver's capability, so a send in
  // either branch is an error.
  for(const char* branches :
    {"(Ping.ping(); 1) else 0", "0 else (Ping.ping(); 1)"})
  {
    TearDown();
    SetUp();

    std::string src = std::string(
      "actor Ping\n"
      "  be ping() => None\n"
      "class R\n"
      "class Wrap[A]\n"
      "primitive D\n"
      "  fun f[A: Any #any](\n"
      "    x: U8 = iftype A <: Wrap[R box] #any then ") + branches + " end)\n"
      "  => None\n"
      "class H\n"
      "  fun _final() => D.f[Wrap[this->R]]()\n";

    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
  }
}

TEST_F(FinalisersTest, IftypeOnThisViewpointInProvidedMethodThatSendsRejected)
{
  const char* src =
    "actor Ping\n"
    "  be ping() => None\n"
    "class R\n"
    "class Wrap[A]\n"
    "trait T[A: Any #any]\n"
    "  fun box f() => iftype A <: Wrap[this->R] #any then Ping.ping() end\n"
    "class C is T[Wrap[R ref]]\n"
    "class H\n"
    "  fun _final() => C.f()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, IftypeOnThisViewpointThatDoesNotSendCompiles)
{
  const char* src =
    "class R\n"
    "class Wrap[A]\n"
    "primitive D\n"
    "  fun f[A: Any #any](\n"
    "    x: U8 = iftype A <: Wrap[R box] #any then 1 else 0 end)\n"
    "  => None\n"
    "class H\n"
    "  fun _final() => D.f[Wrap[this->R]]()\n";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, IftypeDecidedByTypeArgsChecksOnlyTheBranchThatRuns)
{
  const char* before =
    "actor Ping\n"
    "  be ping() => None\n"
    "class R\n"
    "class Wrap[A]\n"
    "primitive D\n"
    "  fun f[A: Any #any](\n"
    "    x: U8 =\n"
    "      iftype A <: Wrap[R ref] #any then (Ping.ping(); 1) else 0 end)\n"
    "  => None\n"
    "class H\n"
    "  fun _final() => D.f[Wrap[";

  TEST_COMPILE((std::string(before) + "R box]]()\n").c_str());
  TearDown();
  SetUp();
  TEST_ERRORS_1((std::string(before) + "R ref]]()\n").c_str(),
    "_final cannot create actors or send messages");
}
