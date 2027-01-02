#include <gtest/gtest.h>
#include <string.h>

#include <string>
#include <platform.h>

#include <codegen/genopt.h>

#include "util.h"
#include "open_ffi_args.h"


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

TEST_F(FinalisersTest, FinalCannotCallDefaultThatSendsForOwnTypeParameter)
{
  // In `P[T].ping[U16]()`, A is the caller's T. That can be a String, so the
  // guard can be false and the default can run.
  const char* src =
    "actor Sink\n"
    "primitive P[A: Any val]\n"
    "  fun ping[T: Any val]() => Sink\n"
    "  fun ping[T: Any val]() iftype A <: U16 => P[T].ping[U16]()\n"
    "class C\n"
    "  fun _final() => P[U16].ping[String]()";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCanCallSpecializationForOwnTypeParameter)
{
  // The guard is about the method's own type parameter, which is a U16 in both
  // calls.
  const char* src =
    "actor Sink\n"
    "primitive P[A: Any val]\n"
    "  fun ping[T: Any val]() iftype T <: U16 => P[T].ping[U16]()\n"
    "  fun ping[T: Any val]() => Sink\n"
    "class C\n"
    "  fun _final() => P[String].ping[U16]()";

  TEST_COMPILE(src);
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

TEST_F(FinalisersTest, FinalCannotSendIfAGuardCannotBeDecided)
{
  // The compiler can't tell whether J2 is a subtype of Target, so either method
  // and either branch can run.
  const char* types =
    "interface HasG\n"
    "  fun box g(): Any val\n"
    "interface GivesG[X: Any val]\n"
    "  fun box g(): X\n"
    "class TagG\n"
    "  fun box g(): String tag => \"\"\n"
    "interface Target\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val\n"
    "interface J2\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String)\n"
    "  fun box m[M: Any val, G: Any val](): (U8 | String) iftype M <: TagG val\n"
    "  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val\n"
    "actor Other\n"
    "  be go() => None\n";

  const char* uses[] = {
    "primitive P\n"
    "  fun f[X: Any val]() => None\n"
    "  fun f[X: Any val]() iftype X <: Target val => Other.go()\n"
    "class C\n"
    "  fun _final() => P.f[J2 val]()\n",
    "trait GT[X: Any val]\n"
    "  fun tag h() =>\n"
    "    iftype X <: Target val then Other.go() else None end\n"
    "class C is GT[J2 val]\n"
    "  fun _final() => h()\n"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(types) + use;
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
  }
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

// `_final` makes `call`, which calls `f` without its argument. The default of
// `Trait`'s f is `trait_default`, and that of the f that runs is `own_default`.
static std::string final_omitted_program(const char* trait_default,
  const char* own_default, const char* call)
{
  return std::string("actor A\n"
    "  new create() => None\n"
    "trait val Trait\n"
    "  fun f(a: (A | None) = ") + trait_default + "): U8\n"
    "primitive Own is Trait\n"
    "  fun f(a: (A | None) = " + own_default + "): U8 => 0\n"
    "trait val Body\n"
    "  fun f(a: (A | None) = " + own_default + "): U8 => 0\n"
    "primitive Inherits is Body\n"
    "primitive Call\n"
    "  fun param[X: Own val](x: X): U8 => x.f()\n"
    "  fun isect[X: (Trait val & Own val)](x: X): U8 => x.f()\n"
    "  fun partial_isect[X: (Trait val & Own val)](x: X): U8 => (x~f())()\n"
    "  fun both(): U8 => let l = Own~f(); l(None); l()\n"
    "class C\n"
    "  fun _final() => " + call + "\n";
}

static const char* const final_omitted_calls[] = {"Own.f()", "Inherits.f()",
  "Call.param[Own](Own)", "Call.isect[Own](Own)", "(Own~f())()",
  "(Inherits~f())()", "Call.partial_isect[Own](Own)", "((Own~f())~apply())()",
  // The first call finds that f itself sends nothing.
  "Call.both()", "(let l = Own~f(); l(None); l())"};

TEST_F(FinalisersTest, FinalCannotCreateActorInOmittedDefaultThatRuns)
{
  for(const char* call : final_omitted_calls)
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    std::string src = final_omitted_program("None", "A", call);
    TEST_ERRORS_1(src.c_str(),
      "_final cannot create actors or send messages");
  }
}

TEST_F(FinalisersTest, FinalCanOmitArgumentWhoseTraitDefaultCreatesActor)
{
  // The default of the trait never runs for this receiver.
  for(const char* call : final_omitted_calls)
  {
    SCOPED_TRACE(call);
    TearDown();
    SetUp();
    std::string src = final_omitted_program("A", "None", call);
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(FinalisersTest, FinalChecksTheDefaultsThatTheCallOmits)
{
  // The default of b creates an actor, and that of a doesn't.
  struct { const char* args; bool ok; } cases[] = {
    {"", false}, {"None", false}, {"where b = None", true},
    {"None, None", true}};

  for(auto& c : cases)
  {
    for(const char* callee : {"x.f", "(x~f())"})
    {
      SCOPED_TRACE(std::string(callee) + "(" + c.args + ")");
      TearDown();
      SetUp();
      std::string src =
        "actor A\n"
        "  new create() => None\n"
        "trait val Trait\n"
        "  fun f(a: (A | None) = None, b: (A | None) = None): U8\n"
        "primitive Own is Trait\n"
        "  fun f(a: (A | None) = None, b: (A | None) = A): U8 => 0\n"
        "primitive Call\n"
        "  fun isect[X: (Trait val & Own val)](x: X): U8 => " +
        std::string(callee) + "(" + c.args + ")\n"
        "class C\n"
        "  fun _final() => Call.isect[Own](Own)\n";

      if(c.ok)
      {
        TEST_COMPILE(src.c_str());
      } else {
        TEST_ERRORS_1(src.c_str(),
          "_final cannot create actors or send messages");
      }
    }
  }
}

TEST_F(FinalisersTest, FinalChecksEachArgumentThatCallsOfALambdaOmit)
{
  // The default of b creates an actor, and that of a doesn't. The check of one
  // call can't stand for the other one.
  struct { const char* calls; bool ok; } cases[] = {
    {"l(where b = None)", true}, {"l(None)", false},
    {"l(where b = None); l(None)", false},
    {"l(None); l(where b = None)", false}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.calls);
    TearDown();
    SetUp();
    std::string src =
      "actor A\n"
      "  new create() => None\n"
      "primitive Own\n"
      "  fun f(a: (A | None) = None, b: (A | None) = A): U8 => 0\n"
      "class C\n"
      "  fun _final() => let l = Own~f(); " + std::string(c.calls) + "\n";

    if(c.ok)
    {
      TEST_COMPILE(src.c_str());
    } else {
      TEST_ERRORS_1(src.c_str(),
        "_final cannot create actors or send messages");
    }
  }
}

TEST_F(FinalisersTest, FinalErrorNamesTheDefaultArgument)
{
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "primitive P[X: Any val]\n"
    "  fun f(a: (A | None) = A): U8 iftype X <: U8 => 0\n"
    "  fun f(a: (A | None) = None): U8 => 0\n"
    "class C\n"
    "  fun _final() => P[U8].f()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
  EXPECT_TRUE(has_info("a message can be sent here, or in a default argument "
    "that this call runs"));
}

TEST_F(FinalisersTest, FinalChecksOmittedDefaultWithTheTypeArguments)
{
  // The default calls a method on the type parameter.
  for(bool sends : {false, true})
  {
    SCOPED_TRACE(sends);
    TearDown();
    SetUp();
    std::string src =
      "actor A\n"
      "  new create() => None\n"
      "interface val Maker\n"
      "  new val create()\n"
      "  fun make(): (A | None)\n"
      "primitive Loud\n"
      "  fun make(): (A | None) => A\n"
      "primitive Quiet\n"
      "  fun make(): (A | None) => None\n"
      "primitive P[M: Maker, X: Any val]\n"
      "  fun f(a: (A | None) = M.make()): U8 iftype X <: U8 => 0\n"
      "  fun f(a: (A | None) = None): U8 => 0\n"
      "class C\n"
      "  fun _final() => P[" + std::string(sends ? "Loud" : "Quiet") +
      ", U8].f()\n";

    if(sends)
    {
      TEST_ERRORS_1(src.c_str(),
        "_final cannot create actors or send messages");
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}

TEST_F(FinalisersTest, FinalCanOmitArgumentWhoseUnguardedDefaultCreatesActor)
{
  // The type argument selects the method without that default argument.
  const char* src =
    "actor A\n"
    "  new create() => None\n"
    "primitive P[X: Any val]\n"
    "  fun f(a: (A | None) = None): U8 iftype X <: U8 => 0\n"
    "  fun f(a: (A | None) = A): U8 => 0\n"
    "class C\n"
    "  fun _final() => P[U8].f()\n";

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

TEST_F(FinalisersTest, SendInGuardedFinalOfTraitRejected)
{
  // C4 runs the specialization that sends, and C3 doesn't. The error is the
  // trait's.
  const char* src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait T3[A: Any val]\n"
    "  fun _final() => None\n"
    "  fun _final() iftype A <: U8 => Sink.ping()\n"

    "class C3 is T3[U16]\n"
    "class C4 is T3[U8]\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
  DO(check_error_at(0, 5, 3));
}

TEST_F(FinalisersTest, SendInUnguardedFinalOfTraitRejected)
{
  // The specialization replaces the default for CGood, but not for every
  // provider.
  const char* src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait T[A: Any val]\n"
    "  fun _final() => Sink.ping()\n"
    "  fun _final() iftype A <: U8 => None\n"

    "class CGood is T[U8]\n"
    "class CBad is T[U16]\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
  DO(check_error_at(0, 4, 3));
}

TEST_F(FinalisersTest, FinalCallsMethodWithOverriddenSendingDefault)
{
  // The last specialization is always true, so nothing runs the default, which
  // sends.
  const char* src =
    "actor Sink\n"
    "  be ping() => None\n"

    "trait THelper[A: Any val]\n"
    "  fun helper[B: Any val](): (U8 | String) => Sink.ping(); \"s\"\n"
    "  fun helper[B: Any val](): String iftype B <: String => \"s\"\n"
    "  fun helper[B: Any val](): U8 iftype A <: Any val => 1\n"

    "primitive CHelper[X: Any val] is THelper[X]\n"

    "class CCaller[X: Any val, B: Any val]\n"
    "  fun _final() => CHelper[X].helper[B]()\n";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, CallOnThisInFinalOfTraitRejected)
{
  // A provider can give g a body that sends. That doesn't depend on g's body in
  // the trait, on the providers in the program, or on whether there are any.
  for(const char* g : {"  fun tag g()\n", "  fun tag g() => None\n"})
  {
    for(const char* provider : {
      "",
      "class C is T\n  fun tag g() => None\n",
      "class C is T\n  fun tag g() => None\n  fun _final() => g()\n"})
    {
      TearDown();
      SetUp();
      std::string src = std::string("trait T\n") + g +
        "  fun _final() => g()\n" + provider;
      SCOPED_TRACE(src);
      TEST_ERRORS_1(src.c_str(),
        "_final cannot create actors or send messages");
      DO(check_error_at(0, 3, 3));
    }
  }
}

TEST_F(FinalisersTest, SendInFinalOfTraitIsReportedOnce)
{
  const char* src =
    "actor A\n"
    "trait T\n"
    "  fun _final() => A\n"
    "trait Sub is T\n"
    "class C is T\n"
    "class D is Sub\n"
    "primitive P\n"
    "  fun f(): Any => object is T end\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
  DO(check_error_at(0, 3, 3));
}

TEST_F(FinalisersTest, CallsOnConcreteTypesInFinalOfTrait)
{
  // In a provider's own _final, the methods of `this` are known.
  const char* src =
    "primitive P\n"
    "  fun p() => None\n"
    "  fun q[A: Any val]() => None\n"
    "trait T[A: Any val]\n"
    "  fun tag g() => None\n"
    "  fun _final() => P.p(); P.q[A]()\n"
    "class C is T[U8]\n"
    "class D is T[U8]\n"
    "  fun _final() => g()\n";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, OwnFinalOfProviderIsStillChecked)
{
  const char* src =
    "actor A\n"
    "trait T\n"
    "  fun tag g() => None\n"
    "  fun _final() => None\n"
    "class C is T\n"
    "  fun tag g() => A\n"
    "  fun _final() => g()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
  DO(check_error_at(0, 7, 3));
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

TEST_F(FinalisersTest, FinalCallsBehaviourOfTraitThatIsAFunction)
{
  // clean_all is checked in Cleans, where cleanup is a behaviour. In C, it runs
  // a function.
  const char* src =
    "trait tag Cleans\n"
    "  be cleanup()\n"
    "  fun tag clean_all() => cleanup()\n"

    "class C is Cleans\n"
    "  fun tag cleanup() => None\n"
    "  fun _final() => clean_all()\n"

    "primitive P is Cleans\n"
    "  fun tag cleanup() => None\n"

    "class D\n"
    "  fun _final() => P.clean_all()\n";

  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, FinalCallsBehaviourOfTraitThatIsAFunctionThatSends)
{
  const char* src =
    "actor A\n"
    "  be ping() => None\n"

    "trait tag Cleans\n"
    "  be cleanup()\n"
    "  fun tag clean_all() => cleanup()\n"

    "class C is Cleans\n"
    "  fun tag cleanup() => A\n"
    "  fun _final() => clean_all()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCallsBehaviourOfTraitThatIsABehaviour)
{
  const char* src =
    "trait tag Cleans\n"
    "  be cleanup()\n"
    "  fun tag clean_all() => cleanup()\n"

    "actor C is Cleans\n"
    "  be cleanup() => None\n"
    "  fun _final() => clean_all()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCallsBehaviourOnTrait)
{
  // Nothing says what the value is.
  const char* src =
    "trait tag Cleans\n"
    "  be cleanup()\n"

    "actor C\n"
    "  let _c: Cleans\n"
    "  new create(c: Cleans) => _c = c\n"
    "  fun _final() => _c.cleanup()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCallsConstructorOfTypeParameter)
{
  // The type argument decides whether make creates an actor.
  const char* prefix =
    "trait tag Make\n"
    "  new tag create()\n"

    "primitive Factory[A: Make]\n"
    "  fun make() => A\n"

    "class Cls is Make\n"
    "  new tag create() => None\n"

    "actor Act is Make\n"
    "  new create() => None\n";

  std::string ok = std::string(prefix) +
    "class C\n"
    "  fun _final() => Factory[Cls tag].make()\n";
  TEST_COMPILE(ok.c_str());

  TearDown();
  SetUp();
  std::string bad = std::string(prefix) +
    "class C\n"
    "  fun _final() => Factory[Act].make()\n";
  TEST_ERRORS_1(bad.c_str(), "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, FinalCallsQualifiedBehaviour)
{
  const char* prefix =
    "trait tag T\n"
    "  be cleanup[X: Any val](x: X)\n"
    "  fun tag clean_all() => cleanup[U8](1)\n"

    "actor A is T\n"
    "  new create() => None\n"
    "  new make[X: Any val](x: X) => None\n"
    "  be cleanup[X: Any val](x: X) => None\n"

    "primitive K is T\n"
    "  fun tag cleanup[X: Any val](x: X) => None\n"

    "actor C\n"
    "  let a: A = A\n"
    "  fun _final() => ";

  for(const char* body : {"a.cleanup[U8](1)", "a.>cleanup[U8](1)",
    "A.make[U8](1)", "a.clean_all()"})
  {
    TearDown();
    SetUp();
    SCOPED_TRACE(body);
    std::string src = std::string(prefix) + body + "\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
  }

  TearDown();
  SetUp();
  std::string src = std::string(prefix) + "K.clean_all()\n";
  TEST_COMPILE(src.c_str());
}

// make calls a make of F, with the type arguments in `make`.
static std::string recursion(const char* make, const char* final_body)
{
  return std::string(
    "trait tag Make\n"
    "  new tag create()\n"
    "class Cls is Make\n"
    "  new tag create() => None\n"
    "class Other is Make\n"
    "  new tag create() => None\n"
    "actor Act is Make\n"
    "  new create() => None\n"
    "class Box[A: Make] is Make\n"
    "  new tag create() => None\n"
    "primitive F[A: Make]\n"
    "  fun make(n: Bool) =>\n"
    "    A\n"
    "    if n then ") + make + " end\n"
    "class C\n"
    "  fun _final() => " + final_body + "\n";
}

TEST_F(FinalisersTest, RecursionWithOtherTypeArgumentsThatCreatesActor)
{
  std::string src = recursion("F[Act].make(false)", "F[Cls tag].make(true)");
  TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, RecursionWithOtherTypeArgumentsThatCreatesNoActor)
{
  std::string src =
    recursion("F[Other tag].make(false)", "F[Cls tag].make(true)");
  TEST_COMPILE(src.c_str());
}

TEST_F(FinalisersTest, RecursionWithGrowingTypeArguments)
{
  // Each call has larger type arguments. The check has to end, and it can't say
  // that nothing sends.
  std::string src =
    recursion("F[Box[A] tag].make(false)", "F[Cls tag].make(true)");
  TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, RecursionWithTwoGrowingTypeArguments)
{
  // There are twice as many types at each step. The iftype sends only for some
  // type arguments, so walk has to be checked with them.
  const char* src =
    "actor Act\n"
    "class Node[A, B]\n"
    "class Tree[A]\n"
    "  new create() => None\n"
    "  fun walk(n: Bool) =>\n"
    "    iftype A <: Act then Act end\n"
    "    if n then\n"
    "      Tree[Node[A, None]].walk(n)\n"
    "      Tree[Node[None, A]].walk(n)\n"
    "    end\n"
    "class C\n"
    "  fun _final() => Tree[None].walk(true)\n";
  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, RecursionWithTypeArgumentsThatGrowOnce)
{
  const char* src =
    "class Box[A]\n"
    "primitive F[A: Any #any]\n"
    "  fun make(n: Bool) =>\n"
    "    iftype A <: U8 then F[Box[U8]].make(n) else F[U8].make(n) end\n"
    "class C\n"
    "  fun _final() => F[U8].make(true)\n";
  TEST_COMPILE(src);
}

TEST_F(FinalisersTest, RecursionWithManyTypeArguments)
{
  // The calls reach each order of the type arguments, in many ways. Each has to
  // be checked only once.
  const char* prefix =
    "class T1\n"
    "class T2\n"
    "class T3\n"
    "class T4\n"
    "class T5\n"
    "actor A\n"
    "primitive F[P: Any #any, Q: Any #any, R: Any #any, S: Any #any,\n"
    "  T: Any #any]\n"
    "  fun make(n: Bool) =>\n"
    "    F[Q, P, R, S, T].make(n)\n"
    "    F[Q, R, S, T, P].make(n)\n";
  const char* suffix =
    "class C\n"
    "  fun _final() => F[T1, T2, T3, T4, T5].make(true)\n";

  std::string src = std::string(prefix) + suffix;
  TEST_COMPILE(src.c_str());

  TearDown();
  SetUp();
  src = std::string(prefix) + "    iftype T <: T3 then A end\n" + suffix;
  TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
}

static const char* const method_typeargs_prefix =
  "use @cb[None](...)\n"
  "actor A\n"
  "class Box[X: Any #any]\n"
  "trait Inherited\n"
  "  fun inherited[X: Any #any]() => iftype X <: A then A end\n"
  "primitive Maker is Inherited\n"
  "  fun make[X: Any #any]() => iftype X <: A then A end\n"
  "  fun second[X: Any #any, Y: Any #any = U8]() => make[Y]()\n"
  "  fun boxed[X: Any #any]() => make[Box[X]]()\n"
  "  fun inferred[X: Any #any](x: X) => make[X]()\n"
  "  fun register[X: Any #any]() =>\n"
  "    @cb(@{() => iftype X <: A then A end})\n"
  "  fun swap[X: Any #any, Y: Any #any](n: Bool) =>\n"
  "    if n then swap[Y, X](false) end\n"
  "    make[X]()\n"
  "  fun grow[X: Any #any](n: Bool) =>\n"
  "    if n then grow[Box[X]](n) end\n"
  "  fun grow_twice[X: Any #any](n: Bool) =>\n"
  "    if n then grow_twice[(X, None)](n); grow_twice[(None, X)](n) end\n"
  "primitive On[T: Any #any]\n"
  "  fun both[X: Any #any]() =>\n"
  "    iftype T <: A then A end\n"
  "    iftype X <: A then A end\n"
  "class Made\n"
  "  new create[X: Any #any]() => iftype X <: A then A end\n"
  "class Quiet\n"
  "  fun go() => None\n"
  "class Loud\n"
  "  fun go() => A\n"
  "class HasField\n"
  "  let go: U8 = 1\n"
  "primitive More\n"
  "  fun plain() => Maker.make[U8]()\n"
  "  fun plain_a() => Maker.make[A]()\n"
  "  fun loop1(n: Bool) => if n then loop2(false) end; Maker.make[A]()\n"
  "  fun loop2(n: Bool) => if n then loop1(false) end\n"
  "  fun defaults[X: Any #any, Y: Any #any = X]() => Maker.make[Y]()\n"
  "  fun renamed[X: Any #any, Y: Any #any]() => Maker.make[X]()\n"
  "  fun renamed[Y: Any #any, X: Any #any]() iftype X <: U8 =>\n"
  "    Maker.make[Y]()\n"
  "  fun up[X: Any #any]() =>\n"
  "    iftype X <: Box[Box[U8]] then None else up[Box[X]]() end\n"
  "  fun both[X: Any #any, Y: Any #any](x: X) =>\n"
  "    iftype (X, Y) <: (Quiet box, HasField ref) then x.go() end\n"
  "primitive BothOnType[X: Any #any, Y: Any #any]\n"
  "  fun both(x: X) =>\n"
  "    iftype (X, Y) <: (Quiet box, HasField ref) then x.go() end\n"
  "primitive OtherOnType[X: Any #any, Y: Any #any]\n"
  "  fun both(x: X) =>\n"
  "    iftype X <: A then A end\n"
  "    iftype (X, Y) <: (Quiet box, HasField ref) then x.go() end\n"
  "class C[Z: Any #any]\n"
  "  fun tag helper[Y: Any #any]() => iftype Y <: A then A end\n"
  "  fun _final() => ";

TEST_F(FinalisersTest, TypeArgumentsOfMethodThatCreateNoActor)
{
  const char* uses[] =
  {
    "Maker.make[U8]()",
    "Maker.make[U8](); Maker.make[None]()",
    "Maker.>make[U8]()",
    "Maker.second[A]()",
    "Maker.boxed[A]()",
    "Maker.inferred(U8(1))",
    "Maker.inherited[U8]()",
    "Maker.register[U8]()",
    "Maker.swap[U8, None](true)",
    "On[U8].both[None]()",
    "Made.create[U8]()",
    "More.plain()",
    "More.defaults[U8]()",
    "More.renamed[U8, U8]()",
    "helper[U8]()",
    "let f = Maker~make[U8](); f()",
    "@cb(addressof Maker.make[U8])",
    "@cb(addressof Maker.second[A])",
    // Nothing in these methods can send, whatever their type arguments are.
    "Maker.grow[U8](true)",
    "Maker.grow_twice[U8](true)",
    "More.up[Z]()",
    // The branch with the call never runs, because X isn't a Quiet.
    "More.both[U8, Z](1)",
    "More.both[Loud, Z](Loud)",
    "More.both[HasField, Z](HasField)",
    "BothOnType[HasField, Z].both(HasField)",
    "OtherOnType[HasField, Z].both(HasField)",
    // Two finalisers use one method.
    "More.plain()\nclass D\n  fun _final() => More.plain()"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(method_typeargs_prefix) + use;
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, TypeArgumentsOfMethodThatCreateActor)
{
  const char* uses[] =
  {
    "Maker.make[A]()",
    "Maker.make[U8](); Maker.make[A]()",
    "Maker.make[A](); Maker.make[U8]()",
    "Maker.second[U8, A]()",
    "Maker.inferred(A)",
    "Maker.inherited[A]()",
    "Maker.register[A]()",
    "Maker.swap[U8, A](true)",
    "On[U8].both[A]()",
    "On[A].both[U8]()",
    "Made.create[A]()",
    "More.plain_a()",
    "More.plain(); More.plain_a()",
    "More.defaults[A]()",
    "More.renamed[A, U8]()",
    "Maker.make[Z]()",
    // The type argument is the Z of the class with the _final, not U8.
    "C[U8].helper[Z]()",
    "let f = Maker~make[A](); f()",
    "@cb(addressof Maker.make[A])",
    // The second method sends only through the first one.
    "More.loop2(true)",
    "More.plain(); More.loop2(true)",
    "Maker.grow[U8](true); Maker.make[A]()"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(method_typeargs_prefix) + use;
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    TearDown();
    SetUp();
  }
}

static const char* const type_typeargs_prefix =
  "use @cb[None](...)\n"
  "actor A\n"
  "trait Tr\n"
  "  fun t() => None\n"
  "primitive P is Tr\n"
  "primitive Grow[X: Any #any]\n"
  "  fun call(n: Bool) => if n then Grow[Array[X]].call(false) end\n"
  "  fun twice(n: Bool) =>\n"
  "    if n then Grow[(X, X)].twice(n); Grow[Array[X]].twice(n) end\n"
  "  fun with_method[Y](n: Bool) =>\n"
  "    if n then Grow[Array[X]].with_method[Array[Y]](false) end\n"
  "  fun @address() => @cb(addressof Grow[Array[X]].address)\n"
  "  fun lambda() => @cb(@{() => Grow[Array[X]].lambda()})\n"
  "  fun other(n: Bool) => if n then Other[Array[X]].back(false) end\n"
  "  fun default(n: Bool, f: None = Maker.make()) =>\n"
  "    if n then Grow[Array[X]].default(false, None) end\n"
  "  fun uses_default(n: Bool) =>\n"
  "    default(false)\n"
  "    if n then Grow[Array[X]].uses_default(false) end\n"
  "  fun guarded(n: Bool) => if n then Grow[Array[X]].guarded(false) end\n"
  "  fun guarded(n: Bool) iftype X <: A => A\n"
  "  fun partial_sends(n: Bool) =>\n"
  "    @cb(Maker~bare_make())\n"
  "    if n then Grow[Array[X]].partial_sends(false) end\n"
  "  fun sends(n: Bool) => if n then Grow[Array[X]].sends(false) end; A\n"
  "  fun lambda_sends(n: Bool) =>\n"
  "    @cb(@{() => A})\n"
  "    if n then Grow[Array[X]].lambda_sends(false) end\n"
  "  fun sends_for_a(n: Bool) =>\n"
  "    iftype X <: A then A end\n"
  "    if n then Grow[Array[X]].sends_for_a(false) end\n"
  "primitive ToC[X: Any val]\n"
  "  fun apply(x: X, n: Bool) =>\n"
  "    @cb(x)\n"
  "    if n then ToC[(X, None)].apply((x, None), false) end\n"
  "primitive Maker\n"
  "  fun make() => A\n"
  "  fun @bare_make() => A\n"
  "trait Default\n"
  "  fun go() => own()\n"
  "  fun own()\n"
  "class Safe[X] is Default\n"
  "  fun own() => None\n"
  "class Sends[X] is Default\n"
  "  fun own() => A\n"
  "primitive Other[X]\n"
  "  fun back(n: Bool) => if n then Grow[Other[X]].other(false) end\n"
  // These need their type arguments, because a type that provides Tr can
  // have its own t.
  "class NeedsArg[X: Tr val]\n"
  "  let x: X\n"
  "  new create(x': X) => x = x'\n"
  "  fun calls() => x.t(); Grow[X].call(true)\n"
  "  fun grows[Y](n: Bool) => x.t(); if n then grows[Array[Y]](false) end\n"
  "primitive NeedsMethodArg\n"
  "  fun calls[X: Tr val](x: X) => x.t(); Grow[X].call(true)\n"
  // h calls m, m calls k, and k calls h. Only h creates an actor itself.
  "primitive Cycle\n"
  "  fun h[X](n: Bool) =>\n"
  "    iftype X <: A then A end\n"
  "    if n then m[X](false) end\n"
  "  fun m[X](n: Bool) => k[X](n)\n"
  "  fun k[X](n: Bool) => if n then h[X](false) end\n"
  // Here v is in two cycles, with r and with w.
  "primitive TwoCycles\n"
  "  fun r[X](n: Bool) =>\n"
  "    iftype X <: A then A end\n"
  "    if n then v[X](false) end\n"
  "  fun v[X](n: Bool) =>\n"
  "    if n then r[X](false) end\n"
  "    if n then w[X](false) end\n"
  "  fun w[X](n: Bool) => if n then v[X](false) end\n"
  // Here m also calls a method that isn't in the cycle.
  "primitive CallsOut\n"
  "  fun s() => None\n"
  "  fun h[X](n: Bool) =>\n"
  "    iftype X <: A then A end\n"
  "    if n then m[X](false) end\n"
  "  fun m[X](n: Bool) => s(); if n then h[X](false) end\n"
  "primitive GrowMethod\n"
  "  fun apply[X](n: Bool) =>\n"
  "    iftype X <: A then A end\n"
  "    if n then apply[Array[X]](n) end\n"
  "class C\n"
  "  fun _final() => ";

TEST_F(FinalisersTest, TypeArgumentsOfTypeThatCreateNoActor)
{
  const char* uses[] =
  {
    "Grow[U8].call(true)",
    // No Array is an A.
    "Grow[U8].guarded(true)",
    "Grow[U8].twice(true)",
    "Grow[U8].with_method[U8](true)",
    "@cb(addressof Grow[U8].address)",
    "Grow[U8].lambda()",
    "Grow[U8].other(true)",
    "ToC[U8].apply(1, true)",
    "Grow[U8].default(true, None)",
    "Safe[U8].go()",
    "NeedsArg[P](P).calls()",
    "NeedsArg[P](P).grows[U8](true)",
    "NeedsMethodArg.calls[P](P)",
    "Cycle.h[None](true); Cycle.m[None](true); Cycle.k[U8](true)",
    "TwoCycles.r[None](true); TwoCycles.w[None](true)",
    "CallsOut.s(); CallsOut.h[None](true); CallsOut.m[None](true)"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(type_typeargs_prefix) + use;
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, TypeArgumentsOfTypeThatCreateActor)
{
  const char* uses[] =
  {
    "Grow[U8].sends(true)",
    "Grow[U8].lambda_sends(true)",
    "Grow[U8].partial_sends(true)",
    "Grow[U8].uses_default(true)",
    "Grow[A].guarded(true)",
    // Each class has its own copy of go.
    "Safe[U8].go(); Sends[U8].go()",
    // The _final of C gets to m first, and nothing sends there.
    "Cycle.h[None](true)\nclass D\n  fun _final() => Cycle.m[A](true)",
    "Grow[A].sends_for_a(true)",
    // The type arguments never get to be A, but they keep growing.
    "Grow[U8].sends_for_a(true)",
    "NeedsArg[Tr val](P).calls()",
    // The first call gets to all three methods, and sends nothing.
    "Cycle.h[None](true); Cycle.h[A](true)",
    "Cycle.h[None](true); Cycle.m[A](true)",
    "Cycle.h[None](true); Cycle.k[A](true)",
    "Cycle.k[None](true); Cycle.m[A](true)",
    "TwoCycles.r[None](true); TwoCycles.v[A](true)",
    "TwoCycles.r[None](true); TwoCycles.w[A](true)",
    "CallsOut.s(); CallsOut.h[None](true); CallsOut.m[A](true)",
    "GrowMethod[U8](true)"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(type_typeargs_prefix) + use;
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, BareLambdaAsTypeArgumentOfArray)
{
  std::string source = open_ffi_arg_method_source;
  // init is the only method of Array whose type parameter typeparam_takes
  // accepts.
  source += "  new init[B](from: B, len: USize) => @cb(from)\n";
  source += provided_ffi_arg_method_source;
  std::string types = std::string(open_ffi_arg_types) + provided_ffi_arg_types;
  std::string builtin = builtin_with_array_methods(source, types);

  std::vector<std::string> calls = {
    // The bare lambda is a type argument of the method.
    "Array[U8].init(f, 1)"
  };

  for(const char* method : open_ffi_arg_methods)
    calls.push_back(std::string("[f].") + method + "(f)");

  // A type outside of builtin has its own copy of the trait's method, and of
  // its type parameter.
  for(const char* method : provided_ffi_arg_methods)
  {
    for(const char* user : provided_ffi_arg_user_names)
      calls.push_back(std::string("[f].via_") + method + "[" + user + "](" +
        user + ", f)");
  }

  for(const std::string& call : calls)
  {
    SCOPED_TRACE(call);
    std::string prefix = std::string(provided_ffi_arg_users) +
      "actor A\n"
      "primitive P\n"
      "  fun @sends() => A\n"
      "  fun @doesnt_send() => None\n"
      "class C\n"
      "  fun _final() =>\n";

    set_builtin(builtin.c_str());
    std::string src = prefix + "    let f = P~sends()\n    " + call + "\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    TearDown();
    SetUp();

    set_builtin(builtin.c_str());
    src = prefix + "    let f = P~doesnt_send()\n    " + call + "\n";
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, BareLambdaTypeAsTypeArgumentOfArray)
{
  // The type argument doesn't say which method C can call, so there is none to
  // check. That's also so for an FFI argument of this type.
  std::string builtin = builtin_with_array_methods(open_ffi_arg_method_source,
    open_ffi_arg_types);

  for(const char* method : open_ffi_arg_methods)
  {
    SCOPED_TRACE(method);
    set_builtin(builtin.c_str());
    std::string src = std::string(
      "actor A\n"
      "primitive P\n"
      "  fun @sends() => A\n"
      "class C\n"
      "  fun _final() =>\n"
      "    let f: @{()} = P~sends()\n"
      "    [as @{()}: f].") + method + "(f)\n";
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, OpenFFIArgInFinalOfGenericType)
{
  // The type parameter is that of the type whose _final it is, so no type
  // argument is known for it, and the compiler accepts the value.
  std::string builtin = builtin_with_array_methods("",
    "class Direct[A]\n"
    "  new create() => None\n"
    "  fun tag get(): A^ ? => error\n"
    "  fun _final() => try @cb(get()?) end\n"
    "class Calls[A]\n"
    "  new create() => None\n"
    "  fun tag get(): A^ ? => error\n"
    "  fun tag to_c(a: A) => @cb(a)\n"
    "  fun _final() => try to_c(get()?) end\n");
  set_builtin(builtin.c_str());
  DO(test_compile("class C\n", "final"));
}

TEST_F(FinalisersTest, ArgumentOfCallThatDoesntSendCreatesActor)
{
  // The first check finds out that f doesn't send. The second one still has to
  // look at the argument.
  const char* src =
    "actor A\n"
    "primitive H\n"
    "  fun f(a: A) => None\n"
    "class C\n"
    "  fun _final() => H.f(A)\n"
    "class D\n"
    "  fun _final() => H.f(A)\n"
    "class E\n"
    "  fun g() => H.f(A)\n"
    "class G\n"
    "  fun _final() => E.g()\n"
    "class I\n"
    "  fun _final() => E.g()\n";

  const char* err = "_final cannot create actors or send messages";
  const char* errs[] = {err, err, err, err, NULL};
  DO(test_expected_errors(src, "final", errs));
}

TEST_F(FinalisersTest, AddressOfBehaviourInFinal)
{
  // C can call it.
  const char* src =
    "use @cb[None](f: @{(A): None}, a: A)\n"
    "actor A\n"
    "  be go() => None\n"
    "actor C\n"
    "  let a: A = A\n"
    "  fun _final() => @cb(addressof a.go, a)\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

static const char* const addressof_in_final_prefix =
  "use @cb[None](...)\n"
  "actor A\n"
  "  be go() => None\n"
  "  fun tag quiet() => None\n"
  "trait tag T\n"
  "  fun tag go()\n"
  "actor Impl is T\n"
  "  be go() => None\n"
  "primitive Maker\n"
  "  fun none() => None\n"
  "  fun make() => A\n"
  "  fun @bare() => None\n"
  "  fun @bare_make() => A\n"
  "  fun even() => @cb(addressof Maker.odd)\n"
  "  fun odd() => @cb(addressof Maker.even)\n"
  "  fun even_make() => @cb(addressof Maker.odd_make)\n"
  "  fun odd_make() => @cb(addressof Maker.even_make); A\n"
  "  fun generic[X: Any #any = A]() iftype X <: A => A\n"
  "  fun generic[X: Any #any = A]() => None\n"
  "  fun default_arg(a: (A | None) = A) => None\n"
  "  fun register_none() => @cb(addressof Maker.none)\n"
  "class Holder[X: Any #any]\n"
  "  fun f() => iftype X <: A then A end\n"
  "  fun register_behavior(a: A) =>\n"
  "    iftype X <: A then @cb(addressof a.go, a) end\n"
  "class Helper\n"
  "  let a: A = A\n"
  "  var n: U8 = 0\n"
  "  fun send() => a.go()\n"
  "  fun fine() => None\n"
  "class Other\n"
  "  fun fine() => None\n"
  "actor Main\n"
  "  let a: A = A\n"
  "  let h: Helper = Helper\n"
  "  let t: T = Impl\n"
  "  let u: (Helper | Other) = Helper\n"
  "  let lambda: @{(): None} = @{() => None}\n"
  "  let holder_u8: Holder[U8] = Holder[U8]\n"
  "  let holder_a: Holder[A] = Holder[A]\n"
  "  new create(env: Env) => None\n"
  "  fun fine() => None\n"
  "  fun send() => a.go()\n"
  "  fun _final() => ";

TEST_F(FinalisersTest, AddressOfMethodThatCanSendInFinal)
{
  const char* sends = "a message can be sent here";
  const char* might_send = "a message might be sent here";

  struct {const char* use; const char* info;} const cases[] =
  {
    {"@cb(addressof Maker.make)", sends},
    {"@cb(addressof Maker.bare_make)", sends},
    {"@cb(addressof Maker.even_make)", sends},
    {"@cb(addressof Maker.generic[A])", sends},
    {"@cb(addressof Maker.generic)", sends},
    {"@cb(addressof (Maker~make()).apply)", sends},
    {"@cb(addressof holder_a.f, holder_a)", sends},
    {"holder_a.register_behavior(a)", sends},
    {"@cb(addressof h.send, h)", sends},
    {"@cb(addressof send, this)", sends},
    {"@cb(addressof a.go, a)", sends},
    // The receiver creates an actor.
    {"@cb(addressof A.quiet)", sends},
    // The receiver doesn't have one concrete type.
    {"@cb(addressof t.go, t)", might_send},
    {"@cb(addressof u.fine, u)", might_send},
    {"@cb(addressof lambda.apply)", might_send}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.use);
    std::string src = std::string(addressof_in_final_prefix) + c.use;
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages", c.info));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, AddressOfMethodThatCantSendInFinal)
{
  const char* uses[] =
  {
    "@cb(addressof Maker.none)",
    "@cb(addressof Maker.bare)",
    "@cb(addressof Maker.even)",
    "@cb(addressof Maker.generic[U8])",
    "@cb(addressof holder_u8.f, holder_u8)",
    "holder_u8.register_behavior(a)",
    "Maker.register_none()",
    // C passes an argument for each parameter, so the default isn't used.
    "@cb(addressof Maker.default_arg)",
    "@cb(addressof h.fine, h)",
    "@cb(addressof fine, this)",
    "@cb(addressof a.quiet, a)",
    "@cb(addressof (Maker~none()).apply)",
    // This isn't a method.
    "@cb(addressof h.n)"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(addressof_in_final_prefix) + use;
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, AddressOfMethodWithExtraDefaultArgumentInFinal)
{
  // C passes one argument to `f`. The function that C gets runs the default
  // argument of any other parameter.
  std::string src =
    "use @cb[None](...)\n"
    "actor A\n"
    "interface I\n"
    "  fun f(a: U8)\n"
    "trait T\n"
    "  fun f(a: U8)\n"
    "  fun inherited() => @cb(addressof this.f, this)\n"
    "class Sends is T\n"
    "  fun f(a: U8, b: (A | None) = A) => None\n"
    "class SendsInThird is T\n"
    "  fun f(a: U8, b: U8 = 1, c: (A | None) = A) => None\n"
    "class SendsInFirst is T\n"
    "  fun f(a: (U8 | A) = A, b: U8 = 1) => None\n"
    "class Fine is T\n"
    "  fun f(a: U8, b: (A | None) = None) => None\n"
    "interface WithTypeParam\n"
    "  fun g[Y](a: U8)\n"
    "class SendsForU8\n"
    "  fun g[Y](a: U8, b: U8 = iftype Y <: U8 then A; 1 else 1 end) => None\n"
    "primitive P\n"
    "  fun generic[X: I #read](x: X) => @cb(addressof x.f, x)\n"
    "  fun with_typearg[X: WithTypeParam #read, Y](x: X) =>\n"
    "    @cb(addressof x.g[Y], x)\n"
    "class C\n"
    "  fun _final() => ";

  for(const char* use : {
    "Sends.inherited()",
    "SendsInThird.inherited()",
    "P.generic[Sends](Sends)",
    "P.generic[SendsInThird](SendsInThird)",
    "P.with_typearg[SendsForU8, U8](SendsForU8)"})
  {
    SCOPED_TRACE(use);
    DO(test_expected_error_with_frame((src + use).c_str(), "final",
      "_final cannot create actors or send messages",
      "a message can be sent here"));
    TearDown();
    SetUp();
  }

  for(const char* use : {
    "Fine.inherited()",
    "P.generic[Fine](Fine)",
    "P.with_typearg[SendsForU8, U16](SendsForU8)",
    // C passes this argument.
    "SendsInFirst.inherited()",
    // The type of the pointer has both parameters.
    "let s = Sends; @cb(addressof s.f, s)"})
  {
    SCOPED_TRACE(use);
    DO(test_compile((src + use).c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, ReceiverOfAddressOfMethodThatDoesntSendCreatesActor)
{
  // The first check finds out that quiet doesn't send. The second one still has
  // to look at the receiver.
  const char* src =
    "use @cb[None](...)\n"
    "actor A\n"
    "  fun tag quiet() => None\n"
    "primitive Maker\n"
    "  fun register() => @cb(addressof A.quiet)\n"
    "class C\n"
    "  fun _final() => Maker.register()\n"
    "class D\n"
    "  fun _final() => Maker.register()\n";

  const char* err = "_final cannot create actors or send messages";
  const char* errs[] = {err, err, NULL};
  DO(test_expected_errors(src, "final", errs));
}

TEST_F(FinalisersTest, AddressOfInMethodThatFinalCalls)
{
  const char* src =
    "use @cb[None](...)\n"
    "actor A\n"
    "primitive Maker\n"
    "  fun make() => A\n"
    "  fun register() => @cb(addressof Maker.make)\n"
    "class C\n"
    "  fun _final() => Maker.register()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

static const char* const ffi_in_final_prefix =
  "use @cb[None](...)\n"
  "actor A\n"
  "  be go() => None\n"
  "primitive Maker\n"
  "  fun @bare_make() => A\n"
  "  fun @bare_none() => None\n"
  "  fun make() => A\n"
  "  fun register_make() => @cb(@{() => A})\n"
  "  fun register_none() => @cb(@{() => None})\n"
  "  fun register_itself() => @cb(@{() => Maker.register_itself()})\n"
  "  fun register(f: @{(): None}) => @cb(f)\n"
  "primitive OnlyFor[X: Any #any]\n"
  "  fun register() => @cb(@{() => iftype X <: A then A end})\n"
  "trait Fine\n"
  "  fun fine()\n"
  "class Helper\n"
  "  let a: A = A\n"
  "  fun send() => a.go()\n"
  "  fun fine() => None\n"
  "actor Main\n"
  "  let h: Helper = Helper\n"
  "  let maker: Maker = Maker\n"
  "  let stored: @{(): None} = @{() => None}\n"
  "  var n: U8 = 0\n"
  "  new create(env: Env) => None\n"
  "  fun _final() => ";

TEST_F(FinalisersTest, BareLambdaThatCanSendAsFFIArgumentInFinal)
{
  const char* sends = "a message can be sent here";
  const char* might_send = "a message might be sent here";

  struct {const char* use; const char* info;} const cases[] =
  {
    {"@cb(@{() => A})", sends},
    {"@cb(@{name() => A})", sends},
    {"@cb(n, @{() => A})", sends},
    {"@cb(@{(x: Helper) => x.send()}, h)", sends},
    {"@cb(Maker~bare_make())", sends},
    {"@cb(maker~bare_make())", sends},
    {"let f = @{() => A}; @cb(f)", sends},
    {"let f = @{() => A}; @cb(f~apply())", sends},
    {"let f = @{() => A}; @cb(if n == 0 then f else f end)", sends},
    {"@cb(if n == 0 then @{() => A} else @{() => A} end)", sends},
    {"@cb(if n == 0 then stored else @{() => A} end)", sends},
    {"@cb(recover @{() => A} end)", sends},
    {"Maker.register_make()", sends},
    {"OnlyFor[A].register()", sends},
    {"@cb(@{() => Maker.make()})", sends},
    {"@cb(@{() => @cb(@{() => A})})", sends},
    {"@cb(@{() => @cb(addressof Maker.make)})", sends},
    // The receiver doesn't have one concrete type.
    {"@cb(@{(x: Fine) => x.fine()}, h)", might_send}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.use);
    std::string src = std::string(ffi_in_final_prefix) + c.use;
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages", c.info));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, BareLambdaAsFFIArgumentInFinal)
{
  const char* uses[] =
  {
    "@cb(@{() => None})",
    "@cb(@{name() => None})",
    "@cb(@{_name() => None})",
    "@cb(@{(x: Helper) => x.fine()}, h)",
    "@cb(Maker~bare_none())",
    "@cb(maker~bare_none())",
    "let f = @{name() => None}; @cb(f)",
    "let f = @{name() => None}; @cb(f~name())",
    "let f = @{() => None}; @cb(if n == 0 then f else f end)",
    "Maker.register_none()",
    "Maker.register_itself()",
    "OnlyFor[U8].register()",
    "@cb(n)",
    // This isn't a bare lambda, so C can't call it.
    "@cb(Maker~make())",
    // The type doesn't say which lambda it is. An actor's _final can pass such a
    // callback to a C function that unregisters it.
    "@cb(stored)",
    "Maker.register(@{() => A})",
    "@cb(if n == 0 then stored else stored end)"
  };

  for(const char* use : uses)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(ffi_in_final_prefix) + use;
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, BareLambdaThatSendsInMethodOfTwoFinalisers)
{
  // The first check has already looked at the call when the second one starts.
  const char* src =
    "use @cb[None](...)\n"
    "actor A\n"
    "primitive Maker\n"
    "  fun register() => @cb(@{() => A})\n"
    "class C\n"
    "  fun _final() => Maker.register()\n"
    "class D\n"
    "  fun _final() => Maker.register()\n";

  const char* err = "_final cannot create actors or send messages";
  const char* errs[] = {err, err, NULL};
  DO(test_expected_errors(src, "final", errs));
}

TEST_F(FinalisersTest, FinalCannotCreateActorInASpecialization)
{
  // It takes 6 steps to find that Q is a subtype of I. The specialization with
  // the actor is the one that the program calls.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"
    "primitive P3\n"
    "interface val I[X: Any val, Y: Any val]\n"
    "  fun f(): I[Y, X]\n"
    "class val Q[A: Any val, B: Any val, C: Any val]\n"
    "  new val create() => None\n"
    "  fun f(): Q[B, C, A] => Q[B, C, A]\n"
    "actor Act\n"
    "primitive On[T: Any val, N: Any val]\n"
    "  fun pick(): None => None\n"
    "  fun pick(): None iftype T <: N => Act\n"
    "class Fin\n"
    "  fun _final() => On[Q[P1, P2, P3], I[P1, P2]].pick()\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
}

TEST_F(FinalisersTest, BareLambdaInIftypeForFFIInFinal)
{
  const char* prefix =
    "use @cb_ptr[None](p: @{()})\n"
    "use @cb_alias[None](p: Callback)\n"
    "use @cb_ptr_h[None](p: @{(Helper box)}, h: Helper box)\n"
    "type Callback is @{()}\n"
    "actor A\n"
    "  be go() => None\n"
    "class Helper\n"
    "  let a: A = A\n"
    "  fun box send() => a.go()\n"
    "primitive Pick[X: Any #any]\n"
    "  fun direct() =>\n"
    "    @cb_ptr(iftype X <: A then @{() => A} else @{() => None} end)\n"
    "  fun else_bad() =>\n"
    "    @cb_ptr(iftype X <: A then @{() => None} else @{() => A} end)\n"
    "  fun alias_param() =>\n"
    "    @cb_alias(iftype X <: A then @{() => A} else @{() => None} end)\n"
    "  fun in_seq() =>\n"
    "    @cb_ptr((let t = U8(0); iftype X <: A then @{() => A}\n"
    "      else @{() => None} end))\n"
    "  fun nested() =>\n"
    "    @cb_ptr(iftype X <: A then\n"
    "      iftype X <: A then @{() => A} else @{() => None} end\n"
    "      else @{() => None} end)\n"
    "  fun sends(h: Helper box) =>\n"
    "    @cb_ptr_h(iftype X <: A then @{(x: Helper box) => x.send()}\n"
    "      else @{(x: Helper box) => None} end, h)\n"
    "  fun if_in_branch(cond: Bool) =>\n"
    "    @cb_ptr(iftype X <: A then\n"
    "      if cond then @{() => A} else @{() => None} end\n"
    "      else @{() => None} end)\n"
    "  fun safe_then_bad_else(cond: Bool) =>\n"
    "    @cb_ptr(iftype X <: A then\n"
    "      if cond then @{() => None} else @{() => A} end\n"
    "      else @{() => None} end)\n"
    "  fun recover_wrap() =>\n"
    "    @cb_ptr(recover tag\n"
    "      iftype X <: A then @{() => A} else @{() => None} end end)\n"
    "  fun recover_jumps_else() =>\n"
    "    try\n"
    "      @cb_ptr(recover val\n"
    "        (iftype X <: A then @{() => A} else error end) end)\n"
    "    end\n"
    "  fun while_break(cond: Bool) =>\n"
    "    @cb_ptr(iftype X <: A then\n"
    "      while cond do\n"
    "        if cond then break @{() => A} end\n"
    "        @{() => None}\n"
    "      else\n"
    "        @{() => None}\n"
    "      end\n"
    "      else @{() => None} end)\n"
    "  fun nested_break_seq(cond: Bool) =>\n"
    "    @cb_ptr(iftype X <: A then\n"
    "      while cond do\n"
    "        break (if cond then break @{() => A} end; @{() => None})\n"
    "      else\n"
    "        @{() => None}\n"
    "      end\n"
    "      else @{() => None} end)\n"
    "  fun nested_break_if(cond: Bool) =>\n"
    "    @cb_ptr(iftype X <: A then\n"
    "      while cond do\n"
    "        break (if cond then break @{() => A}\n"
    "          else @{() => None} end)\n"
    "      else\n"
    "        @{() => None}\n"
    "      end\n"
    "      else @{() => None} end)\n"
    "  fun iftype_break(cond: Bool) =>\n"
    "    @cb_ptr(while cond do\n"
    "      iftype X <: A then break @{() => A}\n"
    "      else break @{() => None} end\n"
    "    else\n"
    "      @{() => None}\n"
    "    end)\n"
    "  fun jumps_then() =>\n"
    "    try\n"
    "      @cb_ptr(iftype X <: A then error\n"
    "        elseif X <: U8 then @{() => A} else @{() => None} end)\n"
    "    end\n"
    "  fun jumps_else() =>\n"
    "    try\n"
    "      @cb_ptr(iftype X <: A then @{() => A} else error end)\n"
    "    end\n"
    "  fun safe_lambda() =>\n"
    "    @cb_ptr(iftype X <: A then @{() => None} else @{() => None} end)\n"
    "actor Main\n"
    "  let h: Helper = Helper\n"
    "  new create(env: Env) => None\n"
    "  fun _final() => ";

  const char* rejected[] =
  {
    "Pick[A].direct()",
    "Pick[U8].else_bad()",
    "Pick[A].alias_param()",
    "Pick[A].in_seq()",
    "Pick[A].nested()",
    "Pick[A].sends(h)",
    "Pick[A].if_in_branch(true)",
    "Pick[A].safe_then_bad_else(true)",
    "Pick[A].recover_wrap()",
    "Pick[A].recover_jumps_else()",
    "Pick[A].while_break(true)",
    "Pick[A].nested_break_seq(true)",
    "Pick[A].nested_break_if(true)",
    "Pick[A].iftype_break(true)",
    "Pick[U8].jumps_then()",
    "Pick[A].jumps_else()"
  };

  for(const char* use : rejected)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(prefix) + use;
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message can be sent here"));
    TearDown();
    SetUp();
  }

  // Undecided conditions in a generic actor's _final.
  const char* generic_actors[] =
  {
    "use @cb_ptr[None](p: @{()})\n"
    "actor A\n"
    "actor G[X: Any #any]\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    @cb_ptr(iftype X <: U8 then @{() => A} else @{() => None} end)\n",
    "use @cb_ptr[None](p: @{()})\n"
    "actor A\n"
    "actor G[X: Any #any]\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    @cb_ptr(iftype X <: U8 then @{() => None} else @{() => A} end)\n",
    "use @cb_ptr[None](p: @{()})\n"
    "actor A\n"
    "actor G[X: Any #any]\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    try\n"
    "      @cb_ptr(iftype X <: U8 then error\n"
    "        elseif X <: I32 then @{() => A} else @{() => None} end)\n"
    "    end\n",
    "use @cb_ptr[None](p: @{()})\n"
    "actor A\n"
    "actor G[X: Any #any]\n"
    "  var p: @{()} = @{() => None}\n"
    "  let cond: Bool = false\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    @cb_ptr(iftype X <: U8 then\n"
    "      (if cond then p else @{() => A} end)\n"
    "      else @{() => None} end)\n",
    "use @cb_ptr[None](p: @{()})\n"
    "type ViewCallback[T: Any #read] is T->@{()}\n"
    "actor A\n"
    "actor G[X: Con #read]\n"
    "  let vp: ViewCallback[X] = @{() => None}\n"
    "  let cond: Bool = false\n"
    "  new create() => None\n"
    "  fun _final() =>\n"
    "    @cb_ptr(iftype X <: U8 then\n"
    "      @{() => None}\n"
    "      else (if cond then vp else @{() => A} end) end)\n"
  };

  for(const char* generic_actor : generic_actors)
  {
    SCOPED_TRACE(generic_actor);
    DO(test_expected_error_with_frame(generic_actor, "final",
      "_final cannot create actors or send messages",
      "a message can be sent here"));
    TearDown();
    SetUp();
  }

  const char* accepted[] =
  {
    "Pick[U8].direct()",
    "Pick[A].else_bad()",
    "Pick[U8].recover_jumps_else()",
    "Pick[U8].iftype_break(true)",
    "Pick[A].jumps_then()",
    "Pick[U8].jumps_else()",
    "Pick[A].safe_lambda()",
    "Pick[U8].safe_lambda()"
  };

  for(const char* use : accepted)
  {
    SCOPED_TRACE(use);
    std::string src = std::string(prefix) + use;
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, SingleConcreteTypeUnionAccepted)
{
  const char* cases[] =
  {
    // Direct capability union (issue #8785 reproducer).
    "class C\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    x.m()\n",

    // Multi-capability union.
    "class C\n"
    "  fun tag m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C iso | C ref | C val | C box | C tag) = recover val C end\n"
    "    x.m()\n",

    // Generic concrete type with identical type arguments.
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[U8] ref | Box[U8] val) = recover val Box[U8] end\n"
    "    x.m()\n",

    // Generic concrete type with alias type argument (both orders).
    "type Byte is U8\n"
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[Byte] ref | Box[U8] val) = recover val Box[U8] end\n"
    "    let y: (Box[U8] val | Box[Byte] ref) = recover val Box[U8] end\n"
    "    x.m()\n"
    "    y.m()\n",

    // Structurally identical interface type arguments (both orders).
    "interface I1\n"
    "  fun box f(): U8\n"
    "interface I2\n"
    "  fun box f(): U8\n"
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[I1 val] ref | Box[I2 val] val) =\n"
    "      recover val Box[I1 val] end\n"
    "    let y: (Box[I2 val] val | Box[I1 val] ref) =\n"
    "      recover val Box[I2 val] end\n"
    "    x.m()\n"
    "    y.m()\n",

    // Reordered union type arguments.
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[(U8 | I32)] ref | Box[(I32 | U8)] val) =\n"
    "      recover val Box[(U8 | I32)] end\n"
    "    x.m()\n",

    // Distinct co-inductively equivalent recursive type aliases (both orders).
    "type Rec1 is (None | Box[Rec1])\n"
    "type Rec2 is (None | Box[Rec2])\n"
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[Rec1] ref | Box[Rec2] val) = recover val Box[Rec1] end\n"
    "    let y: (Box[Rec2] val | Box[Rec1] ref) = recover val Box[Rec2] end\n"
    "    x.m()\n"
    "    y.m()\n",

    // Actor capability union calling a non-sending fun tag.
    "actor B\n"
    "  fun tag ok() => None\n"
    "  fun _final() =>\n"
    "    let self: (B ref | B tag) = this\n"
    "    self.ok()\n",

    // Primitive capability union.
    "primitive P\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (P val | P box) = P\n"
    "    x.m()\n",

    // Bare mutually cyclic type parameters intersected with capability union.
    "class C\n"
    "  fun tag m() => None\n"
    "actor A[X: Y, Y: X, V: (X & (C val | C tag))]\n"
    "  let v: V\n"
    "  new create(v': V) => v = v'\n"
    "  fun _final() => v.m()\n",

    // Conflicting arm in a union does not poison an enclosing intersection.
    "trait Tr\n"
    "  fun tag m()\n"
    "class C1 is Tr\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "class C3\n"
    "  fun tag m() => None\n"
    "type Bad is (C2 val & C3 val)\n"
    "actor A[X: ((Tr val | Bad) & C1 val), Y: ((Bad | Tr val) & C1 val)]\n"
    "  let x: X\n"
    "  let y: Y\n"
    "  new create(x': X, y': Y) =>\n"
    "    x = x'\n"
    "    y = y'\n"
    "  fun _final() =>\n"
    "    x.m()\n"
    "    y.m()\n",

    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "class C3\n"
    "  fun tag m() => None\n"
    "class C4\n"
    "  fun tag m() => None\n"
    "type Bad is (C3 val & C4 val)\n"
    "actor A[X: ((C1 val | C2 val | Bad) & C1 val),\n"
    "  Y: ((Bad | C1 val | C2 val) & C1 val)]\n"
    "  let x: X\n"
    "  let y: Y\n"
    "  new create(x': X, y': Y) =>\n"
    "    x = x'\n"
    "    y = y'\n"
    "  fun _final() =>\n"
    "    x.m()\n"
    "    y.m()\n",

    // Type alias unfolding to capability union.
    "class C\n"
    "  fun box m() => None\n"
    "type MaybeMutC is (C ref | C val)\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: MaybeMutC = recover val C end\n"
    "    x.m()\n",

    // Viewpoint-adapted capability union (`this->(C ref | C val)`).
    "class C\n"
    "  fun box m() => None\n"
    "class Holder\n"
    "  let c: (C ref | C val) = recover val C end\n"
    "  fun box use_c() => c.m()\n"
    "actor A\n"
    "  fun _final() => Holder.use_c()\n",

    // Generic actor type parameter constrained to capability union.
    "class C\n"
    "  fun tag m() => None\n"
    "actor A[X: (C val | C tag)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    // Intersection with capability union and trait.
    "trait T\n"
    "  fun tag m()\n"
    "class C is T\n"
    "  fun tag m() => None\n"
    "actor A[X: ((C val | C tag) & T #send)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = consume x'\n"
    "  fun _final() => x.m()\n",

    // Capability union with an intersection member.
    "trait T\n"
    "  fun tag m()\n"
    "class C is T\n"
    "  fun tag m() => None\n"
    "actor A[X: ((C val & T val) | C tag)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    // Narrowing a wider union to a single-concrete-type capability union.
    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "actor A[X: (C1 val | C1 tag | C2 val)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() =>\n"
    "    iftype X <: (C1 val | C1 tag) then\n"
    "      x.m()\n"
    "    end\n",

    // Narrowing an abstract constraint to a capability union.
    "class C\n"
    "  fun tag m() => None\n"
    "actor A[X: Any #send]\n"
    "  let x: X\n"
    "  new create(x': X) => x = consume x'\n"
    "  fun _final() =>\n"
    "    iftype X <: (C val | C tag) then\n"
    "      x.m()\n"
    "    end\n",

    // Class _final with local capability union.
    "class C\n"
    "  fun box m() => None\n"
    "class D\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    x.m()\n",

    // Inherited trait default method called on capability union.
    "trait T\n"
    "  fun box helper()\n"
    "  fun box m() => helper()\n"
    "class C is T\n"
    "  fun box helper() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    x.m()\n",

    // Bare function called on capability union.
    "class C\n"
    "  fun @m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    x.m()\n",

    // Infix operator on capability union.
    "class C\n"
    "  fun box add(other: C box): C val => recover val C end\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    let y = x + x\n",

    // Method addressof on capability union.
    "use @take[None](...)\n"
    "class C\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    @take(addressof x.m)\n",

    // iftype method specialization on generic capability union.
    "actor Ping\n"
    "  new create() => None\n"
    "class Box[T]\n"
    "  fun box m() iftype T <: U8 => None\n"
    "  fun box m() => Ping\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[U8] ref | Box[U8] val) = recover val Box[U8] end\n"
    "    x.m()\n",

    // iftype method specialization on equivalent alias union (both orders).
    "actor Ping\n"
    "  new create() => None\n"
    "type Byte is U8\n"
    "class Box[T]\n"
    "  fun box m() iftype T <: U8 => None\n"
    "  fun box m() => Ping\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[Byte] ref | Box[U8] val) = recover val Box[U8] end\n"
    "    let y: (Box[U8] val | Box[Byte] ref) = recover val Box[U8] end\n"
    "    x.m()\n"
    "    y.m()\n",

    // Growing generic recursion on capability union.
    "class Tree[T]\n"
    "  fun box walk(flag: Bool) =>\n"
    "    if flag then\n"
    "      let next: (Tree[Tree[T]] ref | Tree[Tree[T]] val) =\n"
    "        recover val Tree[Tree[T]] end\n"
    "      next.walk(false)\n"
    "    end\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let t: (Tree[None] ref | Tree[None] val) =\n"
    "      recover val Tree[None] end\n"
    "    t.walk(true)\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    DO(test_compile(src, "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, SingleConcreteTypeUnionSendingRejected)
{
  const char* cases[] =
  {
    // Method creating an actor on a capability union is rejected.
    "actor Ping\n"
    "  new create() => None\n"
    "class C\n"
    "  fun box m() => Ping\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    x.m()\n",

    // Behaviour call on capability union of actor.
    "actor B\n"
    "  be send() => None\n"
    "  fun _final() =>\n"
    "    let self: (B ref | B tag) = this\n"
    "    self.send()\n",

    // Method addressof on capability union when method creates actor.
    "use @take[None](...)\n"
    "actor Ping\n"
    "  new create() => None\n"
    "class C\n"
    "  fun box m() => Ping\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | C val) = recover val C end\n"
    "    @take(addressof x.m)\n",

    // Selected iftype specialization sends on generic capability union.
    "actor Ping\n"
    "  new create() => None\n"
    "class Box[T]\n"
    "  fun box m() iftype T <: U8 => Ping\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[U8] ref | Box[U8] val) = recover val Box[U8] end\n"
    "    x.m()\n",

    // Sending iftype specialization on equivalent alias union (both orders).
    "actor Ping\n"
    "  new create() => None\n"
    "type Byte is U8\n"
    "class Box[T]\n"
    "  fun box m() iftype T <: U8 => Ping\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[Byte] ref | Box[U8] val) = recover val Box[U8] end\n"
    "    x.m()\n",

    "actor Ping\n"
    "  new create() => None\n"
    "type Byte is U8\n"
    "class Box[T]\n"
    "  fun box m() iftype T <: U8 => Ping\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[U8] val | Box[Byte] ref) = recover val Box[U8] end\n"
    "    x.m()\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src, "final",
      "_final cannot create actors or send messages",
      "a message can be sent here"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, NonSingleConcreteTypeUnionAndConflictRejected)
{
  const char* cases[] =
  {
    // Distinct concrete classes.
    "class C1\n"
    "  fun box m() => None\n"
    "class C2\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C1 ref | C2 val) = recover val C2 end\n"
    "    x.m()\n",

    // Distinct generic type arguments.
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[U8] ref | Box[U16] val) = recover val Box[U16] end\n"
    "    x.m()\n",

    // Distinct type-argument capabilities (nominal typeargs are invariant).
    "class Inner\n"
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[Inner ref] ref | Box[Inner val] val) =\n"
    "      recover val Box[Inner val] end\n"
    "    x.m()\n",

    // Union mixing concrete class and trait.
    "trait T\n"
    "  fun box m()\n"
    "class C is T\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C ref | T val) = recover val C end\n"
    "    x.m()\n",

    // Method addressof on union of distinct concrete classes.
    "use @take[None](...)\n"
    "class C1\n"
    "  fun box m() => None\n"
    "class C2\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (C1 ref | C2 val) = recover val C2 end\n"
    "    @take(addressof x.m)\n",

    // Incompatible concrete intersection members (both orders).
    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "actor A[X: (C1 val & C2 val)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "actor A[X: (C2 val & C1 val)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    // Non-equivalent recursive type aliases in type arguments.
    "type RecA is (None | Box[RecA])\n"
    "type RecB is (U8 | Box[RecB])\n"
    "class Box[T]\n"
    "  fun box m() => None\n"
    "actor A\n"
    "  fun _final() =>\n"
    "    let x: (Box[RecA] ref | Box[RecB] val) = Box[RecA]\n"
    "    x.m()\n",

    // Bare mutually cyclic type parameters intersected only with a trait.
    "trait Tr\n"
    "  fun tag m()\n"
    "actor A[X: Y, Y: X, V: (X & Tr val)]\n"
    "  let v: V\n"
    "  new create(v': V) => v = v'\n"
    "  fun _final() => v.m()\n",

    // Incompatible concrete intersection behind a type alias (both orders).
    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "type Bad is (C1 val & C2 val)\n"
    "actor A[X: (Bad & C1 val)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "type Bad is (C1 val & C2 val)\n"
    "actor A[X: (C1 val & Bad)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    // Incompatible concrete intersection behind a type parameter (both orders).
    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "actor A[B: (C1 val & C2 val), X: (B & C1 val)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "actor A[B: (C1 val & C2 val), X: (C1 val & B)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n",

    // Unsatisfiable intersection arm intersected with another conflict.
    "class C1\n"
    "  fun tag m() => None\n"
    "class C2\n"
    "  fun tag m() => None\n"
    "class C3\n"
    "  fun tag m() => None\n"
    "type Bad is (C2 val & C3 val)\n"
    "actor A[X: ((C1 val | Bad) & Bad)]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src, "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, SingleConcreteTypeSurvivingBranchesAcceptAndReject)
{
  // Unsatisfiable union arms are dropped; when every surviving branch has the
  // same concrete type, the finaliser pass checks that type's method.
  const char* safe_cases[] =
  {
    // Intersected unions in both & and | orders.
    "class C1\n  fun tag work() => None\n"
    "class C2\n  fun tag work() => None\n"
    "class C3\n  fun tag work() => None\n"
    "actor A[X: ((C1 val | C2 val) & (C1 val | C3 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.work()\n",

    "class C1\n  fun tag work() => None\n"
    "class C2\n  fun tag work() => None\n"
    "class C3\n  fun tag work() => None\n"
    "actor A[X: ((C3 val | C1 val) & (C2 val | C1 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.work()\n",

    // Unsatisfiable intersection arm dropped (both union orders).
    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "class C3\n  fun tag m() => None\n"
    "type Bad is (C2 val & C3 val)\n"
    "actor A[X: (C1 val | Bad)]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "class C3\n  fun tag m() => None\n"
    "type Bad is (C2 val & C3 val)\n"
    "actor A[X: (Bad | C1 val)]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: ((C1 val & C2 val) | C1 val)]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: (C1 val | (C1 val & C2 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    // Capability-conflict arm dropped (C1 sends, C2 is safe).
    "actor Pinger\n  new create() => None\n"
    "class C1\n  fun tag m() => Pinger\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: ((C1 iso & C1 val) | C2 tag)]\n"
    "  let x: X\n  new create(x': X) => x = consume x'\n"
    "  fun _final() => x.m()\n",

    // Interface-refuted arm dropped: C1 lacks OtherIface.other().
    "interface tag OtherIface\n  fun tag other()\n"
    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: ((C1 val & OtherIface) | C2 val)]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    // Generic trait refutation: GenericU16 is GenericTrait[U16], not [U8].
    "trait tag GenericTrait[T: Any val]\n  fun tag m()\n"
    "class GenericU16 is GenericTrait[U16]\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: U8,\n"
    "  Y: ((GenericU16 val | C2 val) & (GenericTrait[X] | C2 val))]\n"
    "  let y: Y\n  new create(y': Y) => y = y'\n  fun _final() => y.m()\n"
  };

  for(const char* src : safe_cases)
  {
    SCOPED_TRACE(src);
    DO(test_compile(src, "final"));
    TearDown();
    SetUp();
  }

  // Same surviving concrete type whose method sends must be rejected with
  // the concrete send error (not silently allowed).
  const char* sending_cases[] =
  {
    "actor Pinger\n  new create() => None\n"
    "class C1\n  fun tag work() => Pinger\n"
    "class C2\n  fun tag work() => None\n"
    "class C3\n  fun tag work() => None\n"
    "actor A[X: ((C1 val | C2 val) & (C1 val | C3 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.work()\n",

    "actor Pinger\n  new create() => None\n"
    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => Pinger\n"
    "actor A[X: ((C1 iso & C1 val) | C2 tag)]\n"
    "  let x: X\n  new create(x': X) => x = consume x'\n"
    "  fun _final() => x.m()\n"
  };

  for(const char* src : sending_cases)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src, "final",
      "_final cannot create actors or send messages",
      "a message can be sent here"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, SingleConcreteTypeSurvivingBranchesInvalidRejected)
{
  const char* cases[] =
  {
    // Zero surviving branches never pass vacuously.
    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: (C1 val & C2 val)]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "class C3\n  fun tag m() => None\n"
    "class C4\n  fun tag m() => None\n"
    "actor A[X: ((C1 val | C2 val) & (C3 val | C4 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    // Multiple distinct concrete surviving branches.
    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[X: ((C1 val | C2 val) & (C1 val | C2 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    // Non-concrete surviving branch (Tr1 & Tr2) alongside C1.
    "trait tag Tr1\n  fun tag m() => None\n"
    "trait tag Tr2\n  fun tag m() => None\n"
    "class C1\n  fun tag m() => None\n"
    "actor A[X: ((Tr1 | C1 val) & (Tr2 | C1 val))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n"
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src, "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, SingleConcreteTypeCutoffAndOrderIndependence)
{
  // 12 distinct 2-arm unions (2^12 = 4096 > 1024) intersected with C1 must hit
  // cutoff in both & orders because single-concrete-type checks expand all
  // unions.
  std::string ifaces;
  std::string unions_fwd;
  std::string unions_rev;

  for(int i = 0; i < 12; i++)
  {
    std::string a = "K" + std::to_string(2 * i);
    std::string b = "K" + std::to_string(2 * i + 1);
    ifaces += "interface val " + a + "\ninterface val " + b + "\n";
    unions_fwd += "(" + a + " | " + b + ") & ";
  }

  for(int i = 11; i >= 0; i--)
  {
    std::string a = "K" + std::to_string(2 * i);
    std::string b = "K" + std::to_string(2 * i + 1);
    unions_rev += " & (" + b + " | " + a + ")";
  }

  const std::string cutoff_cases[] =
  {
    ifaces +
    "class C1\n  fun tag m() => None\n"
    "actor A[X: (" + unions_fwd + "C1 val)]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    ifaces +
    "class C1\n  fun tag m() => None\n"
    "actor A[X: (C1 val" + unions_rev + ")]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n"
  };

  for(const std::string& src : cutoff_cases)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Plain single unions of the same concrete type with different caps, and
  // sibling modifier scope isolation where the conflict lives strictly behind
  // shared B (so conflating X!'s and Y!'s scopes would skip B under Y! and
  // let C1 iso! (tag) & C1 tag survive alongside C2).
  const char* accepted_cases[] =
  {
    "trait tag Tr\n  fun tag m()\n"
    "class C1 is Tr\n  fun tag m() => None\n"
    "actor A[X: (Tr & (C1 val | C1 box | C1 tag))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    "trait tag Tr\n  fun tag m()\n"
    "class C1 is Tr\n  fun tag m() => None\n"
    "actor A[X: ((C1 val | C1 val) & (C1 val | C1 box | C1 tag))]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[T: Any #any, B: C1 iso, X: B, Y: (B & T),\n"
    "  Z: ((X! & Y!) | C2 val)]\n"
    "  let z: Z\n  new create(z': Z) => z = z'\n"
    "  fun _final() =>\n"
    "    iftype T <: C1 tag then\n"
    "      z.m()\n"
    "    end\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[T: Any #any, B: C1 iso, X: B, Y: (B & T),\n"
    "  Z: ((Y! & X!) | C2 val)]\n"
    "  let z: Z\n  new create(z': Z) => z = z'\n"
    "  fun _final() =>\n"
    "    iftype T <: C1 tag then\n"
    "      z.m()\n"
    "    end\n",

    // Sibling modifier scope isolation for non-plain `B!` inside `R!` vs `S!`.
    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[T: Any #any, B: C1 iso, R: (B! & T), S: B!,\n"
    "  Z: ((R! & S!) | C2 val)]\n"
    "  let z: Z\n  new create(z': Z) => z = z'\n"
    "  fun _final() =>\n"
    "    iftype T <: C1 iso then\n"
    "      z.m()\n"
    "    end\n",

    "class C1\n  fun tag m() => None\n"
    "class C2\n  fun tag m() => None\n"
    "actor A[T: Any #any, B: C1 iso, R: (B! & T), S: B!,\n"
    "  Z: ((S! & R!) | C2 val)]\n"
    "  let z: Z\n  new create(z': Z) => z = z'\n"
    "  fun _final() =>\n"
    "    iftype T <: C1 iso then\n"
    "      z.m()\n"
    "    end\n",

    // Standalone typeparam and type alias behind two `!` steps (exercises
    // saturated alias modifiers through both direct and chained constraints).
    "class C1\n  fun tag m() => None\n"
    "type S is (C1 val | C1 tag)\n"
    "actor A[Z: S, Y: Z!, X: Y!, W: X]\n"
    "  let w: W\n"
    "  new create(w': W) => w = w'\n"
    "  fun _final() => w.m()\n",

    "class C1\n  fun tag m() => None\n"
    "type S is (C1 val | C1 tag)\n"
    "actor A[Y: S!, X: Y!]\n"
    "  let x: X\n"
    "  new create(x': X) => x = x'\n"
    "  fun _final() => x.m()\n"
  };

  for(const char* src : accepted_cases)
  {
    SCOPED_TRACE(src);
    DO(test_compile(src, "final"));
    TearDown();
    SetUp();
  }

  // Single union of 20 distinct interfaces intersected with C1 val (and with a
  // 1-arm deduplicated union (C1 val | C1 val)) succeeds cleanly.
  std::string many_ifaces;
  std::string big_union = "(";

  for(int i = 0; i < 20; i++)
  {
    std::string name = "M" + std::to_string(i);
    many_ifaces += "interface val " + name + "\n  fun tag m" +
      std::to_string(i) + "()\n";

    if(i > 0)
      big_union += " | ";

    big_union += name;
  }

  big_union += ")";
  std::string c1_methods = "class C1\n  fun tag m() => None\n";

  for(int i = 0; i < 20; i++)
    c1_methods += "  fun tag m" + std::to_string(i) + "() => None\n";

  for(const std::string& constraint : {
    "(C1 val & " + big_union + ")",
    "((C1 val | C1 val) & " + big_union + ")"})
  {
    SCOPED_TRACE(constraint.substr(0, 40));
    std::string src = many_ifaces + c1_methods +
      "actor A[X: " + constraint + "]\n"
      "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n";
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }
  // Distinct anonymous concrete classes with identical method signatures and
  // identical bodies must not be merged in a union, including alongside an
  // unsatisfiable arm or inside generic/lambda type arguments.
  struct
  {
    const char* full;
    const char* tail;
  } const anon_branches[] =
  {
    {"if true then a else b end", "a else b end"},
    {"if true then b else a end", "b else a end"}
  };

  for(const auto& branch : anon_branches)
  {
    SCOPED_TRACE(branch.full);
    std::string src =
      "actor Ping\n"
      "  be ping() => None\n"
      "trait val Runner\n"
      "  fun f()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun _final() =>\n"
      "    let a = object is Runner fun f() => None end\n"
      "    let b = object is Runner fun f() => Ping.ping() end\n"
      "    let u = ";
    src += branch.full;
    src += "\n    u.f()\n";
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();

    // Including an unsatisfiable type-parameter arm `X` alongside distinct
    // identical-body anonymous classes must still keep both classes distinct.
    std::string identical_body =
      "trait val Runner\n"
      "  fun tag f()\n"
      "class C1\n  fun tag f() => None\n"
      "class C2\n  fun tag f() => None\n"
      "actor A[X: (C1 val & C2 val)]\n"
      "  let _x: X\n"
      "  new create(x': X) => _x = x'\n"
      "  fun _final() =>\n"
      "    let a = object is Runner fun tag f() => None end\n"
      "    let b = object is Runner fun tag f() => None end\n"
      "    let u = if false then _x elseif true then ";
    identical_body += branch.tail;
    identical_body += "\n    u.f()\n";
    DO(test_expected_error_with_frame(identical_body.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Same nominal `Box` with distinct identical-body anonymous classes as
  // invariant type arguments (directly or inside lambda types) must not merge.
  for(const char* kind : {"direct", "lambda"})
  {
    SCOPED_TRACE(kind);
    std::string src =
      "trait val Runner\n  fun tag f()\n"
      "class Box[T]\n  fun tag m() => None\n"
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun box wrap[T](v: T): Box[T] => Box[T]\n"
      "  fun box wrap_lam[T](v: T): Box[{(): T} val] => Box[{(): T} val]\n"
      "  fun _final() =>\n"
      "    let a = object is Runner fun tag f() => None end\n"
      "    let b = object is Runner fun tag f() => None end\n";

    if(kind[0] == 'd')
    {
      src +=
        "    let ba = wrap(a)\n"
        "    let bb = wrap(b)\n";
    } else {
      src +=
        "    let ba = wrap_lam(a)\n"
        "    let bb = wrap_lam(b)\n";
    }

    src +=
      "    let u = if true then ba else bb end\n"
      "    u.m()\n";
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Standalone memoization must not cache a branch whose refutation depended
  // on an outer type parameter (`P`'s constraint) and reuse it under `Z` where
  // `P` is not in scope. Both `(P | Z)` and `(Z | P)` must reject because `Z`
  // survives as `C1` alongside `C2`.
  for(const char* outer : {"(P | Z)", "(Z | P)"})
  {
    SCOPED_TRACE(outer);
    std::string src =
      "actor Pinger\n  new create() => None\n"
      "trait val T[X]\n"
      "class C1 is T[C2 val]\n  fun tag m() => Pinger\n"
      "class C2\n  fun tag m() => None\n"
      "actor A[P: (W | C2 val), W: (C1 val & T[P]), Z: W, Outer: ";
    src += outer;
    src +=
      "]\n"
      "  let o: Outer\n  new create(o': Outer) => o = o'\n"
      "  fun _final() => o.m()\n";
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // A dead branch hitting the modifier expansion limit must not turn the
  // result indeterminate in either `&` order: `(C3 val | (M0 & C1 val &
  // C2 val))` and `(C3 val | (C1 val & C2 val & M0))` must both accept
  // `C3 val`.
  {
    std::string deep =
      "class C1\n  fun tag m() => None\n"
      "class C2\n  fun tag m() => None\n"
      "class C3\n  fun tag m() => None\n"
      "actor A[M10: C1 val, N10: C1 val";

    for(int i = 9; i >= 0; i--)
    {
      std::string next = "(M" + std::to_string(i + 1) + "! & N" +
        std::to_string(i + 1) + "!)";
      deep += ", M" + std::to_string(i) + ": " + next;

      if(i > 0)
        deep += ", N" + std::to_string(i) + ": " + next;
    }

    for(const char* dead_order : {
      "(C3 val | (M0 & C1 val & C2 val))",
      "(C3 val | (C1 val & C2 val & M0))"})
    {
      SCOPED_TRACE(dead_order);
      std::string src = deep + ", X: " + dead_order + "]\n"
        "  let x: X\n  new create(x': X) => x = x'\n"
        "  fun _final() => x.m()\n";
      DO(test_compile(src.c_str(), "final"));
      TearDown();
      SetUp();
    }
  }

  // `B!` with `B: C1 iso` alongside `C1 tag` is satisfiable (because `!`
  // widens `iso` to `tag`), so `C1` survives alongside `C2` in both `&` orders.
  for(const char* order : {
    "((B! & C1 tag & ITag) | C2 val)",
    "((C1 tag & B! & ITag) | C2 val)"})
  {
    SCOPED_TRACE(order);
    std::string src =
      "actor Pinger\n  new create() => None\n"
      "interface tag ITag\n  fun tag m()\n"
      "class C1\n  fun tag m() => Pinger\n"
      "class C2\n  fun tag m() => None\n"
      "actor A[B: C1 iso, X: ";
    src += order;
    src +=
      "]\n"
      "  let x: X\n  new create(x': X) => x = x'\n"
      "  fun _final() => x.m()\n";
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Inside a type-parameter constraint, `(TRef ref & TBox box)` is refuted
  // under constraint capability matching, leaving only `C2 val`.
  {
    const char* src =
      "actor Pinger\n  new create() => None\n"
      "trait ref TRef\n  fun tag m()\n"
      "trait box TBox\n  fun tag m()\n"
      "class C1 is (TRef & TBox)\n  fun tag m() => Pinger\n"
      "class C2\n  fun tag m() => None\n"
      "actor A[X: ((TRef & TBox) | C2 val)]\n"
      "  let x: X\n  new create(x': X) => x = x'\n"
      "  fun _final() => x.m()\n";
    DO(test_compile(src, "final"));
    TearDown();
    SetUp();
  }

  // 12-level linear union chains (including non-branching `TK_ISECTTYPE` arms
  // and non-branching `TK_TYPEPARAMREF` arms) intersected with a trait must
  // compile without hitting cutoff.
  for(int mode = 0; mode < 2; mode++)
  {
    SCOPED_TRACE(mode);
    std::string src =
      "trait val Tr\n  fun tag m()\n"
      "interface val I0\n  fun tag m()\n"
      "class C0 is Tr\n  fun tag m() => None\n";

    for(int i = 1; i <= 12; i++)
      src += "class C" + std::to_string(i) + "\n  fun tag m() => None\n";

    src += "actor A[";

    if(mode == 1)
    {
      for(int i = 1; i <= 12; i++)
        src += "W" + std::to_string(i) + ": C" + std::to_string(i) + " val, ";
    }

    src += "P0: (C0 val | ";
    src += (mode == 0) ? "(C1 val & I0))" : "W1)";

    for(int i = 1; i <= 11; i++)
    {
      std::string leaf = (mode == 0) ?
        ("(C" + std::to_string(i + 1) + " val & I0)") :
        ("W" + std::to_string(i + 1));
      src += ", P" + std::to_string(i) + ": (P" + std::to_string(i - 1) +
        " | " + leaf + ")";
    }

    src += ", X: (Tr & P11)]\n"
      "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n";
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }

  // `&` order-independence when the same modifier `&` diamond appears at
  // different nesting depths (`(Deep & Wrap)` vs `(Wrap & Deep)` where
  // `Wrap: (Deep & Extra)` has another nested `&` sibling). Both orders must
  // produce the same cutoff error rather than depending on `&` member order.
  {
    std::string prefix =
      "class C1\n  fun tag m() => None\n"
      "actor A[A8: C1 val, B8: C1 val";

    for(int i = 7; i >= 1; i--)
    {
      std::string pair = "(A" + std::to_string(i + 1) + "! & B" +
        std::to_string(i + 1) + "!)";
      prefix += ", A" + std::to_string(i) + ": " + pair +
        ", B" + std::to_string(i) + ": " + pair;
    }

    prefix += ", Deep: (A1! & B1!), Extra: (A7 & B7), Wrap: (Deep & Extra)";

    for(const char* order : {"(Deep & Wrap)", "(Wrap & Deep)"})
    {
      SCOPED_TRACE(order);
      std::string src = prefix + ", X: " + order + "]\n"
        "  let x: X\n  new create(x': X) => x = x'\n"
        "  fun _final() => x.m()\n";
      DO(test_expected_error_with_frame(src.c_str(), "final",
        "_final cannot create actors or send messages",
        "a message might be sent here"));
      TearDown();
      SetUp();
    }

    // Duplicate `&` members in a union arm (`(Deep & Extra)` vs
    // `(Deep & Deep & Extra)`) deduplicate before modifier-limit division,
    // so both arm orders compile cleanly at the exact boundary.
    for(const char* arm_order : {
      "((Deep & Extra) | (Deep & Deep & Extra))",
      "((Deep & Deep & Extra) | (Deep & Extra))"})
    {
      SCOPED_TRACE(arm_order);
      std::string src = prefix + ", X: " + arm_order + "]\n"
        "  let x: X\n  new create(x': X) => x = x'\n"
        "  fun _final() => x.m()\n";
      DO(test_compile(src.c_str(), "final"));
      TearDown();
      SetUp();
    }
  }

  // Non-exponential linear modified `&` chain (`P_k: (P_{k-1}! & A_k)` for 9
  // levels, where each `A_k` aliases a leaf interface) must not hit the
  // modifier expansion limit even though `!` appears below each `&`.
  {
    std::string chain =
      "class C1\n  fun tag m() => None\n"
      "interface val T0\n"
      "type A0 is T0\n";
    std::string params = "P0: (C1 val & A0)";

    for(int i = 1; i <= 9; i++)
    {
      std::string is = std::to_string(i);
      chain += "interface val T" + is + "\n"
        "type A" + is + " is T" + is + "\n";
      params += ", P" + is + ": (P" + std::to_string(i - 1) + "! & A" + is +
        ")";
    }

    chain +=
      "actor A[" + params + ", X: P9]\n"
      "  let x: X\n  new create(x': X) => x = x'\n"
      "  fun _final() => x.m()\n";
    DO(test_compile(chain.c_str(), "final"));
    TearDown();
    SetUp();
  }
}

TEST_F(FinalisersTest, SingleConcreteTypeUnionDiamondMemoization)
{
  // Depth-20 diamond DAG of type aliases (2^20 paths) for both accepted and
  // rejected leaf types.
  auto build_alias_diamond = [](const char* leaf, const char* init)
  {
    std::string src =
      "class C1\n"
      "  fun tag m() => None\n"
      "class C2\n"
      "  fun tag m() => None\n"
      "type D20 is ";
    src += leaf;
    src += "\n";
    for(int i = 19; i >= 0; i--)
    {
      std::string next = "D" + std::to_string(i + 1);
      std::string a = "A" + std::to_string(i);
      std::string b = "B" + std::to_string(i);
      src += "type " + a + " is " + next + "\n";
      src += "type " + b + " is " + next + "\n";
      src += "type D" + std::to_string(i) + " is (" + a + " | " + b + ")\n";
    }
    src +=
      "actor A\n"
      "  fun _final() =>\n"
      "    let x: D0 = ";
    src += init;
    src += "\n    x.m()\n";
    return src;
  };

  std::string alias_ok = build_alias_diamond("(C1 val | C1 tag)", "C1");
  DO(test_compile(alias_ok.c_str(), "final"));
  TearDown();
  SetUp();

  std::string alias_none = build_alias_diamond("(C1 val | C2 val)", "C1");
  DO(test_expected_error_with_frame(alias_none.c_str(), "final",
    "_final cannot create actors or send messages",
    "a message might be sent here"));
  TearDown();
  SetUp();

  // Depth-25 diamond DAGs of distinct type parameters (plain `&` and pure `|`)
  // finish without exponential blowup.
  auto build_tp_diamond = [](int depth, const char* op, const char* mod,
    const char* leaf_constraint)
  {
    std::string src =
      "class C1\n"
      "  fun tag m() => None\n"
      "class C2\n"
      "  fun tag m() => None\n"
      "actor A[A" + std::to_string(depth) + ": ";
    src += leaf_constraint;
    src += ", B" + std::to_string(depth) + ": ";
    src += leaf_constraint;
    for(int i = depth - 1; i >= 0; i--)
    {
      std::string a_next = "A" + std::to_string(i + 1) + mod;
      std::string b_next = "B" + std::to_string(i + 1) + mod;
      std::string pair = "(" + a_next + op + b_next + ")";
      src += ", A" + std::to_string(i) + ": " + pair;
      if(i > 0)
        src += ", B" + std::to_string(i) + ": " + pair;
    }
    src +=
      "]\n"
      "  let x: A0\n"
      "  new create(x': A0) => x = x'\n"
      "  fun _final() => x.m()\n";
    return src;
  };

  for(const char* op : {" & ", " | "})
  {
    SCOPED_TRACE(op);
    std::string ok = build_tp_diamond(25, op, "", "(C1 val | C1 tag)");
    DO(test_compile(ok.c_str(), "final"));
    TearDown();
    SetUp();

    std::string none = build_tp_diamond(25, op, "", "(C1 val | C2 val)");
    DO(test_expected_error_with_frame(none.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Modifier-wrapped `&` diamond: depth 8 stays within the modifier budget and
  // compiles; depth 10 (2^10 = 1024 > 256) hits the modifier cutoff cleanly.
  std::string mod_ok = build_tp_diamond(8, " & ", "!", "C1 val");
  DO(test_compile(mod_ok.c_str(), "final"));
  TearDown();
  SetUp();

  std::string mod_cutoff = build_tp_diamond(10, " & ", "!", "C1 val");
  DO(test_expected_error_with_frame(mod_cutoff.c_str(), "final",
    "_final cannot create actors or send messages",
    "a message might be sent here"));
  TearDown();
  SetUp();

  // Mixed `!`/plain `&` chain `A_i: (A_{i+1}! & A_{i+1})` at depth 10
  // (2^10 = 1024 > 256) must terminate cleanly via the modifier expansion
  // limit instead of blowing up.
  {
    std::string src =
      "class C1\n  fun tag m() => None\n"
      "actor A[A10: C1 val";

    for(int i = 9; i >= 0; i--)
    {
      std::string next = "A" + std::to_string(i + 1);
      src += ", A" + std::to_string(i) + ": (" + next + "! & " + next + ")";
    }

    src +=
      "]\n"
      "  let x: A0\n  new create(x': A0) => x = x'\n"
      "  fun _final() => x.m()\n";
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Depth-25 plain `&` alias diamond compiles without exponential blowup.
  {
    std::string src =
      "class C1\n  fun tag m() => None\n"
      "type D25 is C1 val\n";

    for(int i = 24; i >= 0; i--)
    {
      std::string next = "D" + std::to_string(i + 1);
      std::string a = "A" + std::to_string(i);
      std::string b = "B" + std::to_string(i);
      src += "type " + a + " is " + next + "\n";
      src += "type " + b + " is " + next + "\n";
      src += "type D" + std::to_string(i) + " is (" + a + " & " + b + ")\n";
    }

    src +=
      "actor A[X: D0, Y: X!]\n"
      "  let x: X\n  let y: Y\n  new create(x': X, y': Y) => x = x'; y = y'\n"
      "  fun _final() => x.m(); y.m()\n";
    DO(test_compile(src.c_str(), "final"));
    TearDown();
    SetUp();
  }

  // Single-union diamond intersected with an equivalent wrapper (`A0 & A0Wrap`)
  // deduplicates and compiles in O(N), while intersecting with a distinct
  // modified view (`A0! & A0Wrap`) terminates cleanly at the branch limit.
  {
    std::string prefix =
      "class C1\n  fun tag m() => None\n"
      "actor A[A25: C1 val, B25: C1 val";

    for(int i = 24; i >= 0; i--)
    {
      std::string pair = "(A" + std::to_string(i + 1) + " | B" +
        std::to_string(i + 1) + ")";
      prefix += ", A" + std::to_string(i) + ": " + pair;

      if(i > 0)
        prefix += ", B" + std::to_string(i) + ": " + pair;
    }

    std::string plain_src = prefix + ", A0Wrap: A0, X: (A0 & A0Wrap)]\n"
      "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n";
    DO(test_compile(plain_src.c_str(), "final"));
    TearDown();
    SetUp();

    std::string mod_src = prefix + ", A0Wrap: A0, X: (A0! & A0Wrap)]\n"
      "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n";
    DO(test_expected_error_with_frame(mod_src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Standalone depth-25 `|` diamond over an indeterminate 11-union leaf caches
  // `GUARD_PROPERTY_INDETERMINATE` and terminates in O(N) without hanging.
  {
    std::string ifaces;
    std::string indet = "(";

    for(int i = 0; i < 11; i++)
    {
      std::string a = "K" + std::to_string(2 * i);
      std::string b = "K" + std::to_string(2 * i + 1);
      ifaces += "interface val " + a + "\ninterface val " + b + "\n";

      if(i > 0)
        indet += " & ";

      indet += "(" + a + " | " + b + ")";
    }

    indet += " & C1 val)";
    std::string src = ifaces + build_tp_diamond(25, " | ", "", indet.c_str());
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Mutual cyclic type parameters (`B: D, D: B`) inside a union terminate
  // cleanly and reject the call in `_final`.
  {
    const char* cyc_src =
      "interface tag HasM\n  fun tag m()\n"
      "class C1\n  fun tag m() => None\n"
      "actor A[B: D, D: B, X: (HasM & (B | C1 val))]\n"
      "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n";
    DO(test_expected_error_with_frame(cyc_src, "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Depth-20 nested `&`-inside-`|` alias diamond hits cutoff cleanly without
  // hanging.
  std::string nested_alias =
    "interface val J0\n  fun tag m()\n"
    "interface val J1\n  fun tag m()\n"
    "class C1\n  fun tag m() => None\n"
    "type D20 is C1 val\n";

  for(int i = 19; i >= 0; i--)
  {
    std::string next = "D" + std::to_string(i + 1);
    nested_alias += "type D" + std::to_string(i) + " is ((" + next +
      " & J0) | (" + next + " & J1))\n";
  }

  nested_alias +=
    "actor A[X: D0]\n"
    "  let x: X\n  new create(x': X) => x = x'\n  fun _final() => x.m()\n";
  DO(test_expected_error_with_frame(nested_alias.c_str(), "final",
    "_final cannot create actors or send messages",
    "a message might be sent here"));
  TearDown();
  SetUp();

  // An object literal with a 25-level guarded method type-parameter DAG inside
  // a compound union must canonicalize in O(N) instead of 2^24 recursion.
  {
    std::string obj =
      "trait val I\n"
      "trait val Pair[X, Y]\n"
      "trait val HasM\n  fun tag m()\n"
      "class C1\n  fun tag m() => None\n"
      "class C2\n  fun tag m() => None\n"
      "class val Target is HasM\n  fun tag m() => None\n"
      "actor A[X: (C1 val & C2 val)]\n"
      "  let _x: X\n"
      "  new create(x': X) => _x = x'\n"
      "  fun _final() =>\n"
      "    let o = object is HasM\n"
      "      fun tag m() => None\n"
      "      fun f[";

    std::string tparams;

    for(int i = 25; i >= 1; i--)
    {
      if(i < 25)
        tparams += ", ";

      tparams += "P" + std::to_string(i);
    }

    obj += tparams + "](p: P1) => None\n      fun f[" + tparams +
      "](p: P1)\n        iftype P25 <: I";

    for(int i = 24; i >= 1; i--)
    {
      std::string next = "P" + std::to_string(i + 1);
      obj += " and P" + std::to_string(i) + " <: Pair[" + next + ", " + next +
        "]";
    }

    obj +=
      "\n      => None\n"
      "    end\n"
      "    let u = if false then _x elseif true then o else Target end\n"
      "    u.m()\n";
    DO(test_expected_error_with_frame(obj.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // A 20-level 2-node-per-layer F-bounded narrowed type-parameter diamond
  // (`A_i <: (Box[A_i] & Pair[A_{i+1}, B_{i+1}])`,
  // `B_i <: (Box[B_i] & Pair[A_{i+1}, B_{i+1}])`, `A20 <: Box[A20]`,
  // `B20 <: Box[B20]`) inside a union must canonicalize in O(N) instead of
  // 2^20.
  {
    std::string tparams = "A20: Any val, B20: Any val";

    for(int i = 19; i >= 1; i--)
    {
      std::string is = std::to_string(i);
      tparams += ", A" + is + ": Any val, B" + is + ": Any val";
    }

    tparams += ", A0: Any val";

    std::string full =
      "trait val Box[X]\n"
      "trait val Pair[X, Y]\n  fun tag m()\n"
      "class C1\n  fun tag m() => None\n"
      "actor A[" + tparams + "]\n"
      "  let _a: A0\n"
      "  new create(a': A0) => _a = a'\n"
      "  fun _final() => check(_a)\n"
      "  fun box check(a: A0) => None\n"
      "  fun box check(a: A0)\n"
      "    iftype A20 <: Box[A20] and B20 <: Box[B20]";

    for(int i = 19; i >= 1; i--)
    {
      std::string is = std::to_string(i);
      std::string ns = std::to_string(i + 1);
      std::string pair = "Pair[A" + ns + ", B" + ns + "]";
      full += " and A" + is + " <: (Box[A" + is + "] & " + pair + ")"
        " and B" + is + " <: (Box[B" + is + "] & " + pair + ")";
    }

    full += " and A0 <: (Box[A0] & Pair[A1, B1])";
    full +=
      "\n  =>\n"
      "    let u = if true then a else C1 end\n"
      "    u.m()\n";
    DO(test_expected_error_with_frame(full.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // A 16-level chain of mutually recursive 2-node cycles
  // (`A_k <: Wrap[B_k, A_{k+1}]`, `B_k <: Wrap[A_k, A_{k+1}]`) must
  // canonicalize in O(N) instead of 2^15.
  {
    const int n = 16;
    std::string tparams;
    std::string lhs = "(";
    std::string rhs = "(";

    for(int k = 1; k <= n; k++)
    {
      std::string ks = std::to_string(k);
      std::string next = (k < n) ? ("A" + std::to_string(k + 1)) : "U8";

      if(k > 1)
      {
        tparams += ", ";
        lhs += ", ";
        rhs += ", ";
      }

      tparams += "A" + ks + ": Any val, B" + ks + ": Any val";
      lhs += "A" + ks + ", B" + ks;
      rhs += "Wrap[B" + ks + ", " + next + "], Wrap[A" + ks + ", " + next + "]";
    }

    lhs += ")";
    rhs += ")";
    std::string src =
      "trait val Wrap[X, Y]\n  fun tag m()\n"
      "class C1\n  fun tag m() => None\n"
      "actor A[" + tparams + "]\n"
      "  let _a: A1\n"
      "  new create(a': A1) => _a = a'\n"
      "  fun _final() =>\n"
      "    iftype " + lhs + " <: " + rhs + " then\n"
      "      let u = if true then _a else C1 end\n"
      "      u.m()\n"
      "    end\n";
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }
}

// The parts of a program that a match pattern in a _final can use.
#define PATTERN_TYPES \
  "actor A\n" \
  "  be go() => None\n" \
  "class Sends\n" \
  "  let a: A\n" \
  "  new create(a': A) => a = a'\n" \
  "  fun eq(that: Sends box): Bool => a.go(); true\n" \
  "class Creates\n" \
  "  new create() => None\n" \
  "  fun eq(that: Creates box): Bool => A; true\n" \
  "class Calls\n" \
  "  new create() => None\n" \
  "  fun eq(that: Calls box): Bool =>\n" \
  "    match Creates | Creates => true else false end\n" \
  "class CreatesByDefault\n" \
  "  new create() => None\n" \
  "  fun eq(that: CreatesByDefault box, a: A = A): Bool => true\n" \
  "class PureByDefault\n" \
  "  new create() => None\n" \
  "  fun eq(that: PureByDefault box, n: U8 = U8(1) + 2): Bool => true\n" \
  "class Pure\n" \
  "  let n: U8\n" \
  "  new create(n': U8) => n = n'\n" \
  "  fun eq(that: Pure box): Bool => n == that.n\n" \
  "interface Eq\n" \
  "  fun eq(that: Eq box): Bool\n" \
  "class Impl is Eq\n" \
  "  new create() => None\n" \
  "  fun eq(that: Eq box): Bool => true\n" \
  "primitive Make\n" \
  "  fun any(): Eq => Impl\n"

TEST_F(FinalisersTest, EqOfPatternInFinalRejected)
{
  // A match runs the eq method of a value in a pattern.
  const char* const bodies[][2] = {
    {"match Sends(_a) | Sends(_a) => None end", "can"},
    {"let s = Creates\n    match s | s => None end", "can"},
    {"match Creates | (Creates) => None end", "can"},
    {"match (U8(1), Creates) | (1, Creates) => None end", "can"},
    {"match (U8(1), (Creates, U8(2)))"
      " | (let x: U8, (Creates, 2)) => None end", "can"},
    {"match U8(1) | 1 if match Creates | Creates => true else false end"
      " => None end", "can"},
    {"match Calls | Calls => None end", "can"},
    {"match CreatesByDefault | CreatesByDefault => None end", "can"},
    {"match Make.any() | Make.any() => None end", "might"}};

  for(auto& body : bodies)
  {
    std::string src = std::string(PATTERN_TYPES
      "actor Main\n"
      "  let _a: A = A\n"
      "  new create(env: Env) => None\n"
      "  fun _final() =>\n    ") + body[0] + "\n";
    std::string info = std::string("a message ") + body[1] +
      " be sent here, in the eq method of this pattern";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    const char* errs[] = {
      "_final cannot create actors or send messages", NULL};
    DO(test_expected_errors(src.c_str(), "final", errs));

    bool found = false;

    for(errormsg_t* f = errors_get_first(opt.check.errors)->frame; f != NULL;
      f = f->frame)
      found |= strstr(f->msg, info.c_str()) != NULL;

    ASSERT_TRUE(found);
  }
}

TEST_F(FinalisersTest, EqOfTuplePatternInFinalErrorPosition)
{
  // The error is at the part of the pattern whose eq method sends.
  const char* src =
    PATTERN_TYPES
    "actor Main\n"
    "  new create(env: Env) => None\n"
    "  fun _final() =>\n"
    "    match (Pure(1), Creates, Pure(1))\n"
    "    | (Pure(1),\n"
    "       Creates,\n"
    "       Pure(1)) => None end\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");

  errormsg_t* info = errors_get_first(opt.check.errors)->frame;
  ASSERT_NE((void*)NULL, info);
  ASSERT_STREQ("       Creates,", info->source);
  ASSERT_EQ((void*)NULL, info->frame);
}

TEST_F(FinalisersTest, EqOfPatternInFinalAccepted)
{
  // These eq methods send nothing, or nothing runs them.
  const char* const bodies[] = {
    "match U8(1) | 1 => None | 2 => None end",
    "match Pure(1) | Pure(2) => None end",
    "match PureByDefault | PureByDefault => None end",
    "match (Pure(1), true) | (Pure(2), true) => None | (_, false) => None end",
    "match Creates | let c: Creates => None end",
    "match Make | Make => None end"};

  for(const char* body : bodies)
  {
    std::string src = std::string(PATTERN_TYPES
      "actor Main\n"
      "  new create(env: Env) => None\n"
      "  fun _final() =>\n    ") + body + "\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());
  }
}

TEST_F(FinalisersTest, FinalCallsGenericMethodWithLiveSendingBranchRejected)
{
  const char* src =
    "interface Pinger\n"
    "  fun ping()\n"
    "class Quiet is Pinger\n"
    "  fun ping() => None\n"
    "class G[A: Any val]\n"
    "  new create() => None\n"
    "  fun g(p: Pinger box) =>\n"
    "    iftype A <: String then p.ping() end\n"
    "actor C\n"
    "  let _p: Quiet = Quiet\n"
    "  new create() => None\n"
    "  fun _final() => G[String].g(_p)\n";

  TEST_ERRORS_1(src, "_final cannot create actors or send messages");
  DO(check_error_at(0, 12, 3));
}

TEST_F(FinalisersTest, FinalProvidedMethodWithDeadSendingBranchAccepted)
{
  const char* src =
    "actor A\n"
    "  be ping() => None\n"
    "trait T[X: Any val]\n"
    "  fun pinger(): A\n"
    "  fun g() =>\n"
    "    iftype X <: String then pinger().ping() end\n"
    "actor C is T[U8]\n"
    "  let _p: A\n"
    "  new create(p: A) => _p = p\n"
    "  fun pinger(): A => _p\n"
    "  fun _final() => g()\n"
    "actor Main\n"
    "  new create(env: Env) => C(A)\n";

  DO(test_compile(src, "ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(FinalisersTest, FinalInheritedIftypeBranchCannotRunAccepted)
{
  const char* src =
    "interface val Showable\n"
    "  fun show(): String\n"
    "primitive P\n"
    "class Show[X: Showable val]\n"
    "  new create() => None\n"
    "  fun size(): USize => 0\n"
    "trait Foo[A: Any val]\n"
    "  fun _final() =>\n"
    "    iftype A <: Showable val then\n"
    "      Show[A].size()\n"
    "    end\n"
    "class C is Foo[P]\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => C\n";

  DO(test_compile(src, "ir"));
  ASSERT_TRUE(pony_specific_opt(compile));
}


TEST_F(FinalisersTest, FinaliserSendingRejected)
{
  struct Case
  {
    const char* name;
    const char* src;
    size_t err_line;
    const char* frame_msg;
    size_t frame_line;
    size_t frame_pos;
  } const cases[] = {
    {"fun_tag_implemented_as_behaviour",
      "trait T\n"
      "  fun tag ping()\n"
      "  fun tag go() => ping()\n"
      "actor B is T\n"
      "  be ping() => None\n"
      "  fun _final() => go()\n"
      "actor Main\n"
      "  new create(env: Env) => B\n",
      6, "a message can be sent here", 6, 21},
    {"overridable_method_reported_once_in_trait",
      "actor Pinger\n"
      "  be ping() => None\n"
      "trait Foo\n"
      "  fun tag g() => Pinger\n"
      "  fun _final() => g()\n"
      "class C1 is Foo\n"
      "  new create() => None\n"
      "  fun tag g() => None\n"
      "class C2 is Foo\n"
      "  new create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C1; C2\n",
      5, "a message might be sent here", 5, 20},
    {"let_bound_to_this",
      "trait T\n"
      "  fun tag g(): U32 => 1\n"
      "  fun _final() =>\n"
      "    let me = this\n"
      "    me.g()\n"
      "class C is T\n"
      "actor Main\n"
      "  new create(env: Env) => C\n",
      3, "a message might be sent here", 5, 9},
    {"var_bound_to_this",
      "trait T\n"
      "  fun tag g(): U32 => 1\n"
      "  fun _final() =>\n"
      "    var me = this\n"
      "    me.g()\n"
      "class C is T\n"
      "actor Main\n"
      "  new create(env: Env) => C\n",
      3, "a message might be sent here", 5, 9},
    {"growing_type_arguments_in_one_call",
      "actor Act\n"
      "class Node[A, B]\n"
      "class Tree[A]\n"
      "  new create() => None\n"
      "  fun walk(n: Bool) =>\n"
      "    iftype A <: Act then Act end\n"
      "    if n then\n"
      "      Tree[Node[A, None]].walk(n)\n"
      "      Tree[Node[None, A]].walk(n)\n"
      "    end\n"
      "primitive H\n"
      "  fun quiet() => None\n"
      "class C\n"
      "  new create() => None\n"
      "  fun _final() =>\n"
      "    Tree[None].walk(true)\n"
      "    H.quiet()\n"
      "actor Main\n"
      "  new create(env: Env) => None\n",
      15, "a message might be sent here", 16, 20},
    {"sending_in_live_iftype_branch",
      "trait Foo[A: Any val]\n"
      "  fun tag ping()\n"
      "  fun _final() =>\n"
      "    iftype A <: U8 then\n"
      "      ping()\n"
      "    end\n"
      "actor C is Foo[U8]\n"
      "  be ping() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C\n",
      3, "a message might be sent here", 5, 11},
    {"sending_in_try_body_of_provided_method",
      "actor A\n"
      "  be ping() => None\n"
      "trait T\n"
      "  fun g(): U8 ?\n"
      "  fun f(a: A) =>\n"
      "    try\n"
      "      this.g()?\n"
      "      a.ping()\n"
      "    end\n"
      "actor C is T\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun g(): U8 => 1\n"
      "  fun _final() => f(_a)\n"
      "actor Main\n"
      "  new create(env: Env) => C(A)\n",
      14, "a message can be sent here", 14, 20},
    {"sending_in_try_else_of_provided_method",
      "actor A\n"
      "  be ping() => None\n"
      "trait T\n"
      "  fun g(): U8 ?\n"
      "  fun f(a: A) =>\n"
      "    try\n"
      "      this.g()?\n"
      "    else\n"
      "      a.ping()\n"
      "    end\n"
      "actor C is T\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun g(): U8 => 1\n"
      "  fun _final() => f(_a)\n"
      "actor Main\n"
      "  new create(env: Env) => C(A)\n",
      15, "a message can be sent here", 15, 20},
    {"sending_in_try_then_of_provided_method",
      "actor A\n"
      "  be ping() => None\n"
      "trait T\n"
      "  fun g(): U8 ?\n"
      "  fun f(a: A) =>\n"
      "    try\n"
      "      this.g()?\n"
      "    else\n"
      "      None\n"
      "    then\n"
      "      a.ping()\n"
      "    end\n"
      "actor C is T\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun g(): U8 => 1\n"
      "  fun _final() => f(_a)\n"
      "actor Main\n"
      "  new create(env: Env) => C(A)\n",
      17, "a message can be sent here", 17, 20},
    {"sending_through_provided_method",
      "actor A\n"
      "  be ping() => None\n"
      "trait T\n"
      "  fun g(a: A) => a.ping()\n"
      "actor D is T\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun _final() => g(_a)\n"
      "actor Main\n"
      "  new create(env: Env) => D(A)\n",
      8, "a message can be sent here", 8, 20},
    {"sends_in_argument_of_call_that_does_not_send",
      "actor A\n"
      "primitive H\n"
      "  fun f(a: A) => None\n"
      "class C\n"
      "  new create() => None\n"
      "  fun _final() => H.f(A)\n"
      "actor Main\n"
      "  new create(env: Env) => C\n",
      6, "a message can be sent here", 6, 23}
  };

  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    TEST_ERRORS_1(c.src, "_final cannot create actors or send messages");
    DO(check_error_line(0, c.err_line));
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0, c.frame_msg, c.frame_line, c.frame_pos));
  }
}

TEST_F(FinalisersTest, TraitFinaliserCallsOnThisWithTwoSendSites)
{
  {
    SCOPED_TRACE("dead_iftype_branch_in_trait_finaliser");
    const char* src =
      "interface val Showable\n"
      "  fun show(): String\n"
      "primitive P\n"
      "trait Foo[A: Any val]\n"
      "  fun tag mk(): A\n"
      "  fun _final() =>\n"
      "    iftype A <: Showable val then\n"
      "      let s: String = mk().show()\n"
      "    end\n"
      "class C is Foo[P]\n"
      "  new create() => None\n"
      "  fun tag mk(): P => P\n"
      "actor Main\n"
      "  new create(env: Env) => C\n";

    TEST_ERRORS_1(src, "_final cannot create actors or send messages");
    DO(check_error_line(0, 6));
    DO(check_info_count(0, 2));
    DO(check_nth_info(0, 0, "a message might be sent here", 8, 25));
    DO(check_nth_info(0, 1, "a message might be sent here", 8, 32));
  }

  {
    SCOPED_TRACE("let_bound_to_chain_with_type_arguments");
    TearDown();
    SetUp();
    const char* src =
      "actor Pinger\n"
      "  be ping() => None\n"
      "trait Foo\n"
      "  fun tag g() => Pinger\n"
      "  fun tag q[X]() => None\n"
      "  fun _final() =>\n"
      "    let me = this.>q[U8]()\n"
      "    me.g()\n"
      "class C is Foo\n"
      "  new create() => None\n"
      "  fun tag g() => None\n"
      "actor Main\n"
      "  new create(env: Env) => C\n";

    TEST_ERRORS_1(src, "_final cannot create actors or send messages");
    DO(check_error_line(0, 6));
    DO(check_info_count(0, 2));
    DO(check_nth_info(0, 0, "a message might be sent here", 7, 25));
    DO(check_nth_info(0, 1, "a message might be sent here", 8, 9));
  }
}


TEST_F(FinalisersTest, LongCheckOfMethodTypeArgumentRulesOutSpecialization)
{
  // K0 isn't a J0: J19 needs a `c`, and no class has one. It takes a long check
  // to show that.
  std::string src = ring_of_types(20);

  src +=
    "  fun c(): None\n"
    "actor Pinger\n"
    "  new create() => None\n"
    "class H\n"
    "  new create() => None\n"
    "  fun f[M: Any #any]() => None\n"
    "  fun f[M: Any #any]() iftype M <: J0 ref => Pinger\n"
    "class C\n"
    "  new create() => None\n"
    "  fun _final() => H.f[K0 ref]()\n"
    "actor Main\n"
    "  new create(env: Env) => C\n";

  TEST_COMPILE(src.c_str());
}

TEST_F(FinalisersTest, IndeterminateGuardInCalledMethodRejected)
{
  // Even when neither the specialization nor the default method sends a
  // message, an indeterminate guard must prevent _final from accepting the
  // call.
  const char* src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "class H\n"
    "  new create() => None\n"
    "  fun m[T: Any val]() iftype T <: LoopI val => None\n"
    "  fun m[T: Any val]() => None\n"
    "class C\n"
    "  new create() => None\n"
    "  fun _final() => H.m[GrowBare[P1] val]()\n"
    "actor Main\n"
    "  new create(env: Env) => C\n";

  DO(test_expected_error_with_frame(src, "final",
    "_final cannot create actors or send messages",
    "a message might be sent here"));

  // A non-excluded declaration after an indeterminate guard is still inspected
  // and reports its definite send.
  TearDown();
  SetUp();

  const char* sends_src =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "actor Pinger\n"
    "  new create() => None\n"
    "class H\n"
    "  new create() => None\n"
    "  fun m[T: Any val]() iftype T <: LoopI val => None\n"
    "  fun m[T: Any val]() => Pinger\n"
    "class C\n"
    "  new create() => None\n"
    "  fun _final() => H.m[GrowBare[P1] val]()\n"
    "actor Main\n"
    "  new create(env: Env) => C\n";

  DO(test_expected_error_with_frame(sends_src, "final",
    "_final cannot create actors or send messages",
    "a message can be sent here"));
}

TEST_F(FinalisersTest, IftypeWithThisViewpointAndConstrainedTypeParam)
{
  const char* accepted[] =
  {
    // Wrap[this->R] is never U8, in a default argument or method body.
    "class R\n"
    "class Wrap[A]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any #any](\n"
    "    x: U8 = iftype A <: U8 then (Ping.ping(); 1) else 0 end)\n"
    "  => None\n"
    "class H\n"
    "  fun _final() => D.f[Wrap[this->R]]()\n",

    "class R\n"
    "class Wrap[A]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype A <: U8 then Ping.ping() else None end\n"
    "class H\n"
    "  fun _final() => D.f[Wrap[this->R]]()\n",

    // this->R ref satisfies R #read for all {ref, val, box}.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype A <: R #read then None else Ping.ping() end\n"
    "class H\n"
    "  fun _final() => D.f[this->R ref]()\n",

    // Constrained type parameter X: U16 refutes X <: U8 in callee and _final.
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun f[T: Any val](p: Ping) =>\n"
    "    iftype T <: U8 then p.ping() else None end\n"
    "actor HasFinal[X: U16]\n"
    "  let _p: Ping\n"
    "  new create(p: Ping) => _p = p\n"
    "  fun _final() => Helper.f[X](_p)\n",

    "actor Ping\n"
    "  be ping() => None\n"
    "actor HasFinal[X: U16]\n"
    "  let _p: Ping\n"
    "  new create(p: Ping) => _p = p\n"
    "  fun _final() =>\n"
    "    iftype X <: U8 then _p.ping() else None end\n",

    // Provided trait methods with constrained type parameter in iftype (false
    // and true branches).
    "actor Ping\n"
    "  be ping() => None\n"
    "trait Tr[A: Any val]\n"
    "  fun f(p: Ping) =>\n"
    "    iftype A <: U8 then p.ping() else None end\n"
    "actor HasFinal[X: U16] is Tr[X]\n"
    "  let _p: Ping\n"
    "  new create(p: Ping) => _p = p\n"
    "  fun _final() => f(_p)\n",

    "actor Ping\n"
    "  be ping() => None\n"
    "trait Tr[A: Any val]\n"
    "  fun f(p: Ping) =>\n"
    "    iftype A <: U8 then None else p.ping() end\n"
    "actor HasFinal[X: U8] is Tr[X]\n"
    "  let _p: Ping\n"
    "  new create(p: Ping) => _p = p\n"
    "  fun _final() => f(_p)\n",

    // Unsubstituted check of generic callee with safe branches passes.
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "primitive Helper\n"
    "  fun m[T: Any val]() =>\n"
    "    iftype T <: LoopI val then None else None end\n"
    "class H\n"
    "  fun _final() => Helper.m[GrowBare[P1] val]()\n",

    // Constrained `this->` bare-lambda FFI arg skips sending else branch.
    "use @cb[None](...)\n"
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any #any]() =>\n"
    "    @cb(iftype A <: R #read then @{() => None}\n"
    "      else @{() => Ping.ping()} end)\n"
    "class H\n"
    "  fun _final() => D.f[this->R ref]()\n",

    // Bare-lambda FFI arg with false iftype skips sending then branch.
    "use @cb[None](...)\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any val]() =>\n"
    "    @cb(iftype A <: U8 then @{() => Ping.ping()}\n"
    "      else @{() => None} end)\n"
    "class H\n"
    "  fun _final() => D.f[U16]()\n",

    // Same-frame `this->` arguments still correlate.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee\n"
    "  fun box f[A: Any #any, B: Any #any]() =>\n"
    "    iftype A <: B then None else Ping.ping() end\n"
    "    iftype (A, B) <: (R val, R ref) then Ping.ping() else None end\n"
    "class H\n"
    "  fun _final() => Callee.f[this->R ref, this->R ref]()\n",

    // Same-frame `this->` on generic receiver and method typearg correlate.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee[A: Any #any]\n"
    "  fun box f[B: Any #any]() =>\n"
    "    iftype A <: B then None else Ping.ping() end\n"
    "class H\n"
    "  fun _final() => Callee[this->R ref].f[this->R ref]()\n",

    // Unsubstituted-safe callee (single method and method group) passes even
    // when a receiver or call typearg is a `this->`-narrowed type parameter.
    "class R\n"
    "class Wrap[X]\n"
    "class Safe[A: Any #any]\n"
    "  fun box noop() => None\n"
    "primitive SafeSpec\n"
    "  fun run[T: Any #any]() => None\n"
    "  fun run[T: Any #any]() iftype T <: Wrap[R val] ref => None\n"
    "class H[X: Any #any]\n"
    "  fun _final() =>\n"
    "    iftype X <: Wrap[this->R ref] ref then\n"
    "      Safe[X].noop()\n"
    "      SafeSpec.run[X]()\n"
    "    end\n",

    // Recursive `this->` rotation canonicalizes and terminates.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Rec\n"
    "  fun box rec[A: Any #any, B: Any #any](n: Bool) =>\n"
    "    iftype A <: U8 then Ping.ping() else None end\n"
    "    if n then rec[B, this->R ref](false) end\n"
    "class H\n"
    "  fun _final() => Rec.rec[this->R ref, this->R ref](true)\n",

    // Recursive `this->A` growth collapses length-3 chains and terminates.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Rec[A: Any #any]\n"
    "  fun box go() =>\n"
    "    iftype A <: U8 then Ping.ping() else Rec[this->A].go() end\n"
    "class H\n"
    "  fun _final() => Rec[this->R ref].go()\n",

    // Repeated 3-hop `this->` type arguments in one call stay correlated.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[X: Any #any, Y: Any #any]() =>\n"
    "    iftype X <: Y then None else Ping.ping() end\n"
    "class F2\n"
    "  fun box step[B: Any #any]() => Leaf.check[this->B, this->B]()\n"
    "class F1\n"
    "  fun box step[A: Any #any]() => F2.step[this->A]()\n"
    "class H\n"
    "  fun _final() => F1.step[this->R ref]()\n",

    // Pre-reify narrowing keeps inner false/true iftype decided under open Z.
    "trait Tr\n"
    "class val Foo is Tr\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun f[A: Any val, B: Any val]() =>\n"
    "    iftype A <: U8 then None else Ping.ping() end\n"
    "    iftype B <: Foo val then\n"
    "      iftype B <: U16 then Ping.ping() else None end\n"
    "      iftype B <: Tr val then None else Ping.ping() end\n"
    "    end\n"
    "class H[Z: Any val]\n"
    "  fun _final() => Helper.f[U8, Z]()\n",

    // Reified entity typearg refreshes narrowed method typeparam start cap,
    // including aliased `B!` and uninhabited narrowings.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee[T: Any #any]\n"
    "  fun check() =>\n"
    "    iftype T <: R val then None else Ping.ping() end\n"
    "class Helper[A: Any #any]\n"
    "  fun f[B: Any #any]() =>\n"
    "    iftype B <: A then\n"
    "      iftype B <: R val then None else Ping.ping() end\n"
    "      iftype B! <: R val then None else Ping.ping() end\n"
    "      Callee[B!].check()\n"
    "    end\n"
    "  fun g[B: Any val]() =>\n"
    "    iftype B <: A then\n"
    "      iftype B <: U8 then Ping.ping() else None end\n"
    "    end\n"
    "class H[X: Any #any, Y: Any val]\n"
    "  fun _final() =>\n"
    "    Helper[R val].f[X]()\n"
    "    Helper[R ref].g[Y]()\n",

    // Concrete instantiation of mutually recursive `this->`-constrained type
    // parameters compiles.
    "class R\n"
    "interface I[X: Any #any, Y: Any #any]\n"
    "  fun tag marker()\n"
    "class M\n"
    "  fun tag marker() => None\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Rec1[X: Any #any, Y: Any #any, Z: Any #any]\n"
    "  fun box go() =>\n"
    "    iftype X <: U8 then Ping.ping() else Rec2[Z, Y, X].go() end\n"
    "class Rec2[Z: Any #any, Y: Any #any, X: Any #any]\n"
    "  fun box go() =>\n"
    "    iftype Y <: U8 then Ping.ping() else Rec1[X, Y, Z].go() end\n"
    "class Step[A: Any #any, B: Any #any]\n"
    "  fun box step() => Rec1[A, B, this->R ref].go()\n"
    "primitive Entry\n"
    "  fun box start[A: I[B, this->R ref] #read,\n"
    "    B: I[A, this->R ref] #read]() => Step[A, B].step()\n"
    "class H\n"
    "  fun _final() => Entry.start[M val, M val]()\n",

    // Repeated 2-hop `this->B` keeps identity across occurrences.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[X: Any #any, Y: Any #any]() =>\n"
    "    iftype X <: Y then None else Ping.ping() end\n"
    "primitive Mid\n"
    "  fun box step[B: Any #any]() => Leaf.check[this->B, this->B]()\n"
    "class H\n"
    "  fun _final() => Mid.step[this->R ref]()\n",

    // Same-frame nested `this->(this->R ref)` collapses to `this->R ref`.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[X: Any #any, Y: Any #any]() =>\n"
    "    iftype X <: Y then None else Ping.ping() end\n"
    "class H\n"
    "  fun _final() => Leaf.check[this->(this->R ref), this->R ref]()\n",

    // Partial-application omitting body checks omitted default with call
    // typeargs.
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun m[A: Any val](\n"
    "    x: U8 = iftype A <: U8 then 0 else Ping.ping(); 1 end,\n"
    "    y: U8 = 0): U8 => x + y\n"
    "class H\n"
    "  fun _final() =>\n"
    "    let pa = Helper~m[U8](where y = 0)\n"
    "    pa()\n",

    // Definite true union member overrides unsubstituted indeterminate, and
    // true first `elseif` clause skips later indeterminate clause.
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun f[A: Any val, B: GrowBare[P1] val]() =>\n"
    "    iftype B <: (A | LoopI val) then None else Ping.ping() end\n"
    "  fun g[A: Any val]() =>\n"
    "    iftype A <: U8 then None\n"
    "    elseif A <: LoopI val then Ping.ping()\n"
    "    else Ping.ping() end\n"
    "class H\n"
    "  fun _final() =>\n"
    "    Helper.f[GrowBare[P1] val, GrowBare[P1] val]()\n"
    "    Helper.g[U8]()\n",

    // Definite false tuple member overrides unsubstituted indeterminate.
    "primitive P1\n"
    "class W[X]\n"
    "class val Plain\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun f[A: Any val, B: GrowBare[P1] val]() =>\n"
    "    iftype (A, B) <: (U8, LoopI val) then Ping.ping() else None end\n"
    "class H\n"
    "  fun _final() => Helper.f[Plain, GrowBare[P1] val]()\n",

    // Unsubstituted-safe copied default passes even when substituted iftype
    // is indeterminate.
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "primitive Helper\n"
    "  fun f[T: Any val](\n"
    "    x: U8 = iftype T <: LoopI val then 0 else 0 end): U8 => x\n"
    "class H\n"
    "  fun _final() => Helper.f[GrowBare[P1] val]()\n"
  };

  for(const char* src : accepted)
  {
    SCOPED_TRACE(src);
    DO(test_compile(src, "final"));
    TearDown();
    SetUp();
  }

  const char* rejected[] =
  {
    // Counterfactual: box->R iso is R tag, not in R #read, so else can run.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype A <: R #read then None else Ping.ping() end\n"
    "class H\n"
    "  fun _final() => D.f[this->R iso]()\n",

    // Counterfactual: unconstrained X can be U8.
    "actor Ping\n"
    "  be ping() => None\n"
    "actor HasFinal[X: Any val]\n"
    "  let _p: Ping\n"
    "  new create(p: Ping) => _p = p\n"
    "  fun _final() =>\n"
    "    iftype X <: U8 then _p.ping() else None end\n",

    // Partial substitution of entity type arguments must keep an open method
    // type parameter's iftype undecided instead of detaching its narrowing.
    "actor Ping\n"
    "  be ping() => None\n"
    "interface Boxed[T]\n"
    "  fun get(): T\n"
    "primitive P[X: Any val]\n"
    "  fun f[A: Any #any]() =>\n"
    "    iftype X <: U8 then Ping.ping() end\n"
    "    iftype A <: Boxed[A] then None else Ping.ping() end\n"
    "class H[Z: Any #any]\n"
    "  fun _final() => P[U16].f[Z]()\n",

    // Counterfactual bare-lambda FFI arg: box->R iso is R tag, so else runs.
    "use @cb[None](...)\n"
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive D\n"
    "  fun f[A: Any #any]() =>\n"
    "    @cb(iftype A <: R #read then @{() => None}\n"
    "      else @{() => Ping.ping()} end)\n"
    "class H\n"
    "  fun _final() => D.f[this->R iso]()\n",

    // 1-hop `this->` across caller and callee must not collide.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee\n"
    "  fun box f[A: Any #any]() =>\n"
    "    iftype A <: Wrap[this->R ref] #any then None else Ping.ping() end\n"
    "class H\n"
    "  fun _final() => Callee.f[Wrap[this->R ref]]()\n",

    // 2-hop `this->` across frames must not collide on A <: B.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee\n"
    "  fun box f[A: Any #any, B: Any #any]() =>\n"
    "    iftype A <: B then None else Ping.ping() end\n"
    "class Step\n"
    "  fun box step[A: Any #any]() => Callee.f[A, this->R ref]()\n"
    "class H\n"
    "  fun _final() => Step.step[this->R ref]()\n",

    // 2-hop tuple `this->` across frames can instantiate to (R val, R ref).
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee\n"
    "  fun box f[A: Any #any, B: Any #any]() =>\n"
    "    iftype (A, B) <: (R val, R ref) then Ping.ping() else None end\n"
    "class Step\n"
    "  fun box step[A: Any #any]() => Callee.f[A, this->R ref]()\n"
    "class H\n"
    "  fun _final() => Step.step[this->R ref]()\n",

    // Generic receiver carrying `this->`: 1-hop non-collision.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee[A: Any #any]\n"
    "  fun box f() =>\n"
    "    iftype A <: Wrap[this->R ref] #any then None else Ping.ping() end\n"
    "class H\n"
    "  fun _final() => Callee[Wrap[this->R ref]].f()\n",

    // Generic receiver carrying `this->`: 2-hop cross-frame non-collision.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Callee[A: Any #any]\n"
    "  fun box f[B: Any #any]() =>\n"
    "    iftype A <: B then None else Ping.ping() end\n"
    "class Step[A: Any #any]\n"
    "  fun box step() => Callee[A].f[this->R ref]()\n"
    "class H\n"
    "  fun _final() => Step[this->R ref].step()\n",

    // Ephemeral `iso^->` and non-ephemeral `iso->` must not alias in cache.
    "class R\n"
    "type EphView[L: R iso, T: R #read] is L^->T\n"
    "type PlainView[L: R iso, T: R #read] is L->T\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun f[A: Any #any*]() =>\n"
    "    iftype A <: (R iso^ | R val) then None else Ping.ping() end\n"
    "class H[T: R #read]\n"
    "  fun _final() =>\n"
    "    Helper.f[EphView[R iso, T]]()\n"
    "    Helper.f[PlainView[R iso, T]]()\n",

    // Two distinct `#read` frames compose as `val o box` on compound types
    // (`(R val, R tag)`), which no single `#read` cap produces.
    "class R\n"
    "class Box[X: Any #any]\n"
    "type Rec is (None | (R ref, R iso, Box[Rec] val))\n"
    "type RecValTag is (None | (R val, R tag, Box[Rec] val))\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[A: Any #any]() =>\n"
    "    iftype A <: Box[RecValTag] then Ping.ping() else None end\n"
    "primitive Mid\n"
    "  fun box step[B: Any #any]() => Leaf.check[Box[this->B]]()\n"
    "class H\n"
    "  fun _final() => Mid.step[this->Rec]()\n",

    // `A` and `this->A` from distinct `#read` frames can differ in cap.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[X: Any #any, Y: Any #any]() =>\n"
    "    iftype X <: Y then None else Ping.ping() end\n"
    "primitive Step\n"
    "  fun box step[A: Any #any]() => Leaf.check[A, this->A]()\n"
    "class H\n"
    "  fun _final() => Step.step[this->R ref]()\n",

    // Length-3 `#read` collapse preserves `val o box` soundness.
    "class R\n"
    "class Box[X: Any #any]\n"
    "type Rec is (None | (R ref, R iso, Box[Rec] val))\n"
    "type RecValTag is (None | (R val, R tag, Box[Rec] val))\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[A: Any #any]() =>\n"
    "    iftype A <: Box[RecValTag] then Ping.ping() else None end\n"
    "class F2\n"
    "  fun box step[B: Any #any]() => Leaf.check[Box[this->B]]()\n"
    "class F1\n"
    "  fun box step[A: Any #any]() => F2.step[this->A]()\n"
    "class H\n"
    "  fun _final() => F1.step[this->Rec]()\n",

    // Explicit written cap on a narrowed method typeparam is not overwritten
    // when entity typeargs narrow the constraint.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Callee\n"
    "  fun check[T: Any #any]() =>\n"
    "    iftype T <: R val then None else Ping.ping() end\n"
    "class Helper[A: Any #any]\n"
    "  fun f[B: Any #any]() =>\n"
    "    iftype B <: A then Callee.check[B tag]() end\n"
    "class H[X: Any #any]\n"
    "  fun _final() => Helper[R val].f[X]()\n",

    // Entity typearg from an outer scope sharing the callee method typeparam's
    // name is not captured by the method typearg.
    "actor Ping\n"
    "  be ping() => None\n"
    "class Helper[A: Any val]\n"
    "  fun f[B: Any val]() =>\n"
    "    iftype A <: U8 then None else Ping.ping() end\n"
    "class H[B: Any val]\n"
    "  fun _final() => Helper[B].f[U8]()\n",

    // Two distinct 3-hop `this->` chains in one call keep distinct collapsed
    // placeholders.
    "class R\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun check[X: Any #any, Y: Any #any]() =>\n"
    "    iftype X <: Y then None else Ping.ping() end\n"
    "class F3\n"
    "  fun box step[C: Any #any, D: Any #any]() =>\n"
    "    Leaf.check[this->C, this->D]()\n"
    "class F2\n"
    "  fun box step[B: Any #any]() => F3.step[this->B, this->R ref]()\n"
    "class F1\n"
    "  fun box step[A: Any #any]() => F2.step[this->A]()\n"
    "class H\n"
    "  fun _final() => F1.step[this->R ref]()\n",

    // Entity type-argument substitution must not capture a narrowed method
    // type parameter from an outer recursive frame.
    "actor Ping\n"
    "  be ping() => None\n"
    "class Box[T: Any val]\n"
    "  fun box rec[A: Any val]() =>\n"
    "    iftype T <: U8 then\n"
    "      iftype A <: String val then Box[A].rec[U8]() end\n"
    "    else\n"
    "      iftype T <: A then None else Ping.ping() end\n"
    "    end\n"
    "class H\n"
    "  fun _final() => Box[U8].rec[String val]()\n",

    // Entity type-argument substitution must not capture an un-narrowed method
    // type parameter from an outer recursive frame.
    "actor Ping\n"
    "  be ping() => None\n"
    "class Box[T: Any val]\n"
    "  fun box rec[A: Any val]() =>\n"
    "    iftype T <: U8 then\n"
    "      Box[A].rec[U8]()\n"
    "    else\n"
    "      iftype T <: A then None else Ping.ping() end\n"
    "    end\n"
    "class H\n"
    "  fun _final() => Box[U8].rec[String val]()\n",

    // Reified narrowing ASTs stay alive across sequential calls so visited
    // keys cannot suffer ABA address reuse between safe and sending calls.
    "actor Ping\n"
    "  be ping() => None\n"
    "class Helper[X: Any val]\n"
    "  fun box go() =>\n"
    "    iftype X <: U8 then None else Ping.ping() end\n"
    "class Runner[T: Any val]\n"
    "  fun box run1[A: Any val]() =>\n"
    "    iftype A <: U8 then Helper[A].go() end\n"
    "  fun box run2[A: Any val]() =>\n"
    "    iftype A <: String val then Helper[A].go() end\n"
    "class H[X: Any val]\n"
    "  fun _final() =>\n"
    "    Runner[U8].run1[X]()\n"
    "    Runner[U8].run2[X]()\n",

    // Caller's `this->` does not collide with callee's `or` specialization
    // guard.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Callee\n"
    "  fun box f[A: Any #any]()\n"
    "    iftype A <: U8 or A <: Wrap[this->R ref] ref => None\n"
    "  fun box f[A: Any #any]() => Ping.ping()\n"
    "class Step\n"
    "  fun box step[X: Any #any]()\n"
    "    iftype X <: U8 or X <: Wrap[this->R ref] ref => Callee.f[X]()\n"
    "  fun box step[X: Any #any]() => None\n"
    "class H[X: Any #any]\n"
    "  fun _final() => Step.step[X]()\n",

    // Type parameter narrowed to a 3-hop `this->` chain does not collide with
    // callee's `this->`.
    "class R\n"
    "class Wrap[X: Any #any]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Leaf\n"
    "  fun box check[A: Any #any]() =>\n"
    "    iftype A <: Wrap[this->R ref] ref then None else Ping.ping() end\n"
    "class F2[B: Any #any]\n"
    "  fun box step[X: Any #any]() =>\n"
    "    iftype X <: Wrap[this->B] ref then Leaf.check[X]() end\n"
    "class F1[A: Any #any]\n"
    "  fun box step[X: Any #any]() => F2[this->A].step[X]()\n"
    "class H[X: Any #any]\n"
    "  fun _final() => F1[this->R ref].step[X]()\n",

    // Partial-application omitting body rejects sending omitted default.
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Helper\n"
    "  fun m[A: Any val](\n"
    "    x: U8 = iftype A <: U8 then 0 else Ping.ping(); 1 end,\n"
    "    y: U8 = 0): U8 => x + y\n"
    "class H\n"
    "  fun _final() =>\n"
    "    let pa = Helper~m[U16](where y = 0)\n"
    "    pa()\n"
  };

  for(const char* src : rejected)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src, "final",
      "_final cannot create actors or send messages",
      "a message can be sent here"));
    TearDown();
    SetUp();
  }

  // Calls passing type parameters whose constraints or narrowings mention
  // `this->` fall back conservatively without substituting un-isolated
  // caller `this` into callees.
  const char* rejected_may_send[] =
  {
    // 2-frame `iftype`-narrowing `this->` collision must not skip Ping.ping().
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Callee\n"
    "  fun box f[A: Any #any]() =>\n"
    "    iftype A <: Wrap[this->R ref] ref then None else Ping.ping() end\n"
    "class H[X: Any #any]\n"
    "  fun _final() =>\n"
    "    iftype X <: Wrap[this->R ref] ref then Callee.f[X]() end\n",

    // 3-frame `iftype`-narrowing `this->` collision must not skip Ping.ping().
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Callee\n"
    "  fun box f[A: Any #any, B: Any #any]() =>\n"
    "    iftype A <: B then None else Ping.ping() end\n"
    "class Step[A: Any #any]\n"
    "  fun box step[Y: Any #any]() =>\n"
    "    iftype Y <: Wrap[this->R ref] ref then Callee.f[A, Y]() end\n"
    "class H[X: Any #any, Y: Any #any]\n"
    "  fun _final() =>\n"
    "    iftype X <: Wrap[this->R ref] ref then Step[X].step[Y]() end\n",

    // Recursive call carrying a `this->`-narrowed type parameter falls back
    // conservatively without substituting.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "class Rec[X: Any #any]\n"
    "  fun box go() =>\n"
    "    iftype X <: U8 then Ping.ping() else Rec[X].go() end\n"
    "class H[X: Any #any]\n"
    "  fun _final() =>\n"
    "    iftype X <: Wrap[this->R ref] ref then Rec[X].go() end\n",

    // Method group with a safe default and an unsafe `iftype` specialization
    // is rejected when called with a `this->`-narrowed type parameter.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive BadSpec\n"
    "  fun run[T: Any #any]() => None\n"
    "  fun run[T: Any #any]() iftype T <: Wrap[R val] ref => Ping.ping()\n"
    "class H[X: Any #any]\n"
    "  fun _final() =>\n"
    "    iftype X <: Wrap[this->R ref] ref then BadSpec.run[X]() end\n",

    // Narrowing whose own constraint is `this`-free still triggers
    // conservative fallback when a sibling part of its tuple `iftype` owner
    // mentions `this->`.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive BadSpec\n"
    "  fun run[T: Any #any]() => None\n"
    "  fun run[T: Any #any]() iftype T <: U8 => Ping.ping()\n"
    "class H[X: Any #any, Y: Any #any]\n"
    "  fun _final() =>\n"
    "    iftype (X, Y) <: (U8, Wrap[this->R ref] ref) then\n"
    "      BadSpec.run[X]()\n"
    "    end\n",

    // Narrowing whose own constraint is `this`-free still triggers
    // conservative fallback when a sibling `and` specialization-guard clause
    // mentions `this->`.
    "class R\n"
    "class Wrap[X]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive BadSpec\n"
    "  fun run[T: Any #any]() => None\n"
    "  fun run[T: Any #any]() iftype T <: U8 => Ping.ping()\n"
    "class H[X: Any #any, Y: Any #any]\n"
    "  fun _final() iftype X <: U8 and Y <: Wrap[this->R ref] ref =>\n"
    "    BadSpec.run[X]()\n"
    "  fun _final() => None\n"
  };

  for(const char* src : rejected_may_send)
  {
    SCOPED_TRACE(src);
    DO(test_expected_error_with_frame(src, "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Decided iftype in _final where both branches send reports only the live
  // branch.
  {
    const char* src =
      "actor Ping\n"
      "  new create() => None\n"
      "class H[X: U8]\n"
      "  fun _final() =>\n"
      "    iftype X <: U8 then Ping else Ping end\n";
    TEST_ERRORS_1(src, "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0, "a message can be sent here", 5, 25));
    TearDown();
    SetUp();
  }
  {
    const char* src =
      "actor Ping\n"
      "  new create() => None\n"
      "class H[X: U16]\n"
      "  fun _final() =>\n"
      "    iftype X <: U8 then Ping else Ping end\n";
    TEST_ERRORS_1(src, "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0, "a message can be sent here", 5, 35));
  }
}

TEST_F(FinalisersTest, IndeterminateIftypeExpressionInFinalRejected)
{
  const char* prefix =
    "use @cb[None](...)\n"
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "actor Ping\n"
    "  be ping() => None\n"
    "primitive Safe\n"
    "  fun noop() => None\n"
    "interface AnyI\n"
    "  fun m()\n"
    "primitive BadEq\n"
    "  fun eq(that: BadEq): Bool => Ping.ping(); true\n";

  struct
  {
    const char* name;
    const char* body;
  } const might_send_cases[] = {
    {"callee_unconditional",
      "primitive Helper\n"
      "  fun m[G: GrowBare[P1] val]() =>\n"
      "    iftype G <: LoopI val then None else None end\n"
      "class H\n"
      "  fun _final() => Helper.m[GrowBare[P1] val]()\n"},
    // Generic callee whose unsubstituted check fails on another statement is
    // rejected when the substituted check hits an indeterminate iftype.
    {"callee_substitution_induced",
      "primitive Helper\n"
      "  fun m[T: Any val]() =>\n"
      "    iftype T <: LoopI val then None else None end\n"
      "    iftype T <: U8 then Ping.ping() end\n"
      "class H\n"
      "  fun _final() => Helper.m[GrowBare[P1] val]()\n"},
    {"callee_nested_open_arg_preserves_indeterminate",
      "primitive Helper\n"
      "  fun m[T: Any val]() =>\n"
      "    iftype T <: GrowBare[P1] val then\n"
      "      iftype T <: LoopI val then None else None end\n"
      "    end\n"
      "class H[Z: Any val]\n"
      "  fun _final() => Helper.m[Z]()\n"},
    {"copied_default_nested_open_arg_preserves_indeterminate",
      "primitive Helper\n"
      "  fun m[T: Any val](x: U8 = iftype T <: GrowBare[P1] val then\n"
      "    iftype T <: LoopI val then 0 else 0 end else 0 end): U8 => x\n"
      "class H[Z: Any val]\n"
      "  fun _final() => Helper.m[Z]()\n"},
    {"provided_trait_method_indeterminate_iftype",
      "trait Tr[A: Any val]\n"
      "  fun tag f() =>\n"
      "    iftype A <: LoopI val then None else None end\n"
      "class H[G: GrowBare[P1] val] is Tr[G]\n"
      "  fun _final() => f()\n"}
  };

  for(const auto& c : might_send_cases)
  {
    SCOPED_TRACE(c.name);
    std::string src = std::string(prefix) + c.body;
    DO(test_expected_error_with_frame(src.c_str(), "final",
      "_final cannot create actors or send messages",
      "a message might be sent here"));
    TearDown();
    SetUp();
  }

  // Copied default that fails unsubstituted on Ping.ping() and fails
  // substituted on the indeterminate iftype names the default argument.
  {
    std::string src = std::string(prefix) +
      "primitive Helper\n"
      "  fun m[T: Any val](x: U8 = (iftype T <: U8 then Ping.ping()\n"
      "    else None end; iftype T <: LoopI val then 0 else 0 end)): U8 => x\n"
      "class H\n"
      "  fun _final() => Helper.m[GrowBare[P1] val]()\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0,
      "a message might be sent here, or in a default argument that this call "
      "runs", 20, 45));
    TearDown();
    SetUp();
  }

  // Direct indeterminate iftype with None branches emits a single frame on
  // the iftype.
  {
    std::string src = std::string(prefix) +
      "class H[G: GrowBare[P1] val]\n"
      "  fun _final() =>\n"
      "    iftype G <: LoopI val then None else None end\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0,
      "the compiler can't tell which branch of this iftype runs", 18, 5));
    TearDown();
    SetUp();
  }

  // Direct indeterminate iftype with a non-sending call still emits a single
  // frame on the iftype rather than the call.
  {
    std::string src = std::string(prefix) +
      "class H[G: GrowBare[P1] val]\n"
      "  fun _final() =>\n"
      "    iftype G <: LoopI val then Safe.noop() else None end\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0,
      "the compiler can't tell which branch of this iftype runs", 18, 5));
    TearDown();
    SetUp();
  }

  // Direct indeterminate iftype with a sending branch reports only can-send.
  {
    std::string src = std::string(prefix) +
      "class H[G: GrowBare[P1] val]\n"
      "  fun _final() =>\n"
      "    iftype G <: LoopI val then None else Ping end\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0, "a message can be sent here", 18, 42));
    TearDown();
    SetUp();
  }

  // Direct indeterminate iftype with a might-send interface call reports only
  // the call frame, not an extra fallback frame on the iftype.
  {
    std::string src = std::string(prefix) +
      "class H[G: GrowBare[P1] val]\n"
      "  fun f(i: AnyI) => None\n"
      "  fun _final() =>\n"
      "    iftype G <: LoopI val then\n"
      "      let a: (AnyI | None) = None\n"
      "      match a | let i: AnyI => i.m() end\n"
      "    else\n"
      "      None\n"
      "    end\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0, "a message might be sent here", 21, 35));
    TearDown();
    SetUp();
  }

  // Direct indeterminate iftype with a match case whose eq sends emits only
  // the pattern eq frame, not an extra fallback frame on the iftype.
  {
    std::string src = std::string(prefix) +
      "class H[G: GrowBare[P1] val]\n"
      "  fun _final() =>\n"
      "    iftype G <: LoopI val then\n"
      "      match BadEq | BadEq => None end\n"
      "    else\n"
      "      None\n"
      "    end\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 1));
    DO(check_nth_info(0, 0,
      "a message can be sent here, in the eq method of this pattern", 19, 21));
    TearDown();
    SetUp();
  }

  // Bare-lambda FFI argument inside an indeterminate iftype reports frames on
  // the iftype and the FFI call.
  {
    std::string src = std::string(prefix) +
      "class H[G: GrowBare[P1] val]\n"
      "  fun _final() =>\n"
      "    @cb(iftype G <: LoopI val then @{() => None}\n"
      "      else @{() => None} end)\n";
    TEST_ERRORS_1(src.c_str(), "_final cannot create actors or send messages");
    DO(check_info_count(0, 2));
    DO(check_nth_info(0, 0,
      "the compiler can't tell which branch of this iftype runs", 18, 9));
    DO(check_nth_info(0, 1, "a message might be sent here", 18, 5));
  }
}
